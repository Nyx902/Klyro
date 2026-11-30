#include "klyro/core/BridgeProtocol.h"
#include "klyro/core/OriginPolicy.h"

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <vector>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

JsonObject MakeEnvelope(
    std::string_view kind,
    std::string_view type,
    std::string_view requestId,
    std::string_view correlationId,
    const JsonObject& payload) {
    JsonObject envelope;
    envelope.Insert(L"schemaVersion", JsonValue::CreateNumberValue(static_cast<double>(kProtocolSchemaVersion)));
    envelope.Insert(L"kind", JsonValue::CreateStringValue(winrt::to_hstring(kind)));
    envelope.Insert(L"type", JsonValue::CreateStringValue(winrt::to_hstring(type)));
    envelope.Insert(
        L"requestId",
        JsonValue::CreateStringValue(winrt::to_hstring(requestId.empty() ? "unknown" : requestId)));
    envelope.Insert(
        L"correlationId",
        JsonValue::CreateStringValue(winrt::to_hstring(correlationId.empty() ? "unknown" : correlationId)));
    envelope.Insert(L"timestampUtc", JsonValue::CreateStringValue(winrt::to_hstring(CurrentUtcIso8601())));
    envelope.Insert(L"payload", payload);
    return envelope;
}

std::string MakeErrorResponseJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view code,
    std::string_view message) {
    JsonObject payload;
    payload.Insert(L"code", JsonValue::CreateStringValue(winrt::to_hstring(code)));
    payload.Insert(L"message", JsonValue::CreateStringValue(winrt::to_hstring(message)));
    return winrt::to_string(MakeEnvelope("response", "bridge.error", requestId, correlationId, payload).Stringify());
}

BridgeDispatchResult Reject(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view code,
    std::string_view message) {
    BridgeDispatchResult result{};
    result.accepted = false;
    result.errorCode = std::string(code);
    result.responseJson = MakeErrorResponseJson(requestId, correlationId, code, message);
    return result;
}

bool TryGetBoundedString(
    const JsonObject& obj,
    std::wstring_view key,
    std::size_t minLen,
    std::size_t maxLen,
    std::string& out) {
    if (!obj.HasKey(key)) {
        return false;
    }
    IJsonValue val = obj.Lookup(key);
    if (val.ValueType() != JsonValueType::String) {
        return false;
    }
    std::string s = winrt::to_string(val.GetString());
    if (s.size() < minLen || s.size() > maxLen) {
        return false;
    }
    out = std::move(s);
    return true;
}

bool TryGetBool(const JsonObject& obj, std::wstring_view key, bool& out) {
    if (!obj.HasKey(key)) {
        return false;
    }
    IJsonValue val = obj.Lookup(key);
    if (val.ValueType() != JsonValueType::Boolean) {
        return false;
    }
    out = val.GetBoolean();
    return true;
}

bool HasOnlyAllowedKeys(const JsonObject& obj, std::initializer_list<std::wstring_view> allowed) {
    if (obj.Size() != allowed.size()) {
        return false;
    }
    for (std::wstring_view key : allowed) {
        if (!obj.HasKey(key)) {
            return false;
        }
    }
    return true;
}

bool HasSubsetOfAllowedKeys(const JsonObject& obj, std::initializer_list<std::wstring_view> allowed) {
    for (const auto& pair : obj) {
        const std::wstring_view key = pair.Key();
        const bool isAllowed = std::any_of(
            allowed.begin(), allowed.end(), [key](std::wstring_view candidate) { return candidate == key; });
        if (!isAllowed) {
            return false;
        }
    }
    return true;
}

JsonArray SerializeModelsArray(const std::vector<InstalledModelInfo>& models) {
    JsonArray arr;
    for (const InstalledModelInfo& m : models) {
        JsonObject obj;
        obj.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(m.name)));
        obj.Insert(L"digest", JsonValue::CreateStringValue(winrt::to_hstring(m.digest)));
        obj.Insert(L"sizeBytes", JsonValue::CreateNumberValue(static_cast<double>(m.sizeBytes)));
        obj.Insert(L"family", JsonValue::CreateStringValue(winrt::to_hstring(m.family)));
        obj.Insert(L"parameterSize", JsonValue::CreateStringValue(winrt::to_hstring(m.parameterSize)));
        obj.Insert(L"quantizationLevel", JsonValue::CreateStringValue(winrt::to_hstring(m.quantizationLevel)));
        JsonArray caps;
        for (const std::string& c : m.capabilities) {
            caps.Append(JsonValue::CreateStringValue(winrt::to_hstring(c)));
        }
        obj.Insert(L"capabilities", caps);
        obj.Insert(L"supportsVision", JsonValue::CreateBooleanValue(m.supportsVision));
        obj.Insert(L"supportsTools", JsonValue::CreateBooleanValue(m.supportsTools));
        obj.Insert(L"supportsThinking", JsonValue::CreateBooleanValue(m.supportsThinking));
        obj.Insert(L"isCloudTag", JsonValue::CreateBooleanValue(m.isCloudTag));
        obj.Insert(L"contextLength", JsonValue::CreateNumberValue(static_cast<double>(m.contextLength)));
        arr.Append(obj);
    }
    return arr;
}

}  // namespace

