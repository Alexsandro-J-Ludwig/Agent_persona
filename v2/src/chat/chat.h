#ifndef CHAT_H
#define CHAT_H

#include "src/agent/orchestrator/agentOrchestrator.h"
#include "src/agent/memory/memory.h"
#include "src/terminal/terminal.h"

// A interface de terminal continua atendendo ao controlador de chat existente.
using IChatView = TerminalDisplay;

#include <optional>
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

    void sendMessage(const std::string &prompt);

public:
    explicit Chat(IChatView &view) : terminal(view) {}
    void run();
};

#endif
