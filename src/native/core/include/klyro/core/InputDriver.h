#pragma once

#include "klyro/core/NotchGeometry.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

namespace klyro::core {

struct InputActionReceipt {
    bool ok{false};
    bool cancelled{false};
    bool userInterferenceDetected{false};
    std::string errorCode;
    std::string errorDetail;
};

struct UserInputBaseline {
    std::int32_t cursorX{0};
    std::int32_t cursorY{0};
    std::uint32_t lastInputTick{0};
};

// Captures current cursor position & OS last-input tick to detect user interference.
UserInputBaseline CaptureUserInputBaseline() noexcept;
bool HasUserInterfered(const UserInputBaseline& baseline, std::int32_t tolerancePx = 24) noexcept;

// Verifies target HWND still exists, is visible, and matches observed geometry within tolerance.
bool VerifyWindowGeometryUnchanged(
    std::uint64_t hwndValue,
    const RectPx& expectedRectPx,
    std::int32_t tolerancePx = 4) noexcept;

// Focuses a window only after confirming HWND belongs to expectedPid.
InputActionReceipt FocusWindowSafely(std::uint64_t hwndValue, std::uint32_t expectedPid);

// Sends bounded Unicode text via SendInput (KEYEVENTF_UNICODE) with per-character cancellation.
InputActionReceipt TypeUnicodeTextScoped(
    std::uint64_t hwndValue,
    std::uint32_t expectedPid,
    std::string_view textUtf8,
    std::atomic<bool>& cancelFlag);

// Smoothly glides the cursor along a subtle eased quadratic Bezier arc like a human.
bool MoveMouseSmoothlyTo(
    std::int32_t targetXPx,
    std::int32_t targetYPx,
    std::uint32_t durationMs,
    std::atomic<bool>& cancelFlag);

// Clicks a verified point inside expectedRectPx after confirming no geometry drift.
InputActionReceipt ClickPointScoped(
    std::uint64_t hwndValue,
    const RectPx& expectedRectPx,
    std::int32_t xPx,
    std::int32_t yPx,
    std::atomic<bool>& cancelFlag);

// Scrolls vertically within verified window bounds.
InputActionReceipt ScrollWindowScoped(
    std::uint64_t hwndValue,
    const RectPx& expectedRectPx,
    std::int32_t wheelDelta,
    std::atomic<bool>& cancelFlag);

enum class MouseButton {
    Left,
    Right,
    Middle,
    DoubleLeft,
};

// Clicks using Left, Right (120ms hold for custom menus), Middle, or DoubleLeft button.
InputActionReceipt ClickPointWithButtonScoped(
    std::uint64_t hwndValue,
    const RectPx& expectedRectPx,
    std::int32_t xPx,
    std::int32_t yPx,
    MouseButton button,
    std::atomic<bool>& cancelFlag);

// Performs a smooth left-button drag from start to end inside virtual screen after geometry checks.
InputActionReceipt DragPointScoped(
    std::uint64_t hwndValue,
    const RectPx& expectedRectPx,
    std::int32_t startXPx,
    std::int32_t startYPx,
    std::int32_t endXPx,
    std::int32_t endYPx,
    std::uint32_t durationMs,
    std::atomic<bool>& cancelFlag);

// Parses a hotkey combination like "ctrl+s", "alt+tab", "win+e", "ctrl+shift+p" into Win32 VK codes.
std::optional<std::vector<std::uint16_t>> ParseHotkeySpec(std::string_view comboSpec);

// Focuses the verified window and dispatches a hotkey chord, always releasing modifiers cleanly.
InputActionReceipt PressHotkeyScoped(
    std::uint64_t hwndValue,
    std::uint32_t expectedPid,
    std::string_view comboSpec,
    std::atomic<bool>& cancelFlag);

}  // namespace klyro::core
