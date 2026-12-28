#include "internalTools.h"
#include "httplib.h"

#include <libxml/HTMLparser.h>
#include <libxml/uri.h>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page.h>

#include <algorithm>
#include <cctype>
#include <limits>
#include <memory>
#include <string_view>

namespace
{
    using XmlString = std::unique_ptr<xmlChar, decltype(xmlFree)>;

    std::string resolveUrl(const std::string &reference, const std::string &base)
    {
        XmlString result(xmlBuildURI(BAD_CAST reference.c_str(), BAD_CAST base.c_str()), xmlFree);
        if (!result)
            throw std::runtime_error("URL ou redirecionamento inválido.");
        return reinterpret_cast<const char *>(result.get());
    }

    struct ParsedUrl
    {
        std::string origin;
        std::string target;
    };

    ParsedUrl splitUrl(const std::string &url)
    {
        if (!url.starts_with("http://") && !url.starts_with("https://"))
            throw std::runtime_error("Somente URLs HTTP e HTTPS são permitidas.");
        const auto hostStart = url.find("://") + 3;
        const auto separator = url.find_first_of("/?#", hostStart);
        const auto origin = url.substr(0, separator);
        if (origin.size() == hostStart || origin.find('@', hostStart) != std::string::npos)
            throw std::runtime_error("URL inválida.");
        std::string target = separator == std::string::npos ? "/" : url.substr(separator);
        if (target.front() == '?' || target.front() == '#')
            target.insert(target.begin(), '/');
        const auto fragment = target.find('#');
        if (fragment != std::string::npos)
            target.erase(fragment);
        return {origin, target};
    }

    void newline(std::string &output)
    {
        if (!output.empty() && output.back() != '\n')
            output += '\n';
    }

    bool block(std::string_view name)
    {
        return name == "p" || name == "div" || name == "section" ||
               name == "article" || name == "main" || name == "header" ||
               name == "footer" || name == "nav" || name == "blockquote" ||
               name == "pre" || name == "ul" || name == "ol" || name == "li" ||
               name == "table" || name == "tr" || name == "h1" || name == "h2" ||
               name == "h3" || name == "h4" || name == "h5" || name == "h6";
    }

    void appendText(std::string &output, const xmlChar *text, bool preformatted)
    {
        if (!text)
            return;
        for (const unsigned char *p = text; *p; ++p)
        {
            if (!preformatted && std::isspace(*p))
            {
                if (!output.empty() && output.back() != ' ' && output.back() != '\n')
                    output += ' ';
            }
            else
                output += static_cast<char>(*p);
        }
    }

    void extractNodes(xmlNode *node, std::string &output, const std::string &base, bool preformatted = false)
    {
        for (auto *current = node; current; current = current->next)
        {
            if (current->type == XML_TEXT_NODE || current->type == XML_CDATA_SECTION_NODE)
            {
                appendText(output, current->content, preformatted);
                continue;
            }
            if (current->type != XML_ELEMENT_NODE)
                continue;
            const std::string_view name(reinterpret_cast<const char *>(current->name));
            if (name == "script" || name == "style" || name == "head" ||
                name == "template" || name == "svg")
                continue;
            if (block(name) || name == "br")
                newline(output);
            if (name == "li")
                output += "- ";
            if ((name == "td" || name == "th") && !output.empty() && output.back() != '\n')
                output += " | ";
            const auto start = output.size();
            extractNodes(current->children, output, base, preformatted || name == "pre");
            if (name == "a" && output.size() > start)
            {
                XmlString href(xmlGetProp(current, BAD_CAST "href"), xmlFree);
                if (href)
                {
                    const std::string link(reinterpret_cast<const char *>(href.get()));
                    try
                    {
                        const auto resolved = resolveUrl(link, base);
                        if (resolved.starts_with("http://") || resolved.starts_with("https://"))
                            output += " (" + resolved + ")";
                    }
                    catch (const std::exception &)
                    {
                        // Preserve the link text even if its target is invalid.
                    }
                }
            }
            if (block(name))
                newline(output);
        }
    }

