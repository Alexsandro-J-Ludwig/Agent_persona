#include "src/configs/models/models.h"
#include "src/configs/agent/instructionsLoader.h"
#include <cassert>
int main() {
    const auto model = getModel(ModelRole::Agent);
    assert(model.name == "qwen3.5-9b:latest");
    assert(model.num_predict == 4096);
    const auto coder = Config::loadInstruction(Config::Instruction::Coder);
    assert(coder.find("You are Coder") != std::string::npos);
    assert(!Config::loadInstruction(Config::Instruction::Tools).empty());
}
