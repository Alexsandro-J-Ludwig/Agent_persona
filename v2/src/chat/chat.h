#ifndef CHAT_H
#define CHAT_H

#include "src/agent/orchestrator/agentOrchestrator.h"
#include "src/agent/memory/memory.h"
#include "src/chat/iChatView.hpp"

#include <optional>
#include <mutex>
#include <string>
#include <thread>
#include <cstdint>

class Chat
{
private:
    IChatView &terminal;
    Orquestrador orquestrador;
    Memory &memory = Memory::instance();

    int32_t chatID = 0;

    std::thread ai_thread;
    std::mutex workerMutex;

    void onSend(const std::string &cognition, const std::string &model,
                const std::string &prompt, std::vector<Attachment> attachments);
    void sendMessage(const Request &request);
    nlohmann::json chatControl(const std::string &action, int32_t id);

public:
    explicit Chat(IChatView &view) : terminal(view) {}
    void run();
};

#endif
