#include "src/agent/internal_tools/internalTools.h"
#include <iostream>
#include <set>
#include <stdexcept>

int main() {
    try {
        InternalTools tools;
        auto names=[&] {
            std::set<std::string> result;
            for (const auto& schema:tools.getSchema()) {
                const auto name=schema.at("function").at("name").get<std::string>();
                if (!result.insert(name).second) throw std::runtime_error("Duplicate schema");
            }
            return result;
        };
        auto initial=names();
        if (initial.size()!=20 || !initial.contains("readFile") || !initial.contains("writeFile") ||
            initial.contains("listToolGroup") || initial.contains("verifyResponse"))
            throw std::runtime_error("Incorrect initial tool exposure");
        auto read=tools.execute(ToolCaller::Model,"readFile",
            R"({"filePath":"C:/Users/homolog/Downloads/alteracao.postos.csv"})").get();
        if (!read.success) throw std::runtime_error("Direct read failed: "+read.error);
        auto write=tools.execute(ToolCaller::Model,"writeFile","{}").get();
        if (write.success || write.error.find("Invalid arguments")==std::string::npos)
            throw std::runtime_error("writeFile did not reach argument validation");
        tools.setToolEnabled("writeFile",false);
        if (names().contains("writeFile")) throw std::runtime_error("Disable not reflected in schemas");
        auto blocked=tools.execute(ToolCaller::Model,"writeFile","{}").get();
        if (blocked.success || blocked.error!="Tool unavailable or explicitly disabled.")
            throw std::runtime_error("Disable did not block execution");
        tools.setToolEnabled("writeFile",true);
        if (!names().contains("writeFile")) throw std::runtime_error("Re-enable failed");
        auto system=tools.execute(ToolCaller::Model,"verifyResponse","{}").get();
        if (system.success) throw std::runtime_error("System tool exposed");
        std::cout << "PASS: 20 initial tools, direct CSV read, direct write dispatch, explicit disable/re-enable and system isolation. No output CSV created.\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
