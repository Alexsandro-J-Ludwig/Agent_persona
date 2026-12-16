#include "winUI.hpp"

static webview_t renderPage()
{
    webview_t w = webview_create(0, NULL);
    webview_set_title(w, "Incube Agent");
    webview_set_size(w, 480, 320, WEBVIEW_HINT_NONE);
    webview_set_html(w, "<input placeholder=ola mundo!/>");
    webview_run(w);
}

void WinUiView::main(void)
{
    webview_t w = renderPage();
    webview_destroy(w);
}
