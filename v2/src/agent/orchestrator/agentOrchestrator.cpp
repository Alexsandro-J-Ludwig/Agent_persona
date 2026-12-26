#include "agentOrchestrator.h"
#include "toolHistoryOutput.h"
#include "src/agent/internal_tools/tool_schemas.h"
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
    const auto token = stopToken();
    llama.setStopToken(token);
    tools.setStopToken(token);
    if (stopRequested())
        throw Llama::Cancelled{};
    if (!manager.getHistory().empty())
        manager.checkpoint();
    const auto result = router.route({request.model, request.cognition, request.prompt});
    if (stopRequested())
        throw Llama::Cancelled{};

    setAudioEnabled(std::get<2>(result));

    return {std::get<0>(result), std::get<1>(result), std::get<2>(result), std::get<3>(result)};
}

bool Orquestrador::submit(const Request &request)
{
    std::lock_guard lock(pendingMutex);
    if (busy)
    {
        pending.push_back(request);
        stopSource.request_stop();
        return false;
    }
    stopSource = std::stop_source{};
    stopping = false;
    activePrompt.clear();
    transferred.reset();
    toolSuccesses = 0;
    toolFailures = 0;
    completedActions.clear();
    busy = true;
    return true;
}

bool Orquestrador::requestStop()
{
    {
        std::lock_guard lock(pendingMutex);
        if (!busy)
            return false;
        if (stopping)
            return true;
        stopping = true;
        pending.clear();
        stopSource.request_stop();
    }
    speech.interrupt();
    return true;
}

bool Orquestrador::stopRequested()
{
    std::lock_guard lock(pendingMutex);
    return stopping;
}

std::stop_token Orquestrador::stopToken()
{
    std::lock_guard lock(pendingMutex);
    return stopSource.get_token();
}

std::optional<Request> Orquestrador::takePriority(ModelRole &role, std::string &thinking)
{
    std::lock_guard lock(pendingMutex);
    if (stopping)
        throw Llama::Cancelled{};
    if (pending.empty())
        return std::nullopt;

    // Uma transferência concluída em run() também vale para a próxima mensagem.
    if (transferred)
    {
        std::tie(role, thinking) = *transferred;
        transferred.reset();
    }
    Request request = std::move(pending.front());
    pending.pop_front();
    stopSource = std::stop_source{};
    const auto token = stopSource.get_token();
    llama.setStopToken(token);
    tools.setStopToken(token);
    return request;
}

void Orquestrador::applyPriority(const Request &request)
{
    auto direction = request;
    direction.prompt =
        "Message during the active task. Infer intent directly, including typos. Do not ask the user "
        "to choose an intent. If asked to stop the task, stop without calling tools. Answer questions "
        "briefly from available evidence first. Unless asked to pause or only answer, resume unfinished "
        "work by issuing the next needed tool call in the same turn. Apply corrections immediately, "
        "replacing only conflicting steps. "
        "Keep pending steps when adding new ones. Use recorded results and do not redo completed work. "
        "If stuck in a loop, change approach.\n\n" + request.prompt;
    manager.addUserMessage(direction);
    if (!request.prompt.empty())
        activePrompt += "\n\n" + request.prompt;
}

ChatResult Orquestrador::streamWithContextRecovery(
    const Model &model,
    const std::function<ChatResult(const std::vector<Llama::json> &)> &stream,
    const std::string &visibleText)
{
    const auto start = visibleText.size();
    try
    {
        return stream(manager.getHistory());
    }
    catch (const Llama::ContextOverflow &error)
    {
        const auto token = stopToken();
        if (token.stop_requested())
            throw Llama::Cancelled{};

        const auto partial = visibleText.substr(start);
        manager.recoverOverflow(model, error.contextSize);

        if (token.stop_requested())
            throw Llama::Cancelled{};
        if (partial.empty())
            return stream(manager.getHistory());

        auto history = manager.getHistory();
        constexpr std::size_t excerptBytes = 2048;
        auto offset = partial.size() > excerptBytes ? partial.size() - excerptBytes : 0;
        while (offset < partial.size() && (static_cast<unsigned char>(partial[offset]) & 0xC0) == 0x80)
            ++offset;
        history.push_back({{"role", "assistant"}, {"content", partial.substr(offset)}});
        history.push_back({{"role", "user"}, {"content", "Continue the interrupted response without repeating text already delivered."}});
        auto result = stream(history);
        result.response.insert(0, partial);
        return result;
    }
}

