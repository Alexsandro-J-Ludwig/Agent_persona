#include "terminal.h"

#include <algorithm>

using namespace ftxui;

void TerminalDisplay::updateTool(const ToolUpdate &update)
{
    {
        std::lock_guard<std::mutex> lock(chat_mutex);

        if (!toolGroupMessage)
        {
            const MessageId id = ++nextId;

            ChatMessage entry;
            entry.id = id;
            entry.role = "Tools";
            entry.message = "";
            entry.label = update.name;

            messages.push_back(std::move(entry));
            pendingUiMessages.push_back(id);

            toolGroupMessage = id;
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

        auto &tools = it->tools;
        auto tool = std::find_if(tools.begin(), tools.end(), [&](const ToolEntry &entry)
                                 { return entry.id == update.id; });
        if (tool == tools.end())
        {
            tool = tools.emplace(tools.end());
            tool->id = update.id;
        }
        tool->name = update.name;
        tool->status = update.status;
        if (!update.path.empty())
            tool->path = update.path;
        tool->preview += update.chunk;
        tool->finished = update.finished;

        it->label = tools.size() == 1 ? update.name : "Tool (" + std::to_string(tools.size()) + ")";
        if (!update.finished)
            it->label += " [" + update.status + "]";

        if (update.finished)
        {
            const bool success = update.status == "OK";
            if (!update.output.empty())
                tool->result.append("**Saída:**\n\n" + update.output + "\n\n");
            if (!update.error.empty())
                tool->result.append((success ? "**Aviso:**\n\n" : "**Erro:**\n\n") + update.error + "\n\n");
            if (success && update.output.empty())
                tool->result.append("Sem saída retornada.\n\n");
            tool->result.finish();
        }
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
        for (auto &tool : it->tools)
            if (!tool.finished)
                tool.status = "Interrompida";
        if (!it->tools.empty() && !it->tools.back().finished)
            it->label = it->tools.back().name + " [Interrompida]";
        it->finished = true;
    }
    toolGroupMessage.reset();
}

void TerminalDisplay::finishToolGroup()
{
    {
        std::lock_guard<std::mutex> lock(chat_mutex);
        finishToolGroupLocked();
    }
    screen.PostEvent(Event::Custom);
}
