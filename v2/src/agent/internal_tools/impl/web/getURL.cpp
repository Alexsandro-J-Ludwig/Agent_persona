#include "internalTools.h"
#include "searchRanking.hpp"

ToolResult InternalTools::getUrls(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);
        const std::string term = args.at("term").get<std::string>();

        // O SearXNG pode devolver menos resultados. Só os melhores chegam ao modelo.
        const bool academic = args.value("academic", false);
        const auto candidates = searx_.search(term, 20);
        const auto results = SearchRanking::select(candidates, term, academic);

        if (results.empty())
            return {false, "", "Nenhuma resposta encontrada"};

        return {true, results.dump(), ""};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}
