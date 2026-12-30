#include "chat.h"
#include "chatTitle.hpp"
#include "src/logging/logger.h"

#include <exception>
#include <optional>
#include <string>
#include <thread>
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace
{
    bool isStopRequest(std::string_view prompt)
    {
        const auto first = prompt.find_first_not_of(" \t\r\n");
        const auto last = prompt.find_last_not_of(" \t\r\n.!?");
        if (first == std::string_view::npos || last == std::string_view::npos)
            return false;

        std::string text(prompt.substr(first, last - first + 1));
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch)
                       { return static_cast<char>(std::tolower(ch)); });
        if (text.starts_with("pá") || text.starts_with("pÁ"))
            text.replace(1, 2, "a");
        const bool repeatedR = text.ends_with("rr");
        if (text.starts_with('p'))
            text.erase(std::unique(text.begin(), text.end(), [](char a, char b)
                                   { return a == b && (a == 'p' || a == 'a' || a == 'r' || a == 'e'); }),
                       text.end());
        return text == "/stop" || text == "/parar" || text == "stop" || text == "pare" ||
               text == "para" || text == "parar" || (repeatedR && text == "par") || text == "pode parar" ||
               text == "pare por favor" || text == "para por favor" || text == "pode parar agora" ||
               text == "pare agora" || text == "para agora" || text == "interrompa a tarefa" ||
               text == "interrompa" || text == "cancela" || text == "cancele" || text == "cancelar" ||
               text == "cancela a tarefa" || text == "cancele a tarefa" || text == "pare de gerar" ||
               text == "para de gerar" || text == "chega" || text == "chega disso";
    }
}

void Chat::onSend(
    const std::string &cognition,
    const std::string &model,
    const std::string &prompt,
    std::vector<Attachment> attachments)
{
    sendMessage({prompt, std::move(attachments), model, cognition});
}

