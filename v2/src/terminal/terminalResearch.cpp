#include "terminal.h"


using namespace ftxui;

MessageId TerminalDisplay::beginResearch()
{
    MessageId id;

    {
        std::lock_guard<std::mutex> lock(chat_mutex);

        finishToolGroupLocked();
        id = ++nextId;

        ChatMessage entry;
        entry.id = id;
        entry.role = "Research";
        entry.message = "";
        entry.label = "Relatório da pesquisa";

        messages.push_back(std::move(entry));
        pendingUiMessages.push_back(id);

        researchMessage = id;
    }

    showResearch.store(true);
    screen.PostEvent(Event::Custom);

    return id;
}

void TerminalDisplay::appendResearchChunk(
    MessageId id,
    const std::string &chunk)
{
    appendChunk(id, chunk);
}

void TerminalDisplay::finishResearch(MessageId id)
{
    finishMessage(id);
}

Component TerminalDisplay::researchView()
{
    return Renderer(
        [this]() -> Element
        {
            std::optional<MessageId> id;

            {
                std::lock_guard<std::mutex> lock(chat_mutex);
                id = researchMessage;
            }

            if (!id)
            {
                return vbox({text("RELATÓRIO DA PESQUISA") |
                                 bold |
                                 color(Color::Cyan),

                             separator(),

                             text("Aguardando pesquisa...")});
            }

            return vbox({hbox({text("RELATÓRIO DA PESQUISA") |
                                   bold |
                                   color(Color::Cyan),

                               filler(),

                               text("WEB") | color(Color::Green)}),

                         separator(),

                         renderMessage(*id, false, false)}) |
                   borderRounded | flex;
        });
}
