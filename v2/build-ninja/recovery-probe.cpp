#include "src/agent/internal_tools/internalTools.h"
#include <fstream>
#include <iostream>

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    std::ifstream file(argv[1]);
    auto input = nlohmann::json::parse(file);
    InternalTools tools;
    const auto result = tools.execute(ToolCaller::System, "verifyResponse", input.dump()).get();
    std::cout << "PROBE_RESULT=" << nlohmann::json{{"success", result.success},
        {"output", result.output}, {"error", result.error}}.dump() << '\n';
    return result.success ? 0 : 1;
}
