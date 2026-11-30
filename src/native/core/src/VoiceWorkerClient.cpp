#include "klyro/core/VoiceWorkerClient.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <wincrypt.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <map>
#include <sstream>
#include <thread>

#pragma comment(lib, "crypt32.lib")

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int len = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int len = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<std::size_t>(len), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::string Base64Encode(const void* data, std::size_t bytes) {
    if (!data || bytes == 0) return {};
    DWORD outLen = 0;
    if (!::CryptBinaryToStringA(reinterpret_cast<const BYTE*>(data), static_cast<DWORD>(bytes),
                                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &outLen)) {
        return {};
    }
    std::string out(outLen, '\0');
    if (!::CryptBinaryToStringA(reinterpret_cast<const BYTE*>(data), static_cast<DWORD>(bytes),
                                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &outLen)) {
        return {};
    }
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::vector<float> Base64DecodeFloats(std::string_view b64) {
    if (b64.empty()) return {};
    DWORD binLen = 0;
    if (!::CryptStringToBinaryA(b64.data(), static_cast<DWORD>(b64.size()),
                                CRYPT_STRING_BASE64, nullptr, &binLen, nullptr, nullptr) || binLen == 0) {
        return {};
    }
    std::vector<BYTE> buf(binLen);
    if (!::CryptStringToBinaryA(b64.data(), static_cast<DWORD>(b64.size()),
                                CRYPT_STRING_BASE64, buf.data(), &binLen, nullptr, nullptr)) {
        return {};
    }
    const std::size_t floatCount = binLen / sizeof(float);
    std::vector<float> floats(floatCount);
    if (floatCount > 0) {
        std::memcpy(floats.data(), buf.data(), floatCount * sizeof(float));
    }
    return floats;
}

std::string SafeString(const JsonObject& obj, const wchar_t* key, std::string def = {}) {
    if (!obj.HasKey(key)) return def;
    const auto val = obj.GetNamedValue(key);
    if (val.ValueType() == JsonValueType::String) {
        return winrt::to_string(val.GetString());
    }
    return def;
}

bool SafeBool(const JsonObject& obj, const wchar_t* key, bool def = false) {
    if (!obj.HasKey(key)) return def;
    const auto val = obj.GetNamedValue(key);
    if (val.ValueType() == JsonValueType::Boolean) {
        return val.GetBoolean();
    }
    return def;
}

double SafeNumber(const JsonObject& obj, const wchar_t* key, double def = 0.0) {
    if (!obj.HasKey(key)) return def;
    const auto val = obj.GetNamedValue(key);
    if (val.ValueType() == JsonValueType::Number) {
        return val.GetNumber();
    }
    return def;
}

}  // namespace

struct VoiceWorkerClient::Impl {
    HANDLE processHandle{nullptr};
    HANDLE jobHandle{nullptr};
    HANDLE stdinWrite{nullptr};
    HANDLE stdoutRead{nullptr};
    std::thread readerThread;

    std::atomic<bool> running{false};
    std::atomic<std::uint64_t> nextReqId{1};
    std::atomic<bool> ttsCancelFlag{false};

    mutable std::mutex writeMutex;
    mutable std::mutex stateMutex;
    std::condition_variable cv;

    VoiceHardwareCapabilities hw{};
    std::map<std::string, JsonObject> responses;

    // Active streaming TTS callback state
    std::string activeTtsReqId;
    std::function<void(const float*, std::size_t, std::uint32_t)> ttsChunkCallback;
    std::optional<WorkerTtsDoneInfo> ttsDoneInfo;

    // Active download progress callback
    std::string activeDownloadReqId;
    std::function<void(const VoiceModelProgress&)> progressCallback;

    std::string NextId(std::string_view prefix) {
        return std::string(prefix) + "_" + std::to_string(nextReqId.fetch_add(1, std::memory_order_relaxed));
    }

