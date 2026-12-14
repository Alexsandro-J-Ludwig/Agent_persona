#pragma once

#include <string>

// Compartilha o registro da discussão com uma janela independente de leitura.
namespace AgoraTerminal
{
    void iniciar(const std::string &topico);
    void registrar(const std::string &texto);
    void encerrar();
    bool disponivel();
    bool abrir();
    int executarLeitor(const std::string &arquivo);
}
