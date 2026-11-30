#include "klyro/core/VoiceEngine.h"

#include "klyro/core/ProcessBroker.h"

#include <Windows.h>
#include <sapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

#pragma comment(lib, "ole32.lib")

namespace klyro::core {
namespace {

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

std::filesystem::path FindWhisperExe() {
    if (::GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0) > 0) {
        std::wstring buf(32768, L'\0');
        const DWORD len = ::GetEnvironmentVariableW(
            L"LOCALAPPDATA", buf.data(), static_cast<DWORD>(buf.size()));
        if (len > 0) {
            buf.resize(len);
            const auto exe = std::filesystem::path(buf) / L"Klyro" / L"whisper" / L"whisper-cli.exe";
            if (std::filesystem::exists(exe)) {
                return exe;
            }
        }
    }
    return {};
}

std::filesystem::path FindWhisperModel(const std::filesystem::path& whisperDir) {
    if (whisperDir.empty() || !std::filesystem::exists(whisperDir)) return {};
    for (const auto& entry : std::filesystem::directory_iterator(whisperDir)) {
        if (entry.is_regular_file() && entry.path().extension() == L".bin") {
            return entry.path();
        }
    }
    return {};
}

bool WriteWavFile16kMono(const std::filesystem::path& path, const std::vector<float>& samples) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    std::vector<std::int16_t> pcm16(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        pcm16[i] = static_cast<std::int16_t>(std::clamp(samples[i], -1.0f, 1.0f) * 32767.0f);
    }
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(pcm16.size() * sizeof(std::int16_t));
    const std::uint32_t riffSize = 36u + dataBytes;
    const std::uint16_t audioFormat = 1;
    const std::uint16_t numChannels = 1;
    const std::uint32_t sampleRate = 16000;
    const std::uint32_t byteRate = 32000;
    const std::uint16_t blockAlign = 2;
    const std::uint16_t bitsPerSample = 16;
    const std::uint32_t fmtSize = 16;

    out.write("RIFF", 4);
    out.write(reinterpret_cast<const char*>(&riffSize), 4);
    out.write("WAVEfmt ", 8);
    out.write(reinterpret_cast<const char*>(&fmtSize), 4);
    out.write(reinterpret_cast<const char*>(&audioFormat), 2);
    out.write(reinterpret_cast<const char*>(&numChannels), 2);
    out.write(reinterpret_cast<const char*>(&sampleRate), 4);
    out.write(reinterpret_cast<const char*>(&byteRate), 4);
    out.write(reinterpret_cast<const char*>(&blockAlign), 2);
    out.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
    out.write("data", 4);
    out.write(reinterpret_cast<const char*>(&dataBytes), 4);
    if (!pcm16.empty()) {
        out.write(reinterpret_cast<const char*>(pcm16.data()), dataBytes);
    }
    return out.good();
}

float ComputeEffectiveSpeed(const VoiceConfig& cfg) {
    float mult = 1.0f;
    switch (cfg.personality) {
        case VoicePersonality::Calm: mult = 0.92f; break;
        case VoicePersonality::Energetic: mult = 1.10f; break;
        case VoicePersonality::Professional: mult = 1.02f; break;
        case VoicePersonality::Friendly: mult = 1.00f; break;
        case VoicePersonality::Natural:
        default: mult = 1.0f; break;
    }
    return std::clamp(cfg.speed * mult, 0.5f, 2.0f);
}

}  // namespace

VoiceEngine::VoiceEngine() {
    m_ttsThread = std::thread([this]() { TtsWorkerLoop(); });
}

VoiceEngine::~VoiceEngine() {
    CancelCapture();
    StopSpeaking();
    m_ttsThreadRunning.store(false, std::memory_order_release);
    m_ttsQueueCv.notify_all();
    if (m_ttsThread.joinable()) {
        m_ttsThread.join();
    }
    m_audio.StopPlayback();
    m_worker.Stop();
}

