#ifndef AGENTORCHESTRATOR_H
#define AGENTORCHESTRATOR_H

#include "src/AI_motor/llama.h"
#include "src/configs/models/models.h"
#include "src/agent/routing/router.h"
#include "src/agent/history/historyManager.h"
#include "src/agent/internal_tools/internalTools.h"
#include <tuple>
#include "src/agent/orchestrator/speach/speach.h"
#include "src/agent/tasks/taskManager.hpp"

using ToolCallback = std::function<void(const std::string &, const ToolResult &)>;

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
    std::deque<std::string> pending;
    bool busy = false;
    std::vector<std::string> drainPending();

public:
    Orquestrador();

    std::string run(
        const std::string &prompt,
        ModelRole role,
        bool thinking,
        bool audio,
        Llama::StreamCallback onChunk,
        Llama::ThinkCallback thinkChunk,
        ToolCallback onTool = {});

    std::tuple<ModelRole, bool, bool, std::string> selectModel(
        const std::string &prompt);

    bool submit(const std::string &msg);
    bool hasPendingOrRelease();
    void release();
    void interruptSpeech();

    void setAudioEnabled(bool enabled);
    void setToolEnabled(const std::string &name, bool enabled);
    // ====== OBSERVADOR GENÉRICO DA FILA DE FALA ======
    void setSpeechCallback(Speach::Speaker callback);
};

#endif
