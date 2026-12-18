#include "src/agent/internal_tools/internalTools.h"
#include "src/agent/internal_tools/impl/web/uiInspector.hpp"

#include <httplib.h>
#include <boost/asio/connect.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>

#include <chrono>
#include <thread>
#include <vector>

namespace net = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using tcp = net::ip::tcp;

namespace
{
    std::string fetch_ws_debugger_url(int port, std::string &err)
    {
        httplib::Client cli("127.0.0.1", port);
        cli.set_connection_timeout(2, 0);
        cli.set_read_timeout(5, 0);

        auto res = cli.Get("/json/list");
        if (!res || res->status != 200)
        {
            err = "Falha ao consultar /json/list do CDP (browser headless esta rodando?)";
            return {};
        }

        auto arr = nlohmann::json::parse(res->body, nullptr, false);
        if (!arr.is_array() || arr.empty())
        {
            err = "Nenhuma aba encontrada em /json/list";
            return {};
        }

        for (const auto &item : arr)
        {
            if (item.contains("type") && item["type"] == "page" && item.contains("webSocketDebuggerUrl"))
                return item["webSocketDebuggerUrl"].get<std::string>();
        }

        if (arr[0].contains("webSocketDebuggerUrl"))
            return arr[0]["webSocketDebuggerUrl"].get<std::string>();

        err = "webSocketDebuggerUrl ausente no payload CDP";
        return {};
    }

    struct WsTarget
    {
        std::string host;
        std::string port;
        std::string path;
    };

    bool parse_ws_url(const std::string &url, WsTarget &out)
    {
        const std::string prefix = "ws://";
        if (url.rfind(prefix, 0) != 0)
            return false;

        std::string rest = url.substr(prefix.size());
        auto slash = rest.find('/');
        std::string hostport = (slash == std::string::npos) ? rest : rest.substr(0, slash);
        out.path = (slash == std::string::npos) ? "/" : rest.substr(slash);

        auto colon = hostport.find(':');
        if (colon == std::string::npos)
            return false;

        out.host = hostport.substr(0, colon);
        out.port = hostport.substr(colon + 1);
        return true;
    }

    class CdpClient
    {
    public:
        CdpClient(net::io_context &ioc, tcp::resolver::results_type endpoints, const WsTarget &target)
            : ws_(ioc)
        {
            // .socket() resolve o erro C2672 do MSVC com basic_stream
            net::connect(beast::get_lowest_layer(ws_).socket(), endpoints);
            std::string host_hdr = target.host + ":" + target.port;
            ws_.handshake(host_hdr, target.path);
        }

        nlohmann::json call(const std::string &method, const nlohmann::json &params = nlohmann::json::object())
        {
            const int id = next_id_++;
            nlohmann::json req = {
                {"id", id},
                {"method", method},
                {"params", params}};

            ws_.write(net::buffer(req.dump()));

            while (true)
            {
                beast::flat_buffer buffer;
                ws_.read(buffer);
                std::string raw = beast::buffers_to_string(buffer.data());

                auto msg = nlohmann::json::parse(raw, nullptr, false);
                if (!msg.is_object())
                    continue;

                // Captura erros de console e excecoes JS enquanto aguarda resposta
                if (!msg.contains("id") && msg.contains("method"))
                {
                    const auto m = msg["method"].get<std::string>();
                    if (m == "Runtime.consoleAPICalled" && msg.contains("params"))
                    {
                        const auto &p = msg["params"];
                        if (p.value("type", "") == "error")
                            console_errors_.push_back(p.value("args", nlohmann::json::array()).dump());
                    }
                    else if (m == "Runtime.exceptionThrown" && msg.contains("params"))
                    {
                        console_errors_.push_back(msg["params"].dump());
                    }
                    continue;
                }

                if (msg.contains("id") && msg["id"].is_number_integer() && msg["id"].get<int>() == id)
                    return msg;
            }
        }

        const std::vector<std::string> &console_errors() const { return console_errors_; }

        void close()
        {
            beast::error_code ec;
            ws_.close(websocket::close_code::normal, ec);
        }

    private:
        websocket::stream<beast::tcp_stream> ws_;
        int next_id_ = 1;
        std::vector<std::string> console_errors_;
    };

    std::string build_audit_js(const std::vector<std::string> &selectors)
    {
        nlohmann::json j_sel = selectors;
        return R"((() => {
            const selectors = )" +
               j_sel.dump() + R"(;
            const rects = {};
            for (const sel of selectors) {
                const els = Array.from(document.querySelectorAll(sel));
                rects[sel] = els.map(el => {
                    const r = el.getBoundingClientRect();
                    return {
                        x: Math.round(r.left),
                        y: Math.round(r.top),
                        width: Math.round(r.width),
                        height: Math.round(r.height),
                        center_x: Math.round(r.left + r.width / 2),
                        right: Math.round(r.right)
                    };
                });
            }
            return {
                title: document.title,
                url: window.location.href,
                viewport: {
                    width: window.innerWidth,
                    height: window.innerHeight,
                    center_x: Math.round(window.innerWidth / 2)
                },
                rects
            };
        })())";
    }
}