BridgeDispatchResult DispatchWebMessage(
    std::wstring_view sourceOrigin,
    std::string_view rawJsonUtf8,
    const RuntimeSystemInfo& hostInfo,
    const HostRuntimeState& runtimeState) {
    if (!IsAllowedBridgeOrigin(sourceOrigin)) {
        return Reject("unknown", "unknown", "ORIGIN_DENIED", "WebView2 message origin is not allowed.");
    }

    if (rawJsonUtf8.empty() || rawJsonUtf8.size() > kMaxBridgeChatWithImagesBytes ||
        (rawJsonUtf8.size() > kMaxBridgeMessageBytes &&
         rawJsonUtf8.find("\"chat.send\"") == std::string_view::npos)) {
        return Reject(
            "unknown",
            "unknown",
            "PAYLOAD_TOO_LARGE",
            "Bridge message size is empty or exceeds the 64 KiB limit.");
    }

    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(rawJsonUtf8), root)) {
        return Reject("unknown", "unknown", "INVALID_JSON", "Bridge message must be a valid JSON object.");
    }

    std::string requestId = "unknown";
    std::string correlationId = "unknown";
    const bool hasRequestId = TryGetBoundedString(root, L"requestId", 1, 64, requestId);
    const bool hasCorrelationId = TryGetBoundedString(root, L"correlationId", 1, 64, correlationId);

    if (!root.HasKey(L"schemaVersion")) {
        return Reject(requestId, correlationId, "UNSUPPORTED_SCHEMA_VERSION", "Missing required schemaVersion field.");
    }
    IJsonValue versionVal = root.Lookup(L"schemaVersion");
    if (versionVal.ValueType() != JsonValueType::Number) {
        return Reject(requestId, correlationId, "UNSUPPORTED_SCHEMA_VERSION", "schemaVersion must be an integer.");
    }
    const double versionNum = versionVal.GetNumber();
    if (!std::isfinite(versionNum) || versionNum != static_cast<double>(kProtocolSchemaVersion)) {
        return Reject(
            requestId, correlationId, "UNSUPPORTED_SCHEMA_VERSION", "Only protocol schemaVersion 1 is supported.");
    }

    std::string kind;
    std::string type;
    std::string timestampUtc;
    if (!hasRequestId || !hasCorrelationId ||
        !TryGetBoundedString(root, L"kind", 1, 32, kind) ||
        !TryGetBoundedString(root, L"type", 1, 64, type) ||
        !TryGetBoundedString(root, L"timestampUtc", 1, 64, timestampUtc) ||
        !root.HasKey(L"payload") ||
        root.Lookup(L"payload").ValueType() != JsonValueType::Object ||
        !HasOnlyAllowedKeys(
            root,
            {L"schemaVersion", L"kind", L"type", L"requestId", L"correlationId", L"timestampUtc", L"payload"})) {
        return Reject(
            requestId,
            correlationId,
            "INVALID_PAYLOAD",
            "Envelope is missing required fields or contains disallowed properties.");
    }

    JsonObject payload = root.GetNamedObject(L"payload");

    if (type == "bridge.ping") {
        std::string nonce;
        std::string clientVersion;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"nonce", L"clientVersion"}) ||
            !TryGetBoundedString(payload, L"nonce", 1, 128, nonce) ||
            !TryGetBoundedString(payload, L"clientVersion", 1, 32, clientVersion)) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "bridge.ping requires kind='request', nonce (1..128), and clientVersion (1..32).");
        }

        const std::string nowUtc = CurrentUtcIso8601();
        JsonObject pongPayload;
        pongPayload.Insert(L"nonce", JsonValue::CreateStringValue(winrt::to_hstring(nonce)));
        pongPayload.Insert(L"appVersion", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.appVersion)));
        pongPayload.Insert(L"osBuild", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.osBuild)));
        pongPayload.Insert(L"arch", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.arch)));
        pongPayload.Insert(
            L"deploymentMode", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.deploymentMode)));
        pongPayload.Insert(
            L"nativeProcessId", JsonValue::CreateNumberValue(static_cast<double>(hostInfo.processId)));
        pongPayload.Insert(L"receivedAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(nowUtc)));

        BridgeDispatchResult result{};
        result.accepted = true;
        result.responseJson =
            winrt::to_string(MakeEnvelope("response", "bridge.pong", requestId, correlationId, pongPayload).Stringify());
        return result;
    }

    if (type == "app.getState") {
        if (kind != "request" || payload.Size() != 0) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "app.getState expects an empty object payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.responseJson = BuildAppStateResponseJson(requestId, correlationId, hostInfo, runtimeState);
        return result;
    }

    if (type == "notch.setState") {
        std::string stateStr;
        if (kind != "request" || !TryGetBoundedString(payload, L"state", 1, 32, stateStr)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "notch.setState requires kind='request' and state.");
        }
        auto parsedState = ParseNotchState(stateStr);
        if (!parsedState.has_value()) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Invalid notch state value.");
        }

        std::int32_t heightDip = kNotchExpandedDefaultHeightDip;
        if (payload.HasKey(L"expandedHeightDip")) {
            if (payload.Size() != 2) {
                return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Disallowed extra properties in notch.setState.");
            }
            IJsonValue hv = payload.Lookup(L"expandedHeightDip");
            if (hv.ValueType() != JsonValueType::Number || !std::isfinite(hv.GetNumber())) {
                return Reject(requestId, correlationId, "INVALID_PAYLOAD", "expandedHeightDip must be a finite number.");
            }
            heightDip = std::clamp(
                static_cast<std::int32_t>(std::lround(hv.GetNumber())),
                kNotchExpandedMinHeightDip,
                kNotchExpandedMaxHeightDip);
        } else if (payload.Size() != 1) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Disallowed extra properties in notch.setState.");
        }

        BridgeDispatchResult result{};
        result.accepted = true;
        result.notchRequest = NotchStateRequest{
            .targetState = *parsedState,
            .expandedHeightDip = heightDip,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "hotkey.set") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {L"modifiers", L"key"})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "hotkey.set requires modifiers array and key.");
        }
        IJsonValue modsVal = payload.Lookup(L"modifiers");
        std::string keyName;
        if (modsVal.ValueType() != JsonValueType::Array || !TryGetBoundedString(payload, L"key", 1, 16, keyName)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Invalid modifiers or key field.");
        }
        JsonArray modsArr = modsVal.GetArray();
        if (modsArr.Size() == 0 || modsArr.Size() > 4) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Hotkey requires 1..4 modifier keys.");
        }
        std::vector<std::string> mods;
        mods.reserve(modsArr.Size());
        for (uint32_t i = 0; i < modsArr.Size(); ++i) {
            IJsonValue item = modsArr.GetAt(i);
            if (item.ValueType() != JsonValueType::String) {
                return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Hotkey modifiers must be strings.");
            }
            mods.push_back(winrt::to_string(item.GetString()));
        }

        auto validated = ValidateHotkeySpec(mods, keyName);
        if (!validated.has_value()) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "Hotkey must combine Ctrl/Alt/Shift/Win with A-Z, 0-9, or Space.");
        }

        BridgeDispatchResult result{};
        result.accepted = true;
        result.hotkeyRequest = HotkeyChangeRequest{
            .spec = *validated,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "models.refresh") {
        if (kind != "request" || payload.Size() != 0) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "models.refresh expects an empty object payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.modelsRefreshRequest = ModelsRefreshRequest{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "chat.send") {
        std::string chatId;
        std::string model;
        std::string effortStr;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"chatId", L"model", L"effort", L"messages"}) ||
            !TryGetBoundedString(payload, L"chatId", 1, 64, chatId) ||
            !TryGetBoundedString(payload, L"model", 1, 128, model) ||
            !TryGetBoundedString(payload, L"effort", 1, 16, effortStr) ||
            payload.Lookup(L"messages").ValueType() != JsonValueType::Array) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "chat.send requires chatId, model, effort, and messages array.");
        }

        const auto effort = ParseReasoningEffort(effortStr);
        if (!effort.has_value()) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "effort must be low, balanced, or high.");
        }

        JsonArray arr = payload.GetNamedArray(L"messages");
        if (arr.Size() == 0 || arr.Size() > 32) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "messages must contain 1..32 items.");
        }

        std::vector<ChatMessage> messages;
        messages.reserve(arr.Size());
        std::size_t totalChars = 0;
        for (uint32_t i = 0; i < arr.Size(); ++i) {
            IJsonValue item = arr.GetAt(i);
            if (item.ValueType() != JsonValueType::Object) {
                return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Each message must be an object.");
            }
            JsonObject msgObj = item.GetObject();
            std::string role;
            std::string content;
            if (!HasSubsetOfAllowedKeys(msgObj, {L"role", L"content", L"imagesBase64"}) ||
                !TryGetBoundedString(msgObj, L"role", 1, 16, role) ||
                (role != "user" && role != "assistant") ||
                !TryGetBoundedString(msgObj, L"content", 1, 16384, content)) {
                return Reject(
                    requestId,
                    correlationId,
                    "INVALID_PAYLOAD",
                    "Each message requires role ('user'|'assistant') and non-empty content.");
            }
            std::vector<std::string> imgs;
            if (msgObj.HasKey(L"imagesBase64")) {
                const IJsonValue iv = msgObj.Lookup(L"imagesBase64");
                if (iv.ValueType() != JsonValueType::Array) {
                    return Reject(requestId, correlationId, "INVALID_PAYLOAD", "imagesBase64 must be a string array.");
                }
                const JsonArray imgArr = iv.GetArray();
                if (imgArr.Size() > 4) {
                    return Reject(requestId, correlationId, "INVALID_PAYLOAD", "At most 4 images allowed per chat turn.");
                }
                for (uint32_t j = 0; j < imgArr.Size(); ++j) {
                    if (imgArr.GetAt(j).ValueType() != JsonValueType::String) {
                        return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Image entries must be Base64 strings.");
                    }
                    const std::string b64 = winrt::to_string(imgArr.GetAt(j).GetString());
                    if (b64.empty() || b64.size() > 700000) {
                        return Reject(requestId, correlationId, "PAYLOAD_TOO_LARGE", "Attached image Base64 exceeds limit.");
                    }
                    imgs.push_back(b64);
                }
            }
            totalChars += content.size();
            if (totalChars > 32768) {
                return Reject(requestId, correlationId, "PAYLOAD_TOO_LARGE", "Total chat context exceeds 32 KiB limit.");
            }
            messages.push_back(ChatMessage{
                .role = std::move(role),
                .content = std::move(content),
                .imagesBase64 = std::move(imgs),
            });
        }

        BridgeDispatchResult result{};
        result.accepted = true;
        result.chatSendCommand = ChatSendCommand{
            .request =
                ChatStreamRequest{
                    .chatId = std::move(chatId),
                    .model = std::move(model),
                    .effort = *effort,
                    .messages = std::move(messages),
                },
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "chat.cancel") {
        std::string chatId;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"chatId"}) ||
            !TryGetBoundedString(payload, L"chatId", 1, 64, chatId)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "chat.cancel requires chatId.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.chatCancelCommand = ChatCancelCommand{
            .chatId = std::move(chatId),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "task.submit") {
        std::string prompt;
        bool includeSensitive = true;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"prompt", L"includeSensitiveStep"}) ||
            !TryGetBoundedString(payload, L"prompt", 1, 2048, prompt) ||
            !TryGetBool(payload, L"includeSensitiveStep", includeSensitive)) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "task.submit requires prompt (1..2048) and includeSensitiveStep boolean.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.taskSubmitCommand = TaskSubmitCommand{
            .prompt = std::move(prompt),
            .includeSensitiveStep = includeSensitive,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "task.approve") {
        std::string taskId;
        std::string actionId;
        std::string digest;
        std::string decisionStr;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"taskId", L"actionId", L"previewDigest", L"decision"}) ||
            !TryGetBoundedString(payload, L"taskId", 1, 64, taskId) ||
            !TryGetBoundedString(payload, L"actionId", 1, 96, actionId) ||
            !TryGetBoundedString(payload, L"previewDigest", 16, 128, digest) ||
            !TryGetBoundedString(payload, L"decision", 1, 32, decisionStr)) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "task.approve requires taskId, actionId, previewDigest, and decision.");
        }
        const auto parsedDecision = ParseApprovalDecision(decisionStr);
        if (!parsedDecision.has_value()) {
            return Reject(
                requestId, correlationId, "INVALID_PAYLOAD", "decision must be approve_once, deny, or cancel_task.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.taskApproveCommand = TaskApproveCommand{
            .taskId = std::move(taskId),
            .actionId = std::move(actionId),
            .previewDigest = std::move(digest),
            .decision = *parsedDecision,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "task.cancel") {
        std::string taskId;
        std::string reason;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"taskId", L"reason"}) ||
            !TryGetBoundedString(payload, L"taskId", 1, 64, taskId) ||
            !TryGetBoundedString(payload, L"reason", 1, 256, reason)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "task.cancel requires taskId and reason.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.taskCancelCommand = TaskCancelCommand{
            .taskId = std::move(taskId),
            .reason = std::move(reason),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "task.emergencyStop") {
        std::string reason;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"reason"}) ||
            !TryGetBoundedString(payload, L"reason", 1, 256, reason)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "task.emergencyStop requires reason.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.taskEmergencyStopCommand = TaskEmergencyStopCommand{
            .reason = std::move(reason),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "task.list") {
        if (kind != "request" || payload.Size() != 0) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "task.list expects empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.taskListCommand = TaskListCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "obs.listWindows") {
        if (kind != "request" || payload.Size() != 0) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "obs.listWindows expects empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.obsListWindowsCommand = ObsListWindowsCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "obs.inspectWindow" || type == "obs.captureWindow" || type == "obs.ocrWindow") {
        std::string hwndStr;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"hwnd"}) ||
            !TryGetBoundedString(payload, L"hwnd", 1, 32, hwndStr)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Observation command requires decimal hwnd string.");
        }
        std::uint64_t hwndVal = 0;
        try {
            hwndVal = std::stoull(hwndStr);
        } catch (...) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Invalid hwnd integer string.");
        }
        if (hwndVal == 0) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "hwnd must be non-zero.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        if (type == "obs.inspectWindow") {
            result.obsInspectWindowCommand = ObsInspectWindowCommand{
                .hwnd = hwndVal,
                .requestId = requestId,
                .correlationId = correlationId,
            };
        } else if (type == "obs.captureWindow") {
            result.obsCaptureWindowCommand = ObsCaptureWindowCommand{
                .hwnd = hwndVal,
                .requestId = requestId,
                .correlationId = correlationId,
            };
        } else {
            result.obsOcrWindowCommand = ObsOcrWindowCommand{
                .hwnd = hwndVal,
                .requestId = requestId,
                .correlationId = correlationId,
            };
        }
        return result;
    }

    if (type == "obs.highlightRect") {
        std::string label;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"x", L"y", L"width", L"height", L"label"}) ||
            payload.Lookup(L"x").ValueType() != JsonValueType::Number ||
            payload.Lookup(L"y").ValueType() != JsonValueType::Number ||
            payload.Lookup(L"width").ValueType() != JsonValueType::Number ||
            payload.Lookup(L"height").ValueType() != JsonValueType::Number ||
            !TryGetBoundedString(payload, L"label", 0, 96, label)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "obs.highlightRect requires x, y, width, height, label.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.obsHighlightRectCommand = ObsHighlightRectCommand{
            .rectPx =
                RectPx{
                    .x = static_cast<std::int32_t>(std::lround(payload.GetNamedNumber(L"x"))),
                    .y = static_cast<std::int32_t>(std::lround(payload.GetNamedNumber(L"y"))),
                    .width = static_cast<std::int32_t>(std::lround(payload.GetNamedNumber(L"width"))),
                    .height = static_cast<std::int32_t>(std::lround(payload.GetNamedNumber(L"height"))),
                },
            .label = std::move(label),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "setup.getStatus") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "setup.getStatus takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.setupGetStatusCommand = SetupGetStatusCommand{.requestId = requestId, .correlationId = correlationId};
        return result;
    }

    if (type == "setup.complete") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "setup.complete takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.setupCompleteCommand = SetupCompleteCommand{.requestId = requestId, .correlationId = correlationId};
        return result;
    }

    if (type == "models.pull") {
        std::string model;
        bool consent = false;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"model", L"consentConfirmed"}) ||
            !TryGetBoundedString(payload, L"model", 1, 128, model) ||
            !TryGetBool(payload, L"consentConfirmed", consent) ||
            !consent) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "models.pull requires model and explicit consentConfirmed=true.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.modelsPullCommand = ModelsPullCommand{
            .model = std::move(model),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "models.pullCancel") {
        std::string model;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"model"}) ||
            !TryGetBoundedString(payload, L"model", 1, 128, model)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "models.pullCancel requires model.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.modelsPullCancelCommand = ModelsPullCancelCommand{
            .model = std::move(model),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "models.delete") {
        std::string model;
        bool consent = false;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"model", L"consentConfirmed"}) ||
            !TryGetBoundedString(payload, L"model", 1, 128, model) ||
            !TryGetBool(payload, L"consentConfirmed", consent) ||
            !consent) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "models.delete requires model and explicit consentConfirmed=true.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.modelsDeleteCommand = ModelsDeleteCommand{
            .model = std::move(model),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "models.startService") {
        bool consent = false;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"consentConfirmed"}) ||
            !TryGetBool(payload, L"consentConfirmed", consent) ||
            !consent) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "models.startService requires explicit consentConfirmed=true.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.modelsStartServiceCommand = ModelsStartServiceCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "memory.list") {
        std::string query;
        const bool keysOk = HasOnlyAllowedKeys(payload, {}) || HasOnlyAllowedKeys(payload, {L"query"});
        if (kind != "request" || !keysOk) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "memory.list accepts optional query.");
        }
        if (payload.HasKey(L"query") && !TryGetBoundedString(payload, L"query", 0, 128, query)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "memory.list query must be <= 128 chars.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.memoryListCommand = MemoryListCommand{
            .query = std::move(query),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "memory.upsert") {
        std::string id;
        std::string category;
        std::string title;
        std::string content;
        const bool keysOk =
            HasOnlyAllowedKeys(payload, {L"category", L"title", L"content"}) ||
            HasOnlyAllowedKeys(payload, {L"id", L"category", L"title", L"content"});
        if (kind != "request" ||
            !keysOk ||
            !TryGetBoundedString(payload, L"category", 1, 32, category) ||
            !TryGetBoundedString(payload, L"title", 1, 160, title) ||
            !TryGetBoundedString(payload, L"content", 1, 4096, content)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "memory.upsert requires category, title, and content.");
        }
        if (payload.HasKey(L"id") && !TryGetBoundedString(payload, L"id", 0, 96, id)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "memory.upsert id invalid.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.memoryUpsertCommand = MemoryUpsertCommand{
            .id = std::move(id),
            .category = std::move(category),
            .title = std::move(title),
            .content = std::move(content),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "memory.delete") {
        std::string id;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"id"}) ||
            !TryGetBoundedString(payload, L"id", 1, 96, id)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "memory.delete requires id.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.memoryDeleteCommand = MemoryDeleteCommand{
            .id = std::move(id),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "memory.wipe") {
        bool confirm = false;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"confirmWipe"}) ||
            !TryGetBool(payload, L"confirmWipe", confirm) ||
            !confirm) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "memory.wipe requires explicit confirmWipe=true.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.memoryWipeCommand = MemoryWipeCommand{.requestId = requestId, .correlationId = correlationId};
        return result;
    }

    if (type == "memory.export") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "memory.export takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.memoryExportCommand = MemoryExportCommand{.requestId = requestId, .correlationId = correlationId};
        return result;
    }

    if (type == "diagnostics.export") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "diagnostics.export takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.diagnosticsExportCommand = DiagnosticsExportCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "notch.setAnchorMode") {
        std::string modeStr;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"anchorMode"}) ||
            !TryGetBoundedString(payload, L"anchorMode", 1, 32, modeStr)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "notch.setAnchorMode requires anchorMode.");
        }
        auto parsedMode = ParseAnchorMode(modeStr);
        if (!parsedMode.has_value()) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "Invalid anchorMode value.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.notchAnchorModeCommand = NotchAnchorModeCommand{
            .anchorMode = *parsedMode,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "chat.setScreenContext") {
        bool enabled = true;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"enabled"}) ||
            !TryGetBool(payload, L"enabled", enabled)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "chat.setScreenContext requires boolean enabled.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.chatScreenContextCommand = ChatScreenContextCommand{
            .enabled = enabled,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "chat.setDesktopControl") {
        bool enabled = false;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"enabled"}) ||
            !TryGetBool(payload, L"enabled", enabled)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "chat.setDesktopControl requires boolean enabled.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.chatDesktopControlCommand = ChatDesktopControlCommand{
            .enabled = enabled,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "desktopControl.stop") {
        std::string reason = "Stopped by user.";
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {L"reason"})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "desktopControl.stop requires reason.");
        }
        TryGetBoundedString(payload, L"reason", 0, 256, reason);
        BridgeDispatchResult result{};
        result.accepted = true;
        result.desktopControlStopCommand = DesktopControlStopCommand{
            .reason = std::move(reason),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.startCapture") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.startCapture takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceStartCaptureCommand = VoiceStartCaptureCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.stopCapture") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.stopCapture takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceStopCaptureCommand = VoiceStopCaptureCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.speak") {
        std::string text;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"text"}) ||
            !TryGetBoundedString(payload, L"text", 1, 8000, text)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.speak requires non-empty text.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceSpeakCommand = VoiceSpeakCommand{
            .text = std::move(text),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.stopSpeak") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.stopSpeak takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceStopSpeakCommand = VoiceStopSpeakCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.getConfig") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.getConfig takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceGetConfigCommand = VoiceGetConfigCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.configure") {
        if (kind != "request" ||
            !HasSubsetOfAllowedKeys(payload, {
                L"mode", L"personality", L"ttsModel", L"asrModel", L"voiceId",
                L"language", L"speed", L"volume", L"expressiveness",
                L"micSensitivity", L"bargeInSensitivity",
                L"inputDeviceId", L"outputDeviceId", L"muted",
                L"autoSpeakResponses", L"aecEnabled", L"noiseSuppressionEnabled"})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.configure contains unsupported fields.");
        }
        VoiceConfig cfg{};
        std::string s;
        if (TryGetBoundedString(payload, L"mode", 1, 32, s)) {
            cfg.mode = (s == "continuous") ? VoiceMode::Continuous : VoiceMode::PushToTalk;
        }
        if (TryGetBoundedString(payload, L"personality", 1, 32, s)) {
            cfg.personality = SpeechProcessor::PersonalityFromString(s);
        }
        if (TryGetBoundedString(payload, L"ttsModel", 1, 64, s)) cfg.ttsModel = s;
        if (TryGetBoundedString(payload, L"asrModel", 1, 64, s)) cfg.asrModel = s;
        if (TryGetBoundedString(payload, L"voiceId", 1, 64, s)) cfg.voiceId = s;
        if (TryGetBoundedString(payload, L"language", 1, 16, s)) cfg.language = s;
        if (payload.HasKey(L"speed") && payload.GetNamedValue(L"speed").ValueType() == JsonValueType::Number) {
            cfg.speed = static_cast<float>(std::clamp(payload.GetNamedNumber(L"speed"), 0.5, 2.0));
        }
        if (payload.HasKey(L"volume") && payload.GetNamedValue(L"volume").ValueType() == JsonValueType::Number) {
            cfg.volume = static_cast<float>(std::clamp(payload.GetNamedNumber(L"volume"), 0.0, 1.5));
        }
        if (payload.HasKey(L"expressiveness") && payload.GetNamedValue(L"expressiveness").ValueType() == JsonValueType::Number) {
            cfg.expressiveness = static_cast<float>(std::clamp(payload.GetNamedNumber(L"expressiveness"), 0.0, 1.0));
        }
        if (payload.HasKey(L"micSensitivity") && payload.GetNamedValue(L"micSensitivity").ValueType() == JsonValueType::Number) {
            cfg.micSensitivity = static_cast<float>(std::clamp(payload.GetNamedNumber(L"micSensitivity"), 0.1, 1.0));
        }
        if (payload.HasKey(L"bargeInSensitivity") && payload.GetNamedValue(L"bargeInSensitivity").ValueType() == JsonValueType::Number) {
            cfg.bargeInSensitivity = static_cast<float>(std::clamp(payload.GetNamedNumber(L"bargeInSensitivity"), 0.1, 1.0));
        }
        if (TryGetBoundedString(payload, L"inputDeviceId", 0, 256, s)) cfg.inputDeviceId = s;
        if (TryGetBoundedString(payload, L"outputDeviceId", 0, 256, s)) cfg.outputDeviceId = s;
        bool b = false;
        if (TryGetBool(payload, L"muted", b)) cfg.muted = b;
        if (TryGetBool(payload, L"autoSpeakResponses", b)) cfg.autoSpeakResponses = b;
        if (TryGetBool(payload, L"aecEnabled", b)) cfg.aecEnabled = b;
        if (TryGetBool(payload, L"noiseSuppressionEnabled", b)) cfg.noiseSuppressionEnabled = b;

        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceConfigureCommand = VoiceConfigureCommand{
            .config = std::move(cfg),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.listDevices") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.listDevices takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceListDevicesCommand = VoiceListDevicesCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.listModels") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.listModels takes an empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceListModelsCommand = VoiceListModelsCommand{
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.downloadModel") {
        std::string modelId;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"modelId"}) ||
            !TryGetBoundedString(payload, L"modelId", 1, 64, modelId)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.downloadModel requires modelId.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceDownloadModelCommand = VoiceDownloadModelCommand{
            .modelId = std::move(modelId),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.deleteModel") {
        std::string modelId;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"modelId"}) ||
            !TryGetBoundedString(payload, L"modelId", 1, 64, modelId)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.deleteModel requires modelId.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceDeleteModelCommand = VoiceDeleteModelCommand{
            .modelId = std::move(modelId),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.preview") {
        if (kind != "request" || !HasSubsetOfAllowedKeys(payload, {L"sampleText"})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.preview only accepts optional sampleText.");
        }
        std::string sampleText;
        TryGetBoundedString(payload, L"sampleText", 0, 512, sampleText);
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voicePreviewCommand = VoicePreviewCommand{
            .sampleText = std::move(sampleText),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "voice.setMuted") {
        bool muted = false;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"muted"}) ||
            !TryGetBool(payload, L"muted", muted)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "voice.setMuted requires boolean muted.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.voiceSetMutedCommand = VoiceSetMutedCommand{
            .muted = muted,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "schedule.list") {
        if (kind != "request" || !HasOnlyAllowedKeys(payload, {})) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "schedule.list expects empty payload.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.scheduleListCommand = ScheduleListCommand{.requestId = requestId, .correlationId = correlationId};
        return result;
    }

    if (type == "schedule.upsert") {
        std::string id, title, prompt;
        bool enabled = true;
        bool reqApp = true;
        if (kind != "request" ||
            !HasSubsetOfAllowedKeys(payload, {L"id", L"title", L"prompt", L"intervalMinutes", L"enabled", L"requireApprovalOnSensitive"}) ||
            !TryGetBoundedString(payload, L"title", 1, 120, title) ||
            !TryGetBoundedString(payload, L"prompt", 1, 2000, prompt) ||
            !payload.HasKey(L"intervalMinutes") ||
            payload.Lookup(L"intervalMinutes").ValueType() != JsonValueType::Number ||
            !std::isfinite(payload.GetNamedNumber(L"intervalMinutes"))) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "schedule.upsert requires title, prompt, intervalMinutes.");
        }
        if (payload.HasKey(L"id") && !TryGetBoundedString(payload, L"id", 0, 64, id)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "schedule.upsert id must be string <= 64 chars.");
        }
        if (payload.HasKey(L"enabled") && !TryGetBool(payload, L"enabled", enabled)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "schedule.upsert enabled must be boolean.");
        }
        if (payload.HasKey(L"requireApprovalOnSensitive") && !TryGetBool(payload, L"requireApprovalOnSensitive", reqApp)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "schedule.upsert requireApprovalOnSensitive must be boolean.");
        }
        const std::uint32_t mins = static_cast<std::uint32_t>(std::max(1.0, payload.GetNamedNumber(L"intervalMinutes")));
        BridgeDispatchResult result{};
        result.accepted = true;
        result.scheduleUpsertCommand = ScheduleUpsertCommand{
            .id = std::move(id),
            .title = std::move(title),
            .prompt = std::move(prompt),
            .intervalMinutes = ClampScheduleIntervalMinutes(mins),
            .enabled = enabled,
            .requireApprovalOnSensitive = reqApp,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "schedule.toggle") {
        std::string id;
        bool enabled = true;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"id", L"enabled"}) ||
            !TryGetBoundedString(payload, L"id", 1, 64, id) ||
            !TryGetBool(payload, L"enabled", enabled)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "schedule.toggle requires id and enabled.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.scheduleToggleCommand = ScheduleToggleCommand{
            .id = std::move(id),
            .enabled = enabled,
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "schedule.delete") {
        std::string id;
        if (kind != "request" ||
            !HasOnlyAllowedKeys(payload, {L"id"}) ||
            !TryGetBoundedString(payload, L"id", 1, 64, id)) {
            return Reject(requestId, correlationId, "INVALID_PAYLOAD", "schedule.delete requires id.");
        }
        BridgeDispatchResult result{};
        result.accepted = true;
        result.scheduleDeleteCommand = ScheduleDeleteCommand{
            .id = std::move(id),
            .requestId = requestId,
            .correlationId = correlationId,
        };
        return result;
    }

    if (type == "bridge.selfTestReport") {
        bool passed = false;
        bool nonceMatched = false;
        std::string detail;
        if (kind != "event" ||
            !HasOnlyAllowedKeys(payload, {L"passed", L"nonceMatched", L"detail"}) ||
            !TryGetBool(payload, L"passed", passed) ||
            !TryGetBool(payload, L"nonceMatched", nonceMatched) ||
            !TryGetBoundedString(payload, L"detail", 1, 256, detail)) {
            return Reject(
                requestId,
                correlationId,
                "INVALID_PAYLOAD",
                "bridge.selfTestReport requires kind='event', passed, nonceMatched, and detail.");
        }

        BridgeDispatchResult result{};
        result.accepted = true;
        result.selfTestReport = SelfTestReport{
            .passed = passed,
            .nonceMatched = nonceMatched,
            .detail = std::move(detail),
            .correlationId = correlationId,
        };
        return result;
    }

    return Reject(
        requestId,
        correlationId,
        "UNKNOWN_MESSAGE_TYPE",
        "Message type is not allowlisted by Klyro protocol v1.");
}

