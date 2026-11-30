#include "klyro/core/WasapiAudioEngine.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <initguid.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "avrt.lib")

namespace klyro::core {
namespace {

std::string WideToUtf8(const wchar_t* wide) {
    if (!wide || *wide == L'\0') {
        return {};
    }
    const int len = ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(len - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int len = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string ReadDeviceFriendlyName(IMMDevice* device) {
    if (!device) {
        return "Default Audio Device";
    }
    IPropertyStore* props = nullptr;
    if (FAILED(device->OpenPropertyStore(STGM_READ, &props)) || !props) {
        return "Audio Device";
    }
    PROPVARIANT varName;
    PropVariantInit(&varName);
    std::string name = "Audio Device";
    if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName)) &&
        varName.vt == VT_LPWSTR && varName.pwszVal) {
        name = WideToUtf8(varName.pwszVal);
    }
    PropVariantClear(&varName);
    props->Release();
    return name;
}

bool IsFloatFormat(const WAVEFORMATEX* wfx) {
    if (!wfx) return false;
    if (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wfx->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wfx);
        return ::IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
    }
    return false;
}

void Compute16BarsFromSamples(const float* samples, std::size_t count, std::array<float, 16>& bars, float& outRms) {
    if (!samples || count == 0) {
        bars.fill(0.0f);
        outRms = 0.0f;
        return;
    }
    double totalSq = 0.0;
    const std::size_t binSize = std::max<std::size_t>(1, count / 16);
    for (std::size_t b = 0; b < 16; ++b) {
        const std::size_t start = b * binSize;
        const std::size_t end = (b == 15) ? count : std::min(count, start + binSize);
        double binSq = 0.0;
        std::size_t n = 0;
        for (std::size_t i = start; i < end; ++i) {
            const double v = static_cast<double>(samples[i]);
            binSq += v * v;
            totalSq += v * v;
            ++n;
        }
        const float rms = n > 0 ? static_cast<float>(std::sqrt(binSq / static_cast<double>(n))) : 0.0f;
        bars[b] = std::min(1.0f, rms * 4.5f);
    }
    outRms = std::min(1.0f, static_cast<float>(std::sqrt(totalSq / static_cast<double>(count))) * 3.8f);
}