ToolResult UiInspector::inspect(const UiInspectRequest &req)
{
    ToolResult result;

    std::string err;
    std::string ws_url = fetch_ws_debugger_url(req.debug_port, err);
    if (ws_url.empty())
    {
        result.success = false;
        result.error = err;
        return result;
    }

    WsTarget target;
    if (!parse_ws_url(ws_url, target))
    {
        result.success = false;
        result.error = "Falha ao parsear webSocketDebuggerUrl: " + ws_url;
        return result;
    }

    try
    {
        net::io_context ioc;
        tcp::resolver resolver(ioc);
        auto endpoints = resolver.resolve(target.host, target.port);

        CdpClient cdp(ioc, endpoints, target);
        cdp.call("Page.enable");
        cdp.call("Runtime.enable");
        cdp.call("DOM.enable");

        cdp.call("Emulation.setDeviceMetricsOverride", {{"width", req.width},
                                                        {"height", req.height},
                                                        {"deviceScaleFactor", 1},
                                                        {"mobile", false}});

        if (!req.url.empty())
        {
            cdp.call("Page.navigate", {{"url", req.url}});
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
        }

        nlohmann::json action_results = nlohmann::json::array();

        for (const auto &act : req.actions)
        {
            if (act.type == "wait_ms")
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(act.ms));
            }
            else if (act.type == "click")
            {
                cdp.call("Input.dispatchMouseEvent", {{"type", "mousePressed"}, {"x", act.x}, {"y", act.y}, {"button", "left"}, {"clickCount", 1}});
                cdp.call("Input.dispatchMouseEvent", {{"type", "mouseReleased"}, {"x", act.x}, {"y", act.y}, {"button", "left"}, {"clickCount", 1}});
            }
            else if (act.type == "click_selector")
            {
                std::string js = R"((() => {
                    const el = document.querySelector()" +
                                 nlohmann::json(act.selector).dump() + R"();
                    if (!el) return null;
                    el.scrollIntoView({block: 'center'});
                    const r = el.getBoundingClientRect();
                    return { x: r.left + r.width / 2, y: r.top + r.height / 2 };
                })())";

                auto ev = cdp.call("Runtime.evaluate", {{"expression", js}, {"returnByValue", true}});
                const auto &val = ev["result"]["result"]["value"];
                if (val.is_object() && val.contains("x") && val.contains("y"))
                {
                    double cx = val["x"].get<double>();
                    double cy = val["y"].get<double>();
                    cdp.call("Input.dispatchMouseEvent", {{"type", "mousePressed"}, {"x", cx}, {"y", cy}, {"button", "left"}, {"clickCount", 1}});
                    cdp.call("Input.dispatchMouseEvent", {{"type", "mouseReleased"}, {"x", cx}, {"y", cy}, {"button", "left"}, {"clickCount", 1}});
                }
                else
                {
                    action_results.push_back({{"action", "click_selector"}, {"selector", act.selector}, {"error", "elemento nao encontrado"}});
                }
            }
            else if (act.type == "type")
            {
                std::string js = R"((() => {
                    const el = document.querySelector()" +
                                 nlohmann::json(act.selector).dump() + R"();
                    if (!el) return false;
                    el.focus();
                    if ('value' in el) el.value = )" +
                                 nlohmann::json(act.text).dump() + R"(;
                    else el.textContent = )" +
                                 nlohmann::json(act.text).dump() + R"(;
                    el.dispatchEvent(new Event('input', { bubbles: true }));
                    el.dispatchEvent(new Event('change', { bubbles: true }));
                    return true;
                })())";

                auto ev = cdp.call("Runtime.evaluate", {{"expression", js}, {"returnByValue", true}});
                action_results.push_back({{"action", "type"}, {"selector", act.selector}, {"ok", ev["result"]["result"].value("value", false)}});
            }
            else if (act.type == "press_key")
            {
                std::string key = act.text.empty() ? "Enter" : act.text;
                cdp.call("Input.dispatchKeyEvent", {{"type", "keyDown"}, {"key", key}});
                cdp.call("Input.dispatchKeyEvent", {{"type", "keyUp"}, {"key", key}});
            }
            else if (act.type == "set_files")
            {
                // Injeta arquivos/imagens direto no <input type="file"> sem abrir janela do Windows
                auto doc = cdp.call("DOM.getDocument", {{"depth", 1}});
                int root_id = doc["result"]["root"].value("nodeId", 0);
                auto q = cdp.call("DOM.querySelector", {{"nodeId", root_id}, {"selector", act.selector}});
                int node_id = q["result"].value("nodeId", 0);

                if (node_id > 0 && !act.files.empty())
                {
                    cdp.call("DOM.setFileInputFiles", {{"nodeId", node_id},
                                                       {"files", act.files}});
                    action_results.push_back({{"action", "set_files"}, {"selector", act.selector}, {"ok", true}, {"count", act.files.size()}});
                }
                else
                {
                    action_results.push_back({{"action", "set_files"}, {"selector", act.selector}, {"ok", false}, {"error", "input file nao encontrado ou lista vazia"}});
                }
            }
            else if (act.type == "scroll")
            {
                std::string js = act.selector.empty()
                                     ? ("window.scrollBy(" + std::to_string(act.x) + "," + std::to_string(act.y) + ");")
                                     : ("(() => { const el = document.querySelector(" + nlohmann::json(act.selector).dump() + "); if (el) el.scrollIntoView({block: 'center'}); })()");
                cdp.call("Runtime.evaluate", {{"expression", js}});
            }
            else if (act.type == "read_text")
            {
                std::string sel = act.selector.empty() ? "body" : act.selector;
                std::string js = R"((() => {
                    const el = document.querySelector()" +
                                 nlohmann::json(sel).dump() + R"();
                    return el ? (el.innerText || el.textContent || '').slice(0, 8000) : null;
                })())";
                auto ev = cdp.call("Runtime.evaluate", {{"expression", js}, {"returnByValue", true}});
                action_results.push_back({{"action", "read_text"}, {"selector", sel}, {"text", ev["result"]["result"].value("value", nlohmann::json(nullptr))}});
            }
            else if (act.type == "extract_html")
            {
                std::string sel = act.selector.empty() ? "body" : act.selector;
                std::string js = R"((() => {
                    const el = document.querySelector()" +
                                 nlohmann::json(sel).dump() + R"();
                    return el ? el.outerHTML.slice(0, 12000) : null;
                })())";
                auto ev = cdp.call("Runtime.evaluate", {{"expression", js}, {"returnByValue", true}});
                action_results.push_back({{"action", "extract_html"}, {"selector", sel}, {"html", ev["result"]["result"].value("value", nlohmann::json(nullptr))}});
            }
            else if (act.type == "eval_js")
            {
                auto ev = cdp.call("Runtime.evaluate", {{"expression", act.text}, {"returnByValue", true}});
                action_results.push_back({{"action", "eval_js"}, {"value", ev["result"]["result"].value("value", nlohmann::json(nullptr))}});
            }
        }

        auto audit = cdp.call("Runtime.evaluate", {{"expression", build_audit_js(req.selectors)},
                                                   {"returnByValue", true}});

        nlohmann::json payload = {
            {"dom", audit["result"]["result"].value("value", nlohmann::json::object())},
            {"action_results", action_results},
            {"console_errors", cdp.console_errors()}};

        if (req.screenshot)
        {
            auto shot = cdp.call("Page.captureScreenshot", {{"format", "png"}});
            if (shot["result"].contains("data"))
                payload["screenshot_b64"] = shot["result"]["data"].get<std::string>();
        }

        cdp.close();

        result.success = true;
        result.output = payload.dump(2);
    }
    catch (const std::exception &e)
    {
        result.success = false;
        result.error = e.what();
    }

    return result;
}

