#pragma once

#include "src/chat/iChatView.hpp"
#include "src/terminal/terminal.h"

class TerminalChatView final : public IChatView
{
public:
    explicit TerminalChatView(TerminalDisplay &display) : display(display) {}

    void run(SubmitCallback onPrompt) override
    {
        display.run([&onPrompt](const std::string &prompt)
                    { onPrompt({prompt, {}}); });
    }

    void setChatControls(ControlCallback) override {}

    MessageId addMessage(const std::string &role, const std::string &text,
                         bool streaming = false) override
    {
        return display.addMessage(role, text, streaming);
    }

    void appendChunk(MessageId id, const std::string &chunk) override
    {
        display.appendChunk(id, chunk);
    }

    void finishMessage(MessageId id) override
    {
        display.finishMessage(id);
    }

    MessageId beginResearch() override
    {
        return display.beginResearch();
    }

    void appendResearchChunk(MessageId id, const std::string &chunk) override
    {
        display.appendResearchChunk(id, chunk);
    }

    void finishResearch(MessageId id) override
    {
        display.finishResearch(id);
    }

    void updateTool(const ToolUpdate &update) override { display.updateTool(update); }

    void finishToolGroup() override { display.finishToolGroup(); }
    void setStatus(const std::string &status) override { display.setStatus(status); }
    void setAudioStatus(bool audio) override { display.setAudioStatus(audio); }
    void startThinking() override { display.startThinking(); }
    double stopThinking() override { return display.stopThinking(); }
    void showSpeechPhrase(const std::string &phrase) override { display.showSpeechPhrase(phrase); }

private:
    TerminalDisplay &display;
};
