#include "models.h"
#include "instructionsLoader.h"
#include <cassert>
#include <filesystem>
int main() {
    namespace fs = std::filesystem;
    const auto oldModel = getModel(ModelRole::Agent);
    const auto oldInstruction = Config::loadInstruction(Config::Instruction::Coder);
    fs::copy_file("models-new.dll", "libmodels.dll", fs::copy_options::overwrite_existing);
    fs::copy_file("instructions-new.dll", "libinstructions.dll", fs::copy_options::overwrite_existing);
    const auto newModel = getModel(ModelRole::Agent);
    const auto newInstruction = Config::loadInstruction(Config::Instruction::Coder);
    assert(oldModel.name == "qwen3.5-9b:latest");
    assert(newModel.name == "teste-modelo-recarregado");
    assert(oldInstruction.find("RECARREGADO") == std::string::npos);
    assert(newInstruction.find("RECARREGADO") != std::string::npos);
}
