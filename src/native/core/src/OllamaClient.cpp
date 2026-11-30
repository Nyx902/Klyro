#include "klyro/core/OllamaClient.h"
#include "klyro/core/HardwareProbe.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <winhttp.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

struct ScopedWinHttpHandle {
    HINTERNET handle{nullptr};
    ScopedWinHttpHandle() = default;
    explicit ScopedWinHttpHandle(HINTERNET h) noexcept : handle(h) {}
    ~ScopedWinHttpHandle() { Reset(); }
    ScopedWinHttpHandle(const ScopedWinHttpHandle&) = delete;
    ScopedWinHttpHandle& operator=(const ScopedWinHttpHandle&) = delete;
    void Reset() noexcept {
        if (handle != nullptr) {
            ::WinHttpCloseHandle(handle);
            handle = nullptr;
        }
    }
    explicit operator bool() const noexcept { return handle != nullptr; }
};

std::string SafeGetString(const JsonObject& obj, std::wstring_view key) {
    if (!obj.HasKey(key)) return {};
    IJsonValue v = obj.Lookup(key);
    if (v.ValueType() != JsonValueType::String) return {};
    return winrt::to_string(v.GetString());
}

std::uint64_t SafeGetUint64(const JsonObject& obj, std::wstring_view key) {
    if (!obj.HasKey(key)) return 0;
    IJsonValue v = obj.Lookup(key);
    if (v.ValueType() != JsonValueType::Number) return 0;
    const double n = v.GetNumber();
    if (!std::isfinite(n) || n < 0.0) return 0;
    return static_cast<std::uint64_t>(n);
}

std::string FormatWin32Error(DWORD code) {
    return "WinHTTP error " + std::to_string(static_cast<unsigned long>(code));
}

}  // namespace

bool IsAllowedLocalModelHost(std::string_view host) noexcept {
    return host == "127.0.0.1" || host == "localhost" || host == "::1";
}

bool IsCloudOllamaModelTag(std::string_view modelName) noexcept {
    std::string lower(modelName);
    for (char& ch : lower) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return lower.ends_with(":cloud") || lower.ends_with("-cloud") ||
           lower.find(":cloud:") != std::string::npos;
}

std::uint32_t RecommendOllamaNumCtx(const HardwareProfile& hw, std::uint32_t modelContextLength) noexcept {
    // Adapted from OpenTARS (MIT): avoid Ollama's tiny 4096 default context cutoff on modern hardware.
    std::uint32_t target = 4096;
    if ((hw.hasDiscreteGpu && hw.dedicatedVramMb >= 16384) || hw.totalRamMb >= 32768) {
        target = 16384;
    } else if ((hw.hasDiscreteGpu && hw.dedicatedVramMb >= 8192) || hw.totalRamMb >= 16384) {
        target = 8192;
    }
    if (modelContextLength > 0 && modelContextLength < target) {
        target = modelContextLength;
    }
    return std::max<std::uint32_t>(2048, target);
}

bool ParseOllamaShowJson(std::string_view jsonUtf8, InstalledModelInfo& inOutModel) {
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(jsonUtf8), root)) {
        return false;
    }

    bool anyField = false;
    if (root.HasKey(L"capabilities") && root.Lookup(L"capabilities").ValueType() == JsonValueType::Array) {
        inOutModel.capabilities.clear();
        inOutModel.supportsVision = false;
        inOutModel.supportsTools = false;
        inOutModel.supportsThinking = false;
        const JsonArray arr = root.GetNamedArray(L"capabilities");
        for (uint32_t i = 0; i < arr.Size(); ++i) {
            if (arr.GetAt(i).ValueType() == JsonValueType::String) {
                const std::string cap = winrt::to_string(arr.GetAt(i).GetString());
                inOutModel.capabilities.push_back(cap);
                if (cap == "vision") inOutModel.supportsVision = true;
                if (cap == "tools") inOutModel.supportsTools = true;
                if (cap == "thinking") inOutModel.supportsThinking = true;
            }
        }
        anyField = true;
    }

    if (root.HasKey(L"details") && root.Lookup(L"details").ValueType() == JsonValueType::Object) {
        const JsonObject details = root.GetNamedObject(L"details");
        if (const std::string fam = SafeGetString(details, L"family"); !fam.empty()) {
            inOutModel.family = fam;
            anyField = true;
        }
        if (const std::string ps = SafeGetString(details, L"parameter_size"); !ps.empty()) {
            inOutModel.parameterSize = ps;
            anyField = true;
        }
        if (const std::string ql = SafeGetString(details, L"quantization_level"); !ql.empty()) {
            inOutModel.quantizationLevel = ql;
            anyField = true;
        }
    }

    if (root.HasKey(L"model_info") && root.Lookup(L"model_info").ValueType() == JsonValueType::Object) {
        const JsonObject mi = root.GetNamedObject(L"model_info");
        for (const auto& kv : mi) {
            const std::string k = winrt::to_string(kv.Key());
            if (k.ends_with(".context_length") && kv.Value().ValueType() == JsonValueType::Number) {
                const double v = kv.Value().GetNumber();
                if (v >= 512.0 && v <= 2097152.0) {
                    inOutModel.contextLength = static_cast<std::uint32_t>(std::lround(v));
                    anyField = true;
                    break;
                }
            }
        }
    }

    return anyField;
}

std::string ModelRuntimeStatusToString(ModelRuntimeStatus status) {
    switch (status) {
        case ModelRuntimeStatus::Ready:
            return "ready";
        case ModelRuntimeStatus::NoModels:
            return "no_models";
        case ModelRuntimeStatus::ServiceStopped:
            return "service_stopped";
        case ModelRuntimeStatus::Error:
            return "error";
    }
    return "error";
}

