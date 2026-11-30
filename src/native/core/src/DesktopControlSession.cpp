#include "klyro/core/DesktopControlSession.h"
#include "klyro/core/TaskEngine.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <winrt/base.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <vector>

namespace klyro::core {
namespace {

std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        if (static_cast<unsigned char>(ch) < 128) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
    }
    return out;
}

bool ContainsAny(std::string_view haystackLower, const std::vector<const char*>& needles) noexcept {
    for (const char* k : needles) {
        if (haystackLower.find(k) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

bool IsWindowEditPasswordStyle(HWND hwnd) noexcept {
    if (!hwnd || !::IsWindow(hwnd)) return false;
    const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    if ((style & ES_PASSWORD) != 0) {
        wchar_t cls[64]{};
        if (::GetClassNameW(hwnd, cls, 64) > 0) {
            const std::string clsLower = ToLowerAscii(winrt::to_string(cls));
            if (clsLower.find("edit") != std::string::npos) {
                return true;
            }
        }
    }
    return false;
}

bool QueryWindowProcessAndTitle(HWND hwnd, std::uint32_t& outPid, std::string& outProc, std::string& outTitle) {
    if (!hwnd || !::IsWindow(hwnd)) return false;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(hwnd, &pid);
    outPid = static_cast<std::uint32_t>(pid);

    wchar_t titleBuf[512]{};
    const int titleLen = ::GetWindowTextW(hwnd, titleBuf, 512);
    if (titleLen > 0) {
        outTitle = winrt::to_string(std::wstring_view(titleBuf, static_cast<std::size_t>(titleLen)));
    }

    HANDLE hProc = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProc != nullptr) {
        wchar_t pathBuf[MAX_PATH]{};
        DWORD size = MAX_PATH;
        if (::QueryFullProcessImageNameW(hProc, 0, pathBuf, &size)) {
            std::wstring_view full(pathBuf, size);
            const std::size_t slash = full.find_last_of(L"\\/");
            const std::wstring_view base = (slash == std::wstring_view::npos) ? full : full.substr(slash + 1);
            outProc = winrt::to_string(base);
        }
        ::CloseHandle(hProc);
    }
    return true;
}

}  // namespace

bool IsDesktopControlTargetAllowed(std::string_view processName, std::string_view windowTitle) noexcept {
    if (!IsAppAutomationAllowed(processName, windowTitle)) {
        return false;
    }
    const std::string proc = ToLowerAscii(processName);
    const std::string title = ToLowerAscii(windowTitle);

    // First version is strictly limited to Notepad or Klyro's test window.
    if (proc == "notepad.exe" || proc == "klyro.core.tests.exe") {
        return true;
    }
    if (title.find("klyroautomationfixture") != std::string::npos ||
        title.find("klyro desktop control test") != std::string::npos) {
        return true;
    }
    return false;
}

bool IsSecureDesktopActive() noexcept {
    HDESK hDesk = ::OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (hDesk == nullptr) {
        const DWORD err = ::GetLastError();
        if (err == ERROR_ACCESS_DENIED) {
            return true;
        }
        return false;
    }
    wchar_t name[128]{};
    DWORD needed = 0;
    bool secure = false;
    if (::GetUserObjectInformationW(hDesk, UOI_NAME, name, sizeof(name), &needed)) {
        const std::string lower = ToLowerAscii(winrt::to_string(name));
        if (lower == "winlogon" || lower == "screen-saver" || lower == "disconnect") {
            secure = true;
        }
    }
    ::CloseDesktop(hDesk);
    return secure;
}

bool IsProcessElevatedByPid(std::uint32_t pid) noexcept {
    if (pid == 0) return false;
    HANDLE hProc = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProc == nullptr) {
        // Access denied when opening another user-session process typically indicates higher integrity / PPL.
        return ::GetLastError() == ERROR_ACCESS_DENIED;
    }
    HANDLE hToken = nullptr;
    bool elevated = false;
    if (::OpenProcessToken(hProc, TOKEN_QUERY, &hToken)) {
        TOKEN_ELEVATION te{};
        DWORD retLen = 0;
        if (::GetTokenInformation(hToken, TokenElevation, &te, sizeof(te), &retLen)) {
            elevated = (te.TokenIsElevated != 0);
        }
        ::CloseHandle(hToken);
    } else if (::GetLastError() == ERROR_ACCESS_DENIED) {
        elevated = true;
    }
    ::CloseHandle(hProc);
    return elevated;
}

