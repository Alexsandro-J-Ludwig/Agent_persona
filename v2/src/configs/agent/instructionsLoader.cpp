#include "instructionsLoader.h"

#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#if defined(_WIN32)
#include <windows.h>
#endif
#else
#include <dlfcn.h>
#endif

namespace
{
    std::mutex libraryMutex;

    std::filesystem::path executableDirectory()
    {
#ifdef _WIN32
        std::wstring path(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0 || length >= path.size())
            throw std::runtime_error("Não foi possível localizar o executável.");
        path.resize(length);
        return std::filesystem::path(path).parent_path();
#else
        return std::filesystem::read_symlink("/proc/self/exe").parent_path();
#endif
    }

    class InstructionLibrary
    {
    public:
        InstructionLibrary()
        {
#ifdef _WIN32
            const auto path = executableDirectory() / "libinstructions.dll";
            handle = LoadLibraryW(path.c_str());
            if (!handle)
                throw std::runtime_error("Não foi possível carregar a biblioteca de instruções.");
            getInstruction = reinterpret_cast<GetInstructionFunction>(GetProcAddress(handle, "getInstructionExport"));
#else
            const auto path = executableDirectory() / "libinstructions.so";
            handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (!handle)
            {
                const char *error = dlerror();
                throw std::runtime_error(std::string("Não foi possível carregar a biblioteca de instruções: ") +
                                         (error ? error : "erro desconhecido"));
            }
            getInstruction = reinterpret_cast<GetInstructionFunction>(dlsym(handle, "getInstructionExport"));
#endif
            if (!getInstruction)
            {
                close();
                throw std::runtime_error("A função getInstructionExport não foi encontrada.");
            }
        }

        ~InstructionLibrary() { close(); }
        InstructionLibrary(const InstructionLibrary &) = delete;
        InstructionLibrary &operator=(const InstructionLibrary &) = delete;

        std::string read(Config::Instruction instruction) const
        {
            const char *value = getInstruction(instruction);
            if (!value)
                throw std::runtime_error("Instrução inválida.");
            return value;
        }

    private:
        using GetInstructionFunction = const char *(*)(Config::Instruction);
#ifdef _WIN32
        HMODULE handle = nullptr;
#else
        void *handle = nullptr;
#endif
        GetInstructionFunction getInstruction = nullptr;

        void close()
        {
            if (!handle)
                return;
#ifdef _WIN32
            FreeLibrary(handle);
#else
            dlclose(handle);
#endif
            handle = nullptr;
        }
    };
}

std::string Config::loadInstruction(Instruction instruction)
{
    std::lock_guard<std::mutex> lock(libraryMutex);
    InstructionLibrary library;
    return library.read(instruction);
}
