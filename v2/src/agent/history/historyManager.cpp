#include "historyManager.h"
#include "src/configs/agent/contextconfig.h"

#include <algorithm>
#include <iterator>
#include "../internal_tools/internalTools.h"
#include "../internal_tools/definitions.h"

namespace
{
    std::string historyText(const Llama::json &message)
    {
        const auto &content = message.at("content");
        if (content.is_string())
            return content.get<std::string>();

        std::string text;
        for (const auto &part : content)
        {
            if (part.at("type") == "text")
                text += part.at("text").get_ref<const std::string &>();
            else
                text += "\n[Imagem anexada]\n";
        }
        return text;
    }

    std::size_t messageBytes(const Llama::json &message)
    {
        auto bytes = historyText(message).size();
        if (message.contains("tool_calls"))
            bytes += message["tool_calls"].dump().size();
        return bytes;
    }

    std::string runtimeContext()
    {
#ifdef _WIN32
        constexpr const char *os = "Windows";
#elif defined(__APPLE__)
        constexpr const char *os = "macOS";
#else
        constexpr const char *os = "Linux";
#endif
        const auto workspace = std::filesystem::absolute(
                                   Definitions::get_workspace_path())
                                   .lexically_normal()
                                   .generic_u8string();
        return std::format(
            "\n[RUNTIME CONTEXT]\nHost operating system: {}\nWorkspace: {}\n"
            "Tools execute on this host; a remote inference server does not change their filesystem.\n"
            "Absolute external paths are supported by filesystem_read. Workspace restrictions belong to write/build/run operations.\n"
            "Do not invent a different workspace or deny access without attempting the relevant read tool.\n",
            os, std::string(reinterpret_cast<const char *>(workspace.data()), workspace.size()));
    }
}

void HistoryManager::createHistory(
    ModelRole role, std::string_view thinking)
{
    const std::string systemPrompt = properties.getSystemPrompt(role, thinking) + runtimeContext();

    history.clear();
    currentRequestStart = 1;

    history.push_back({{"role", "system"},
                       {"content", systemPrompt}});
}

void HistoryManager::alterSystemHistory(
    ModelRole role, std::string_view thinking, bool toolsEnabled)
{
    if (history.empty())
        return;

    const auto hoje = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now());

    history[0]["content"] =
        properties.getSystemPrompt(role, thinking, toolsEnabled) +
        runtimeContext() +
        std::format("\n[CURRENT DATE UTC] {:%Y-%m-%d}", hoje);
}

void HistoryManager::audioIsActive(bool audio)
{
    const std::string field = "Audio mode:";
    const std::string value = std::format("Audio mode: {}", audio);

    std::string &content = history[0]["content"].get_ref<std::string &>();

    const auto pos = content.find(field);

    if (pos != std::string::npos)
    {
        const auto end = content.find('\n', pos);

        content.replace(
            pos,
            end == std::string::npos ? std::string::npos : end - pos,
            value);
    }
    else
    {
        content += "\n" + value;
    }
}

std::size_t HistoryManager::estimateChars() const
{
    std::size_t total = 0;
    for (const auto &msg : history)
        total += messageBytes(msg);
    return total;
}

void HistoryManager::addUserMessage(const Request &request)
{
    if (request.attachments.empty())
        addHistory("user", request.prompt);
    else
        history.push_back(Llama::userMessage(request));
}

void HistoryManager::restoreHistory(std::vector<Llama::json> messages)
{
    if (!messages.empty())
        messages.insert(messages.begin(), Llama::json{{"role", "system"}, {"content", ""}});

    history.swap(messages);
    currentRequestStart = 1;
}