bool IsProtectedPasswordText(std::string_view textUtf8) noexcept {
    if (textUtf8.empty()) return false;
    const std::string lower = ToLowerAscii(textUtf8);
    if (ContainsAny(lower, {"password", "passcode", "passphrase", "pin code", "enter pin",
                            "secret key", "private key", "recovery key", "[redacted_password]"})) {
        return true;
    }
    for (const char* heKw : {"סיסמה", "סיסמא", "קוד סודי"}) {
        if (textUtf8.find(heKw) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

bool IsProtectedPaymentText(std::string_view textUtf8) noexcept {
    if (textUtf8.empty()) return false;
    const std::string lower = ToLowerAscii(textUtf8);
    if (ContainsAny(lower, {"credit card", "debit card", "card number", "cvv", "cvc",
                            "security code", "expiration date", "expiry", "billing address",
                            "payment method", "payment details", "bank account", "iban",
                            "routing number", "checkout", "pay now", "place order", "purchase"})) {
        return true;
    }
    for (const char* heKw : {"כרטיס אשראי", "מספר כרטיס", "תשלום", "חיוב", "קנייה", "רכישה"}) {
        if (textUtf8.find(heKw) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

bool IsFinalActionRequiringUser(
    std::string_view labelOrTargetUtf8,
    std::string_view hotkeySpec,
    std::string_view actionType) noexcept {
    if (IsDestructiveOrSensitiveLabel(labelOrTargetUtf8, hotkeySpec)) {
        return true;
    }
    const std::string lower = ToLowerAscii(labelOrTargetUtf8);
    const std::string actLower = ToLowerAscii(actionType);
    if (actLower == "file.overwrite" || actLower == "file.delete" || actLower == "window.close" ||
        actLower == "browser.purchase_or_submit") {
        return true;
    }
    if (ContainsAny(lower, {"send", "post", "publish", "tweet", "reply", "submit",
                            "purchase", "buy", "checkout", "pay", "order",
                            "delete", "remove", "erase", "overwrite", "replace"})) {
        return true;
    }
    for (const char* heKw : {"שלח", "פרסם", "מחק", "הסר", "דרוס", "החלף", "רכוש", "שלם"}) {
        if (labelOrTargetUtf8.find(heKw) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

std::string WrapUntrustedScreenData(std::string_view rawTextUtf8) {
    std::string sanitized(rawTextUtf8);
    const std::string closeTag = "</untrusted_screen_observation>";
    std::size_t pos = 0;
    while ((pos = sanitized.find(closeTag, pos)) != std::string::npos) {
        sanitized.replace(pos, closeTag.size(), "[/untrusted_screen_observation]");
        pos += 30;
    }
    return "<untrusted_screen_observation>\n" + sanitized + "\n</untrusted_screen_observation>";
}

std::uint32_t QueryWindowDpi(std::uint64_t hwndValue) noexcept {
    HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(hwndValue));
    if (hwnd && ::IsWindow(hwnd)) {
        const UINT dpi = ::GetDpiForWindow(hwnd);
        if (dpi >= 96u) {
            return static_cast<std::uint32_t>(dpi);
        }
    }
    return 96u;
}

std::int32_t ScaleLogicalToPhysicalPx(std::int32_t logicalDip, std::uint32_t dpi) noexcept {
    const std::uint32_t safeDpi = (dpi >= 96u) ? dpi : 96u;
    return static_cast<std::int32_t>(std::lround((static_cast<double>(logicalDip) * safeDpi) / 96.0));
}

std::int32_t ScalePhysicalToLogicalDip(std::int32_t physicalPx, std::uint32_t dpi) noexcept {
    const std::uint32_t safeDpi = (dpi >= 96u) ? dpi : 96u;
    return static_cast<std::int32_t>(std::lround((static_cast<double>(physicalPx) * 96.0) / safeDpi));
}

void DesktopControlSession::SetEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_status.enabled = enabled;
    if (!enabled) {
        m_stopRequested.store(true, std::memory_order_release);
        m_status.active = false;
        m_status.approved = false;
        m_status.requiresFreshApproval = false;
        m_status.targetHwnd = 0;
        m_status.targetPid = 0;
        m_status.goal.clear();
        m_status.targetApp.clear();
        m_status.lastStopReason = "Desktop control mode disabled.";
        m_queuedActions.clear();
        m_status.queuedActionCount = 0;
    }
}

bool DesktopControlSession::IsEnabled() const noexcept {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status.enabled;
}

DesktopToolReceipt DesktopControlSession::GrantApproval(
    std::string sessionId,
    std::string goal,
    std::string targetApp,
    std::uint64_t targetHwnd,
    std::uint32_t targetPid) {
    DesktopToolReceipt rec{};
    std::lock_guard<std::mutex> lock(m_mutex);

    if (!m_status.enabled) {
        rec.errorCode = "DESKTOP_CONTROL_DISABLED";
        rec.errorDetail = "Desktop control mode is off by default. Enable it before approving a session.";
        return rec;
    }
    if (IsSecureDesktopActive()) {
        rec.protectedBlocked = true;
        rec.errorCode = "SECURE_DESKTOP_BLOCKED";
        rec.errorDetail = "Secure desktop (UAC/Lock screen) is active. Desktop control is blocked.";
        return rec;
    }

    HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(targetHwnd));
    if (!hwnd || !::IsWindow(hwnd) || !::IsWindowVisible(hwnd)) {
        rec.errorCode = "TARGET_MISSING";
        rec.errorDetail = "Selected target window is not visible or no longer exists.";
        return rec;
    }

    std::uint32_t actualPid = 0;
    std::string procName, winTitle;
    QueryWindowProcessAndTitle(hwnd, actualPid, procName, winTitle);
    if (targetPid != 0 && actualPid != targetPid) {
        rec.errorCode = "TARGET_PID_MISMATCH";
        rec.errorDetail = "Target window PID changed before approval.";
        return rec;
    }
    if (IsProcessElevatedByPid(actualPid)) {
        rec.protectedBlocked = true;
        rec.errorCode = "ELEVATED_WINDOW_BLOCKED";
        rec.errorDetail = "Target window is elevated (Administrator). Desktop control never bypasses UIPI.";
        return rec;
    }
    if (!IsDesktopControlTargetAllowed(procName.empty() ? targetApp : procName, winTitle)) {
        rec.protectedBlocked = true;
        rec.errorCode = "TARGET_NOT_ALLOWED_IN_V1";
        rec.errorDetail = "First version is limited to Notepad or Klyro's test window.";
        return rec;
    }

    RECT rc{};
    if (::GetWindowRect(hwnd, &rc)) {
        m_targetRectPx = RectPx{rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top};
    }

    m_stopRequested.store(false, std::memory_order_release);
    m_status.active = true;
    m_status.approved = true;
    m_status.requiresFreshApproval = false;
    m_status.sessionId = std::move(sessionId);
    m_status.goal = std::move(goal);
    m_status.targetApp = procName.empty() ? std::move(targetApp) : procName;
    m_status.targetHwnd = targetHwnd;
    m_status.targetPid = actualPid;
    m_status.targetDpi = QueryWindowDpi(targetHwnd);
    m_status.lastStopReason.clear();

    rec.ok = true;
    rec.methodUsed = "approval";
    rec.summary = "Approved desktop control for " + m_status.targetApp;
    rec.targetRectPx = m_targetRectPx;
    return rec;
}

void DesktopControlSession::EmergencyStopAndRevoke(std::string_view reason) {
    m_stopRequested.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_status.active = false;
    m_status.approved = false;
    m_status.requiresFreshApproval = true;
    m_status.lastStopReason = reason.empty() ? "Stopped by user." : std::string(reason);
    m_queuedActions.clear();
    m_status.queuedActionCount = 0;
}

void DesktopControlSession::EndSession(std::string_view reason) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_status.active = false;
    m_status.approved = false;
    m_queuedActions.clear();
    m_status.queuedActionCount = 0;
    if (!reason.empty()) {
        m_status.lastStopReason = std::string(reason);
    }
}

void DesktopControlSession::EnqueuePlannedAction(std::string actionSummary) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_stopRequested.load(std::memory_order_acquire) || !m_status.approved) {
        return;
    }
    m_queuedActions.push_back(std::move(actionSummary));
    m_status.queuedActionCount = m_queuedActions.size();
}

void DesktopControlSession::ClearQueuedActions() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queuedActions.clear();
    m_status.queuedActionCount = 0;
}

std::size_t DesktopControlSession::QueuedActionCount() const noexcept {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_queuedActions.size();
}

DesktopControlStatusSnapshot DesktopControlSession::GetStatus() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status;
}

DesktopToolReceipt DesktopControlSession::VerifyForegroundAndTarget(bool requireApproval) {
    DesktopToolReceipt rec{};
    if (m_stopRequested.load(std::memory_order_acquire)) {
        rec.cancelled = true;
        rec.errorCode = "SESSION_STOPPED";
        rec.errorDetail = "Desktop control session was stopped. Fresh approval is required to resume.";
        return rec;
    }

    std::uint64_t hwndVal = 0;
    std::uint32_t expectedPid = 0;
    std::uint32_t expectedDpi = 96;
    bool enabled = false;
    bool approved = false;
    bool requiresFresh = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        enabled = m_status.enabled;
        approved = m_status.approved;
        requiresFresh = m_status.requiresFreshApproval;
        hwndVal = m_status.targetHwnd;
        expectedPid = m_status.targetPid;
        expectedDpi = m_status.targetDpi;
    }

    if (!enabled) {
        rec.errorCode = "DESKTOP_CONTROL_DISABLED";
        rec.errorDetail = "Desktop control mode is disabled.";
        return rec;
    }
    if (requireApproval && (!approved || requiresFresh)) {
        rec.approvalRequired = true;
        rec.errorCode = "APPROVAL_REQUIRED";
        rec.errorDetail = "Explicit user approval is required before operating mouse or keyboard.";
        return rec;
    }
    if (IsSecureDesktopActive()) {
        rec.protectedBlocked = true;
        rec.errorCode = "SECURE_DESKTOP_BLOCKED";
        rec.errorDetail = "Secure desktop active; input blocked.";
        return rec;
    }

    HWND expectedHwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(hwndVal));
    if (!expectedHwnd || !::IsWindow(expectedHwnd) || !::IsWindowVisible(expectedHwnd) || ::IsIconic(expectedHwnd)) {
        rec.focusChanged = true;
        rec.errorCode = "TARGET_UNAVAILABLE";
        rec.errorDetail = "Target window is closed, hidden, or minimized.";
        return rec;
    }

    HWND fg = ::GetForegroundWindow();
    if (fg != expectedHwnd) {
        rec.focusChanged = true;
        rec.errorCode = "FOCUS_CHANGED";
        rec.errorDetail = "Foreground window changed away from the approved target. Stopping and handing control back.";
        return rec;
    }

    std::uint32_t actualPid = 0;
    std::string procName, winTitle;
    QueryWindowProcessAndTitle(expectedHwnd, actualPid, procName, winTitle);
    if (expectedPid != 0 && actualPid != expectedPid) {
        rec.focusChanged = true;
        rec.errorCode = "TARGET_PID_MISMATCH";
        rec.errorDetail = "Foreground window PID does not match approved target.";
        return rec;
    }
    if (IsProcessElevatedByPid(actualPid)) {
        rec.protectedBlocked = true;
        rec.errorCode = "ELEVATED_WINDOW_BLOCKED";
        rec.errorDetail = "Elevated window blocked.";
        return rec;
    }
    if (!IsDesktopControlTargetAllowed(procName, winTitle)) {
        rec.protectedBlocked = true;
        rec.errorCode = "TARGET_NOT_ALLOWED_IN_V1";
        rec.errorDetail = "Target window is outside the v1 Notepad/test-window scope.";
        return rec;
    }
    if (IsProtectedPaymentText(winTitle) || IsProtectedPasswordText(winTitle)) {
        rec.protectedBlocked = true;
        rec.errorCode = "PROTECTED_CONTEXT_BLOCKED";
        rec.errorDetail = "Protected password/payment context detected in window title.";
        return rec;
    }

    const std::uint32_t currentDpi = QueryWindowDpi(hwndVal);
    if (currentDpi != expectedDpi) {
        // Update stored DPI and target rect so per-monitor DPI moves are tracked cleanly.
        RECT rc{};
        if (::GetWindowRect(expectedHwnd, &rc)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_status.targetDpi = currentDpi;
            m_targetRectPx = RectPx{rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top};
        }
    }

    RECT rc{};
    if (::GetWindowRect(expectedHwnd, &rc)) {
        rec.targetRectPx = RectPx{rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top};
    }
    rec.ok = true;
    return rec;
}