std::optional<ReasoningEffort> ParseReasoningEffort(std::string_view value) noexcept {
    if (value == "low") return ReasoningEffort::Low;
    if (value == "balanced") return ReasoningEffort::Balanced;
    if (value == "high") return ReasoningEffort::High;
    return std::nullopt;
}

std::vector<InstalledModelInfo> ParseOllamaTagsJson(std::string_view jsonUtf8) {
    std::vector<InstalledModelInfo> models;
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(jsonUtf8), root)) {
        return models;
    }
    if (!root.HasKey(L"models") || root.Lookup(L"models").ValueType() != JsonValueType::Array) {
        return models;
    }
    JsonArray arr = root.GetNamedArray(L"models");
    models.reserve(arr.Size());
    for (uint32_t i = 0; i < arr.Size(); ++i) {
        IJsonValue item = arr.GetAt(i);
        if (item.ValueType() != JsonValueType::Object) {
            continue;
        }
        JsonObject m = item.GetObject();
        InstalledModelInfo info{};
        info.name = SafeGetString(m, L"name");
        if (info.name.empty()) {
            continue;
        }
        info.digest = SafeGetString(m, L"digest");
        info.sizeBytes = SafeGetUint64(m, L"size");
        if (m.HasKey(L"details") && m.Lookup(L"details").ValueType() == JsonValueType::Object) {
            JsonObject details = m.GetNamedObject(L"details");
            info.family = SafeGetString(details, L"family");
            info.parameterSize = SafeGetString(details, L"parameter_size");
            info.quantizationLevel = SafeGetString(details, L"quantization_level");
        }
        info.isCloudTag = IsCloudOllamaModelTag(info.name);
        {
            std::string lowerName = info.name;
            for (char& ch : lowerName) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (lowerName.find("vl") != std::string::npos || lowerName.find("vision") != std::string::npos ||
                lowerName.find("llava") != std::string::npos || lowerName.find("moondream") != std::string::npos ||
                lowerName.find("minicpm-v") != std::string::npos) {
                info.supportsVision = true;
            }
        }
        models.push_back(std::move(info));
    }
    return models;
}

std::optional<std::string> ParseOllamaVersionJson(std::string_view jsonUtf8) {
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(jsonUtf8), root)) {
        return std::nullopt;
    }
    std::string ver = SafeGetString(root, L"version");
    if (ver.empty()) {
        return std::nullopt;
    }
    return ver;
}

OllamaStreamLineResult ParseOllamaChatStreamLine(std::string_view lineUtf8) {
    OllamaStreamLineResult res{};
    if (lineUtf8.empty()) {
        return res;
    }
    JsonObject obj{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(lineUtf8), obj)) {
        return res;
    }
    res.valid = true;

    std::string err = SafeGetString(obj, L"error");
    if (!err.empty()) {
        res.errorMessage = std::move(err);
        return res;
    }

    if (obj.HasKey(L"message") && obj.Lookup(L"message").ValueType() == JsonValueType::Object) {
        JsonObject msg = obj.GetNamedObject(L"message");
        res.delta = SafeGetString(msg, L"content");
        res.thinkingDelta = SafeGetString(msg, L"thinking");
        if (msg.HasKey(L"tool_calls") && msg.Lookup(L"tool_calls").ValueType() == JsonValueType::Array) {
            const JsonArray tcArr = msg.GetNamedArray(L"tool_calls");
            for (uint32_t i = 0; i < tcArr.Size(); ++i) {
                if (tcArr.GetAt(i).ValueType() != JsonValueType::Object) continue;
                const JsonObject tcObj = tcArr.GetAt(i).GetObject();
                OllamaToolCall call{};
                call.id = SafeGetString(tcObj, L"id");
                if (tcObj.HasKey(L"function") && tcObj.Lookup(L"function").ValueType() == JsonValueType::Object) {
                    const JsonObject fn = tcObj.GetNamedObject(L"function");
                    call.name = SafeGetString(fn, L"name");
                    if (fn.HasKey(L"arguments")) {
                        const IJsonValue av = fn.Lookup(L"arguments");
                        if (av.ValueType() == JsonValueType::Object) {
                            call.argumentsJson = winrt::to_string(av.GetObject().Stringify());
                        } else if (av.ValueType() == JsonValueType::String) {
                            call.argumentsJson = winrt::to_string(av.GetString());
                        }
                    }
                }
                if (!call.name.empty()) {
                    res.toolCalls.push_back(std::move(call));
                }
            }
        }
    }

    if (obj.HasKey(L"done") && obj.Lookup(L"done").ValueType() == JsonValueType::Boolean) {
        res.done = obj.GetNamedBoolean(L"done");
    }
    if (res.done) {
        res.evalCount = static_cast<std::uint32_t>(SafeGetUint64(obj, L"eval_count"));
    }
    return res;
}

