#include "internalTools.h"
#include "src/logging/logger.h"

#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page.h>

#include <filesystem>
#include <memory>
#include <algorithm>
#include <format>
#include <string>
#include <stdexcept>

ToolResult InternalTools::readPDF(const std::string &arguments)
{
    namespace fs = std::filesystem;

    constexpr std::size_t maxOutputBytes = 100000;
    constexpr int maxPages = 50;

    try
    {
        const auto args = json::parse(arguments);

        const std::string path =
            args.at("path").get<std::string>();

        const int startPage = args.value("startPage", 1);
        const int endPage = args.value("endPage", 0);

        // ================= VALIDAÇÃO =================

        if (path.empty())
        {
            return {false, "", "Caminho do PDF vazio."};
        }

        const fs::path filePath = fs::u8path(path);

        if (!fs::exists(filePath) ||
            !fs::is_regular_file(filePath))
        {
            return {false, "", "Arquivo não encontrado."};
        }

        // Aplicar aqui a mesma política de acesso
        // a arquivos utilizada pelo readFile.

        if (startPage < 1 || endPage < 0 ||
            (endPage != 0 && endPage < startPage))
        {
            return {false, "", "Intervalo de páginas inválido."};
        }

        Log::write(
            "READ_PDF",
            "Abrindo documento: " + path);

        // ================= ABERTURA =================

        std::unique_ptr<poppler::document> document(
            poppler::document::load_from_file(path));

        if (!document)
        {
            return {false, "", "Não foi possível abrir o PDF."};
        }

        if (document->is_locked())
        {
            return {false, "", "O PDF está protegido por senha."};
        }

        const int totalPages = document->pages();

        if (totalPages == 0)
        {
            return {false, "", "O PDF não possui páginas."};
        }

        if (startPage > totalPages)
        {
            return {
                false,
                "",
                "A página inicial excede o total de páginas."};
        }

        const int requestedEnd = endPage == 0
                                     ? totalPages
                                     : std::min(endPage, totalPages);

        const int lastPage = std::min(
            requestedEnd,
            startPage + std::min(
                            maxPages - 1,
                            totalPages - startPage));

        // ================= EXTRAÇÃO =================

        std::string output = std::format(
            "DOCUMENTO: {}\n"
            "TOTAL DE PÁGINAS: {}\n"
            "INTERVALO SOLICITADO: {} - {}\n\n",
            path,
            totalPages,
            startPage,
            requestedEnd);

        int pagesRead = 0;
        int pagesWithText = 0;
        int nextPage = startPage;

        for (int i = startPage; i <= lastPage; ++i)
        {
            std::unique_ptr<poppler::page> page(
                document->create_page(i - 1));

            if (!page)
            {
                return {
                    false,
                    output,
                    std::format(
                        "Não foi possível ler a página {}.", i)};
            }

            const auto utf8 = page->text().to_utf8();

            const std::string text(
                utf8.begin(),
                utf8.end());

            const bool hasText =
                text.find_first_not_of(" \t\r\n\f") != std::string::npos;

            const std::string pageContent = std::format(
                "\n========== PÁGINA {} ==========\n{}\n",
                i,
                hasText
                    ? text
                    : "[Nenhum texto extraível nesta página.]");

            // Não corta páginas nem caracteres UTF-8.
            if (output.size() + pageContent.size() > maxOutputBytes)
            {
                break;
            }

            output += pageContent;

            ++pagesRead;

            if (hasText)
            {
                ++pagesWithText;
            }

            nextPage = i + 1;
        }

        // ================= RESULTADO =================

        if (pagesRead == 0)
        {
            return {
                false,
                "",
                "A página excede o limite de extração."};
        }

        if (nextPage <= requestedEnd)
        {
            output += std::format(
                "\n[LEITURA PARCIAL]\n"
                "Limite de extração atingido.\n"
                "Continue utilizando startPage = {}.\n",
                nextPage);
        }

        if (pagesWithText == 0)
        {
            output +=
                "\n[AVISO] Nenhum texto foi extraído. "
                "O documento pode conter páginas digitalizadas "
                "que necessitam de OCR.\n";
        }

        Log::write(
            "READ_PDF",
            std::format(
                "{} páginas processadas, "
                "{} páginas com texto, {} bytes extraídos.",
                pagesRead,
                pagesWithText,
                output.size()));

        return {true, output, ""};
    }
    catch (const std::exception &e)
    {
        Log::write(
            "READ_PDF",
            std::string("Erro: ") + e.what());

        return {
            false,
            "",
            std::string("Falha na leitura do PDF: ") + e.what()};
    }
}