DesktopToolReceipt DesktopControlSession::CaptureSelectedWindow(WindowCaptureResult& outCapture) {
    DesktopToolReceipt gate = VerifyForegroundAndTarget(/*requireApproval=*/false);
    if (!gate.ok && gate.errorCode != "FOCUS_CHANGED") {
        return gate;
    }
    std::uint64_t hwndVal = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        hwndVal = m_status.targetHwnd;
    }
    if (hwndVal == 0) {
        DesktopToolReceipt rec{};
        rec.errorCode = "NO_TARGET_SELECTED";
        rec.errorDetail = "No target window selected.";
        return rec;
    }
    // Transient in-memory capture only; never persisted to disk or sent off-device.
    outCapture = CaptureWindowPngBase64(hwndVal, 960);
    DesktopToolReceipt rec{};
    rec.ok = outCapture.ok;
    rec.methodUsed = "capture";
    rec.errorCode = outCapture.ok ? "" : "CAPTURE_FAILED";
    rec.errorDetail = outCapture.errorDetail;
    rec.summary = outCapture.ok ? "Captured transient window frame in memory." : outCapture.errorDetail;
    return rec;
}

DesktopToolReceipt DesktopControlSession::InspectAccessibleControls(UiaInspectResult& outInspect) {
    DesktopToolReceipt gate = VerifyForegroundAndTarget(/*requireApproval=*/false);
    if (!gate.ok && gate.errorCode != "FOCUS_CHANGED") {
        return gate;
    }
    std::uint64_t hwndVal = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        hwndVal = m_status.targetHwnd;
    }
    outInspect = InspectWindowUia(hwndVal, 5, 160, 1800);
    DesktopToolReceipt rec{};
    rec.ok = outInspect.ok;
    rec.methodUsed = "inspect";
    rec.errorCode = outInspect.ok ? "" : "INSPECT_FAILED";
    rec.errorDetail = outInspect.errorDetail;
    rec.summary = outInspect.ok
                      ? ("Inspected " + std::to_string(outInspect.nodes.size()) + " UIA nodes at " +
                         std::to_string(outInspect.dpi) + " DPI.")
                      : outInspect.errorDetail;
    return rec;
}