    bool SendCommand(const std::string& cmd, const std::string& reqId, const JsonObject& payload) {
        if (!running.load(std::memory_order_acquire) || !stdinWrite) {
            return false;
        }
        JsonObject msg;
        msg.Insert(L"cmd", JsonValue::CreateStringValue(winrt::to_hstring(cmd)));
        msg.Insert(L"requestId", JsonValue::CreateStringValue(winrt::to_hstring(reqId)));
        msg.Insert(L"payload", payload);
        std::string line = winrt::to_string(msg.Stringify()) + "\n";

        std::lock_guard<std::mutex> lock(writeMutex);
        DWORD written = 0;
        const BOOL ok = ::WriteFile(stdinWrite, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        return ok && written == line.size();
    }

    void ReaderLoop() {
        std::string buffer;
        char chunk[8192];
        while (running.load(std::memory_order_acquire) && stdoutRead) {
            DWORD bytesRead = 0;
            const BOOL ok = ::ReadFile(stdoutRead, chunk, sizeof(chunk), &bytesRead, nullptr);
            if (!ok || bytesRead == 0) {
                break;
            }
            buffer.append(chunk, bytesRead);
            std::size_t nl = std::string::npos;
            while ((nl = buffer.find('\n')) != std::string::npos) {
                std::string line = buffer.substr(0, nl);
                buffer.erase(0, nl + 1);
                while (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;

                JsonObject obj{nullptr};
                if (!JsonObject::TryParse(winrt::to_hstring(line), obj)) {
                    continue;
                }
                const std::string type = SafeString(obj, L"type");
                const std::string reqId = SafeString(obj, L"requestId");

                if (type == "worker_ready") {
                    if (obj.HasKey(L"hardware")) {
                        const auto hObj = obj.GetNamedObject(L"hardware");
                        std::lock_guard<std::mutex> lock(stateMutex);
                        hw.workerRunning = true;
                        hw.cudaAvailable = SafeBool(hObj, L"cudaAvailable");
                        hw.gpuName = SafeString(hObj, L"gpuName");
                        hw.vramTotalMb = static_cast<std::uint32_t>(SafeNumber(hObj, L"vramTotalMb"));
                        hw.vramFreeMb = static_cast<std::uint32_t>(SafeNumber(hObj, L"vramFreeMb"));
                        hw.cpuThreads = static_cast<std::uint32_t>(SafeNumber(hObj, L"cpuThreads", 4));
                    }
                    cv.notify_all();
                } else if (type == "tts_chunk") {
                    std::function<void(const float*, std::size_t, std::uint32_t)> cb;
                    {
                        std::lock_guard<std::mutex> lock(stateMutex);
                        if (reqId == activeTtsReqId && !ttsCancelFlag.load(std::memory_order_acquire)) {
                            cb = ttsChunkCallback;
                        }
                    }
                    if (cb) {
                        const std::uint32_t sr = static_cast<std::uint32_t>(SafeNumber(obj, L"sampleRate", 24000));
                        const std::string b64 = SafeString(obj, L"pcmB64");
                        const auto floats = Base64DecodeFloats(b64);
                        if (!floats.empty()) {
                            cb(floats.data(), floats.size(), sr);
                        }
                    }
                } else if (type == "tts_done") {
                    WorkerTtsDoneInfo info;
                    info.ok = SafeBool(obj, L"ok");
                    info.cancelled = SafeBool(obj, L"cancelled");
                    info.firstAudioMs = static_cast<std::uint32_t>(SafeNumber(obj, L"firstAudioMs"));
                    info.rtf = SafeNumber(obj, L"rtf");
                    info.error = SafeString(obj, L"error");
                    {
                        std::lock_guard<std::mutex> lock(stateMutex);
                        if (reqId == activeTtsReqId) {
                            ttsDoneInfo = std::move(info);
                        }
                    }
                    cv.notify_all();
                } else if (type == "model_progress") {
                    std::function<void(const VoiceModelProgress&)> cb;
                    {
                        std::lock_guard<std::mutex> lock(stateMutex);
                        if (reqId == activeDownloadReqId) {
                            cb = progressCallback;
                        }
                    }
                    if (cb) {
                        VoiceModelProgress prog;
                        prog.modelId = SafeString(obj, L"modelId");
                        prog.percent = static_cast<int>(SafeNumber(obj, L"percent"));
                        prog.stage = SafeString(obj, L"stage");
                        cb(prog);
                    }
                } else if (!reqId.empty()) {
                    {
                        std::lock_guard<std::mutex> lock(stateMutex);
                        responses.emplace(reqId, obj);
                    }
                    cv.notify_all();
                }
            }
        }
        running.store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            hw.workerRunning = false;
        }
        cv.notify_all();
    }

    std::optional<JsonObject> WaitResponse(const std::string& reqId, std::uint32_t timeoutMs) {
        std::unique_lock<std::mutex> lock(stateMutex);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (running.load(std::memory_order_acquire)) {
            auto it = responses.find(reqId);
            if (it != responses.end()) {
                JsonObject obj = it->second;
                responses.erase(it);
                return obj;
            }
            if (cv.wait_until(lock, deadline) == std::cv_status::timeout) {
                break;
            }
        }
        return std::nullopt;
    }
};

VoiceWorkerClient::VoiceWorkerClient() : m_impl(std::make_unique<Impl>()) {}

VoiceWorkerClient::~VoiceWorkerClient() {
    Stop();
}

std::string VoiceWorkerClient::FindPythonExecutable() {
    wchar_t localApp[MAX_PATH]{};
    if (::GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH) > 0) {
        const std::filesystem::path venvPy =
            std::filesystem::path(localApp) / L"Klyro" / L"voice" / L"venv" / L"Scripts" / L"python.exe";
        if (std::filesystem::exists(venvPy)) {
            return WideToUtf8(venvPy.wstring());
        }
        for (const wchar_t* ver : {L"Python312", L"Python311", L"Python313"}) {
            const std::filesystem::path sysPy =
                std::filesystem::path(localApp) / L"Programs" / L"Python" / ver / L"python.exe";
            if (std::filesystem::exists(sysPy)) {
                return WideToUtf8(sysPy.wstring());
            }
        }
    }
    return "python.exe";
}

