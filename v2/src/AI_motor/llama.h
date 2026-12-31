#ifndef AI_MOTOR_LLAMA_H
#define AI_MOTOR_LLAMA_H

#include <exception>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>
#include <json.hpp>
#include <array>
#include <functional>

#include "src/configs/models/models.h"
#include "src/configs/http/httplibconfig.h"
#include "src/chat/chatRequest.hpp"
#include "src/chat/toolUpdate.hpp"

// Retorna texto e um array de chamadas de funcoes
struct ChatResult
{
    std::string response;
    nlohmann::json toolCalls = nlohmann::json::array();
    std::string think;
    std::size_t promptTokens = 0;
    std::size_t completionTokens = 0;
};

class Llama
{
public:
    Llama();
    struct Cancelled : std::exception
    {
        const char *what() const noexcept override { return "Geração interrompida."; }
    };
    struct ContextOverflow : std::runtime_error
    {
        ContextOverflow(const std::string &message, std::size_t contextSize)
            : std::runtime_error(message), contextSize(contextSize) {}

        std::size_t contextSize;
    };

    void setStopToken(std::stop_token token) { stopToken = token; }
    bool stopRequested() const { return stopToken.stop_requested(); }

    using json = nlohmann::json;
    using ordered_json = nlohmann::ordered_json;
    using StreamCallback =
        std::function<void(const std::string &)>;

    using ThinkCallback =
        std::function<void(const std::string &)>;

    json generate(
        const Model &model,
        const std::string &prompt,
        std::string_view thinking = "off");

    std::string decision(const std::string &prompt);
    std::string decision(const std::string &prompt, std::size_t maxTokens,
                         ModelRole role = ModelRole::Decision);

    json chat(
        const Model &model,
        const std::vector<json> &history,
        const std::string &prompt,
        std::string_view thinking = "off",
        int reasoningBudget = -1);

    // Extrai conteúdo textual do formato nativo, tratando campos ausentes ou nulos.
    static std::string content(const json &response);
    static json userMessage(const Request &request);
    static std::size_t recentTextBytes(const std::string &text, std::size_t tokenLimit);

    using ToolProgress = std::function<void(const ToolUpdate &)>;

    ChatResult chatStream(
        const Model &model,
        const std::vector<json> &history,
        StreamCallback callback,
        ThinkCallback thinkCallback,
        std::string_view thinking = "off",
        const ordered_json &tools = ordered_json::array(),
        int reasoningBudget = -1,
        std::string_view contextWarning = {},
        ToolProgress progress = {});

private:
    httplib::Result post(httplib::Client &transport, const Model &model, std::string body,
                         httplib::ContentReceiver receiver = {});
    std::stop_token stopToken;
    std::unique_ptr<httplib::Client> client;
};

#endif // AI_MOTOR_LLAMA_H
