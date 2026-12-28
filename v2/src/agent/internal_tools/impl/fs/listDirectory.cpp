#include "internalTools.h"
#include "definitions.h"

ToolResult InternalTools::listDirectory(const std::string &arguments)
{
    try
    {
        const auto args = json::parse(arguments);

        const std::string pathStr =
            args.value("path", ".");

        // ====== LIMITES DA PÁGINA PARA PROTEGER O CONTEXTO ======
        constexpr std::size_t maxBytes = 8192;
        const int offset = args.value("offset", 0);
        const int limit = args.value("limit", 40);

        if (offset < 0 || limit < 1 || limit > 100)
            return {false, "", "Use offset >= 0 e limit entre 1 e 100."};

        std::error_code ec;

        const fs::path requestedPath = fs::u8path(pathStr);
        const fs::path target = fs::weakly_canonical(
            requestedPath.is_absolute() ? requestedPath
                                       : Definitions::ensure_workspace() / requestedPath,
            ec);

        if (ec)
            return {false, "", ec.message()};

        if (!fs::exists(target, ec) || ec)
            return {false, "", "Diretório não encontrado."};

        if (!fs::is_directory(target, ec) || ec)
            return {false, "", "O caminho não é um diretório."};

        // ====== LISTAGEM RASA: SUBPASTAS SÃO CONSULTADAS SEPARADAMENTE ======
        fs::directory_iterator it(
            target,
            fs::directory_options::skip_permission_denied,
            ec);

        const fs::directory_iterator end;

        if (ec)
            return {false, "", ec.message()};

        std::string result;
        std::size_t index = 0;
        std::size_t returned = 0;
        bool truncated = false;
        bool incomplete = false;

        // ====== NOMES RELATIVOS, PAGINAÇÃO E LIMITE EM BYTES ======
        const auto extension = args.value("extension", std::string{});
        const auto order = args.value("order", std::string{});
        if (!order.empty() && order != "name_asc" && order != "name_desc")
            return {false, "", "INVALID_ARGUMENT: order deve ser name_asc ou name_desc."};
        std::vector<fs::directory_entry> sorted;
        if (!order.empty())
        {
            for (; it != end; it.increment(ec))
            {
                if (ec) break;
                sorted.push_back(*it);
            }
            incomplete = bool(ec);
            std::sort(sorted.begin(), sorted.end(), [&](const auto &a, const auto &b) {
                return order == "name_asc" ? a.path() < b.path() : a.path() > b.path();
            });
        }
        std::size_t position = 0;
        while (order.empty() ? it != end : position < sorted.size())
        {
            auto item = order.empty() ? *it : sorted[position++];
            if (order.empty())
            {
                it.increment(ec);
                if (ec) incomplete = true;
            }
            if (!extension.empty() && (item.path().extension() != fs::u8path(extension) || item.is_directory()))
                continue;
            if (index >= static_cast<std::size_t>(offset))
            {
                const auto utf8 = item.path().filename().u8string();
                std::string entry(reinterpret_cast<const char *>(utf8.data()), utf8.size());
                std::error_code typeError;
                if (item.is_directory(typeError))
                    entry += '/';
                entry += '\n';

                if (returned >= static_cast<std::size_t>(limit) ||
                    result.size() + entry.size() > maxBytes - 256)
                {
                    truncated = true;
                    break;
                }

                result += entry;
                ++returned;
            }

            ++index;
            if (incomplete && order.empty()) break;
        }

        const auto utf8Path = target.generic_u8string();
        std::string header = "path=" + std::string(reinterpret_cast<const char *>(utf8Path.data()), utf8Path.size()) +
                             "\nentries=" + std::to_string(returned) +
                             " truncated=" + (truncated ? "true" : "false");
        if (truncated)
            header += " next_offset=" + std::to_string(index);
        if (incomplete)
            header += " incomplete=true";
        header += "\n";

        return {true, header + result, ""};
    }
    catch (const std::exception &e)
    {
        return {false, "", e.what()};
    }
}
