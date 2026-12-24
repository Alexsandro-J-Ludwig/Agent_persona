#include "terminal.h"
#include "src/agent/internal_tools/impl/meta/agora/agoraTerminal.hpp"

#include <algorithm>
using namespace ftxui;

void TerminalDisplay::run(SubmitCallback onSubmit)
{
    // --------------------------------------------------------
    // Renderização do histórico
    // --------------------------------------------------------

    // Container que armazenará os componentes de cada mensagem.
    auto messageList = Container::Vertical({});

    // ============================================================
    // RENDERIZADOR DO RELATÓRIO DE PESQUISA
    // ============================================================

    auto researchRenderer = researchView();

    // Recupera mensagens que eventualmente foram adicionadas
    // antes de a interface começar a executar.
    attachPendingMessages(messageList);

    auto chatRenderer = Renderer(
        messageList,
        [messageList, this]
        {
            return messageList->Render() | focusPositionRelative(0.0f, scrollPosition) | vscroll_indicator | yframe | flex;
        });

    // --------------------------------------------------------
    // Entrada
    // --------------------------------------------------------

    auto input = displayInput(onSubmit);

    // --------------------------------------------------------
    // Barra de status
    // --------------------------------------------------------

    auto statusBar = statusView();

    // --------------------------------------------------------
    // Eventos de rolagem
    // --------------------------------------------------------

    auto chatScroll = CatchEvent(chatRenderer, [this](Event event)
                                 {
        // Teclado
        if (event == Event::PageUp)
        {
            scrollPosition = std::max(
                0.0f, scrollPosition - 0.25f);
            return true;
        }

        if (event == Event::PageDown)
        {
            scrollPosition = std::min(
                1.0f, scrollPosition + 0.25f);
            return true;
        }

        if (event == Event::Home)
        {
            scrollPosition = 0.0f;
            return true;
        }

        if (event == Event::End)
        {
            scrollPosition = 1.0f;
            return true;
        }

        // Mouse
        if (event.is_mouse())
        {
            if (event.mouse().button == Mouse::WheelUp)
            {
                scrollPosition = std::max(
                    0.0f, scrollPosition - 0.05f);
                return true;
            }

            if (event.mouse().button == Mouse::WheelDown)
            {
                scrollPosition = std::min(
                    1.0f, scrollPosition + 0.05f);
                return true;
            }
        }

        return false; });

    // --------------------------------------------------------
    // Layout e eventos globais
    // --------------------------------------------------------

    int sideSplitSize = 105;

    auto sideRenderer = Renderer(
        [this, researchRenderer]
        {
            // O modo de voz tem prioridade.
            if (audioEnabled.load())
                return voiceView();

            // Quando há pesquisa, mostra o relatório.
            if (showResearch.load())
                return researchRenderer->Render();

            return text("");
        });

    auto sideLayout = ResizableSplitLeft(
        chatScroll,
        sideRenderer,
        &sideSplitSize);

    auto agoraButton = Button("Abrir discussão da Ágora", [this]
                              {
        if (!AgoraTerminal::abrir())
            setStatus("Não foi possível abrir o terminal da Ágora. Veja os logs.");
    });
    auto layout = Container::Vertical({sideLayout,
                                       agoraButton,
                                       input});
    // Permite rolar mesmo quando o input está focado.
    auto events = CatchEvent(
        layout,
        [this, messageList](Event event)
        {
        
        if (event == Event::Custom)
        {
            attachPendingMessages(messageList);
        }

        // ====== O MODO VOZ PRESERVA AS TECLAS DE EDIÇÃO DA ENTRADA ======
        if (audioEnabled.load())
            return false;
        if (event == Event::PageUp)
        {
            scrollPosition = std::max(
                0.0f, scrollPosition - 0.25f);
            return true;
        }

        if (event == Event::PageDown)
        {
            scrollPosition = std::min(
                1.0f, scrollPosition + 0.25f);
            return true;
        }

        if (event == Event::Home)
        {
            scrollPosition = 0.0f;
            return true;
        }

        if (event == Event::End)
        {
            scrollPosition = 1.0f;
            return true;
        }

        if (event.is_mouse())
        {
            if (event.mouse().button == Mouse::WheelUp)
            {
                scrollPosition = std::max(
                    0.0f, scrollPosition - 0.05f);
                return true;
            }

            if (event.mouse().button == Mouse::WheelDown)
            {
                scrollPosition = std::min(
                    1.0f, scrollPosition + 0.05f);
                return true;
            }
        }

        return false; });

    auto init = initDisplay();
    auto ts = thinkingStatus();

    // --------------------------------------------------------
    // Renderização final
    // --------------------------------------------------------

    auto renderer = Renderer(events, [&]
                             {
    Elements elements;

    // ====== ALTERNÂNCIA ENTRE CONVERSA E PERSPECTIVA DE VOZ ======
    // ====== MODO DE VOZ ======
if (audioEnabled.load())
{
    elements.push_back(sideLayout->Render() | flex);

    if (showCommands)
        elements.push_back(commandView());

    if (AgoraTerminal::disponivel())
        elements.push_back(agoraButton->Render());

    elements.push_back(input->Render());
    elements.push_back(ts->Render());
    elements.push_back(statusBar->Render());

    return vbox(std::move(elements))
        | flex
        | borderRounded
        | color(Color::RGB(150, 210, 245))
        | bgcolor(Color::Black);
}

// ====== MODO DE PESQUISA ======
if (showResearch.load())
{
    elements.push_back(sideLayout->Render() | flex);

    if (showCommands)
        elements.push_back(commandView());

    if (AgoraTerminal::disponivel())
        elements.push_back(agoraButton->Render());

    elements.push_back(input->Render());
    elements.push_back(ts->Render());
    elements.push_back(statusBar->Render());

    return vbox(std::move(elements)) | flex;
}

    // Conversa ocupa o espaço disponível.
    elements.push_back(
        init -> Render() | flex
    );

    elements.push_back(
        chatScroll->Render() | flex
    );

    // Comandos opcionais.
    if (showCommands)
        elements.push_back(commandView());

    if (AgoraTerminal::disponivel())
        elements.push_back(agoraButton->Render());

    // Entrada fixa.
    elements.push_back(
        input->Render()
    );

    elements.push_back(
        ts->Render()
    );

    // Barra de status fixa.
    elements.push_back(
        statusBar->Render()
    );

    return vbox(std::move(elements)) | flex; });

    screen.TrackMouse(true);

    // ====== RELÓGIO VISUAL INDEPENDENTE DA INFERÊNCIA ======
    input->TakeFocus();
    voiceAnimation = std::jthread([this](std::stop_token stop)
                                  {
        bool agoraDisponivel = AgoraTerminal::disponivel();
        while (!stop.stop_requested())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            const bool atual = AgoraTerminal::disponivel();
            if (!stop.stop_requested() && (audioEnabled.load() || atual != agoraDisponivel))
                screen.PostEvent(Event::Custom);
            agoraDisponivel = atual;
        } });
    screen.Loop(renderer);
    voiceAnimation.request_stop();
    voiceAnimation.join();
}
