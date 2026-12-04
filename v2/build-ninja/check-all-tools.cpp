#include "src/agent/internal_tools/internalTools.h"
#include "src/agent/orchestrator/agentOrchestrator.h"
#include <iostream>
#include <set>
#include <stdexcept>

int main(int argc, char **argv) {
    try {
        if (argc > 1) {
            Orquestrador orchestrator;
            auto role=std::string(argv[1])=="Coder"?ModelRole::Coder:ModelRole::Agent;
            auto answer=orchestrator.run(
                "C:\\Users\\homolog\\Downloads\\alteracao.postos.csv analise esse CSV e o recrie apenas com os 3 primeiros e 2 ultimos elementos encontrados em cada linha, estes 3 primeiros e 2 últimos elementos separados por ponto de virgula, sao, codigo_posto; responsavel; analisa; nexti1; nexti2, nao informe isso no CSV, estou informando isso apenas para que voce tenha capacidade de se orientar melhor",
                role,false,false,{}, {},
                [](const std::string& name,const ToolResult& result) {
                    std::cout << "TOOL " << name << " success=" << result.success << std::endl;
                    if (name=="writeFile" || !result.success)
                        std::cout << "RESULT " << result.output << " ERROR " << result.error << std::endl;
                });
            std::cout << "FINAL " << answer << std::endl;
            return 0;
        }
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
