#include "llama.h"
#include "src/logging/logger.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <stdexcept>

namespace
{
    using json = nlohmann::json;

    json requestBody(const Model &model, const json &messages, bool stream, std::string_view thinking)
    {
        if (!supportsThinkingLevel(model.think_tags, thinking))
            throw std::invalid_argument("Nível de raciocínio incompatível com " + model.name);

        // keep_alive e num_ctx eram opções do Ollama; o servidor llama.cpp administra o modelo e seu contexto.
        json body = {
            {"model", model.name},
            {"messages", messages},
            {"stream", stream},
            {"reasoning_effort", std::string(thinking == "off" ? "none" : thinking)},
            {"chat_template_kwargs", {{"enable_thinking", thinking != "off"}}},
        };
        if (model.num_predict > 0)
            body["max_tokens"] = model.num_predict;
        return body;
    }

    void checkResponse(const httplib::Result &response, const std::string &body = "")
    {
        if (!response)
            throw std::runtime_error("Falha na comunicação com llama.cpp: " + httplib::to_string(response.error()));
        if (response->status < 200 || response->status >= 300)
            throw std::runtime_error("llama.cpp retornou HTTP " + std::to_string(response->status) + ": " +
                                     (body.empty() ? response->body : body));
    }
}

Llama::Llama() : client(Config::createHttpClient())
{
    client->set_read_timeout(600, 0);
    client->set_write_timeout(60, 0);
}

Llama::json Llama::generate(const Model &model, const std::string &prompt, std::string_view thinking)
{
    return chat(
        model,
        {},
        prompt,
        thinking);
}

std::string Llama::decision(const std::string &prompt)
{
    const auto model = getModel(ModelRole::Decision);
    auto cpuClient = Config::createHttpClient({}, Config::Service::CPU);
    const auto messages = json::array({{{"role", "user"}, {"content", prompt}}});
    const auto body = requestBody(model, messages, false, "off");

    Log::write("LLAMA.CPU", "Iniciando decisão | modelo=" + model.name);
    const auto response = cpuClient->Post("/v1/chat/completions", body.dump(), "application/json");
    checkResponse(response);

    return content(json::parse(response->body));
}

Llama::json Llama::chat(const Model &model, const std::vector<json> &messages,
                        const std::string &prompt, std::string_view thinking)
try
{
    Log::write("LLAMA.CPP", "Iniciando requisição | modelo=" + model.name + " | streaming=não");

    auto requestMessages = messages;

    requestMessages.push_back(
        {{"role", "user"},
         {"content", prompt}});

    auto body = requestBody(model, requestMessages, false, thinking);

    auto response = client->Post(
        "/v1/chat/completions",
        body.dump(),
        "application/json");

    checkResponse(response);

    auto parsed = json::parse(response->body);

    Log::write("LLAMA.CPP", "Resposta recebida | modelo=" + model.name + " | HTTP=" + std::to_string(response->status));
    return parsed;
}
catch (const std::exception &error)
{
    Log::write("LLAMA.CPP", "Falha | modelo=" + model.name + " | " + error.what());
    throw;
}

std::string Llama::content(const json &response)
{
    if (!response.is_object() || !response.contains("choices") || !response["choices"].is_array() || response["choices"].empty() || !response["choices"][0].is_object() || !response["choices"][0].contains("message") || !response["choices"][0]["message"].is_object())
        throw std::runtime_error("Resposta llama.cpp sem mensagem válida em choices.");

    const auto &message = response["choices"][0]["message"];

    return message.contains("content") && message["content"].is_string()
               ? message["content"].get<std::string>()
               : std::string{};
}

Llama::json Llama::userMessage(const Request &request)
{
    std::string text = request.prompt;
    auto images = json::array();

    for (const auto &attachment : request.attachments)
    {
        if (attachment.mime == "text/plain")
        {
            text += "\n\nArquivo: " + attachment.name + "\n" + attachment.data;
        }
        else if (attachment.mime == "image/jpeg")
        {
            images.push_back({
                {"type", "image_url"},
                {"image_url", {{"url", "data:image/jpeg;base64," + attachment.data}}},
            });
        }
    }

    if (images.empty())
        return {{"role", "user"}, {"content", std::move(text)}};

    if (!text.empty())
        images.insert(images.begin(), json{{"type", "text"}, {"text", std::move(text)}});

    return {{"role", "user"}, {"content", std::move(images)}};
}

ChatResult Llama::chatStream(
    const Model &model,
    const std::vector<json>
        &messages,
    StreamCallback callback,
    ThinkCallback thinkCallback,
    std::string_view thinking,
    const json &tools)
