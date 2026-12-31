#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <string_view>
#include <json.hpp>
#include "src/configs/models/models.h"

// O Coder em High é a referência para os demais papéis e níveis de raciocínio.
class CoderBudget
{
public:
    int tokens(std::string_view thinking, bool toolsAllowed, ModelRole role = ModelRole::Coder) const
    {
        if (role != ModelRole::Agent && role != ModelRole::Coder && role != ModelRole::Think)
            return -1;

        int base = toolsAllowed ? next : planning;
        if (role == ModelRole::Agent)
            base /= 4;

        if (thinking == "low") return std::max(128, base / 4);
        if (thinking == "medium") return base / 2;
        if (thinking == "high") return base;
        if (thinking == "max") return base * 2;
        return -1;
    }

    void afterTools(const nlohmann::json &results)
    {
        // Várias chamadas da mesma ferramenta no lote contam como uma tentativa.
        std::map<std::string, bool> failed;
        std::size_t fileCalls = 0;
        for (const auto &result : results)
        {
            const auto name = result.at("name").get<std::string>();
            // Leituras adiadas pelo limite do lote não são falhas da ferramenta.
            if (name == "readFile" && result.value("error", std::string{}).starts_with("READ_LIMIT:"))
                continue;
            failed[name] |= !result.at("success").get<bool>();
            if (name == "readFile" || name == "readPDF" || name == "writeFile" || name == "editFile")
                ++fileCalls;
        }

        next = 0;
        for (const auto &[name, error] : failed)
        {
            const int base = afterTool(name);
            if (error)
            {
                auto &count = failures[name];
                count = std::min(count + 1, 4);
                next = std::max(next, std::min(8192, base << (count - 1)));
                continue;
            }

            // Ler um arquivo entre dois testes não apaga a sequência de falhas do teste.
            failures.erase(name);
            next = std::max(next, base);
        }
        // Cruzar vários arquivos exige mais análise, mas o lote continua com um único teto.
        if (fileCalls >= 3) next = std::max(next, 8192);
        if (failed.empty()) next = planning;
    }

private:
    static constexpr int planning = 4096;

    static int afterTool(std::string_view name)
    {
        // A leitura pode preceder a escrita. A execução pode exigir diagnóstico.
        if (name == "readFile" || name == "readPDF" || name == "editFile" ||
            name == "writeFile" || name == "execDocker" || name == "checkSyntax" ||
            name == "agora" || name == "compressContext" || name == "modelTransfer")
            return planning;
        if (name == "searchFiles" || name == "getUrls" || name == "getHTML" ||
            name == "inspectUI" || name == "deleteFile" || name == "copyFile" ||
            name == "searchFacts")
            return 2048;
        if (name == "listDirectory" || name == "listFacts" || name == "initDocker" ||
            name == "closeDocker" || name == "calculator" || name == "listToolGroup" ||
            name == "makeDir" || name == "rememberFact" || name == "forgetFact")
            return 1024;
        return 2048;
    }

    int next = planning;
    std::map<std::string, int> failures;
};
