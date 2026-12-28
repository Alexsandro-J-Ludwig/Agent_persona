
#include "internalTools.h"
#include "definitions.h"
#include "compilerProcess.h"
#include <boost/filesystem.hpp>

#include <boost/version.hpp>
#if BOOST_VERSION >= 108600
#  include <boost/process/v1.hpp>
#include <boost/version.hpp>
#if BOOST_VERSION >= 108600
namespace bp = boost::process::v1;
#else
namespace bp = boost::process;
#endif
#else
#  include <boost/process.hpp>
namespace bp = boost::process;
#endif

#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <atomic>
#include <algorithm>
#include <cctype>
#include <vector>
#include <string>

namespace fs = std::filesystem;
#include <boost/version.hpp>
#if BOOST_VERSION >= 108600
namespace bp = boost::process::v1;
#else
namespace bp = boost::process;
#endif

namespace
{
    using ProcessResult = CompilerProcess::Result;

    // ====== EXECUÇÃO COM SAÍDA LIMITADA E SEM INTERPRETADOR DE COMANDOS ======
    static ProcessResult runProcess(
        const std::string &executable,
        const std::vector<std::string> &arguments)
    {
        return CompilerProcess::run(executable, arguments);
    }
    // Localiza executáveis no PATH.
    static std::string findExecutable(
        const std::vector<std::string> &candidates)
    {
        for (const auto &candidate : candidates)
        {
            const auto path = bp::search_path(candidate);

            if (!path.empty())
                return path.string();
        }

        return {};
    }

    // Cria diretório temporário para arquivos intermediários.
    static fs::path createTempDirectory()
    {
        const fs::path directory =
            fs::temp_directory_path() /
            boost::filesystem::unique_path("IncubeAgent_Syntax_%%%%-%%%%-%%%%").string();

        fs::create_directories(directory);

        return directory;
    }

    static std::string normalizeExtension(const fs::path &path)
    {
        std::string extension = path.extension().string();

        std::transform(
            extension.begin(),
            extension.end(),
            extension.begin(),
            [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });

        return extension;
    }

    // Executa validadores que utilizam Python.
    static ProcessResult runPythonValidator(
        const fs::path &file,
        const std::string &script)
    {
        const std::string python = findExecutable(
            {"python3", "python"});

        if (python.empty())
        {
            return {
                -1,
                "",
                "Interpretador Python 3 não encontrado.",
                false};
        }

        return runProcess(
            python,
            {"-c",
             script,
             fs::absolute(file).string()});
    }

    // C e C++
    static ProcessResult analyzeCpp(const fs::path &file)
    {
        const std::string extension = normalizeExtension(file);

        const bool isC = extension == ".c";

        const std::string compiler = findExecutable(
            isC
                ? std::vector<std::string>{"gcc", "clang"}
                : std::vector<std::string>{"g++", "clang++"});

        if (compiler.empty())
        {
            return {
                -1, "",
                isC
                    ? "Compilador GCC/Clang para C não encontrado no PATH."
                    : "Compilador G++/Clang++ não encontrado no PATH.",
                false};
        }

        std::vector<std::string> args = {
            "-fsyntax-only",
            "-Wall",
            "-Wextra",
            isC ? "-std=c17" : "-std=c++20"};

        if (extension == ".h" || extension == ".hpp")
        {
            args.push_back("-x");
            args.push_back("c++-header");
        }

        args.push_back(fs::absolute(file).string());

        return runProcess(compiler, args);
    }

    // Python: análise sintática sem executar o programa.
    static ProcessResult analyzePython(const fs::path &file)
    {
        const std::string python = findExecutable({"python3", "python"});

        if (python.empty())
            return {-1, "", "Interpretador Python 3 não encontrado.", false};

        return runProcess(
            python,
            {"-c", "import pathlib,sys; p=pathlib.Path(sys.argv[1]); compile(p.read_bytes(),str(p),'exec')", fs::absolute(file).string()});
    }

    // Java
    static ProcessResult analyzeJava(const fs::path &file)
    {
        const std::string compiler = findExecutable({"javac"});

        if (compiler.empty())
        {
            return {
                -1, "",
                "Compilador javac não encontrado. Instale um JDK.",
                false};
        }

        try
        {
            const fs::path temp = createTempDirectory();

            const auto result = runProcess(
                compiler,
                {"-proc:none",
                 "-d",
                 temp.string(),
                 fs::absolute(file).string()});

            fs::remove_all(temp);

            return result;
        }
        catch (const std::exception &e)
        {
            return {-1, "", e.what(), false};
        }
    }

