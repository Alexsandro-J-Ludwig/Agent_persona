#include "terminal.h"

#include <algorithm>
#include <memory>
#include <ftxui/component/component_options.hpp>

using namespace ftxui;

MessageId TerminalDisplay::addMessage(
    const std::string &role,
    const std::string &message,
    bool streaming,
    std::string label)
{
    MessageId id;

    {
        std::lock_guard<std::mutex> lock(chat_mutex);

        finishToolGroupLocked();
        id = ++nextId;

        ChatMessage entry;
        entry.id = id;
        entry.role = role;
        if (role != "Thinking")
            entry.message = message;
        entry.label = std::move(label);

        entry.markdown.append(message);

        if (!streaming)
        {
            entry.markdown.finish();
            entry.finished = true;
        }

        messages.push_back(std::move(entry));
        pendingUiMessages.push_back(id);
    }

    screen.PostEvent(Event::Custom);

    return id;
}

void TerminalDisplay::appendChunk(
    MessageId id,
    const std::string &chunk)
{
    if (chunk.empty())
        return;

    {
        std::lock_guard<std::mutex> lock(chat_mutex);

        auto it = std::find_if(
            messages.begin(),
            messages.end(),
            [id](const ChatMessage &entry)
            {
                return entry.id == id;
            });

        if (it == messages.end() || it->finished)
            return;

        if (it->role != "Thinking")
            it->message += chunk;
        it->markdown.append(chunk);
    }

    screen.PostEvent(Event::Custom);
}

void TerminalDisplay::finishMessage(MessageId id)
{
    {
        std::lock_guard<std::mutex> lock(chat_mutex);

        auto it = std::find_if(
            messages.begin(),
            messages.end(),
            [id](const ChatMessage &entry)
            {
                return entry.id == id;
            });

        if (it == messages.end() || it->finished)
            return;

        it->markdown.finish();
        it->finished = true;
    }

    screen.PostEvent(Event::Custom);
}

Element TerminalDisplay::renderMessage(MessageId id, bool thinking, bool showRole)
{
        std::lock_guard<std::mutex> lock(chat_mutex);

        auto it = std::find_if(
            messages.begin(),
            messages.end(),
            [id](const ChatMessage &entry)
            {
                return entry.id == id;
            });

        if (it == messages.end())
            return text("");

        if (it->role == "Tools")
        {
            Elements entries;
            for (const auto &tool : it->tools)
            {
                entries.push_back(text(tool.name + " [" + tool.status + "]") | bold);
                if (!tool.path.empty())
                    entries.push_back(text(tool.path));
                for (std::size_t start = 0; start < tool.preview.size();)
                {
                    const auto end = tool.preview.find('\n', start);
                    entries.push_back(text(tool.preview.substr(start, end - start)));
                    if (end == std::string::npos)
                        break;
                    start = end + 1;
                }
                if (tool.finished)
                    entries.push_back(terminal_markdown::render(tool.result.document()));
            }
            return vbox(std::move(entries));
        }

        auto content = terminal_markdown::render(
            it->markdown.document());

        if (thinking)
        {
            return vbox({content | color(Color::Grey0),
                         separator()});
        }

        // Dentro de um Collapsible, não precisamos repetir
        // o nome da mensagem no conteúdo.
        if (!showRole)
        {
            return vbox({content,
                         separator()});
        }

        return vbox({hbox({text(it->role + ": ") |
                               (it->role == "User"
                                    ? color(Color::Cyan)
                                    : color(Color::Red)),
                           content | flex}),
                     separator()});
}

void TerminalDisplay::attachMessage(const Component &messageList, MessageId id)
{
        std::string role;

        {
            std::lock_guard<std::mutex> lock(chat_mutex);

            auto it = std::find_if(
                messages.begin(),
                messages.end(),
                [id](const ChatMessage &entry)
                {
                    return entry.id == id;
                });

            if (it == messages.end())
                return;

            role = it->role;
        }

        if (role == "Research")
            return;

        const bool isThinking = role == "Thinking";
        const bool isTools = role == "Tools";

        if (isThinking)
        {
            auto body = Renderer([this, id]
                                 { return renderMessage(id, true, false) | color(Color::RGB(170, 170, 190)); });
            messageList->Add(Collapsible("Think", body, false));
            return;
        }

        if (isTools)
        {
            auto expanded = std::make_shared<bool>(false);
            CheckboxOption option;
            option.transform = [this, id, expanded](EntryState state)
            {
                std::string title;
                {
                    std::lock_guard<std::mutex> lock(chat_mutex);
                    const auto it = std::find_if(messages.begin(), messages.end(),
                                                 [id](const ChatMessage &entry)
                                                 { return entry.id == id; });
                    if (it != messages.end())
                        title = it->label;
                }
                auto heading = text(title);
                if (state.active)
                    heading = heading | bold;
                if (state.focused)
                    heading = heading | inverted;
                return hbox({text(state.state ? "▼ " : "▶ "), heading});
            };

            auto body = Renderer([this, id]
                                 { return renderMessage(id, false, false); });
            messageList->Add(Container::Vertical({
                Checkbox("", expanded.get(), option),
                Maybe(body, expanded.get()),
            }));
            return;
        }

        messageList->Add(
            Renderer(
                [this, id]
                {
                    return renderMessage(id, false, true);
                }));
}

void TerminalDisplay::attachPendingMessages(const Component &messageList)
{
        std::vector<MessageId> pending;

        {
            std::lock_guard<std::mutex> lock(chat_mutex);

            pending.swap(pendingUiMessages);
        }

        for (const auto id : pending)
            attachMessage(messageList, id);
}
