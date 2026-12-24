#ifndef CONTEXTCONFIG_H
#define CONTEXTCONFIG_H

#include <src/configs/models/models.h>

#include <cstddef>
#include <stdexcept>

namespace Config
{
    // A biblioteca de modelos é consultada em tempo de execução.
    inline std::size_t agentContextTokens() { return getModel(ModelRole::Agent).num_ctx; }
    inline std::size_t coderContextTokens() { return getModel(ModelRole::Coder).num_ctx; }
    inline std::size_t thinkContextTokens() { return getModel(ModelRole::Think).num_ctx; }

    inline std::size_t compressionThreshold(std::size_t contextTokens)
    {
        // Calcula 70% em inteiros, preservando o resto e evitando overflow.
        return (contextTokens / 10) * 7 + (contextTokens % 10) * 7 / 10;
    }

    inline std::size_t agentCompressionTokens() { return compressionThreshold(agentContextTokens()); }
    inline std::size_t coderCompressionTokens() { return compressionThreshold(coderContextTokens()); }
    inline std::size_t thinkCompressionTokens() { return compressionThreshold(thinkContextTokens()); }

    inline std::size_t compressionTokens(ModelRole role)
    {
        switch (role)
        {
        case ModelRole::Agent: return agentCompressionTokens();
        case ModelRole::Coder: return coderCompressionTokens();
        case ModelRole::Think: return thinkCompressionTokens();
        default: throw std::invalid_argument("O modelo selecionado não possui contexto de chat.");
        }
    }
}

#endif // CONTEXTCONFIG_H
