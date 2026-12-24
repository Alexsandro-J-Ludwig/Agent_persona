#include "internalTools.h"
#include "definitions.h"
#include "src/agent/internal_tools/impl/sandbox/sandbox.h"

#include <set>
#include <chrono>
#include <cstdint>
#include <string_view>

ToolResult InternalTools::runCode(const std::string &arguments)
{
    namespace fs = std::filesystem;

    try
    {
        const auto args = json::parse(arguments);

        if (!args.is_object() || !args.contains("filePath") || !args["filePath"].is_string())
            return {false, "", "Argumentos inválidos. Informe filePath como string."};

        const std::string filePath = args["filePath"].get<std::string>();

        if (filePath.empty() || filePath.find('\0') != std::string::npos)
            return {false, "", "O caminho do arquivo não pode ser vazio."};

        Sandbox::Config config;

        auto readInteger = [&](const char *key,
                               std::uint64_t defaultValue,
                               std::uint64_t minimum,
                               std::uint64_t maximum,
                               std::uint64_t &destination) -> bool
        {
            if (!args.contains(key))
            {
                destination = defaultValue;
                return true;
            }

            const auto &value = args[key];

            if (!value.is_number_integer() && !value.is_number_unsigned())
                return false;

            const std::int64_t number = value.get<std::int64_t>();

            if (number < 0 ||
                static_cast<std::uint64_t>(number) < minimum ||
                static_cast<std::uint64_t>(number) > maximum)
                return false;

            destination = static_cast<std::uint64_t>(number);
            return true;
        };

        std::uint64_t timeout = 10;
        std::uint64_t memoryLimit = 512;
        std::uint64_t maxProcesses = 16;
        std::uint64_t maxOutput = 65536;

        if (!readInteger("timeout", 10, 1, 30, timeout) ||
            !readInteger("memoryLimitMB", 512, 16, 4096, memoryLimit) ||
            !readInteger("maxProcesses", 16, 1, 64, maxProcesses) ||
            !readInteger("maxOutputBytes", 65536, 1024, 1048576, maxOutput))
        {
            return {false, "", "Limites inválidos. Consulte os intervalos permitidos da ferramenta."};
        }

        config.timeout = std::chrono::seconds(timeout);
        config.memoryLimitMB = memoryLimit;
        config.maxProcesses = static_cast<std::uint32_t>(maxProcesses);
        config.maxOutputBytes = static_cast<std::size_t>(maxOutput);

        const fs::path requestedPath = fs::u8path(filePath);

        if (requestedPath.is_absolute() || requestedPath.has_root_name() ||
            requestedPath.has_root_directory())
            return {false, "", "Informe um caminho relativo à workspace."};

        // ====== MESMA WORKSPACE USADA NA GRAVAÇÃO, EDIÇÃO E COMPILAÇÃO ======
        const auto workspace = fs::canonical(Definitions::ensure_workspace());
        const auto baseDirectory = workspace;

        const fs::path candidate = (baseDirectory / requestedPath).lexically_normal();
        const fs::path relativePath = candidate.lexically_relative(workspace);

        if (relativePath.empty() || *relativePath.begin() == ".." ||
            candidate == workspace)
            return {false, "", "O arquivo solicitado está fora da workspace."};

        std::string extension = relativePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c)
                       { return static_cast<char>(std::tolower(c)); });

        static const std::set<std::string> executableExtensions = {".py", ".c", ".cpp", ".rs"};

        if (!executableExtensions.contains(extension))
            return {false, "", "Extensão não executável. Suportadas: .py, .c, .cpp e .rs."};

        config.workspace = workspace;
        config.sourceFile = relativePath;

        const Sandbox::Result execution = Sandbox::run(config);

        // Mapeamento do resultado.
        // Prioridade: timeout > truncamento > compilação > saída diferente de zero > sucesso.
        const char *status =
            execution.timedOut          ? "timeout"
            : execution.outputTruncated ? "limit_exceeded"
            : execution.compileFailed   ? "compile_error"
            : !execution.success || execution.exitCode != 0 ? "runtime_error"
                                        : "success";

        const bool success = std::string_view(status) == "success";

        // Erro da plataforma (sandbox falhou ao iniciar etc.) vai em "error",
        // não misturado com stderr do programa.
        std::string error;
        if (!success)
        {
            error = !execution.error.empty() ? execution.error : execution.platformError.empty()
                        ? std::string("status: ") + status
                        : execution.platformError;
        }
        else if (!execution.platformError.empty())
        {
            // Sucesso com aviso da plataforma: mantém o sucesso, sem mudar o status.
            error = execution.platformError;
        }

        json report = {
            {"status", status},
            {"exitCode", execution.exitCode},
            {"timeoutSeconds", timeout},
            {"stdout", execution.output},
            {"stderr", execution.programStderr},
            {"truncated", execution.outputTruncated}};

        return {success, report.dump(2), error};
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
        return {false, "", std::string("Falha ao executar código: ") + e.what()};
    }
}
