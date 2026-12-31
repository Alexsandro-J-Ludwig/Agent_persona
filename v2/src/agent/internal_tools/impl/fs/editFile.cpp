#include "internalTools.h"
#include "definitions.h"
#include "fileEditRevision.hpp"

#include <cstdio>
#include <random>
#include <cstdint>
#include <format>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#if defined(_WIN32)
#include <Windows.h>
#endif
#endif

namespace fs = std::filesystem;

namespace
{
    std::string readWholeFile(const fs::path &target)
    {
        std::ifstream in(target, std::ios::binary);
        if (!in.is_open())
            throw std::runtime_error("Não foi possível abrir o arquivo");

        const auto size = fs::file_size(target);
        if (size > FileEditRevision::maxFileBytes)
            throw std::runtime_error("Arquivo excede o limite de 25 MiB");

        std::string content(size, '\0');
        if (!in.read(content.data(), static_cast<std::streamsize>(size)) ||
            in.peek() != std::char_traits<char>::eof() || in.bad())
            throw std::runtime_error("Leitura incompleta ou arquivo alterado. Releia antes de editar.");
        return content;
    }

    std::string normalizeLineEndings(std::string_view text)
    {
        std::string normalized;
        normalized.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
                continue;
            normalized += text[i];
        }
        return normalized;
    }

    std::vector<std::string> splitLines(const std::string &content)
    {
        std::vector<std::string> linhas;
        size_t start = 0;

        while (start < content.size())
        {
            size_t end = content.find('\n', start);

            if (end == std::string::npos)
            {
                linhas.push_back(content.substr(start));
                break;
            }

            size_t length = end - start;
            if (length > 0 && content[start + length - 1] == '\r')
                --length;

            linhas.push_back(content.substr(start, length));
            start = end + 1;
        }

        return linhas;
    }

    std::string detectNewline(const std::string &content)
    {
        return content.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    }

    std::string joinLines(const std::vector<std::string> &linhas,
                          const std::string &newline,
                          bool endsWithNewline)
    {
        std::string out;

        for (size_t i = 0; i < linhas.size(); ++i)
        {
            out += linhas[i];
            if (i + 1 < linhas.size() || endsWithNewline)
                out += newline;
        }

        return out;
    }

    ToolResult writeAtomically(const fs::path &target, const std::string &data, const std::string &original)
    {
        fs::path tempPath = target;
        tempPath += std::format(".tmp_{:x}", std::random_device{}());
#ifdef _WIN32
        auto *out = _wfopen(tempPath.c_str(), L"wbx");
#else
        auto *out = std::fopen(tempPath.c_str(), "wbx");
#endif
        if (!out)
            return {false, "", "Não foi possível criar arquivo temporário"};

        struct Cleanup
        {
            const fs::path &path;
            bool active = true;
            ~Cleanup()
            {
                std::error_code ec;
                if (active)
                    fs::remove(path, ec);
            }
        } cleanup{tempPath};

        std::error_code ec;
#ifndef _WIN32
        const auto permissions = fs::status(target, ec).permissions();
        if (!ec)
            fs::permissions(tempPath, permissions & fs::perms::all, ec);
#endif
        const bool written = !ec && std::fwrite(data.data(), 1, data.size(), out) == data.size();
        if (std::fclose(out) != 0 || !written)
            return {false, "", "Falha ao gravar arquivo temporário ou preservar permissões"};

        if (readWholeFile(target) != original)
            return {false, "", "Arquivo alterado durante a edição. Releia antes de tentar novamente."};

#ifdef _WIN32
        if (!MoveFileExW(tempPath.c_str(), target.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            const DWORD error = GetLastError();
            return {false, "",
                    std::format("Falha ao substituir arquivo. Erro Windows {}: {}",
                                error,
                                std::system_category().message(static_cast<int>(error)))};
        }
#else
        fs::rename(tempPath, target, ec);

        if (ec)
            return {false, "", "Falha ao substituir arquivo: " + ec.message()};
#endif
        cleanup.active = false;
        return {true, "", ""};
    }
}

