#include "internalTools.h"
#include "definitions.h"

#include <filesystem>
#include <cstdio>
#include <array>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
    bool isInside(const fs::path &path, const fs::path &parent)
    {
        const auto relative = path.lexically_relative(parent);

        return !relative.empty() &&
               !relative.is_absolute() &&
               *relative.begin() != "..";
    }

    bool hasNullByte(const fs::path &path)
    {
        return path.native().find(
                   fs::path::string_type(1, fs::path::value_type{})) !=
               fs::path::string_type::npos;
    }
}

ToolResult InternalTools::copyFile(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);

        const std::string sourceName =
            args.at("source").get<std::string>();

        const std::string destinationName =
            args.at("destination").get<std::string>();

        if (sourceName.empty() || destinationName.empty())
            return {false, "", "Origem e destino são obrigatórios"};

        const fs::path rawSource(sourceName);
        if (hasNullByte(rawSource))
            return {false, "", "Caminho de origem inválido"};

        const fs::path destinationRelative(destinationName);
        if (destinationRelative.empty() ||
            destinationRelative.filename().empty() ||
            hasNullByte(destinationRelative))
        {
            return {false, "", "Destino inválido"};
        }

        // O destino obrigatoriamente deve ser relativo ao workspace.
        if (destinationRelative.is_absolute() ||
            destinationRelative.has_root_name() ||
            destinationRelative.has_root_directory())
        {
            return {false, "", "O destino deve ser relativo ao workspace"};
        }

        for (const auto &part : destinationRelative)
        {
            if (part == "..")
                return {false, "", "Destino fora do workspace"};
        }

        // Resolve o workspace antes de normalizar origem e destino.
        const fs::path workspace =
            fs::canonical(Definitions::ensure_workspace());

        // Caminhos relativos de origem são resolvidos contra o workspace (não contra o CWD).
        const fs::path sourceCandidate =
            rawSource.is_relative()
                ? (workspace / rawSource).lexically_normal()
                : rawSource;

        std::error_code statusError;
        const fs::file_status rawStatus = fs::symlink_status(sourceCandidate, statusError);
        if (statusError || rawStatus.type() == fs::file_type::not_found)
        {
            return {
                false,
                "",
                "FILE_NOT_FOUND: Origem não encontrada: " +
                    fs::absolute(sourceCandidate).string()};
        }

        if (fs::is_symlink(rawStatus))
            return {false, "", "A origem não pode ser um link simbólico"};

        const fs::path source = fs::canonical(sourceCandidate);

        const bool isDirectory = fs::is_directory(source);
        const bool isFile = fs::is_regular_file(source);

        if (!isDirectory && !isFile)
            return {false, "", "A origem não é um arquivo ou diretório válido"};

        const fs::path destination =
            (workspace / destinationRelative).lexically_normal();

        if (!isInside(destination, workspace))
            return {false, "", "Destino fora do workspace"};

        // Impede copiar o workspace para dentro de si mesmo.
        if (isDirectory &&
            (isInside(workspace, source) ||
             isInside(destination, source)))
        {
            return {
                false,
                "",
                "Não é permitido copiar um diretório para dentro dele mesmo "
                "ou de um diretório que contenha o workspace"};
        }

        // Verifica links simbólicos e tipos especiais antes da cópia.
        if (isDirectory)
        {
            for (fs::recursive_directory_iterator it(source), end;
                 it != end; ++it)
            {
                const auto status = it->symlink_status();

                if (fs::is_symlink(status))
                    return {
                        false,
                        "",
                        "A origem contém um link simbólico: " +
                            it->path().string()};

                if (!fs::is_directory(status) &&
                    !fs::is_regular_file(status))
                {
                    return {
                        false,
                        "",
                        "A origem contém um arquivo de tipo não suportado: " +
                            it->path().string()};
                }
            }
        }

        // Verifica o caminho antes de criar diretórios pais.
        const fs::path destinationParent =
            destination.parent_path();

        const fs::path resolvedParent = fs::weakly_canonical(destinationParent);
        if (!isInside(resolvedParent, workspace))
            return {false, "", "Diretório de destino fora do workspace"};

        fs::create_directories(destinationParent);

        const fs::path canonicalParent =
            fs::canonical(destinationParent);

        if (!isInside(canonicalParent, workspace))
            return {false, "", "Diretório de destino fora do workspace"};

        const fs::path finalDestination =
            canonicalParent / destination.filename();

        // Não sobrescreve arquivos ou diretórios existentes.
        if (fs::exists(finalDestination) ||
            fs::is_symlink(fs::symlink_status(finalDestination)))
        {
            return {false, "", "Já existe um arquivo ou diretório no destino: " + finalDestination.string()};
        }

        bool destinationCreated = false;
        try
        {
            if (isFile)
            {
                std::ifstream input(source, std::ios::binary);
                if (!input.is_open())
                    throw std::runtime_error("Não foi possível abrir a origem");
#ifdef _WIN32
                std::FILE *rawFile = _wfopen(finalDestination.c_str(), L"wbx");
#else
                std::FILE *rawFile = std::fopen(finalDestination.c_str(), "wbx");
#endif
                if (!rawFile)
                    throw std::runtime_error("Não foi possível criar o destino exclusivo");
                destinationCreated = true;
                std::unique_ptr<std::FILE, decltype(&std::fclose)> output(rawFile, &std::fclose);
                std::array<char, 65536> buffer;
                while (input.read(buffer.data(), buffer.size()) || input.gcount() > 0)
                {
                    const auto bytes = static_cast<std::size_t>(input.gcount());
                    if (std::fwrite(buffer.data(), 1, bytes, output.get()) != bytes)
                        throw std::runtime_error("Falha ao gravar o destino");
                }
                if (input.bad() || !input.eof())
                    throw std::runtime_error("Falha ao ler a origem");
                if (std::fclose(output.release()) != 0)
                    throw std::runtime_error("Falha ao finalizar o destino");
            }
            else
            {
                if (!fs::create_directory(finalDestination))
                    return {false, "", "Já existe um arquivo ou diretório no destino: " + finalDestination.string()};
                destinationCreated = true;

                for (fs::recursive_directory_iterator it(source), end;
                     it != end; ++it)
                {
                    const auto status = it->symlink_status();
                    const fs::path target = finalDestination / it->path().lexically_relative(source);
                    if (fs::is_directory(status))
                        fs::create_directory(target);
                    else if (fs::is_regular_file(status))
                        fs::copy_file(it->path(), target, fs::copy_options::none);
                    else
                        throw std::runtime_error("A origem mudou ou contém um tipo não suportado: " + it->path().string());
                }
            }
        }
        catch (const std::exception &e)
        {
            std::string error = "Falha na cópia: " + std::string(e.what());
            if (destinationCreated)
            {
                std::error_code cleanupError;
                fs::remove_all(finalDestination, cleanupError);
                if (cleanupError)
                    error += ". Não foi possível remover a cópia parcial " + finalDestination.string() + ": " + cleanupError.message();
                else
                    error += ". Cópia parcial removida: " + finalDestination.string();
            }
            return {false, "", error};
        }

        return {
            true,
            "Cópia concluída com sucesso: " +
                finalDestination.string(),
            ""};
    }
    catch (const json::exception &e)
    {
        return {
            false,
            "",
            std::string("Argumentos inválidos: ") + e.what()};
    }
    catch (const fs::filesystem_error &e)
    {
        return {
            false,
            "",
            std::string("Erro de filesystem: ") + e.what()};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}