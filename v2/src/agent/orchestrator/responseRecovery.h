#ifndef RESPONSE_RECOVERY_H
#define RESPONSE_RECOVERY_H

#include <json.hpp>
#include <algorithm>
#include <string>

namespace ResponseRecovery
{
    inline nlohmann::json summarizeArguments(const nlohmann::json &arguments)
    {
        auto value = arguments.is_string()
                         ? nlohmann::json::parse(arguments.get<std::string>(), nullptr, false)
                         : arguments;
        nlohmann::json summary = nlohmann::json::object();
        if (!value.is_object())
            return summary;
        for (const char *key : {"filePath", "fileName", "extension", "path", "source", "destination",
                               "line", "startLine", "endLine", "group", "query", "termo", "term", "url",
                               "id", "fact", "agentPrompt", "operation", "a", "b"})
            if (value.contains(key))
            {
                if (value[key].is_string())
                {
                    const auto &text = value[key].get_ref<const std::string &>();
                    auto size = std::min<std::size_t>(text.size(), 512);
                    while (size > 0 && size < text.size() &&
                           (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80)
                        --size;
                    summary[key] = text.substr(0, size);
                }
                else if (value[key].is_number() || value[key].is_boolean())
                    summary[key] = value[key];
            }
        return summary;
    }
}

#endif
