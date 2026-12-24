#pragma once

#include "src/AI_motor/llama.h"

// Gera uma resposta enquanto publica seus fragmentos no terminal da Ágora.
std::string gerarFalaAgora(Llama &llama, const Model &model,
                          const std::string &prompt, const std::string &participante,
                          std::string_view thinking = "off");
