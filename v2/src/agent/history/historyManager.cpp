#include "historyManager.h"
#include "src/configs/agent/contextconfig.h"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <string>
#include <vector>
#include "../internal_tools/internalTools.h"
#include "../internal_tools/definitions.h"

namespace
{
    constexpr std::size_t kKeepRecentPercent = 40;
    constexpr std::size_t kMaxChunkBytes = 96 * 1024;       // ~27k tokens por chamada do compressor
    constexpr std::size_t kMaxSingleMsgBytes = 48 * 1024;   // evita que 1 tool output gigante estoure o lote
    constexpr std::size_t kTotalSummaryMaxBytes = 8192;
    constexpr std::size_t kTotalSummaryMaxTokens = 2048;
    constexpr int kMaxSplitDepth = 1;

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

    void stripContextWarning(std::string &content)
    {
        while (true)
        {
            const auto pos = content.find("\n[Context ");
            if (pos == std::string::npos)
                break;
            const auto end = content.find('\n', pos + 1);
            if (end == std::string::npos)
                content.erase(pos);
            else
                content.erase(pos, end - pos);
        }
    }

    Llama::json sanitizeForCompressor(const Llama::json &message)
    {
        Llama::json copy = message;
        if (copy.contains("content") && copy["content"].is_string())
        {
            auto &text = copy["content"].get_ref<std::string &>();
            if (text.size() > kMaxSingleMsgBytes)
            {
                const std::size_t head = kMaxSingleMsgBytes * 2 / 3;
                const std::size_t tail = kMaxSingleMsgBytes / 4;
                text = text.substr(0, head) +
                       "\n...[truncated for compression]...\n" +
                       text.substr(text.size() - tail);
            }
        }
        return copy;
    }

    struct MessageGroup
    {
        std::size_t begin;
        std::size_t end;
        std::size_t bytes;
    };

    std::vector<MessageGroup> collectGroups(
        const std::vector<Llama::json> &history,
        std::size_t start,
        std::size_t limit)
    {
        std::vector<MessageGroup> groups;
        std::size_t i = start;
        while (i < limit)
        {
            std::size_t next = i + 1;
            while (next < history.size() && history[next].at("role") == "tool")
                ++next;
            if (next > limit)
                break;

            std::size_t groupBytes = 0;
            for (std::size_t j = i; j < next; ++j)
                groupBytes += messageBytes(history[j]) + 16;

            groups.push_back({i, next, groupBytes});
            i = next;
        }
        return groups;
    }

    std::vector<Llama::json> packIntoChunks(
        const std::vector<Llama::json> &history,
        const std::vector<MessageGroup> &groups,
        std::size_t groupCount,
        std::size_t currentRequestStart)
    {
        std::vector<Llama::json> chunks;
        auto currentChunk = Llama::json::array();
        std::size_t currentChunkBytes = 0;

        for (std::size_t g = 0; g < groupCount; ++g)
        {
            auto groupJson = Llama::json::array();
            std::size_t sanitizedBytes = 0;

            for (std::size_t i = groups[g].begin; i < groups[g].end; ++i)
            {
                if (i >= currentRequestStart && history[i].at("role") == "user")
                    continue;
                auto clean = sanitizeForCompressor(history[i]);
                sanitizedBytes += clean.dump(-1, ' ', false, Llama::json::error_handler_t::replace).size() + 2;
                groupJson.push_back(std::move(clean));
            }

            if (groupJson.empty())
                continue;

            if (!currentChunk.empty() && currentChunkBytes + sanitizedBytes > kMaxChunkBytes)
            {
                chunks.push_back(std::move(currentChunk));
                currentChunk = Llama::json::array();
                currentChunkBytes = 0;
            }

            for (auto &item : groupJson)
                currentChunk.push_back(std::move(item));
            currentChunkBytes += sanitizedBytes;
        }

        if (!currentChunk.empty())
            chunks.push_back(std::move(currentChunk));

        return chunks;
    }