    std::string extractHtml(const std::string &body, const std::string &url, const std::string &contentType, bool mainOnly)
    {
        if (body.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::runtime_error("Página excede o tamanho suportado pelo parser HTML.");
        std::string encoding;
        const auto charset = contentType.find("charset=");
        if (charset != std::string::npos)
        {
            encoding = contentType.substr(charset + 8);
            encoding = encoding.substr(0, encoding.find_first_of("; \t\r\n"));
            if (encoding.size() >= 2 && (encoding.front() == '"' || encoding.front() == '\'') &&
                encoding.back() == encoding.front())
                encoding = encoding.substr(1, encoding.size() - 2);
        }
        std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
        htmlReadMemory(body.data(), static_cast<int>(body.size()), url.c_str(),
                    encoding.empty() ? nullptr : encoding.c_str(),
                    HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_NONET),
        &xmlFreeDoc);
        if (!doc)
            throw std::runtime_error("Não foi possível interpretar a página HTML.");
        std::string output;
        xmlNode *root = xmlDocGetRootElement(doc.get());
        if (mainOnly)
        {
            auto findSection = [](auto &&self, xmlNode *node, const char *tag) -> xmlNode * {
                for (; node; node = node->next)
                {
                    if (node->type == XML_ELEMENT_NODE && xmlStrEqual(node->name, BAD_CAST tag))
                        return node;
                    if (auto *found = self(self, node->children, tag)) return found;
                }
                return nullptr;
            };
            auto *section = findSection(findSection, root, "main");
            if (!section) section = findSection(findSection, root, "article");
            if (section) root = section->children;
        }
        extractNodes(root, output, url);
        if (output.find_first_not_of(" \t\r\n") == std::string::npos)
            throw std::runtime_error("Nenhum texto extraível. A página pode depender de JavaScript; considere inspectUI.");
        return output;
    }

    std::string extractPdf(const std::string &body, int startPage, int endPage)
    {
        if (body.empty() || body.size() > 25 * 1024 * 1024)
            throw std::runtime_error("PDF vazio ou maior que 25 MiB.");
        std::unique_ptr<poppler::document> document(
            poppler::document::load_from_raw_data(body.data(), static_cast<int>(body.size())));
        if (!document || document->is_locked())
            throw std::runtime_error("PDF inválido ou protegido por senha.");
        const int total = document->pages();
        if (startPage > total)
            throw std::runtime_error("Página inicial excede o total de páginas.");
        const int last = endPage == 0 ? total : std::min(endPage, total);
        std::string output = std::format("DOCUMENTO PDF\nTotal de páginas: {}\n", total);
        bool hasText = false;
        for (int page = startPage; page <= last; ++page)
        {
            auto current = std::unique_ptr<poppler::page>(document->create_page(page - 1));
            if (!current)
                throw std::runtime_error(std::format("Não foi possível ler a página {}.", page));
            const auto bytes = current->text().to_utf8();
            const std::string text(bytes.begin(), bytes.end());
            hasText = hasText || text.find_first_not_of(" \t\r\n\f") != std::string::npos;
            output += std::format("\n========== PÁGINA {} ==========\n{}\n", page, text);
        }
        if (!hasText)
            throw std::runtime_error("Nenhum texto extraível no intervalo; o documento pode necessitar de OCR.");
        return output;
    }
}

ToolResult InternalTools::getHTML(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);
        std::string url = args.at("url").get<std::string>();
        const int startPage = args.value("startPage", 1);
        const int endPage = args.value("endPage", 0);
        if (startPage < 1 || endPage < 0 || (endPage && endPage < startPage))
            return {false, "", "Intervalo de páginas inválido."};

        for (int redirects = 0; redirects <= 10; ++redirects)
        {
            const auto [origin, target] = splitUrl(url);
            httplib::Client client(origin);
            client.set_connection_timeout(5);
            client.set_read_timeout(30);
            client.set_default_headers({{"User-Agent", "Mozilla/5.0"},
                                        {"Accept", "text/html,application/pdf,*/*"}});
            auto response = client.Get(target);
            if (!response)
                return {false, "", "Falha na conexão: " + httplib::to_string(response.error())};
            if (response->status == 301 || response->status == 302 || response->status == 303 ||
                response->status == 307 || response->status == 308)
            {
                const auto location = response->get_header_value("Location");
                if (location.empty() || redirects == 10)
                    return {false, "", "Redirecionamento inválido ou limite excedido."};
                url = resolveUrl(location, url);
                continue;
            }
            if (response->status != 200)
                return {false, "", "HTTP " + std::to_string(response->status)};
            auto contentType = response->get_header_value("Content-Type");
            std::transform(contentType.begin(), contentType.end(), contentType.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const bool isPdf = contentType.find("application/pdf") != std::string::npos ||
                               response->body.starts_with("%PDF-");
            const auto content = isPdf ? extractPdf(response->body, startPage, endPage)
                                       : extractHtml(response->body, url, contentType, args.value("mainOnly", false));
            return {true, std::format("URL: {}\nFORMATO: {}\n\n{}", url, isPdf ? "PDF" : "HTML", content), ""};
        }
        return {false, "", "Limite de redirecionamentos excedido."};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}