void Orquestrador::recordInterruption(const std::string &message)
{
    if (!manager.getHistory().empty() && !message.empty())
        manager.addHistory("assistant", message);
}

std::string Orquestrador::stopSummary() const
{
    if (toolSuccesses == 0 && toolFailures == 0)
        return "Parei antes de receber resultados de ferramentas nesta tarefa.";

    std::string summary = "Parei. Ferramentas nesta tarefa: " + std::to_string(toolSuccesses) +
                          " com sucesso e " + std::to_string(toolFailures) + " com erro ou cancelamento.";
    for (const auto &action : completedActions)
        summary += "\n- " + action;
    return summary;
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
    if (stopping)
        throw Llama::Cancelled{};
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
    const auto token = stopToken();
    const auto checkStop = [&]
    {
        if (token.stop_requested())
            throw Llama::Cancelled{};
    };
    // Cria o histórico conforme o modelo selecionado.

    if (manager.getHistory().empty())
        manager.createHistory(role, thinking);

    if (!prompt.empty() || !attachments.empty())
    {
        manager.stripOldThinking();
        manager.beginRequest();
        recoveries = 0;
        manualCompressionFailed = false;
        executedTools.clear();
        coderBudget = CoderBudget{};
        activePrompt = prompt;
        manager.addUserMessage({prompt, attachments});
    }
    checkStop();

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
    // Uma mensagem durante a execução continua a tarefa e seu orçamento de rodadas.
    for (int round = static_cast<int>(executedTools.size()) + recoveries;; round++)
    {
        checkStop();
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

        // A transferência pode mudar o limite entre duas chamadas da mesma tarefa.
        checkStop();
        nlohmann::json activeTools =
            toolsAllowed ? tools.getSchema() : nlohmann::json::array();
        ToolSchemas::constrainEditFile(activeTools, model.name);
        manager.prepareContext(model, activeTools);

        speech.resume();
        checkStop();

        std::string roundText;
        auto onModelChunk = [&](const std::string &chunk)
        {
            if (token.stop_requested())
                return;
            roundText += chunk;
            if (onChunk)
                onChunk(chunk);
            if (audio)
                speech.feed(chunk);
        };

        auto onModelThink = [&](const std::string &chunk)
        {
            if (token.stop_requested())
                return;
            if (thinkChunk)
                thinkChunk(chunk);
        };

        const bool adaptive = role == ModelRole::Coder && thinking == "high";
        const int budget = toolsAllowed ? coderBudget.tokens() : CoderBudget::planning;
        const auto stream = [&](std::string_view effort, int reasoningBudget)
        {
            try
            {
                auto result = streamWithContextRecovery(model, [&](const std::vector<Llama::json> &messages)
                {
                    return llama.chatStream(model, messages, onModelChunk, onModelThink, effort, activeTools,
                                            reasoningBudget, manager.contextWarning());
                }, roundText);
                checkStop();
                return result;
            }
            catch (const Llama::Cancelled &)
            {
                recordInterruption(roundText);
                throw;
            }
        };
        response = stream(thinking, adaptive ? budget : -1);

        if (audio)
            speech.flush();

        // Rodada inválida: vazia ou com tool call vazada como texto.
        const bool leaked =
            response.think.find("<rfl:parameter") != std::string::npos ||
            response.response.find("<rfl:parameter") != std::string::npos;

        if (response.toolCalls.empty() && (response.response.empty() || leaked))
        {
            checkStop();
            std::cerr << "[RUN] rodada invalida, repetindo sem thinking\n";

            response = adaptive ? stream(thinking, 0) : stream("off", -1);

            if (audio)
                speech.flush();
        }

        checkStop();
        manager.recordUsage(response);
        manager.addHistory(
            "assistant",
            response.response,
            response.toolCalls,
            "",
            response.think);

        if (response.toolCalls.empty())
        {
            checkStop();
            if (ResponseRecovery::canRecover(recoveries, toolsAllowed) && !response.response.empty())
            {
                try
                {
                    const auto verification = tools.execute(
                                                       ToolCaller::System, "verifyResponse",
                                                       nlohmann::json{{"role", model.role}, {"request", activePrompt},
                                                                      {"response", response.response},
                                                                      {"executed_tools", executedTools}}
                                                           .dump())
                                                  .get();
                    checkStop();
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
                catch (const Llama::Cancelled &)
                {
                    throw;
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

        std::vector<ToolHistory::Entry> historyResults;
        historyResults.reserve(response.toolCalls.size());
        const auto onResult = [&](const std::string &name, const std::string &id, const ToolResult &r)
            {
                if (r.success)
                {
                    ++toolSuccesses;
                    const auto &calls = response.toolCalls;
                    const auto call = std::find_if(calls.begin(), calls.end(), [&](const auto &entry)
                                                   { return entry.value("id", std::string{}) == id; });
                    if (completedActions.size() < 8 && call != calls.end() &&
                        (name == "writeFile" || name == "editFile" ||
                         name == "copyFile" || name == "deleteFile" || name == "makeDir"))
                    {
                        const auto arguments = ResponseRecovery::summarizeArguments(call->at("function").value("arguments", nlohmann::json::object()));
                        std::string target;
                        for (const char *key : {"destination", "filePath", "path", "fileName"})
                        {
                            if (arguments.contains(key) && arguments[key].is_string())
                            {
                                target = arguments[key].get<std::string>();
                                break;
                            }
                        }
                        completedActions.push_back(target.empty() ? name : name + " · " + target);
                    }
                }
                else
                    ++toolFailures;

                executedTools.back()["results"].push_back({{"name", name},
                                                           {"success", r.success},
                                                           {"error", r.error.substr(0, 1000)}});

                auto &entry = historyResults.emplace_back(ToolHistory::Entry{
                    name, id, r.output, r.success ? "" : "Tool execution failed: " + r.error + "\n"});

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
                        transferred.emplace(role, thinking);

                        entry.output = "Model transfer completed successfully. "
                                 "Selected model: " +
                                 modelName +
                                 ". Continue executing the current task.";

                        std::cerr << "[TRANSFER] Model: " << modelName
                                  << " | Thinking: "
                                  << thinking << '\n';
                    }
                    catch (const std::exception &e)
                    {
                        entry.output = "Model transfer failed: " +
                                 std::string(e.what());
                    }
                }

                if (onTool)
                    onTool(name, r);
            };

        // A compressão altera o histórico e só pode ocorrer entre rodadas.
        auto regularCalls = nlohmann::json::array();
        for (const auto &call : response.toolCalls)
        {
            if (call.at("function").at("name") != "compressContext")
            {
                regularCalls.push_back(call);
                continue;
            }
            ToolResult result;
            const auto &raw = call.at("function").at("arguments");
            const auto args = raw.is_string() ? nlohmann::json::parse(raw.get<std::string>(), nullptr, false) : raw;
            if (response.toolCalls.size() != 1 || !args.is_object() || !args.empty())
                result = {false, "", "Call compressContext alone with {}."};
            else if (!tools.isToolActive("compressContext"))
                result = {false, "", "Tool disabled."};
            else if (manualCompressionFailed)
                result = {false, "", "Manual compression already failed. Continue the current task without retrying."};
            else
            {
                try
                {
                    result = manager.compressContext(model);
                }
                catch (const Llama::Cancelled &)
                {
                    throw;
                }
                catch (const std::exception &error)
                {
                    result = {false, "", error.what()};
                }
                if (!result.success)
                {
                    manualCompressionFailed = true;
                    result.error += " History unchanged. Resume the current task without retrying compression. "
                                    "The system handles automatic compression.";
                }
            }
            onResult("compressContext", call.at("id").get<std::string>(), result);
        }
        if (std::any_of(regularCalls.begin(), regularCalls.end(), [](const auto &call)
                        { return call.at("function").at("name") == "modelTransfer"; }))
            manager.checkpoint();
        taskManager.toolCalling(regularCalls, onResult);

        // Só a cópia para o modelo aguarda o lote. A interface já recebeu os resultados integrais.
        const auto historyBudget = ToolHistory::roundTokens(manager.contextUsagePercent());
        ToolHistory::allocate(historyResults, historyBudget);
        std::size_t requestedBytes = 0, sentBytes = 0;
        for (const auto &entry : historyResults)
        {
            const auto output = ToolHistory::render(entry.name, entry.output, entry.failure, entry.allocated);
            requestedBytes += entry.requested();
            sentBytes += output.size();
            manager.addHistory("tool", output, Llama::json::array(), entry.name, "", entry.id);
        }
        Log::write("HISTORY", std::format("ferramentas={} orcamento_tokens={} tokens_estimados_individuais={} tokens_estimados_enviados={}",
                                          historyResults.size(), historyBudget, (requestedBytes * 2 + 6) / 7, (sentBytes * 2 + 6) / 7));
        if (adaptive && role == ModelRole::Coder)
            coderBudget.afterTools(executedTools.back().at("results"));
        else
            coderBudget = CoderBudget{};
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