    ToolResult runCompressorChunk(
        InternalTools &tools,
        const Model &model,
        const Llama::json &chunk,
        std::size_t maxTokens,
        std::size_t maxBytes,
        int depth = 0)
    {
        const auto args = Llama::json{
            {"role", model.role},
            {"model", model.name},
            {"messages", chunk},
            {"maxTokens", maxTokens},
            {"maxBytes", maxBytes}};

        const auto result = tools.execute(
                                     ToolCaller::System,
                                     "compressor",
                                     args.dump(-1, ' ', false, Llama::json::error_handler_t::replace))
                                .get();

        // Dividir o histórico não corrige uma saída vazia ou acima do orçamento.
        if (result.success || result.error == "O compressor retornou uma resposta vazia." ||
            result.error == "O resumo excedeu o orçamento disponível.")
            return result;

        // Se falhar (ex.: timeout/overflow) e ainda houver como dividir o lote, quebra ao meio.
        if (depth >= kMaxSplitDepth || chunk.size() <= 1)
            return result;

        std::size_t split = chunk.size() / 2;
        // Evita cortar no meio de respostas de tool_calls.
        while (split < chunk.size() && chunk[split].at("role") == "tool")
            ++split;
        if (split == chunk.size())
        {
            split = chunk.size() / 2;
            while (split > 0 && chunk[split].at("role") == "tool")
                --split;
        }
        if (split == 0 || split >= chunk.size())
            return result;

        auto left = Llama::json::array();
        auto right = Llama::json::array();
        for (std::size_t i = 0; i < split; ++i)
            left.push_back(chunk[i]);
        for (std::size_t i = split; i < chunk.size(); ++i)
            right.push_back(chunk[i]);

        Log::write("HISTORY", std::format(
                                  "compressor falhou no lote (msgs={}); dividindo em {} + {} (profundidade={})",
                                  chunk.size(), left.size(), right.size(), depth + 1));

        const std::size_t subTokens = std::max<std::size_t>(384, maxTokens / 2);
        const std::size_t subBytes = std::max<std::size_t>(1024, maxBytes / 2);

        const auto leftRes = runCompressorChunk(tools, model, left, subTokens, subBytes, depth + 1);
        if (!leftRes.success)
            return leftRes;

        const auto rightRes = runCompressorChunk(tools, model, right, subTokens, subBytes, depth + 1);
        if (!rightRes.success)
            return rightRes;

        return {true, leftRes.output + "\n\n" + rightRes.output, ""};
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
        return std::format(
            "\n[RUNTIME CONTEXT]\nHost operating system: {}\n"
            "The application appends runtime updates to the conversation. Use the latest date, workspace and audio mode.\n"
            "Tools execute on this host; a remote inference server does not change their filesystem.\n"
            "Absolute external paths are supported by filesystem_read. Workspace restrictions belong to write/build/run operations.\n"
            "Do not invent a different workspace or deny access without attempting the relevant read tool.\n",
            os);
    }
}

void HistoryManager::createHistory(
    ModelRole role, std::string_view thinking)
{
    const std::string systemPrompt = properties.getSystemPrompt(role, thinking) + runtimeContext();

    history.clear();
    activeModel.clear();
    lastRuntimeState.clear();
    currentRequestStart = 1;

    history.push_back({{"role", "system"},
                       {"content", systemPrompt}});
}

void HistoryManager::alterSystemHistory(
    ModelRole role, std::string_view thinking, bool toolsEnabled)
{
    if (history.empty())
        return;

    history[0]["content"] = properties.getSystemPrompt(role, thinking, toolsEnabled) + runtimeContext();
}