std::string VoiceEngine::TurnStateToString(VoiceTurnState s) {
    switch (s) {
        case VoiceTurnState::Listening: return "listening";
        case VoiceTurnState::Thinking: return "thinking";
        case VoiceTurnState::Speaking: return "speaking";
        case VoiceTurnState::Interrupted: return "interrupted";
        case VoiceTurnState::Muted: return "muted";
        case VoiceTurnState::Error: return "error";
        case VoiceTurnState::Idle:
        default: return "idle";
    }
}

bool VoiceEngine::IsLocalAsrInstalled() {
    if (!VoiceWorkerClient::FindWorkerScriptPath().empty()) {
        return true;
    }
    const auto exe = FindWhisperExe();
    if (exe.empty()) return false;
    return !FindWhisperModel(exe.parent_path()).empty();
}

void VoiceEngine::ApplyConfig(const VoiceConfig& cfg) {
    bool modeChangedToContinuous = false;
    bool mutedNow = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        modeChangedToContinuous = (cfg.mode == VoiceMode::Continuous && m_config.mode != VoiceMode::Continuous);
        m_config = cfg;
        mutedNow = cfg.muted;
    }
    m_segmenter.SetPersonality(cfg.personality);
    m_audio.SetAecEnabled(cfg.aecEnabled);
    m_audio.SetNoiseSuppressionEnabled(cfg.noiseSuppressionEnabled);
    if (!cfg.inputDeviceId.empty()) m_audio.SetInputDevice(cfg.inputDeviceId);
    if (!cfg.outputDeviceId.empty()) m_audio.SetOutputDevice(cfg.outputDeviceId);

    if (mutedNow) {
        SetMuted(true);
    } else if (m_turnState.load(std::memory_order_acquire) == VoiceTurnState::Muted) {
        m_turnState.store(VoiceTurnState::Idle, std::memory_order_release);
    }

    if (modeChangedToContinuous && !mutedNow) {
        m_worker.EnsureStarted();
        StartCapture();
    }
    EmitStatus();
}

VoiceConfig VoiceEngine::Config() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_config;
}

void VoiceEngine::SetMuted(bool muted) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_config.muted = muted;
    }
    if (muted) {
        CancelCapture();
        m_turnState.store(VoiceTurnState::Muted, std::memory_order_release);
    } else {
        m_turnState.store(VoiceTurnState::Idle, std::memory_order_release);
        if (Config().mode == VoiceMode::Continuous) {
            StartCapture();
        }
    }
    EmitStatus();
}

void VoiceEngine::SetTurnState(VoiceTurnState state) {
    m_turnState.store(state, std::memory_order_release);
    EmitStatus();
}

std::vector<AudioDeviceInfo> VoiceEngine::ListDevices(bool capture) const {
    return WasapiAudioEngine::EnumerateDevices(capture);
}

bool VoiceEngine::ListModels(std::vector<VoiceModelInfo>& outModels, VoiceHardwareCapabilities& outHw) {
    return m_worker.RefreshModels(outModels, outHw);
}

bool VoiceEngine::DownloadModel(
    const std::string& modelId,
    std::function<void(const VoiceModelProgress&)> onProgress,
    std::string& outError) {
    return m_worker.DownloadModel(modelId, std::move(onProgress), outError);
}

bool VoiceEngine::DeleteModel(const std::string& modelId) {
    return m_worker.DeleteModel(modelId);
}

void VoiceEngine::SetStatusCallback(std::function<void(const VoiceStatus&)> cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_onStatus = std::move(cb);
}

void VoiceEngine::SetUtteranceCallback(std::function<void(const VoiceTranscriptionResult&)> cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_onUtterance = std::move(cb);
}

void VoiceEngine::SetBargeInCallback(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_onBargeIn = std::move(cb);
}

