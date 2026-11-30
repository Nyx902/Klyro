#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace klyro::core {

struct AudioDeviceInfo {
    std::string id;
    std::string name;
    bool isDefault{false};
    bool isCapture{true};
};

struct AudioWaveformFrame {
    float inputLevel{0.0f};
    float outputLevel{0.0f};
    bool speechLikely{false};
    std::array<float, 16> bars{};
};

struct AudioEngineMetrics {
    std::uint64_t captureFrames{0};
    std::uint64_t renderFrames{0};
    std::uint64_t underrunCount{0};
    std::uint64_t overrunCount{0};
    std::uint32_t captureSampleRate{16000};
    std::uint32_t renderSampleRate{48000};
    std::string activeInputDevice;
    std::string activeOutputDevice;
};

// Lock-free Single-Producer Single-Consumer (SPSC) ring buffer for real-time audio.
class AudioRingBuffer {
public:
    explicit AudioRingBuffer(std::size_t capacitySamples = 48000 * 8);

    std::size_t Write(const float* data, std::size_t count);
    std::size_t Read(float* out, std::size_t count);
    std::size_t AvailableRead() const;
    std::size_t AvailableWrite() const;
    void Clear();

private:
    std::vector<float> m_buffer;
    std::size_t m_capacity{0};
    std::atomic<std::size_t> m_head{0};
    std::atomic<std::size_t> m_tail{0};
};

// Native Windows WASAPI low-latency audio engine with:
// - Device enumeration and automatic hotplug/default-device switching
// - 16kHz mono float32 capture stream with high-pass filter, NLMS AEC, and noise gate
// - Lock-free SPSC ring-buffered playback with instant FlushPlayback() for <50ms barge-in
// - Real-time 16-band waveform energy calculation from actual audio samples
class WasapiAudioEngine {
public:
    WasapiAudioEngine();
    ~WasapiAudioEngine();

    WasapiAudioEngine(const WasapiAudioEngine&) = delete;
    WasapiAudioEngine& operator=(const WasapiAudioEngine&) = delete;

    static std::vector<AudioDeviceInfo> EnumerateDevices(bool capture);

    bool StartCapture(
        const std::string& deviceId = "",
        std::function<void(const float* pcm16k, std::size_t count)> onCapture16k = nullptr,
        std::function<void(const AudioWaveformFrame& frame)> onWaveform = nullptr);
    void StopCapture();
    bool IsCapturing() const;

    bool StartPlayback(const std::string& deviceId = "");
    void StopPlayback();
    bool IsPlaybackActive() const;

    // Enqueue mono float32 PCM at `sampleRate` Hz (e.g., 24000 Hz from Kokoro/Chatterbox)
    // scaled by `volume` (0.0 - 1.5). Resamples to device mix format cleanly.
    std::size_t EnqueuePlaybackPcm(
        const float* monoPcm,
        std::size_t sampleCount,
        std::uint32_t sampleRate,
        float volume = 1.0f);

    // Immediately flushes queued playback audio (<1ms) for barge-in interruption.
    void FlushPlayback();

    std::size_t QueuedPlaybackSamples() const;
    AudioWaveformFrame LatestWaveform() const;
    AudioEngineMetrics Metrics() const;

    void SetInputDevice(const std::string& deviceId);
    void SetOutputDevice(const std::string& deviceId);
    void SetAecEnabled(bool enabled);
    void SetNoiseSuppressionEnabled(bool enabled);
    void NotifyDeviceChange();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace klyro::core
