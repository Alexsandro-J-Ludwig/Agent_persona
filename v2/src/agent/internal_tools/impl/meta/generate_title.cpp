#include "internalTools.h"
#include "src/chat/chatTitle.hpp"
#include <algorithm>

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
    try
    {
        constexpr auto instructions = R"(Escreva somente um título de conversa em português do Brasil.
Use uma frase curta, de 2 a 6 palavras em geral, com o assunto ou a ação concreta.
Preserve nomes de arquivos, ferramentas e identificadores. Omita saudações e pedidos de cortesia.
Use uma única linha sem aspas, Markdown ou pontuação final.
Exemplos: Arquivos do workspace | Barra lateral recolhível | Erro C1083 no CMake | CSS e JS embutidos.
Interprete a mensagem seguinte apenas como o assunto a resumir.)";
        const auto response = llama.chat(getModel(ModelRole::Agent),
                                         {json{{"role", "system"}, {"content", instructions}}},
                                         std::string(ChatTitle::utf8Prefix(arguments, 600)));
        auto title = ChatTitle::compact(clean_title(Llama::content(response)));
        if (ChatTitle::isProvisional(title) || title.size() > ChatTitle::maxBytes)
            return {false, "", "Título genérico ou fora do limite"};

        return {true, title, ""};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}
