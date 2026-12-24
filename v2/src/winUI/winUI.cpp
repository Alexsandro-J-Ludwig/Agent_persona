#include "winUI.hpp"
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>
#include <json.hpp>

#include "src/agent/internal_tools/definitions.h"
#include "src/logging/logger.h"
#include "src/markdown/markdownRenderer.h"
#include "src/winUI/pages/main/html.hpp"
#include "src/winUI/pages/main/chatControls.hpp"

namespace
{
    std::string readPageFile(const std::filesystem::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return {};

        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    std::string loadChatPage()
    {
        try
        {
            const auto directory = Definitions::get_workspace_path() / "chat_interface";
            auto page = readPageFile(directory / "index.html");
            if (!page.empty())
            {
                constexpr std::string_view styleTag = R"(<link rel="stylesheet" href="style.css">)";
                constexpr std::string_view scriptTag = R"(<script src="script.js"></script>)";
                const auto stylesheet = readPageFile(directory / "style.css");
                const auto script = readPageFile(directory / "script.js");

                if (!stylesheet.empty() && !script.empty() &&
                    page.find(styleTag) != std::string::npos &&
                    page.find(scriptTag) != std::string::npos)
                {
                    // NavigateToString não resolve os caminhos relativos dos arquivos.
                    page.replace(page.find(styleTag), styleTag.size(), "<style>\n" + stylesheet + "\n</style>");
                    page.replace(page.find(scriptTag), scriptTag.size(), "<script>\n" + script + "\n</script>");
                    return page;
                }
                Log::write("UI", "Interface do workspace incompleta. Carregando a página embutida.");
            }
        }
        catch (const std::exception &error)
        {
            Log::write("UI", std::string("Falha ao ler a interface do workspace: ") + error.what());
        }
        return html();
    }

    nlohmann::json markdownTree(const MarkdownNode &node)
    {
        using Type = MarkdownType;
        const char *tag = nullptr;
        switch (node.type)
        {
        case Type::Document:
            tag = "div";
            break;
        case Type::Paragraph:
            tag = "p";
            break;
        case Type::Heading:
            tag = "h";
            break;
        case Type::Quote:
            tag = "blockquote";
            break;
        case Type::UnorderedList:
            tag = "ul";
            break;
        case Type::OrderedList:
            tag = "ol";
            break;
        case Type::ListItem:
            tag = "li";
            break;
        case Type::HorizontalRule:
            tag = "hr";
            break;
        case Type::CodeBlock:
            tag = "pre";
            break;
        case Type::Table:
            tag = "table";
            break;
        case Type::TableHead:
            tag = "thead";
            break;
        case Type::TableBody:
            tag = "tbody";
            break;
        case Type::TableRow:
            tag = "tr";
            break;
        case Type::TableHeaderCell:
            tag = "th";
            break;
        case Type::TableCell:
            tag = "td";
            break;
        case Type::Emphasis:
            tag = "em";
            break;
        case Type::Strong:
            tag = "strong";
            break;
        case Type::Strike:
            tag = "del";
            break;
        case Type::InlineCode:
            tag = "code";
            break;
        case Type::Link:
        case Type::Image:
            tag = "span";
            break;
        case Type::HardBreak:
            tag = "br";
            break;
        case Type::SoftBreak:
            return "\n";
        case Type::Text:
        case Type::Math:
        case Type::RawHtml:
            return node.text;
        }

        auto children = nlohmann::json::array();
        if (node.task)
            children.push_back(node.checked ? "☑ " : "☐ ");
        if (!node.text.empty())
            children.push_back(node.text);
        for (const auto &child : node.children)
            children.push_back(markdownTree(child));
        if (!node.destination.empty())
            children.push_back(" (" + node.destination + ")");

        auto element = nlohmann::json{{"tag", tag}, {"children", std::move(children)}};
        if (node.type == Type::Heading)
            element["tag"] = "h" + std::to_string(node.headingLevel);
        if (node.type == Type::OrderedList)
            element["start"] = node.listStart;
        if (node.alignment)
            element["alignment"] = node.alignment;
        return element;
    }

    std::string eventScript(nlohmann::json::initializer_list_t args)
    {
        const auto event = nlohmann::json::array(args);
        return "window.chatView.receive(" +
               event.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace) +
               ");\n";
    }
}