class DeviceNotificationClient final : public IMMNotificationClient {
public:
    explicit DeviceNotificationClient(WasapiAudioEngine* owner) : m_owner(owner) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(m_refCount.fetch_add(1, std::memory_order_relaxed) + 1);
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG next = static_cast<ULONG>(m_refCount.fetch_sub(1, std::memory_order_acq_rel) - 1);
        if (next == 0) {
            delete this;
        }
        return next;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override {
        if (m_owner) m_owner->NotifyDeviceChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
        if (m_owner) m_owner->NotifyDeviceChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override {
        if (m_owner) m_owner->NotifyDeviceChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override {
        if (m_owner) m_owner->NotifyDeviceChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    std::atomic<long> m_refCount{1};
    WasapiAudioEngine* m_owner{nullptr};
};

}  // namespace

AudioRingBuffer::AudioRingBuffer(std::size_t capacitySamples)
    : m_buffer(std::max<std::size_t>(capacitySamples, 1024), 0.0f),
      m_capacity(m_buffer.size()) {}

std::size_t AudioRingBuffer::Write(const float* data, std::size_t count) {
    if (!data || count == 0) return 0;
    const std::size_t head = m_head.load(std::memory_order_relaxed);
    const std::size_t tail = m_tail.load(std::memory_order_acquire);
    const std::size_t freeSpace = (m_capacity - 1) - ((head - tail + m_capacity) % m_capacity);
    const std::size_t toWrite = std::min(count, freeSpace);
    for (std::size_t i = 0; i < toWrite; ++i) {
        m_buffer[(head + i) % m_capacity] = data[i];
    }
    m_head.store((head + toWrite) % m_capacity, std::memory_order_release);
    return toWrite;
}

std::size_t AudioRingBuffer::Read(float* out, std::size_t count) {
    if (!out || count == 0) return 0;
    const std::size_t tail = m_tail.load(std::memory_order_relaxed);
    const std::size_t head = m_head.load(std::memory_order_acquire);
    const std::size_t avail = (head - tail + m_capacity) % m_capacity;
    const std::size_t toRead = std::min(count, avail);
    for (std::size_t i = 0; i < toRead; ++i) {
        out[i] = m_buffer[(tail + i) % m_capacity];
    }
    m_tail.store((tail + toRead) % m_capacity, std::memory_order_release);
    return toRead;
}

std::size_t AudioRingBuffer::AvailableRead() const {
    const std::size_t head = m_head.load(std::memory_order_acquire);
    const std::size_t tail = m_tail.load(std::memory_order_acquire);
    return (head - tail + m_capacity) % m_capacity;
}

std::size_t AudioRingBuffer::AvailableWrite() const {
    return (m_capacity - 1) - AvailableRead();
}

void AudioRingBuffer::Clear() {
    const std::size_t head = m_head.load(std::memory_order_acquire);
    m_tail.store(head, std::memory_order_release);
}

struct WasapiAudioEngine::Impl {
    AudioRingBuffer playbackRing{48000 * 12};
    AudioRingBuffer echoRefRing{16000 * 2};

    std::atomic<bool> captureRunning{false};
    std::atomic<bool> renderRunning{false};
    std::atomic<bool> deviceChangePending{false};
    std::atomic<bool> aecEnabled{true};
    std::atomic<bool> nsEnabled{true};

    std::atomic<std::uint64_t> captureFrames{0};
    std::atomic<std::uint64_t> renderFrames{0};
    std::atomic<std::uint64_t> underrunCount{0};
    std::atomic<std::uint64_t> overrunCount{0};
    std::atomic<std::uint32_t> renderSampleRate{48000};

    std::atomic<float> outputLevel{0.0f};
    std::atomic<float> inputLevel{0.0f};

    mutable std::mutex configMutex;
    std::string inputDeviceId;
    std::string outputDeviceId;
    std::string activeInputName;
    std::string activeOutputName;
    AudioWaveformFrame latestWaveform{};

    std::function<void(const float*, std::size_t)> onCapture16k;
    std::function<void(const AudioWaveformFrame&)> onWaveform;

    std::thread captureThread;
    std::thread renderThread;

    IMMDeviceEnumerator* notifEnumerator{nullptr};
    DeviceNotificationClient* notifClient{nullptr};

    void RegisterNotifications(WasapiAudioEngine* owner) {
        if (notifEnumerator) return;
        const HRESULT hrInit = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                       __uuidof(IMMDeviceEnumerator),
                                       reinterpret_cast<void**>(&notifEnumerator))) && notifEnumerator) {
            notifClient = new DeviceNotificationClient(owner);
            notifEnumerator->RegisterEndpointNotificationCallback(notifClient);
        }
        (void)hrInit;
    }

    void UnregisterNotifications() {
        if (notifEnumerator && notifClient) {
            notifEnumerator->UnregisterEndpointNotificationCallback(notifClient);
            notifClient->Release();
            notifClient = nullptr;
        }
        if (notifEnumerator) {
            notifEnumerator->Release();
            notifEnumerator = nullptr;
        }
    }

    void CaptureLoop() {
        const HRESULT hrCom = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        DWORD taskIndex = 0;
        HANDLE hTask = ::AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

        IMMDeviceEnumerator* enumerator = nullptr;
        ::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                           __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));

        // High-pass + NLMS AEC state
        float hpPrevIn = 0.0f;
        float hpPrevOut = 0.0f;
        constexpr std::size_t kAecTaps = 128;
        std::vector<float> aecWeights(kAecTaps, 0.0f);
        std::vector<float> aecRefHist(kAecTaps, 0.0f);
        std::size_t aecHistIdx = 0;
        float noiseFloor = 0.002f;

        while (captureRunning.load(std::memory_order_acquire) && enumerator) {
            deviceChangePending.store(false, std::memory_order_release);

            std::string devId;
            {
                std::lock_guard<std::mutex> lock(configMutex);
                devId = inputDeviceId;
            }

            IMMDevice* device = nullptr;
            if (!devId.empty()) {
                const std::wstring wId = Utf8ToWide(devId);
                if (FAILED(enumerator->GetDevice(wId.c_str(), &device))) {
                    device = nullptr;
                }
            }
            if (!device) {
                enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &device);
            }
            if (!device) {
                ::Sleep(100);
                continue;
            }

            {
                std::lock_guard<std::mutex> lock(configMutex);
                activeInputName = ReadDeviceFriendlyName(device);
            }

            IAudioClient* client = nullptr;
            IAudioCaptureClient* captureClient = nullptr;
            WAVEFORMATEX* mixFmt = nullptr;
            if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) || !client) {
                device->Release();
                ::Sleep(100);
                continue;
            }
            if (FAILED(client->GetMixFormat(&mixFmt)) || !mixFmt) {
                client->Release();
                device->Release();
                ::Sleep(100);
                continue;
            }

            constexpr REFERENCE_TIME kBufferDuration = 200000;  // 20ms in 100-ns units
            if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, kBufferDuration, 0, mixFmt, nullptr)) ||
                FAILED(client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&captureClient)))) {
                ::CoTaskMemFree(mixFmt);
                client->Release();
                device->Release();
                ::Sleep(100);
                continue;
            }

            const std::uint32_t srcRate = mixFmt->nSamplesPerSec;
            const std::uint16_t channels = mixFmt->nChannels;
            const bool isFloat = IsFloatFormat(mixFmt);
            const std::uint16_t bits = mixFmt->wBitsPerSample;

            client->Start();

            std::vector<float> monoSrc;
            std::vector<float> pcm16k;
            double resamplePos = 0.0;
            const double step = static_cast<double>(srcRate) / 16000.0;

            while (captureRunning.load(std::memory_order_acquire) &&
                   !deviceChangePending.load(std::memory_order_acquire)) {
                UINT32 packetLength = 0;
                if (FAILED(captureClient->GetNextPacketSize(&packetLength))) {
                    break;
                }
                if (packetLength == 0) {
                    ::Sleep(8);
                    continue;
                }
                while (packetLength > 0 && captureRunning.load(std::memory_order_acquire)) {
                    BYTE* data = nullptr;
                    UINT32 framesAvail = 0;
                    DWORD flags = 0;
                    const HRESULT hrGet = captureClient->GetBuffer(&data, &framesAvail, &flags, nullptr, nullptr);
                    if (FAILED(hrGet)) {
                        packetLength = 0;
                        break;
                    }
                    monoSrc.resize(framesAvail);
                    if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data) {
                        std::fill(monoSrc.begin(), monoSrc.end(), 0.0f);
                    } else {
                        for (UINT32 f = 0; f < framesAvail; ++f) {
                            float sum = 0.0f;
                            for (UINT16 c = 0; c < channels; ++c) {
                                const std::size_t idx = static_cast<std::size_t>(f) * channels + c;
                                if (isFloat && bits == 32) {
                                    sum += reinterpret_cast<const float*>(data)[idx];
                                } else if (bits == 16) {
                                    sum += static_cast<float>(reinterpret_cast<const std::int16_t*>(data)[idx]) / 32768.0f;
                                }
                            }
                            monoSrc[f] = sum / static_cast<float>(std::max<UINT16>(1, channels));
                        }
                    }
                    captureClient->ReleaseBuffer(framesAvail);
                    captureFrames.fetch_add(framesAvail, std::memory_order_relaxed);

                    // Resample monoSrc (srcRate) -> 16kHz
                    pcm16k.clear();
                    while (resamplePos < static_cast<double>(monoSrc.size())) {
                        const std::size_t i0 = static_cast<std::size_t>(resamplePos);
                        const std::size_t i1 = std::min(i0 + 1, monoSrc.size() - 1);
                        const float frac = static_cast<float>(resamplePos - static_cast<double>(i0));
                        float s = monoSrc[i0] * (1.0f - frac) + monoSrc[i1] * frac;

                        // 80 Hz DC/rumble high-pass filter
                        const float hp = 0.969f * (hpPrevOut + s - hpPrevIn);
                        hpPrevIn = s;
                        hpPrevOut = hp;
                        s = hp;

                        // NLMS Echo Cancellation + Echo Reference Gating
                        float refSample = 0.0f;
                        if (echoRefRing.Read(&refSample, 1) == 1 && aecEnabled.load(std::memory_order_relaxed)) {
                            aecRefHist[aecHistIdx] = refSample;
                            float echoEst = 0.0f;
                            float refPow = 1e-6f;
                            for (std::size_t k = 0; k < kAecTaps; ++k) {
                                const float r = aecRefHist[(aecHistIdx + kAecTaps - k) % kAecTaps];
                                echoEst += aecWeights[k] * r;
                                refPow += r * r;
                            }
                            const float err = s - echoEst;
                            const float mu = 0.15f / (refPow + 1e-4f);
                            for (std::size_t k = 0; k < kAecTaps; ++k) {
                                const float r = aecRefHist[(aecHistIdx + kAecTaps - k) % kAecTaps];
                                aecWeights[k] = std::clamp(aecWeights[k] + mu * err * r, -2.0f, 2.0f);
                            }
                            aecHistIdx = (aecHistIdx + 1) % kAecTaps;
                            s = err;
                        }

                        // Simple adaptive noise suppression gate
                        if (nsEnabled.load(std::memory_order_relaxed)) {
                            const float absS = std::fabs(s);
                            if (absS < noiseFloor * 2.5f) {
                                noiseFloor = 0.995f * noiseFloor + 0.005f * absS;
                                s *= 0.25f;
                            }
                        }

                        pcm16k.push_back(std::clamp(s, -1.0f, 1.0f));
                        resamplePos += step;
                    }
                    resamplePos -= static_cast<double>(monoSrc.size());
                    if (resamplePos < 0.0) resamplePos = 0.0;

                    if (!pcm16k.empty()) {
                        AudioWaveformFrame frame;
                        Compute16BarsFromSamples(pcm16k.data(), pcm16k.size(), frame.bars, frame.inputLevel);
                        frame.outputLevel = outputLevel.load(std::memory_order_relaxed);
                        frame.speechLikely = frame.inputLevel > 0.045f;
                        inputLevel.store(frame.inputLevel, std::memory_order_relaxed);
                        {
                            std::lock_guard<std::mutex> lock(configMutex);
                            latestWaveform = frame;
                        }
                        if (onWaveform) {
                            onWaveform(frame);
                        }
                        if (onCapture16k) {
                            onCapture16k(pcm16k.data(), pcm16k.size());
                        }
                    }

                    if (FAILED(captureClient->GetNextPacketSize(&packetLength))) {
                        packetLength = 0;
                        break;
                    }
                }
            }

            client->Stop();
            captureClient->Release();
            ::CoTaskMemFree(mixFmt);
            client->Release();
            device->Release();
        }

        if (enumerator) enumerator->Release();
        if (hTask) ::AvRevertMmThreadCharacteristics(hTask);
        if (SUCCEEDED(hrCom)) ::CoUninitialize();
        captureRunning.store(false, std::memory_order_release);
    }

    void RenderLoop() {
        const HRESULT hrCom = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        DWORD taskIndex = 0;
        HANDLE hTask = ::AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

        IMMDeviceEnumerator* enumerator = nullptr;
        ::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                           __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));

        while (renderRunning.load(std::memory_order_acquire) && enumerator) {
            std::string devId;
            {
                std::lock_guard<std::mutex> lock(configMutex);
                devId = outputDeviceId;
            }

            IMMDevice* device = nullptr;
            if (!devId.empty()) {
                const std::wstring wId = Utf8ToWide(devId);
                if (FAILED(enumerator->GetDevice(wId.c_str(), &device))) {
                    device = nullptr;
                }
            }
            if (!device) {
                enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
            }
            if (!device) {
                ::Sleep(100);
                continue;
            }

            {
                std::lock_guard<std::mutex> lock(configMutex);
                activeOutputName = ReadDeviceFriendlyName(device);
            }

            IAudioClient* client = nullptr;
            IAudioRenderClient* renderClient = nullptr;
            WAVEFORMATEX* mixFmt = nullptr;
            if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) || !client) {
                device->Release();
                ::Sleep(100);
                continue;
            }
            if (FAILED(client->GetMixFormat(&mixFmt)) || !mixFmt) {
                client->Release();
                device->Release();
                ::Sleep(100);
                continue;
            }

            constexpr REFERENCE_TIME kBufferDuration = 300000;  // 30ms
            if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, kBufferDuration, 0, mixFmt, nullptr)) ||
                FAILED(client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&renderClient)))) {
                ::CoTaskMemFree(mixFmt);
                client->Release();
                device->Release();
                ::Sleep(100);
                continue;
            }

            UINT32 bufferFrames = 0;
            client->GetBufferSize(&bufferFrames);
            const std::uint32_t outRate = mixFmt->nSamplesPerSec;
            const std::uint16_t channels = mixFmt->nChannels;
            const bool isFloat = IsFloatFormat(mixFmt);
            const std::uint16_t bits = mixFmt->wBitsPerSample;
            renderSampleRate.store(outRate, std::memory_order_relaxed);

            client->Start();
            std::vector<float> monoChunk;
            std::vector<float> echo16k;
            const double echoStep = static_cast<double>(outRate) / 16000.0;
            double echoPos = 0.0;

            while (renderRunning.load(std::memory_order_acquire) &&
                   !deviceChangePending.load(std::memory_order_acquire)) {
                UINT32 padding = 0;
                if (FAILED(client->GetCurrentPadding(&padding))) {
                    break;
                }
                const UINT32 availFrames = bufferFrames - padding;
                if (availFrames == 0) {
                    ::Sleep(6);
                    continue;
                }

                BYTE* dst = nullptr;
                if (FAILED(renderClient->GetBuffer(availFrames, &dst)) || !dst) {
                    break;
                }

                monoChunk.resize(availFrames);
                const std::size_t readCount = playbackRing.Read(monoChunk.data(), availFrames);
                if (readCount == 0) {
                    std::fill(monoChunk.begin(), monoChunk.end(), 0.0f);
                    outputLevel.store(0.0f, std::memory_order_relaxed);
                } else {
                    if (readCount < availFrames) {
                        std::fill(monoChunk.begin() + static_cast<std::ptrdiff_t>(readCount), monoChunk.end(), 0.0f);
                        underrunCount.fetch_add(1, std::memory_order_relaxed);
                    }
                    double sumSq = 0.0;
                    for (std::size_t i = 0; i < readCount; ++i) {
                        const double v = static_cast<double>(monoChunk[i]);
                        sumSq += v * v;
                    }
                    const float outRms = std::min(1.0f, static_cast<float>(std::sqrt(sumSq / static_cast<double>(readCount))) * 3.5f);
                    outputLevel.store(outRms, std::memory_order_relaxed);

                    // Feed downsampled 16kHz playback reference to AEC ring
                    echo16k.clear();
                    while (echoPos < static_cast<double>(readCount)) {
                        echo16k.push_back(monoChunk[static_cast<std::size_t>(echoPos)]);
                        echoPos += echoStep;
                    }
                    echoPos -= static_cast<double>(readCount);
                    if (echoPos < 0.0) echoPos = 0.0;
                    if (!echo16k.empty()) {
                        echoRefRing.Write(echo16k.data(), echo16k.size());
                    }
                }

                for (UINT32 f = 0; f < availFrames; ++f) {
                    const float s = std::clamp(monoChunk[f], -1.0f, 1.0f);
                    for (UINT16 c = 0; c < channels; ++c) {
                        const std::size_t idx = static_cast<std::size_t>(f) * channels + c;
                        if (isFloat && bits == 32) {
                            reinterpret_cast<float*>(dst)[idx] = s;
                        } else if (bits == 16) {
                            reinterpret_cast<std::int16_t*>(dst)[idx] = static_cast<std::int16_t>(s * 32767.0f);
                        }
                    }
                }
                renderClient->ReleaseBuffer(availFrames, 0);
                renderFrames.fetch_add(availFrames, std::memory_order_relaxed);
                ::Sleep(5);
            }

            client->Stop();
            renderClient->Release();
            ::CoTaskMemFree(mixFmt);
            client->Release();
            device->Release();
        }

        if (enumerator) enumerator->Release();
        if (hTask) ::AvRevertMmThreadCharacteristics(hTask);
        if (SUCCEEDED(hrCom)) ::CoUninitialize();
        renderRunning.store(false, std::memory_order_release);
    }
};

