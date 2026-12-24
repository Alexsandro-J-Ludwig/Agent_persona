#ifndef CONTEXTCONFIG_H
#define CONTEXTCONFIG_H

#include <src/configs/models/models.h>

#include <cstddef>
#include <stdexcept>

namespace Config
{
    inline constexpr int pruneAt = 40;
    inline constexpr int warnAt = 70;
    inline constexpr int requireAt = 80;
    inline constexpr int urgentAt = 90;
    inline constexpr int automaticAt = 95;

    inline std::size_t agentContextTokens() { return getModel(ModelRole::Agent).num_ctx; }
    inline std::size_t coderContextTokens() { return getModel(ModelRole::Coder).num_ctx; }
    inline std::size_t thinkContextTokens() { return getModel(ModelRole::Think).num_ctx; }

    inline std::size_t compressionThreshold(std::size_t contextTokens)
    {
        return (contextTokens / 100) * warnAt + (contextTokens % 100) * warnAt / 100;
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

    inline int compressionShare(int usage)
    {
        if (usage >= automaticAt)
            return 65;
        if (usage >= urgentAt)
            return 60;
        if (usage >= requireAt)
            return 50;
        return 40;
    }
}
#endif // CONTEXTCONFIG_H
