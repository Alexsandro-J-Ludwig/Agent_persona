#ifndef CONTEXTCONFIG_H
#define CONTEXTCONFIG_H

#include <cstddef>

namespace Config
{
    inline constexpr std::size_t agentContextTokens = 1024 * 1024;
    inline constexpr std::size_t agentCompressionTokens = 512 * 1024;
}

#endif // CONTEXTCONFIG_H
