#ifndef TERMINAL_H
#define TERMINAL_H

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/table.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <optional>
#include <cstddef>
#include <stop_token>

#include "src/chat/toolUpdate.hpp"
#include "src/markdown/markdownRenderer.h"
#include "src/markdown/markdownFtxui.h"

using MessageId = std::uint64_t;

struct ToolEntry
{
    std::string id, name, status, path, preview;
    MarkdownRenderer result;
    bool finished = false;
};

struct ChatMessage
{
    MessageId id;
    std::string role;
    std::string message;
    std::string label;

    MarkdownRenderer markdown;
    std::vector<ToolEntry> tools;
    bool finished = false;
};

class TerminalDisplay
{
public:
    using SubmitCallback = std::function<void(const std::string &)>;

    // ---- Ciclo de vida ----
    void run(SubmitCallback onSubmit);

    // ---- Mensagens ----
    MessageId addMessage(
        const std::string &role,
        const std::string &message,
        bool streaming = false,
        std::string label = {});
    void appendChunk(MessageId id, const std::string &chunk);
    void finishMessage(MessageId id);

    void updateTool(const ToolUpdate &update);

    void finishToolGroup();

    // ---- Estado visível (status, áudio, "pensando") ----
    void setStatus(const std::string &status);
    void setAudioStatus(bool status);

    // ====== LEGENDA POR FRASE ENVIADA AO REPRODUTOR ======
    void showSpeechPhrase(const std::string &phrase);
    void startThinking();
    void setAwaitToken();
    double stopThinking();

    // ---- Elementos reutilizáveis ----
    ftxui::Element commandView();
    ftxui::Element spinnerElement();

    MessageId beginResearch();
    void appendResearchChunk(MessageId id, const std::string &chunk);
    void finishResearch(MessageId id);

private:
    // Requires chat_mutex. Close a consecutive run before adding another message.
    void finishToolGroupLocked();

    // ---- Construção da UI ----
    ftxui::Component initDisplay();
    ftxui::Component displayInput(SubmitCallback onSubmit);
    ftxui::Component thinkingStatus();
    // ====== PERSPECTIVA DE VOZ: CANVAS E LEGENDA ======
    ftxui::Element voiceView();

    ftxui::Component researchView();
    ftxui::Component statusView();

    // ---- Tela ----
    ftxui::ScreenInteractive screen = ftxui::ScreenInteractive::Fullscreen();

    ftxui::Element renderMessage(MessageId id, bool thinking, bool showRole);
    void attachMessage(const ftxui::Component &messageList, MessageId id);
    void attachPendingMessages(const ftxui::Component &messageList);

    // ---- Estado compartilhado entre threads (protegido por chat_mutex) ----
    std::mutex chat_mutex;
    std::vector<ChatMessage> messages;
    std::vector<MessageId> pendingUiMessages;
    std::string statusMessage;
    MessageId nextId = 0;
    std::optional<MessageId> toolGroupMessage;

    // ---- Estado atômico (lido pela UI, escrito por outras threads) ----
    std::atomic<bool> isGenerating{false};
    std::atomic<bool> audioEnabled{false};
    std::atomic<int> spinnerFrame{0};

    std::chrono::steady_clock::time_point generationStart{};
    std::jthread timerThread;

    // ====== ANIMAÇÃO VISUAL DO MODO DE VOZ ======
    std::jthread voiceAnimation;

    ftxui::Box voiceBox;

    std::deque<std::string> speechCaptions;
    std::string lastCaption;
    std::chrono::steady_clock::time_point captionStart{};

    // ---- Estado só da UI ----
    std::string prompt;
    float scrollPosition = 1.0f;

    bool showCommands = false;
    bool awaitToken = false;

    // ---- Renderização ----
    MarkdownRenderer render;

    std::optional<MessageId> researchMessage;
    std::atomic<bool> showResearch{false};
};

#endif
