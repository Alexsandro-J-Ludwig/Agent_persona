#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <json.hpp>
#include "src/chat/chatRequest.hpp"

using MessageId = std::uint64_t;

class IChatView
{
public:
    using SubmitCallback = std::function<void(Request)>;
    using ControlCallback = std::function<nlohmann::json(const std::string &action, int32_t id)>;

    virtual ~IChatView() = default;

    // Loop principal da interface (bloqueia até fechar).
    virtual void run(SubmitCallback onPrompt) = 0;
    virtual void setChatControls(ControlCallback controls) = 0;

    // Mensagens
    virtual MessageId addMessage(const std::string &role, const std::string &text, bool streaming = false) = 0;
    virtual void appendChunk(MessageId id, const std::string &chunk) = 0;
    virtual void finishMessage(MessageId id) = 0;

    // Pesquisa (<RESEARCH>)
    virtual MessageId beginResearch() = 0;
    virtual void appendResearchChunk(MessageId id, const std::string &chunk) = 0;
    virtual void finishResearch(MessageId id) = 0;

    // Tools
    virtual void appendToolResult(const std::string &name, bool success, const std::string &output,
                                  const std::string &error) = 0;
    virtual void finishToolGroup() = 0;

    // Estado
    virtual void setStatus(const std::string &status) = 0;
    virtual void setAudioStatus(bool audio) = 0;
    virtual void startThinking() = 0;
    virtual double stopThinking() = 0;
    virtual void showSpeechPhrase(const std::string &phrase) = 0;
};
