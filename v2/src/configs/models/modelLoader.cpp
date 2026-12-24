#include "models.h"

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
#include <unistd.h>
#endif

namespace
{
    std::mutex libraryMutex;

    std::filesystem::path executableDirectory()
    {
#ifdef _WIN32
        std::wstring path(32768, L'\0');

        const DWORD length = GetModuleFileNameW(
            nullptr,
            path.data(),
            static_cast<DWORD>(path.size()));

        if (length == 0 || length >= path.size())
            throw std::runtime_error(
                "Não foi possível localizar o executável.");

        path.resize(length);

        return std::filesystem::path(path).parent_path();
#else
        return std::filesystem::read_symlink("/proc/self/exe").parent_path();
#endif
    }

    class ModelLibrary
    {
    public:
        ModelLibrary()
        {
#ifdef _WIN32
            const auto path = executableDirectory() / "libmodels.dll";
            handle = LoadLibraryW(path.c_str());

            if (!handle)
                throw std::runtime_error(
                    "Não foi possível carregar a biblioteca de modelos.");

            getModelExport = reinterpret_cast<GetModelFunction>(
                GetProcAddress(handle, "getModelExport"));
#else
            const auto path = executableDirectory() / "libmodels.so";
            handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);

            if (!handle)
            {
                const char *error = dlerror();

                throw std::runtime_error(
                    std::string("Não foi possível carregar a biblioteca de modelos: ") +
                    (error ? error : "erro desconhecido"));
            }

            dlerror();

            getModelExport = reinterpret_cast<GetModelFunction>(
                dlsym(handle, "getModelExport"));
#endif

            if (!getModelExport)
            {
                close();

                throw std::runtime_error(
                    "A função getModelExport não foi encontrada.");
            }
        }

        ~ModelLibrary()
        {
            close();
        }

        ModelLibrary(const ModelLibrary &) = delete;
        ModelLibrary &operator=(const ModelLibrary &) = delete;

        Model getModel(ModelRole role) const
        {
            const Model *model = getModelExport(role);

            if (!model)
                throw std::runtime_error(
                    "Papel de modelo inválido.");

            // Copia o modelo antes de descarregar a biblioteca.
            return *model;
        }

    private:
        using GetModelFunction = const Model *(*)(ModelRole);

#ifdef _WIN32
        HMODULE handle = nullptr;
#else
        void *handle = nullptr;
#endif

        GetModelFunction getModelExport = nullptr;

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

Model getModel(ModelRole role)
{
    std::lock_guard<std::mutex> lock(libraryMutex);

    ModelLibrary library;
    return library.getModel(role);
}
