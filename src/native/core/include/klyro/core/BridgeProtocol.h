#pragma once

#include "klyro/core/DesktopControlSession.h"
#include "klyro/core/HardwareProbe.h"
#include "klyro/core/MemoryStore.h"
#include "klyro/core/NotchGeometry.h"
#include "klyro/core/OcrEngine.h"
#include "klyro/core/OllamaClient.h"
#include "klyro/core/Scheduler.h"
#include "klyro/core/ScreenCapture.h"
#include "klyro/core/SystemInfo.h"
#include "klyro/core/TaskEngine.h"
#include "klyro/core/UiaAdapter.h"
#include "klyro/core/VoiceEngine.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

inline constexpr int kProtocolSchemaVersion = 1;
inline constexpr std::size_t kMaxBridgeMessageBytes = 64 * 1024;
inline constexpr std::size_t kMaxBridgeChatWithImagesBytes = 2 * 1024 * 1024;

struct SelfTestReport {
    bool passed{false};
    bool nonceMatched{false};
    std::string detail;
    std::string correlationId;
};

struct HostRuntimeState {
    NotchState notchState{NotchState::Collapsed};
    AnchorMode anchorMode{AnchorMode::TopNotch};
    bool autoScreenContext{true};
    bool desktopControlEnabled{false};
    DesktopControlStatusSnapshot desktopControl{};
    std::uint32_t dpi{96};
    std::int32_t workAreaWidthDip{1920};
    std::int32_t workAreaHeightDip{1040};
    std::string hotkeyDisplay{"Alt+Shift+K"};
    bool hotkeyRegistered{false};
    bool hotkeyCollision{false};
    std::string hotkeyMessage;
    std::string modelRuntimeStatus{"service_stopped"};
    std::string modelEndpoint{"http://127.0.0.1:11434"};
    std::string engineVersion;
    std::vector<InstalledModelInfo> installedModels;
};

struct NotchStateRequest {
    NotchState targetState{NotchState::Collapsed};
    std::int32_t expandedHeightDip{kNotchExpandedDefaultHeightDip};
    std::string requestId;
    std::string correlationId;
};

struct HotkeyChangeRequest {
    HotkeySpec spec{};
    std::string requestId;
    std::string correlationId;
};

struct ModelsRefreshRequest {
    std::string requestId;
    std::string correlationId;
};

struct ChatSendCommand {
    ChatStreamRequest request;
    std::string requestId;
    std::string correlationId;
};

struct ChatCancelCommand {
    std::string chatId;
    std::string requestId;
    std::string correlationId;
};

struct TaskSubmitCommand {
    std::string prompt;
    bool includeSensitiveStep{true};
    std::string requestId;
    std::string correlationId;
};

struct TaskApproveCommand {
    std::string taskId;
    std::string actionId;
    std::string previewDigest;
    ApprovalDecision decision{ApprovalDecision::Deny};
    std::string requestId;
    std::string correlationId;
};

struct TaskCancelCommand {
    std::string taskId;
    std::string reason;
    std::string requestId;
    std::string correlationId;
};

struct TaskEmergencyStopCommand {
    std::string reason;
    std::string requestId;
    std::string correlationId;
};

struct TaskListCommand {
    std::string requestId;
    std::string correlationId;
};

struct ObsListWindowsCommand {
    std::string requestId;
    std::string correlationId;
};

struct ObsInspectWindowCommand {
    std::uint64_t hwnd{0};
    std::string requestId;
    std::string correlationId;
};

struct ObsHighlightRectCommand {
    RectPx rectPx{};
    std::string label;
    std::string requestId;
    std::string correlationId;
};

struct ObsCaptureWindowCommand {
    std::uint64_t hwnd{0};
    std::string requestId;
    std::string correlationId;
};

struct ObsOcrWindowCommand {
    std::uint64_t hwnd{0};
    std::string requestId;
    std::string correlationId;
};

struct ScheduleListCommand {
    std::string requestId;
    std::string correlationId;
};

struct ScheduleUpsertCommand {
    std::string id;
    std::string title;
    std::string prompt;
    std::uint32_t intervalMinutes{60};
    bool enabled{true};
    bool requireApprovalOnSensitive{true};
    std::string requestId;
    std::string correlationId;
};

struct ScheduleToggleCommand {
    std::string id;
    bool enabled{true};
    std::string requestId;
    std::string correlationId;
};

struct ScheduleDeleteCommand {
    std::string id;
    std::string requestId;
    std::string correlationId;
};

struct SetupGetStatusCommand {
    std::string requestId;
    std::string correlationId;
};

struct SetupCompleteCommand {
    std::string requestId;
    std::string correlationId;
};

struct ModelsPullCommand {
    std::string model;
    std::string requestId;
    std::string correlationId;
};

struct ModelsPullCancelCommand {
    std::string model;
    std::string requestId;
    std::string correlationId;
};

struct ModelsDeleteCommand {
    std::string model;
    std::string requestId;
    std::string correlationId;
};

struct ModelsStartServiceCommand {
    std::string requestId;
    std::string correlationId;
};

