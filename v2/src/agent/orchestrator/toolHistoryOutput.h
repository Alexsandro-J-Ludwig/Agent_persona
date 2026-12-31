#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <json.hpp>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "src/configs/agent/contextconfig.h"

namespace ToolHistory
{
    inline std::size_t roundTokens(std::size_t usage, bool coder = false)
    {
        if (usage >= Config::urgentAt) return 2048;
        if (usage >= Config::requireAt) return 3072;
        if (usage >= Config::warnAt) return 4096;
        return coder ? 16384 : 8192;
    }

    inline constexpr std::size_t minReadTokens = 128;
    inline constexpr std::size_t maxReadTokens = 4096;

    inline std::size_t tokenBudget(std::string_view name)
    {
        if (name == "execDocker" || name == "searchFiles") return 2000;
        if (name == "readFile") return maxReadTokens;
        if (name == "editFile") return 2048;
        if (name == "listDirectory") return 1000;
        return 0;
    }

    // Zero indica um pedido inválido. A ausência do campo mantém o limite anterior.
    inline std::size_t readFileTokens(const nlohmann::json &args)
    {
        if (!args.contains("max_tokens")) return maxReadTokens;
        const auto &value = args["max_tokens"];
        if (!value.is_number_integer()) return 0;
        const auto tokens = value.get<std::uint64_t>();
        return tokens >= minReadTokens && tokens <= maxReadTokens ? tokens : 0;
    }

    struct Entry
    {
        std::string name, id, output, failure;
        std::size_t allocated = 0;
        std::size_t maxTokens = 0;

        std::size_t requested() const
        {
            auto tokens = tokenBudget(name);
            if (name == "readFile" && maxTokens)
                tokens = std::min(tokens, maxTokens);
            const auto bytes = output.size() + failure.size();
            return tokens ? std::min(bytes, tokens * 7 / 2) : bytes;
        }
    };

    // Toda ferramenta, inclusive sem teto individual, participa do mesmo orçamento.
    inline void allocate(std::vector<Entry> &entries, std::size_t tokens)
    {
        std::size_t remaining = tokens * 7 / 2; // Mesma estimativa de bytes por token do HistoryManager.
        while (remaining)
        {
            std::size_t shares = 0;
            for (const auto &entry : entries)
                if (entry.allocated < entry.requested())
                    shares += entry.failure.empty() ? 1 : 2;
            if (!shares)
                break;

            // Falhas recebem peso duplo. A sobra das respostas pequenas volta para o lote.
            const auto share = std::max<std::size_t>(1, remaining / shares);
            for (auto &entry : entries)
            {
                const auto quota = entry.failure.empty() ? share : 2 * share;
                const auto take = std::min({remaining, quota, entry.requested() - entry.allocated});
                entry.allocated += take;
                remaining -= take;
            }
        }
    }

    inline std::string_view prefix(std::string_view text, std::size_t bytes)
    {
        if (text.size() <= bytes)
            return text;
        while (bytes && (text[bytes] & 0xc0) == 0x80)
            --bytes;
        return text.substr(0, bytes);
    }

    inline std::string preview(std::string_view text, std::size_t bytes)
    {
        if (text.size() <= bytes)
            return std::string(text);
        if (bytes <= 64)
            return std::string(prefix(text, bytes));
        const auto side = (bytes - 64) / 2;
        const auto head = prefix(text, side);
        auto tail = text.size() - side;
        while (tail < text.size() && (text[tail] & 0xc0) == 0x80)
            ++tail;
        return std::format("{}\n[... {} bytes omitted ...]\n{}", head, tail - head.size(), text.substr(tail));
    }

    // Fora do workspace montado no Docker. Os logs duram até o encerramento normal do agente.
    struct TemporaryLogs
    {
        std::filesystem::path directory;
        std::atomic<unsigned> sequence{0};

        TemporaryLogs()
        {
            namespace fs = std::filesystem;
            std::random_device random;
            directory = fs::absolute(fs::temp_directory_path()) /
                        std::format("agent-tools-{:x}{:x}", random(), random());
            if (!fs::create_directory(directory))
                throw std::runtime_error("Temporary log directory already exists");
            fs::permissions(directory, fs::perms::owner_all);
        }

        ~TemporaryLogs()
        {
            std::error_code ec;
            std::filesystem::remove_all(directory, ec);
        }
    };

    inline std::string saveLog(std::string_view name, std::string_view text)
    {
        try
        {
            static TemporaryLogs logs;
            const auto path = logs.directory / std::format("{}-{}.log", name, logs.sequence.fetch_add(1));
            std::ofstream file;
            file.exceptions(std::ios::badbit | std::ios::failbit);
            file.open(path, std::ios::binary);
            std::size_t lines = 0;
            bool wrapped = false;
            // readFile pagina por linha. Divide somente linhas que seriam grandes demais para consultar.
            while (!text.empty())
            {
                const auto end = text.find('\n');
                auto line = text.substr(0, end);
                while (name == "readFile" && line.size() > 4096)
                {
                    const auto part = prefix(line, 4096);
                    file << part << '\n';
                    line.remove_prefix(part.size());
                    ++lines;
                    wrapped = true;
                }
                file << line;
                ++lines;
                if (end == std::string_view::npos)
                    break;
                file << '\n';
                text.remove_prefix(end + 1);
            }
            file.close();
            return std::format("Full output: {} lines{}. Use readFile with filePath={} and small init/ends ranges.",
                               lines, wrapped ? " (long lines wrapped)" : "", nlohmann::json(path.string()).dump());
        }
        catch (const std::exception &)
        {
            return "Temporary log unavailable.";
        }
    }

