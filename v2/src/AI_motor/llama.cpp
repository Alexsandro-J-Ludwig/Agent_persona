#include "llama.h"
#include "toolPreview.hpp"
#include "src/logging/logger.h"
#include <algorithm>
#include <format>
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
        if (stream)
            body["stream_options"] = {{"include_usage", true}};
        return body;
    }

    void checkResponse(const httplib::Result &response, const std::string &body = "")
    {
        if (!response)
            throw std::runtime_error("Falha na comunicação com llama.cpp: " + httplib::to_string(response.error()));
        if (response->status < 200 || response->status >= 300)
        {
            const auto &payload = body.empty() ? response->body : body;
            const auto message = "llama.cpp retornou HTTP " + std::to_string(response->status) + ": " + payload;
            if (response->status == 500 && payload.find("failed to load") != std::string::npos)
                throw std::runtime_error("Falha de infraestrutura ao carregar modelo: " + message);
            if (response->status == 400)
            {
                const auto parsed = json::parse(payload, nullptr, false);
                if (parsed.is_object() && parsed.contains("error"))
                {
                    const auto &error = parsed.at("error");
                    if (error.is_object() && error.contains("type") && error.at("type") == "exceed_context_size_error" &&
                        error.contains("n_ctx") && error.at("n_ctx").is_number_unsigned() && error.at("n_ctx") != 0)
                        throw Llama::ContextOverflow(message, error.at("n_ctx").get<std::size_t>());
                }
            }
            throw std::runtime_error(message);
        }
    }
}

Llama::Llama() : client(Config::createHttpClient())
{
    client->set_read_timeout(1200, 0);
    client->set_write_timeout(60, 0);
}

httplib::Result Llama::post(httplib::Client &transport, const Model &model, std::string body,
                           httplib::ContentReceiver receiver)
{
    httplib::Request request;
    request.method = "POST";
    request.path = "/v1/chat/completions";
    request.set_header("Content-Type", "application/json");
    request.body = std::move(body);
    Log::write("LLAMA.CPP", std::format("modelo={} n_ctx={} payload_bytes={} tokens_estimados={}",
                                       model.name, model.num_ctx, request.body.size(), request.body.size() * 2 / 7));
    request.upload_progress = [this](std::size_t, std::size_t) { return !stopRequested(); };
    if (receiver)
        request.content_receiver = [this, receiver](const char *data, std::size_t size, std::size_t, std::size_t)
        { return !stopRequested() && receiver(data, size); };

    std::stop_callback interrupt(stopToken, [&transport] { transport.stop(); });
    if (stopRequested())
        throw Cancelled{};
    auto response = transport.send(request);
    Log::write("LLAMA.CPP", "modelo=" + model.name + " HTTP=" +
                               (response ? std::to_string(response->status) : "indisponível"));
    if (stopRequested())
        throw Cancelled{};
    return response;
}

std::size_t Llama::recentTextBytes(const std::string &text, std::size_t tokenLimit)
{
    // Para conversas curtas ou servidores sem /tokenize, um byte por token
    // dá uma janela conservadora sem solicitar uma geração ao modelo.
    if (text.size() <= tokenLimit)
        return text.size();

    try
    {
        auto tokenizer = Config::createHttpClient();
        tokenizer->set_connection_timeout(2, 0);
        tokenizer->set_read_timeout(2, 0);
        const json body = {{"content", text}, {"with_pieces", true}, {"add_special", false}};
        const auto reply = tokenizer->Post("/tokenize", body.dump(), "application/json");
        if (reply && reply->status == 200)
        {
            const auto result = json::parse(reply->body);
            const auto &tokens = result.at("tokens");
            if (tokens.is_array() && !tokens.empty())
            {
                std::size_t bytes = 0;
                std::size_t retained = 0;
                for (std::size_t i = tokens.size(); i > 0; --i)
                {
                    const auto &piece = tokens.at(i - 1).at("piece");
                    if (piece.is_string())
                        bytes += piece.get_ref<const std::string &>().size();
                    else if (piece.is_array())
                        bytes += piece.size();
                    else
                        return tokenLimit;
                    if (tokens.size() - i < tokenLimit)
                        retained = bytes;
                }
                if (bytes == text.size())
                    return retained;
            }
        }
    }
    catch (const std::exception &)
    {
        // A reabertura também funciona com servidores compatíveis apenas com chat.
    }
    return tokenLimit;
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
    return decision(prompt, 0);
}

