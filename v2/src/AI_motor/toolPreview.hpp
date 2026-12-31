#pragma once

#include "src/chat/toolUpdate.hpp"
#include <json.hpp>
#include <vector>

// O motor mantém o JSON original para a execução. A prévia consome apenas
// os novos fragmentos e conserva o estado de cada chamada entre deltas.
class ToolPreview
{
    std::size_t position = 0;
    std::string key, fileName, extension, firstLine, lastLine;

    struct Container
    {
        char type;
        std::string key;
    };
    std::vector<Container> containers;
    bool inString = false;
    bool readingKey = false;
    bool startedValue = false;
    bool hasPreview = false;

    void showValue(const std::string &text, ToolUpdate &update)
    {
        if (update.name == "writeFile" && (key == "fileName" || key == "extension"))
        {
            (key == "fileName" ? fileName : extension) = text;
            if (!fileName.empty())
            {
                update.path = fileName;
                if (!extension.empty())
                    update.path += (extension.front() == '.' ? "" : ".") + extension;
            }
            return;
        }
        if (update.name == "editFile" && (key == "filePath" || key == "init" || key == "ends"))
        {
            if (key == "filePath")
                fileName = text;
            else if (key == "init")
                firstLine = text;
            else
                lastLine = text;
            update.path = fileName;
            if (!firstLine.empty())
            {
                if (!fileName.empty())
                    update.path += " | ";
                update.path += "Linha " + firstLine;
            }
            if (!firstLine.empty() && !lastLine.empty())
                update.path += lastLine == "0" ? " até o fim" : " até " + lastLine;
            return;
        }

        if (update.name == "editFile" && key == "expectedContent")
            return;

        const bool emptyEdit = !startedValue && update.name == "editFile" && key == "newContent" && text.empty();
        if (!startedValue)
        {
            if (hasPreview)
                update.chunk += "\n";
            if (key != "content" && key != "newContent" && !key.empty())
                update.chunk += key + ": ";
            hasPreview = true;
            startedValue = true;
        }
        if (emptyEdit)
            update.chunk += "Conteúdo vazio";
        else
            update.chunk += text;
    }

public:
    void append(const std::string &arguments, ToolUpdate &update)
    {
        while (position < arguments.size())
        {
            if (!inString)
            {
                const char c = arguments[position++];
                if (c == '{' || c == '[')
                {
                    containers.push_back({c, key});
                    readingKey = c == '{';
                }
                else if (c == '}' || c == ']')
                {
                    if (!containers.empty())
                    {
                        key = containers.back().key;
                        containers.pop_back();
                    }
                }
                else if (c == ',')
                    readingKey = !containers.empty() && containers.back().type == '{';
                else if (c == ':')
                    readingKey = false;
                else if (c == '"')
                {
                    inString = true;
                    startedValue = false;
                }
                else if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
                {
                    // Números e booleanos só estão completos após o delimitador.
                    const auto begin = position - 1;
                    const auto end = arguments.find_first_of(",]} \t\r\n", begin);
                    if (end == std::string::npos)
                    {
                        position = begin;
                        return;
                    }
                    startedValue = false;
                    showValue(arguments.substr(begin, end - begin), update);
                    position = end;
                }
                continue;
            }

            const auto begin = position;
            while (position < arguments.size() && arguments[position] != '"')
            {
                if (arguments[position] != '\\')
                {
                    const auto byte = static_cast<unsigned char>(arguments[position]);
                    const std::size_t length = byte < 0xC0 ? 1 : byte < 0xE0 ? 2 : byte < 0xF0 ? 3 : 4;
                    if (position + length > arguments.size())
                        break;
                    position += length;
                    continue;
                }
                // Aguarda a sequência inteira, inclusive o par substituto UTF-16.
                if (position + 1 == arguments.size())
                    break;
                std::size_t length = arguments[position + 1] == 'u' ? 6 : 2;
                if (position + length > arguments.size())
                    break;
                if (length == 6 && (arguments[position + 2] == 'D' || arguments[position + 2] == 'd') &&
                    std::string_view("89ABab").find(arguments[position + 3]) != std::string_view::npos)
                    length = 12;
                if (position + length > arguments.size())
                    break;
                position += length;
            }

            const bool closed = position < arguments.size() && arguments[position] == '"';
            const bool metadata = (update.name == "writeFile" && (key == "fileName" || key == "extension")) ||
                                  (update.name == "editFile" && key == "filePath");
            if (!closed && (readingKey || metadata))
            {
                position = begin;
                return;
            }
            if (position > begin || closed)
            {
                const auto value = nlohmann::json::parse(
                    "\"" + arguments.substr(begin, position - begin) + "\"", nullptr, false);
                if (value.is_string())
                {
                    const auto &text = value.get_ref<const std::string &>();
                    if (readingKey)
                        key = text;
                    else
                        showValue(text, update);
                }
            }
            if (!closed)
                return;
            ++position;
            inString = false;
        }
    }
};