    // Rust
    static ProcessResult analyzeRust(const fs::path &file)
    {
        const std::string compiler = findExecutable({"rustc"});

        if (compiler.empty())
        {
            return {
                -1, "",
                "Compilador Rust (rustc) não encontrado.",
                false};
        }

        try
        {
            const fs::path temp = createTempDirectory();
            const fs::path output = temp / "analysis.rmeta";

            const auto result = runProcess(
                compiler,
                {"--edition=2021", "--crate-name", "incube_program", "--emit=metadata",
                 "-o",
                 output.string(),
                 fs::absolute(file).string()});

            fs::remove_all(temp);

            return result;
        }
        catch (const std::exception &e)
        {
            return {-1, "", e.what(), false};
        }
    }

    // C#
    static ProcessResult analyzeCSharp(const fs::path &file)
    {
        const std::string compiler = findExecutable(
            {"csc", "mcs"});

        if (compiler.empty())
        {
            return {
                -1, "",
                "Compilador C# não encontrado. "
                "Instale Roslyn (csc) ou Mono (mcs).",
                false};
        }

        try
        {
            const fs::path temp = createTempDirectory();
            const fs::path output = temp / "analysis.dll";

            const bool isMcs =
                fs::path(compiler).filename().string().find("mcs") != std::string::npos;

            const auto result = runProcess(
                compiler,
                isMcs
                    ? std::vector<std::string>{
                          "-target:library",
                          "-out:" + output.string(),
                          fs::absolute(file).string()}
                    : std::vector<std::string>{"/nologo", "/target:library", "/out:" + output.string(), fs::absolute(file).string()});

            fs::remove_all(temp);

            return result;
        }
        catch (const std::exception &e)
        {
            return {-1, "", e.what(), false};
        }
    }

    // XML
    static ProcessResult analyzeXml(const fs::path &file)
    {
        return runPythonValidator(
            file,
            R"(
import sys
import xml.etree.ElementTree as ET

ET.parse(sys.argv[1])
)");
    }

    // YAML
    static ProcessResult analyzeYaml(const fs::path &file)
    {
        return runPythonValidator(
            file,
            R"(
import sys
import yaml

with open(sys.argv[1], encoding="utf-8") as f:
    list(yaml.safe_load_all(f))
)");
    }

    // TOML
    static ProcessResult analyzeToml(const fs::path &file)
    {
        return runPythonValidator(
            file,
            R"(
import sys

try:
    import tomllib
except ImportError:
    import tomli as tomllib

with open(sys.argv[1], "rb") as f:
    tomllib.load(f)
)");
    }

    // INI
    static ProcessResult analyzeIni(const fs::path &file)
    {
        return runPythonValidator(
            file,
            R"(
import sys
import configparser

parser = configparser.ConfigParser(strict=True)
parser.read(sys.argv[1], encoding="utf-8")
)");
    }

    // CSV
    static ProcessResult analyzeCsv(const fs::path &file)
    {
        return runPythonValidator(
            file,
            R"(
import sys
import csv

with open(sys.argv[1], encoding="utf-8-sig", newline="") as f:
    reader = csv.reader(f, strict=True)
    rows = list(reader)

if rows:
    width = len(rows[0])
    if any(len(row) != width for row in rows):
        raise ValueError("Quantidade de colunas inconsistente")
)");
    }

    // Markdown
    static ProcessResult analyzeMarkdown(const fs::path &file)
    {
        const std::string analyzer =
            findExecutable({"markdownlint-cli2"});

        if (analyzer.empty())
        {
            return {
                -1, "",
                "Analisador markdownlint-cli2 não encontrado.",
                false};
        }

        return runProcess(
            analyzer,
            {fs::absolute(file).string()});
    }