void Chat::sendMessage(const Request &request)
{
    const auto &prompt = request.prompt;
    Log::write("USER", prompt);
    Log::write("USER", "Anexos: " + std::to_string(request.attachments.size()));

    if (request.attachments.empty() && isStopRequest(prompt))
    {
        terminal.addMessage("User", prompt);
        if (!orquestrador.requestStop())
            terminal.addMessage("IA", "Nenhuma geração em andamento.");
        return;
    }

    std::string display = prompt;
    for (const auto &attachment : request.attachments)
    {
        if (!display.empty())
            display += "\n\n";
        display += "Anexo: " + attachment.name;
    }

    if (orquestrador.stopRequested() && orquestrador.isBusy())
    {
        terminal.addMessage("User", display);
        terminal.addMessage("IA", "Interrupção em andamento. Envie a mensagem novamente quando terminar.");
        return;
    }

    const bool startWorker = orquestrador.submit(request);
    orquestrador.interruptSpeech();
    if (!startWorker)
    {
        terminal.addMessage("User", display);
        return;
    }

    if (ai_thread.joinable())
        ai_thread.join();

    terminal.addMessage("User", display);

    ai_thread = std::thread([this, request]()
                            {
       std::lock_guard workerLock(workerMutex);
       bool timerStarted = false;
       std::string phaseText;
       bool priorityReply = false;
       ChatTitle::Stream titleStream;

std::optional<MessageId> current;
std::optional<MessageId> thinkCurrent;
std::optional<MessageId> researchCurrent;

// Estado do parser de pesquisa.
std::string streamBuffer;
bool insideResearch = false;

constexpr std::string_view openTag = "<RESEARCH>";
constexpr std::string_view closeTag = "</RESEARCH>";

// ============================================================
// SAÍDA NORMAL DA IA
// ============================================================

auto appendNormalText = [&](const std::string &content)
{
    if (content.empty())
        return;

    if (!current)
    {
        if (content.find_first_not_of(" \t\r\n") == std::string::npos)
            return;

        if (thinkCurrent)
        {
            terminal.finishMessage(*thinkCurrent);
            thinkCurrent.reset();
        }

        current = terminal.addMessage("IA", "", true);
    }

    terminal.appendChunk(*current, content);
};

// ============================================================
// SAÍDA DA PESQUISA
// ============================================================

auto beginResearchBlock = [&]()
{
    if (current)
    {
        terminal.finishMessage(*current);
        current.reset();
    }

    if (thinkCurrent)
    {
        terminal.finishMessage(*thinkCurrent);
        thinkCurrent.reset();
    }

    if (researchCurrent)
    {
        terminal.finishResearch(*researchCurrent);
        researchCurrent.reset();
    }

    researchCurrent = terminal.beginResearch();
};

auto appendResearchText = [&](const std::string &content)
{
    if (content.empty())
        return;

    if (!researchCurrent)
        researchCurrent = terminal.beginResearch();

    terminal.appendResearchChunk(*researchCurrent, content);
};

auto finishResearchBlock = [&]()
{
    if (researchCurrent)
    {
        terminal.finishResearch(*researchCurrent);
        researchCurrent.reset();
    }
};

// ============================================================
// IDENTIFICA SUFIXOS QUE PODEM SER PARTE DE UMA TAG
// ============================================================

auto retainedSuffix = [](
    const std::string &buffer,
    std::string_view marker) -> std::size_t
{
    const std::size_t maximum =
        std::min(buffer.size(), marker.size() - 1);

    for (std::size_t length = maximum; length > 0; --length)
    {
        if (buffer.compare(
                buffer.size() - length,
                length,
                marker.data(),
                length) == 0)
        {
            return length;
        }
    }

    return 0;
};

// ============================================================
// PROCESSAMENTO DOS CHUNKS
// ============================================================

auto processOutput = [&](const std::string &chunk)
{
    if (chunk.empty())
        return;

    streamBuffer += chunk;

    while (true)
    {
        // ----------------------------------------------------
        // FORA DO RELATÓRIO
        // ----------------------------------------------------

        if (!insideResearch)
        {
            const std::size_t position =
                streamBuffer.find(openTag);

            if (position != std::string::npos)
            {
                // Tudo antes da abertura pertence à conversa.
                if (position > 0)
                {
                    appendNormalText(
                        streamBuffer.substr(0, position));
                }

                // Remove a tag de abertura.
                streamBuffer.erase(
                    0,
                    position + openTag.size());

                beginResearchBlock();

                insideResearch = true;
                continue;
            }

            // Ainda não encontrou a tag.
            // Preserva somente o possível início de uma tag.
            const std::size_t keep =
                retainedSuffix(streamBuffer, openTag);

            const std::size_t emit =
                streamBuffer.size() - keep;

            if (emit > 0)
            {
                appendNormalText(
                    streamBuffer.substr(0, emit));

                streamBuffer.erase(0, emit);
            }

            break;
        }

        // ----------------------------------------------------
        // DENTRO DO RELATÓRIO
        // ----------------------------------------------------

        const std::size_t position =
            streamBuffer.find(closeTag);

        if (position != std::string::npos)
        {
            // Tudo antes do fechamento pertence ao relatório.
            if (position > 0)
            {
                appendResearchText(
                    streamBuffer.substr(0, position));
            }

            // Remove a tag de fechamento.
            streamBuffer.erase(
                0,
                position + closeTag.size());

            finishResearchBlock();

            insideResearch = false;
            continue;
        }

        // Ainda não encontrou o fechamento.
        // Preserva somente um possível início de </RESEARCH>.
        const std::size_t keep =
            retainedSuffix(streamBuffer, closeTag);

        const std::size_t emit =
            streamBuffer.size() - keep;

        if (emit > 0)
        {
            appendResearchText(
                streamBuffer.substr(0, emit));

            streamBuffer.erase(0, emit);
        }

        break;
    }
};

// ============================================================
// FINALIZA O BUFFER DE UMA RESPOSTA
// ============================================================

auto flushOutput = [&]()
{
    const auto pending = titleStream.finish();
    phaseText += pending;
    processOutput(pending);
    if (!streamBuffer.empty())
    {
        if (insideResearch)
            appendResearchText(streamBuffer);
        else
            appendNormalText(streamBuffer);

        streamBuffer.clear();
    }

    // Se o modelo não fechou a tag, finalizamos o relatório
    // para não deixar a interface presa em estado de streaming.
    if (insideResearch)
    {
        finishResearchBlock();
        insideResearch = false;
    }
};

// ============================================================
// FINALIZA TODAS AS MENSAGENS
// ============================================================

auto finishOpenMessages = [&]()
{
    flushOutput();

    if (current)
    {
        terminal.finishMessage(*current);
        current.reset();
    }

    if (thinkCurrent)
    {
        terminal.finishMessage(*thinkCurrent);
        thinkCurrent.reset();
    }

    finishResearchBlock();

    terminal.finishToolGroup();
};

// ============================================================
// CALLBACKS
// ============================================================

auto onChunk = [&](const std::string &chunk)
{
    const auto visible = titleStream.push(chunk);
    phaseText += visible;
    processOutput(visible);
};

auto onThink = [&](const std::string &chunk)
{
    if (!thinkCurrent)
    {
        if (chunk.find_first_not_of(" \t\r\n") == std::string::npos)
            return;

        flushOutput();
        if (current)
        {
            terminal.finishMessage(*current);
            current.reset();
        }

        thinkCurrent = terminal.addMessage("Thinking", "", true);
    }

    terminal.appendChunk(*thinkCurrent, chunk);
};

auto onTool = [&](const ToolUpdate &update)
{
    flushOutput();
    // A resposta à dúvida pode vir junto da próxima ferramenta, antes do relatório final.
    if (priorityReply)
    {
        if (!phaseText.empty())
            memory.chatHistory(chatID, "Assistent", phaseText);
        phaseText.clear();
        priorityReply = false;
    }
    if (current)
    {
        terminal.finishMessage(*current);
        current.reset();
    }

    if (thinkCurrent)
    {
        terminal.finishMessage(*thinkCurrent);
        thinkCurrent.reset();
    }

    terminal.updateTool(update);
};

        try
        {
            terminal.startThinking();
            timerStarted = true;
            auto [role, thinking, audio, texto] =
                orquestrador.selectModel({request.model, request.cognition, request.prompt});

            bool isNewChat = (chatID == 0);

            auto result = memory.chatHistory(chatID, "User", texto);
            if (!result.success)
                throw std::runtime_error(result.error);

            chatID = result.chatID;

            terminal.setAudioStatus(audio);

            if (texto.find_first_not_of(" \t\n\r") == std::string::npos && request.attachments.empty())
            {
                terminal.stopThinking();
                terminal.setStatus("");
                orquestrador.release();
                return;
            }

            const auto roleName = [&]() -> const char *
            {
                return role == ModelRole::Think ? "Think" : role == ModelRole::Coder ? "Coder" : "Agent";
            };
            const auto runPhase = [&](auto &&respond)
            {
                phaseText.clear();
                bool finished = true;
                try
                {
                    auto response = respond();
                    ChatTitle::Stream finalText;
                    phaseText = finalText.push(response);
                    phaseText += finalText.finish();
                }
                catch (const std::exception &)
                {
                    if (!orquestrador.stopToken().stop_requested())
                        throw;
                    finished = false;
                }
                finishOpenMessages();
                if (!phaseText.empty())
                    memory.chatHistory(chatID, "Assistent", phaseText);
                return finished;
            };

            auto selectedModel = request.model;
            auto selectedLevel = request.cognition;
            std::string next = texto;
            bool workPending = true;
            const std::vector<Attachment> noAttachments;
            const auto *attachments = &request.attachments;
            do
            {
                if (workPending)
                {
                    terminal.setStatus(std::string(roleName()) + " | Thinking: " + thinking);
                    workPending = !runPhase([&]
                    {
                        return orquestrador.run(next, role, thinking, audio, onChunk, onThink, {}, *attachments, onTool);
                    });
                    next.clear();
                    attachments = &noAttachments;
                }

                while (auto priority = orquestrador.takePriority(role, thinking))
                {
                    auto saved = memory.chatHistory(chatID, "User", priority->prompt);
                    if (!saved.success)
                        throw std::runtime_error(saved.error);

                    // A interface reenvia a seleção anterior mesmo após uma transferência.
                    const bool changed = (!priority->model.empty() && priority->model != selectedModel) ||
                                         (!priority->cognition.empty() && priority->cognition != selectedLevel);
                    selectedModel = priority->model;
                    selectedLevel = priority->cognition;
                    const auto command = std::string_view(priority->prompt).substr(0, priority->prompt.find_first_of(" \t\r\n"));
                    const bool switchModel = command == "/Coder" || command == "/think" || command == "/fast";
                    if (changed || switchModel || command == "/audio" || command == "/enable" || command == "/disable")
                    {
                        const auto model = changed && !selectedModel.empty() ? selectedModel : roleName();
                        const auto level = changed && !selectedLevel.empty() ? selectedLevel :
                                           chatModelRole(model) == role ? thinking : "off";
                        auto [newRole, newLevel, newAudio, message] =
                            orquestrador.selectModel({model, level, priority->prompt});
                        if (!message.empty() || switchModel)
                        {
                            role = newRole;
                            thinking = newLevel;
                        }
                        audio = newAudio;
                        priority->prompt = std::move(message);
                        terminal.setAudioStatus(audio);
                    }
                    if (!priority->prompt.empty() || !priority->attachments.empty())
                    {
                        orquestrador.applyPriority(*priority);
                        priorityReply = true;
                        workPending = true;
                    }
                }
            } while (workPending || orquestrador.hasPendingOrRelease());

            const auto &titlePrompt = texto.find_first_not_of(" \t\r\n") == std::string::npos && !request.attachments.empty()
                ? request.attachments.front().name
                : texto;
            const auto title = memory.generateChatTitle(chatID, titleStream.title.empty() ? titlePrompt : titleStream.title);
            if (!title.success)
                Log::write("SYSTEM", "Falha ao salvar título do chat. " + title.error);

            terminal.stopThinking();
            timerStarted = false;
            terminal.setStatus("");
        }
        catch (const std::exception &e)
        {
            if (orquestrador.stopRequested())
            {
                finishOpenMessages();
                if (timerStarted)
                    terminal.stopThinking();
                terminal.setStatus("");
                const auto summary = orquestrador.stopSummary();
                orquestrador.recordInterruption(summary);
                if (chatID != 0)
                    memory.chatHistory(chatID, "Assistent", summary);
                orquestrador.release();
                terminal.addMessage("IA", summary);
                return;
            }
            Log::write("SYSTEM", std::string("Erro na geração: ") + e.what());
            if (timerStarted)
            {
                terminal.stopThinking();
                timerStarted = false;
            }

            const bool hasResponse = current.has_value();

            if (hasResponse)
            {
                terminal.appendChunk(
                    *current,
                    "\n\n**Erro na geração:** " + std::string(e.what()));
            }

            finishOpenMessages();

            if (!hasResponse)
                terminal.addMessage("Erro", e.what());

            terminal.setStatus("Erro na geração");
            orquestrador.release();
        }
        catch (...)
        {
            if (timerStarted)
            {
                terminal.stopThinking();
                timerStarted = false;
            }

            const bool hasResponse = current.has_value();

            if (hasResponse)
            {
                terminal.appendChunk(
                    *current,
                    "\n\n**Erro desconhecido na geração.**");
            }

            finishOpenMessages();

            if (!hasResponse)
                terminal.addMessage("Erro", "Ocorreu um erro desconhecido.");

            terminal.setStatus("Erro na geração");
            orquestrador.release();
        } });
}

