#include "historyManager.h"
#include "src/configs/agent/contextconfig.h"

#include <algorithm>
#include <atomic>
#include <fstream>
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
    activeModel.clear();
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

std::size_t HistoryManager::contextBytes() const
{
    std::size_t total = schemaBytes;
    for (const auto &msg : history)
        total += messageBytes(msg) + 16;
    return total;
}

std::size_t HistoryManager::usedTokens() const
{
    const auto bytes = contextBytes();
    if (!measuredTokens || !measuredBytes)
        return bytes * 2 / 7;
    // Aplica a densidade observada pelo servidor ao histórico que ainda está presente.
    const auto retained = std::min(bytes, measuredBytes);
    return measuredTokens * retained / measuredBytes + (bytes - retained) * 2 / 7;
}

void HistoryManager::recordUsage(const ChatResult &result)
{
    measuredBytes = contextBytes();
    measuredTokens = result.promptTokens;
    seenMessages = history.size();
    Log::write("HISTORY", std::format("modelo={} prompt_tokens={} completion_tokens={} n_ctx={}",
                                     activeModel, measuredTokens, result.completionTokens, capacity));
}

void HistoryManager::checkpoint() const
{
    static std::atomic<unsigned> sequence{0};
    const auto directory = fs::absolute(Definitions::get_workspace_path()).parent_path() / "context-checkpoints";
    fs::create_directories(directory);
    const auto name = std::format("{}-{}", std::chrono::system_clock::now().time_since_epoch().count(),
                                  sequence.fetch_add(1));
    const auto target = directory / (name + ".json");
    const auto temporary = directory / (name + ".tmp");
    std::ofstream file(temporary, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    // Uma chamada pendente ainda não tem respostas para restaurar.
    auto end = history.end();
    if (!history.empty() && history.back().contains("tool_calls"))
        --end;
    file << '[';
    for (auto it = history.begin(); it != end; ++it)
    {
        if (it != history.begin())
            file << ',';
        file << it->dump(-1, ' ', false, Llama::json::error_handler_t::replace);
    }
    file << ']';
    file.close();
    fs::rename(temporary, target);
    Log::write("HISTORY", "checkpoint=" + target.string());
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
    activeModel.clear();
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

void HistoryManager::pruneTools()
{
    bool saved = false;
    std::size_t count = 0;
    const auto before = usedTokens();
    for (std::size_t i = 1; i < seenMessages; ++i)
    {
        auto &msg = history[i];
        if (msg.at("role") != "tool")
            continue;
        const auto &content = msg.at("content").get_ref<const std::string &>();
        if (content.starts_with("[TOOL] "))
            continue;

        const bool failed = content.starts_with("Tool execution failed:") ||
                            content.starts_with("Model transfer failed:");
        std::string marker = "[TOOL] " + msg.value("name", std::string{}) +
                             (failed ? " failed" : " success");
        auto parent = i;
        while (parent > 0 && history[parent].at("role") == "tool")
            --parent;
        if (history[parent].contains("tool_calls"))
            for (const auto &call : history[parent].at("tool_calls"))
            {
                if (!call.contains("id") || call.at("id") != msg.at("tool_call_id"))
                    continue;
                const auto &raw = call.at("function").at("arguments");
                const auto args = raw.is_string() ? Llama::json::parse(raw.get<std::string>(), nullptr, false) : raw;
                for (const char *key : {"destination", "filePath", "path", "fileName"})
                    if (args.contains(key) && args.at(key).is_string())
                    {
                        marker += " path=" + args.at(key).dump();
                        break;
                    }
                break;
            }
        if (failed)
        {
            const auto start = content.find(':') + 1;
            const auto length = std::min<std::size_t>(content.find('\n', start) - start, 100);
            const auto reason = content.substr(start, length);
            marker += " reason=" + Llama::json(reason).dump(-1, ' ', false, Llama::json::error_handler_t::replace);
        }
        marker += " content=pruned";
        if (marker.size() >= content.size())
            continue;
        if (!saved)
        {
            checkpoint();
            saved = true;
        }
        msg["content"] = std::move(marker);
        ++count;
    }
    if (count)
        Log::write("HISTORY", std::format("poda={} tokens_antes={} tokens_depois={}", count, before, usedTokens()));
}

void HistoryManager::prepareContext(const Model &model, const Llama::json &schemas)
{
    if (!model.num_ctx)
        throw std::runtime_error("O contexto do modelo de chat não está configurado.");
    if (activeModel != model.name || configuredCapacity != model.num_ctx)
    {
        if (!activeModel.empty())
            checkpoint();
        activeModel = model.name;
        configuredCapacity = model.num_ctx;
        capacity = model.num_ctx;
        measuredTokens = 0;
        seenMessages = std::min(currentRequestStart, history.size());
        warningLevel = 0;
        warning.clear();
    }
    schemaBytes = schemas.dump().size();
    const auto usage = [&] { return usedTokens() * 100 / capacity; };
    if (usage() >= Config::pruneAt)
        pruneTools();

    Log::write("HISTORY", std::format("modelo={} tokens={} n_ctx={} uso={}% fonte={}",
                                     model.name, usedTokens(), capacity, usage(),
                                     measuredTokens ? "servidor+delta" : "estimativa"));
    if (usage() >= Config::automaticAt)
    {
        const auto result = compressContext(model, true);
        if (!result.success)
            throw std::runtime_error("Contexto crítico. " + result.error);
        if (usage() >= Config::automaticAt)
            throw std::runtime_error("O contexto permanece crítico após a compressão.");
    }

    const int level = usage() >= Config::urgentAt ? Config::urgentAt :
                      usage() >= Config::requireAt ? Config::requireAt :
                      usage() >= Config::warnAt ? Config::warnAt : 0;
    if (!level)
        warning.clear();
    if (level > warningLevel)
    {
        warning = std::format("\n[Context {}%] Pause todas as atividades e realize a compressão do contexto antes de continuar. "
                              "Call compressContext with {{}}.", usage());
        if (level >= Config::requireAt)
            warning += " A compressão é necessária agora.";
        if (level >= Config::urgentAt)
            warning += " O sistema executará a compressão automaticamente aos 95%.";
        Log::write("HISTORY", std::format("aviso={}%", level));
    }
    warningLevel = level;
    history.front()["content"].get_ref<std::string &>() += warning;
}

void HistoryManager::recoverOverflow(const Model &model, std::size_t serverContext)
{
    capacity = serverContext;
    measuredTokens = std::max(capacity, usedTokens());
    measuredBytes = contextBytes();
    pruneTools();
    if (usedTokens() * 100 / capacity < Config::automaticAt)
        return;
    const auto result = compressContext(model, true);
    if (!result.success)
        throw std::runtime_error("Não foi possível recuperar o contexto: " + result.error);
    if (usedTokens() * 100 / capacity >= Config::automaticAt)
        throw std::runtime_error("O contexto permanece crítico após a recuperação.");
}

ToolResult HistoryManager::compressContext(const Model &model, bool automatic)
{
    const auto before = usedTokens();
    const auto share = Config::compressionShare(before * 100 / capacity);
    const auto target = capacity * share / 100;
    const auto bytes = contextBytes();
    const auto estimate = [&](std::size_t size)
    {
        return measuredTokens ? size * before / bytes : size * 2 / 7;
    };
    auto messages = Llama::json::array();
    std::size_t selected = 0;
    std::size_t end = 1;
    // A última rodada ainda precisa ser lida pelo modelo. Nunca separe uma chamada dos seus resultados.
    while (end < seenMessages && selected < target)
    {
        std::size_t next = end + 1;
        while (next < history.size() && history[next].at("role") == "tool")
            ++next;
        if (next > seenMessages)
            break;
        for (; end < next; ++end)
        {
            if (end >= currentRequestStart && history[end].at("role") == "user")
                continue;
            messages.push_back(history[end]);
            selected += estimate(messageBytes(history[end]) + 16);
        }
    }
    if (automatic || !messages.empty())
        checkpoint();
    if (messages.empty())
        return {false, "", "Não há histórico antigo disponível para compressão."};

    const auto args = Llama::json{{"role", model.role}, {"model", model.name},
                                  {"messages", std::move(messages)}, {"maxTokens", 2048}, {"maxBytes", 7168}};
    const auto summary = tools.execute(ToolCaller::System, "compressor",
                                       args.dump(-1, ' ', false, Llama::json::error_handler_t::replace)).get();
    if (!summary.success)
        return summary;

    const std::string recap = "Conversation recap (historical context):\n" + summary.output;
    if (estimate(recap.size() + 16) >= selected)
        return {false, "", "O resumo não reduziu o contexto."};

    std::vector<Llama::json> compressed;
    compressed.push_back(history.front());
    compressed.push_back({{"role", "user"}, {"content", recap}});
    const auto nextRequestStart = compressed.size() + (currentRequestStart > end ? currentRequestStart - end : 0);
    for (std::size_t i = std::min(currentRequestStart, end); i < history.size(); ++i)
        if (i >= end || history[i].at("role") == "user")
            compressed.push_back(history[i]);
    seenMessages = compressed.size() - (history.size() - seenMessages);
    history.swap(compressed);
    currentRequestStart = nextRequestStart;
    Log::write("HISTORY", std::format("compressão={} modelo={} meta={}% tokens_antes={} tokens_depois={}",
                                     automatic ? "automática" : "voluntária", model.name, share, before, usedTokens()));
    return {true, "Context compressed. Resume the current task.", ""};
}

const std::vector<Llama::json> &
HistoryManager::getHistory() const
{
    return history;
}