WasapiAudioEngine::WasapiAudioEngine() : m_impl(std::make_unique<Impl>()) {
    m_impl->RegisterNotifications(this);
}

WasapiAudioEngine::~WasapiAudioEngine() {
    StopCapture();
    StopPlayback();
    m_impl->UnregisterNotifications();
}

std::vector<AudioDeviceInfo> WasapiAudioEngine::EnumerateDevices(bool capture) {
    std::vector<AudioDeviceInfo> out;
    const HRESULT hrCom = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* enumerator = nullptr;
    if (SUCCEEDED(::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) && enumerator) {
        const EDataFlow flow = capture ? eCapture : eRender;
        std::string defaultId;
        IMMDevice* defDev = nullptr;
        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(flow, capture ? eCommunications : eConsole, &defDev)) && defDev) {
            LPWSTR wDefId = nullptr;
            if (SUCCEEDED(defDev->GetId(&wDefId)) && wDefId) {
                defaultId = WideToUtf8(wDefId);
                ::CoTaskMemFree(wDefId);
            }
            defDev->Release();
        }

        IMMDeviceCollection* col = nullptr;
        if (SUCCEEDED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &col)) && col) {
            UINT count = 0;
            col->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                IMMDevice* dev = nullptr;
                if (SUCCEEDED(col->Item(i, &dev)) && dev) {
                    LPWSTR wId = nullptr;
                    std::string id;
                    if (SUCCEEDED(dev->GetId(&wId)) && wId) {
                        id = WideToUtf8(wId);
                        ::CoTaskMemFree(wId);
                    }
                    AudioDeviceInfo info;
                    info.id = id;
                    info.name = ReadDeviceFriendlyName(dev);
                    info.isDefault = (!defaultId.empty() && id == defaultId);
                    info.isCapture = capture;
                    out.push_back(std::move(info));
                    dev->Release();
                }
            }
            col->Release();
        }
        enumerator->Release();
    }
    if (SUCCEEDED(hrCom)) ::CoUninitialize();
    return out;
}

