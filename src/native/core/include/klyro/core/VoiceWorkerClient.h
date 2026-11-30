#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace klyro::core {

struct VoiceHardwareCapabilities {
    bool workerRunning{false};
    bool cudaAvailable{false};
    std::string gpuName;
    std::uint32_t vramTotalMb{0};
    std::uint32_t vramFreeMb{0};
    std::uint32_t cpuThreads{4};
    std::string pythonPath;
};

struct VoiceIdentityInfo {
    std::string id;
    std::string name;
    std::string lang;
    std::string gender;
};

struct VoiceModelInfo {
    std::string id;
    std::string name;
    std::string kind;     // "tts" | "asr" | "vad"
    std::string license;
    std::uint32_t sizeMb{0};
    bool installed{false};
    bool packageAvailable{false};
    bool supportsSpeed{false};
    bool supportsExpressiveness{false};
    std::vector<std::string> languages;
    std::vector<VoiceIdentityInfo> voices;
};

struct WorkerAsrResult {
    bool ok{false};
    std::string text;
    std::string language;
    double languageProbability{0.0};
    std::uint32_t latencyMs{0};
    std::string error;
};

struct WorkerTtsDoneInfo {
    bool ok{false};
    bool cancelled{false};
    std::uint32_t firstAudioMs{0};
    double rtf{0.0};
    std::string error;
};

struct VoiceModelProgress {
    std::string modelId;
    int percent{0};
    std::string stage;
};

// Manages the local Python voice worker process over anonymous stdin/stdout pipes
// inside a Windows JobObject (automatically terminated if Klyro exits).
class VoiceWorkerClient {
public:
    VoiceWorkerClient();
    ~VoiceWorkerClient();

    VoiceWorkerClient(const VoiceWorkerClient&) = delete;
    VoiceWorkerClient& operator=(const VoiceWorkerClient&) = delete;

    static std::string FindPythonExecutable();
    static std::string FindWorkerScriptPath();

    bool EnsureStarted();
    void Stop();
    bool IsRunning() const;

    VoiceHardwareCapabilities Capabilities() const;
    bool RefreshModels(std::vector<VoiceModelInfo>& outModels, VoiceHardwareCapabilities& outHw);
    bool DownloadModel(
        const std::string& modelId,
        std::function<void(const VoiceModelProgress&)> onProgress,
        std::string& outError);
    bool DeleteModel(const std::string& modelId);
    bool Warmup(const std::string& ttsModel, const std::string& asrModel);

    // Returns speech probability [0.0, 1.0] via Silero VAD; -1.0f if unavailable.
    float ProcessVadChunk(const float* pcm16k, std::size_t count);

    WorkerAsrResult Transcribe(
        const float* pcm16k,
        std::size_t count,
        const std::string& language = "auto",
        const std::string& modelSize = "small");

    // Streams synthesized float32 PCM chunks to `onChunk` until complete or cancelled.
    WorkerTtsDoneInfo SynthesizeStreaming(
        const std::string& text,
        const std::string& modelId,
        const std::string& voiceId,
        float speed,
        float expressiveness,
        const std::string& language,
        std::function<void(const float* pcm, std::size_t count, std::uint32_t sampleRate)> onChunk);

    void CancelActiveSynthesis();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace klyro::core