bool VoiceEngine::StartCapture(std::function<void(float level01)> onLevel) {
    if (Config().muted) {
        m_turnState.store(VoiceTurnState::Muted, std::memory_order_release);
        EmitStatus();
        return false;
    }
    if (m_capturing.load(std::memory_order_acquire)) {
        return true;
    }

    if (Config().mode == VoiceMode::PushToTalk) {
        StopSpeaking();
    }

    m_worker.EnsureStarted();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_capturePcm16k.clear();
        m_vadWindow.clear();
        m_speechActive = false;
        m_silenceMs = 0;
        m_speechMs = 0;
        m_vadFrameCounter = 0;
        if (onLevel) {
            m_onLevel = std::move(onLevel);
        }
    }

    const std::string inputId = Config().inputDeviceId;
    m_capturing.store(true, std::memory_order_release);
    if (!m_speaking.load(std::memory_order_acquire)) {
        m_turnState.store(VoiceTurnState::Listening, std::memory_order_release);
    }

    const bool started = m_audio.StartCapture(
        inputId,
        [this](const float* pcm16k, std::size_t count) { OnAudioCaptured16k(pcm16k, count); },
        [this](const AudioWaveformFrame& frame) {
            std::function<void(float)> lvlCb;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                lvlCb = m_onLevel;
            }
            if (lvlCb) lvlCb(frame.inputLevel);
        });

    if (!started) {
        m_capturing.store(false, std::memory_order_release);
        m_turnState.store(VoiceTurnState::Error, std::memory_order_release);
    }
    EmitStatus();
    return started;
}

void VoiceEngine::OnAudioCaptured16k(const float* pcm16k, std::size_t count) {
    if (!pcm16k || count == 0 || !m_capturing.load(std::memory_order_acquire)) {
        return;
    }

    VoiceConfig cfg;
    bool isContinuous = false;
    bool triggerUtterance = false;
    bool triggerBargeIn = false;
    std::vector<float> utteranceSamples;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        cfg = m_config;
        isContinuous = (cfg.mode == VoiceMode::Continuous);

        // Cap buffer at 60s (960,000 samples)
        if (m_capturePcm16k.size() + count <= 960000) {
            m_capturePcm16k.insert(m_capturePcm16k.end(), pcm16k, pcm16k + count);
        }
        m_vadWindow.insert(m_vadWindow.end(), pcm16k, pcm16k + count);

        // Compute chunk energy
        double sumSq = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            sumSq += static_cast<double>(pcm16k[i]) * static_cast<double>(pcm16k[i]);
        }
        const float rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(count)));
        const float energyThreshold = 0.015f + (1.0f - cfg.micSensitivity) * 0.05f;
        const float bargeInThreshold = 0.035f + (1.0f - cfg.bargeInSensitivity) * 0.08f;

        if (m_speaking.load(std::memory_order_acquire)) {
            // Barge-in detection while Klyro is speaking (after AEC)
            if (isContinuous && rms > bargeInThreshold) {
                ++m_vadFrameCounter;
                if (m_vadFrameCounter >= 3) {
                    triggerBargeIn = true;
                    m_vadFrameCounter = 0;
                    m_speechActive = true;
                    m_silenceMs = 0;
                    m_speechMs = 100;
                    // Keep only recent 200ms pre-roll
                    if (m_capturePcm16k.size() > 3200) {
                        m_capturePcm16k.erase(m_capturePcm16k.begin(), m_capturePcm16k.end() - 3200);
                    }
                }
            } else {
                m_vadFrameCounter = 0;
                // Do not accumulate Klyro's own echo into user utterance buffer
                if (m_capturePcm16k.size() > 3200) {
                    m_capturePcm16k.erase(m_capturePcm16k.begin(), m_capturePcm16k.end() - 3200);
                }
            }
        } else if (isContinuous) {
            const std::uint32_t chunkMs = static_cast<std::uint32_t>((count * 1000) / 16000);
            bool speechNow = rms > energyThreshold;

            if (speechNow) {
                m_speechActive = true;
                m_silenceMs = 0;
                m_speechMs += chunkMs;
            } else if (m_speechActive) {
                m_silenceMs += chunkMs;
                if (m_silenceMs >= 680 && m_speechMs >= 220) {
                    triggerUtterance = true;
                    utteranceSamples = std::move(m_capturePcm16k);
                    m_capturePcm16k.clear();
                    m_speechActive = false;
                    m_silenceMs = 0;
                    m_speechMs = 0;
                }
            } else {
                // Keep rolling 300ms pre-roll while waiting for speech
                if (m_capturePcm16k.size() > 4800) {
                    m_capturePcm16k.erase(m_capturePcm16k.begin(), m_capturePcm16k.end() - 4800);
                }
            }
        }
    }

    if (triggerBargeIn) {
        StopSpeaking();
        m_turnState.store(VoiceTurnState::Interrupted, std::memory_order_release);
        EmitStatus();
        std::function<void()> bargeCb;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            bargeCb = m_onBargeIn;
        }
        if (bargeCb) bargeCb();
        m_turnState.store(VoiceTurnState::Listening, std::memory_order_release);
        EmitStatus();
    }

    if (triggerUtterance && !utteranceSamples.empty()) {
        std::thread([this, samples = std::move(utteranceSamples), cfg]() {
            m_turnState.store(VoiceTurnState::Thinking, std::memory_order_release);
            EmitStatus();

            const auto wRes = m_worker.Transcribe(samples.data(), samples.size(), cfg.language, cfg.asrModel);
            VoiceTranscriptionResult out;
            out.ok = wRes.ok;
            out.text = wRes.text;
            out.language = wRes.language;
            out.latencyMs = wRes.latencyMs;
            out.error = wRes.error;

            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_lastAsrLatencyMs = out.latencyMs;
                if (!out.language.empty()) m_detectedLanguage = out.language;
            }

            std::function<void(const VoiceTranscriptionResult&)> uttCb;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                uttCb = m_onUtterance;
            }
            if (uttCb && out.ok) {
                uttCb(out);
            } else if (!m_speaking.load(std::memory_order_acquire)) {
                m_turnState.store(
                    m_capturing.load(std::memory_order_acquire) ? VoiceTurnState::Listening : VoiceTurnState::Idle,
                    std::memory_order_release);
                EmitStatus();
            }
        }).detach();
    }
}