struct MemoryListCommand {
    std::string query;
    std::string requestId;
    std::string correlationId;
};

struct MemoryUpsertCommand {
    std::string id;
    std::string category;
    std::string title;
    std::string content;
    std::string requestId;
    std::string correlationId;
};

struct MemoryDeleteCommand {
    std::string id;
    std::string requestId;
    std::string correlationId;
};

struct MemoryWipeCommand {
    std::string requestId;
    std::string correlationId;
};

struct MemoryExportCommand {
    std::string requestId;
    std::string correlationId;
};

struct DiagnosticsExportCommand {
    std::string requestId;
    std::string correlationId;
};

struct NotchAnchorModeCommand {
    AnchorMode anchorMode{AnchorMode::TopNotch};
    std::string requestId;
    std::string correlationId;
};

struct ChatScreenContextCommand {
    bool enabled{true};
    std::string requestId;
    std::string correlationId;
};

struct VoiceStartCaptureCommand {
    std::string requestId;
    std::string correlationId;
};

struct VoiceStopCaptureCommand {
    std::string requestId;
    std::string correlationId;
};

struct VoiceSpeakCommand {
    std::string text;
    std::string requestId;
    std::string correlationId;
};

struct VoiceStopSpeakCommand {
    std::string requestId;
    std::string correlationId;
};

struct VoiceConfigureCommand {
    VoiceConfig config;
    std::string requestId;
    std::string correlationId;
};

struct VoiceGetConfigCommand {
    std::string requestId;
    std::string correlationId;
};

struct VoiceListDevicesCommand {
    std::string requestId;
    std::string correlationId;
};

struct VoiceListModelsCommand {
    std::string requestId;
    std::string correlationId;
};

struct VoiceDownloadModelCommand {
    std::string modelId;
    std::string requestId;
    std::string correlationId;
};

struct VoiceDeleteModelCommand {
    std::string modelId;
    std::string requestId;
    std::string correlationId;
};

struct VoicePreviewCommand {
    std::string sampleText;
    std::string requestId;
    std::string correlationId;
};

struct VoiceSetMutedCommand {
    bool muted{false};
    std::string requestId;
    std::string correlationId;
};

struct ChatDesktopControlCommand {
    bool enabled{false};
    std::string requestId;
    std::string correlationId;
};

struct DesktopControlStopCommand {
    std::string reason;
    std::string requestId;
    std::string correlationId;
};

struct BridgeDispatchResult {
    bool accepted{false};
    std::string errorCode;
    std::optional<std::string> responseJson;
    std::optional<SelfTestReport> selfTestReport;
    std::optional<NotchStateRequest> notchRequest;
    std::optional<HotkeyChangeRequest> hotkeyRequest;
    std::optional<ModelsRefreshRequest> modelsRefreshRequest;
    std::optional<ChatSendCommand> chatSendCommand;
    std::optional<ChatCancelCommand> chatCancelCommand;
    std::optional<TaskSubmitCommand> taskSubmitCommand;
    std::optional<TaskApproveCommand> taskApproveCommand;
    std::optional<TaskCancelCommand> taskCancelCommand;
    std::optional<TaskEmergencyStopCommand> taskEmergencyStopCommand;
    std::optional<TaskListCommand> taskListCommand;
    std::optional<ObsListWindowsCommand> obsListWindowsCommand;
    std::optional<ObsInspectWindowCommand> obsInspectWindowCommand;
    std::optional<ObsHighlightRectCommand> obsHighlightRectCommand;
    std::optional<ObsCaptureWindowCommand> obsCaptureWindowCommand;
    std::optional<ObsOcrWindowCommand> obsOcrWindowCommand;
    std::optional<ScheduleListCommand> scheduleListCommand;
    std::optional<ScheduleUpsertCommand> scheduleUpsertCommand;
    std::optional<ScheduleToggleCommand> scheduleToggleCommand;
    std::optional<ScheduleDeleteCommand> scheduleDeleteCommand;
    std::optional<SetupGetStatusCommand> setupGetStatusCommand;
    std::optional<SetupCompleteCommand> setupCompleteCommand;
    std::optional<ModelsPullCommand> modelsPullCommand;
    std::optional<ModelsPullCancelCommand> modelsPullCancelCommand;
    std::optional<ModelsDeleteCommand> modelsDeleteCommand;
    std::optional<ModelsStartServiceCommand> modelsStartServiceCommand;
    std::optional<MemoryListCommand> memoryListCommand;
    std::optional<MemoryUpsertCommand> memoryUpsertCommand;
    std::optional<MemoryDeleteCommand> memoryDeleteCommand;
    std::optional<MemoryWipeCommand> memoryWipeCommand;
    std::optional<MemoryExportCommand> memoryExportCommand;
    std::optional<DiagnosticsExportCommand> diagnosticsExportCommand;
    std::optional<NotchAnchorModeCommand> notchAnchorModeCommand;
    std::optional<ChatScreenContextCommand> chatScreenContextCommand;
    std::optional<VoiceStartCaptureCommand> voiceStartCaptureCommand;
    std::optional<VoiceStopCaptureCommand> voiceStopCaptureCommand;
    std::optional<VoiceSpeakCommand> voiceSpeakCommand;
    std::optional<VoiceStopSpeakCommand> voiceStopSpeakCommand;
    std::optional<VoiceConfigureCommand> voiceConfigureCommand;
    std::optional<VoiceGetConfigCommand> voiceGetConfigCommand;
    std::optional<VoiceListDevicesCommand> voiceListDevicesCommand;
    std::optional<VoiceListModelsCommand> voiceListModelsCommand;
    std::optional<VoiceDownloadModelCommand> voiceDownloadModelCommand;
    std::optional<VoiceDeleteModelCommand> voiceDeleteModelCommand;
    std::optional<VoicePreviewCommand> voicePreviewCommand;
    std::optional<VoiceSetMutedCommand> voiceSetMutedCommand;
    std::optional<ChatDesktopControlCommand> chatDesktopControlCommand;
    std::optional<DesktopControlStopCommand> desktopControlStopCommand;
};

