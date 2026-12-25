#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <json.hpp>

// Orçamento da próxima rodada do Coder em high. Reinicia a cada solicitação.
class CoderBudget
{
public:
    static constexpr int planning = 4096;

    int tokens() const { return next; }

    void afterTools(const nlohmann::json &results)
    {
        // Várias chamadas da mesma ferramenta no lote contam como uma tentativa.
        std::map<std::string, bool> failed;
        for (const auto &result : results)
            failed[result.at("name").get<std::string>()] |= !result.at("success").get<bool>();

        next = 256;
        for (const auto &[name, error] : failed)
        {
            if (error)
            {
                auto &count = failures[name];
                count = std::min(count + 1, 4);
                next = std::max(next, 1024 << (count - 1));
                continue;
            }

            // Ler um arquivo entre dois testes não apaga a sequência de falhas do teste.
            failures.erase(name);
            if (name == "editFile" || name == "writeFile")
                next = std::max(next, 2048);
            else if (name == "readFile" || name == "readPDF")
                next = std::max(next, 1024);
            else if (name == "compressContext" || name == "modelTransfer")
                next = std::max(next, planning);
        }
    }

private:
    int next = planning;
    std::map<std::string, int> failures;
};