void HistoryManager::addHistory(
    const std::string &role,
    const std::string &message,
    const Llama::json &tool_calls,
    const std::string &tool_name,
    const std::string &think,
    const std::string &tool_call_id)
{
    Llama::json msg = {{"role", role}, {"content", message}};

    if (!tool_calls.empty())
        msg["tool_calls"] = tool_calls;
    if (!tool_name.empty())
        msg["name"] = tool_name; // O llama.cpp utiliza name e tool_call_id.
    if (!tool_call_id.empty())
        msg["tool_call_id"] = tool_call_id;
    // msg["thinking"] = think; // O campo específico do Ollama não é reenviado ao llama.
    // Não reenvia o pensamento ao modelo; só registra no log.

    history.push_back(std::move(msg));

    std::cerr << "[HIST] role=" << role
              << " content_len=" << message.size()
              << " tool_calls=" << tool_calls.size()
              << " think_len=" << think.size()
              << " tool_name=" << tool_name << '\n';
    if (!think.empty())
        std::cerr << "[HIST_THINK] " << think.substr(0, 500) << '\n';
}

void HistoryManager::stripOldThinking()
{
    for (auto &m : history)
        m.erase("thinking");
}

void HistoryManager::beginRequest()
{
    // A solicitação ativa pode conter várias mensagens e chamadas de ferramentas.
    currentRequestStart = history.size();
}

void HistoryManager::compressIfNeeded(ModelRole role)
{
    const std::size_t estTokens = static_cast<std::size_t>(estimateChars() / 3.5);
    const std::size_t limit = Config::compressionTokens(role);

    if (limit == 0)
        throw std::runtime_error("O contexto do modelo de chat não está configurado.");
    if (estTokens < limit)
        return;

    try
    {
        compressor(currentRequestStart, limit);
    }
    catch (const Llama::Cancelled &)
    {
        throw;
    }
    catch (const std::exception &error)
    {
        std::cerr << "[History] Compressão normal indisponível: " << error.what() << '\n';
        forceCompression(getModel(role).num_ctx, false);
    }
}

void HistoryManager::forceCompression(std::size_t serverContext, bool summarize)
{
    if (history.size() < 2)
        throw std::runtime_error("Não há histórico para reduzir após o estouro de contexto.");

    compressor(currentRequestStart, std::max<std::size_t>(1, serverContext / 2),
               summarize ? Compression::ForcedSummary : Compression::ForcedCut);
}

