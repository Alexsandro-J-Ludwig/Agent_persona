#pragma once

#include <json.hpp>
#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace SearchRanking
{
    inline std::string lowercase(std::string text)
    {
        for (char &c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    // Compara o domínio real, sem confundir um nome citado no caminho com o host.
    inline std::string hostname(std::string_view url)
    {
        if (!url.starts_with("https://") && !url.starts_with("http://"))
            return {};

        url.remove_prefix(url.find("://") + 3);
        auto host = url.substr(0, url.find_first_of("/?#"));
        if (host.find('@') != host.npos)
            return {};

        if (!host.starts_with("["))
            host = host.substr(0, host.find(':'));
        while (host.ends_with('.'))
            host.remove_suffix(1);
        return lowercase(std::string(host));
    }

    inline bool isReddit(const std::string &host)
    {
        return host == "reddit.com" || host.ends_with(".reddit.com") ||
               host == "redd.it" || host.ends_with(".redd.it") ||
               host == "redditmedia.com" || host.ends_with(".redditmedia.com");
    }

    inline bool scholarlyHost(const std::string &host)
    {
        for (const std::string_view domain : {"edu", "edu.br", "ac.uk", "doi.org",
                                             "scielo.br", "scielo.org", "arxiv.org",
                                             "nih.gov", "usp.br", "unicamp.br"})
        {
            if (host == domain || (host.size() > domain.size() && host.ends_with(domain) &&
                                   host[host.size() - domain.size() - 1] == '.'))
                return true;
        }
        return host.starts_with("repositorio.") || host.starts_with("repository.");
    }

    inline nlohmann::json select(const nlohmann::json &results,
                                 const std::string &query, bool academic)
    {
        struct Candidate
        {
            std::size_t index;
            int score;
        };

        std::unordered_set<std::string> terms;
        std::istringstream input(lowercase(query));
        for (std::string term; input >> term;)
        {
            if (term.size() >= 3 && !term.starts_with('-') && !term.starts_with("site:") &&
                !term.starts_with("filetype:"))
                terms.insert(term);
        }

        std::vector<Candidate> candidates;
        std::unordered_set<std::string> seen;
        for (std::size_t i = 0; i < results.size(); ++i)
        {
            const auto &item = results[i];
            const auto url = item.value("url", "");
            const auto host = hostname(url);
            if (host.empty() || (academic && isReddit(host)) ||
                !seen.insert(url.substr(0, url.find('#'))).second)
                continue;

            // A posição do buscador continua relevante, inclusive para sinônimos.
            const auto title = lowercase(item.value("title", ""));
            const auto snippet = lowercase(item.value("content", ""));
            int matches = 0;
            for (const auto &term : terms)
            {
                if (title.find(term) != title.npos)
                    matches += 2;
                else if (snippet.find(term) != snippet.npos)
                    ++matches;
            }

            // Até 10 pontos pela posição e até 20 pela cobertura da consulta.
            int score = std::max(0, 10 - static_cast<int>(i / 2));
            if (!terms.empty())
                score += 10 * matches / static_cast<int>(terms.size());

            // A procedência ajuda na triagem, mas não certifica o documento.
            if (matches > 0 && scholarlyHost(host))
                score += academic ? 8 : 2;
            if (matches > 0 && (host.starts_with("docs.") || host.ends_with(".gov") ||
                                host.ends_with(".gov.br")))
                score += 3;
            if (isReddit(host))
                score -= 12;
            candidates.push_back({i, score});
        }

        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const Candidate &a, const Candidate &b)
                         {
                             return a.score > b.score;
                         });

        const std::size_t limit = academic ? 10 : 5;
        auto selected = nlohmann::json::array();
        for (const auto &candidate : candidates)
        {
            if (selected.size() >= limit)
                break;
            selected.push_back(results[candidate.index]);
        }
        return selected;
    }
}