std::string VoiceWorkerClient::FindWorkerScriptPath() {
    wchar_t exePath[MAX_PATH]{};
    ::GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::filesystem::path cur = std::filesystem::path(exePath).parent_path();
    for (int i = 0; i < 6 && !cur.empty(); ++i) {
        const auto candidate1 = cur / L"voice_worker" / L"klyro_voice_worker.py";
        if (std::filesystem::exists(candidate1)) {
            return WideToUtf8(candidate1.wstring());
        }
        const auto candidate2 = cur / L"src" / L"voice_worker" / L"klyro_voice_worker.py";
        if (std::filesystem::exists(candidate2)) {
            return WideToUtf8(candidate2.wstring());
        }
        cur = cur.parent_path();
    }
    const auto cwdCandidate = std::filesystem::current_path() / L"src" / L"voice_worker" / L"klyro_voice_worker.py";
    if (std::filesystem::exists(cwdCandidate)) {
        return WideToUtf8(cwdCandidate.wstring());
    }
    return {};
}

bool VoiceWorkerClient::EnsureStarted() {
    if (m_impl->running.load(std::memory_order_acquire)) {
        return true;
    }
    Stop();

    const std::string py = FindPythonExecutable();
    const std::string script = FindWorkerScriptPath();
    if (py.empty() || script.empty()) {
        return false;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE stdinRead = nullptr, stdinWrite = nullptr;
    HANDLE stdoutRead = nullptr, stdoutWrite = nullptr;
    if (!::CreatePipe(&stdinRead, &stdinWrite, &sa, 0) ||
        !::CreatePipe(&stdoutRead, &stdoutWrite, &sa, 0)) {
        if (stdinRead) ::CloseHandle(stdinRead);
        if (stdinWrite) ::CloseHandle(stdinWrite);
        if (stdoutRead) ::CloseHandle(stdoutRead);
        if (stdoutWrite) ::CloseHandle(stdoutWrite);
        return false;
    }
    ::SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(stdoutRead, HANDLE_FLAG_INHERIT, 0);

    HANDLE hJob = ::CreateJobObjectW(nullptr, nullptr);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        ::SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    std::wstring cmdLine = L"\"" + Utf8ToWide(py) + L"\" -u \"" + Utf8ToWide(script) + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = stdinRead;
    si.hStdOutput = stdoutWrite;
    si.hStdError = stdoutWrite;

    PROCESS_INFORMATION pi{};
    const BOOL ok = ::CreateProcessW(
        nullptr,
        cmdLine.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);

    ::CloseHandle(stdinRead);
    ::CloseHandle(stdoutWrite);

    if (!ok) {
        ::CloseHandle(stdinWrite);
        ::CloseHandle(stdoutRead);
        if (hJob) ::CloseHandle(hJob);
        return false;
    }

    if (hJob) {
        ::AssignProcessToJobObject(hJob, pi.hProcess);
    }
    ::CloseHandle(pi.hThread);

    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        m_impl->hw.pythonPath = py;
    }
    m_impl->processHandle = pi.hProcess;
    m_impl->jobHandle = hJob;
    m_impl->stdinWrite = stdinWrite;
    m_impl->stdoutRead = stdoutRead;
    m_impl->running.store(true, std::memory_order_release);
    m_impl->readerThread = std::thread([this]() { m_impl->ReaderLoop(); });

    // Wait briefly for worker_ready
    std::unique_lock<std::mutex> lock(m_impl->stateMutex);
    m_impl->cv.wait_for(lock, std::chrono::milliseconds(5000), [this]() {
        return m_impl->hw.workerRunning || !m_impl->running.load(std::memory_order_acquire);
    });
    return m_impl->running.load(std::memory_order_acquire);
}

