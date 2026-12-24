#ifndef SANDBOX_H
#define SANDBOX_H

#include <string>
#include <filesystem>
#include <chrono>
#include <cstdint>

namespace Sandbox
{
    struct Config
    {
        std::filesystem::path workspace;
        std::filesystem::path sourceFile;

        // Tempo máximo total de compilação e execução.
        std::chrono::seconds timeout{10};

        // Limites de recursos.
        std::uint64_t memoryLimitMB = 512;
        std::uint32_t maxProcesses = 16;

        // Limite máximo combinado de stdout e stderr.
        std::size_t maxOutputBytes = 64 * 1024;
    };

    struct Result
    {
        bool success = false;
        bool compileFailed = false; // true só se a fase de compilação falhou
        bool timedOut = false;
        bool outputTruncated = false;
        int exitCode = -1;
        std::string output;        // stdout do programa
        std::string programStderr; // stderr do programa (ou do compilador)
        std::string platformError; // falhas da plataforma (sandbox, spawn, etc.)
        std::string error;
    };
    // Executa um arquivo dentro de uma sandbox isolada.
    // A implementação concreta é selecionada conforme o sistema operacional.
    Result run(const Config &config);
}

#endif