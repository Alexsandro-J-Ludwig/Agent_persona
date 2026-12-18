#include "internalTools.h"
#include <algorithm>
#include <format>

namespace
{
    std::string trim(std::string s)
    {
        auto notSpace = [](unsigned char c) { return !std::isspace(c); };
        s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
        s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
        return s;
    }

    std::string clean_title(std::string s)
    {
        // Remove eventual bloco <think>...</think>
        while (true)
        {
            auto start = s.find("<think>");
            if (start == std::string::npos)
                break;
            auto end = s.find("</think>", start);
            if (end == std::string::npos)
            {
                s.erase(start);
                break;
            }
            s.erase(start, (end + 8) - start);
        }

        s = trim(s);

        // Pega a primeira linha não vazia
        auto nl = s.find('\n');
        if (nl != std::string::npos)
            s = s.substr(0, nl);

        s = trim(s);

        // Remove prefixos comuns que o modelo às vezes solta
        for (const std::string_view prefix : {"Title:", "Título:", "title:", "título:"})
        {
            if (s.starts_with(prefix))
            {
                s.erase(0, prefix.size());
                s = trim(s);
            }
        }

        // Remove aspas/pontuação nas pontas
        while (!s.empty() && (s.front() == '"' || s.front() == '\'' || s.front() == '`'))
            s.erase(s.begin());
        while (!s.empty() && (s.back() == '"' || s.back() == '\'' || s.back() == '`' || s.back() == '.' || s.back() == ':' || s.back() == '!'))
            s.pop_back();

        return trim(s);
    }
}

ToolResult InternalTools::generate_title(const std::string &arguments)
{
    const std::string fallback = "New chat";

    try
    {
        // Evita mandar um textão inteiro só para gerar título
        const std::string snippet = arguments.size() > 600 ? arguments.substr(0, 600) : arguments;

        const std::string prompt = std::format(R"(Create a short, specific chat title from the user's message.

Rules:
- 3 to 6 words.
- Match the language of the user's message.
- Capture the concrete topic/action, not filler like "Dúvida sobre", "Ajuda com", or "How to".
- One line only, no quotes, no final punctuation.
- Output ONLY the title.

Examples:
User: "Como faço pra corrigir erro C1083 no CMake com Ninja?"
Title: Erro C1083 no CMake com Ninja

User: "Quero ajustar meu models.ini pra manter dois modelos carregados"
Title: Dois modelos no models.ini

User: "Por que a Apple coloca chip nas peças do iPhone?"
Title: Pareamento de peças no iPhone

User message:
"{}"
Title:)",
                                               snippet);

        auto response = llama.generate(getModel(ModelRole::Agent), prompt);
        std::string title = clean_title(Llama::content(response));

        if (title.empty())
            return {false, fallback, "Titulo vazio"};

        return {true, title, ""};
    }
    catch (const std::exception &e)
    {
        return {false, fallback, e.what()};
    }
}