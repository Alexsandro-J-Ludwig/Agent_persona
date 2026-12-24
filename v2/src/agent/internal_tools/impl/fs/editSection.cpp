#include "internalTools.h"
#include "definitions.h"
#include "fileEditRevision.hpp"

#include <atomic>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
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

        return std::string((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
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

    ToolResult writeAtomically(const fs::path &target, const std::string &data)
    {
        static std::atomic_uint64_t tempCounter{0};

        fs::path tempPath = target;
        tempPath += std::format(".tmp_{}", tempCounter.fetch_add(1));

        {
            std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
            if (!out.is_open())
                return {false, "", "Não foi possível criar arquivo temporário"};

            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            out.flush();

            if (!out.good())
            {
                out.close();
                std::error_code ec;
                fs::remove(tempPath, ec);
                return {false, "", "Falha ao gravar arquivo temporário"};
            }
        }

#ifdef _WIN32
        if (!MoveFileExW(tempPath.c_str(), target.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            const DWORD error = GetLastError();
            std::error_code ec;
            fs::remove(tempPath, ec);

            return {false, "",
                    std::format("Falha ao substituir arquivo. Erro Windows {}: {}",
                                error,
                                std::system_category().message(static_cast<int>(error)))};
        }
#else
        std::error_code ec;
        fs::rename(tempPath, target, ec);

        if (ec)
        {
            fs::remove(tempPath, ec);
            return {false, "", "Falha ao substituir arquivo: " + ec.message()};
        }
#endif

        return {true, "", ""};
    }
}

ToolResult InternalTools::editSection(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);

        for (const char *key : {"filePath", "startLine", "endLine", "newContent"})
            if (!args.contains(key))
                return {false, "", std::string("Falta o argumento obrigatório: ") + key};

        const bool useRevision = args.contains("revision");
        if (useRevision == args.contains("oldContent"))
            return {false, "", "Informe revision ou oldContent, um por vez. Para obter revision, use readFile com forEdit=true."};

        const std::string fileName = args["filePath"].get<std::string>();
        const std::string expected = args.at(useRevision ? "revision" : "oldContent").get<std::string>();
        const std::string newContent = args["newContent"].get<std::string>();

        if (!args["startLine"].is_number_integer() || !args["endLine"].is_number_integer())
            return {false, "", "startLine e endLine devem ser inteiros"};

        const auto startRaw = args["startLine"].get<std::int64_t>();
        const auto endRaw = args["endLine"].get<std::int64_t>();

        if (startRaw < 1 || endRaw < startRaw)
            return {false, "", "Intervalo inválido: startLine começa em 1 e endLine deve ser >= startLine"};

        const size_t startLine = static_cast<size_t>(startRaw);
        const size_t endLine = static_cast<size_t>(endRaw);

        if (endLine - startLine + 1 > FileEditRevision::maxRangeLines)
            return {false, "", "A seção excede 300 linhas. Edite em partes menores."};

        if (expected.size() > 200000 || newContent.size() > 200000)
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

        // editFile também passa por aqui. Compare e grave sob o mesmo bloqueio.
        static std::mutex editMutex;
        const std::lock_guard lock(editMutex);
        const std::string content = readWholeFile(target);

        if (content.size() > FileEditRevision::maxFileBytes)
            return {false, "", "Arquivo excede o limite de 10 MB"};

        if (content.find('\0') != std::string::npos)
            return {false, "", "Arquivos binários não podem ser editados"};

        const std::string newline = detectNewline(content);
        const auto linhas = splitLines(content);

        if (endLine > linhas.size())
            return {false, "", std::format("Linha final inexistente. Total de linhas: {}", linhas.size())};

        if (useRevision)
        {
            if (expected != FileEditRevision::make(content, startLine, endLine))
                return {false, "", "A revisão não corresponde ao arquivo ou ao intervalo atual. "
                                   "Leia o trecho novamente com readFile e forEdit=true antes de repetir a edição."};
        }
        else
        {
            std::string currentBlock;
            for (size_t i = startLine - 1; i < endLine; ++i)
            {
                if (i > startLine - 1)
                    currentBlock += '\n';
                currentBlock += linhas[i];
            }
            if (currentBlock != expected)
                return {false, "", "O intervalo não corresponde a oldContent. "
                                   "Leia as mesmas linhas com readFile e forEdit=true, e repita usando revision."};
        }

        std::vector<std::string> novas(linhas.begin(), linhas.begin() + (startLine - 1));
        const auto bloco = splitLines(newContent);
        novas.insert(novas.end(), bloco.begin(), bloco.end());
        novas.insert(novas.end(), linhas.begin() + endLine, linhas.end());

        const bool endsWithNewline =
            !content.empty() && (content.back() == '\n' || content.back() == '\r');

        const auto write = writeAtomically(target, joinLines(novas, newline, endsWithNewline));
        if (!write.success)
            return write;

        return {true,
                std::format("Seção editada com sucesso.\nLinhas {}-{} substituídas por {} linha(s).",
                            startLine, endLine, bloco.size()),
                ""};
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
