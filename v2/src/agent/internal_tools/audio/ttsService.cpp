#include "ttsService.h"
#include "platform.h"
#include "src/configs/models/models.h"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <mutex>

#ifndef _WIN32
#include <csignal>
#endif

TTSService::TTSService()
{
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN); // fwrite retorna erro em vez de matar o processo
#endif

    const Model &model = getModel(ModelRole::TTS);
    model_path = model.name;
    sample_rate = model.tts.model_rate > 0 ? model.tts.model_rate : 22050;

    if (openStream())
        std::cerr << "[TTS] Piper iniciado (" << model_path << " @ " << sample_rate << " Hz)\n";
    else
        std::cerr << "[TTS ERRO] Nao foi possivel abrir o pipeline do Piper.\n";
}

TTSService::~TTSService()
{
    closeStream();
}

bool TTSService::openStream()
{
    const Model &model = getModel(ModelRole::TTS);
    if (model.name.empty())
        return false;

    namespace fs = std::filesystem;
    const auto &cfg = model.tts;

    const fs::path exe = fs::absolute(platform::piperExecutable());
    if (!fs::exists(exe))
    {
        std::cerr << "[TTS ERRO] Piper nao encontrado em " << exe << '\n';
        return false;
    }

    char flags[256];
    std::snprintf(flags, sizeof(flags),
                  "--length_scale %.2f --noise_scale %.3f --noise_w %.2f --sentence_silence %.2f",
                  cfg.length_scale, cfg.noise_scale, cfg.noise_w, cfg.sentence_silence);

    // piper ... --output_raw | player
    const std::string cmd =
        platform::quote(exe) + " --model " + platform::quote(fs::absolute(model.name)) +
        " " + flags + " --output_raw | " + platform::playerCommand(sample_rate);

    std::cerr << "[TTS DEBUG] Comando: " << cmd << '\n';

    pipeline = platform::openPipeWrite(cmd);
    return pipeline.stream != nullptr;
}

void TTSService::stop()
{
    std::lock_guard<std::mutex> lock(stream_mutex);
    platform::stopPipe(pipeline);
}

void TTSService::closeStream()
{
    platform::closePipe(pipeline);
}

bool TTSService::speak(const std::string &text)
{
    // Descontinuado: registrar cada trecho de fala gera logs excessivos durante o streaming.

    if (text.empty())
        return false;

    std::lock_guard<std::mutex> lock(stream_mutex);

    if (!pipeline.stream && !openStream())
    {
        std::cerr << "[TTS ERRO] Stream fechado e falha ao reabrir.\n";
        return false;
    }

    std::string clean_text = text;
    std::replace(clean_text.begin(), clean_text.end(), '\n', ' ');
    std::replace(clean_text.begin(), clean_text.end(), '\r', ' ');

    if (clean_text.find_first_not_of(" \t") == std::string::npos)
        return true;

    clean_text += '\n';

    const std::size_t written = std::fwrite(clean_text.data(), 1, clean_text.size(), pipeline.stream);
    // ====== CONFIRMA A ESCRITA E O FLUSH DO PIPE ======
    const int flushResult = std::fflush(pipeline.stream);

    // Descontinuado: registrar cada escrita gera logs excessivos durante o streaming.

    if (written != clean_text.size() ||
        flushResult != 0 ||
        std::ferror(pipeline.stream))
    {
        std::cerr << "[TTS AVISO] Pipe quebrou, tentando reconectar...\n";

        closeStream();

        if (!openStream())
            return false;

        const auto retried = std::fwrite(
            clean_text.data(),
            1,
            clean_text.size(),
            pipeline.stream);

        const int retryFlush = std::fflush(pipeline.stream);

        return retried == clean_text.size() &&
               retryFlush == 0 &&
               !std::ferror(pipeline.stream);
    }

    return true;
}
