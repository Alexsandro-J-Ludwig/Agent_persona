#include "internalTools.h"
#include "definitions.h"

#ifdef _WIN32
#define NOMINMAX
#endif

#include <fstream>
#include <format>
#include <vector>
#include <string>
#include <algorithm>
#include <random>
#include <cstdint>
#include <atomic>
#include <iterator>
#include <system_error>
#if defined(_WIN32)
#include <Windows.h>
#endif

#include <system_error>

ToolResult InternalTools::editFile(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);

        if (!args.contains("filePath") || !args.contains("line") ||
            !args.contains("oldContent") || !args.contains("newContent"))
            return {false, "", "Faltam argumentos obrigatórios: filePath, line, oldContent, newContent"};

        if (!args["line"].is_number_integer())
            return {false, "", "O campo 'line' deve ser um inteiro"};

        // Uma linha é um intervalo [line, line].
        json delegated = {
            {"filePath", args["filePath"]},
            {"startLine", args["line"]},
            {"endLine", args["line"]},
            {"oldContent", args["oldContent"]},
            {"newContent", args["newContent"]}};

        return editSection(delegated.dump());
    }
    catch (const json::exception &e)
    {
        return {false, "", std::string("Argumentos inválidos: ") + e.what()};
    }
}