std::string BuildHostReadyEventJson(const RuntimeSystemInfo& hostInfo, bool selfTestMode) {
    JsonObject payload;
    payload.Insert(L"appVersion", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.appVersion)));
    payload.Insert(L"selfTestMode", JsonValue::CreateBooleanValue(selfTestMode));
    payload.Insert(L"offlineVirtualHost", JsonValue::CreateStringValue(kAllowedOriginExact));
    return winrt::to_string(
        MakeEnvelope("event", "host.ready", "evt_host_ready", "evt_host_ready", payload).Stringify());
}

std::string BuildAppStateResponseJson(
    std::string_view requestId,
    std::string_view correlationId,
    const RuntimeSystemInfo& hostInfo,
    const HostRuntimeState& runtimeState) {
    JsonObject payload;
    payload.Insert(L"appVersion", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.appVersion)));
    payload.Insert(L"osBuild", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.osBuild)));
    payload.Insert(L"arch", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.arch)));
    payload.Insert(L"deploymentMode", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.deploymentMode)));
    payload.Insert(L"nativeProcessId", JsonValue::CreateNumberValue(static_cast<double>(hostInfo.processId)));
    payload.Insert(
        L"notchState", JsonValue::CreateStringValue(winrt::to_hstring(NotchStateToString(runtimeState.notchState))));
    payload.Insert(
        L"anchorMode", JsonValue::CreateStringValue(winrt::to_hstring(AnchorModeToString(runtimeState.anchorMode))));
    payload.Insert(L"autoScreenContext", JsonValue::CreateBooleanValue(runtimeState.autoScreenContext));
    payload.Insert(L"desktopControlEnabled", JsonValue::CreateBooleanValue(runtimeState.desktopControlEnabled));
    {
        JsonObject dc;
        dc.Insert(L"enabled", JsonValue::CreateBooleanValue(runtimeState.desktopControl.enabled));
        dc.Insert(L"active", JsonValue::CreateBooleanValue(runtimeState.desktopControl.active));
        dc.Insert(L"approved", JsonValue::CreateBooleanValue(runtimeState.desktopControl.approved));
        dc.Insert(L"requiresFreshApproval", JsonValue::CreateBooleanValue(runtimeState.desktopControl.requiresFreshApproval));
        dc.Insert(L"sessionId", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.desktopControl.sessionId)));
        dc.Insert(L"goal", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.desktopControl.goal)));
        dc.Insert(L"targetApp", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.desktopControl.targetApp)));
        dc.Insert(L"targetHwnd", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.desktopControl.targetHwnd)));
        dc.Insert(L"targetDpi", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.desktopControl.targetDpi)));
        dc.Insert(L"lastStopReason", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.desktopControl.lastStopReason)));
        dc.Insert(L"queuedActionCount", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.desktopControl.queuedActionCount)));
        payload.Insert(L"desktopControl", dc);
    }
    payload.Insert(L"dpi", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.dpi)));
    payload.Insert(
        L"workAreaWidthDip", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.workAreaWidthDip)));
    payload.Insert(
        L"workAreaHeightDip", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.workAreaHeightDip)));
    payload.Insert(L"hotkeyShortcut", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.hotkeyDisplay)));
    payload.Insert(L"hotkeyRegistered", JsonValue::CreateBooleanValue(runtimeState.hotkeyRegistered));
    payload.Insert(L"hotkeyCollision", JsonValue::CreateBooleanValue(runtimeState.hotkeyCollision));
    payload.Insert(L"hotkeyMessage", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.hotkeyMessage)));
    payload.Insert(
        L"modelRuntimeStatus", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.modelRuntimeStatus)));
    payload.Insert(L"modelEndpoint", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.modelEndpoint)));
    payload.Insert(L"engineVersion", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.engineVersion)));
    payload.Insert(L"installedModels", SerializeModelsArray(runtimeState.installedModels));
    return winrt::to_string(
        MakeEnvelope("response", "app.state", requestId, correlationId, payload).Stringify());
}

