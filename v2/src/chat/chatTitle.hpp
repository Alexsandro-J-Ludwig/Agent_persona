#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>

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

    // Só a primeira linha pode ser metadado. Libera o texto assim que
    // o prefixo deixa de coincidir, inclusive quando a tag vem em fragmentos.
    class Stream
    {
        std::string pending;
        bool checking = true;

    public:
        std::string title;

        std::string push(const std::string &chunk)
        {
            if (!checking)
                return chunk;

            constexpr std::string_view open = "<TITLE>";
            constexpr std::string_view close = "</TITLE>";
            pending += chunk;
            const auto start = pending.find_first_not_of(" \t\r\n");
            if (start == std::string::npos)
                return {};

            const std::string_view text = std::string_view(pending).substr(start);
            if (open.starts_with(text))
                return {};
            if (!text.starts_with(open))
                return release();

            const auto end = text.find(close, open.size());
            if (end == std::string_view::npos)
            {
                if (text.size() > maxBytes + open.size() + close.size() ||
                    text.find_first_of("\r\n") != std::string_view::npos)
                    return release();
                return {};
            }

            if (text.find_first_of("\r\n") < end)
                return release();
            const auto candidate = compact(text.substr(open.size(), end - open.size()));
            if (candidate.size() <= maxBytes && !isProvisional(candidate))
                title = candidate;
            pending.erase(0, start + end + close.size());
            return release();
        }

        std::string finish()
        {
            // Uma rodada que só chamou ferramentas ainda não trouxe texto.
            return std::exchange(pending, {});
        }

    private:
        std::string release()
        {
            checking = false;
            return std::exchange(pending, {});
        }
    };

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