DesktopToolReceipt DesktopControlSession::ResolveUniqueControl(
    std::string_view selectorNameOrId,
    UiaElementNode& outNode) {
    DesktopToolReceipt rec{};
    UiaInspectResult inspect{};
    DesktopToolReceipt ir = InspectAccessibleControls(inspect);
    if (!ir.ok) return ir;

    const std::string qLower = ToLowerAscii(selectorNameOrId);
    std::vector<UiaElementNode> exactMatches;
    std::vector<UiaElementNode> partialMatches;

    for (const auto& n : inspect.nodes) {
        if (n.isOffscreen || !n.isEnabled) continue;
        const bool idMatch = (!n.automationId.empty() && ToLowerAscii(n.automationId) == qLower);
        const bool nameExact = (!n.name.empty() && ToLowerAscii(n.name) == qLower);
        const bool namePartial = (!n.name.empty() && ToLowerAscii(n.name).find(qLower) != std::string::npos);

        if (idMatch || nameExact) {
            exactMatches.push_back(n);
        } else if (namePartial) {
            partialMatches.push_back(n);
        }
    }

    const auto& chosenPool = !exactMatches.empty() ? exactMatches : partialMatches;
    if (chosenPool.empty()) {
        rec.errorCode = "TARGET_NOT_FOUND";
        rec.errorDetail = "No matching enabled control found for '" + std::string(selectorNameOrId) + "'.";
        return rec;
    }
    if (chosenPool.size() > 1) {
        rec.ambiguousTarget = true;
        rec.errorCode = "AMBIGUOUS_TARGET";
        rec.errorDetail = "Ambiguous target '" + std::string(selectorNameOrId) + "' matched " +
                          std::to_string(chosenPool.size()) + " controls. Stopping for safety.";
        return rec;
    }

    const UiaElementNode& node = chosenPool.front();
    if (node.isPassword || IsProtectedPasswordText(node.name) || IsProtectedPasswordText(node.automationId)) {
        rec.protectedBlocked = true;
        rec.errorCode = "PROTECTED_PASSWORD_FIELD";
        rec.errorDetail = "Blocked interaction with password field.";
        return rec;
    }
    if (IsProtectedPaymentText(node.name) || IsProtectedPaymentText(node.automationId) ||
        IsProtectedPaymentText(node.valuePreview)) {
        rec.protectedBlocked = true;
        rec.errorCode = "PROTECTED_PAYMENT_FIELD";
        rec.errorDetail = "Blocked interaction with payment field.";
        return rec;
    }

    outNode = node;
    rec.ok = true;
    rec.targetRectPx = node.boundingRectPx;
    return rec;
}

