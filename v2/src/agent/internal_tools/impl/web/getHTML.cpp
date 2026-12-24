#include "internalTools.h"
#include "httplib.h"

#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page.h>

#include <memory>
#include <limits>
#include <algorithm>

struct ParsedUrl
{
    std::string origin, path;
};

static std::string extractPDF(const std::string &body)
{
    if (body.empty())
    {
        throw std::runtime_error("PDF vazio.");
    }

    if (body.size() >
        static_cast<std::size_t>(
            std::numeric_limits<int>::max()))
    {
        throw std::runtime_error("PDF muito grande.");
    }

    std::unique_ptr<poppler::document> document(
        poppler::document::load_from_raw_data(
            body.data(),
            static_cast<int>(body.size())));

    if (!document)
    {
        throw std::runtime_error(
            "Não foi possível interpretar o PDF.");
    }

    if (document->is_locked())
    {
        throw std::runtime_error(
            "PDF protegido por senha.");
    }

    constexpr int maxPages = 50;
    constexpr std::size_t maxExtracted = 100000;

    const int totalPages = document->pages();
    const int pagesToRead = std::min(totalPages, maxPages);

    std::string output = std::format(
        "DOCUMENTO PDF\n"
        "Total de páginas: {}\n\n",
        totalPages);

    bool hasText = false;
    int pagesRead = 0;

    for (int i = 0; i < pagesToRead; ++i)
    {
        std::unique_ptr<poppler::page> page(
            document->create_page(i));

        if (!page)
            continue;

        const auto utf8 = page->text().to_utf8();

        const std::string text(
            utf8.begin(),
            utf8.end());

        if (text.find_first_not_of(" \t\r\n\f") !=
            std::string::npos)
        {
            hasText = true;
        }

        output += std::format(
            "\n========== PÁGINA {} ==========\n{}\n",
            i + 1,
            text);

        ++pagesRead;

        if (output.size() >= maxExtracted)
            break;
    }

    if (!hasText)
    {
        throw std::runtime_error(
            "Nenhum texto extraível encontrado. "
            "O PDF pode necessitar de OCR.");
    }

    if (pagesRead < totalPages)
    {
        output += "\n[Extração parcial do documento]\n";
    }

    return output;
}

static ParsedUrl splitUrl(const std::string &url)
{
    const auto schemeEnd = url.find("://");
    const auto hostStart = schemeEnd == std::string::npos ? 0 : schemeEnd + 3;
    const auto pathStart = url.find('/', hostStart);
    if (pathStart == std::string::npos)
        return {url, "/"};
    return {url.substr(0, pathStart), url.substr(pathStart)};
}

inline std::string cleanHTML(std::string html)
{
    // 1. Remover comentários HTMLclear

    std::smatch m;
    if (std::regex_search(html, m,
                          std::regex(R"(<(main|article)\b[^>]*>([\s\S]*?)</\1\s*>)", std::regex::icase)))
        html = m[2].str();

    html = std::regex_replace(
        html, std::regex(R"(<!--[\s\S]*?-->)"), " ");

    // 2. Remover scripts e seus conteúdos
    html = std::regex_replace(
        html, std::regex(R"(<script\b[^>]*>[\s\S]*?</script\s*>)", std::regex::icase), " ");

    // 3. Remover estilos CSS e seus conteúdos
    html = std::regex_replace(
        html, std::regex(R"(<style\b[^>]*>[\s\S]*?</style\s*>)", std::regex::icase), " ");

    // 4. Remover SVGs inteiros
    html = std::regex_replace(
        html, std::regex(R"(<svg\b[^>]*>[\s\S]*?</svg\s*>)", std::regex::icase), " ");

    // 5. Remover conteúdo que não costuma ser texto principal
    html = std::regex_replace(
        html, std::regex(R"(<(noscript|template|iframe|object|embed|canvas)\b[^>]*>[\s\S]*?</\1\s*>)", std::regex::icase), " ");

    // 6. Remover formulários, campos e controles
    html = std::regex_replace(
        html, std::regex(R"(<(form|select|option|textarea|button|label|input)\b[^>]*>[\s\S]*?</\1\s*>)", std::regex::icase), " ");

    // Remover campos e controles autocontidos
    html = std::regex_replace(
        html, std::regex(R"(<(input|img|source|track|area|base|link|meta|param|wbr)\b[^>]*\/?>)", std::regex::icase), " ");

    // 7. Remover imagens e elementos de mídia
    html = std::regex_replace(
        html, std::regex(R"(<(picture|video|audio)\b[^>]*>[\s\S]*?</\1\s*>)", std::regex::icase), " ");

    // 8. Remover cabeçalho e rodapé global da página
    html = std::regex_replace(
        html, std::regex(R"(<(head|nav|footer)\b[^>]*>[\s\S]*?</\1\s*>)", std::regex::icase), " ");

    // 9. Remover títulos HTML h1-h6 e title
    html = std::regex_replace(
        html, std::regex(R"(<(h[1-6]|title)\b[^>]*>[\s\S]*?</\1\s*>)", std::regex::icase), " ");

    // 10. Remover tags HTML restantes
    html = std::regex_replace(
        html, std::regex(R"(<[^>]*>)"), " ");

    // 11. Normalizar espaços em branco
    html = std::regex_replace(
        html, std::regex(R"(\s+)"), " ");

    return html;
}