bool WasapiAudioEngine::StartCapture(
    const std::string& deviceId,
    std::function<void(const float* pcm16k, std::size_t count)> onCapture16k,
    std::function<void(const AudioWaveformFrame& frame)> onWaveform) {
    if (m_impl->captureRunning.load(std::memory_order_acquire)) {
        return true;
    }
    if (m_impl->captureThread.joinable()) {
        m_impl->captureThread.join();
    }
    {
        std::lock_guard<std::mutex> lock(m_impl->configMutex);
        if (!deviceId.empty()) {
            m_impl->inputDeviceId = deviceId;
        }
        m_impl->onCapture16k = std::move(onCapture16k);
        m_impl->onWaveform = std::move(onWaveform);
    }
    m_impl->captureRunning.store(true, std::memory_order_release);
    m_impl->captureThread = std::thread([this]() { m_impl->CaptureLoop(); });
    return true;
}

void WasapiAudioEngine::StopCapture() {
    m_impl->captureRunning.store(false, std::memory_order_release);
    if (m_impl->captureThread.joinable()) {
        m_impl->captureThread.join();
    }
    m_impl->inputLevel.store(0.0f, std::memory_order_relaxed);
}

bool WasapiAudioEngine::IsCapturing() const {
    return m_impl->captureRunning.load(std::memory_order_acquire);
}

