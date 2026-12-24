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

    void compressIfNeeded(ModelRole role);
    void forceCompression(std::size_t serverContext, bool summarize = true);

    const std::vector<Llama::json> &getHistory() const;

private:
    InternalTools &tools;

    enum class Compression { Normal, ForcedSummary, ForcedCut };
    void compressor(std::size_t end, std::size_t limit, Compression mode = Compression::Normal);
    std::size_t estimateChars() const;

    std::vector<Llama::json> history;
    std::size_t currentRequestStart = 1;
    const Config::Properties properties;
};

#endif
