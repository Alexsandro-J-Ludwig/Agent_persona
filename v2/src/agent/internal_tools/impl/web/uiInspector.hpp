#pragma once

#include <string>
#include <vector>
#include <json.hpp>

struct ToolResult;

struct UiAction
{
    std::string type;                // "click", "click_selector", "type", "press_key", "set_files", "scroll", "read_text", "extract_html", "eval_js", "wait_ms"
    std::string selector;            // seletor CSS
    std::string text;                // texto para "type", tecla para "press_key", ou script para "eval_js"
    std::vector<std::string> files;  // caminhos absolutos para "set_files" (ex: imagens/PDFs)
    double x = 0.0;                  // coordenada X (click / scroll)
    double y = 0.0;                  // coordenada Y (click / scroll)
    int ms = 250;                    // tempo em ms para "wait_ms"
};

struct UiInspectRequest
{
    std::string url;
    int width = 1920;
    int height = 1080;
    int debug_port = 9222;
    bool screenshot = false;
    std::vector<std::string> selectors = {
        ".messages-container",
        ".message.user",
        ".message.ai",
        ".input-container"
    };
    std::vector<UiAction> actions;
};

class UiInspector
{
public:
    static ToolResult inspect(const UiInspectRequest& req);
};