bool WasapiAudioEngine::StartPlayback(const std::string& deviceId) {
    if (m_impl->renderRunning.load(std::memory_order_acquire)) {
        return true;
    }
    if (m_impl->renderThread.joinable()) {
        m_impl->renderThread.join();
    }
    {
        std::lock_guard<std::mutex> lock(m_impl->configMutex);
        if (!deviceId.empty()) {
            m_impl->outputDeviceId = deviceId;
        }
    }
    m_impl->renderRunning.store(true, std::memory_order_release);
    m_impl->renderThread = std::thread([this]() { m_impl->RenderLoop(); });
    return true;
}

void WasapiAudioEngine::StopPlayback() {
    m_impl->renderRunning.store(false, std::memory_order_release);
    if (m_impl->renderThread.joinable()) {
        m_impl->renderThread.join();
    }
    m_impl->outputLevel.store(0.0f, std::memory_order_relaxed);
}

bool WasapiAudioEngine::IsPlaybackActive() const {
    return m_impl->renderRunning.load(std::memory_order_acquire);
}

std::size_t WasapiAudioEngine::EnqueuePlaybackPcm(
    const float* monoPcm,
    std::size_t sampleCount,
    std::uint32_t sampleRate,
    float volume) {
    if (!monoPcm || sampleCount == 0 || sampleRate == 0) {
        return 0;
    }
    if (!IsPlaybackActive()) {
        StartPlayback();
    }
    const std::uint32_t outRate = m_impl->renderSampleRate.load(std::memory_order_relaxed);
    const float clampedVol = std::clamp(volume, 0.0f, 1.5f);
    if (sampleRate == outRate) {
        std::vector<float> scaled(sampleCount);
        for (std::size_t i = 0; i < sampleCount; ++i) {
            scaled[i] = std::clamp(monoPcm[i] * clampedVol, -1.0f, 1.0f);
        }
        return m_impl->playbackRing.Write(scaled.data(), scaled.size());
    }

    const double ratio = static_cast<double>(outRate) / static_cast<double>(sampleRate);
    const std::size_t outCount = static_cast<std::size_t>(std::ceil(static_cast<double>(sampleCount) * ratio));
    std::vector<float> resampled(outCount);
    for (std::size_t i = 0; i < outCount; ++i) {
        const double srcPos = static_cast<double>(i) / ratio;
        const std::size_t i0 = std::min(static_cast<std::size_t>(srcPos), sampleCount - 1);
        const std::size_t i1 = std::min(i0 + 1, sampleCount - 1);
        const float frac = static_cast<float>(srcPos - static_cast<double>(i0));
        const float s = monoPcm[i0] * (1.0f - frac) + monoPcm[i1] * frac;
        resampled[i] = std::clamp(s * clampedVol, -1.0f, 1.0f);
    }
    return m_impl->playbackRing.Write(resampled.data(), resampled.size());
}

