#pragma once

// Unified Desktop & Local Workspace Agent Orchestrator.
// Combines hierarchical Host/App focus tracking (microsoft/UFO, MIT), Set-of-Mark & StuckType
// reflection (screen-use, MIT), RetryPolicy & MutationGate safety (windows-computer-use-mcp, MIT),
// multi-format UI-TARS action parsing (Apache-2.0), native Windows.Media.Ocr, FileBroker,
// ProcessBroker, and supervised stdio McpBroker strictly under Klyro's fail-closed TaskEngine.

#include "klyro/core/ActionParser.h"
#include "klyro/core/DesktopControlSession.h"
#include "klyro/core/HardwareProbe.h"
#include "klyro/core/McpBroker.h"
#include "klyro/core/MemoryStore.h"
#include "klyro/core/OllamaClient.h"
#include "klyro/core/TaskEngine.h"
#include "klyro/core/UiaAdapter.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

enum class AgentStuckType {
    None,
    NoEffect,
    RepeatLoop,
    ConsecutiveFailures,
    NoElements,
    PopupDetected,
};

struct AgentRunConfig {
    std::uint32_t selfProcessId{0};
    std::filesystem::path workspaceRoot;
    MemoryStore* memoryStore{nullptr};
    int maxSteps{15};
    int maxConsecutiveFailures{4};
    int maxImagesInContext{2};
    bool enableScreenObservation{true};
    bool desktopControlEnabled{false};
    DesktopControlSession* desktopControlSession{nullptr};
    bool useToolsIfSupported{true};
};

struct AgentCallbacks {
    std::function<void(std::string_view delta)> onTextDelta;
    std::function<void(const TaskQueueSnapshot&)> onTaskSnapshot;
    std::function<void(const DesktopControlStatusSnapshot&)> onDesktopControlStatus;
    std::function<void(std::uint64_t hwnd, std::optional<RectPx> rect, std::string label)> onVisualTarget;
    std::function<void()> onVisualControlEnded;
};

struct AgentRunResult {
    bool completed{false};
    bool cancelled{false};
    bool deniedByPolicyOrUser{false};
    std::string taskId;
    std::string finalReply;
    std::string errorCode;
    std::string errorMessage;
    std::uint32_t evalCount{0};
    std::uint64_t durationMs{0};
};

// Pure helpers (unit-testable offline)
std::vector<std::string> BuildAgentOllamaToolsJson(const std::vector<McpToolDescriptor>& mcpTools = {});
std::string BuildAgentSystemPrompt(
    bool supportsNativeTools,
    bool supportsVision,
    const std::filesystem::path& workspaceRoot,
    bool preferHebrew);
bool PromptRequestsWorkspaceOrDesktopTask(std::string_view promptUtf8);
AgentStuckType DetectAgentStuckState(
    const std::vector<std::string>& actionSignatures,
    const std::vector<std::string>& uiFingerprints,
    int consecutiveFailures) noexcept;
std::string AgentStuckTypeToHint(AgentStuckType stuck) noexcept;

// Executes an autonomous computer-use or workspace task step-by-step under TaskEngine R0-R4 gating.
class AgentOrchestrator {
public:
    AgentOrchestrator(
        ILocalModelEngine& modelEngine,
        TaskEngine& taskEngine,
        McpBroker* mcpBroker,
        AgentRunConfig config = {});

    AgentRunResult RunTask(
        const ChatStreamRequest& baseRequest,
        const InstalledModelInfo& modelInfo,
        const HardwareProfile& hardware,
        std::atomic<bool>& cancelFlag,
        const AgentCallbacks& callbacks = {});

private:
    ILocalModelEngine& m_modelEngine;
    TaskEngine& m_taskEngine;
    McpBroker* m_mcpBroker{nullptr};
    AgentRunConfig m_config;
};

}  // namespace klyro::core