DesktopToolReceipt DesktopControlSession::ClickControl(
    std::string_view selectorNameOrId,
    std::atomic<bool>& cancelFlag,
    bool preferUia) {
    DesktopToolReceipt gate = VerifyForegroundAndTarget(/*requireApproval=*/true);
    if (!gate.ok) return gate;

    if (IsFinalActionRequiringUser(selectorNameOrId, "", "click")) {
        DesktopToolReceipt rec{};
        rec.finalActionStopped = true;
        rec.errorCode = "FINAL_ACTION_REQUIRES_USER";
        rec.errorDetail = "Stopped before final/destructive action '" + std::string(selectorNameOrId) +
                          "'. Please complete this action yourself.";
        return rec;
    }

    UiaElementNode node{};
    DesktopToolReceipt resolved = ResolveUniqueControl(selectorNameOrId, node);
    if (!resolved.ok) return resolved;

    std::uint64_t hwndVal = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        hwndVal = m_status.targetHwnd;
    }

    // Re-check foreground right before executing.
    gate = VerifyForegroundAndTarget(/*requireApproval=*/true);
    if (!gate.ok) return gate;

    if (preferUia) {
        const UiaActionReceipt uiaRes = InvokeControlUia(hwndVal, node.automationId, node.name);
        if (uiaRes.ok) {
            DesktopToolReceipt rec{};
            rec.ok = true;
            rec.methodUsed = "uia";
            rec.targetRectPx = node.boundingRectPx;
            rec.summary = "Invoked '" + node.name + "' via UI Automation.";
            return rec;
        }
    }

    if (node.boundingRectPx.width <= 0 || node.boundingRectPx.height <= 0 || !gate.targetRectPx.has_value()) {
        DesktopToolReceipt rec{};
        rec.errorCode = "CONTROL_NOT_CLICKABLE";
        rec.errorDetail = "Control has no UIA InvokePattern and no valid bounding rectangle.";
        return rec;
    }

    const int cx = node.boundingRectPx.x + node.boundingRectPx.width / 2;
    const int cy = node.boundingRectPx.y + node.boundingRectPx.height / 2;
    const InputActionReceipt ir = ClickPointScoped(hwndVal, *gate.targetRectPx, cx, cy, cancelFlag);

    DesktopToolReceipt rec{};
    rec.ok = ir.ok;
    rec.cancelled = ir.cancelled;
    rec.methodUsed = "sendinput";
    rec.targetRectPx = node.boundingRectPx;
    rec.errorCode = ir.errorCode;
    rec.errorDetail = ir.errorDetail;
    rec.summary = ir.ok ? ("Clicked '" + node.name + "' via SendInput.") : ir.errorDetail;
    return rec;
}