    static ProcessResult analyzeAdditional(const fs::path &file, const std::string &extension)
    {
        std::vector<std::string> candidates;
        std::vector<std::string> arguments;
        const auto path = fs::absolute(file).string();
        if (extension == ".php")
        {
            candidates = {"php"};
            arguments = {"-n", "-l", path};
        }
        else if (extension == ".go")
        {
            candidates = {"gofmt"};
            arguments = {"-e", path};
        }
        else if (extension == ".lua")
        {
            candidates = {"luac", "luac5.4", "luac5.3"};
            arguments = {"-p", path};
        }
        else
        {
            candidates = {"node", "nodejs"};
            if (extension == ".js" || extension == ".mjs" || extension == ".cjs")
                arguments = {"--check", path};
            else
                arguments = {"-e", R"(
const fs = require('fs'), path = require('path');
const filename = process.argv[1], ext = path.extname(filename).toLowerCase();
function dependency(name) {
    const roots = [process.cwd(), path.dirname(filename), path.dirname(process.execPath),
        path.resolve(path.dirname(process.execPath), '../lib'),
        path.join(process.env.APPDATA || '', 'npm')];
    try { return require(require.resolve(name, {paths: roots})); }
    catch (e) { console.error('Missing validator package: ' + name); process.exit(78); }
}
(async () => {
    const source = fs.readFileSync(filename, 'utf8');
    if (ext === '.css') {
        dependency('css-tree').parse(source, {
            onParseError(error) { throw error; }
        });
    } else if (ext === '.html') {
        const {HtmlValidate} = dependency('html-validate');
        const report = await new HtmlValidate({extends: ['html-validate:recommended']})
            .validateString(source, filename);
        for (const result of report.results)
            for (const message of result.messages)
                console.error(message.line + ':' + message.column + ' ' + message.message);
        if (!report.valid) process.exitCode = 1;
    } else {
        const ts = dependency('typescript');
        const result = ts.transpileModule(source, {
            fileName: filename, reportDiagnostics: true,
            compilerOptions: {jsx: ts.JsxEmit.Preserve, target: ts.ScriptTarget.Latest}
        });
        const errors = (result.diagnostics || []).filter(d => d.category === ts.DiagnosticCategory.Error);
        for (const error of errors)
            console.error(ts.flattenDiagnosticMessageText(error.messageText, '\n'));
        if (errors.length) process.exitCode = 1;
    }
})().catch(error => { console.error(error.message); process.exitCode = 1; });
)", path};
        }
        const auto executable = findExecutable(candidates);
        if (executable.empty())
            return {-1, "", "Validador ausente no PATH: " + candidates.front(), false};
        auto result = runProcess(executable, arguments);
        if (result.exitCode == 78)
            result.executed = false;
        return result;
    }

    // JSON
    static ProcessResult analyzeJson(const fs::path &file)
    {
        std::ifstream input(file);

        if (!input.is_open())
            return {-1, "", "Não foi possível abrir o JSON.", false};

        const json parsed = json::parse(input, nullptr, false);

        if (parsed.is_discarded())
            return {1, "", "JSON inválido.", true};

        return {0, "JSON válido.", "", true};
    }
} // namespace