ToolResult InternalTools::editFile(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);

        const auto lineArgument = [&](const char *key) -> std::string
        {
            if (!args.contains(key))
                return "ausente";
            return args[key].is_number_integer() ? args[key].dump() : "inválido";
        };
        Log::write("EDIT", std::format("filePath={} init={} ends={}",
            args.contains("filePath") && args["filePath"].is_string() ? args["filePath"].dump() : "inválido",
            lineArgument("init"), lineArgument("ends")));

        for (const char *key : {"filePath", "newContent"})
            if (!args.contains(key))
                return {false, "", std::string("Falta o argumento obrigatório: ") + key};

        // Um nome de parâmetro incorreto não pode virar substituição integral.
        for (const auto &[key, value] : args.items())
            if (key != "filePath" && key != "newContent" && key != "init" && key != "ends" && key != "expectedContent")
                return {false, "", "Parâmetro desconhecido em editFile: " + key};

        const std::string fileName = args["filePath"].get<std::string>();
        const std::string newContent = args["newContent"].get<std::string>();

        if (fileName.find('\0') != std::string::npos || newContent.find('\0') != std::string::npos)
            return {false, "", "filePath e newContent não podem conter bytes nulos"};

        if (args.contains("init") != args.contains("ends"))
            return {false, "", args.contains("init")
                ? "editFile: falta ends. Para uma linha, use ends igual a init. Use ends=0 somente para substituir até o fim."
                : "editFile: falta init. Informe a primeira linha (a partir de 1) junto com ends."};

        const bool wholeFile = !args.contains("init");
        if (wholeFile && args.contains("expectedContent"))
            return {false, "", "expectedContent exige init e ends."};
        if (!wholeFile && (!args.contains("expectedContent") || !args["expectedContent"].is_string()))
            return {false, "", "Informe expectedContent com o texto original do intervalo, sem numeração."};
        if (!wholeFile && (!args["init"].is_number_integer() || !args["ends"].is_number_integer()))
            return {false, "", "init e ends devem ser inteiros"};

        const auto startLine = args.value("init", std::int64_t{1});
        const auto endLine = args.value("ends", std::int64_t{0});
        if (startLine < 1 || (endLine != 0 && endLine < startLine))
            return {false, "", "Intervalo inválido: init começa em 1 e ends deve ser >= init (ou 0 para o fim)"};

        if (newContent.size() > 200000)
            return {false, "", "Conteúdo excede o limite de 200000 bytes"};

        const fs::path workspace = fs::canonical(Definitions::ensure_workspace());
        const fs::path relativePath(fileName);

        if (relativePath.is_absolute() || relativePath.has_root_name())
            return {false, "", "Caminhos absolutos não são permitidos"};

        const fs::path target = fs::weakly_canonical(workspace / relativePath);
        const auto rel = target.lexically_relative(workspace);

        if (rel.empty() || *rel.begin() == "..")
            return {false, "", "Caminho fora do workspace de desenvolvimento"};

        if (!fs::is_regular_file(target))
            return {false, "", "Arquivo não encontrado ou não é um arquivo regular"};

        if (!Definitions::allowedExt.contains(target.extension().string()))
            return {false, "", "Extensão de arquivo não permitida"};

        // Leia e grave sob o mesmo bloqueio.
        static std::mutex editMutex;
        const std::lock_guard lock(editMutex);
        const std::string content = readWholeFile(target);

        if (content.find('\0') != std::string::npos)
            return {false, "", "Arquivos binários não podem ser editados"};

        std::string previous, updated;
        if (wholeFile)
        {
            previous = content;
            updated = newContent;
        }
        else
        {
            // Mesma numeração do readFile: a quebra final não cria uma linha extra.
            std::size_t begin = 0, end = 0;
            std::int64_t line = 0;
            while (end < content.size())
            {
                if (++line == startLine)
                    begin = end;
                const auto lf = content.find('\n', end);
                end = lf == std::string::npos ? content.size() : lf + 1;
                if (line == endLine)
                    break;
            }
            if (startLine > line || endLine > line)
                return {false, "", std::format("Intervalo inexistente. Total de linhas: {}. Releia o arquivo.", line)};

            // Só normaliza as linhas substituídas. O restante permanece byte a byte.
            const auto selected = content.substr(begin, end - begin);
            previous = normalizeLineEndings(selected);
            if (previous.ends_with('\n'))
                previous.pop_back();

            // A leitura pode ter ocorrido antes de outra edição deslocar as linhas.
            if (previous != normalizeLineEndings(args["expectedContent"].get_ref<const std::string &>()))
                return {false, "", "Trecho divergente. Arquivo intacto. Releia com readFile e confira init, ends e expectedContent."};

            const auto newline = detectNewline(selected.find('\n') == std::string::npos ? content : selected);
            const auto replacement = joinLines(splitLines(newContent), newline, selected.ends_with('\n'));
            updated = content.substr(0, begin) + replacement + content.substr(end);
        }

        if (updated.size() > FileEditRevision::maxFileBytes)
            return {false, "", "A edição excederia o limite de 25 MiB"};

        const std::string result = json({{"oldContent", previous}, {"newContent", newContent}}).dump();
        if (updated == content)
            return {true, result, ""};
        const auto write = writeAtomically(target, updated, content);
        if (!write.success)
            return write;

        return {true, result, ""};
    }
    catch (const json::exception &e)
    {
        return {false, "", std::string("Argumentos inválidos: ") + e.what()};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}