try
{
    Log::write("LLAMA.CPP", "Iniciando requisição | modelo=" + model.name +
                                " | streaming=sim | thinking=" + std::string(thinking) +
                                " | ferramentas=" + std::to_string(tools.size()));
    json conversation = messages;
    ChatResult result;
    constexpr int maxContinuations = 3;
    for (int continuation = 0; continuation <= maxContinuations; ++continuation)
    {
        json body = requestBody(model, conversation, true, thinking);
        if (!tools.empty())
            body["tools"] = tools;

        std::string buffer, rawHead, current, finish;
        bool done = false;
        std::map<int, json> calls;
        auto processLine = [&](std::string line)
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();

            if (line.rfind("data:", 0) != 0)
                return;

            auto data = line.substr(5);
            if (!data.empty() && data.front() == ' ')
                data.erase(0, 1);

            if (data == "[DONE]")
            {
                done = true;
                return;
            }

            auto chunk = json::parse(data);
            if (chunk.contains("error"))
                throw std::runtime_error("Erro no streaming llama.cpp: " + chunk["error"].dump());

            if (!chunk.contains("choices") || chunk["choices"].empty())
                return;

            const auto &choice = chunk["choices"][0];
            if (choice.contains("finish_reason") && choice["finish_reason"].is_string())
                finish = choice["finish_reason"].get<std::string>();

            if (!choice.contains("delta") || !choice["delta"].is_object())
                return;

            const auto &delta = choice["delta"];
            auto emit = [&](const char *key, std::string &destination, const auto &cb)
            {
                if (delta.contains(key) && delta[key].is_string())
                {
                    auto text = delta[key].get<std::string>();
                    destination += text;
                    if (cb && !text.empty())
                        cb(text);
                    return text;
                }
                return std::string{};
            };

            current += emit("content", result.response, callback);
            if (delta.contains("reasoning") && delta["reasoning"].is_string())
                emit("reasoning", result.think, thinkCallback);
            else
                emit("reasoning_content", result.think, thinkCallback);

            if (delta.contains("tool_calls") && delta["tool_calls"].is_array())
            {
                for (const auto &part : delta["tool_calls"])
                {
                    int index = part.at("index").get<int>();
                    auto &call = calls[index];

                    if (call.is_null())
                        call = {
                            {"id", ""},
                            {"type", "function"},
                            {"function", {{"name", ""}, {"arguments", ""}}}};

                    if (part.contains("id") && part["id"].is_string())
                        call["id"].get_ref<std::string &>() += part["id"].get<std::string>();

                    if (part.contains("function") && part["function"].is_object())
                    {
                        const auto &fn = part["function"];
                        for (const char *key : {"name", "arguments"})
                            if (fn.contains(key) && fn[key].is_string())
                                call["function"][key].get_ref<std::string &>() += fn[key].get<std::string>();
                    }
                }
            }
        };

        auto receiver = [&](const char *data, std::size_t length)
        {
            if (rawHead.size() < 4096)
                rawHead.append(data, std::min(length, 4096 - rawHead.size()));

            buffer.append(data, length);
            std::size_t pos;
            while ((pos = buffer.find('\n')) != std::string::npos)
            {
                processLine(buffer.substr(0, pos));
                buffer.erase(0, pos + 1);
            }
            return true;
        };

        auto response = client->Post(
            "/v1/chat/completions",
            httplib::Headers{},
            body.dump(-1, ' ', false, json::error_handler_t::replace),
            "application/json",
            receiver);

        checkResponse(response, rawHead);

        if (!buffer.empty())
            processLine(buffer);

        if (!done)
            throw std::runtime_error("Streaming do llama.cpp terminou sem o marcador [DONE].");

        if (finish == "length" && !calls.empty())
            throw std::runtime_error("Chamada de ferramenta truncada pelo limite de geração do llama.cpp.");

        for (auto &[index, call] : calls)
        {
            if (call["id"].get<std::string>().empty() || call["function"]["name"].get<std::string>().empty())
                throw std::runtime_error("Chamada de ferramenta incompleta recebida do llama.cpp.");

            result.toolCalls.push_back(call);
        }

        if (finish != "length")
            break;

        if (continuation == maxContinuations)
        {
            Log::write("LLAMA.CPP", "Limite de continuações atingido | modelo=" + model.name);
            break;
        }

        if (current.empty())
        {
            if (thinking == "off")
                throw std::runtime_error(
                    "Geração truncada sem conteúdo; verifique o limite de tokens do llama.cpp.");
            thinking = "off";

            conversation.push_back(
                {{"role", "user"},
                 {"content", "Answer directly without an extended reasoning trace. Preserve the requested response language."}});
        }
        else
        {
            conversation.push_back(
                {{"role", "assistant"},
                 {"content", current}});
            conversation.push_back(
                {{"role", "user"},
                 {"content", "Continue exactly where you stopped without repeating previous content. Preserve the requested response language."}});
        }
    }
    if (!result.response.empty())
        Log::write("ASSISTENT", result.response);
    Log::write("LLAMA.CPP", "Resposta concluída | modelo=" + model.name +
                                " | chamadas de ferramentas=" + std::to_string(result.toolCalls.size()));
    return result;
}
catch (const std::exception &error)
{
    Log::write("LLAMA.CPP", "Falha | modelo=" + model.name + " | " + error.what());
    throw;
}
