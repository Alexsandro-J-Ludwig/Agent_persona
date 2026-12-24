#pragma once

#include <webview/webview.h>

#include <atomic>
#include <chrono>
#include <mutex>

#include "src/chat/iChatView.hpp"

class WinUiView : public IChatView
{
public:
    void run(SubmitCallback onPrompt) override;
    void setChatControls(ControlCallback controls) override;

    MessageId addMessage(const std::string &role, const std::string &text,
                         bool streaming = false) override;
    void appendChunk(MessageId id, const std::string &chunk) override;
    void finishMessage(MessageId id) override;

    MessageId beginResearch() override;
    void appendResearchChunk(MessageId id, const std::string &chunk) override;
    void finishResearch(MessageId id) override;

    void appendToolResult(const std::string &name, bool success,
                          const std::string &output, const std::string &error) override;
    void finishToolGroup() override;

    void setStatus(const std::string &status) override;
    void setAudioStatus(bool audio) override;
    void startThinking() override;
    double stopThinking() override;
    void showSpeechPhrase(const std::string &phrase) override;

private:
    static void onSend(const char *seq, const char *req, void *arg);
    static void onChatControl(const char *seq, const char *req, void *arg);
    static void renderMarkdown(const char *seq, const char *req, void *arg);
    void eval(std::string script);

    std::mutex dispatchMutex_;
    webview_t window_ = nullptr;
    std::string pendingScript_;

    SubmitCallback onPrompt_;
    ControlCallback controls_;
    std::atomic<MessageId> nextId_{1};
    std::chrono::steady_clock::time_point generationStart_{};
};