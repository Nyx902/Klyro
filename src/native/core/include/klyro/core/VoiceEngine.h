#pragma once

#include "klyro/core/SpeechProcessor.h"
#include "klyro/core/VoiceWorkerClient.h"
#include "klyro/core/WasapiAudioEngine.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace klyro::core {

enum class VoiceMode {
    PushToTalk,
    Continuous
};

enum class VoiceTurnState {
    Idle,
    Listening,
    Thinking,
    Speaking,
    Interrupted,
    Muted,
    Error
};

struct VoiceConfig {
    VoiceMode mode{VoiceMode::PushToTalk};
    VoicePersonality personality{VoicePersonality::Natural};
    std::string ttsModel{"kokoro-82m"};
    std::string asrModel{"small"};
    std::string voiceId{"af_heart"};
    std::string language{"auto"};  // "auto", "en", "he"
    float speed{1.0f};
    float volume{1.0f};
    float expressiveness{0.5f};
    float micSensitivity{0.5f};       // 0.1 - 1.0
    float bargeInSensitivity{0.65f};  // 0.1 - 1.0
    std::string inputDeviceId;
    std::string outputDeviceId;
    bool muted{false};
    bool autoSpeakResponses{true};
    bool aecEnabled{true};
    bool noiseSuppressionEnabled{true};
};

struct VoiceStatus {
    bool capturing{false};
    bool speaking{false};
    bool asrAvailable{false};
    bool ttsAvailable{true};
    bool workerRunning{false};
    bool cudaAvailable{false};
    bool muted{false};
    std::string turnState{"idle"};  // idle|listening|thinking|speaking|interrupted|muted|error
    std::string mode{"push_to_talk"};
    std::string activeModel{"kokoro-82m"};
    std::string activeVoice{"af_heart"};
    std::string detectedLanguage;
    float inputLevel{0.0f};
    float outputLevel{0.0f};
    std::array<float, 16> waveformBars{};
    std::uint32_t firstAudioMs{0};
    std::uint32_t asrLatencyMs{0};
    double ttsRtf{0.0};
    std::uint64_t underrunCount{0};
    std::string detail;
};

struct VoiceTranscriptionResult {
    bool ok{false};
    std::string text;
    std::string language;
    std::uint32_t latencyMs{0};
    std::string error;
};

// Complete local-first real-time Windows voice engine:
// - Native WASAPI capture/render with lock-free ring buffers, NLMS AEC, and noise suppression
// - Managed Python worker for Silero VAD, Faster-Whisper ASR, Kokoro TTS, and Chatterbox TTS
// - Streaming LLM token -> SpeechProcessor -> TTS -> Audio Playback pipeline
// - Full conversational turn management with barge-in and end-of-speech detection
// - Graceful fallback to Windows SAPI (ISpVoice) and whisper-cli.exe
class VoiceEngine {
public:
    VoiceEngine();
    ~VoiceEngine();

    VoiceEngine(const VoiceEngine&) = delete;
    VoiceEngine& operator=(const VoiceEngine&) = delete;

    // Configuration & Device/Model Management
    void ApplyConfig(const VoiceConfig& cfg);
    VoiceConfig Config() const;
    void SetMuted(bool muted);
    void SetTurnState(VoiceTurnState state);

    std::vector<AudioDeviceInfo> ListDevices(bool capture) const;
    bool ListModels(std::vector<VoiceModelInfo>& outModels, VoiceHardwareCapabilities& outHw);
    bool DownloadModel(
        const std::string& modelId,
        std::function<void(const VoiceModelProgress&)> onProgress,
        std::string& outError);
    bool DeleteModel(const std::string& modelId);

    // Callbacks for real-time UI & LLM orchestration
    void SetStatusCallback(std::function<void(const VoiceStatus&)> cb);
    void SetUtteranceCallback(std::function<void(const VoiceTranscriptionResult&)> cb);
    void SetBargeInCallback(std::function<void()> cb);

    // Push-to-Talk & Continuous Capture
    bool StartCapture(std::function<void(float level01)> onLevel = nullptr);
    VoiceTranscriptionResult StopCaptureAndTranscribe();
    void CancelCapture();

    // Streaming & Direct TTS
    void WarmupAsync();
    bool SpeakTextAsync(std::string_view textUtf8);
    void BeginLlmSpeechStream();
    void PushLlmDelta(std::string_view deltaUtf8);
    void EndLlmSpeechStream();
    void StopSpeaking();
    bool PreviewVoice(const std::string& sampleText = "");

    VoiceStatus Status() const;
    static bool IsLocalAsrInstalled();
    static std::string TurnStateToString(VoiceTurnState s);

private:
    void OnAudioCaptured16k(const float* pcm16k, std::size_t count);
    void TtsWorkerLoop();
    void EmitStatus();
    void SpeakSegment(const SpokenSegment& seg);
    void SpeakWithSapiFallback(std::string_view textUtf8);

    WasapiAudioEngine m_audio;
    VoiceWorkerClient m_worker;
    StreamingSpeechSegmenter m_segmenter;

    mutable std::mutex m_mutex;
    VoiceConfig m_config{};
    std::atomic<VoiceTurnState> m_turnState{VoiceTurnState::Idle};
    std::atomic<bool> m_capturing{false};
    std::atomic<bool> m_speaking{false};
    std::atomic<bool> m_ttsCancel{false};
    std::atomic<bool> m_ttsThreadRunning{true};

    // Capture buffer & VAD state
    std::vector<float> m_capturePcm16k;
    std::vector<float> m_vadWindow;
    bool m_speechActive{false};
    std::uint32_t m_silenceMs{0};
    std::uint32_t m_speechMs{0};
    std::uint32_t m_vadFrameCounter{0};

    // Telemetry
    std::uint32_t m_lastFirstAudioMs{0};
    std::uint32_t m_lastAsrLatencyMs{0};
    double m_lastTtsRtf{0.0};
    std::string m_detectedLanguage;
    std::string m_lastDetail;

    // TTS queue
    std::mutex m_ttsQueueMutex;
    std::condition_variable m_ttsQueueCv;
    std::deque<SpokenSegment> m_ttsQueue;
    std::thread m_ttsThread;

    std::function<void(float)> m_onLevel;
    std::function<void(const VoiceStatus&)> m_onStatus;
    std::function<void(const VoiceTranscriptionResult&)> m_onUtterance;
    std::function<void()> m_onBargeIn;
};

}  // namespace klyro::core
