#include "src/logging/logger.h"
#include <cassert>
#include <iostream>
int main() {
    Log::file.open("logger-check.log", std::ios::trunc);
    Log::SystemBuffer buffer;
    auto *old = std::cerr.rdbuf(&buffer);
    Log::write("USER", "olá\nsegunda linha");
    std::cerr << "[RECOVERY] teste\n" << "[TTS] teste\n";
    std::cerr.rdbuf(old);
    Log::file.close();
    std::ifstream input("logger-check.log");
    std::string contents((std::istreambuf_iterator<char>(input)), {});
    assert(contents.find("#USER] olá") != std::string::npos);
    assert(contents.find("#USER] segunda linha") != std::string::npos);
    assert(contents.find("#RECOVERY] [RECOVERY] teste") != std::string::npos);
    assert(contents.find("#TTS] [TTS] teste") != std::string::npos);
}