void WasapiAudioEngine::FlushPlayback() {
    m_impl->playbackRing.Clear();
    m_impl->echoRefRing.Clear();
    m_impl->outputLevel.store(0.0f, std::memory_order_relaxed);
}

std::size_t WasapiAudioEngine::QueuedPlaybackSamples() const {
    return m_impl->playbackRing.AvailableRead();
}

AudioWaveformFrame WasapiAudioEngine::LatestWaveform() const {
    std::lock_guard<std::mutex> lock(m_impl->configMutex);
    return m_impl->latestWaveform;
}

AudioEngineMetrics WasapiAudioEngine::Metrics() const {
    AudioEngineMetrics m;
    m.captureFrames = m_impl->captureFrames.load(std::memory_order_relaxed);
    m.renderFrames = m_impl->renderFrames.load(std::memory_order_relaxed);
    m.underrunCount = m_impl->underrunCount.load(std::memory_order_relaxed);
    m.overrunCount = m_impl->overrunCount.load(std::memory_order_relaxed);
    m.captureSampleRate = 16000;
    m.renderSampleRate = m_impl->renderSampleRate.load(std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(m_impl->configMutex);
    m.activeInputDevice = m_impl->activeInputName;
    m.activeOutputDevice = m_impl->activeOutputName;
    return m;
}

void WasapiAudioEngine::SetInputDevice(const std::string& deviceId) {
    {
        std::lock_guard<std::mutex> lock(m_impl->configMutex);
        m_impl->inputDeviceId = deviceId;
    }
    m_impl->deviceChangePending.store(true, std::memory_order_release);
}

void WasapiAudioEngine::SetOutputDevice(const std::string& deviceId) {
    {
        std::lock_guard<std::mutex> lock(m_impl->configMutex);
        m_impl->outputDeviceId = deviceId;
    }
    m_impl->deviceChangePending.store(true, std::memory_order_release);
}

void WasapiAudioEngine::SetAecEnabled(bool enabled) {
    m_impl->aecEnabled.store(enabled, std::memory_order_relaxed);
}

void WasapiAudioEngine::SetNoiseSuppressionEnabled(bool enabled) {
    m_impl->nsEnabled.store(enabled, std::memory_order_relaxed);
}

void WasapiAudioEngine::NotifyDeviceChange() {
    m_impl->deviceChangePending.store(true, std::memory_order_release);
}

}  // namespace klyro::core