    inline std::string dockerSummary(std::string_view remaining, std::string &diagnostics)
    {
        std::string compact;
        std::size_t number = 1;
        std::string_view previous;
        while (!remaining.empty())
        {
            const auto end = remaining.find('\n');
            const auto line = remaining.substr(0, end == std::string_view::npos ? remaining.size() : end + 1);
            remaining.remove_prefix(line.size());
            compact += line;

            if (diagnostics.size() < 1200)
            {
                std::string lower(line);
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](unsigned char c) { return std::tolower(c); });
                for (const auto word : {"error", "erro:", "fatal", "fail", "panic", "exception", "traceback",
                                        "undefined reference", "segmentation fault", "assertion"})
                {
                    const auto pos = lower.find(word);
                    if (pos == std::string::npos)
                        continue;
                    const auto start = prefix(line, pos > 120 ? pos - 120 : 0).size();
                    const auto match = prefix(line.substr(start), 320);
                    if (diagnostics.find(match) == std::string::npos)
                    {
                        const auto next = remaining.substr(0, remaining.find('\n'));
                        diagnostics += std::format("\nLine {}:\n{}\n{}\n{}\n", number,
                                                   prefix(previous.substr(0, previous.find('\n')), 96),
                                                   match.substr(0, match.find('\n')), prefix(next, 96));
                    }
                    break;
                }
            }

            const auto afterLine = remaining;
            std::size_t repeats = 0;
            while (remaining.starts_with(line))
            {
                remaining.remove_prefix(line.size());
                ++repeats;
            }
            if (repeats)
            {
                const auto marker = std::format("[previous line repeated {} more times]\n", repeats);
                if (marker.size() < repeats * line.size())
                    compact += marker;
                else
                    compact += afterLine.substr(0, repeats * line.size());
            }
            previous = line;
            number += repeats + 1;
        }
        return compact;
    }

    // Limita só a cópia no histórico. O callback da interface recebe o ToolResult original.
    inline std::string render(std::string_view name, const std::string &output, const std::string &failure,
                              std::size_t limit = roundTokens(0) * 7 / 2)
    {
        if (const auto tokens = tokenBudget(name))
            limit = std::min(limit, tokens * 7 / 2);
        if (!limit)
            return {};
        if (failure.size() + output.size() <= limit)
            return failure + output;

        if (failure.size() > limit / 4)
        {
            const auto full = failure + output;
            const auto hint = saveLog(name, full) + "\n";
            if (hint.size() + 64 > limit)
                return preview(full, limit);
            return hint + preview(full, limit - hint.size());
        }

        const auto available = limit - failure.size();
        if (name == "execDocker" || name == "editFile")
        {
            auto payload = nlohmann::json::parse(output, nullptr, false);
            const bool docker = name == "execDocker";
            const auto key = docker ? "output" : "oldContent";
            if (payload.contains(key) && payload[key].is_string() &&
                (docker || (payload.contains("newContent") && payload["newContent"].is_string())))
            {
                auto original = std::move(payload[key].get_ref<std::string &>());
                std::string updated, diagnostics, hint;
                if (docker)
                {
                    hint = saveLog(name, original);
                    original = dockerSummary(original, diagnostics);
                }
                else
                {
                    updated = std::move(payload["newContent"].get_ref<std::string &>());
                    hint = saveLog(name, "=== oldContent ===\n" + original + "\n=== newContent ===\n" + updated);
                }
                // Inclui cabeçalho, escapes JSON e status no orçamento.
                for (auto bytes = available; bytes >= 128; bytes /= 2)
                {
                    if (docker)
                        payload[key] = "[Context preview] " + hint + "\n" + preview(diagnostics, bytes / 4) +
                                       preview(original, bytes / 2);
                    else
                    {
                        payload["contextPreview"] = "Edit succeeded. Only this preview is shortened. "
                            "Omission markers are not file content. If verification is needed, use readFile "
                            "with both init and ends around only the changed lines in the saved file. " + hint;
                        payload[key] = preview(original, bytes / 2);
                        payload["newContent"] = preview(updated, bytes / 2);
                    }
                    const auto result = payload.dump();
                    if (result.size() <= available)
                        return failure + result;
                }
                return failure + preview(hint, available);
            }
        }

        std::string hint = "[Context preview] ";
        // Uma leitura normal pode ser paginada na origem, exceto se uma única linha exceder o limite.
        bool canReadRange = name == "readFile";
        std::string_view remaining = output;
        while (canReadRange && !remaining.empty())
        {
            const auto line = remaining.substr(0, remaining.find('\n'));
            canReadRange = line.size() + 128 <= available;
            remaining.remove_prefix(std::min(remaining.size(), line.size() + 1));
        }
        if (canReadRange)
            hint += "Use readFile on the same file with a narrower init/ends range.";
        else
            hint += saveLog(name, output);
        hint += '\n';
        if (hint.size() + 64 >= available)
            return failure + preview(hint, available);
        auto excerpt = preview(output, available - hint.size());
        if (name == "readFile" && excerpt.starts_with("// total_lines="))
        {
            constexpr std::string_view flag = "truncated=false";
            const auto pos = excerpt.find(flag);
            if (pos < excerpt.find('\n'))
                excerpt.replace(pos, flag.size(), "truncated=true");
        }
        return failure + hint + excerpt;
    }
}
