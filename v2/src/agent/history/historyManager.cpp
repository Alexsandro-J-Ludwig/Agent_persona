#include "historyManager.h"
#include "src/configs/agent/contextconfig.h"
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
    {
        total += historyText(msg).size();
        if (msg.contains("tool_calls"))
            total += msg["tool_calls"].dump().size();
    }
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

    // Mantém intacta toda a solicitação ativa, inclusive chamadas e resultados.
    const std::size_t end = currentRequestStart;
    if (end <= 1)
        throw std::runtime_error("O contexto atual excedeu o limite de compressão e não há histórico anterior para resumir.");

    compressor(end, limit);
}

// ===========================================================
// Comprensao de contexto
// ===========================================================
void HistoryManager::compressor(std::size_t end, std::size_t limit)
{
    auto messages = Llama::json::array();
    for (std::size_t i = 1; i < end; ++i)
    {
        if (history[i].at("content").is_string())
            messages.push_back(history[i]);
        else
            messages.push_back({{"role", history[i].at("role")}, {"content", historyText(history[i])}});
    }

    auto summary = tools.execute(
                            ToolCaller::System,
                            "compressor",
                            messages.dump())
                       .get();

    if (!summary.success)
        throw std::runtime_error("Falha ao comprimir histórico: " + summary.error);

    if (summary.output.find_first_not_of(" \t\r\n") == std::string::npos)
        throw std::runtime_error("O compressor retornou um resumo vazio.");

    // Valida o tamanho antes de substituir as mensagens, para não perder o histórico em caso de falha.
    std::size_t remainingChars = history.front().value("content", "").size() +
                                 std::string("Conversation recap (historical context):\n").size() +
                                 summary.output.size();
    for (std::size_t i = end; i < history.size(); ++i)
    {
        remainingChars += historyText(history[i]).size();
        if (history[i].contains("tool_calls"))
            remainingChars += history[i]["tool_calls"].dump().size();
    }
    if (static_cast<std::size_t>(remainingChars / 3.5) >= limit)
        throw std::runtime_error("O contexto ainda excede o limite estimado após a compressão.");

    history.erase(history.begin() + 1, history.begin() + end);

    // ------ Keep the conversation recap outside the initial system message. ------
    history.insert(history.begin() + 1,
                   Llama::json{{"role", "user"},
                               {"content", "Conversation recap (historical context):\n" + summary.output}});
    currentRequestStart = 2;

    std::cerr << "\n========== LOG HISTORICO RESUMO ==========\n"
              << "[History] Role: user\n"
              << "[History] Content: " << summary.output << '\n'
              << "============================================\n"
              << std::flush;
}

const std::vector<Llama::json> &
HistoryManager::getHistory() const
{
    return history;
}
