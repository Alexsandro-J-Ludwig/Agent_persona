#define AGENT_INSTRUCTIONS_PATH "probe-instructions.json"
#include "src/configs/agent/agentconfig.h"
#include <cassert>
#include <filesystem>
int main() {
  std::filesystem::copy_file("../src/configs/agent/instructions.json", AGENT_INSTRUCTIONS_PATH, std::filesystem::copy_options::overwrite_existing);
  Config::Properties config;
  auto first = config.getSystemPrompt(ModelRole::Agent, false, true);
  std::ifstream input(AGENT_INSTRUCTIONS_PATH);
  auto data = nlohmann::json::parse(input);
  input.close();
  data["Agent"]["noThinking"] = "ALTERADO_EM_TEMPO_DE_EXECUCAO";
  std::ofstream output(AGENT_INSTRUCTIONS_PATH);
  output << data;
  output.close();
  auto second = config.getSystemPrompt(ModelRole::Agent, false, true);
  assert(first != second && second.find("ALTERADO_EM_TEMPO_DE_EXECUCAO") != std::string::npos);
  assert(config.getSystemPrompt(ModelRole::Coder, false, true).find(data["Coder"].get<std::string>()) != std::string::npos);
  assert(config.getSystemPrompt(ModelRole::Think, true, true).find(data["Think"]["think"].get<std::string>()) != std::string::npos);
  std::ofstream invalid(AGENT_INSTRUCTIONS_PATH);
  invalid << "{";
  invalid.close();
  bool failed = false; try { config.getSystemPrompt(ModelRole::Coder, false, true); } catch (const std::exception &) { failed = true; } assert(failed);
  std::filesystem::remove(AGENT_INSTRUCTIONS_PATH);
}