void VoiceEngine::CancelCapture() {
    m_capturing.store(false, std::memory_order_release);
    m_audio.StopCapture();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_capturePcm16k.clear();
        m_vadWindow.clear();
        m_speechActive = false;
        m_silenceMs = 0;
        m_speechMs = 0;
    }
    if (!m_speaking.load(std::memory_order_acquire)) {
        m_turnState.store(Config().muted ? VoiceTurnState::Muted : VoiceTurnState::Idle, std::memory_order_release);
    }
    EmitStatus();
}

VoiceTranscriptionResult VoiceEngine::StopCaptureAndTranscribe() {
    m_capturing.store(false, std::memory_order_release);
    m_audio.StopCapture();

    std::vector<float> samples;
    VoiceConfig cfg;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        samples = std::move(m_capturePcm16k);
        m_capturePcm16k.clear();
        cfg = m_config;
    }

    VoiceTranscriptionResult result;
    if (samples.size() < 1600) {
        result.error = "Audio capture too short (hold push-to-talk slightly longer).";
        m_turnState.store(VoiceTurnState::Idle, std::memory_order_release);
        EmitStatus();
        return result;
    }

    m_turnState.store(VoiceTurnState::Thinking, std::memory_order_release);
    EmitStatus();

    // Primary: Faster-Whisper via managed Python worker
    if (m_worker.EnsureStarted()) {
        const auto wRes = m_worker.Transcribe(samples.data(), samples.size(), cfg.language, cfg.asrModel);
        if (wRes.ok || wRes.error != "Python voice worker unavailable.") {
            result.ok = wRes.ok;
            result.text = wRes.text;
            result.language = wRes.language;
            result.latencyMs = wRes.latencyMs;
            result.error = wRes.error;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_lastAsrLatencyMs = result.latencyMs;
                if (!result.language.empty()) m_detectedLanguage = result.language;
            }
            m_turnState.store(VoiceTurnState::Idle, std::memory_order_release);
            EmitStatus();
            return result;
        }
    }

    // Fallback: local whisper-cli.exe if present
    const auto whisperExe = FindWhisperExe();
    const auto whisperModel = FindWhisperModel(whisperExe.empty() ? std::filesystem::path{} : whisperExe.parent_path());
    if (whisperExe.empty() || whisperModel.empty()) {
        result.error = "Local ASR worker unavailable and whisper-cli.exe not found.";
        m_turnState.store(VoiceTurnState::Error, std::memory_order_release);
        EmitStatus();
        return result;
    }

    wchar_t tempDir[MAX_PATH]{};
    ::GetTempPathW(MAX_PATH, tempDir);
    const auto wavPath = std::filesystem::path(tempDir) / L"klyro_ptt_capture.wav";
    if (!WriteWavFile16kMono(wavPath, samples)) {
        result.error = "Failed to write temporary WAV buffer for local transcription.";
        m_turnState.store(VoiceTurnState::Error, std::memory_order_release);
        EmitStatus();
        return result;
    }

    std::atomic<bool> cancelFlag{false};
    const auto procRes = ExecuteProgramBounded(
        whisperExe,
        {L"-m", whisperModel.wstring(), L"-f", wavPath.wstring(), L"-nt", L"-l", L"auto"},
        whisperExe.parent_path(),
        20000,
        cancelFlag);
    std::error_code ec;
    std::filesystem::remove(wavPath, ec);

    if (!procRes.ok) {
        result.error = "Local whisper-cli execution failed.";
        m_turnState.store(VoiceTurnState::Error, std::memory_order_release);
        EmitStatus();
        return result;
    }

    std::string text = procRes.stdoutText;
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.pop_back();
    }
    if (text.empty()) {
        result.error = "No speech detected.";
    } else {
        result.ok = true;
        result.text = std::move(text);
    }
    m_turnState.store(VoiceTurnState::Idle, std::memory_order_release);
    EmitStatus();
    return result;
}