void WinUiView::run(SubmitCallback onPrompt)
{
    const std::string page = loadChatPage();
    const webview_t window = webview_create(0, nullptr);
    if (!window)
    {
        Log::write("UI", "Não foi possível criar a WebView.");
        return;
    }

    {
        std::lock_guard lock(dispatchMutex_);
        window_ = window;
    }
    onPrompt_ = std::move(onPrompt);

    if (webview_set_title(window, "Incube Agent") == WEBVIEW_ERROR_OK &&
        webview_set_size(window, 480, 320, WEBVIEW_HINT_NONE) == WEBVIEW_ERROR_OK &&
        webview_bind(window, "submitPrompt", &WinUiView::onSend, this) == WEBVIEW_ERROR_OK &&
        webview_bind(window, "parseChatMarkdown", &WinUiView::renderMarkdown, window) == WEBVIEW_ERROR_OK &&
        webview_bind(window, "chatControl", &WinUiView::onChatControl, this) == WEBVIEW_ERROR_OK &&
        webview_init(window, chatControlsScript) == WEBVIEW_ERROR_OK &&
        webview_set_html(window, page.c_str()) == WEBVIEW_ERROR_OK)
    {
        webview_run(window);
    }
    else
    {
        Log::write("UI", "Não foi possível carregar a interface do chat.");
    }

    {
        std::lock_guard lock(dispatchMutex_);
        window_ = nullptr;
        pendingScript_.clear();
    }
    onPrompt_ = {};
    webview_destroy(window);
}

void WinUiView::setChatControls(ControlCallback controls)
{
    controls_ = std::move(controls);
}

void WinUiView::onChatControl(const char *seq, const char *req, void *arg)
{
    auto &view = *static_cast<WinUiView *>(arg);
    try
    {
        const auto args = nlohmann::json::parse(req);
        const auto action = args.at(0).get<std::string>();
        const auto id = args.size() > 1 ? args.at(1).get<int32_t>() : 0;
        const auto result = view.controls_(action, id).dump(-1, ' ', true);
        webview_return(view.window_, seq, 0, result.c_str());
    }
    catch (const std::exception &error)
    {
        const auto result = nlohmann::json(error.what()).dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
        webview_return(view.window_, seq, 1, result.c_str());
    }
}

void WinUiView::renderMarkdown(const char *seq, const char *req, void *arg)
{
    const auto window = static_cast<webview_t>(arg);
    try
    {
        const auto args = nlohmann::json::parse(req);
        MarkdownRenderer markdown;
        markdown.append(args.at(0).get_ref<const std::string &>());
        const auto result = markdownTree(markdown.document()).dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
        webview_return(window, seq, 0, result.c_str());
    }
    catch (const std::exception &)
    {
        webview_return(window, seq, 1, "\"Falha ao renderizar Markdown.\"");
    }
}

void WinUiView::onSend(const char *seq, const char *req, void *arg)
{
    auto &view = *static_cast<WinUiView *>(arg);
    if (!view.window_ || !view.onPrompt_)
        return;

    try
    {
        const auto parsed = nlohmann::json::parse(req, nullptr, false);
        if (parsed.is_discarded())
        {
            webview_return(view.window_, seq, 1, "\"Mensagem inválida.\"");
            return;
        }

        const nlohmann::json *payload = nullptr;
        const nlohmann::json *attachmentsPtr = nullptr;
        Request request{};

        if (parsed.is_object())
        {
            payload = &parsed;
        }
        else if (parsed.is_array())
        {
            if (parsed.empty() || parsed.size() > 3)
            {
                webview_return(view.window_, seq, 1, "\"Mensagem inválida.\"");
                return;
            }

            if (parsed.size() == 1 && parsed[0].is_object())
            {
                payload = &parsed[0];
            }
            else
            {
                if (!parsed[0].is_string() || (parsed.size() >= 2 && !parsed[1].is_array()))
                {
                    webview_return(view.window_, seq, 1, "\"Mensagem inválida.\"");
                    return;
                }
                request.prompt = parsed[0].get<std::string>();
                if (parsed.size() >= 2)
                    attachmentsPtr = &parsed[1];
                if (parsed.size() == 3 && parsed[2].is_object())
                    payload = &parsed[2];
            }
        }
        else
        {
            webview_return(view.window_, seq, 1, "\"Mensagem inválida.\"");
            return;
        }

        if (payload)
        {
            if (payload->contains("prompt"))
            {
                if (!(*payload)["prompt"].is_string())
                {
                    webview_return(view.window_, seq, 1, "\"Mensagem inválida.\"");
                    return;
                }
                request.prompt = (*payload)["prompt"].get<std::string>();
            }

            if (payload->contains("attachments"))
            {
                if (!(*payload)["attachments"].is_array())
                {
                    webview_return(view.window_, seq, 1, "\"Anexos inválidos.\"");
                    return;
                }
                attachmentsPtr = &(*payload)["attachments"];
            }

            if (payload->contains("cognition") && (*payload)["cognition"].is_string())
                request.cognition = (*payload)["cognition"].get<std::string>();

            if (payload->contains("model") && (*payload)["model"].is_string())
                request.model = (*payload)["model"].get<std::string>();
        }

        static const nlohmann::json emptyAttachments = nlohmann::json::array();
        const nlohmann::json &attachments = attachmentsPtr ? *attachmentsPtr : emptyAttachments;

        for (const auto &file : attachments)
        {
            if (!file.is_object())
            {
                webview_return(view.window_, seq, 1, "\"Anexo inválido.\"");
                return;
            }

            const std::string dataKey = file.contains("data") ? "data" : "base64";
            Attachment attachment{
                file.at("name").get<std::string>(),
                file.at("mime").get<std::string>(),
                file.at(dataKey).get<std::string>()};

            if (attachment.mime != "image/jpeg" && attachment.mime != "text/plain")
            {
                webview_return(view.window_, seq, 1, "\"Envie apenas JPEG ou TXT.\"");
                return;
            }

            if (attachment.mime == "image/jpeg" &&
                (!attachment.data.starts_with("/9j/") || attachment.data.size() % 4 != 0 ||
                 attachment.data.find_first_not_of(
                     "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=") != std::string::npos))
            {
                webview_return(view.window_, seq, 1, "\"A imagem precisa ser convertida para JPEG.\"");
                return;
            }

            request.attachments.push_back(std::move(attachment));
        }

        if (request.prompt.find_first_not_of(" \t\r\n") == std::string::npos && request.attachments.empty())
        {
            webview_return(view.window_, seq, 1, "\"Digite uma mensagem ou anexe um arquivo.\"");
            return;
        }

        view.onPrompt_(std::move(request));
        webview_return(view.window_, seq, 0, "null");
    }
    catch (const std::exception &error)
    {
        Log::write("UI", std::string("Falha ao enviar mensagem: ") + error.what());
        webview_return(view.window_, seq, 1, "\"Não foi possível enviar a mensagem.\"");
    }
}

