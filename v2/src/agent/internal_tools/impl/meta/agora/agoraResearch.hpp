#pragma once

#include "internalTools.h"

// Pesquisa e sintetiza fontes para o participante pesquisador.
std::string runResearch(Llama &llama, InternalTools *tools, const std::string &request);
