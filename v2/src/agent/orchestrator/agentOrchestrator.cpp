#include "agentOrchestrator.h"
#include <stdexcept>
// ------ BEGIN response recovery dependency ------
#include "responseRecovery.h"
// ------ END response recovery dependency ------

Orquestrador::Orquestrador()
    : router(tools),
      manager(tools),
      speech(
          [this](const std::string &phrase)
          {
              auto future = tools.execute(
                  ToolCaller::System,
                  "audioPlayer",
                  phrase);

              ToolResult result = future.get();

              if (!result.success)
                  throw std::runtime_error(result.error);
          },
          [this]()
          {
              auto future = tools.execute(
                  ToolCaller::System,
                  "stopAudio",
                  "");

              ToolResult result = future.get();

              if (!result.success)
                  throw std::runtime_error(result.error);
          }),
      taskManager(tools)
{
}

void Orquestrador::interruptSpeech() { speech.interrupt(); }

std::tuple<ModelRole, std::string, bool, std::string> Orquestrador::selectModel(
    const RequestModel &request)
{
    const auto result = router.route({request.model, request.cognition, request.prompt});

    setAudioEnabled(std::get<2>(result));

    return {std::get<0>(result), std::get<1>(result), std::get<2>(result), std::get<3>(result)};
}

bool Orquestrador::submit(const Request &request)
{
    std::lock_guard lock(pendingMutex);
    if (busy)
    {
        pending.push_back(request);
        return false;
    }
    busy = true;
    return true;
}

std::vector<Request> Orquestrador::drainPending()
{
    std::lock_guard lock(pendingMutex);
    std::vector<Request> out(pending.begin(), pending.end());
    pending.clear();
    return out;
}

bool Orquestrador::isBusy()
{
    std::lock_guard lock(pendingMutex);
    return busy;
}

void Orquestrador::restoreHistory(std::vector<Llama::json> messages)
{
    speech.interrupt();
    speech.wait();
    manager.restoreHistory(std::move(messages));
}

bool Orquestrador::hasPendingOrRelease()
{
    std::lock_guard lock(pendingMutex);
    if (!pending.empty())
        return true;
    busy = false;
    return false;
}

void Orquestrador::release()
{
    std::lock_guard lock(pendingMutex);
    busy = false;
    pending.clear();
}