ToolResult InternalTools::inspectUI(const std::string &arguments)
{
    auto parsed = json::parse(arguments, nullptr, false);
    if (!parsed.is_object())
        return ToolResult{false, {}, "Invalid arguments: JSON malformado em inspectUI"};

    UiInspectRequest req;
    req.url = parsed.value("url", std::string{});
    req.width = parsed.value("width", 1920);
    req.height = parsed.value("height", 1080);
    req.screenshot = parsed.value("screenshot", false);

    if (req.url.empty())
        return ToolResult{false, {}, "Invalid arguments: parametro 'url' obrigatorio em inspectUI"};

    if (parsed.contains("selectors") && parsed["selectors"].is_array())
    {
        req.selectors.clear();
        for (const auto &s : parsed["selectors"])
            if (s.is_string())
                req.selectors.push_back(s.get<std::string>());
    }

    if (parsed.contains("actions") && parsed["actions"].is_array())
    {
        for (const auto &item : parsed["actions"])
        {
            if (!item.is_object() || !item.contains("type") || !item["type"].is_string())
                continue;

            UiAction act;
            act.type = item["type"].get<std::string>();
            act.selector = item.value("selector", std::string{});
            act.text = item.value("text", std::string{});
            act.x = item.value("x", 0.0);
            act.y = item.value("y", 0.0);
            act.ms = item.value("ms", 250);

            if (item.contains("files") && item["files"].is_array())
                for (const auto &f : item["files"])
                    if (f.is_string())
                        act.files.push_back(f.get<std::string>());

            req.actions.push_back(std::move(act));
        }
    }

    return UiInspector::inspect(req);
}