void VoiceWorkerClient::Stop() {
    if (m_impl->running.load(std::memory_order_acquire)) {
        JsonObject empty;
        m_impl->SendCommand("shutdown", "shutdown", empty);
    }
    m_impl->running.store(false, std::memory_order_release);
    if (m_impl->stdinWrite) {
        ::CloseHandle(m_impl->stdinWrite);
        m_impl->stdinWrite = nullptr;
    }
    if (m_impl->stdoutRead) {
        ::CloseHandle(m_impl->stdoutRead);
        m_impl->stdoutRead = nullptr;
    }
    if (m_impl->processHandle) {
        if (::WaitForSingleObject(m_impl->processHandle, 1000) == WAIT_TIMEOUT) {
            ::TerminateProcess(m_impl->processHandle, 0);
        }
        ::CloseHandle(m_impl->processHandle);
        m_impl->processHandle = nullptr;
    }
    if (m_impl->jobHandle) {
        ::CloseHandle(m_impl->jobHandle);
        m_impl->jobHandle = nullptr;
    }
    if (m_impl->readerThread.joinable()) {
        m_impl->readerThread.join();
    }
}

bool VoiceWorkerClient::IsRunning() const {
    return m_impl->running.load(std::memory_order_acquire);
}

VoiceHardwareCapabilities VoiceWorkerClient::Capabilities() const {
    std::lock_guard<std::mutex> lock(m_impl->stateMutex);
    return m_impl->hw;
}

bool VoiceWorkerClient::RefreshModels(std::vector<VoiceModelInfo>& outModels, VoiceHardwareCapabilities& outHw) {
    if (!EnsureStarted()) return false;
    const std::string reqId = m_impl->NextId("ml");
    JsonObject empty;
    if (!m_impl->SendCommand("model.list", reqId, empty)) return false;
    const auto resp = m_impl->WaitResponse(reqId, 10000);
    if (!resp.has_value() || !SafeBool(*resp, L"ok")) return false;

    if (resp->HasKey(L"hardware")) {
        const auto hObj = resp->GetNamedObject(L"hardware");
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        m_impl->hw.workerRunning = true;
        m_impl->hw.cudaAvailable = SafeBool(hObj, L"cudaAvailable");
        m_impl->hw.gpuName = SafeString(hObj, L"gpuName");
        m_impl->hw.vramTotalMb = static_cast<std::uint32_t>(SafeNumber(hObj, L"vramTotalMb"));
        m_impl->hw.vramFreeMb = static_cast<std::uint32_t>(SafeNumber(hObj, L"vramFreeMb"));
        m_impl->hw.cpuThreads = static_cast<std::uint32_t>(SafeNumber(hObj, L"cpuThreads", 4));
        outHw = m_impl->hw;
    }

    outModels.clear();
    if (resp->HasKey(L"models")) {
        const JsonArray arr = resp->GetNamedArray(L"models");
        for (std::uint32_t i = 0; i < arr.Size(); ++i) {
            const JsonObject mo = arr.GetObjectAt(i);
            VoiceModelInfo info;
            info.id = SafeString(mo, L"id");
            info.name = SafeString(mo, L"name");
            info.kind = SafeString(mo, L"kind");
            info.license = SafeString(mo, L"license");
            info.sizeMb = static_cast<std::uint32_t>(SafeNumber(mo, L"sizeMb"));
            info.installed = SafeBool(mo, L"installed");
            info.packageAvailable = SafeBool(mo, L"packageAvailable");
            info.supportsSpeed = SafeBool(mo, L"supportsSpeed");
            info.supportsExpressiveness = SafeBool(mo, L"supportsExpressiveness");
            if (mo.HasKey(L"languages")) {
                const JsonArray langs = mo.GetNamedArray(L"languages");
                for (std::uint32_t j = 0; j < langs.Size(); ++j) {
                    info.languages.push_back(winrt::to_string(langs.GetStringAt(j)));
                }
            }
            if (mo.HasKey(L"voices")) {
                const JsonArray voices = mo.GetNamedArray(L"voices");
                for (std::uint32_t j = 0; j < voices.Size(); ++j) {
                    const JsonObject vo = voices.GetObjectAt(j);
                    VoiceIdentityInfo vi;
                    vi.id = SafeString(vo, L"id");
                    vi.name = SafeString(vo, L"name");
                    vi.lang = SafeString(vo, L"lang");
                    vi.gender = SafeString(vo, L"gender");
                    info.voices.push_back(std::move(vi));
                }
            }
            outModels.push_back(std::move(info));
        }
    }
    return true;
}

