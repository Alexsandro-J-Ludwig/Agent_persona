#include "./src/chat/chat.h"
#include "src/agent/memory/memory.h"
#include "src/agent/internal_tools/internalTools.h"
#include <fstream>
#include <iostream>
#include "src/logging/logger.h"
#include "src/agent/internal_tools/impl/meta/agora/agoraTerminal.hpp"
#ifdef _WIN32
#include "src/winUI/winUI.hpp"
#else
#include "src/chat/terminalChatView.hpp"
#endif

int main(int argc, char **argv)
{
    // Abre o terminal para Agora
    if (argc == 3 && std::string(argv[1]) == "--agora-leitor")
        return AgoraTerminal::executarLeitor(argv[2]);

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

    // Inicializa a instancia de memória
    if (!Memory::instance().initialize(tools))
    {
        std::cerr.rdbuf(old_cerr);
        std::cerr << "Falha ao iniciar a memória. Veja logs.log\n";
        return 1;
    }

    // Escolhe a interface de acordo com o sistema operacional.
    #ifdef _WIN32
    WinUiView view;
    Chat chat(view);
    chat.run();
#else
    {
        TerminalDisplay terminal;
        TerminalChatView view(terminal);
        Chat chat(view);
        chat.run();
    }
#endif
    Log::write("SYSTEM", "Aplicação encerrada.");
    std::cerr.rdbuf(old_cerr);

    return 0;
}