ToolResult InternalTools::getHTML(
    const std::string &arguments)
{
    try
    {
        constexpr std::size_t maxHTML = 500000;
        constexpr std::size_t maxPDF = 25 * 1024 * 1024;
        constexpr std::size_t maxOut = 12000;

        const auto args = json::parse(arguments);

        const std::string url =
            args.at("url").get<std::string>();

        if (!url.starts_with("http://") &&
            !url.starts_with("https://"))
        {
            return {
                false,
                "",
                "Somente URLs HTTP e HTTPS são permitidas."};
        }

        const auto [origin, path] = splitUrl(url);

        httplib::Client cli(origin);

        cli.set_connection_timeout(5);
        cli.set_read_timeout(30);
        cli.set_follow_location(true);

        cli.set_default_headers({{"User-Agent", "Mozilla/5.0"},
                                 {"Accept", "text/html,application/pdf,*/*"}});

        // ================= DOWNLOAD =================

        std::string body;
        bool downloadLimitExceeded = false;

        auto res = cli.Get(
            path,
            [&](const char *data, std::size_t length)
            {
                if (length > maxPDF - body.size())
                {
                    downloadLimitExceeded = true;
                    return false;
                }

                body.append(data, length);
                return true;
            });

        if (downloadLimitExceeded)
        {
            return {
                false,
                "",
                "O documento excede o limite de 25 MB."};
        }

        if (!res)
        {
            return {
                false,
                "",
                "Falha na conexão: " +
                    httplib::to_string(res.error())};
        }

        if (res->status != 200)
        {
            return {
                false,
                "",
                "HTTP " + std::to_string(res->status)};
        }

        // ================= IDENTIFICAÇÃO =================

        std::string contentType =
            res->get_header_value("Content-Type");

        std::transform(
            contentType.begin(),
            contentType.end(),
            contentType.begin(),
            [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });

        const bool isPDF =
            contentType.find("application/pdf") !=
                std::string::npos ||
            body.starts_with("%PDF-");

        std::string content;
        bool truncated = false;

        // ================= EXTRAÇÃO =================

        if (isPDF)
        {
            content = extractPDF(body);
        }
        else
        {
            if (body.size() > maxHTML)
            {
                body.resize(maxHTML);
                truncated = true;
            }

            content = cleanHTML(std::move(body));
        }

        // ================= LIMITE DE SAÍDA =================

        if (content.size() > maxOut)
        {
            std::size_t n = maxOut;

            while (
                n > 0 &&
                (static_cast<unsigned char>(content[n]) & 0xC0) == 0x80)
            {
                --n;
            }

            content.resize(n);
            truncated = true;
        }

        // ================= RESULTADO =================

        return {
            true,
            std::format(
                "URL: {}\n"
                "FORMATO: {}\n\n"
                "{}{}",
                url,
                isPDF ? "PDF" : "HTML",
                content,
                truncated ? "\n[truncado]" : ""),
            ""};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}