std::string BuildNotchStateChangedJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const HostRuntimeState& runtimeState) {
    JsonObject payload;
    payload.Insert(
        L"state", JsonValue::CreateStringValue(winrt::to_hstring(NotchStateToString(runtimeState.notchState))));
    payload.Insert(
        L"anchorMode", JsonValue::CreateStringValue(winrt::to_hstring(AnchorModeToString(runtimeState.anchorMode))));
    payload.Insert(L"dpi", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.dpi)));
    payload.Insert(
        L"workAreaWidthDip", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.workAreaWidthDip)));
    payload.Insert(
        L"workAreaHeightDip", JsonValue::CreateNumberValue(static_cast<double>(runtimeState.workAreaHeightDip)));
    return winrt::to_string(MakeEnvelope(
                                isResponse ? "response" : "event",
                                "notch.stateChanged",
                                requestId,
                                correlationId,
                                payload)
                                .Stringify());
}

std::string BuildHotkeyStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const HostRuntimeState& runtimeState) {
    JsonObject payload;
    payload.Insert(L"shortcut", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.hotkeyDisplay)));
    payload.Insert(L"registered", JsonValue::CreateBooleanValue(runtimeState.hotkeyRegistered));
    payload.Insert(L"collisionDetected", JsonValue::CreateBooleanValue(runtimeState.hotkeyCollision));
    payload.Insert(L"message", JsonValue::CreateStringValue(winrt::to_hstring(runtimeState.hotkeyMessage)));
    return winrt::to_string(MakeEnvelope(
                                isResponse ? "response" : "event",
                                "hotkey.status",
                                requestId,
                                correlationId,
                                payload)
                                .Stringify());
}

