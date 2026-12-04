#include "src/agent/internal_tools/audio/platform.h"
#include "tts-platform-fixed.h"
#include <iostream>
#include <thread>

template<class Pipe, class Stop>
void probe(const char* label, Pipe pipe, Stop stop) {
    std::cout << label << ": opened=" << (pipe.stream != nullptr) << std::endl;
    if (!pipe.stream) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const std::string phrase="Teste de diagnostico do sistema de voz.\n";
    auto bytes=std::fwrite(phrase.data(),1,phrase.size(),pipe.stream);
    auto flushed=std::fflush(pipe.stream);
    std::cout << label << ": bytes=" << bytes << " flush=" << flushed << " error=" << std::ferror(pipe.stream) << std::endl;
    std::fclose(pipe.stream); pipe.stream=nullptr;
    auto waited=WaitForSingleObject(pipe.process,15000);
    DWORD code=0; GetExitCodeProcess(pipe.process,&code);
    std::cout << label << ": wait=" << waited << " exit=" << code << std::endl;
    stop(pipe);
}
int main() {
    auto cmd=platform::quote(std::filesystem::absolute(platform::piperExecutable()))+
        " --model "+platform::quote(std::filesystem::absolute("libs/piper/piper-models/pt_BR-faber-medium.onnx"))+
        " --length_scale 1.00 --noise_scale 0.667 --noise_w 0.80 --sentence_silence 0.15 --output_raw | "+platform::playerCommand(22050);
    probe("CURRENT",platform::openPipeWrite(cmd),[](auto& p){platform::stopPipe(p);});
    probe("FIXED",platformFixed::openPipeWrite(cmd),[](auto& p){platformFixed::stopPipe(p);});
}
