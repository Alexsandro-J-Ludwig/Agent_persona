#include "models.h"

const std::vector<Model> MODEL_LIST = {

        // =========== LOCAL =================
        {
          "qwen3.5-9b",
          ModelRole::Agent,
          ModelBackend::LlmServer,
          262144,
          16384,
          {"off", "low", "medium", "high", "max"},
          30 * MINUTE,
      },
      {"qwen4",
       ModelRole::Coder,
       ModelBackend::LlmServer,
       65536,
       16384,
       {"off", "low", "high", "xhigh"},
       0},
      {"gpt-oss",
       ModelRole::Think,
       ModelBackend::LlmServer,
       16384,
       16384,
       {"off", "low", "medium", "high", "max"},
       0},

           /*
    // ============ REMOTE ==================
    {{{
          "qwen3.5-9b:LATEST",
          ModelRole::Agent,
          ModelBackend::LlmServer,
          262144,
          4096,
          30 * MINUTE,
      },
      {"qwen4-35b-a3b:LATEST",
       ModelRole::Coder,
       ModelBackend::LlmServer,
       131072,
       16384,
       0},
      {"qwen3-next-80b-a3b-thinking:LATEST",
       ModelRole::Think,
       ModelBackend::LlmServer,
       131072,
       16384,
       0},
       */

      {"libs/piper/piper-models/pt_BR-faber-medium.onnx",
       ModelRole::TTS,
       ModelBackend::TTSService,
       0,
       0,
       {},
       0,
       TTSConfig{
           22050,  // model_rate
           22050,  // playback_rate (21000 deixa a voz levemente mais grave/encorpada que 22050)
           1.00f,  // length_scale (12% mais rápido para compensar o tom mais grave)
           0.667f, // noise_scale (fala mais firme e menos cantada)
           0.8f,   // noise_w
           0.15f   // sentence_silence (apenas 50ms de pausa entre frases para não ficar robótico!)
       }}};

Model getModel(ModelRole role)
{
    return MODEL_LIST.at(
        static_cast<std::size_t>(role));
}

#ifdef _WIN32
#define MODEL_EXPORT __declspec(dllexport)
#else
#define MODEL_EXPORT __attribute__((visibility("default")))
#endif

extern "C" MODEL_EXPORT const Model *getModelExport(ModelRole role)
{
    const auto index = static_cast<std::size_t>(role);
    return index < MODEL_LIST.size() ? &MODEL_LIST[index] : nullptr;
}