bool VoiceWorkerClient::DownloadModel(
    const std::string& modelId,
    std::function<void(const VoiceModelProgress&)> onProgress,
    std::string& outError) {
    if (!EnsureStarted()) {
        outError = "Python voice worker unavailable.";
        return false;
    }
    const std::string reqId = m_impl->NextId("dl");
    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        m_impl->activeDownloadReqId = reqId;
        m_impl->progressCallback = std::move(onProgress);
    }
    JsonObject payload;
    payload.Insert(L"modelId", JsonValue::CreateStringValue(winrt::to_hstring(modelId)));
    if (!m_impl->SendCommand("model.download", reqId, payload)) {
        outError = "Failed to send model.download command.";
        return false;
    }
    const auto resp = m_impl->WaitResponse(reqId, 300000);
    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        m_impl->activeDownloadReqId.clear();
        m_impl->progressCallback = nullptr;
    }
    if (!resp.has_value()) {
        outError = "Model download timed out.";
        return false;
    }
    if (!SafeBool(*resp, L"ok")) {
        outError = SafeString(*resp, L"error", "Model download failed.");
        return false;
    }
    return true;
}

bool VoiceWorkerClient::DeleteModel(const std::string& modelId) {
    if (!EnsureStarted()) return false;
    const std::string reqId = m_impl->NextId("rm");
    JsonObject payload;
    payload.Insert(L"modelId", JsonValue::CreateStringValue(winrt::to_hstring(modelId)));
    if (!m_impl->SendCommand("model.delete", reqId, payload)) return false;
    const auto resp = m_impl->WaitResponse(reqId, 10000);
    return resp.has_value() && SafeBool(*resp, L"ok");
}

bool VoiceWorkerClient::Warmup(const std::string& ttsModel, const std::string& asrModel) {
    if (!EnsureStarted()) return false;
    const std::string reqId = m_impl->NextId("wu");
    JsonObject payload;
    payload.Insert(L"ttsModel", JsonValue::CreateStringValue(winrt::to_hstring(ttsModel)));
    payload.Insert(L"asrModel", JsonValue::CreateStringValue(winrt::to_hstring(asrModel)));
    if (!m_impl->SendCommand("model.warmup", reqId, payload)) return false;
    const auto resp = m_impl->WaitResponse(reqId, 60000);
    return resp.has_value() && SafeBool(*resp, L"ok");
}

float VoiceWorkerClient::ProcessVadChunk(const float* pcm16k, std::size_t count) {
    if (!pcm16k || count < 512 || !IsRunning()) return -1.0f;
    const std::string reqId = m_impl->NextId("vad");
    JsonObject payload;
    payload.Insert(L"pcmB64", JsonValue::CreateStringValue(winrt::to_hstring(Base64Encode(pcm16k, count * sizeof(float)))));
    if (!m_impl->SendCommand("vad.process", reqId, payload)) return -1.0f;
    const auto resp = m_impl->WaitResponse(reqId, 500);
    if (!resp.has_value() || !SafeBool(*resp, L"ok")) return -1.0f;
    return static_cast<float>(SafeNumber(*resp, L"speechProb", -1.0));
}