void HistoryManager::audioIsActive(bool audio)
{
    const auto hoje = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now());
    const auto workspace = std::filesystem::absolute(Definitions::get_workspace_path())
                               .lexically_normal().generic_u8string();
    const auto state = std::format(
        "[RUNTIME UPDATE]\n[CURRENT DATE UTC] {:%Y-%m-%d}\nWorkspace: {}\nAudio mode: {}",
        hoje, std::string(reinterpret_cast<const char *>(workspace.data()), workspace.size()), audio);
    if (state == lastRuntimeState)
        return;

    auto &last = history.back();
    if (last.at("role") == "user" && last.at("content").is_string())
        last["content"].get_ref<std::string &>() += "\n\n" + state;
    else
        addHistory("user", state);
    lastRuntimeState = state;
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
    // A interface recebe todas as mensagens. Limita só a cópia que volta ao modelo.
    constexpr std::size_t tokenLimit = 16000;
    constexpr std::size_t maxBytes = tokenLimit * 7;
    std::size_t first = messages.size();
    std::size_t bytes = 0;
    while (first > 0 && bytes < maxBytes)
        bytes += messageBytes(messages[--first]) + 1;

    std::string text;
    text.reserve(std::min(bytes, maxBytes));
    for (std::size_t i = first; i < messages.size(); ++i)
    {
        const auto &content = messages[i].at("content").get_ref<const std::string &>();
        auto start = i == first && bytes > maxBytes ? bytes - maxBytes : 0;
        while (start < content.size() && (static_cast<unsigned char>(content[start]) & 0xC0) == 0x80)
            ++start;
        text.append(content, start, std::string::npos);
        text += '\n';
    }

    const auto retained = Llama::recentTextBytes(text, tokenLimit);
    std::size_t remaining = retained;
    std::size_t begin = messages.size();
    while (begin > first)
    {
        const auto size = messageBytes(messages[begin - 1]) + 1;
        if (size > remaining)
            break;
        remaining -= size;
        --begin;
    }
    if (begin > 0 && begin < messages.size() && messages[begin].at("role") == "assistant")
    {
        // Mantém turnos completos sempre que houver uma pergunta na janela.
        while (begin < messages.size() && messages[begin].at("role") == "assistant")
            ++begin;
    }
    if (begin == messages.size() && begin > 0)
    {
        // Uma única resposta pode ser maior que toda a janela.
        auto &content = messages[--begin]["content"].get_ref<std::string &>();
        const auto keep = std::min(content.size(), retained ? retained - 1 : 0);
        auto start = content.size() - keep;
        while (start < content.size() && (static_cast<unsigned char>(content[start]) & 0xC0) == 0x80)
            ++start;
        content.erase(0, start);
    }
    messages.erase(messages.begin(), messages.begin() + begin);
    if (!messages.empty())
        messages.insert(messages.begin(), Llama::json{{"role", "system"}, {"content", ""}});

    history.swap(messages);
    activeModel.clear();
    lastRuntimeState.clear();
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

/*
void HistoryManager::pruneTools()
{
    // Desativada para evitar falsos positivos de erro no modelo e preservar o KV cache.
}
*/

void HistoryManager::prepareContext(const Model &model, const Llama::ordered_json &schemas)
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
    // Emite uma única vez por faixa, sem interromper a tarefa nem repetir o aviso após falha.
    warning.clear();
    if (level > warningLevel)
    {
        if (level == Config::warnAt)
            warning = std::format("\n[Context {}%] Aviso informativo. Continue a tarefa normalmente. "
                                  "Nenhuma ação necessária. Compressão automática aos {}%.", usage(), Config::automaticAt);
        else
            warning = std::format("\n[Context {}%] {} Registre o progresso, os testes e as pendências. "
                                  "Chame compressContext sozinha com {{}} e retome a tarefa do ponto registrado. "
                                  "Compressão automática aos {}%.", usage(),
                                  level == Config::urgentAt
                                      ? "Comprima o contexto assim que concluir a operação em andamento."
                                      : "É aconselhável comprimir o contexto ao concluir a etapa atual.",
                                  Config::automaticAt);
        Log::write("HISTORY", std::format("aviso={}%", level));
        warningLevel = level;
    }
    else if (!level)
        warningLevel = 0;
}

