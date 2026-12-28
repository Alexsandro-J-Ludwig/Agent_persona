#include "internalTools.h"
#include "definitions.h"
#include "fileEditRevision.hpp"

static bool looksBinary(const fs::path &p)
{
    std::ifstream f(p, std::ios::binary);
    char buf[8192];
    f.read(buf, sizeof(buf));
    const auto n = static_cast<std::size_t>(f.gcount());
    return std::find(buf, buf + n, '\0') != buf + n;
}

ToolResult InternalTools::readFile(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);

        const fs::path requestedPath = args.at("filePath").get<std::string>();
        const fs::path filePath = requestedPath.is_absolute()
                                      ? requestedPath
                                      : Definitions::ensure_workspace() / requestedPath;

        const int init = args.value("init", 0);
        const int ends = args.value("ends", 0);
        const bool forEdit = args.value("forEdit", false);

        const int start = (init > 0) ? init : 1;
        const int end = (ends > 0) ? ends : std::numeric_limits<int>::max();

        if (end < start)
            return {false, "", "Invalid line range"};

        // Descartado, a partir de agora se o modelo não informar init e nem ends, retornara o arquivo inteiro
        // if (forEdit && (init < 1 || ends < init ||
        //                static_cast<std::size_t>(ends - init + 1) > FileEditRevision::maxRangeLines))
        //     return {false, "", "Para gerar uma revisão, informe init e ends com um intervalo de até 300 linhas."};

        if (!fs::is_regular_file(filePath))
            return {false, "", "File not found"};

        // Valida se existe
        if (!fs::exists(filePath))
            return {false, "", "File not found"};

        // Valida se o arquivo é um código
        if (!Definitions::allowedExt.contains(filePath.extension().string()))
            return {false, "", "Tipo de arquivo não suportado"};

        if (looksBinary(filePath))
            return {false, "", "Binary file, not readable as text"};

        if (forEdit && fs::file_size(filePath) > FileEditRevision::maxFileBytes)
            return {false, "", "A revisão para edição exige um arquivo de até 10 MiB."};

        std::ifstream file(filePath, forEdit ? std::ios::binary : std::ios::in);
        if (!file.is_open())
            return {false, "", "Could not open file"};

        std::string code;
        std::string snapshot;
        std::string line;
        int currentLine = 1;
        int totalLines = 0;
        bool truncated = false;
        int nextInit = 0;

        // Le todo o arquivo informado no caminho
        while (std::getline(file, line))
        {
            if (forEdit)
            {
                snapshot += line;
                if (!file.eof())
                {
                    snapshot += '\n';
                    if (line.ends_with('\r'))
                        line.pop_back();
                }
                if (snapshot.size() > FileEditRevision::maxFileBytes)
                    return {false, "", "A revisão para edição exige um arquivo de até 10 MiB."};
            }

            ++totalLines;

            if (currentLine >= start && currentLine <= end && !truncated)
            {
                const std::string numberedLine = std::to_string(currentLine) + ": " + line + "\n";
                if (code.size() + numberedLine.size() > MAX_BYTES)
                {
                    truncated = true;
                    nextInit = currentLine;
                }
                else
                    code += numberedLine;
            }

            ++currentLine;
        }

        if (forEdit && (file.bad() || end > totalLines || truncated))
            return {false, "", "Não foi possível ler todo o intervalo para editar. Confira as linhas ou selecione um trecho menor."};

        std::string header = "// total_lines=" + std::to_string(totalLines) +
                             ", truncated=" + (truncated ? "true" : "false");
        if (truncated)
            header += ", next_init=" + std::to_string(nextInit);
        if (forEdit)
            header += ", revision=" + FileEditRevision::make(snapshot, start, end);
        header += "\n";

        return {true, header + code, ""};
    }
    catch (const std::exception &e)
    {
        return {
            false,
            "",
            e.what()};
    }
}