void VoiceEngine::WarmupAsync() {
    std::thread([this]() {
        m_worker.EnsureStarted();
    }).detach();
}

bool VoiceEngine::SpeakTextAsync(std::string_view textUtf8) {
    const std::string clean = SpeechProcessor::NormalizeForSpeech(textUtf8);
    if (clean.empty()) return false;

    SpokenSegment seg;
    seg.text = clean;
    seg.language = SpeechProcessor::DetectLanguage(clean);
    seg.style = Config().personality;
    seg.isFinal = true;

    m_ttsCancel.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_ttsQueueMutex);
        m_ttsQueue.push_back(std::move(seg));
    }
    m_ttsQueueCv.notify_one();
    return true;
}

void VoiceEngine::BeginLlmSpeechStream() {
    m_ttsCancel.store(false, std::memory_order_release);
    m_segmenter.SetPersonality(Config().personality);
    m_segmenter.Reset();
}

void VoiceEngine::PushLlmDelta(std::string_view deltaUtf8) {
    if (m_ttsCancel.load(std::memory_order_acquire)) return;
    auto segs = m_segmenter.PushDelta(deltaUtf8);
    if (segs.empty()) return;
    {
        std::lock_guard<std::mutex> lock(m_ttsQueueMutex);
        for (auto& s : segs) {
            m_ttsQueue.push_back(std::move(s));
        }
    }
    m_ttsQueueCv.notify_one();
}

