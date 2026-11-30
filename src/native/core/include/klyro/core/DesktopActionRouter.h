#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace klyro::core {

struct DesktopActionIntent {
    std::string tool;    // "open_app" | "open_url" | "click_control" | "click_at" | "type_text" | "press_key" | "scroll_window" | "observe_screen" | "create_discord_server" | "create_discord_channel" | "create_discord_role" | "create_discord_category"
    std::string target;  // app/url, control name, "x,y", text, key, or Discord target
    bool preferHebrew{false};
    std::uint64_t targetHwnd{0};  // optional pinned target window HWND for multi-step screen control
};

struct ScreenObservationContext {
    bool ok{false};
    std::uint64_t hwnd{0};
    std::uint32_t pid{0};
    std::string windowTitle;
    std::string processName;
    std::string pngBase64;
    std::string uiaSummaryText;
};

// Returns true if the tool performs UIA/mouse/keyboard screen control on an external window.
bool IsScreenControlTool(std::string_view tool) noexcept;

// Returns true if the prompt asks Klyro to inspect the active screen/window or take mouse/keyboard control.
bool PromptRequestsScreenControl(std::string_view promptUtf8);

// Returns true if the Ollama model name indicates multimodal image/vision support.
bool IsVisionCapableModelName(std::string_view modelName) noexcept;

// Captures the top active non-Klyro window (or preferredHwnd) in-memory PNG + live UIA element summary.
ScreenObservationContext CaptureActiveScreenContext(
    std::uint32_t selfProcessId,
    std::uint64_t preferredHwnd = 0);

struct DesktopActionResult {
    bool handled{false};
    bool ok{false};
    std::string summary;
};

// Pure helpers (unit-testable without launching external apps).
bool ContainsHebrewText(std::string_view utf8);
std::optional<DesktopActionIntent> ParseDirectDesktopIntent(std::string_view promptUtf8);
std::optional<DesktopActionIntent> ParseLlmActionTag(std::string_view assistantReplyUtf8);

// Executes a real bounded Windows 11 desktop action or multi-step UIA workflow.
DesktopActionResult ExecuteDesktopAction(
    const DesktopActionIntent& intent,
    std::uint32_t selfProcessId,
    const std::function<void(std::string_view progressLine)>& onProgress = nullptr,
    const std::function<void(std::uint64_t targetHwnd)>& onTargetWindowActive = nullptr);

}  // namespace klyro::core
