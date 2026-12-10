#include "src/configs/agent/agentconfig.h"
#undef AGENTCONFIG_H
#define Config BaselineConfig
#include "agentconfig-before-evidence.h"
#undef Config
#include <json.hpp>
#include <fstream>
#include <iostream>

int main() {
    Config::Properties current;
    BaselineConfig::Properties baseline;
    nlohmann::json cases=nlohmann::json::array();
    for (auto role : {ModelRole::Agent, ModelRole::Coder, ModelRole::Think}) {
        const auto name=role==ModelRole::Agent?"Agent":role==ModelRole::Coder?"Coder":"Think";
        const bool thinking=role==ModelRole::Think;
        auto before=baseline.getSystemPrompt(role,thinking,true);
        auto after=current.getSystemPrompt(role,thinking,true);
        std::cout << name << " bytes: before=" << before.size() << " after=" << after.size() << '\n';
        cases.push_back({{"role",name},{"before",before},{"after",after}});
    }
    std::ofstream("build-ninja/evidence-prompts.json") << cases.dump(2);
}