// ===========================================================
// Comprensao de contexto
// ===========================================================
void HistoryManager::compressor(std::size_t end, std::size_t limit, Compression mode)
{
    const bool force = mode != Compression::Normal;
    constexpr std::string_view recapPrefix = "Conversation recap (historical context):\n";
    constexpr std::size_t desiredSummaryTokens = 2048;
    constexpr std::size_t desiredSummaryBytes = desiredSummaryTokens * 7 / 2;
    const std::size_t maxContextBytes = (limit * 7 - 1) / 2;
    if (force)
    {
        const auto lastUser = std::find_if(history.rbegin(), history.rend(), [](const auto &message)
                                          { return message.at("role") == "user"; });
        if (lastUser != history.rend())
            end = std::min(end, static_cast<std::size_t>(lastUser.base() - history.begin() - 1));
    }
    const auto activeStart = end;
    std::size_t retainedBytes = messageBytes(history.front()) + recapPrefix.size();
    for (std::size_t i = activeStart; i < history.size(); ++i)
        retainedBytes += messageBytes(history[i]);

    // O orquestrador chama a compressão entre rodadas, após receber todas as
    // respostas das ferramentas. Inclui uma chamada e seus resultados juntos.
    const auto isUserRequest = [this, activeStart](std::size_t i)
    {
        return i >= activeStart && history[i].at("role") == "user";
    };
    while ((force || retainedBytes + desiredSummaryBytes > maxContextBytes) && end < history.size())
    {
        do
        {
            if (!isUserRequest(end))
                retainedBytes -= messageBytes(history[end]);
            ++end;
        } while (end < history.size() && history[end].at("role") == "tool");
    }
    if (!force && retainedBytes >= maxContextBytes)
        throw std::runtime_error(std::format(
            "O prompt de sistema e os pedidos desta tarefa ocupam cerca de {} tokens. "
            "O limite de compressão é {} tokens, mesmo após resumir as ferramentas. "
            "Divida a entrada ou use um modelo com mais contexto.",
            (retainedBytes - recapPrefix.size()) * 2 / 7, limit));

    auto messages = Llama::json::array();
    for (std::size_t i = 1; i < end; ++i)
    {
        if (isUserRequest(i))
            continue;
        if (history[i].at("content").is_string())
            messages.push_back(history[i]);
        else
            messages.push_back({{"role", history[i].at("role")}, {"content", historyText(history[i])}});
    }

    if (messages.empty() && !force)
        return;
    if (messages.empty())
        throw std::runtime_error("O contexto excedeu o limite e só restaram as instruções e os pedidos ativos.");

    const auto discardedMessages = messages.size();
    const auto availableBytes = maxContextBytes > retainedBytes ? maxContextBytes - retainedBytes : 0;
    const auto maxSummaryBytes = std::min(desiredSummaryBytes, availableBytes);
    const auto maxSummaryTokens = std::min(desiredSummaryTokens, maxSummaryBytes * 2 / 7);
    if (!force && maxSummaryTokens == 0)
        throw std::runtime_error("O contexto preservado não deixa espaço para o resumo. Divida a entrada ou use um modelo com mais contexto.");

    if (mode == Compression::ForcedSummary)
    {
        // Limita a entrada do próprio compressor aos resultados mais recentes.
        constexpr std::size_t summaryInputBudget = 128 * 1024;
        std::size_t bytes = 0;
        auto first = messages.end();
        while (first != messages.begin())
        {
            const auto previous = std::prev(first);
            const auto size = previous->dump(-1, ' ', false, Llama::json::error_handler_t::replace).size() + 1;
            if (size > summaryInputBudget - bytes)
                break;
            bytes += size;
            first = previous;
        }
        messages.erase(messages.begin(), first);
    }

    std::string recap;
    if (mode != Compression::ForcedCut && maxSummaryTokens != 0 && !messages.empty())
    {
        const auto arguments = Llama::json{
            {"messages", std::move(messages)}, {"maxTokens", maxSummaryTokens}, {"maxBytes", maxSummaryBytes}};
        const auto summary = tools.execute(ToolCaller::System, "compressor",
                                           arguments.dump(-1, ' ', false, Llama::json::error_handler_t::replace)).get();
        std::string error;
        if (!summary.success)
            error = "Falha ao comprimir histórico: " + summary.error;
        else if (summary.output.find_first_not_of(" \t\r\n") == std::string::npos)
            error = "O compressor retornou um resumo vazio.";
        else if (summary.output.size() > maxSummaryBytes)
            error = "O contexto ainda excede o limite estimado após a compressão.";
        else
            recap = summary.output;

        if (!error.empty())
        {
            if (!force)
                throw std::runtime_error(error);
            std::cerr << "[History] Corte obrigatório sem resumo: " << error << '\n';
        }
    }
    if (force && recap.empty())
    {
        constexpr std::string_view notice = "Older messages and tool results were omitted to fit the context. "
                                            "Verify the current state before repeating operations.";
        if (availableBytes >= notice.size())
            recap = notice;
    }

    // Monta o novo contexto antes de trocar o original.
    std::vector<Llama::json> compressed;
    compressed.reserve(history.size());
    compressed.push_back(history.front());
    if (!recap.empty())
        compressed.push_back({{"role", "user"}, {"content", std::string(recapPrefix) + recap}});
    const auto nextRequestStart = compressed.size();
    for (std::size_t i = activeStart; i < history.size(); ++i)
        if (i >= end || isUserRequest(i))
            compressed.push_back(history[i]);
    history.swap(compressed);
    currentRequestStart = nextRequestStart;

    if (force)
        std::cerr << "[History] Compressão obrigatória após estouro de contexto. Mensagens removidas: "
                  << discardedMessages << '\n';

    std::cerr << "\n========== LOG HISTORICO RESUMO ==========\n"
              << "[History] Limite estimado: " << limit << " tokens; resumo: "
              << recap.size() << " bytes; contexto final estimado: "
              << (retainedBytes + recap.size()) * 2 / 7 << " tokens\n"
              << "[History] Content: " << recap << '\n'
              << "============================================\n"
              << std::flush;
}

const std::vector<Llama::json> &
HistoryManager::getHistory() const
{
    return history;
}
