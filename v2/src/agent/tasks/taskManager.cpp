#include "taskManager.hpp"
#include "src/logging/logger.h"

#include <future>
#include <vector>
#include <string>
#include <utility>

void TaskManager::toolCalling(const nlohmann::json &toolCalls,
                              const OnToolResult &onResult,
                              const std::function<void(const std::string &, const std::string &)> &onStart)
{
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

            Log::write("TOOLS", "Chamada: " + name + " | id=" + call.value("id", std::string{}));
            if (onStart)
                onStart(name, call.value("id", std::string{}));
            pending.push_back({name, call.value("id", std::string{}), tools.execute(ToolCaller::Model, name, args)});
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
