#ifndef HISTORYMANAGER_H
#define HISTORYMANAGER_H

#include "src/AI_motor/llama.h"
#include "src/configs/agent/agentconfig.h"
#include "src/agent/internal_tools/internalTools.h"
#include <vector>
#include <string>
#include <format>
#include <chrono>

// class InternalTools;

class HistoryManager
{
public:
    explicit HistoryManager(InternalTools &tools) : tools(tools) {}

    void createHistory(ModelRole role, std::string_view thinking);
    void alterSystemHistory(ModelRole role, std::string_view thinking, bool toolsEnabled = true);
    void audioIsActive(bool audio);
    void stripOldThinking();
    void beginRequest();
    void addUserMessage(const Request &request);
    void restoreHistory(std::vector<Llama::json> messages);

    void addHistory(const std::string &role,
                    const std::string &message,
                    const Llama::json &tool_calls = Llama::json::array(),
                    const std::string &tool_name = "",
                    const std::string &think = "",
                    const std::string &tool_call_id = "");

    void prepareContext(const Model &model, const Llama::ordered_json &schemas);
    std::string_view contextWarning() const { return warning; }
    std::size_t contextUsagePercent() const { return capacity ? usedTokens() * 100 / capacity : 0; }
    void recoverOverflow(const Model &model, std::size_t serverContext);
    void recordUsage(const ChatResult &result);
    ToolResult compressContext(const Model &model, bool automatic = false);
    void checkpoint() const;

    const std::vector<Llama::json> &getHistory() const;

private:
    InternalTools &tools;

    std::size_t contextBytes() const;
    std::size_t usedTokens() const;
    //void pruneTools();
    std::string activeModel;
    std::string lastRuntimeState;
    std::size_t capacity = 0;
    std::size_t configuredCapacity = 0;
    std::size_t schemaBytes = 0;
    std::size_t measuredBytes = 0;
    std::size_t measuredTokens = 0;
    std::size_t seenMessages = 0;
    int warningLevel = 0;
    std::string warning;

    std::vector<Llama::json> history;
    std::size_t currentRequestStart = 1;
    const Config::Properties properties;
};

#endif
