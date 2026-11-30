#pragma once

#include "klyro/core/InputDriver.h"
#include "klyro/core/NotchGeometry.h"
#include "klyro/core/ScreenCapture.h"
#include "klyro/core/UiaAdapter.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

struct DesktopControlStatusSnapshot {
    bool enabled{false};            // Off by default
    bool active{false};             // Session currently running
    bool approved{false};           // Explicit user approval granted for current session
    bool requiresFreshApproval{false};
    std::string sessionId;
    std::string goal;
    std::string targetApp;
    std::uint64_t targetHwnd{0};
    std::uint32_t targetPid{0};
    std::uint32_t targetDpi{96};
    std::string lastStopReason;
    std::size_t queuedActionCount{0};
};

struct DesktopToolReceipt {
    bool ok{false};
    bool cancelled{false};
    bool approvalRequired{false};
    bool focusChanged{false};
    bool ambiguousTarget{false};
    bool protectedBlocked{false};
    bool finalActionStopped{false};
    std::string errorCode;
    std::string errorDetail;
    std::string methodUsed;  // "uia" | "sendinput" | "capture" | "inspect"
    std::string summary;
    std::string verifiedReadBack;
    std::optional<RectPx> targetRectPx;
};

// Pure & Win32-enforced safety helpers (unit-testable directly).
bool IsDesktopControlTargetAllowed(std::string_view processName, std::string_view windowTitle) noexcept;
bool IsSecureDesktopActive() noexcept;
bool IsProcessElevatedByPid(std::uint32_t pid) noexcept;
bool IsProtectedPasswordText(std::string_view textUtf8) noexcept;
bool IsProtectedPaymentText(std::string_view textUtf8) noexcept;
bool IsFinalActionRequiringUser(
    std::string_view labelOrTargetUtf8,
    std::string_view hotkeySpec = "",
    std::string_view actionType = "") noexcept;
std::string WrapUntrustedScreenData(std::string_view rawTextUtf8);

std::uint32_t QueryWindowDpi(std::uint64_t hwndValue) noexcept;
std::int32_t ScaleLogicalToPhysicalPx(std::int32_t logicalDip, std::uint32_t dpi) noexcept;
std::int32_t ScalePhysicalToLogicalDip(std::int32_t physicalPx, std::uint32_t dpi) noexcept;

// Separate local tool layer for user-approved Windows desktop control.
// Enforces feature-off-by-default, explicit approval, Escape/Stop revocation,
// foreground window & DPI rechecks, ambiguity rejection, UIA-first execution,
// and protected target/action blocking in the tool layer itself.
class DesktopControlSession {
public:
    DesktopControlSession() = default;

    // Off by default; disabling immediately stops and revokes any active approval.
    void SetEnabled(bool enabled);
    bool IsEnabled() const noexcept;

    // Grants explicit approval for a specific goal and target window.
    DesktopToolReceipt GrantApproval(
        std::string sessionId,
        std::string goal,
        std::string targetApp,
        std::uint64_t targetHwnd,
        std::uint32_t targetPid);

    // Immediately stops the session, clears queued actions, and requires fresh approval to resume.
    void EmergencyStopAndRevoke(std::string_view reason);

    // Marks the current session as finished cleanly (without leaving stale approval).
    void EndSession(std::string_view reason = "");

    // Queued action tracking (cleared immediately on Escape / Stop).
    void EnqueuePlannedAction(std::string actionSummary);
    void ClearQueuedActions();
    std::size_t QueuedActionCount() const noexcept;

    DesktopControlStatusSnapshot GetStatus() const;

    // Tool-layer operations:
    DesktopToolReceipt CaptureSelectedWindow(WindowCaptureResult& outCapture);
    DesktopToolReceipt InspectAccessibleControls(UiaInspectResult& outInspect);
    DesktopToolReceipt ResolveUniqueControl(
        std::string_view selectorNameOrId,
        UiaElementNode& outNode);

    DesktopToolReceipt ClickControl(
        std::string_view selectorNameOrId,
        std::atomic<bool>& cancelFlag,
        bool preferUia = true);

    DesktopToolReceipt ClickCoordinates(
        std::int32_t xPx,
        std::int32_t yPx,
        MouseButton button,
        std::atomic<bool>& cancelFlag);

    DesktopToolReceipt ScrollTarget(
        std::string_view direction,
        int amount,
        std::atomic<bool>& cancelFlag);

    DesktopToolReceipt TypeText(
        std::string_view textUtf8,
        std::string_view optionalSelector,
        std::atomic<bool>& cancelFlag,
        bool preferUiaValuePattern = false);

    // Validates foreground window, PID, geometry, DPI, elevation, and secure desktop before acting.
    DesktopToolReceipt VerifyForegroundAndTarget(bool requireApproval = true);

private:
    mutable std::mutex m_mutex;
    std::atomic<bool> m_stopRequested{false};
    DesktopControlStatusSnapshot m_status{};
    RectPx m_targetRectPx{};
    std::deque<std::string> m_queuedActions;
};

}  // namespace klyro::core