std::string BuildOllamaChatRequestBodyJson(const ChatStreamRequest& request) {
    JsonObject root;
    root.Insert(L"model", JsonValue::CreateStringValue(winrt::to_hstring(request.model)));
    root.Insert(L"stream", JsonValue::CreateBooleanValue(true));

    JsonArray messages;
    {
        JsonObject sysObj;
        sysObj.Insert(L"role", JsonValue::CreateStringValue(L"system"));
        if (!request.systemPromptOverride.empty()) {
            sysObj.Insert(L"content", JsonValue::CreateStringValue(winrt::to_hstring(request.systemPromptOverride)));
        } else {
            sysObj.Insert(
                L"content",
                JsonValue::CreateStringValue(
                    L"You are Klyro, an autonomous local-first Windows 11 desktop AI agent that CAN see the active window (via live UIA element tree, window bounds, and screenshots) and CAN control the mouse and keyboard. "
                    L"Reply concisely in the user's language (Hebrew or English). Never say you cannot control the mouse or see the screen when screen context is provided. "
                    L"When the user gives a high-level goal (e.g., 'create an Instagram post in Canva' or 'make a slide'), DO NOT ask the user for step-by-step instructions or tell them what to click — figure out the UI steps yourself from the attached screenshot and UIA tree, emit ONE [[KLYRO_ACTION:...]] tag per step, observe the updated screen, and keep going autonomously until the goal is finished. "
                    L"IMPORTANT: A live screenshot is ALREADY attached! If UIA only lists generic browser/canvas containers (e.g. 'Browser client'), look at the screenshot pixels directly and use click_at with (x,y) coordinates inside the window bounds. NEVER call observe_screen repeatedly.\n"
                    L"- Click a UI control by name: [[KLYRO_ACTION:{\"tool\":\"click_control\",\"target\":\"<control_name>\"}]]\n"
                    L"- Click at screen coordinates (x,y): [[KLYRO_ACTION:{\"tool\":\"click_at\",\"target\":\"<x>,<y>\"}]]\n"
                    L"- Type text into focused field: [[KLYRO_ACTION:{\"tool\":\"type_text\",\"target\":\"<text>\"}]]\n"
                    L"- Press key/shortcut (enter, tab, escape, ctrl+a, ctrl+c, ctrl+v): [[KLYRO_ACTION:{\"tool\":\"press_key\",\"target\":\"<key>\"}]]\n"
                    L"- Scroll active window (up/down): [[KLYRO_ACTION:{\"tool\":\"scroll_window\",\"target\":\"down\"}]]\n"
                    L"- Open app: [[KLYRO_ACTION:{\"tool\":\"open_app\",\"target\":\"<app>\"}]]\n"
                    L"- Open HTTPS URL: [[KLYRO_ACTION:{\"tool\":\"open_url\",\"target\":\"https://...\"}]]\n"
                    L"- Discord server/channel/role/category: create_discord_server, create_discord_channel (\"voice:<name>\" or \"text:<name>\"), create_discord_role, create_discord_category."));
        }
        messages.Append(sysObj);
    }
    for (const ChatMessage& m : request.messages) {
        JsonObject msgObj;
        msgObj.Insert(L"role", JsonValue::CreateStringValue(winrt::to_hstring(m.role)));
        msgObj.Insert(L"content", JsonValue::CreateStringValue(winrt::to_hstring(m.content)));
        if (!m.toolName.empty()) {
            msgObj.Insert(L"tool_name", JsonValue::CreateStringValue(winrt::to_hstring(m.toolName)));
        }
        if (!m.toolCalls.empty()) {
            JsonArray tcArr;
            for (const OllamaToolCall& tc : m.toolCalls) {
                JsonObject tcObj;
                if (!tc.id.empty()) {
                    tcObj.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(tc.id)));
                }
                JsonObject fnObj;
                fnObj.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(tc.name)));
                JsonObject parsedArgs{nullptr};
                if (!tc.argumentsJson.empty() && JsonObject::TryParse(winrt::to_hstring(tc.argumentsJson), parsedArgs)) {
                    fnObj.Insert(L"arguments", parsedArgs);
                } else {
                    fnObj.Insert(L"arguments", JsonObject{});
                }
                tcObj.Insert(L"function", fnObj);
                tcArr.Append(tcObj);
            }
            msgObj.Insert(L"tool_calls", tcArr);
        }
        if (!m.imagesBase64.empty()) {
            JsonArray imgs;
            for (const std::string& b64 : m.imagesBase64) {
                if (!b64.empty()) {
                    imgs.Append(JsonValue::CreateStringValue(winrt::to_hstring(b64)));
                }
            }
            if (imgs.Size() > 0) {
                msgObj.Insert(L"images", imgs);
            }
        }
        messages.Append(msgObj);
    }
    root.Insert(L"messages", messages);

    if (!request.toolDefinitionsJson.empty()) {
        JsonArray toolsArr;
        for (const std::string& defJson : request.toolDefinitionsJson) {
            JsonObject toolObj{nullptr};
            if (JsonObject::TryParse(winrt::to_hstring(defJson), toolObj)) {
                toolsArr.Append(toolObj);
            }
        }
        if (toolsArr.Size() > 0) {
            root.Insert(L"tools", toolsArr);
        }
    }
    if (request.thinkOverride.has_value()) {
        root.Insert(L"think", JsonValue::CreateBooleanValue(*request.thinkOverride));
    }

    // Honest mapping from Klyro effort selector to documented Ollama /api/chat options.
    // Keep num_predict large enough for reasoning models (e.g. gpt-oss:20b) to finish thinking AND emit visible content.
    JsonObject options;
    const std::uint32_t ctx = request.numCtx > 0 ? request.numCtx : 8192u;
    options.Insert(L"num_ctx", JsonValue::CreateNumberValue(static_cast<double>(ctx)));
    switch (request.effort) {
        case ReasoningEffort::Low:
            options.Insert(L"temperature", JsonValue::CreateNumberValue(0.3));
            options.Insert(L"num_predict", JsonValue::CreateNumberValue(1024));
            break;
        case ReasoningEffort::Balanced:
            options.Insert(L"temperature", JsonValue::CreateNumberValue(0.6));
            options.Insert(L"num_predict", JsonValue::CreateNumberValue(2048));
            break;
        case ReasoningEffort::High:
            options.Insert(L"temperature", JsonValue::CreateNumberValue(0.7));
            options.Insert(L"num_predict", JsonValue::CreateNumberValue(4096));
            break;
    }
    if (request.forceCpuFallback) {
        options.Insert(L"num_gpu", JsonValue::CreateNumberValue(0));
    }
    root.Insert(L"options", options);

    return winrt::to_string(root.Stringify());
}

