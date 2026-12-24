#include "terminal.h"

#include <algorithm>

using namespace ftxui;

void TerminalDisplay::appendToolResult(
    const std::string &name,
    bool success,
    const std::string &output,
    const std::string &error)
{
    {
        std::lock_guard<std::mutex> lock(chat_mutex);

        // Only adjacent tool results share an entry. addMessage closes the run.
        if (!toolGroupMessage)
        {
            const MessageId id = ++nextId;

            ChatMessage entry;
            entry.id = id;
            entry.role = "Tools";
            entry.message = "";
            entry.label = name;

            messages.push_back(std::move(entry));
            pendingUiMessages.push_back(id);

            toolGroupMessage = id;
            toolCount = 0;
        }
        const MessageId id = *toolGroupMessage;
        auto it = std::find_if(
            messages.begin(),
            messages.end(),
            [id](const ChatMessage &entry)
            {
                return entry.id == id;
            });

        if (it == messages.end())
            return;

        const auto index = ++toolCount;
        if (index > 1)
            it->label = "Tool (" + std::to_string(index) + ")";

        std::string entry = "\n\n**(" + std::to_string(index) + ") " + name + "**";
        entry += success ? " [OK]\n\n" : " [ERRO]\n\n";
        if (!output.empty())
        {
            entry += "**Saída:**\n\n" + output + "\n\n";
        }
        if (!error.empty())
            entry += (success ? "**Aviso:**\n\n" : "**Erro:**\n\n") + error + "\n\n";
        if (success && output.empty())
            entry += "Sem saída retornada.\n\n";

        // Append under the same lock so a user message cannot close the group
        // between choosing it and recording the result.
        it->message += entry;
        it->markdown.append(entry);
    }

    screen.PostEvent(Event::Custom);
}

void TerminalDisplay::finishToolGroupLocked()
{
    if (!toolGroupMessage)
        return;

    const auto id = *toolGroupMessage;
    auto it = std::find_if(messages.begin(), messages.end(),
                           [id](const ChatMessage &entry)
                           { return entry.id == id; });
    if (it != messages.end() && !it->finished)
    {
        it->markdown.finish();
        it->finished = true;
    }
    toolGroupMessage.reset();
    toolCount = 0;
}

void TerminalDisplay::finishToolGroup()
{
    {
        std::lock_guard<std::mutex> lock(chat_mutex);
        finishToolGroupLocked();
    }
    screen.PostEvent(Event::Custom);
}