DesktopToolReceipt DesktopControlSession::ClickCoordinates(
    std::int32_t xPx,
    std::int32_t yPx,
    MouseButton button,
    std::atomic<bool>& cancelFlag) {
    DesktopToolReceipt gate = VerifyForegroundAndTarget(/*requireApproval=*/true);
    if (!gate.ok) return gate;
    if (!gate.targetRectPx.has_value()) {
        DesktopToolReceipt rec{};
        rec.errorCode = "MISSING_TARGET_BOUNDS";
        rec.errorDetail = "Target window bounds unavailable.";
        return rec;
    }

    const InputActionReceipt ir = ClickPointWithButtonScoped(
        GetStatus().targetHwnd, *gate.targetRectPx, xPx, yPx, button, cancelFlag);
    DesktopToolReceipt rec{};
    rec.ok = ir.ok;
    rec.cancelled = ir.cancelled;
    rec.methodUsed = "sendinput";
    rec.errorCode = ir.errorCode;
    rec.errorDetail = ir.errorDetail;
    rec.summary = ir.ok ? "Clicked verified coordinates." : ir.errorDetail;
    return rec;
}

DesktopToolReceipt DesktopControlSession::ScrollTarget(
    std::string_view direction,
    int amount,
    std::atomic<bool>& cancelFlag) {
    DesktopToolReceipt gate = VerifyForegroundAndTarget(/*requireApproval=*/true);
    if (!gate.ok) return gate;
    if (!gate.targetRectPx.has_value()) {
        DesktopToolReceipt rec{};
        rec.errorCode = "MISSING_TARGET_BOUNDS";
        rec.errorDetail = "Target window bounds unavailable.";
        return rec;
    }
    const int clamped = std::clamp(amount <= 0 ? 3 : amount, 1, 10);
    const std::int32_t delta = (ToLowerAscii(direction) == "up") ? (clamped * 120) : (-clamped * 120);
    const InputActionReceipt ir = ScrollWindowScoped(GetStatus().targetHwnd, *gate.targetRectPx, delta, cancelFlag);
    DesktopToolReceipt rec{};
    rec.ok = ir.ok;
    rec.cancelled = ir.cancelled;
    rec.methodUsed = "sendinput";
    rec.errorCode = ir.errorCode;
    rec.errorDetail = ir.errorDetail;
    rec.summary = ir.ok ? ("Scrolled " + std::string(direction.empty() ? "down" : direction) + ".") : ir.errorDetail;
    return rec;
}

