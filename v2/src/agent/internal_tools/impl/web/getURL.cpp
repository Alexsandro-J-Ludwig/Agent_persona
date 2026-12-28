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
        const auto domain = SearchRanking::lowercase(args.value("domain", std::string{}));
        if (!domain.empty() && domain.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos)
            return {false, "", "INVALID_ARGUMENT: domínio inválido."};
        httplib::Params filters;
        if (args.contains("language")) filters.emplace("language", args.at("language").get<std::string>());
        if (args.contains("type")) filters.emplace("categories", args.at("type").get<std::string>());
        if (args.contains("period"))
        {
            const auto period = args.at("period").get<std::string>();
            if (period != "day" && period != "month" && period != "year")
                return {false, "", "INVALID_ARGUMENT: period deve ser day, month ou year."};
            filters.emplace("time_range", period);
        }
        auto candidates = searx_.search(domain.empty() ? term : term + " site:" + domain, 20, filters);
        if (!domain.empty())
            candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&](const auto &item) {
                const auto host = SearchRanking::hostname(item.value("url", ""));
                return host != domain && !host.ends_with("." + domain);
            }), candidates.end());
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
