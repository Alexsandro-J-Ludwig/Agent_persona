#ifndef AGENTORCHESTRATOR_H
#define AGENTORCHESTRATOR_H

#include "src/AI_motor/llama.h"
#include "src/configs/models/models.h"
#include "src/agent/routing/router.h"
#include "src/agent/history/historyManager.h"
#include "src/agent/internal_tools/internalTools.h"
#include <tuple>
#include <optional>
#include <deque>
#include "coderBudget.h"
#include "src/agent/orchestrator/speach/speach.h"
#include "src/agent/tasks/taskManager.hpp"

using ToolCallback = std::function<void(const std::string &, const ToolResult &)>;

struct RequestModel
{
    std::string model = "";
    std::string cognition = "";
    std::string prompt = "";
};

class Orquestrador
{
private:
    Llama llama;
    InternalTools tools;
    Router router;
    HistoryManager manager;
    Speach speech;
    TaskManager taskManager{tools};

    std::mutex pendingMutex;
    std::deque<Request> pending;
    std::stop_source stopSource;
    bool busy = false;
    bool stopping = false;
    std::string activePrompt;
    std::optional<std::pair<ModelRole, std::string>> transferred;
    int recoveries = 0;
    bool manualCompressionFailed = false;
    nlohmann::json executedTools = nlohmann::json::array();
    CoderBudget coderBudget;
    std::size_t toolSuccesses = 0;
    std::size_t toolFailures = 0;
    std::vector<std::string> completedActions;
    ChatResult streamWithContextRecovery(
        const Model &model,
        const std::function<ChatResult(const std::vector<Llama::json> &)> &stream,
        const std::string &visibleText);

public:
    Orquestrador();

    std::string run(
        const std::string &prompt,
        ModelRole role,
        std::string thinking,
        bool audio,
        Llama::StreamCallback onChunk,
        Llama::ThinkCallback thinkChunk,
        ToolCallback onTool = {},
        const std::vector<Attachment> &attachments = {});

    std::tuple<ModelRole, std::string, bool, std::string> selectModel(
        const RequestModel &request);

    bool submit(const Request &request);
    bool requestStop();
    bool stopRequested();
    std::stop_token stopToken();
    std::optional<Request> takePriority(ModelRole &role, std::string &thinking);
    void applyPriority(const Request &request);
    void recordInterruption(const std::string &message);
    std::string stopSummary() const;
    bool isBusy();
    void restoreHistory(std::vector<Llama::json> messages);
    bool hasPendingOrRelease();
    void release();
    void interruptSpeech();

    void setAudioEnabled(bool enabled);
    void setToolEnabled(const std::string &name, bool enabled);
    // ====== OBSERVADOR GENÉRICO DA FILA DE FALA ======
    void setSpeechCallback(Speach::Speaker callback);
};

#endif