std::string BuildModelsListJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const ModelHealthResult& health) {
    JsonObject payload;
    payload.Insert(
        L"status", JsonValue::CreateStringValue(winrt::to_hstring(ModelRuntimeStatusToString(health.status))));
    payload.Insert(L"endpoint", JsonValue::CreateStringValue(winrt::to_hstring(health.endpoint)));
    payload.Insert(L"engineVersion", JsonValue::CreateStringValue(winrt::to_hstring(health.engineVersion)));
    payload.Insert(L"message", JsonValue::CreateStringValue(winrt::to_hstring(health.message)));
    payload.Insert(L"models", SerializeModelsArray(health.models));
    return winrt::to_string(MakeEnvelope(
                                isResponse ? "response" : "event",
                                "models.list",
                                requestId,
                                correlationId,
                                payload)
                                .Stringify());
}

std::string BuildChatStartedJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view chatId,
    std::string_view model) {
    JsonObject payload;
    payload.Insert(L"chatId", JsonValue::CreateStringValue(winrt::to_hstring(chatId)));
    payload.Insert(L"model", JsonValue::CreateStringValue(winrt::to_hstring(model)));
    return winrt::to_string(
        MakeEnvelope("response", "chat.started", requestId, correlationId, payload).Stringify());
}

std::string BuildChatDeltaEventJson(
    std::string_view chatId,
    std::string_view model,
    std::string_view delta) {
    JsonObject payload;
    payload.Insert(L"chatId", JsonValue::CreateStringValue(winrt::to_hstring(chatId)));
    payload.Insert(L"model", JsonValue::CreateStringValue(winrt::to_hstring(model)));
    payload.Insert(L"delta", JsonValue::CreateStringValue(winrt::to_hstring(delta)));
    return winrt::to_string(
        MakeEnvelope("event", "chat.delta", "evt_chat_delta", chatId, payload).Stringify());
}

std::string BuildChatCompletedEventJson(
    std::string_view chatId,
    std::string_view model,
    std::uint32_t evalCount,
    std::uint64_t durationMs) {
    JsonObject payload;
    payload.Insert(L"chatId", JsonValue::CreateStringValue(winrt::to_hstring(chatId)));
    payload.Insert(L"model", JsonValue::CreateStringValue(winrt::to_hstring(model)));
    payload.Insert(L"evalCount", JsonValue::CreateNumberValue(static_cast<double>(evalCount)));
    payload.Insert(L"durationMs", JsonValue::CreateNumberValue(static_cast<double>(durationMs)));
    return winrt::to_string(
        MakeEnvelope("event", "chat.completed", "evt_chat_done", chatId, payload).Stringify());
}

std::string BuildChatCancelledJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    std::string_view chatId,
    std::string_view reason) {
    JsonObject payload;
    payload.Insert(L"chatId", JsonValue::CreateStringValue(winrt::to_hstring(chatId)));
    payload.Insert(L"reason", JsonValue::CreateStringValue(winrt::to_hstring(reason)));
    return winrt::to_string(MakeEnvelope(
                                isResponse ? "response" : "event",
                                "chat.cancelled",
                                requestId,
                                correlationId,
                                payload)
                                .Stringify());
}

std::string BuildChatErrorEventJson(
    std::string_view chatId,
    std::string_view code,
    std::string_view message) {
    JsonObject payload;
    payload.Insert(L"chatId", JsonValue::CreateStringValue(winrt::to_hstring(chatId)));
    payload.Insert(L"code", JsonValue::CreateStringValue(winrt::to_hstring(code)));
    payload.Insert(L"message", JsonValue::CreateStringValue(winrt::to_hstring(message)));
    return winrt::to_string(
        MakeEnvelope("event", "chat.error", "evt_chat_err", chatId, payload).Stringify());
}

std::string BuildBridgeErrorResponseJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view code,
    std::string_view message) {
    return MakeErrorResponseJson(requestId, correlationId, code, message);
}

std::string BuildObsWindowsJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<WindowInfo>& windows) {
    JsonArray arr;
    for (const WindowInfo& w : windows) {
        JsonObject obj;
        obj.Insert(L"hwnd", JsonValue::CreateStringValue(winrt::to_hstring(std::to_string(w.hwnd))));
        obj.Insert(L"pid", JsonValue::CreateNumberValue(static_cast<double>(w.pid)));
        obj.Insert(L"title", JsonValue::CreateStringValue(winrt::to_hstring(w.title)));
        obj.Insert(L"processName", JsonValue::CreateStringValue(winrt::to_hstring(w.processName)));
        obj.Insert(L"x", JsonValue::CreateNumberValue(static_cast<double>(w.rectPx.x)));
        obj.Insert(L"y", JsonValue::CreateNumberValue(static_cast<double>(w.rectPx.y)));
        obj.Insert(L"width", JsonValue::CreateNumberValue(static_cast<double>(w.rectPx.width)));
        obj.Insert(L"height", JsonValue::CreateNumberValue(static_cast<double>(w.rectPx.height)));
        obj.Insert(L"dpi", JsonValue::CreateNumberValue(static_cast<double>(w.dpi)));
        obj.Insert(L"isForeground", JsonValue::CreateBooleanValue(w.isForeground));
        arr.Append(obj);
    }
    JsonObject payload;
    payload.Insert(L"windows", arr);
    return winrt::to_string(MakeEnvelope("response", "obs.windows", requestId, correlationId, payload).Stringify());
}

std::string BuildObsTreeJson(
    std::string_view requestId,
    std::string_view correlationId,
    const UiaInspectResult& inspect) {
    JsonArray nodes;
    for (const UiaElementNode& n : inspect.nodes) {
        JsonObject obj;
        obj.Insert(L"automationId", JsonValue::CreateStringValue(winrt::to_hstring(n.automationId)));
        obj.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(n.name)));
        obj.Insert(L"controlType", JsonValue::CreateStringValue(winrt::to_hstring(n.controlType)));
        obj.Insert(L"x", JsonValue::CreateNumberValue(static_cast<double>(n.boundingRectPx.x)));
        obj.Insert(L"y", JsonValue::CreateNumberValue(static_cast<double>(n.boundingRectPx.y)));
        obj.Insert(L"width", JsonValue::CreateNumberValue(static_cast<double>(n.boundingRectPx.width)));
        obj.Insert(L"height", JsonValue::CreateNumberValue(static_cast<double>(n.boundingRectPx.height)));
        obj.Insert(L"depth", JsonValue::CreateNumberValue(static_cast<double>(n.depth)));
        obj.Insert(L"isEnabled", JsonValue::CreateBooleanValue(n.isEnabled));
        obj.Insert(L"isOffscreen", JsonValue::CreateBooleanValue(n.isOffscreen));
        obj.Insert(L"isPassword", JsonValue::CreateBooleanValue(n.isPassword));
        obj.Insert(L"somId", JsonValue::CreateNumberValue(static_cast<double>(n.somId)));
        obj.Insert(L"runtimeId", JsonValue::CreateStringValue(winrt::to_hstring(n.runtimeId)));
        obj.Insert(L"isSelected", JsonValue::CreateBooleanValue(n.isSelected));
        obj.Insert(L"isExpanded", JsonValue::CreateBooleanValue(n.isExpanded));
        if (n.toggleChecked.has_value()) {
            obj.Insert(L"toggleChecked", JsonValue::CreateBooleanValue(*n.toggleChecked));
        }
        if (!n.valuePreview.empty()) {
            obj.Insert(L"valuePreview", JsonValue::CreateStringValue(winrt::to_hstring(n.valuePreview)));
        }
        nodes.Append(obj);
    }
    JsonObject payload;
    payload.Insert(L"ok", JsonValue::CreateBooleanValue(inspect.ok));
    payload.Insert(L"hwnd", JsonValue::CreateStringValue(winrt::to_hstring(std::to_string(inspect.hwnd))));
    payload.Insert(L"windowTitle", JsonValue::CreateStringValue(winrt::to_hstring(inspect.windowTitle)));
    payload.Insert(L"dpi", JsonValue::CreateNumberValue(static_cast<double>(inspect.dpi)));
    payload.Insert(L"truncated", JsonValue::CreateBooleanValue(inspect.truncated));
    payload.Insert(L"errorCategory", JsonValue::CreateStringValue(winrt::to_hstring(inspect.errorCategory)));
    payload.Insert(L"errorDetail", JsonValue::CreateStringValue(winrt::to_hstring(inspect.errorDetail)));
    payload.Insert(L"nodes", nodes);
    return winrt::to_string(MakeEnvelope("response", "obs.tree", requestId, correlationId, payload).Stringify());
}

