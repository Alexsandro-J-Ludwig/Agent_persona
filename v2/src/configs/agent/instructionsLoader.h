#ifndef INSTRUCTIONS_LOADER_H
#define INSTRUCTIONS_LOADER_H

#include <string>

namespace Config
{
    enum class Instruction
    {
        Agent,
        AgentThinking,
        Coder,
        Think,
        ThinkDeep,
        Evidence,
        Tools,
        Delivery
    };

    std::string loadInstruction(Instruction instruction);
}

#endif