OllamaClient::OllamaClient(OllamaConfig config) : m_config(std::move(config)) {}

OllamaClient::~OllamaClient() {
    CancelActiveRequest();
}

std::string OllamaClient::EndpointString() const {
    return "http://" + m_config.host + ":" + std::to_string(m_config.port);
}

void OllamaClient::TrackActiveRequestHandle(void* handle) noexcept {
    std::lock_guard<std::mutex> lock(m_activeHandleMutex);
    m_activeRequestHandle = handle;
}

void OllamaClient::ClearActiveRequestHandle(void* handle) noexcept {
    std::lock_guard<std::mutex> lock(m_activeHandleMutex);
    if (m_activeRequestHandle == handle) {
        m_activeRequestHandle = nullptr;
    }
}

void OllamaClient::CancelActiveRequest() noexcept {
    HINTERNET toClose = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_activeHandleMutex);
        toClose = static_cast<HINTERNET>(m_activeRequestHandle);
        m_activeRequestHandle = nullptr;
    }
    if (toClose != nullptr) {
        ::WinHttpCloseHandle(toClose);
    }
    CancelActivePull();
}

OllamaClient::HttpResponse PerformLoopbackWinHttpRequest(
    const OllamaConfig& config,
    const wchar_t* verb,
    std::wstring_view path,
    std::string_view optionalJsonBody,
    std::uint32_t timeoutMs) {
    OllamaClient::HttpResponse out{};
    if (!IsAllowedLocalModelHost(config.host)) {
        out.errorDetail = "Blocked non-loopback model host.";
        return out;
    }

    ScopedWinHttpHandle session(::WinHttpOpen(
        L"Klyro/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        out.errorDetail = FormatWin32Error(::GetLastError());
        return out;
    }

    ::WinHttpSetTimeouts(
        session.handle,
        static_cast<int>(config.connectTimeoutMs),
        static_cast<int>(config.connectTimeoutMs),
        static_cast<int>(timeoutMs),
        static_cast<int>(timeoutMs));

    const std::wstring wideHost = std::wstring(winrt::to_hstring(config.host));
    ScopedWinHttpHandle connect(::WinHttpConnect(session.handle, wideHost.c_str(), config.port, 0));
    if (!connect) {
        out.errorDetail = FormatWin32Error(::GetLastError());
        return out;
    }

    ScopedWinHttpHandle request(::WinHttpOpenRequest(
        connect.handle,
        verb,
        std::wstring(path).c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        0));
    if (!request) {
        out.errorDetail = FormatWin32Error(::GetLastError());
        return out;
    }

    const bool hasBody = !optionalJsonBody.empty();
    const wchar_t* headers = hasBody ? L"Content-Type: application/json\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS;
    const DWORD headersLen = hasBody ? static_cast<DWORD>(-1L) : 0;
    LPVOID dataPtr = hasBody ? const_cast<char*>(optionalJsonBody.data()) : WINHTTP_NO_REQUEST_DATA;
    const DWORD dataLen = hasBody ? static_cast<DWORD>(optionalJsonBody.size()) : 0;

    if (!::WinHttpSendRequest(request.handle, headers, headersLen, dataPtr, dataLen, dataLen, 0) ||
        !::WinHttpReceiveResponse(request.handle, nullptr)) {
        const DWORD err = ::GetLastError();
        out.timedOut = (err == ERROR_WINHTTP_TIMEOUT);
        out.errorDetail = FormatWin32Error(err);
        return out;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    ::WinHttpQueryHeaders(
        request.handle,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode,
        &statusSize,
        WINHTTP_NO_HEADER_INDEX);
    out.statusCode = statusCode;

    constexpr std::size_t kMaxResponseBytes = 4 * 1024 * 1024;
    char buffer[4096];
    for (;;) {
        DWORD available = 0;
        if (!::WinHttpQueryDataAvailable(request.handle, &available)) {
            out.errorDetail = FormatWin32Error(::GetLastError());
            return out;
        }
        if (available == 0) {
            break;
        }
        const DWORD toRead = available > sizeof(buffer) ? static_cast<DWORD>(sizeof(buffer)) : available;
        DWORD bytesRead = 0;
        if (!::WinHttpReadData(request.handle, buffer, toRead, &bytesRead)) {
            out.errorDetail = FormatWin32Error(::GetLastError());
            return out;
        }
        if (bytesRead == 0) {
            break;
        }
        if (out.body.size() + bytesRead > kMaxResponseBytes) {
            out.errorDetail = "Response exceeded 4 MiB safety limit.";
            return out;
        }
        out.body.append(buffer, bytesRead);
    }

    out.transportOk = true;
    return out;
}

OllamaClient::HttpResponse OllamaClient::PerformGet(std::wstring_view path, std::uint32_t timeoutMs) {
    return PerformLoopbackWinHttpRequest(m_config, L"GET", path, {}, timeoutMs);
}

OllamaClient::HttpResponse OllamaClient::PerformPostJson(
    std::wstring_view path, std::string_view jsonBody, std::uint32_t timeoutMs) {
    return PerformLoopbackWinHttpRequest(m_config, L"POST", path, jsonBody, timeoutMs);
}

ModelHealthResult OllamaClient::CheckHealth() {
    ModelHealthResult res{};
    res.endpoint = EndpointString();

    if (!IsAllowedLocalModelHost(m_config.host)) {
        res.status = ModelRuntimeStatus::Error;
        res.message = "Local model endpoint must use loopback (127.0.0.1 or localhost).";
        return res;
    }

    const HttpResponse verResp = PerformGet(L"/api/version", 4000);
    if (!verResp.transportOk) {
        res.status = ModelRuntimeStatus::ServiceStopped;
        res.models = DiscoverOllamaModelsOnDisk();
        if (!res.models.empty()) {
            res.message = "Found " + std::to_string(res.models.size()) +
                          " installed local model(s) on disk, but Ollama service is stopped. Start Ollama in Models to chat.";
        } else {
            res.message = "Ollama is not reachable at " + res.endpoint +
                          ". Start Ollama locally to enable model listing and chat.";
        }
        return res;
    }

    if (verResp.statusCode == 200) {
        if (auto v = ParseOllamaVersionJson(verResp.body)) {
            res.engineVersion = *v;
        }
    }

    const HttpResponse tagsResp = PerformGet(L"/api/tags", 6000);
    if (!tagsResp.transportOk || tagsResp.statusCode != 200) {
        res.status = ModelRuntimeStatus::Error;
        res.message = "Ollama responded, but /api/tags failed (HTTP " + std::to_string(tagsResp.statusCode) + ").";
        return res;
    }

    res.models = ParseOllamaTagsJson(tagsResp.body);
    for (InstalledModelInfo& m : res.models) {
        if (!m.isCloudTag) {
            ProbeModelCapabilities(m);
        }
    }
    if (res.models.empty()) {
        res.status = ModelRuntimeStatus::NoModels;
        res.message = "Ollama is running, but no local models are installed yet. Pull a model (e.g. ollama pull qwen2.5:7b) and refresh.";
    } else {
        res.status = ModelRuntimeStatus::Ready;
        res.message = "Local Ollama ready with " + std::to_string(res.models.size()) + " installed model(s).";
    }
    return res;
}

bool OllamaClient::ProbeModelCapabilities(InstalledModelInfo& inOutModel) {
    if (inOutModel.name.empty() || !IsAllowedLocalModelHost(m_config.host)) {
        return false;
    }
    JsonObject req;
    req.Insert(L"model", JsonValue::CreateStringValue(winrt::to_hstring(inOutModel.name)));
    const HttpResponse resp = PerformPostJson(L"/api/show", winrt::to_string(req.Stringify()), 2500);
    if (!resp.transportOk || resp.statusCode != 200 || resp.body.empty()) {
        return false;
    }
    return ParseOllamaShowJson(resp.body, inOutModel);
}

ChatStreamResult OllamaClient::StreamChat(
    const ChatStreamRequest& request,
    std::atomic<bool>& cancelFlag,
    const std::function<void(std::string_view delta)>& onDelta) {
    ChatStreamResult out{};
    const auto started = std::chrono::steady_clock::now();

    if (!IsAllowedLocalModelHost(m_config.host)) {
        out.errorCode = "INVALID_HOST";
        out.errorMessage = "Refused non-loopback model host.";
        return out;
    }
    if (request.model.empty() || request.messages.empty()) {
        out.errorCode = "INVALID_REQUEST";
        out.errorMessage = "Model name and at least one message are required.";
        return out;
    }
    if (cancelFlag.load(std::memory_order_acquire)) {
        out.cancelled = true;
        return out;
    }

    const std::string body = BuildOllamaChatRequestBodyJson(request);

    ScopedWinHttpHandle session(::WinHttpOpen(
        L"Klyro/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        out.errorCode = "TRANSPORT_ERROR";
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }

    ::WinHttpSetTimeouts(
        session.handle,
        static_cast<int>(m_config.connectTimeoutMs),
        static_cast<int>(m_config.connectTimeoutMs),
        static_cast<int>(m_config.requestTimeoutMs),
        static_cast<int>(m_config.requestTimeoutMs));

    const std::wstring wideHost = std::wstring(winrt::to_hstring(m_config.host));
    ScopedWinHttpHandle connect(::WinHttpConnect(session.handle, wideHost.c_str(), m_config.port, 0));
    if (!connect) {
        out.errorCode = "TRANSPORT_ERROR";
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }

    HINTERNET rawReq = ::WinHttpOpenRequest(
        connect.handle,
        L"POST",
        L"/api/chat",
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        0);
    if (!rawReq) {
        out.errorCode = "TRANSPORT_ERROR";
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }

    TrackActiveRequestHandle(rawReq);
    auto releaseReq = [&]() noexcept {
        HINTERNET toClose = nullptr;
        {
            std::lock_guard<std::mutex> lock(m_activeHandleMutex);
            if (m_activeRequestHandle == rawReq) {
                toClose = rawReq;
                m_activeRequestHandle = nullptr;
            }
        }
        if (toClose != nullptr) {
            ::WinHttpCloseHandle(toClose);
        }
    };

    const wchar_t* headers = L"Content-Type: application/json\r\n";
    const BOOL sent = ::WinHttpSendRequest(
        rawReq,
        headers,
        static_cast<DWORD>(-1L),
        const_cast<char*>(body.data()),
        static_cast<DWORD>(body.size()),
        static_cast<DWORD>(body.size()),
        0);
    if (!sent || !::WinHttpReceiveResponse(rawReq, nullptr)) {
        const DWORD err = ::GetLastError();
        releaseReq();
        if (cancelFlag.load(std::memory_order_acquire)) {
            out.cancelled = true;
            return out;
        }
        out.errorCode = (err == ERROR_WINHTTP_TIMEOUT) ? "TIMEOUT" : "SERVICE_UNAVAILABLE";
        out.errorMessage = (err == ERROR_WINHTTP_TIMEOUT)
                               ? "Ollama chat request timed out."
                               : ("Could not reach local Ollama at " + EndpointString() + " (" + FormatWin32Error(err) + ").");
        return out;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    ::WinHttpQueryHeaders(
        rawReq,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode,
        &statusSize,
        WINHTTP_NO_HEADER_INDEX);

    std::string lineBuffer;
    char chunk[4096];
    bool streamError = false;

    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            out.cancelled = true;
            break;
        }

        DWORD bytesRead = 0;
        if (!::WinHttpReadData(rawReq, chunk, sizeof(chunk), &bytesRead)) {
            const DWORD err = ::GetLastError();
            if (cancelFlag.load(std::memory_order_acquire)) {
                out.cancelled = true;
            } else {
                out.errorCode = (err == ERROR_WINHTTP_TIMEOUT) ? "TIMEOUT" : "STREAM_INTERRUPTED";
                out.errorMessage = (err == ERROR_WINHTTP_TIMEOUT)
                                       ? "Timed out waiting for next token from Ollama."
                                       : ("Ollama stream interrupted (" + FormatWin32Error(err) + ").");
                streamError = true;
            }
            break;
        }

        if (bytesRead == 0) {
            break;
        }

        lineBuffer.append(chunk, bytesRead);

        if (statusCode != 200) {
            continue;
        }

        std::size_t nl = 0;
        while ((nl = lineBuffer.find('\n')) != std::string::npos) {
            std::string line = lineBuffer.substr(0, nl);
            lineBuffer.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty()) {
                continue;
            }

            const OllamaStreamLineResult parsed = ParseOllamaChatStreamLine(line);
            if (!parsed.valid) {
                continue;
            }
            if (!parsed.errorMessage.empty()) {
                out.errorCode = "OLLAMA_ERROR";
                out.errorMessage = parsed.errorMessage;
                streamError = true;
                break;
            }
            if (!parsed.thinkingDelta.empty()) {
                out.accumulatedThinking += parsed.thinkingDelta;
            }
            if (!parsed.toolCalls.empty()) {
                for (const auto& tc : parsed.toolCalls) {
                    out.toolCalls.push_back(tc);
                }
                if (request.onToolCalls) {
                    request.onToolCalls(parsed.toolCalls);
                }
            }
            if (!parsed.delta.empty()) {
                out.accumulatedContent += parsed.delta;
                if (onDelta) {
                    onDelta(parsed.delta);
                }
            }
            if (parsed.done) {
                out.completed = true;
                out.evalCount = parsed.evalCount;
                break;
            }
        }

        if (out.completed || streamError) {
            break;
        }
    }

    releaseReq();

    if (!out.cancelled && !streamError && statusCode != 200) {
        out.errorCode = "HTTP_" + std::to_string(statusCode);
        out.errorMessage = "Ollama returned HTTP " + std::to_string(statusCode);
        if (!lineBuffer.empty()) {
            const OllamaStreamLineResult parsed = ParseOllamaChatStreamLine(lineBuffer);
            if (!parsed.errorMessage.empty()) {
                out.errorMessage += ": " + parsed.errorMessage;
            }
        }
        // Adaptive CPU fallback: if CUDA failed on GPU init/VRAM, retry once with num_gpu=0.
        if (!request.forceCpuFallback && statusCode == 500 &&
            (out.errorMessage.find("CUDA") != std::string::npos ||
             out.errorMessage.find("llama-server") != std::string::npos)) {
            ChatStreamRequest cpuReq = request;
            cpuReq.forceCpuFallback = true;
            return StreamChat(cpuReq, cancelFlag, onDelta);
        }
    } else if (!out.cancelled && !streamError && !out.completed) {
        // Handle trailing JSON line without final newline
        if (!lineBuffer.empty()) {
            const OllamaStreamLineResult parsed = ParseOllamaChatStreamLine(lineBuffer);
            if (parsed.valid) {
                if (!parsed.errorMessage.empty()) {
                    out.errorCode = "OLLAMA_ERROR";
                    out.errorMessage = parsed.errorMessage;
                } else {
                    if (!parsed.thinkingDelta.empty()) {
                        out.accumulatedThinking += parsed.thinkingDelta;
                    }
                    if (!parsed.toolCalls.empty()) {
                        for (const auto& tc : parsed.toolCalls) {
                            out.toolCalls.push_back(tc);
                        }
                        if (request.onToolCalls) {
                            request.onToolCalls(parsed.toolCalls);
                        }
                    }
                    if (!parsed.delta.empty()) {
                        out.accumulatedContent += parsed.delta;
                        if (onDelta) {
                            onDelta(parsed.delta);
                        }
                    }
                    if (parsed.done) {
                        out.completed = true;
                        out.evalCount = parsed.evalCount;
                    }
                }
            }
        }
        if (!out.completed && out.errorCode.empty()) {
            out.errorCode = "INCOMPLETE_STREAM";
            out.errorMessage = "Ollama closed the stream before completion.";
        }
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    out.durationMs = static_cast<std::uint64_t>(elapsed.count() > 0 ? elapsed.count() : 0);
    return out;
}

ModelPullProgress ParseOllamaPullStreamLine(std::string_view lineUtf8) {
    ModelPullProgress p{};
    JsonObject root;
    if (!JsonObject::TryParse(winrt::to_hstring(lineUtf8), root)) {
        return p;
    }
    p.valid = true;
    p.status = SafeGetString(root, L"status");
    p.errorMessage = SafeGetString(root, L"error");
    p.completedBytes = SafeGetUint64(root, L"completed");
    p.totalBytes = SafeGetUint64(root, L"total");
    p.done = (p.status == "success");
    return p;
}

void OllamaClient::CancelActivePull() noexcept {
    HINTERNET handleToClose = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_pullHandleMutex);
        handleToClose = static_cast<HINTERNET>(m_activePullHandle);
        m_activePullHandle = nullptr;
    }
    if (handleToClose != nullptr) {
        ::WinHttpCloseHandle(handleToClose);
    }
}

