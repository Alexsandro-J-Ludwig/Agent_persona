#include "internalTools.h"
#include "definitions.h"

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

        if ((args.contains("init") && init < 1) || (args.contains("ends") && ends < 1))
            return {false, "", "Line numbers must be positive"};

        const int start = (init > 0) ? init : 1;
        const int end = (ends > 0) ? ends : std::numeric_limits<int>::max();

        if (end < start)
            return {false, "", "Invalid line range"};

        if (!fs::is_regular_file(filePath))
            return {false, "", "FILE_NOT_FOUND: File not found"};

        // Valida se existe
        if (!fs::exists(filePath))
            return {false, "", "FILE_NOT_FOUND: File not found"};

        // Valida se o arquivo é um código
        if (!Definitions::allowedExt.contains(filePath.extension().string()))
            return {false, "", "Tipo de arquivo não suportado"};

        if (looksBinary(filePath))
            return {false, "", "Binary file, not readable as text"};

        std::ifstream file(filePath, std::ios::binary);
        if (!file.is_open())
            return {false, "", "Could not open file"};

        std::string code;
        std::string line;
        int currentLine = 1;
        int totalLines = 0;

        // Le todo o arquivo informado no caminho
        while (std::getline(file, line))
        {
            if (!file.eof() && line.ends_with('\r'))
                line.pop_back();

            ++totalLines;

            if (currentLine >= start && currentLine <= end)
            {
                const std::string numberedLine = std::to_string(currentLine) + ": " + line + "\n";
                code += numberedLine;
            }

            ++currentLine;
        }

        if (file.bad())
            return {false, "", "Could not read file"};

        std::string header = "// total_lines=" + std::to_string(totalLines) +
                             ", truncated=false, size_bytes=" + std::to_string(fs::file_size(filePath));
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