std::string BuildObsHighlightedJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool shown) {
    JsonObject payload;
    payload.Insert(L"shown", JsonValue::CreateBooleanValue(shown));
    return winrt::to_string(
        MakeEnvelope("response", "obs.highlighted", requestId, correlationId, payload).Stringify());
}

std::string BuildObsCapturedJson(
    std::string_view requestId,
    std::string_view correlationId,
    const WindowCaptureResult& capture) {
    JsonObject payload;
    payload.Insert(L"ok", JsonValue::CreateBooleanValue(capture.ok));
    payload.Insert(L"hwnd", JsonValue::CreateStringValue(winrt::to_hstring(std::to_string(capture.hwnd))));
    payload.Insert(L"originX", JsonValue::CreateNumberValue(static_cast<double>(capture.originX)));
    payload.Insert(L"originY", JsonValue::CreateNumberValue(static_cast<double>(capture.originY)));
    payload.Insert(L"physicalWidthPx", JsonValue::CreateNumberValue(static_cast<double>(capture.physicalWidthPx)));
    payload.Insert(L"physicalHeightPx", JsonValue::CreateNumberValue(static_cast<double>(capture.physicalHeightPx)));
    payload.Insert(L"widthPx", JsonValue::CreateNumberValue(static_cast<double>(capture.widthPx)));
    payload.Insert(L"heightPx", JsonValue::CreateNumberValue(static_cast<double>(capture.heightPx)));
    payload.Insert(L"dpi", JsonValue::CreateNumberValue(static_cast<double>(capture.dpi)));
    payload.Insert(L"usedDesktopFallback", JsonValue::CreateBooleanValue(capture.usedDesktopFallback));
    payload.Insert(L"capturedAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(capture.capturedAtUtc)));
    payload.Insert(L"pngBase64", JsonValue::CreateStringValue(winrt::to_hstring(capture.pngBase64)));
    payload.Insert(L"errorDetail", JsonValue::CreateStringValue(winrt::to_hstring(capture.errorDetail)));
    return winrt::to_string(MakeEnvelope("response", "obs.captured", requestId, correlationId, payload).Stringify());
}

std::string BuildTaskSnapshotJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const TaskQueueSnapshot& snapshot) {
    JsonArray tasksArr;
    for (const TaskRecord& t : snapshot.tasks) {
        JsonObject tObj;
        tObj.Insert(L"taskId", JsonValue::CreateStringValue(winrt::to_hstring(t.taskId)));
        tObj.Insert(L"prompt", JsonValue::CreateStringValue(winrt::to_hstring(t.prompt)));
        tObj.Insert(L"status", JsonValue::CreateStringValue(winrt::to_hstring(TaskStatusToString(t.status))));
        tObj.Insert(L"planSummary", JsonValue::CreateStringValue(winrt::to_hstring(t.planSummary)));
        tObj.Insert(L"verifiedSteps", JsonValue::CreateNumberValue(static_cast<double>(t.verifiedSteps)));
        tObj.Insert(L"totalSteps", JsonValue::CreateNumberValue(static_cast<double>(t.steps.size())));
        tObj.Insert(L"summaryMessage", JsonValue::CreateStringValue(winrt::to_hstring(t.summaryMessage)));
        tObj.Insert(L"createdAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(t.createdAtUtc)));

        JsonArray stepsArr;
        for (const TaskStep& s : t.steps) {
            JsonObject sObj;
            sObj.Insert(L"actionId", JsonValue::CreateStringValue(winrt::to_hstring(s.actionId)));
            sObj.Insert(L"operation", JsonValue::CreateStringValue(winrt::to_hstring(s.operation)));
            sObj.Insert(L"title", JsonValue::CreateStringValue(winrt::to_hstring(s.title)));
            sObj.Insert(L"targetApp", JsonValue::CreateStringValue(winrt::to_hstring(s.targetApp)));
            sObj.Insert(L"risk", JsonValue::CreateStringValue(winrt::to_hstring(RiskLevelToString(s.risk))));
            sObj.Insert(L"status", JsonValue::CreateStringValue(winrt::to_hstring(StepStatusToString(s.status))));
            sObj.Insert(L"evidence", JsonValue::CreateStringValue(winrt::to_hstring(s.evidence)));
            sObj.Insert(L"updatedAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(s.updatedAtUtc)));
            stepsArr.Append(sObj);
        }
        tObj.Insert(L"steps", stepsArr);

        if (t.pendingApproval.has_value()) {
            const ApprovalChallenge& c = *t.pendingApproval;
            JsonObject aObj;
            aObj.Insert(L"actionId", JsonValue::CreateStringValue(winrt::to_hstring(c.actionId)));
            aObj.Insert(L"taskId", JsonValue::CreateStringValue(winrt::to_hstring(c.taskId)));
            aObj.Insert(L"risk", JsonValue::CreateStringValue(winrt::to_hstring(RiskLevelToString(c.risk))));
            aObj.Insert(L"operation", JsonValue::CreateStringValue(winrt::to_hstring(c.operation)));
            aObj.Insert(L"targetApp", JsonValue::CreateStringValue(winrt::to_hstring(c.targetApp)));
            aObj.Insert(L"targetDetail", JsonValue::CreateStringValue(winrt::to_hstring(c.targetDetail)));
            aObj.Insert(L"sideEffectSummary", JsonValue::CreateStringValue(winrt::to_hstring(c.sideEffectSummary)));
            aObj.Insert(L"previewText", JsonValue::CreateStringValue(winrt::to_hstring(c.previewText)));
            aObj.Insert(L"previewDigest", JsonValue::CreateStringValue(winrt::to_hstring(c.previewDigest)));
            aObj.Insert(L"expiresAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(c.expiresAtUtc)));
            tObj.Insert(L"pendingApproval", aObj);
        } else {
            tObj.Insert(L"pendingApproval", JsonValue::CreateNullValue());
        }
        tasksArr.Append(tObj);
    }

    JsonObject payload;
    payload.Insert(L"activeTaskId", JsonValue::CreateStringValue(winrt::to_hstring(snapshot.activeTaskId)));
    payload.Insert(L"leaseEpoch", JsonValue::CreateNumberValue(static_cast<double>(snapshot.leaseEpoch)));
    payload.Insert(
        L"emergencyStopCount", JsonValue::CreateNumberValue(static_cast<double>(snapshot.emergencyStopCount)));
    payload.Insert(L"tasks", tasksArr);

    return winrt::to_string(
        MakeEnvelope(isResponse ? "response" : "event", "task.snapshot", requestId, correlationId, payload)
            .Stringify());
}

std::string BuildSetupStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const HardwareProfile& hw,
    const std::vector<ModelRecommendation>& recommendations,
    const ModelHealthResult& modelHealth,
    bool firstRunCompleted) {
    JsonObject hwObj;
    hwObj.Insert(L"cpuName", JsonValue::CreateStringValue(winrt::to_hstring(hw.cpuName)));
    hwObj.Insert(L"logicalCores", JsonValue::CreateNumberValue(static_cast<double>(hw.logicalCores)));
    hwObj.Insert(L"totalRamMb", JsonValue::CreateNumberValue(static_cast<double>(hw.totalRamMb)));
    hwObj.Insert(L"availableRamMb", JsonValue::CreateNumberValue(static_cast<double>(hw.availableRamMb)));
    hwObj.Insert(L"gpuName", JsonValue::CreateStringValue(winrt::to_hstring(hw.gpuName)));
    hwObj.Insert(L"dedicatedVramMb", JsonValue::CreateNumberValue(static_cast<double>(hw.dedicatedVramMb)));
    hwObj.Insert(L"hasDiscreteGpu", JsonValue::CreateBooleanValue(hw.hasDiscreteGpu));
    hwObj.Insert(L"freeDiskMb", JsonValue::CreateNumberValue(static_cast<double>(hw.freeDiskMb)));
    hwObj.Insert(L"hardwareTier", JsonValue::CreateStringValue(winrt::to_hstring(hw.hardwareTier)));
    hwObj.Insert(L"ollamaInstalled", JsonValue::CreateBooleanValue(hw.ollamaInstalled));
    hwObj.Insert(L"ollamaExecutablePath", JsonValue::CreateStringValue(winrt::to_hstring(hw.ollamaExecutablePath)));

    JsonArray recArr;
    for (const auto& rec : recommendations) {
        JsonObject r;
        r.Insert(L"tag", JsonValue::CreateStringValue(winrt::to_hstring(rec.tag)));
        r.Insert(L"displayName", JsonValue::CreateStringValue(winrt::to_hstring(rec.displayName)));
        r.Insert(L"estimatedDownloadGb", JsonValue::CreateNumberValue(rec.estimatedDownloadGb));
        r.Insert(L"recommended", JsonValue::CreateBooleanValue(rec.recommended));
        r.Insert(L"fitsHardware", JsonValue::CreateBooleanValue(rec.fitsHardware));
        r.Insert(L"diskSpaceSufficient", JsonValue::CreateBooleanValue(rec.diskSpaceSufficient));
        r.Insert(L"supportsVision", JsonValue::CreateBooleanValue(rec.supportsVision));
        r.Insert(L"supportsHebrew", JsonValue::CreateBooleanValue(rec.supportsHebrew));
        r.Insert(L"reason", JsonValue::CreateStringValue(winrt::to_hstring(rec.reason)));
        recArr.Append(r);
    }

    JsonObject payload;
    payload.Insert(L"hardware", hwObj);
    payload.Insert(L"recommendations", recArr);
    payload.Insert(
        L"modelRuntimeStatus",
        JsonValue::CreateStringValue(winrt::to_hstring(ModelRuntimeStatusToString(modelHealth.status))));
    payload.Insert(L"engineVersion", JsonValue::CreateStringValue(winrt::to_hstring(modelHealth.engineVersion)));
    payload.Insert(L"installedModels", SerializeModelsArray(modelHealth.models));
    payload.Insert(L"firstRunCompleted", JsonValue::CreateBooleanValue(firstRunCompleted));

    return winrt::to_string(
        MakeEnvelope(isResponse ? "response" : "event", "setup.status", requestId, correlationId, payload).Stringify());
}

std::string BuildModelsPullProgressJson(
    std::string_view model,
    std::string_view status,
    std::uint64_t completedBytes,
    std::uint64_t totalBytes,
    bool done,
    std::string_view error) {
    JsonObject payload;
    payload.Insert(L"model", JsonValue::CreateStringValue(winrt::to_hstring(model)));
    payload.Insert(L"status", JsonValue::CreateStringValue(winrt::to_hstring(status)));
    payload.Insert(L"completedBytes", JsonValue::CreateNumberValue(static_cast<double>(completedBytes)));
    payload.Insert(L"totalBytes", JsonValue::CreateNumberValue(static_cast<double>(totalBytes)));
    payload.Insert(L"done", JsonValue::CreateBooleanValue(done));
    payload.Insert(L"error", JsonValue::CreateStringValue(winrt::to_hstring(error)));
    return winrt::to_string(
        MakeEnvelope("event", "models.pullProgress", "evt_model_pull", model, payload).Stringify());
}

std::string BuildModelsActionResultJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view action,
    bool ok,
    std::string_view message) {
    JsonObject payload;
    payload.Insert(L"action", JsonValue::CreateStringValue(winrt::to_hstring(action)));
    payload.Insert(L"ok", JsonValue::CreateBooleanValue(ok));
    payload.Insert(L"message", JsonValue::CreateStringValue(winrt::to_hstring(message)));
    return winrt::to_string(
        MakeEnvelope("response", "models.actionResult", requestId, correlationId, payload).Stringify());
}

std::string BuildMemorySnapshotJson(
    std::string_view requestId,
    std::string_view correlationId,
    const MemorySnapshot& snapshot) {
    JsonArray arr;
    for (const auto& item : snapshot.items) {
        JsonObject o;
        o.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(item.id)));
        o.Insert(L"category", JsonValue::CreateStringValue(winrt::to_hstring(item.category)));
        o.Insert(L"title", JsonValue::CreateStringValue(winrt::to_hstring(item.title)));
        o.Insert(L"content", JsonValue::CreateStringValue(winrt::to_hstring(item.content)));
        o.Insert(L"createdAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(item.createdAtUtc)));
        o.Insert(L"updatedAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(item.updatedAtUtc)));
        arr.Append(o);
    }
    JsonObject payload;
    payload.Insert(L"items", arr);
    payload.Insert(L"totalCount", JsonValue::CreateNumberValue(static_cast<double>(snapshot.totalCount)));
    payload.Insert(L"recoveredFromCorruption", JsonValue::CreateBooleanValue(snapshot.recoveredFromCorruption));
    return winrt::to_string(
        MakeEnvelope("response", "memory.snapshot", requestId, correlationId, payload).Stringify());
}

std::string BuildMemoryExportedJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view json,
    std::uint32_t itemCount) {
    JsonObject payload;
    payload.Insert(L"json", JsonValue::CreateStringValue(winrt::to_hstring(json)));
    payload.Insert(L"itemCount", JsonValue::CreateNumberValue(static_cast<double>(itemCount)));
    return winrt::to_string(
        MakeEnvelope("response", "memory.exported", requestId, correlationId, payload).Stringify());
}

std::string BuildDiagnosticsExportedJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view json) {
    JsonObject payload;
    payload.Insert(L"json", JsonValue::CreateStringValue(winrt::to_hstring(json)));
    payload.Insert(L"scrubbed", JsonValue::CreateBooleanValue(true));
    return winrt::to_string(
        MakeEnvelope("response", "diagnostics.exported", requestId, correlationId, payload).Stringify());
}

std::string BuildVoiceStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const VoiceStatus& status) {
    JsonArray barsArr;
    for (float b : status.waveformBars) {
        barsArr.Append(JsonValue::CreateNumberValue(static_cast<double>(b)));
    }
    JsonObject payload;
    payload.Insert(L"capturing", JsonValue::CreateBooleanValue(status.capturing));
    payload.Insert(L"speaking", JsonValue::CreateBooleanValue(status.speaking));
    payload.Insert(L"asrAvailable", JsonValue::CreateBooleanValue(status.asrAvailable));
    payload.Insert(L"ttsAvailable", JsonValue::CreateBooleanValue(status.ttsAvailable));
    payload.Insert(L"workerRunning", JsonValue::CreateBooleanValue(status.workerRunning));
    payload.Insert(L"cudaAvailable", JsonValue::CreateBooleanValue(status.cudaAvailable));
    payload.Insert(L"muted", JsonValue::CreateBooleanValue(status.muted));
    payload.Insert(L"turnState", JsonValue::CreateStringValue(winrt::to_hstring(status.turnState)));
    payload.Insert(L"mode", JsonValue::CreateStringValue(winrt::to_hstring(status.mode)));
    payload.Insert(L"activeModel", JsonValue::CreateStringValue(winrt::to_hstring(status.activeModel)));
    payload.Insert(L"activeVoice", JsonValue::CreateStringValue(winrt::to_hstring(status.activeVoice)));
    payload.Insert(L"detectedLanguage", JsonValue::CreateStringValue(winrt::to_hstring(status.detectedLanguage)));
    payload.Insert(L"inputLevel", JsonValue::CreateNumberValue(static_cast<double>(status.inputLevel)));
    payload.Insert(L"outputLevel", JsonValue::CreateNumberValue(static_cast<double>(status.outputLevel)));
    payload.Insert(L"waveformBars", barsArr);
    payload.Insert(L"firstAudioMs", JsonValue::CreateNumberValue(static_cast<double>(status.firstAudioMs)));
    payload.Insert(L"asrLatencyMs", JsonValue::CreateNumberValue(static_cast<double>(status.asrLatencyMs)));
    payload.Insert(L"ttsRtf", JsonValue::CreateNumberValue(status.ttsRtf));
    payload.Insert(L"underrunCount", JsonValue::CreateNumberValue(static_cast<double>(status.underrunCount)));
    payload.Insert(L"detail", JsonValue::CreateStringValue(winrt::to_hstring(status.detail)));
    return winrt::to_string(
        MakeEnvelope(isResponse ? "response" : "event", "voice.status", requestId, correlationId, payload).Stringify());
}

std::string BuildVoiceTranscriptJson(
    std::string_view requestId,
    std::string_view correlationId,
    const VoiceTranscriptionResult& result) {
    JsonObject payload;
    payload.Insert(L"ok", JsonValue::CreateBooleanValue(result.ok));
    payload.Insert(L"text", JsonValue::CreateStringValue(winrt::to_hstring(result.text)));
    payload.Insert(L"language", JsonValue::CreateStringValue(winrt::to_hstring(result.language)));
    payload.Insert(L"latencyMs", JsonValue::CreateNumberValue(static_cast<double>(result.latencyMs)));
    payload.Insert(L"error", JsonValue::CreateStringValue(winrt::to_hstring(result.error)));
    return winrt::to_string(
        MakeEnvelope(requestId.starts_with("evt_") ? "event" : "response", "voice.transcript", requestId, correlationId, payload).Stringify());
}

std::string BuildVoiceConfigJson(
    std::string_view requestId,
    std::string_view correlationId,
    const VoiceConfig& config) {
    JsonObject payload;
    payload.Insert(L"mode", JsonValue::CreateStringValue(config.mode == VoiceMode::Continuous ? L"continuous" : L"push_to_talk"));
    payload.Insert(L"personality", JsonValue::CreateStringValue(winrt::to_hstring(SpeechProcessor::PersonalityToString(config.personality))));
    payload.Insert(L"ttsModel", JsonValue::CreateStringValue(winrt::to_hstring(config.ttsModel)));
    payload.Insert(L"asrModel", JsonValue::CreateStringValue(winrt::to_hstring(config.asrModel)));
    payload.Insert(L"voiceId", JsonValue::CreateStringValue(winrt::to_hstring(config.voiceId)));
    payload.Insert(L"language", JsonValue::CreateStringValue(winrt::to_hstring(config.language)));
    payload.Insert(L"speed", JsonValue::CreateNumberValue(static_cast<double>(config.speed)));
    payload.Insert(L"volume", JsonValue::CreateNumberValue(static_cast<double>(config.volume)));
    payload.Insert(L"expressiveness", JsonValue::CreateNumberValue(static_cast<double>(config.expressiveness)));
    payload.Insert(L"micSensitivity", JsonValue::CreateNumberValue(static_cast<double>(config.micSensitivity)));
    payload.Insert(L"bargeInSensitivity", JsonValue::CreateNumberValue(static_cast<double>(config.bargeInSensitivity)));
    payload.Insert(L"inputDeviceId", JsonValue::CreateStringValue(winrt::to_hstring(config.inputDeviceId)));
    payload.Insert(L"outputDeviceId", JsonValue::CreateStringValue(winrt::to_hstring(config.outputDeviceId)));
    payload.Insert(L"muted", JsonValue::CreateBooleanValue(config.muted));
    payload.Insert(L"autoSpeakResponses", JsonValue::CreateBooleanValue(config.autoSpeakResponses));
    payload.Insert(L"aecEnabled", JsonValue::CreateBooleanValue(config.aecEnabled));
    payload.Insert(L"noiseSuppressionEnabled", JsonValue::CreateBooleanValue(config.noiseSuppressionEnabled));
    return winrt::to_string(
        MakeEnvelope("response", "voice.config", requestId, correlationId, payload).Stringify());
}

