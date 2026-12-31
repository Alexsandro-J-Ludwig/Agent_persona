#include "taskManager.hpp"
#include "src/logging/logger.h"

#include <future>
#include <vector>
#include <string>
#include <utility>

namespace
{
    std::size_t readFileBudget(const nlohmann::json &calls, std::size_t budget)
    {
        const auto perRead = ToolHistory::tokenBudget("readFile");
        for (const auto &call : calls)
        {
            if (!call.contains("function") || !call["function"].contains("name") ||
                !call["function"]["name"].is_string())
                continue;

            const auto &name = call["function"]["name"].get_ref<const std::string &>();
            if (name == "readFile")
                continue;

            // Reserve o teto da outra ferramenta ou uma leitura para saídas sem teto individual.
            const auto other = ToolHistory::tokenBudget(name);
            budget -= std::min(budget, other ? other : perRead);
        }
        return budget;
    }

    void logReadAttempt(const std::string &id, const nlohmann::json &parsed, const char *status)
    {
        const auto bound = [&](const char *key, const std::string &fallback) -> std::string
        {
            if (!parsed.is_object()) return "inválido";
            if (!parsed.contains(key)) return fallback;
            return parsed[key].is_number_integer() ? parsed[key].dump() : "inválido";
        };
        const auto path = parsed.contains("filePath") && parsed["filePath"].is_string()
                              ? parsed["filePath"].dump() : "inválido";
        Log::write("READ", std::format("id={} filePath={} init={} ends={} max_tokens={} status={}",
            nlohmann::json(id).dump(), path, bound("init", "1"), bound("ends", "EOF"),
            bound("max_tokens", std::to_string(ToolHistory::maxReadTokens)), status));
    }
}

void TaskManager::toolCalling(const nlohmann::json &toolCalls,
                              const OnToolResult &onResult,
                              const std::function<void(const std::string &, const std::string &)> &onStart,
                              std::size_t historyBudget)
{
    auto remaining = readFileBudget(toolCalls, historyBudget);
    std::size_t reads = 0;
    bool reportedLimit = false;
    std::vector<PendingTool> pending;
    pending.reserve(toolCalls.size());

    for (const auto &call : toolCalls)
    {
        std::string name = "desconhecida";

        try
        {
            const auto &fn = call.at("function");
            name = fn.at("name").get<std::string>();

            std::string args = "{}";

            if (fn.contains("arguments"))
            {
                args = fn.at("arguments").is_string()
                           ? fn.at("arguments").get<std::string>()
                           : fn.at("arguments").dump();
            }

            const auto id = call.value("id", std::string{});
            Log::write("TOOLS", "Chamada: " + name + " | id=" + id);
            if (name == "readFile")
            {
                const auto parsed = nlohmann::json::parse(args, nullptr, false);
                const auto tokens = ToolHistory::readFileTokens(parsed);
                if (!tokens)
                {
                    logReadAttempt(id, parsed, "inválida");
                    pending.push_back({name, id, std::async(std::launch::deferred, []
                    {
                        return ToolResult{false, "", "INVALID_ARGUMENT: max_tokens must be an integer from 128 to 4096."};
                    })});
                    continue;
                }
                // A primeira leitura pode receber uma prévia menor se o contexto estiver cheio.
                const bool deferred = reads >= 4 || (reads > 0 && tokens > remaining);
                logReadAttempt(id, parsed, deferred ? "adiada" : "solicitada");
                if (deferred)
                {
                    // Preserve a ordem e o id da resposta sem abrir o arquivo nem iniciar uma thread.
                    const bool firstDeferred = !reportedLimit;
                    reportedLimit = true;
                    pending.push_back({name, id, std::async(std::launch::deferred, [firstDeferred]
                    {
                        if (!firstDeferred)
                            return ToolResult{false, "", "READ_LIMIT: Not read."};
                        return ToolResult{false, "", "READ_LIMIT: Not read. At most 4 reads within the shared budget. Request only needed ranges next round."};
                    })});
                    continue;
                }
                ++reads;
                remaining -= std::min(remaining, tokens);
            }
            if (onStart)
                onStart(name, id);
            pending.push_back({name, id, tools.execute(ToolCaller::Model, name, args)});
        }
        catch (const std::exception &e)
        {
            Log::write("TOOLS", "Erro ao preparar " + name + ": " + e.what());
            if (onResult)
                onResult(name, call.value("id", std::string{}), {false, "", e.what()});
        }
    }

    for (auto &task : pending)
    {
        ToolResult result;
        try
        {
            result = task.future.get();
        }
        catch (const std::exception &e)
        {
            result = {false, "", e.what()};
        }

        if (onResult)
            onResult(task.name, task.id, result);
        Log::write("TOOLS", task.name + " | id=" + task.id +
                   (result.success ? " | sucesso" : " | erro: " + result.error));
    }
}