WorkerAsrResult VoiceWorkerClient::Transcribe(
    const float* pcm16k,
    std::size_t count,
    const std::string& language,
    const std::string& modelSize) {
    WorkerAsrResult res;
    if (!pcm16k || count == 0) {
        res.error = "Empty audio buffer.";
        return res;
    }
    if (!EnsureStarted()) {
        res.error = "Python voice worker unavailable.";
        return res;
    }
    const std::string reqId = m_impl->NextId("asr");
    JsonObject payload;
    payload.Insert(L"pcmB64", JsonValue::CreateStringValue(winrt::to_hstring(Base64Encode(pcm16k, count * sizeof(float)))));
    payload.Insert(L"language", JsonValue::CreateStringValue(winrt::to_hstring(language)));
    payload.Insert(L"modelSize", JsonValue::CreateStringValue(winrt::to_hstring(modelSize)));
    if (!m_impl->SendCommand("asr.transcribe", reqId, payload)) {
        res.error = "Failed to send asr.transcribe.";
        return res;
    }
    const auto resp = m_impl->WaitResponse(reqId, 30000);
    if (!resp.has_value()) {
        res.error = "ASR transcription timed out.";
        return res;
    }
    res.ok = SafeBool(*resp, L"ok");
    res.text = SafeString(*resp, L"text");
    res.language = SafeString(*resp, L"language");
    res.languageProbability = SafeNumber(*resp, L"languageProbability");
    res.latencyMs = static_cast<std::uint32_t>(SafeNumber(*resp, L"latencyMs"));
    res.error = SafeString(*resp, L"error");
    return res;
}

WorkerTtsDoneInfo VoiceWorkerClient::SynthesizeStreaming(
    const std::string& text,
    const std::string& modelId,
    const std::string& voiceId,
    float speed,
    float expressiveness,
    const std::string& language,
    std::function<void(const float* pcm, std::size_t count, std::uint32_t sampleRate)> onChunk) {
    WorkerTtsDoneInfo done;
    if (!EnsureStarted()) {
        done.error = "Python voice worker unavailable.";
        return done;
    }
    const std::string reqId = m_impl->NextId("tts");
    m_impl->ttsCancelFlag.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        m_impl->activeTtsReqId = reqId;
        m_impl->ttsChunkCallback = std::move(onChunk);
        m_impl->ttsDoneInfo.reset();
    }

    JsonObject payload;
    payload.Insert(L"text", JsonValue::CreateStringValue(winrt::to_hstring(text)));
    payload.Insert(L"model", JsonValue::CreateStringValue(winrt::to_hstring(modelId)));
    payload.Insert(L"voiceId", JsonValue::CreateStringValue(winrt::to_hstring(voiceId)));
    payload.Insert(L"speed", JsonValue::CreateNumberValue(static_cast<double>(speed)));
    payload.Insert(L"expressiveness", JsonValue::CreateNumberValue(static_cast<double>(expressiveness)));
    payload.Insert(L"language", JsonValue::CreateStringValue(winrt::to_hstring(language)));

    if (!m_impl->SendCommand("tts.speak", reqId, payload)) {
        done.error = "Failed to send tts.speak.";
        return done;
    }

    std::unique_lock<std::mutex> lock(m_impl->stateMutex);
    m_impl->cv.wait_for(lock, std::chrono::milliseconds(45000), [this]() {
        return m_impl->ttsDoneInfo.has_value() || !m_impl->running.load(std::memory_order_acquire);
    });
    if (m_impl->ttsDoneInfo.has_value()) {
        done = *m_impl->ttsDoneInfo;
    } else {
        done.error = "TTS synthesis timed out.";
    }
    m_impl->activeTtsReqId.clear();
    m_impl->ttsChunkCallback = nullptr;
    return done;
}

void VoiceWorkerClient::CancelActiveSynthesis() {
    m_impl->ttsCancelFlag.store(true, std::memory_order_release);
    if (IsRunning()) {
        JsonObject empty;
        m_impl->SendCommand("tts.cancel", "cancel", empty);
    }
}

}  // namespace klyro::core
