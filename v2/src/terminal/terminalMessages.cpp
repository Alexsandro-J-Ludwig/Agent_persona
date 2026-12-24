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
            messageList->Add(Collapsible("Think", body));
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
