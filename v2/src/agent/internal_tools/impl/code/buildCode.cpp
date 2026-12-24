#include "internalTools.h"
#include "definitions.h"
#include "compilerProcess.h"

#include <boost/filesystem.hpp>

// ====== COMPILAÇÃO COM ARTEFATO PERSISTENTE; NÃO EXECUTA O PROGRAMA ======
ToolResult InternalTools::buildCode(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);
        const fs::path relative = fs::u8path(args.at("filePath").get<std::string>());
        const auto workspace = fs::canonical(Definitions::ensure_workspace());
        const auto source = fs::weakly_canonical(workspace / relative);
        const auto rel = source.lexically_relative(workspace);
        if (relative.empty() || relative.is_absolute() || relative.has_root_name() ||
            rel.empty() || *rel.begin() == ".." || !fs::is_regular_file(source))
            return {false, "", "Informe um arquivo existente relativo à workspace."};

        auto syntax = checkSyntax(json{{"filePath", relative.generic_string()}}.dump());
        if (!syntax.success)
            return {false, syntax.output, "Análise de sintaxe falhou: " + syntax.error};

        std::string ext = source.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext != ".cpp" && ext != ".c" && ext != ".rs")
            return {false, "", "Executável nativo suportado para .c, .cpp e .rs autocontidos. Scripts não são executáveis nativos."};

        const auto compiler = CompilerProcess::find(ext == ".rs" ? std::vector<std::string>{"rustc"} :
            (ext == ".c" ? std::vector<std::string>{"gcc", "clang"} : std::vector<std::string>{"g++", "clang++"}));
        if (compiler.empty())
            return {false, "", "Compilador não encontrado no PATH."};

        // ====== SAÍDA ÚNICA, SEM SOBRESCREVER BINÁRIOS DE OUTRA TAREFA ======
        fs::create_directories(workspace / "build");
        const auto buildRoot = fs::canonical(workspace / "build");
        const auto buildRelative = buildRoot.lexically_relative(workspace);
        if (buildRelative.empty() || *buildRelative.begin() == "..")
            return {false, "", "O diretório build resolve para fora da workspace."};

        const auto directory = buildRoot / boost::filesystem::unique_path("artifact-%%%%-%%%%").string();
        fs::create_directories(directory);
        auto artifact = directory / source.stem();
#ifdef _WIN32
        artifact += ".exe";
#endif
        std::vector<std::string> flags;
        if (ext == ".rs")
            flags = {"--edition=2021", "--crate-name", "incube_program", "-O"};
        else
        {
            flags = {ext == ".c" ? "-std=c17" : "-std=c++20", "-O2", "-Wall", "-Wextra"};
#ifdef _WIN32
            if (fs::path(compiler).filename().string().find("clang") == std::string::npos)
                flags.push_back("-static");
#endif
        }
        flags.insert(flags.end(), {source.string(), "-o", artifact.string()});
        const auto result = CompilerProcess::run(compiler, flags);
        const bool success = result.executed && !result.timedOut && result.exitCode == 0 && fs::is_regular_file(artifact);
        json report = {{"status", success ? "success" : "compile_error"},
                       {"syntaxChecked", true}, {"exitCode", result.exitCode},
                       {"stdout", result.output}, {"stderr", result.error},
                       {"timedOut", result.timedOut}, {"truncated", result.truncated},
                       {"executedProgram", false}};
        if (success)
            report["artifact"] = artifact.generic_string();
        else
        {
            std::error_code ignored;
            fs::remove(artifact, ignored);
            fs::remove(directory, ignored);
        }
        return {success, report.dump(2), success ? "" : "Falha ao compilar. Consulte stderr; nenhum executável foi entregue."};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}

// Validação automática após gravação ou edição.
ToolResult InternalTools::validateCodeFile(const std::string &path)
{
    auto ext = fs::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto args = json{{"filePath", path}}.dump();
    if (ext == ".c" || ext == ".cpp" || ext == ".rs")
        return buildCode(args);
    if (ext == ".py" || ext == ".h" || ext == ".hpp" || ext == ".java" || ext == ".cs")
        return checkSyntax(args);
    if (ext == ".js" || ext == ".ts" || ext == ".html" || ext == ".css")
        return {true, "Aviso de validação\nValidação automática indisponível para " + ext + ".", ""};
    return {true, "Arquivo de dados/documentação: compilação não aplicável.", ""};
}
