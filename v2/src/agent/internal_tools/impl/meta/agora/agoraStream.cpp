#include "agoraStream.hpp"
#include "src/agent/orchestrator/coderBudget.h"
#include "agoraTerminal.hpp"

std::string gerarFalaAgora(Llama &llama, const Model &model,
                          const std::string &prompt, const std::string &participante,
                          std::string_view thinking)
{
    enum class Etapa { Nenhuma, Raciocinio, Resposta };
    Etapa etapa = Etapa::Nenhuma;

    // Raciocínio e resposta são mensagens independentes no visualizador.
    auto publicar = [&](Etapa novaEtapa, const std::string &fragmento)
    {
        if (etapa != novaEtapa)
        {
            if (etapa != Etapa::Nenhuma)
                AgoraTerminal::terminarFala();
            AgoraTerminal::iniciarFala(participante +
                (novaEtapa == Etapa::Raciocinio ? " — raciocínio" : ""));
            etapa = novaEtapa;
        }
        AgoraTerminal::registrarFragmento(fragmento);
    };

    try
    {
        const auto resultado = llama.chatStream(
            model, {{{"role", "user"}, {"content", prompt}}},
            [&](const std::string &texto) { publicar(Etapa::Resposta, texto); },
            [&](const std::string &texto) { publicar(Etapa::Raciocinio, texto); },
            thinking, Llama::ordered_json::array(), CoderBudget{}.tokens(thinking, false, model.role));
        if (etapa != Etapa::Nenhuma)
            AgoraTerminal::terminarFala();
        return resultado.response;
    }
    catch (...)
    {
        if (etapa != Etapa::Nenhuma)
            AgoraTerminal::terminarFala();
        throw;
    }
}
