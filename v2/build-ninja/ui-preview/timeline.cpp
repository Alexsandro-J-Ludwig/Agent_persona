#include "src/terminal/terminal.h"

int main()
{
    TerminalDisplay display;
    display.appendToolResult("readFile", true, "Example source read.", "");
    display.addMessage("Thinking", "I have read the source and will check its behavior.");
    display.appendToolResult("editFile", true, "Example edit saved.", "");
    display.appendToolResult("checkSyntax", true, "Example syntax check passed.", "");
    display.addMessage("IA", "Resultado de demonstração: chamada única, pensamento, duas chamadas consecutivas e fala.");
    display.appendToolResult("buildCode", false, "", "Example build failure, preserved in the tool details.");
    display.addMessage("Thinking", "I will inspect the build error before claiming success.");
    display.run([](const std::string &) {});
}
