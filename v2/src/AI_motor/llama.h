#ifndef AI_MOTOR_LLAMA_H
#define AI_MOTOR_LLAMA_H

#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <json.hpp>
#include <array>
#include <functional>

#include "src/configs/models/models.h"
#include "src/configs/http/httplibconfig.h"
#include "src/chat/chatRequest.hpp"

// Retorna texto e um array de chamadas de funcoes
struct ChatResult
{
    std::string response;
    nlohmann::json toolCalls = nlohmann::json::array();
    std::string think;
};

class Llama
{
public:
    Llama();
    using json = nlohmann::json;
    using StreamCallback =
        std::function<void(const std::string &)>;

    using ThinkCallback =
        std::function<void(const std::string &)>;

    json generate(
        const Model &model,
        const std::string &prompt,
        std::string_view thinking = "off");

    std::string decision(const std::string &prompt);

    json chat(
        const Model &model,
        const std::vector<json> &history,
        const std::string &prompt,
        std::string_view thinking = "off");

    // Extrai conteúdo textual do formato nativo, tratando campos ausentes ou nulos.
    static std::string content(const json &response);
    static json userMessage(const Request &request);

    ChatResult chatStream(
        const Model &model,
        const std::vector<json> &history,
        StreamCallback callback,
        ThinkCallback thinkCallback,
        std::string_view thinking = "off",
        const json &tools = json::array());

private:
    std::unique_ptr<httplib::Client> client;
};

#endif // AI_MOTOR_LLAMA_H
