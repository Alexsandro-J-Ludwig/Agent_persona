#include "modelInstructions.h"
#include "instructionsLoader.h"

#ifdef _WIN32
#define INSTRUCTION_EXPORT __declspec(dllexport)
#else
#define INSTRUCTION_EXPORT __attribute__((visibility("default")))
#endif

extern "C" INSTRUCTION_EXPORT const char *getInstructionExport(Config::Instruction instruction)
{
    using Config::Instruction;
    using namespace Config::Prompts;
    switch (instruction)
    {
    case Instruction::Agent: return agent;
    case Instruction::AgentThinking: return agentThinking;
    case Instruction::Coder: return coder;
    case Instruction::Think: return think;
    case Instruction::ThinkDeep: return thinkDeep;
    case Instruction::Evidence: return evidence;
    case Instruction::Tools: return tools;
    case Instruction::Delivery: return delivery;
    default: return nullptr;
    }
}