void VoiceEngine::EndLlmSpeechStream() {
    if (m_ttsCancel.load(std::memory_order_acquire)) return;
    auto segs = m_segmenter.Flush();
    if (segs.empty()) return;
    {
        std::lock_guard<std::mutex> lock(m_ttsQueueMutex);
        for (auto& s : segs) {
            m_ttsQueue.push_back(std::move(s));
        }
    }
    m_ttsQueueCv.notify_one();
}

void VoiceEngine::TtsWorkerLoop() {
    while (m_ttsThreadRunning.load(std::memory_order_acquire)) {
        SpokenSegment seg;
        {
            std::unique_lock<std::mutex> lock(m_ttsQueueMutex);
            m_ttsQueueCv.wait(lock, [this]() {
                return !m_ttsQueue.empty() || !m_ttsThreadRunning.load(std::memory_order_acquire);
            });
            if (!m_ttsThreadRunning.load(std::memory_order_acquire)) break;
            seg = std::move(m_ttsQueue.front());
            m_ttsQueue.pop_front();
        }

        if (m_ttsCancel.load(std::memory_order_acquire)) {
            continue;
        }

        m_speaking.store(true, std::memory_order_release);
        m_turnState.store(VoiceTurnState::Speaking, std::memory_order_release);
        EmitStatus();

        SpeakSegment(seg);

        // Wait briefly for ring buffer to drain if this was the final segment and not cancelled
        bool queueEmpty = false;
        {
            std::lock_guard<std::mutex> lock(m_ttsQueueMutex);
            queueEmpty = m_ttsQueue.empty();
        }
        if (queueEmpty) {
            while (!m_ttsCancel.load(std::memory_order_acquire) &&
                   m_audio.QueuedPlaybackSamples() > 0) {
                ::Sleep(20);
            }
            m_speaking.store(false, std::memory_order_release);
            if (m_turnState.load(std::memory_order_acquire) == VoiceTurnState::Speaking) {
                const auto nextState = m_capturing.load(std::memory_order_acquire)
                    ? VoiceTurnState::Listening
                    : (Config().muted ? VoiceTurnState::Muted : VoiceTurnState::Idle);
                m_turnState.store(nextState, std::memory_order_release);
            }
            EmitStatus();
        }
    }
}

void VoiceEngine::SpeakSegment(const SpokenSegment& seg) {
    const VoiceConfig cfg = Config();
    const std::string targetLang = (cfg.language != "auto") ? cfg.language : seg.language;

    // Language-aware model selection: if Hebrew is detected and active model is Kokoro (EN-only),
    // automatically route to Chatterbox Multilingual if available, or SAPI fallback.
    std::string modelId = cfg.ttsModel;
    if ((targetLang == "he" || targetLang == "mixed") && modelId == "kokoro-82m") {
        modelId = "chatterbox-multilingual";
    }

    if (modelId != "windows-sapi" && m_worker.EnsureStarted()) {
        m_audio.StartPlayback(cfg.outputDeviceId);
        const float effSpeed = ComputeEffectiveSpeed(cfg);
        const auto done = m_worker.SynthesizeStreaming(
            seg.text,
            modelId,
            cfg.voiceId,
            effSpeed,
            cfg.expressiveness,
            targetLang,
            [this, vol = cfg.volume](const float* pcm, std::size_t count, std::uint32_t sr) {
                std::size_t offset = 0;
                while (offset < count && !m_ttsCancel.load(std::memory_order_acquire)) {
                    const std::size_t wrote = m_audio.EnqueuePlaybackPcm(pcm + offset, count - offset, sr, vol);
                    if (wrote == 0) {
                        ::Sleep(25);
                    } else {
                        offset += wrote;
                    }
                }
            });

        if (done.ok) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (done.firstAudioMs > 0) m_lastFirstAudioMs = done.firstAudioMs;
            if (done.rtf > 0.0) m_lastTtsRtf = done.rtf;
            if (!m_ttsCancel.load(std::memory_order_acquire) && seg.pauseAfterMs > 0) {
                ::Sleep(std::min<std::uint32_t>(seg.pauseAfterMs, 400));
            }
            return;
        }
        if (done.cancelled || m_ttsCancel.load(std::memory_order_acquire)) {
            return;
        }
    }

    // Fallback to Windows SAPI
    SpeakWithSapiFallback(seg.text);
}