ModelPullResult OllamaClient::PullModel(
    const std::string& modelName,
    std::atomic<bool>& cancelFlag,
    const std::function<void(const ModelPullProgress&)>& onProgress) {
    ModelPullResult out{};
    if (!IsAllowedLocalModelHost(m_config.host)) {
        out.errorMessage = "Refused non-loopback model host.";
        return out;
    }
    if (modelName.empty() || modelName.size() > 128) {
        out.errorMessage = "Invalid model name.";
        return out;
    }
    if (cancelFlag.load(std::memory_order_acquire)) {
        out.cancelled = true;
        return out;
    }

    JsonObject reqJson;
    reqJson.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(modelName)));
    reqJson.Insert(L"stream", JsonValue::CreateBooleanValue(true));
    const std::string body = winrt::to_string(reqJson.Stringify());

    ScopedWinHttpHandle session(::WinHttpOpen(
        L"Klyro/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }
    ::WinHttpSetTimeouts(
        session.handle,
        static_cast<int>(m_config.connectTimeoutMs),
        static_cast<int>(m_config.connectTimeoutMs),
        300000,
        300000);

    const std::wstring wideHost = std::wstring(winrt::to_hstring(m_config.host));
    ScopedWinHttpHandle connect(::WinHttpConnect(session.handle, wideHost.c_str(), m_config.port, 0));
    if (!connect) {
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }

    HINTERNET rawReq = ::WinHttpOpenRequest(
        connect.handle,
        L"POST",
        L"/api/pull",
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        0);
    if (!rawReq) {
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }

    {
        std::lock_guard<std::mutex> lock(m_pullHandleMutex);
        m_activePullHandle = rawReq;
    }
    auto releaseReq = [&]() noexcept {
        HINTERNET toClose = nullptr;
        {
            std::lock_guard<std::mutex> lock(m_pullHandleMutex);
            if (m_activePullHandle == rawReq) {
                toClose = rawReq;
                m_activePullHandle = nullptr;
            }
        }
        if (toClose != nullptr) {
            ::WinHttpCloseHandle(toClose);
        }
    };

    const wchar_t* headers = L"Content-Type: application/json\r\n";
    if (!::WinHttpSendRequest(
            rawReq,
            headers,
            static_cast<DWORD>(-1L),
            const_cast<char*>(body.data()),
            static_cast<DWORD>(body.size()),
            static_cast<DWORD>(body.size()),
            0) ||
        !::WinHttpReceiveResponse(rawReq, nullptr)) {
        const DWORD err = ::GetLastError();
        releaseReq();
        if (cancelFlag.load(std::memory_order_acquire)) {
            out.cancelled = true;
            return out;
        }
        out.errorMessage = "Could not reach local Ollama for pull (" + FormatWin32Error(err) + ").";
        return out;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    ::WinHttpQueryHeaders(
        rawReq,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode,
        &statusSize,
        WINHTTP_NO_HEADER_INDEX);

    std::string lineBuffer;
    char chunk[4096];
    bool streamError = false;
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            out.cancelled = true;
            break;
        }
        DWORD bytesRead = 0;
        if (!::WinHttpReadData(rawReq, chunk, sizeof(chunk), &bytesRead)) {
            if (cancelFlag.load(std::memory_order_acquire)) {
                out.cancelled = true;
            } else {
                out.errorMessage = "Ollama pull stream interrupted (" + FormatWin32Error(::GetLastError()) + ").";
                streamError = true;
            }
            break;
        }
        if (bytesRead == 0) break;

        lineBuffer.append(chunk, bytesRead);
        if (statusCode != 200) continue;

        std::size_t nl = 0;
        while ((nl = lineBuffer.find('\n')) != std::string::npos) {
            std::string line = lineBuffer.substr(0, nl);
            lineBuffer.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;

            const ModelPullProgress prog = ParseOllamaPullStreamLine(line);
            if (!prog.valid) continue;
            if (!prog.errorMessage.empty()) {
                out.errorMessage = prog.errorMessage;
                streamError = true;
                break;
            }
            if (onProgress) onProgress(prog);
            if (prog.done) {
                out.ok = true;
                break;
            }
        }
        if (out.ok || streamError) break;
    }

    releaseReq();

    if (!out.cancelled && !streamError && statusCode != 200) {
        out.errorMessage = "Ollama pull returned HTTP " + std::to_string(statusCode);
    } else if (!out.cancelled && !streamError && !out.ok && !lineBuffer.empty()) {
        const ModelPullProgress prog = ParseOllamaPullStreamLine(lineBuffer);
        if (prog.valid) {
            if (!prog.errorMessage.empty()) {
                out.errorMessage = prog.errorMessage;
            } else {
                if (onProgress) onProgress(prog);
                out.ok = prog.done;
            }
        }
    }
    return out;
}

