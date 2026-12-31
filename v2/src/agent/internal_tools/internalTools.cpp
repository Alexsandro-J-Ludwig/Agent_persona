#include "internalTools.h"
#include "src/logging/logger.h"
#include "tool_schemas.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <future>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace
{
    constexpr const char *ARG_ERROR_PREFIX = "Invalid arguments";

    bool isArgumentError(const std::string &error)
    {
        return error.find("json.exception") != std::string::npos ||
               error.rfind(ARG_ERROR_PREFIX, 0) == 0;
    }

    std::future<ToolResult> readyResult(ToolResult result)
    {
        return std::async(std::launch::deferred,
                          [r = std::move(result)]() mutable
                          { return r; });
    }
}

bool InternalTools::isToolActive(std::string_view tool) const
{
    if (tool == "listToolGroup" && !Config::Properties::expose_all_tools)
        return true;

    std::lock_guard lock(groupsMtx_);

    if (disabledTools_.count(std::string(tool)))
        return false;

    // ------ The experiment exposes only model schemas, never system helpers. ------
    if (Config::Properties::expose_all_tools)
    {
        if (tool == "listToolGroup")
            return false;
        for (const auto &schema : ToolSchemas::all())
            if (schema.at("function").at("name").get<std::string>() == tool)
                return true;
        return false;
    }

    // Ferramentas iniciais não precisam pertencer a um grupo habilitado.
    for (const auto &schema : ToolSchemas::initial())
        if (schema.at("function").at("name").get<std::string>() == tool)
            return true;

    for (const auto &g : ToolSchemas::groups())
        if (activeGroups_.count(g.name))
            for (const auto &t : g.tools)
                if (t.at("function").at("name").get<std::string>() == tool)
                    return true;

    return false;
}

nlohmann::ordered_json InternalTools::getSchema() const
{
    nlohmann::ordered_json schema = nlohmann::ordered_json::array();
    if (Config::Properties::expose_all_tools)
    {
        for (const auto &tool : ToolSchemas::all())
            if (isToolActive(tool.at("function").at("name").get<std::string>()))
                schema.push_back(tool);
        return schema;
    }
    for (const auto &tool : ToolSchemas::initial())
        if (isToolActive(tool.at("function").at("name").get<std::string>()))
            schema.push_back(tool);

    std::unordered_set<std::string> active;
    {
        std::lock_guard<std::mutex> lock(groupsMtx_);
        active = activeGroups_;
    }

    for (const auto &group : ToolSchemas::groups())
    {
        if (!active.contains(group.name))
            continue;

        for (const auto &tool : group.tools)
        {
            const std::string name = tool.at("function").at("name").get<std::string>();
            if (isToolActive(name))
                schema.push_back(tool);
        }
    }

    return schema;
}

void InternalTools::disableGroup(const std::string &group)
{
    std::lock_guard lock(groupsMtx_);
    activeGroups_.erase(group);
}

void InternalTools::setToolEnabled(const std::string &tool, bool enabled)
{
    std::lock_guard lock(groupsMtx_);
    if (enabled)
        disabledTools_.erase(tool);
    else
        disabledTools_.insert(tool);
}

std::future<ToolResult> InternalTools::execute(
    ToolCaller caller,
    std::string_view name,
    const std::string &arguments)
{
    if (caller == ToolCaller::System)
        Log::write("TOOLS", "Chamada do sistema: " + std::string(name));
    for (const auto &tool : TOOLS)
    {
        if (name != tool.name)
            continue;

        if (tool.caller != caller)
            return readyResult({false, "", "UNAUTHORIZED: Ferramenta não autorizada"});

        if (caller == ToolCaller::Model && !isToolActive(name))
            return readyResult({false, "",
                                Config::Properties::expose_all_tools
                                    ? "TOOL_DISABLED: Tool unavailable or explicitly disabled."
                                    : "TOOL_DISABLED: Tool not enabled. Call listToolGroup to enable its group first."});

        return std::async(
            std::launch::async,
            [this, handler = tool.handler,
             args = arguments, toolName = std::string(tool.name), caller]() -> ToolResult
            {
                if (caller == ToolCaller::Model && llama.stopRequested())
                    return {false, "", "CANCELLED: Ferramenta interrompida antes de executar."};

                ToolResult result = (this->*handler)(args);

                if (!result.success && isArgumentError(result.error))
                {
                    result.error = "INVALID_ARGUMENT: Invalid arguments for '" + toolName +
                                   "'. Expected parameters: " + parametersOf(toolName) +
                                   ". Details: " + result.error;
                }

                if (!result.success && caller == ToolCaller::Model)
                {
                    const auto colon = result.error.find(':');
                    const auto prefix = result.error.substr(0, colon);
                    if (colon == std::string::npos || prefix.empty() || prefix.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_") != std::string::npos)
                        result.error = "TOOL_FAILED: " + result.error;
                }
                if (caller == ToolCaller::System)
                    Log::write("TOOLS", toolName + (result.success ? " | sucesso" : " | erro: " + result.error));
                return result;
            });
    }

    return readyResult({false, "", "UNKNOWN_TOOL: Ferramenta não encontrada"});
}

std::string InternalTools::parametersOf(const std::string &toolName) const
{
    for (const auto &schema : ToolSchemas::all())
    {
        const auto &fn = schema.at("function");

        if (fn.at("name") != toolName)
            continue;

        std::string out;
        for (const auto &[param, _] : fn.at("parameters").at("properties").items())
        {
            if (!out.empty())
                out += ", ";
            out += param;
        }
        return out;
    }

    return "";
}