std::string Llama::decision(const std::string &prompt, std::size_t maxTokens, ModelRole role)
{
    auto model = getModel(role);
    Config::HttpProperties properties;
    if (maxTokens != 0)
    {
        model.num_predict = std::min(model.num_predict, maxTokens);
        properties.connection_timeout = 2;
        properties.read_timeout = 5;
    }
    const bool cpu = role == ModelRole::Decision;
    auto decisionClient = Config::createHttpClient(properties, cpu ? Config::Service::CPU : Config::Service::Llama);
    const auto messages = json::array({{{"role", "user"}, {"content", prompt}}});
    const auto body = requestBody(model, messages, false, "off");

    Log::write(cpu ? "LLAMA.CPU" : "LLAMA.CPP", "Iniciando decisão | modelo=" + model.name);
    const auto response = post(*decisionClient, model, body.dump());
    checkResponse(response);

    return content(json::parse(response->body));
}

Llama::json Llama::chat(const Model &model, const std::vector<json> &messages,
                        const std::string &prompt, std::string_view thinking, int reasoningBudget)
try
{
    Log::write("LLAMA.CPP", "Iniciando requisição | modelo=" + model.name + " | streaming=não");

    auto requestMessages = messages;

    requestMessages.push_back(
        {{"role", "user"},
         {"content", prompt}});

    auto body = requestBody(model, requestMessages, false, thinking);
    if (reasoningBudget >= 0 && thinking != "off")
        body["reasoning_budget_tokens"] = reasoningBudget;

    auto response = post(*client, model, body.dump());

    checkResponse(response);

    auto parsed = json::parse(response->body);

    Log::write("LLAMA.CPP", "Resposta recebida | modelo=" + model.name + " | HTTP=" + std::to_string(response->status));
    return parsed;
}
catch (const Cancelled &)
{
    throw;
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
    const ordered_json &tools,
    int reasoningBudget,
    std::string_view contextWarning,
    ToolProgress progress)
try
{
    Log::write("LLAMA.CPP", "Iniciando requisição | modelo=" + model.name +
                                " | streaming=sim | thinking=" + std::string(thinking) +
                                " | ferramentas=" + std::to_string(tools.size()));
    json conversation = messages;
    // Aviso transitório depois do lote completo de ferramentas, sem alterar o prefixo em cache.
    if (!contextWarning.empty())
        conversation.push_back({{"role", "user"}, {"content", contextWarning}});
    ChatResult result;
    constexpr int maxContinuations = 3;
    for (int continuation = 0; continuation <= maxContinuations; ++continuation)
    {
        json body = requestBody(model, conversation, true, thinking);
        if (reasoningBudget >= 0 && thinking != "off")
        {
            body["reasoning_budget_tokens"] = reasoningBudget;
            Log::write("LLAMA.CPP", std::format("reasoning_effort={} reasoning_budget_tokens={}", thinking, reasoningBudget));
        }
        result.promptTokens = result.completionTokens = 0;

        std::string buffer, rawHead, current, finish;
        bool done = false;
        std::map<int, json> calls;
        std::map<int, ToolPreview> previews;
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

            if (chunk.contains("timings") && chunk["timings"].is_object())
            {
                const auto &timings = chunk["timings"];
                Log::write("LLAMA.CPP", std::format("cache_n={} prompt_n={} prompt_ms={} predicted_ms={}",
                    timings.value("cache_n", json()).dump(), timings.value("prompt_n", json()).dump(),
                    timings.value("prompt_ms", json()).dump(), timings.value("predicted_ms", json()).dump()));
            }
            if (chunk.contains("usage") && chunk["usage"].is_object())
            {
                const auto &usage = chunk["usage"];
                result.promptTokens = usage.value("prompt_tokens", std::size_t{0});
                result.completionTokens = usage.value("completion_tokens", std::size_t{0});
            }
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

                    if (progress)
                    {
                        const auto &function = call["function"];
                        ToolUpdate update{call["id"].get<std::string>(), function["name"].get<std::string>(), "Gerando"};
                        if (update.id.empty() || update.name.empty())
                            continue;
                        auto [preview, first] = previews.try_emplace(index);
                        preview->second.append(function["arguments"].get_ref<const std::string &>(), update);
                        if (first || !update.chunk.empty() || !update.path.empty() ||
                            (part.contains("function") && part["function"].contains("name")))
                            progress(update);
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

        auto payload = body.dump(-1, ' ', false, json::error_handler_t::replace);
        if (!tools.empty())
        {
            // Preserva a ordem das propriedades do schema para a gramática do llama.cpp.
            payload.back() = ',';
            payload += "\"tools\":";
            payload += tools.dump(-1, ' ', false, ordered_json::error_handler_t::replace);
            payload += '}';
        }

        auto response = post(*client, model, std::move(payload), receiver);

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
            if (thinking == "off" || reasoningBudget == 0)
                throw std::runtime_error(
                    "Geração truncada sem conteúdo; verifique o limite de tokens do llama.cpp.");
            if (reasoningBudget >= 0)
                reasoningBudget = 0;
            else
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
catch (const Cancelled &)
{
    throw;
}
catch (const std::exception &error)
{
    Log::write("LLAMA.CPP", "Falha | modelo=" + model.name + " | " + error.what());
    throw;
}
