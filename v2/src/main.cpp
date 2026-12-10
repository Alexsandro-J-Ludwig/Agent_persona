#include "./src/chat/chat.h"
#include "src/agent/memory/memory.h"
#include "src/agent/internal_tools/internalTools.h"
#include <fstream>
#include <iostream>
#include "src/logging/logger.h"

int main()
{
    Log::file.open("logs.log", std::ios::app);
    if (!Log::file)
    {
        std::cerr << "Não foi possível abrir logs.log\n";
        return 1;
    }
    Log::SystemBuffer systemLog;
    std::streambuf *old_cerr = std::cerr.rdbuf(&systemLog);
    Log::write("SYSTEM", "Aplicação iniciada.");

    InternalTools tools;

    if (!Memory::instance().initialize(tools))
    {
        std::cerr.rdbuf(old_cerr);
        std::cerr << "Falha ao iniciar a memória. Veja logs.log\n";
        return 1;
    }

    {
        Chat chat;
        chat.run();
    }
    Log::write("SYSTEM", "Aplicação encerrada.");
    std::cerr.rdbuf(old_cerr);

    return 0;
}