void VoiceEngine::SpeakWithSapiFallback(std::string_view textUtf8) {
    const std::wstring wide = Utf8ToWide(textUtf8);
    if (wide.empty()) return;
    const HRESULT hrInit = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ISpVoice* voice = nullptr;
    if (SUCCEEDED(::CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, reinterpret_cast<void**>(&voice))) && voice) {
        voice->Speak(wide.c_str(), SPF_PURGEBEFORESPEAK, nullptr);
        voice->Release();
    }
    if (SUCCEEDED(hrInit)) {
        ::CoUninitialize();
    }
}

void VoiceEngine::StopSpeaking() {
    m_ttsCancel.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_ttsQueueMutex);
        m_ttsQueue.clear();
    }
    m_segmenter.Reset();
    m_audio.FlushPlayback();
    m_worker.CancelActiveSynthesis();

    if (m_speaking.exchange(false, std::memory_order_acq_rel)) {
        const HRESULT hrInit = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ISpVoice* voice = nullptr;
        if (SUCCEEDED(::CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, reinterpret_cast<void**>(&voice))) && voice) {
            voice->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr);
            voice->Release();
        }
        if (SUCCEEDED(hrInit)) {
            ::CoUninitialize();
        }
    }

    const auto nextState = m_capturing.load(std::memory_order_acquire)
        ? VoiceTurnState::Listening
        : (Config().muted ? VoiceTurnState::Muted : VoiceTurnState::Idle);
    m_turnState.store(nextState, std::memory_order_release);
    EmitStatus();
}

bool VoiceEngine::PreviewVoice(const std::string& sampleText) {
    StopSpeaking();
    const VoiceConfig cfg = Config();
    std::string text = sampleText;
    if (text.empty()) {
        if (cfg.language == "he") {
            text = "שלום, אני קלירו. איך אוכל לעזור לך היום?";
        } else {
            text = "Hey there, I'm Klyro. I'm ready whenever you want to talk.";
        }
    }
    return SpeakTextAsync(text);
}

VoiceStatus VoiceEngine::Status() const {
    const auto wf = m_audio.LatestWaveform();
    const auto audioMetrics = m_audio.Metrics();
    const auto hw = m_worker.Capabilities();

    std::lock_guard<std::mutex> lock(m_mutex);
    VoiceStatus s;
    s.capturing = m_capturing.load(std::memory_order_acquire);
    s.speaking = m_speaking.load(std::memory_order_acquire);
    s.asrAvailable = IsLocalAsrInstalled();
    s.ttsAvailable = true;
    s.workerRunning = m_worker.IsRunning();
    s.cudaAvailable = hw.cudaAvailable;
    s.muted = m_config.muted;
    s.turnState = TurnStateToString(m_turnState.load(std::memory_order_acquire));
    s.mode = (m_config.mode == VoiceMode::Continuous) ? "continuous" : "push_to_talk";
    s.activeModel = m_config.ttsModel;
    s.activeVoice = m_config.voiceId;
    s.detectedLanguage = m_detectedLanguage;
    s.inputLevel = wf.inputLevel;
    s.outputLevel = wf.outputLevel;
    s.waveformBars = wf.bars;
    s.firstAudioMs = m_lastFirstAudioMs;
    s.asrLatencyMs = m_lastAsrLatencyMs;
    s.ttsRtf = m_lastTtsRtf;
    s.underrunCount = audioMetrics.underrunCount;
    s.detail = m_lastDetail;
    return s;
}

void VoiceEngine::EmitStatus() {
    std::function<void(const VoiceStatus&)> cb;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        cb = m_onStatus;
    }
    if (cb) {
        cb(Status());
    }
}

}  // namespace klyro::core