ToolResult InternalTools::checkSyntax(const std::string &arguments)
{
    namespace fs = std::filesystem;

    try
    {
        const auto args = json::parse(arguments);

        if (args.value("inventory", false))
        {
            json inventory = json::object();
            auto record = [&](const std::string &format, bool available, const std::string &dependency) {
                inventory[format] = {{"available", available}, {"dependency", dependency}};
            };
            for (const auto &[format, names] : std::map<std::string, std::vector<std::string>>{
                {"c", {"gcc","clang"}}, {"cpp", {"g++","clang++"}}, {"java", {"javac"}},
                {"rs", {"rustc"}}, {"cs", {"csc","mcs"}}, {"go", {"gofmt"}},
                {"lua", {"luac","luac5.4","luac5.3"}}, {"php", {"php"}}, {"md", {"markdownlint-cli2"}}})
                record(format, !findExecutable(names).empty(), names.front());
            record("json", true, "built-in");
            const auto python = findExecutable({"python3","python"});
            const auto pythonOk = !python.empty() && runProcess(python, {"-c","pass"}).exitCode == 0;
            for (const auto *format : {"py","xml","ini","csv"}) record(format, pythonOk, "Python 3");
            record("yaml/yml", pythonOk && runProcess(python, {"-c","import yaml"}).exitCode == 0, "Python 3 + PyYAML");
            record("toml", pythonOk && runProcess(python, {"-c","try: import tomllib\nexcept ImportError: import tomli"}).exitCode == 0, "Python 3 + tomllib/tomli");
            const auto node = findExecutable({"node","nodejs"});
            record("js/mjs/cjs", !node.empty(), "Node.js");
            for (const auto &[format, package] : std::map<std::string,std::string>{{"css","css-tree"},{"html","html-validate"},{"ts/jsx/tsx","typescript"}})
            {
                const std::string script = "const p=require('path');require.resolve(process.argv[1],{paths:[process.cwd(),process.argv[2],p.dirname(process.execPath),p.resolve(p.dirname(process.execPath),'../lib'),p.join(process.env.APPDATA||'','npm')]})";
                record(format, !node.empty() && runProcess(node, {"-e", script, package, Definitions::ensure_workspace().string()}).exitCode == 0, "Node.js + " + package);
            }
            return {true, inventory.dump(), ""};
        }
        if (!args.is_object() || !args.contains("filePath") || !args["filePath"].is_string())
            return {false, "", "Argumentos inválidos. Informe filePath como string."};

        const fs::path relativePath(args["filePath"].get<std::string>());

        if (relativePath.empty() || relativePath.is_absolute() ||
            relativePath.has_root_name() || relativePath.has_root_directory())
            return {false, "", "Informe um caminho relativo à workspace."};

        const fs::path workspace = fs::canonical(Definitions::ensure_workspace());
        const fs::path file = fs::weakly_canonical(workspace / relativePath);
        const fs::path rel = file.lexically_relative(workspace);

        if (rel.empty() || *rel.begin() == "..")
            return {false, "", "O arquivo está fora da workspace."};

        if (!fs::is_regular_file(file))
            return {false, "",  "FILE_NOT_FOUND: Arquivo inexistente ou não é um arquivo regular: " + rel.string()};

        const std::string extension = normalizeExtension(file);

        if (!Definitions::allowedExt.contains(extension))
            return {false, "", "Extensão não permitida: " + extension};

        ProcessResult result;

        if (extension == ".c" || extension == ".cpp" || extension == ".h" || extension == ".hpp")
            result = analyzeCpp(file);
        else if (extension == ".py")
            result = analyzePython(file);
        else if (extension == ".rs")
            result = analyzeRust(file);
        else if (extension == ".java")
            result = analyzeJava(file);
        else if (extension == ".cs")
            result = analyzeCSharp(file);
        else if (extension == ".php" || extension == ".go" || extension == ".lua" ||
                 extension == ".js" || extension == ".mjs" || extension == ".cjs" ||
                 extension == ".ts" || extension == ".jsx" || extension == ".tsx" ||
                 extension == ".html" || extension == ".css")
            result = analyzeAdditional(file, extension);
        else if (extension == ".json")
            result = analyzeJson(file);
        else if (extension == ".xml")
            result = analyzeXml(file);
        else if (extension == ".yaml" || extension == ".yml")
            result = analyzeYaml(file);
        else if (extension == ".toml")
            result = analyzeToml(file);
        else if (extension == ".ini")
            result = analyzeIni(file);
        else if (extension == ".csv")
            result = analyzeCsv(file);
        else if (extension == ".md")
            result = analyzeMarkdown(file);
        else
            return {false, "", "Sem verificador de sintaxe para a extensão: " + extension};

        // Mapeamento do resultado.
        const char *status =
            result.timedOut         ? "timeout"
            : !result.executed     ? "tool_unavailable"
            : result.exitCode != 0 ? "syntax_error"
                                   : "success";

        const bool success = std::string_view(status) == "success";

        json report = {
            {"status", status},
            {"exitCode", result.exitCode},
            {"stdout", result.output},
            {"stderr", result.error},
            {"truncated", result.truncated}};

        return {success, report.dump(2), success ? "" : (std::string_view(status) == "tool_unavailable" ? "DEPENDENCY_MISSING: " + result.error : std::string("status: ") + status)};
    }
    catch (const json::exception &e)
    {
        return {false, "", std::string("JSON inválido: ") + e.what()};
    }
    catch (const fs::filesystem_error &e)
    {
        return {false, "", std::string("Erro de filesystem: ") + e.what()};
    }
    catch (const std::exception &e)
    {
        return {false, "", std::string("Erro ao verificar sintaxe: ") + e.what()};
    }
}