ModelDeleteResult OllamaClient::DeleteModel(const std::string& modelName) {
    ModelDeleteResult out{};
    if (!IsAllowedLocalModelHost(m_config.host)) {
        out.errorMessage = "Refused non-loopback model host.";
        return out;
    }
    if (modelName.empty() || modelName.size() > 128) {
        out.errorMessage = "Invalid model name.";
        return out;
    }

    JsonObject reqJson;
    reqJson.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(modelName)));
    const std::string body = winrt::to_string(reqJson.Stringify());

    ScopedWinHttpHandle session(::WinHttpOpen(
        L"Klyro/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }
    ::WinHttpSetTimeouts(
        session.handle,
        static_cast<int>(m_config.connectTimeoutMs),
        static_cast<int>(m_config.connectTimeoutMs),
        10000,
        10000);

    const std::wstring wideHost = std::wstring(winrt::to_hstring(m_config.host));
    ScopedWinHttpHandle connect(::WinHttpConnect(session.handle, wideHost.c_str(), m_config.port, 0));
    if (!connect) {
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }

    ScopedWinHttpHandle request(::WinHttpOpenRequest(
        connect.handle,
        L"DELETE",
        L"/api/delete",
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        0));
    if (!request) {
        out.errorMessage = FormatWin32Error(::GetLastError());
        return out;
    }

    const wchar_t* headers = L"Content-Type: application/json\r\n";
    if (!::WinHttpSendRequest(
            request.handle,
            headers,
            static_cast<DWORD>(-1L),
            const_cast<char*>(body.data()),
            static_cast<DWORD>(body.size()),
            static_cast<DWORD>(body.size()),
            0) ||
        !::WinHttpReceiveResponse(request.handle, nullptr)) {
        out.errorMessage = "Failed to delete model (" + FormatWin32Error(::GetLastError()) + ").";
        return out;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    ::WinHttpQueryHeaders(
        request.handle,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode,
        &statusSize,
        WINHTTP_NO_HEADER_INDEX);

    if (statusCode == 200 || statusCode == 204) {
        out.ok = true;
    } else {
        out.errorMessage = "Ollama delete returned HTTP " + std::to_string(statusCode);
    }
    return out;
}

std::vector<InstalledModelInfo> DiscoverOllamaModelsOnDisk(const std::filesystem::path& modelsRoot) {
    std::vector<InstalledModelInfo> models;
    std::filesystem::path root = modelsRoot;
    if (root.empty()) {
        wchar_t* envBuf = nullptr;
        std::size_t len = 0;
        if (_wdupenv_s(&envBuf, &len, L"OLLAMA_MODELS") == 0 && envBuf != nullptr) {
            root = std::filesystem::path(envBuf);
            std::free(envBuf);
        } else if (_wdupenv_s(&envBuf, &len, L"USERPROFILE") == 0 && envBuf != nullptr) {
            root = std::filesystem::path(envBuf) / L".ollama" / L"models";
            std::free(envBuf);
        }
    }

    const std::filesystem::path manifestsDir = root / L"manifests";
    std::error_code ec;
    if (!std::filesystem::exists(manifestsDir, ec) || !std::filesystem::is_directory(manifestsDir, ec)) {
        return models;
    }

    for (auto it = std::filesystem::recursive_directory_iterator(
             manifestsDir, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::filesystem::path rel = std::filesystem::relative(it->path(), manifestsDir, ec);
        if (ec) continue;

        std::vector<std::string> parts;
        for (const auto& part : rel) {
            parts.push_back(winrt::to_string(part.wstring()));
        }
        // Standard Ollama layout: <registry>/<namespace>/<model>/<tag>
        if (parts.size() < 4) continue;
        const std::string& ns = parts[parts.size() - 3];
        const std::string& name = parts[parts.size() - 2];
        const std::string& tag = parts[parts.size() - 1];
        if (name.empty() || tag.empty()) continue;

        InstalledModelInfo info{};
        info.name = (ns == "library") ? (name + ":" + tag) : (ns + "/" + name + ":" + tag);
        info.family = "local-disk";

        // Parse OCI manifest JSON to compute real total model size & config digest.
        std::ifstream ifs(it->path(), std::ios::binary);
        if (ifs.is_open()) {
            std::ostringstream ss;
            ss << ifs.rdbuf();
            JsonObject manifestObj;
            if (JsonObject::TryParse(winrt::to_hstring(ss.str()), manifestObj)) {
                std::uint64_t totalSize = 0;
                if (manifestObj.HasKey(L"config") &&
                    manifestObj.Lookup(L"config").ValueType() == JsonValueType::Object) {
                    const JsonObject cfg = manifestObj.Lookup(L"config").GetObject();
                    info.digest = SafeGetString(cfg, L"digest");
                    totalSize += SafeGetUint64(cfg, L"size");
                }
                if (manifestObj.HasKey(L"layers") &&
                    manifestObj.Lookup(L"layers").ValueType() == JsonValueType::Array) {
                    const JsonArray layers = manifestObj.Lookup(L"layers").GetArray();
                    for (std::uint32_t i = 0; i < layers.Size(); ++i) {
                        if (layers.GetAt(i).ValueType() == JsonValueType::Object) {
                            totalSize += SafeGetUint64(layers.GetAt(i).GetObject(), L"size");
                        }
                    }
                }
                info.sizeBytes = totalSize;
            }
        }
        models.push_back(std::move(info));
    }

    std::sort(models.begin(), models.end(), [](const InstalledModelInfo& a, const InstalledModelInfo& b) {
        return a.name < b.name;
    });
    return models;
}

}  // namespace klyro::core
