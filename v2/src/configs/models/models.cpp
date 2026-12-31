#include "models.h"

#include <algorithm>
#include <stdexcept>

const std::vector<Model> MODEL_LIST = {
    // ============ REMOTE ==================
    {
        "qwen3.5-9b",
        ModelRole::Agent,
        ModelBackend::LlmServer,
        262144,
        131072,
        {"off", "low", "medium", "high", "max"},
        30 * MINUTE,
    },
    {
        "nemochonk-95b",
        ModelRole::Coder,
        ModelBackend::LlmServer,
        524288,
        131072,
        {"off", "low", "high", "max"},
        0,
    },
    // {
    //     "qwen3-next-80b-a3b-thinking:LATEST",
    //     ModelRole::Think,
    //     ModelBackend::LlmServer,
    //     32768,
    //     16384,
    //     {"off", "low", "medium", "high", "max"},
    //     0,
    // },
    {
        "gpt-oss-120b",
        ModelRole::Think,
        ModelBackend::LlmServer,
        131072,
        65536,
        {"off", "low", "medium", "high", "max"},
        0,
    },
    {
        "Spark",
        ModelRole::Decision,
        ModelBackend::CPUServer,
        16384,
        8192,
        {"off", "low", "medium", "high", "max"},
        0,
    },
    {
        "libs/piper/piper-models/pt_BR-faber-medium.onnx",
        ModelRole::TTS,
        ModelBackend::TTSService,
        0,
        0,
        {},
        0,
        TTSConfig{
            22050,  // model_rate
            22050,  // playback_rate
            1.00f,  // length_scale
            0.667f, // noise_scale
            0.8f,   // noise_w
            0.15f   // sentence_silence
        },
    },
};

namespace
{
    const Model *findModelByRole(ModelRole role) noexcept
    {
        const auto it = std::find_if(
            MODEL_LIST.begin(),
            MODEL_LIST.end(),
            [role](const Model &m)
            { return m.role == role; });
        return it != MODEL_LIST.end() ? &(*it) : nullptr;
    }
} // namespace

Model getModel(ModelRole role)
{
    if (const Model *found = findModelByRole(role))
        return *found;

    throw std::out_of_range("Modelo nao encontrado para o ModelRole solicitado");
}

#ifdef _WIN32
#define MODEL_EXPORT __declspec(dllexport)
#else
#define MODEL_EXPORT __attribute__((visibility("default")))
#endif

extern "C" MODEL_EXPORT const Model *getModelExport(ModelRole role)
{
    return findModelByRole(role);
}