void WinUiView::eval(std::string script)
{
    std::lock_guard lock(dispatchMutex_);
    if (!window_)
        return;

    const bool needsDispatch = pendingScript_.empty();
    pendingScript_ += script;
    if (!needsDispatch)
        return;

    const auto result = webview_dispatch(
        window_,
        [](webview_t window, void *arg)
        {
            auto &view = *static_cast<WinUiView *>(arg);
            std::string script;
            {
                std::lock_guard lock(view.dispatchMutex_);
                script.swap(view.pendingScript_);
            }
            if (!script.empty())
                webview_eval(window, script.c_str());
        },
        this);
    if (result != WEBVIEW_ERROR_OK)
        pendingScript_.clear();
}

MessageId WinUiView::addMessage(const std::string &role, const std::string &text, bool streaming)
{
    const MessageId id = nextId_++;
    eval(eventScript({"addMessage", std::to_string(id), role, text, streaming}));
    return id;
}

void WinUiView::appendChunk(MessageId id, const std::string &chunk)
{
    if (!chunk.empty())
        eval(eventScript({"appendChunk", std::to_string(id), chunk}));
}

void WinUiView::finishMessage(MessageId id)
{
    eval(eventScript({"finishMessage", std::to_string(id)}));
}

MessageId WinUiView::beginResearch()
{
    return addMessage("Research", "", true);
}

void WinUiView::appendResearchChunk(MessageId id, const std::string &chunk)
{
    appendChunk(id, chunk);
}

void WinUiView::finishResearch(MessageId id)
{
    finishMessage(id);
}

void WinUiView::appendToolResult(const std::string &name, bool success,
                                 const std::string &output, const std::string &error)
{
    eval(eventScript({"appendToolResult", name, success, output, error}));
}

void WinUiView::finishToolGroup()
{
    eval(eventScript({"finishToolGroup"}));
}

void WinUiView::setStatus(const std::string &status)
{
    eval(eventScript({"setStatus", status}));
}

void WinUiView::setAudioStatus(bool audio)
{
    eval(eventScript({"setAudioStatus", audio}));
}

void WinUiView::startThinking()
{
    generationStart_ = std::chrono::steady_clock::now();
    eval(eventScript({"startThinking"}));
}

double WinUiView::stopThinking()
{
    eval(eventScript({"stopThinking"}));
    return std::chrono::duration<double>(
               std::chrono::steady_clock::now() - generationStart_)
        .count();
}

void WinUiView::showSpeechPhrase(const std::string &phrase)
{
    if (phrase.find_first_not_of(" \t\r\n") != std::string::npos)
        eval(eventScript({"showSpeechPhrase", phrase}));
}