nlohmann::json Chat::chatControl(const std::string &action, int32_t id)
{
    using Json = nlohmann::json;
    constexpr auto format = Memory::ChatFormat::Json;

    if (action == "stop")
        return {{"requested", orquestrador.requestStop()}};

    if (action == "list")
    {
        const auto saved = memory.listChats(format);
        if (!saved.success)
            throw std::runtime_error(saved.error);
        return Json::parse(saved.output);
    }

    std::unique_lock lock(workerMutex, std::try_to_lock);
    if (!lock || orquestrador.isBusy())
        throw std::runtime_error("Aguarde o fim da resposta para trocar de chat.");

    if (action == "new")
    {
        orquestrador.restoreHistory({});
        chatID = 0;
        return Json::array();
    }

    if (action != "open" || id <= 0)
        throw std::invalid_argument("Controle de chat inválido.");

    const auto saved = memory.loadChat(id, 0, format);
    if (!saved.success)
        throw std::runtime_error(saved.error);

    auto messages = Json::parse(saved.output);
    std::vector<Json> context;
    context.reserve(messages.size());

    for (auto &message : messages)
    {
        auto &role = message.at("role");
        if (role == "User" || role == "user")
        {
            role = "User";
            context.push_back({{"role", "user"}, {"content", message.at("content")}});
        }
        else if (role == "Assistent" || role == "Assistant" || role == "assistant" || role == "IA")
        {
            role = "IA";
            context.push_back({{"role", "assistant"}, {"content", message.at("content")}});
        }
    }

    orquestrador.restoreHistory(std::move(context));
    chatID = id;
    return messages;
}

void Chat::run()
{
    terminal.setChatControls(
        [this](const std::string &action, int32_t id)
        {
            return chatControl(action, id);
        });

    orquestrador.setSpeechCallback(
        [this](const std::string &phrase)
        {
            terminal.showSpeechPhrase(phrase);
        });

    terminal.run(
        [this](Request request)
        {
            onSend(request.cognition, request.model, request.prompt, std::move(request.attachments));
        });

    if (ai_thread.joinable())
    {
        orquestrador.requestStop();
        ai_thread.join();
    }
}