std::string BuildVoiceDevicesJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<AudioDeviceInfo>& inputs,
    const std::vector<AudioDeviceInfo>& outputs) {
    auto serializeList = [](const std::vector<AudioDeviceInfo>& list) {
        JsonArray arr;
        for (const auto& d : list) {
            JsonObject o;
            o.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(d.id)));
            o.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(d.name)));
            o.Insert(L"isDefault", JsonValue::CreateBooleanValue(d.isDefault));
            o.Insert(L"isCapture", JsonValue::CreateBooleanValue(d.isCapture));
            arr.Append(o);
        }
        return arr;
    };
    JsonObject payload;
    payload.Insert(L"inputs", serializeList(inputs));
    payload.Insert(L"outputs", serializeList(outputs));
    return winrt::to_string(
        MakeEnvelope("response", "voice.devices", requestId, correlationId, payload).Stringify());
}

std::string BuildVoiceModelsJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<VoiceModelInfo>& models,
    const VoiceHardwareCapabilities& hw) {
    JsonArray arr;
    for (const auto& m : models) {
        JsonObject o;
        o.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(m.id)));
        o.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(m.name)));
        o.Insert(L"kind", JsonValue::CreateStringValue(winrt::to_hstring(m.kind)));
        o.Insert(L"license", JsonValue::CreateStringValue(winrt::to_hstring(m.license)));
        o.Insert(L"sizeMb", JsonValue::CreateNumberValue(static_cast<double>(m.sizeMb)));
        o.Insert(L"installed", JsonValue::CreateBooleanValue(m.installed));
        o.Insert(L"packageAvailable", JsonValue::CreateBooleanValue(m.packageAvailable));
        o.Insert(L"supportsSpeed", JsonValue::CreateBooleanValue(m.supportsSpeed));
        o.Insert(L"supportsExpressiveness", JsonValue::CreateBooleanValue(m.supportsExpressiveness));
        JsonArray langs;
        for (const auto& l : m.languages) {
            langs.Append(JsonValue::CreateStringValue(winrt::to_hstring(l)));
        }
        o.Insert(L"languages", langs);
        JsonArray voices;
        for (const auto& v : m.voices) {
            JsonObject vo;
            vo.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(v.id)));
            vo.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(v.name)));
            vo.Insert(L"lang", JsonValue::CreateStringValue(winrt::to_hstring(v.lang)));
            vo.Insert(L"gender", JsonValue::CreateStringValue(winrt::to_hstring(v.gender)));
            voices.Append(vo);
        }
        o.Insert(L"voices", voices);
        arr.Append(o);
    }
    JsonObject hwObj;
    hwObj.Insert(L"workerRunning", JsonValue::CreateBooleanValue(hw.workerRunning));
    hwObj.Insert(L"cudaAvailable", JsonValue::CreateBooleanValue(hw.cudaAvailable));
    hwObj.Insert(L"gpuName", JsonValue::CreateStringValue(winrt::to_hstring(hw.gpuName)));
    hwObj.Insert(L"vramTotalMb", JsonValue::CreateNumberValue(static_cast<double>(hw.vramTotalMb)));
    hwObj.Insert(L"vramFreeMb", JsonValue::CreateNumberValue(static_cast<double>(hw.vramFreeMb)));
    hwObj.Insert(L"cpuThreads", JsonValue::CreateNumberValue(static_cast<double>(hw.cpuThreads)));

    JsonObject payload;
    payload.Insert(L"hardware", hwObj);
    payload.Insert(L"models", arr);
    return winrt::to_string(
        MakeEnvelope("response", "voice.models", requestId, correlationId, payload).Stringify());
}

std::string BuildVoiceModelProgressJson(const VoiceModelProgress& progress) {
    JsonObject payload;
    payload.Insert(L"modelId", JsonValue::CreateStringValue(winrt::to_hstring(progress.modelId)));
    payload.Insert(L"percent", JsonValue::CreateNumberValue(static_cast<double>(progress.percent)));
    payload.Insert(L"stage", JsonValue::CreateStringValue(winrt::to_hstring(progress.stage)));
    return winrt::to_string(
        MakeEnvelope("event", "voice.modelProgress", "evt_voice_model_progress", "evt_voice_model_progress", payload).Stringify());
}

std::string BuildObsOcrResultJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::uint64_t hwnd,
    const OcrScreenResult& ocr) {
    JsonArray linesArr;
    for (const auto& line : ocr.lines) {
        JsonObject lo;
        lo.Insert(L"text", JsonValue::CreateStringValue(winrt::to_hstring(line.text)));
        lo.Insert(L"x", JsonValue::CreateNumberValue(static_cast<double>(line.boundingRectPx.x)));
        lo.Insert(L"y", JsonValue::CreateNumberValue(static_cast<double>(line.boundingRectPx.y)));
        lo.Insert(L"width", JsonValue::CreateNumberValue(static_cast<double>(line.boundingRectPx.width)));
        lo.Insert(L"height", JsonValue::CreateNumberValue(static_cast<double>(line.boundingRectPx.height)));
        linesArr.Append(lo);
    }
    JsonObject payload;
    payload.Insert(L"ok", JsonValue::CreateBooleanValue(ocr.ok));
    payload.Insert(L"hwnd", JsonValue::CreateStringValue(winrt::to_hstring(std::to_string(hwnd))));
    payload.Insert(L"languageTag", JsonValue::CreateStringValue(winrt::to_hstring(ocr.languageTag)));
    payload.Insert(L"fullText", JsonValue::CreateStringValue(winrt::to_hstring(ocr.fullText)));
    payload.Insert(L"errorDetail", JsonValue::CreateStringValue(winrt::to_hstring(ocr.errorDetail)));
    payload.Insert(L"lines", linesArr);
    return winrt::to_string(
        MakeEnvelope("response", "obs.ocrResult", requestId, correlationId, payload).Stringify());
}

std::string BuildScheduleSnapshotJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<ScheduleJob>& jobs) {
    JsonArray arr;
    for (const auto& j : jobs) {
        JsonObject o;
        o.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(j.id)));
        o.Insert(L"title", JsonValue::CreateStringValue(winrt::to_hstring(j.title)));
        o.Insert(L"prompt", JsonValue::CreateStringValue(winrt::to_hstring(j.prompt)));
        o.Insert(L"intervalMinutes", JsonValue::CreateNumberValue(static_cast<double>(j.intervalMinutes)));
        o.Insert(L"requireApprovalOnSensitive", JsonValue::CreateBooleanValue(j.requireApprovalOnSensitive));
        o.Insert(L"enabled", JsonValue::CreateBooleanValue(j.enabled));
        o.Insert(L"lastStatus", JsonValue::CreateStringValue(winrt::to_hstring(j.lastStatus)));
        o.Insert(L"lastMessage", JsonValue::CreateStringValue(winrt::to_hstring(j.lastMessage)));
        arr.Append(o);
    }
    JsonObject payload;
    payload.Insert(L"jobs", arr);
    return winrt::to_string(
        MakeEnvelope("response", "schedule.snapshot", requestId, correlationId, payload).Stringify());
}

std::string BuildSelfTestSummaryJson(
    const SelfTestReport& report,
    const RuntimeSystemInfo& hostInfo,
    bool offlineOriginVerified) {
    JsonObject summary;
    summary.Insert(L"passed", JsonValue::CreateBooleanValue(report.passed && offlineOriginVerified));
    summary.Insert(L"nonceMatched", JsonValue::CreateBooleanValue(report.nonceMatched));
    summary.Insert(L"offlineOriginVerified", JsonValue::CreateBooleanValue(offlineOriginVerified));
    summary.Insert(L"detail", JsonValue::CreateStringValue(winrt::to_hstring(report.detail)));
    summary.Insert(L"correlationId", JsonValue::CreateStringValue(winrt::to_hstring(report.correlationId)));
    summary.Insert(L"appVersion", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.appVersion)));
    summary.Insert(L"osBuild", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.osBuild)));
    summary.Insert(L"arch", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.arch)));
    summary.Insert(L"deploymentMode", JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.deploymentMode)));
    summary.Insert(L"nativeProcessId", JsonValue::CreateNumberValue(static_cast<double>(hostInfo.processId)));
    summary.Insert(L"completedAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(CurrentUtcIso8601())));
    return winrt::to_string(summary.Stringify());
}

std::string BuildDesktopControlStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const DesktopControlStatusSnapshot& status) {
    JsonObject payload;
    payload.Insert(L"enabled", JsonValue::CreateBooleanValue(status.enabled));
    payload.Insert(L"active", JsonValue::CreateBooleanValue(status.active));
    payload.Insert(L"approved", JsonValue::CreateBooleanValue(status.approved));
    payload.Insert(L"requiresFreshApproval", JsonValue::CreateBooleanValue(status.requiresFreshApproval));
    payload.Insert(L"sessionId", JsonValue::CreateStringValue(winrt::to_hstring(status.sessionId)));
    payload.Insert(L"goal", JsonValue::CreateStringValue(winrt::to_hstring(status.goal)));
    payload.Insert(L"targetApp", JsonValue::CreateStringValue(winrt::to_hstring(status.targetApp)));
    payload.Insert(L"targetHwnd", JsonValue::CreateNumberValue(static_cast<double>(status.targetHwnd)));
    payload.Insert(L"targetDpi", JsonValue::CreateNumberValue(static_cast<double>(status.targetDpi)));
    payload.Insert(L"lastStopReason", JsonValue::CreateStringValue(winrt::to_hstring(status.lastStopReason)));
    payload.Insert(L"queuedActionCount", JsonValue::CreateNumberValue(static_cast<double>(status.queuedActionCount)));
    return winrt::to_string(
        MakeEnvelope(isResponse ? "response" : "event", "desktopControl.status", requestId, correlationId, payload)
            .Stringify());
}

}  // namespace klyro::core
