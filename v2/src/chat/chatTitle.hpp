#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace ChatTitle
{
    inline constexpr std::size_t maxBytes = 64;
    inline constexpr std::string_view initial = "Conversa inicial";

    inline std::string compact(std::string_view text)
    {
        std::string result;
        bool space = false;
        for (const unsigned char c : text)
        {
            if (std::isspace(c))
            {
                space = !result.empty();
                continue;
            }
            if (space)
                result += ' ';
            result += static_cast<char>(c);
            space = false;
        }
        return result;
    }

    inline std::string_view utf8Prefix(std::string_view text, std::size_t size)
    {
        size = std::min(size, text.size());
        while (size < text.size() && size > 0 &&
               (static_cast<unsigned char>(text[size]) & 0xc0) == 0x80)
            --size;
        return text.substr(0, size);
    }

    inline bool isProvisional(std::string_view text)
    {
        auto key = compact(text);
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const auto last = key.find_last_not_of(" .!?,");
        key.resize(last == std::string::npos ? 0 : last + 1);

        constexpr std::string_view generic[] = {
            "", "new chat", "novo chat", "conversa inicial", "sem título",
            "oi", "olá", "olÁ", "ola", "hello", "hi", "bom dia", "boa tarde", "boa noite",
            "saudação", "saudação inicial", "saudação inicial do usuário",
            "olá como posso ajudar você", "olá como posso ajudar você hoje"
        };
        return std::ranges::find(generic, key) != std::end(generic);
    }

    inline std::string fallback(std::string_view subject)
    {
        const auto text = compact(subject);
        if (isProvisional(text))
            return std::string(initial);
        if (text.size() <= maxBytes)
            return text;

        constexpr std::string_view ellipsis = "…";
        auto prefix = utf8Prefix(text, maxBytes - ellipsis.size());
        const auto space = prefix.rfind(' ');
        if (space != std::string_view::npos && space >= maxBytes / 2)
            prefix = prefix.substr(0, space);
        return std::string(prefix) + std::string(ellipsis);
    }
}