BridgeDispatchResult DispatchWebMessage(
    std::wstring_view sourceOrigin,
    std::string_view rawJsonUtf8,
    const RuntimeSystemInfo& hostInfo,
    const HostRuntimeState& runtimeState = {});

std::string BuildHostReadyEventJson(const RuntimeSystemInfo& hostInfo, bool selfTestMode);

std::string BuildAppStateResponseJson(
    std::string_view requestId,
    std::string_view correlationId,
    const RuntimeSystemInfo& hostInfo,
    const HostRuntimeState& runtimeState);

std::string BuildNotchStateChangedJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const HostRuntimeState& runtimeState);

std::string BuildHotkeyStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const HostRuntimeState& runtimeState);

std::string BuildModelsListJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const ModelHealthResult& health);

std::string BuildChatStartedJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view chatId,
    std::string_view model);

std::string BuildChatDeltaEventJson(
    std::string_view chatId,
    std::string_view model,
    std::string_view delta);

std::string BuildChatCompletedEventJson(
    std::string_view chatId,
    std::string_view model,
    std::uint32_t evalCount,
    std::uint64_t durationMs);

std::string BuildChatCancelledJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    std::string_view chatId,
    std::string_view reason);

std::string BuildChatErrorEventJson(
    std::string_view chatId,
    std::string_view code,
    std::string_view message);

std::string BuildTaskSnapshotJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const TaskQueueSnapshot& snapshot);

std::string BuildBridgeErrorResponseJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view code,
    std::string_view message);

std::string BuildObsWindowsJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<WindowInfo>& windows);

std::string BuildObsTreeJson(
    std::string_view requestId,
    std::string_view correlationId,
    const UiaInspectResult& inspect);

std::string BuildObsHighlightedJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool shown);

std::string BuildObsCapturedJson(
    std::string_view requestId,
    std::string_view correlationId,
    const WindowCaptureResult& capture);

std::string BuildObsOcrResultJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::uint64_t hwnd,
    const OcrScreenResult& ocr);

std::string BuildScheduleSnapshotJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<ScheduleJob>& jobs);

std::string BuildSetupStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const HardwareProfile& hw,
    const std::vector<ModelRecommendation>& recommendations,
    const ModelHealthResult& modelHealth,
    bool firstRunCompleted);

std::string BuildModelsPullProgressJson(
    std::string_view model,
    std::string_view status,
    std::uint64_t completedBytes,
    std::uint64_t totalBytes,
    bool done,
    std::string_view error);

std::string BuildModelsActionResultJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view action,
    bool ok,
    std::string_view message);

std::string BuildMemorySnapshotJson(
    std::string_view requestId,
    std::string_view correlationId,
    const MemorySnapshot& snapshot);

std::string BuildMemoryExportedJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view json,
    std::uint32_t itemCount);

std::string BuildDiagnosticsExportedJson(
    std::string_view requestId,
    std::string_view correlationId,
    std::string_view json);

std::string BuildVoiceStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const VoiceStatus& status);

std::string BuildVoiceTranscriptJson(
    std::string_view requestId,
    std::string_view correlationId,
    const VoiceTranscriptionResult& result);

std::string BuildVoiceConfigJson(
    std::string_view requestId,
    std::string_view correlationId,
    const VoiceConfig& config);

std::string BuildVoiceDevicesJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<AudioDeviceInfo>& inputs,
    const std::vector<AudioDeviceInfo>& outputs);

std::string BuildVoiceModelsJson(
    std::string_view requestId,
    std::string_view correlationId,
    const std::vector<VoiceModelInfo>& models,
    const VoiceHardwareCapabilities& hw);

std::string BuildVoiceModelProgressJson(
    const VoiceModelProgress& progress);

std::string BuildDesktopControlStatusJson(
    std::string_view requestId,
    std::string_view correlationId,
    bool isResponse,
    const DesktopControlStatusSnapshot& status);

std::string BuildSelfTestSummaryJson(
    const SelfTestReport& report,
    const RuntimeSystemInfo& hostInfo,
    bool offlineOriginVerified);

}  // namespace klyro::core