void HistoryManager::recoverOverflow(const Model &model, std::size_t serverContext)
{
    capacity = serverContext;
    measuredTokens = std::max(capacity, usedTokens());
    measuredBytes = contextBytes();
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
    const auto bytes = contextBytes();
    const auto estimate = [&](std::size_t size)
    {
        return (measuredTokens && bytes) ? size * before / bytes : size * 2 / 7;
    };

    const std::size_t limit = std::min(seenMessages, history.size());
    const auto groups = collectGroups(history, 1, limit);
    if (groups.empty())
        return {false, "", "Não há histórico antigo disponível para compressão."};

    // Preserva os últimos 40% do contexto máximo (mais recentes) intactos.
    const std::size_t keepBudget = capacity * kKeepRecentPercent / 100;
    std::size_t retainedTokens = estimate(schemaBytes + messageBytes(history.front()) + 16) + kTotalSummaryMaxTokens;
    for (std::size_t i = limit; i < history.size(); ++i)
        retainedTokens += estimate(messageBytes(history[i]) + 16);

    // Caminha do mais recente para o mais antigo para descobrir quantos grupos finais manter.
    std::size_t compressGroupCount = groups.size();
    while (compressGroupCount > 0)
    {
        const std::size_t groupTokens = estimate(groups[compressGroupCount - 1].bytes);
        if (retainedTokens + groupTokens > keepBudget)
            break;
        retainedTokens += groupTokens;
        --compressGroupCount;
    }

    // Se a chamada foi voluntária e tudo coube nos 40%, ainda permite comprimir a fatia padrão se houver margem.
    if (compressGroupCount == 0)
    {
        if (automatic)
            return {false, "", "O histórico já está dentro da janela recente de 40%."};
        return {false, "", "Não há histórico antigo além dos últimos 40% para comprimir."};
    }

    std::size_t selected = 0;
    for (std::size_t g = 0; g < compressGroupCount; ++g)
        selected += estimate(groups[g].bytes);

    auto chunks = packIntoChunks(history, groups, compressGroupCount, currentRequestStart);
    if (automatic || !chunks.empty())
        checkpoint();
    if (chunks.empty())
        return {false, "", "Não há histórico antigo disponível para compressão."};

    Log::write("HISTORY", std::format(
                              "compressão iniciada | modelo={} chunks={} tokens_selecionados={} meta_restante<=40%",
                              model.name, chunks.size(), selected));

    const std::size_t chunkCount = chunks.size();
    const std::size_t perChunkBytes = std::max<std::size_t>(1024, kTotalSummaryMaxBytes / chunkCount);
    const std::size_t perChunkTokens = std::max<std::size_t>(384, kTotalSummaryMaxTokens / chunkCount);

    std::string fallbackReason;
    std::string recap = "Conversation recap (historical context):\n";
    for (std::size_t idx = 0; idx < chunkCount; ++idx)
    {
        const auto part = runCompressorChunk(tools, model, chunks[idx], perChunkTokens, perChunkBytes);
        if (!part.success)
        {
            if (!automatic)
                return part;
            fallbackReason = part.error.empty() ? "Falha no compressor." : part.error;
            break;
        }

        if (chunkCount > 1)
            recap += std::format("\n[Part {}/{}]\n", idx + 1, chunkCount);
        recap += part.output;
        if (!recap.empty() && recap.back() != '\n')
            recap += '\n';
    }

    if (fallbackReason.empty() && estimate(recap.size() + 16) >= selected)
    {
        if (!automatic)
            return {false, "", "O resumo não reduziu o contexto."};
        fallbackReason = "O resumo não reduziu o contexto.";
    }

    if (!fallbackReason.empty())
    {
        Log::write("HISTORY", "fallback local sem resumo | " + fallbackReason);
        // Sem resumo, a reserva pode manter mais grupos recentes inteiros.
        retainedTokens -= kTotalSummaryMaxTokens;
        while (compressGroupCount > 0)
        {
            const auto tokens = estimate(groups[compressGroupCount - 1].bytes);
            if (retainedTokens + tokens > keepBudget)
                break;
            retainedTokens += tokens;
            --compressGroupCount;
        }
    }

    const std::size_t end = compressGroupCount ? groups[compressGroupCount - 1].end : 1;

    std::vector<Llama::json> compressed;
    auto sysMsg = history.front();
    stripContextWarning(sysMsg["content"].get_ref<std::string &>());
    compressed.push_back(std::move(sysMsg));
    if (fallbackReason.empty())
        compressed.push_back({{"role", "user"}, {"content", recap}});

    const auto nextRequestStart =
        compressed.size() + (currentRequestStart > end ? currentRequestStart - end : 0);

    for (std::size_t i = std::min(currentRequestStart, end); i < history.size(); ++i)
    {
        if (i >= end || history[i].at("role") == "user")
            compressed.push_back(history[i]);
    }

    const std::size_t unseenCount = history.size() > seenMessages ? (history.size() - seenMessages) : 0;
    seenMessages = compressed.size() > unseenCount ? (compressed.size() - unseenCount) : 1;
    history.swap(compressed);
    lastRuntimeState.clear();
    currentRequestStart = nextRequestStart;
    warningLevel = 0;
    warning.clear();

    Log::write("HISTORY", std::format(
                              "compressão={} modelo={} chunks={} tokens_antes={} tokens_depois={} uso_depois={}%",
                              automatic ? "automática" : "voluntária",
                              model.name,
                              chunkCount,
                              before,
                              usedTokens(),
                              usedTokens() * 100 / capacity));

    return {true, "Context compressed. Resume the current task.", ""};
}

const std::vector<Llama::json> &
HistoryManager::getHistory() const
{
    return history;
}