std::string Orquestrador::run(
    const std::string &prompt,
    ModelRole role,
    std::string thinking,
    bool audio,
    Llama::StreamCallback onChunk,
    Llama::ThinkCallback thinkChunk,
    ToolCallback onTool,
    const std::vector<Attachment> &attachments)
{
    // Cria o histórico conforme o modelo selecionado.

    if (manager.getHistory().empty())
        manager.createHistory(role, thinking);

    manager.beginRequest();
    manager.stripOldThinking();
    if (!prompt.empty() || !attachments.empty())
        manager.addUserMessage({prompt, attachments});

    if (attachments.empty() && Router::isToolInventoryRequest(prompt))
    {
        const auto activeTools = tools.getSchema();
        std::string inventory = "**Ferramentas disponíveis (" + std::to_string(activeTools.size()) + ")**\n\n";
        for (const auto &tool : activeTools)
            inventory += "- `" + tool.at("function").at("name").get<std::string>() + "`\n";

        manager.addHistory("assistant", inventory);
        if (onChunk)
            onChunk(inventory);
        if (audio)
        {
            speech.resume();
            speech.feed(inventory);
            speech.flush();
        }
        return inventory;
    }

    ChatResult response;
    // ------ BEGIN request-scoped recovery state ------
    int recoveries = 0;
    nlohmann::json executedTools = nlohmann::json::array();
    // ------ END request-scoped recovery state ------

    for (int round = 0;; round++)
    {
        const Model &model = getModel(role);

        const bool toolsAllowed =
            round < Config::Properties::max_rounds;

        if (round == Config::Properties::max_rounds)
        {
            manager.addHistory(
                "user",
                "The tool round limit has been reached. You cannot call "
                "additional tools in this request. Report actual results and pending work.");
        }

        manager.alterSystemHistory(role, thinking, toolsAllowed);
        manager.audioIsActive(audio);

        for (const auto &request : drainPending())
            manager.addUserMessage(request);

        // A transferência pode mudar o limite entre duas chamadas da mesma tarefa.
        manager.compressIfNeeded(role);

        speech.resume();

        auto onModelChunk = [&](const std::string &chunk)
        {
            if (onChunk)
                onChunk(chunk);
            if (audio)
                speech.feed(chunk);
        };

        auto onModelThink = [&](const std::string &chunk)
        {
            if (thinkChunk)
                thinkChunk(chunk);
        };

        const nlohmann::json activeTools =
            toolsAllowed ? tools.getSchema() : nlohmann::json::array();

        response = llama.chatStream(
            model, manager.getHistory(),
            onModelChunk, onModelThink,
            thinking, activeTools);

        if (audio)
            speech.flush();

        // Rodada inválida: vazia ou com tool call vazada como texto.
        const bool leaked =
            response.think.find("<rfl:parameter") != std::string::npos ||
            response.response.find("<rfl:parameter") != std::string::npos;

        if (response.toolCalls.empty() && (response.response.empty() || leaked))
        {
            std::cerr << "[RUN] rodada invalida, repetindo sem thinking\n";

            response = llama.chatStream(
                model, manager.getHistory(),
                onModelChunk, onModelThink,
                "off", activeTools);

            if (audio)
                speech.flush();
        }

        manager.addHistory(
            "assistant",
            response.response,
            response.toolCalls,
            "",
            response.think);

        if (response.toolCalls.empty())
        {
            if (ResponseRecovery::canRecover(recoveries, toolsAllowed) && !response.response.empty())
            {
                try
                {
                    const auto verification = tools.execute(
                                                       ToolCaller::System, "verifyResponse",
                                                       nlohmann::json{{"request", prompt},
                                                                      {"response", response.response},
                                                                      {"executed_tools", executedTools}}
                                                           .dump())
                                                  .get();
                    if (!verification.success)
                        std::cerr << "[RECOVERY] verification failed: " << verification.error << '\n';
                    else
                    {
                        const auto decision =
                            ResponseRecovery::parseDecision(verification.output);
                        if (decision.at("reprocess").get<bool>())
                        {
                            ++recoveries;
                            std::cerr << "[RECOVERY] retry=" << recoveries
                                      << " reason=" << decision.at("reason").get<std::string>() << '\n';
                            // ------ Resume through a user follow-up; system must remain first. ------
                            manager.addHistory("user",
                                               "You announced an action, then ended your reply without taking it. "
                                               "Stop repeating the plan. Take the next concrete step on the original "
                                               "user task by calling the appropriate tool now. "
                                               "Inspect existing tool results first; do not repeat completed actions. "
                                               "Do not bypass permissions or confirmations. If blocked or information "
                                               "is missing, explain the limitation instead of promising execution.\n\n"
                                               "Previous response:\n" +
                                                   response.response);
                            continue;
                        }
                        // ------ BEGIN expose the verifier's negative decision ------
                        std::cerr << "[RECOVERY] no pending tool call reason="
                                  << decision.at("reason").get<std::string>() << '\n';
                        // ------ END expose the verifier's negative decision ------
                    }
                }
                catch (const std::exception &e)
                {
                    std::cerr << "[RECOVERY] verification error: " << e.what() << '\n';
                }
            }
            else if (recoveries >= ResponseRecovery::maxRecoveries)
                std::cerr << "[RECOVERY] retry limit reached\n";
            break;
        }
        if (!toolsAllowed)
            break;

        nlohmann::json batch =
            {{"round", round},
             {"calls", nlohmann::json::array()},
             {"results", nlohmann::json::array()}};
        for (const auto &call : response.toolCalls)
        {
            if (!call.is_object() ||
                !call.contains("function") ||
                !call["function"].is_object())
                continue; // TaskManager reports malformed calls as failures.
            const auto &function = call["function"];
            batch["calls"].push_back({{"name", function.value("name", nlohmann::json())},
                                      {"arguments", ResponseRecovery::summarizeArguments(
                                                        function.value("arguments", nlohmann::json::object()))}});
        }
        executedTools.push_back(std::move(batch));

        taskManager.toolCalling(
            response.toolCalls,
            [&](const std::string &name, const std::string &id, const ToolResult &r)
            {
                executedTools.back()["results"].push_back({{"name", name},
                                                           {"success", r.success},
                                                           {"error", r.error.substr(0, 1000)}});

                std::string output = r.success
                                         ? r.output
                                         : "Tool execution failed: " +
                                               r.error + "\n" + r.output;

                constexpr std::string_view transferTag = "#TRANSFER# ";

                if (name == "modelTransfer" &&
                    r.success &&
                    r.output.starts_with(transferTag))
                {
                    try
                    {
                        const auto data = nlohmann::json::parse(
                            r.output.substr(transferTag.size()));

                        const auto modelName =
                            data.at("model").get<std::string>();

                        const auto newThinking = data.at("thinking").get<std::string>();
                        const auto newRole = chatModelRole(modelName);

                        if (!newRole)
                            throw std::runtime_error("Modelo inválido");

                        if (!supportsThinkingLevel(getModel(*newRole).think_tags, newThinking))
                            throw std::runtime_error("Nível de raciocínio inválido para " + modelName);

                        role = *newRole;
                        thinking = newThinking;

                        output = "Model transfer completed successfully. "
                                 "Selected model: " +
                                 modelName +
                                 ". Continue executing the current task.";

                        std::cerr << "[TRANSFER] Model: " << modelName
                                  << " | Thinking: "
                                  << thinking << '\n';
                    }
                    catch (const std::exception &e)
                    {
                        output = "Model transfer failed: " +
                                 std::string(e.what());
                    }
                }

                manager.addHistory(
                    "tool",
                    output,
                    Llama::json::array(),
                    name, "", id);

                if (onTool)
                    onTool(name, r);
            });
    }

    return response.response;
}

void Orquestrador::setAudioEnabled(bool enabled)
{
    if (!enabled)
    {
        speech.cancelPending();
        speech.wait();
    }
}

// ====== REPASSA O OBSERVADOR SEM CONHECER O TERMINAL ======
void Orquestrador::setSpeechCallback(Speach::Speaker callback)
{
    speech.setPhraseCallback(std::move(callback));
}

void Orquestrador::setToolEnabled(const std::string &name, bool enabled)
{
    tools.setToolEnabled(name, enabled);
}
