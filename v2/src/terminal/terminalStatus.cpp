#include "terminal.h"


using namespace ftxui;

Component TerminalDisplay::thinkingStatus()
{
    return Renderer([this]
                    {
        if (!isGenerating.load())
            return text("");

        const auto elapsed =
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - generationStart)
                .count();

        const auto minutes = elapsed / 60;
        const auto seconds = elapsed % 60;

        std::string time =
            (minutes < 10 ? "0" : "") + std::to_string(minutes) + ":" +
            (seconds < 10 ? "0" : "") + std::to_string(seconds);

        const int frame = spinnerFrame.load();

        return hbox({
            spinner(2, frame) | bold | color(Color::Yellow2),
            text(" Pensando... ") | color(Color::Yellow2),
            text(time) | color(Color::White),
        }); });
}

void TerminalDisplay::startThinking()
{
    generationStart = std::chrono::steady_clock::now();
    isGenerating.store(true);

    timerThread = std::jthread([this](std::stop_token stop)
                               {
    while (!stop.stop_requested() && isGenerating.load())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        if (!stop.stop_requested() && isGenerating.load())
        {
            ++spinnerFrame;
            screen.PostEvent(Event::Custom);
        }
    } });

    screen.PostEvent(Event::Custom);
}

double TerminalDisplay::stopThinking()
{
    isGenerating.store(false);

    if (timerThread.joinable())
    {
        timerThread.request_stop();
        timerThread.join();
    }

    screen.PostEvent(Event::Custom);

    return std::chrono::duration<double>(
               std::chrono::steady_clock::now() - generationStart)
        .count();
}

void TerminalDisplay::setStatus(const std::string &status)
{
    {
        std::lock_guard<std::mutex> lock(chat_mutex);
        statusMessage = status;
    }

    screen.PostEvent(Event::Custom);
}

Component TerminalDisplay::statusView()
{
    return Renderer([this]
                              {
    std::string status;

    {
        std::lock_guard<std::mutex> lock(chat_mutex);
        status = statusMessage;
    }

    return hbox({
        text(" ◌ " + status)
            | color(Color::Yellow),

        filler(),

        text("Modo de fala: ") | color(Color::Yellow2),
        text(audioEnabled.load() ? "ativado" : "desativado")
            | color(Color::Cyan),
        text(" | "),

        text("[Enter] Enviar")
            | color(Color::Green),

        text(" | [Ctrl + C] Sair")
            | color(Color::Red)
    })
    | bgcolor(Color::Palette256(236)); });
}
