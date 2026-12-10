#ifndef AGENTCONFIG_H
#define AGENTCONFIG_H

#include <cstddef>
#include <string>
#include "models.h"
#include "modelInstructions.h"

namespace Config
{
  struct Properties
  {
    static constexpr std::size_t max_rounds = 128;
    static constexpr std::size_t max_bytes = 64 * 8192;
    // ------ Experiment: bypass lazy tool-group activation. ------
    static constexpr bool expose_all_tools = true;

    std::string agent_fast = Prompts::agent;

    // Agent - Thinking ON
    std::string agent_think = Prompts::agentThinking;

    // Coder - prompt único para tarefas de programação.
    std::string coder = Prompts::coder;

    // Think - Thinking OFF
    std::string think_fast = Prompts::think;

    // Think - Thinking ON
    std::string think_deep = Prompts::thinkDeep;

    std::string tool_instructions = Prompts::tools;

    // ====== CONTRATO COMUM DE ENTREGA DE CÓDIGO ======
    std::string code_delivery = Prompts::delivery;

    std::string getSystemPrompt(ModelRole role, bool thinking, bool toolsEnabled) const
    {
      const auto &base = getSystemPrompt(role, thinking);
      const std::string mode = expose_all_tools
          ? "\nAll model tools are supplied from the first round. Call them directly. "
            "No group activation is required and listToolGroup is not exposed. "
            "An explicitly disabled tool remains unavailable.\n"
          : "\nTool groups are activated lazily. Use listToolGroup to enable a missing "
            "group, wait for its result, then call the newly available tool.\n";
      return base + Prompts::evidence + (toolsEnabled ? mode + tool_instructions : "") + code_delivery;
    }

    const std::string &getSystemPrompt(
        ModelRole role,
        bool thinking) const
    {
      if (role == ModelRole::Agent)
        return thinking ? agent_think : agent_fast;

      if (role == ModelRole::Coder)
        return coder;

      return thinking ? think_deep : think_fast;
    }
  };

}

#endif
