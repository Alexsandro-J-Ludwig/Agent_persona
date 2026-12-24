#ifndef AGENTCONFIG_H
#define AGENTCONFIG_H

#include <cstddef>
#include <string>
#include "src/configs/models/models.h"
#include "instructionsLoader.h"

namespace Config
{
  struct Properties
  {
    Properties() {}
    static constexpr std::size_t max_rounds = 128;
    static constexpr std::size_t max_bytes = 64 * 8192;
    // ------ Experiment: bypass lazy tool-group activation. ------
    static constexpr bool expose_all_tools = true;

    std::string getSystemPrompt(ModelRole role, std::string_view thinking, bool toolsEnabled) const
    {
      const auto &base = getSystemPrompt(role, thinking);
      const std::string mode = expose_all_tools
          ? "\nAll model tools are supplied from the first round. Call them directly. "
            "No group activation is required and listToolGroup is not exposed. "
            "An explicitly disabled tool remains unavailable.\n"
          : "\nTool groups are activated lazily. Use listToolGroup to enable a missing "
            "group, wait for its result, then call the newly available tool.\n";
      return base + loadInstruction(Instruction::Evidence) +
             (toolsEnabled ? mode + loadInstruction(Instruction::Tools) : "") +
             loadInstruction(Instruction::Delivery);
    }

    std::string getSystemPrompt(
        ModelRole role,
        std::string_view thinking) const
    {
      if (role == ModelRole::Agent)
        return loadInstruction(thinking != "off" ? Instruction::AgentThinking : Instruction::Agent);

      if (role == ModelRole::Coder)
        return loadInstruction(Instruction::Coder);

      return loadInstruction(thinking != "off" ? Instruction::ThinkDeep : Instruction::Think);
    }
  };

}

#endif