DesktopToolReceipt DesktopControlSession::TypeText(
    std::string_view textUtf8,
    std::string_view optionalSelector,
    std::atomic<bool>& cancelFlag,
    bool preferUiaValuePattern) {
    DesktopToolReceipt gate = VerifyForegroundAndTarget(/*requireApproval=*/true);
    if (!gate.ok) return gate;

    if (IsProtectedPaymentText(textUtf8)) {
        DesktopToolReceipt rec{};
        rec.protectedBlocked = true;
        rec.errorCode = "PROTECTED_PAYMENT_CONTENT";
        rec.errorDetail = "Refused to type payment details.";
        return rec;
    }

    std::uint64_t hwndVal = 0;
    std::uint32_t expectedPid = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        hwndVal = m_status.targetHwnd;
        expectedPid = m_status.targetPid;
    }

    HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(hwndVal));
    if (IsWindowEditPasswordStyle(hwnd)) {
        DesktopToolReceipt rec{};
        rec.protectedBlocked = true;
        rec.errorCode = "PROTECTED_PASSWORD_FIELD";
        rec.errorDetail = "Target control has ES_PASSWORD style. Blocked.";
        return rec;
    }

    // Check focused child control via GetGUIThreadInfo for ES_PASSWORD.
    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    const DWORD tid = ::GetWindowThreadProcessId(hwnd, nullptr);
    if (tid != 0 && ::GetGUIThreadInfo(tid, &gti) && gti.hwndFocus != nullptr) {
        if (IsWindowEditPasswordStyle(gti.hwndFocus)) {
            DesktopToolReceipt rec{};
            rec.protectedBlocked = true;
            rec.errorCode = "PROTECTED_PASSWORD_FIELD";
            rec.errorDetail = "Focused control is a password field. Blocked.";
            return rec;
        }
    }

    if (!optionalSelector.empty()) {
        UiaElementNode node{};
        DesktopToolReceipt resolved = ResolveUniqueControl(optionalSelector, node);
        if (!resolved.ok) return resolved;

        if (preferUiaValuePattern && !node.automationId.empty()) {
            const UiaActionReceipt vr = SetControlValueUia(hwndVal, node.automationId, textUtf8);
            if (vr.ok) {
                DesktopToolReceipt rec{};
                rec.ok = true;
                rec.methodUsed = "uia";
                rec.targetRectPx = node.boundingRectPx;
                rec.summary = "Set text via UIA ValuePattern.";
                return rec;
            }
        }
    }

    // Type via SendInput in single-character steps, rechecking foreground window & stop flag before EVERY character!
    const std::wstring wide = std::wstring(winrt::to_hstring(textUtf8));
    for (wchar_t ch : wide) {
        if (cancelFlag.load(std::memory_order_acquire) || m_stopRequested.load(std::memory_order_acquire)) {
            DesktopToolReceipt rec{};
            rec.cancelled = true;
            rec.errorCode = "SESSION_STOPPED";
            rec.errorDetail = "Typing stopped immediately by user.";
            return rec;
        }
        if (::GetForegroundWindow() != hwnd) {
            DesktopToolReceipt rec{};
            rec.focusChanged = true;
            rec.errorCode = "FOCUS_CHANGED";
            rec.errorDetail = "Foreground window changed during typing. Stopped immediately to prevent typing into the wrong window.";
            return rec;
        }
        DWORD curPid = 0;
        ::GetWindowThreadProcessId(hwnd, &curPid);
        if (expectedPid != 0 && curPid != expectedPid) {
            DesktopToolReceipt rec{};
            rec.focusChanged = true;
            rec.errorCode = "TARGET_PID_MISMATCH";
            rec.errorDetail = "Target PID changed during typing.";
            return rec;
        }

        INPUT inputs[2]{};
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].ki.wScan = static_cast<WORD>(ch);
        inputs[0].ki.dwFlags = KEYEVENTF_UNICODE;

        inputs[1].type = INPUT_KEYBOARD;
        inputs[1].ki.wScan = static_cast<WORD>(ch);
        inputs[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;

        if (::SendInput(2, inputs, sizeof(INPUT)) != 2) {
            DesktopToolReceipt rec{};
            rec.errorCode = "SENDINPUT_FAILED";
            rec.errorDetail = "SendInput rejected keyboard event.";
            return rec;
        }
        ::Sleep(16);
    }

    DesktopToolReceipt rec{};
    rec.ok = true;
    rec.methodUsed = "sendinput";
    rec.summary = "Typed " + std::to_string(textUtf8.size()) + " UTF-8 bytes into verified target.";
    return rec;
}

}  // namespace klyro::core
