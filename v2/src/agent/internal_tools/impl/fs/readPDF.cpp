#include "internalTools.h"
#include "src/logging/logger.h"

#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include "src/agent/internal_tools/impl/code/compilerProcess.h"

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

        const bool ocr = args.value("ocr", false);
        const auto language = args.value("language", std::string("eng"));
        if (ocr && (language.empty() || language.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_+") != std::string::npos))
            return {false, "", "INVALID_ARGUMENT: idioma OCR inválido."};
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
            return {false, "", "FILE_NOT_FOUND: Arquivo não encontrado."};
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

            std::string text(
                utf8.begin(),
                utf8.end());

            if (ocr && text.find_first_not_of(" \t\r\n\f") == std::string::npos)
            {
                const auto executable = CompilerProcess::find({"tesseract"});
                if (executable.empty()) return {false, output, "DEPENDENCY_MISSING: tesseract"};
                const auto rect = page->page_rect();
                const double pixelsPerPoint = std::min({200.0 / 72.0, 4000.0 / std::max(1.0, rect.width()), 4000.0 / std::max(1.0, rect.height())});
                const auto image = poppler::page_renderer{}.render_page(page.get(), pixelsPerPoint * 72, pixelsPerPoint * 72);
                const auto dir = fs::temp_directory_path() / boost::filesystem::unique_path("agent-ocr-%%%%-%%%%-%%%%").string();
                if (!fs::create_directory(dir)) return {false, output, "Falha ao criar diretório de OCR."};
                struct Cleanup { fs::path dir; ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); } } cleanup{dir};
                const auto png = dir / "page.png";
                if (!image.is_valid() || !image.save(png.string(), "png"))
                    return {false, output, "Falha ao renderizar página para OCR."};
                auto recognized = CompilerProcess::run(executable, {png.string(), "stdout", "-l", language});
                if (!recognized.executed || recognized.exitCode != 0 || recognized.truncated || recognized.timedOut)
                    return {false, output, "OCR_FAILED: " + recognized.error};
                text = recognized.output;
            }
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