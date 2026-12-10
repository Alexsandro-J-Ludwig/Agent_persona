#include "historyManager.h"
#include "src/logging/logger.h"
#include "src/configs/agent/contextconfig.h"
#include "../internal_tools/internalTools.h"
#include "../internal_tools/definitions.h"

namespace
{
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
                                   .lexically_normal().generic_u8string();
        return std::format(
            "\n[RUNTIME CONTEXT]\nHost operating system: {}\nWorkspace: {}\n"
            "Tools execute on this host; a remote inference server does not change their filesystem.\n"
            "Absolute external paths are supported by filesystem_read. Workspace restrictions belong to write/build/run operations.\n"
            "Do not invent a different workspace or deny access without attempting the relevant read tool.\n",
            os, std::string(reinterpret_cast<const char *>(workspace.data()), workspace.size()));
    }
}

void HistoryManager::createHistory(
    ModelRole role, bool thinking)
{
    Log::write("HIST", "Criando histórico | papel=" + std::to_string(static_cast<std::size_t>(role)) +
               " | thinking=" + (thinking ? "sim" : "não"));
    const std::string systemPrompt = properties.getSystemPrompt(role, thinking) + runtimeContext();

    history.clear();

    history.push_back({{"role", "system"},
                       {"content", systemPrompt}});
}

void HistoryManager::alterSystemHistory(
    ModelRole role, bool thinking, bool toolsEnabled)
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
        total += msg.value("content", "").size();
        if (msg.contains("tool_calls"))
            total += msg["tool_calls"].dump().size();
    }
    return total;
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

    Log::write("HIST", "role=" + role + " | caracteres=" + std::to_string(message.size()) +
               " | chamadas=" + std::to_string(tool_calls.size()) + " | ferramenta=" + tool_name);
}

void HistoryManager::stripOldThinking()
{
    for (auto &m : history)
        m.erase("thinking");
}

void HistoryManager::compressIfNeeded(ModelRole role)
{
    const std::size_t estTokens = static_cast<std::size_t>(estimateChars() / 3.5);
    // ====== O AGENT COMPRIME EM 512K; OS DEMAIS MANTÊM SUA POLÍTICA ======
    const std::size_t limit = role == ModelRole::Agent
                                  ? Config::agentCompressionTokens
                                  : static_cast<std::size_t>(getModel(role).num_ctx * 0.7);

    if (estTokens >= limit)
    {
        Log::write("HIST", "Limite de histórico atingido | estimativa=" + std::to_string(estTokens) +
                   " | limite=" + std::to_string(limit));
        compressor();
    }
}

// ===========================================================
// Comprensao de contexto
// ===========================================================
void HistoryManager::compressor()
{
    std::vector<Llama::json> messages(
        history.begin() + 1,
        history.end());

    auto summary = tools.execute(
                            ToolCaller::System,
                            "compressor",
                            Llama::json(messages).dump())
                       .get();

    if (!summary.success)
        throw std::runtime_error("Falha ao comprimir histórico: " + summary.error);

    if (summary.output.find_first_not_of(" \t\r\n") == std::string::npos)
        throw std::runtime_error("O compressor retornou um resumo vazio.");

    history.erase(
        history.begin() + 1,
        history.end());

    // ------ Keep the conversation recap outside the initial system message. ------
    history.push_back({{"role", "user"},
                       {"content", "Conversation recap (historical context):\n" + summary.output}});

    Log::write("HIST", "Histórico comprimido. Resumo:\n" + summary.output);
}

const std::vector<Llama::json> &
HistoryManager::getHistory() const
{
    return history;
}
