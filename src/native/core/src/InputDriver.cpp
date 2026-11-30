#include "klyro/core/InputDriver.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <winrt/base.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace klyro::core {
namespace {

bool VerifyWindowPid(HWND hwnd, std::uint32_t expectedPid) noexcept {
  if (!hwnd || !::IsWindow(hwnd) || !::IsWindowVisible(hwnd)) {
    return false;
  }
  if (expectedPid == 0) {
    return true;
  }
  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  return pid == expectedPid;
}

} // namespace

UserInputBaseline CaptureUserInputBaseline() noexcept {
  UserInputBaseline b{};
  POINT pt{};
  if (::GetCursorPos(&pt)) {
    b.cursorX = pt.x;
    b.cursorY = pt.y;
  }
  LASTINPUTINFO lii{};
  lii.cbSize = sizeof(lii);
  if (::GetLastInputInfo(&lii)) {
    b.lastInputTick = lii.dwTime;
  }
  return b;
}

bool HasUserInterfered(const UserInputBaseline &baseline,
                       std::int32_t tolerancePx) noexcept {
  POINT pt{};
  if (::GetCursorPos(&pt)) {
    if (std::abs(pt.x - baseline.cursorX) > tolerancePx ||
        std::abs(pt.y - baseline.cursorY) > tolerancePx) {
      return true;
    }
  }
  return false;
}

bool VerifyWindowGeometryUnchanged(std::uint64_t hwndValue,
                                   const RectPx &expectedRectPx,
                                   std::int32_t tolerancePx) noexcept {
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd) || !::IsWindowVisible(hwnd) ||
      ::IsIconic(hwnd)) {
    return false;
  }
  RECT rc{};
  if (!::GetWindowRect(hwnd, &rc)) {
    return false;
  }
  const std::int32_t w = rc.right - rc.left;
  const std::int32_t h = rc.bottom - rc.top;
  return std::abs(rc.left - expectedRectPx.x) <= tolerancePx &&
         std::abs(rc.top - expectedRectPx.y) <= tolerancePx &&
         std::abs(w - expectedRectPx.width) <= tolerancePx &&
         std::abs(h - expectedRectPx.height) <= tolerancePx;
}

InputActionReceipt FocusWindowSafely(std::uint64_t hwndValue,
                                     std::uint32_t expectedPid) {
  InputActionReceipt r{};
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!VerifyWindowPid(hwnd, expectedPid)) {
    r.errorCode = "TARGET_MISMATCH";
    r.errorDetail =
        "Target HWND is missing, hidden, or belongs to a different PID.";
    return r;
  }
  ::SetForegroundWindow(hwnd);
  r.ok = true;
  return r;
}

InputActionReceipt TypeUnicodeTextScoped(std::uint64_t hwndValue,
                                         std::uint32_t expectedPid,
                                         std::string_view textUtf8,
                                         std::atomic<bool> &cancelFlag) {
  InputActionReceipt r{};
  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!VerifyWindowPid(hwnd, expectedPid)) {
    r.errorCode = "TARGET_MISMATCH";
    r.errorDetail = "Target window identity check failed before typing.";
    return r;
  }

  const std::wstring wide = std::wstring(winrt::to_hstring(textUtf8));
  for (wchar_t ch : wide) {
    if (cancelFlag.load(std::memory_order_acquire)) {
      r.cancelled = true;
      return r;
    }
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wScan = static_cast<WORD>(ch);
    inputs[0].ki.dwFlags = KEYEVENTF_UNICODE;

    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wScan = static_cast<WORD>(ch);
    inputs[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;

    if (::SendInput(2, inputs, sizeof(INPUT)) != 2) {
      r.errorCode = "SENDINPUT_FAILED";
      r.errorDetail = "Windows SendInput rejected keyboard event (possibly "
                      "elevated target).";
      return r;
    }
    ::Sleep(22);
  }

  r.ok = true;
  return r;
}

bool MoveMouseSmoothlyTo(std::int32_t targetXPx, std::int32_t targetYPx,
                         std::uint32_t durationMs,
                         std::atomic<bool> &cancelFlag) {
  const int vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int vw = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int vh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (vw <= 1 || vh <= 1) {
    return false;
  }

  POINT start{};
  if (!::GetCursorPos(&start)) {
    start.x = targetXPx;
    start.y = targetYPx;
  }

  const double dx = static_cast<double>(targetXPx - start.x);
  const double dy = static_cast<double>(targetYPx - start.y);
  const double dist = std::hypot(dx, dy);
  if (dist < 2.0 || durationMs == 0) {
    INPUT mv{};
    mv.type = INPUT_MOUSE;
    mv.mi.dx = static_cast<LONG>(std::lround(((targetXPx - vx) * 65535.0) /
                                             static_cast<double>(vw - 1)));
    mv.mi.dy = static_cast<LONG>(std::lround(((targetYPx - vy) * 65535.0) /
                                             static_cast<double>(vh - 1)));
    mv.mi.dwFlags =
        MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    ::SendInput(1, &mv, sizeof(INPUT));
    return true;
  }

  // Subtle human-like quadratic Bezier arc perpendicular to the straight path.
  const double arcMag = (dist * 0.10 > 38.0) ? 38.0 : (dist * 0.10);
  const double perpX = (-dy / dist) * arcMag;
  const double perpY = (dx / dist) * arcMag;
  const double ctrlX =
      (static_cast<double>(start.x) + static_cast<double>(targetXPx)) * 0.5 +
      perpX;
  const double ctrlY =
      (static_cast<double>(start.y) + static_cast<double>(targetYPx)) * 0.5 +
      perpY;

  const int steps = static_cast<int>(durationMs / 10u);
  const int safeSteps = (steps < 8) ? 8 : (steps > 60 ? 60 : steps);

  for (int i = 1; i <= safeSteps; ++i) {
    if (cancelFlag.load(std::memory_order_acquire)) {
      return false;
    }
    const double u = static_cast<double>(i) / static_cast<double>(safeSteps);
    // Smooth ease-in-out cubic
    const double t = (u < 0.5) ? (4.0 * u * u * u)
                               : (1.0 - std::pow(-2.0 * u + 2.0, 3.0) / 2.0);
    const double inv = 1.0 - t;
    const double curX =
        inv * inv * start.x + 2.0 * inv * t * ctrlX + t * t * targetXPx;
    const double curY =
        inv * inv * start.y + 2.0 * inv * t * ctrlY + t * t * targetYPx;

    INPUT mv{};
    mv.type = INPUT_MOUSE;
    mv.mi.dx = static_cast<LONG>(
        std::lround(((curX - vx) * 65535.0) / static_cast<double>(vw - 1)));
    mv.mi.dy = static_cast<LONG>(
        std::lround(((curY - vy) * 65535.0) / static_cast<double>(vh - 1)));
    mv.mi.dwFlags =
        MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    ::SendInput(1, &mv, sizeof(INPUT));
    ::Sleep(10);
  }
  return true;
}

InputActionReceipt ClickPointWithButtonScoped(
    std::uint64_t hwndValue, const RectPx &expectedRectPx, std::int32_t xPx,
    std::int32_t yPx, MouseButton button, std::atomic<bool> &cancelFlag) {
  InputActionReceipt r{};
  if (cancelFlag.load(std::memory_order_acquire)) {
    r.cancelled = true;
    return r;
  }
  if (!VerifyWindowGeometryUnchanged(hwndValue, expectedRectPx)) {
    r.errorCode = "GEOMETRY_DRIFT";
    r.errorDetail = "Target window moved or resized since observation; "
                    "refusing stale coordinate click.";
    return r;
  }
  if (xPx < expectedRectPx.x ||
      xPx >= expectedRectPx.x + expectedRectPx.width ||
      yPx < expectedRectPx.y ||
      yPx >= expectedRectPx.y + expectedRectPx.height) {
    r.errorCode = "POINT_OUT_OF_BOUNDS";
    r.errorDetail = "Requested click coordinate lies outside verified target "
                    "window bounds.";
    return r;
  }

  if (!MoveMouseSmoothlyTo(xPx, yPx, 280, cancelFlag)) {
    r.cancelled = cancelFlag.load(std::memory_order_acquire);
    if (!r.cancelled)
      r.errorCode = "DISPLAY_METRICS_INVALID";
    return r;
  }

  const int vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int vw = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int vh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (vw <= 1 || vh <= 1) {
    r.errorCode = "DISPLAY_METRICS_INVALID";
    return r;
  }

  const LONG normX = static_cast<LONG>(
      std::lround(((xPx - vx) * 65535.0) / static_cast<double>(vw - 1)));
  const LONG normY = static_cast<LONG>(
      std::lround(((yPx - vy) * 65535.0) / static_cast<double>(vh - 1)));

  DWORD downFlag = MOUSEEVENTF_LEFTDOWN;
  DWORD upFlag = MOUSEEVENTF_LEFTUP;
  DWORD holdMs = 45;
  int clicks = 1;
  if (button == MouseButton::Right) {
    downFlag = MOUSEEVENTF_RIGHTDOWN;
    upFlag = MOUSEEVENTF_RIGHTUP;
    holdMs = 120; // screen-use pattern: 120ms hold ensures custom/Electron
                  // context menus open cleanly
  } else if (button == MouseButton::Middle) {
    downFlag = MOUSEEVENTF_MIDDLEDOWN;
    upFlag = MOUSEEVENTF_MIDDLEUP;
  } else if (button == MouseButton::DoubleLeft) {
    clicks = 2;
  }

  const DWORD baseFlags =
      MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
  for (int i = 0; i < clicks; ++i) {
    INPUT down{};
    down.type = INPUT_MOUSE;
    down.mi.dx = normX;
    down.mi.dy = normY;
    down.mi.dwFlags = baseFlags | downFlag;

    INPUT up{};
    up.type = INPUT_MOUSE;
    up.mi.dx = normX;
    up.mi.dy = normY;
    up.mi.dwFlags = baseFlags | upFlag;

    if (::SendInput(1, &down, sizeof(INPUT)) != 1) {
      r.errorCode = "SENDINPUT_FAILED";
      r.errorDetail = "Mouse down failed.";
      return r;
    }
    ::Sleep(holdMs);
    ::SendInput(1, &up, sizeof(INPUT));
    if (i + 1 < clicks)
      ::Sleep(45);
  }

  if (cancelFlag.load(std::memory_order_acquire)) {
    r.cancelled = true;
    return r;
  }
  r.ok = true;
  return r;
}

InputActionReceipt ClickPointScoped(std::uint64_t hwndValue,
                                    const RectPx &expectedRectPx,
                                    std::int32_t xPx, std::int32_t yPx,
                                    std::atomic<bool> &cancelFlag) {
  return ClickPointWithButtonScoped(hwndValue, expectedRectPx, xPx, yPx,
                                    MouseButton::Left, cancelFlag);
}

InputActionReceipt DragPointScoped(std::uint64_t hwndValue,
                                   const RectPx &expectedRectPx,
                                   std::int32_t startXPx, std::int32_t startYPx,
                                   std::int32_t endXPx, std::int32_t endYPx,
                                   std::uint32_t durationMs,
                                   std::atomic<bool> &cancelFlag) {
  InputActionReceipt r{};
  if (cancelFlag.load(std::memory_order_acquire)) {
    r.cancelled = true;
    return r;
  }
  if (!VerifyWindowGeometryUnchanged(hwndValue, expectedRectPx)) {
    r.errorCode = "GEOMETRY_DRIFT";
    r.errorDetail = "Target window moved or resized before drag.";
    return r;
  }
  if (startXPx < expectedRectPx.x ||
      startXPx >= expectedRectPx.x + expectedRectPx.width ||
      startYPx < expectedRectPx.y ||
      startYPx >= expectedRectPx.y + expectedRectPx.height) {
    r.errorCode = "POINT_OUT_OF_BOUNDS";
    r.errorDetail = "Drag start point lies outside target window bounds.";
    return r;
  }

  if (!MoveMouseSmoothlyTo(startXPx, startYPx, 220, cancelFlag)) {
    r.cancelled = cancelFlag.load(std::memory_order_acquire);
    if (!r.cancelled)
      r.errorCode = "DISPLAY_METRICS_INVALID";
    return r;
  }

  const int vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int vw = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int vh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (vw <= 1 || vh <= 1) {
    r.errorCode = "DISPLAY_METRICS_INVALID";
    return r;
  }

  auto toAbsX = [vx, vw](double px) -> LONG {
    return static_cast<LONG>(
        std::lround(((px - vx) * 65535.0) / static_cast<double>(vw - 1)));
  };
  auto toAbsY = [vy, vh](double py) -> LONG {
    return static_cast<LONG>(
        std::lround(((py - vy) * 65535.0) / static_cast<double>(vh - 1)));
  };

  INPUT down{};
  down.type = INPUT_MOUSE;
  down.mi.dx = toAbsX(startXPx);
  down.mi.dy = toAbsY(startYPx);
  down.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE |
                    MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_LEFTDOWN;
  if (::SendInput(1, &down, sizeof(INPUT)) != 1) {
    r.errorCode = "SENDINPUT_FAILED";
    return r;
  }
  ::Sleep(45);

  const UserInputBaseline base = CaptureUserInputBaseline();
  const int steps = std::max(
      8, static_cast<int>(std::max<std::uint32_t>(durationMs, 160) / 14));
  for (int i = 1; i <= steps; ++i) {
    if (cancelFlag.load(std::memory_order_acquire)) {
      r.cancelled = true;
      break;
    }
    const double t = static_cast<double>(i) / static_cast<double>(steps);
    const double curX = static_cast<double>(startXPx) +
                        (static_cast<double>(endXPx - startXPx) * t);
    const double curY = static_cast<double>(startYPx) +
                        (static_cast<double>(endYPx - startYPx) * t);
    INPUT mv{};
    mv.type = INPUT_MOUSE;
    mv.mi.dx = toAbsX(curX);
    mv.mi.dy = toAbsY(curY);
    mv.mi.dwFlags =
        MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    ::SendInput(1, &mv, sizeof(INPUT));
    ::Sleep(12);
    if (HasUserInterfered(base, 120)) {
      r.userInterferenceDetected = true;
      r.errorCode = "USER_INTERFERENCE";
      break;
    }
  }

  INPUT up{};
  up.type = INPUT_MOUSE;
  up.mi.dx = toAbsX(endXPx);
  up.mi.dy = toAbsY(endYPx);
  up.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE |
                  MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_LEFTUP;
  ::SendInput(1, &up, sizeof(INPUT));

  r.ok = !r.cancelled && !r.userInterferenceDetected;
  return r;
}

std::optional<std::vector<std::uint16_t>>
ParseHotkeySpec(std::string_view comboSpec) {
  std::vector<std::uint16_t> vks;
  std::string cur;
  auto pushToken = [&vks](const std::string &rawTok) -> bool {
    std::string tok;
    for (char c : rawTok) {
      if (!std::isspace(static_cast<unsigned char>(c))) {
        tok.push_back(
            static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
      }
    }
    if (tok.empty())
      return true;
    if (tok == "ctrl" || tok == "control") {
      vks.push_back(VK_CONTROL);
      return true;
    }
    if (tok == "shift") {
      vks.push_back(VK_SHIFT);
      return true;
    }
    if (tok == "alt") {
      vks.push_back(VK_MENU);
      return true;
    }
    if (tok == "win" || tok == "super" || tok == "meta" || tok == "lwin") {
      vks.push_back(VK_LWIN);
      return true;
    }
    if (tok == "enter" || tok == "return") {
      vks.push_back(VK_RETURN);
      return true;
    }
    if (tok == "esc" || tok == "escape") {
      vks.push_back(VK_ESCAPE);
      return true;
    }
    if (tok == "tab") {
      vks.push_back(VK_TAB);
      return true;
    }
    if (tok == "space") {
      vks.push_back(VK_SPACE);
      return true;
    }
    if (tok == "backspace" || tok == "back") {
      vks.push_back(VK_BACK);
      return true;
    }
    if (tok == "delete" || tok == "del") {
      vks.push_back(VK_DELETE);
      return true;
    }
    if (tok == "insert" || tok == "ins") {
      vks.push_back(VK_INSERT);
      return true;
    }
    if (tok == "home") {
      vks.push_back(VK_HOME);
      return true;
    }
    if (tok == "end") {
      vks.push_back(VK_END);
      return true;
    }
    if (tok == "pageup" || tok == "pgup") {
      vks.push_back(VK_PRIOR);
      return true;
    }
    if (tok == "pagedown" || tok == "pgdn") {
      vks.push_back(VK_NEXT);
      return true;
    }
    if (tok == "up") {
      vks.push_back(VK_UP);
      return true;
    }
    if (tok == "down") {
      vks.push_back(VK_DOWN);
      return true;
    }
    if (tok == "left") {
      vks.push_back(VK_LEFT);
      return true;
    }
    if (tok == "right") {
      vks.push_back(VK_RIGHT);
      return true;
    }
    if (tok.size() >= 2 && tok[0] == 'f') {
      int fnum = std::atoi(tok.c_str() + 1);
      if (fnum >= 1 && fnum <= 24) {
        vks.push_back(static_cast<std::uint16_t>(VK_F1 + (fnum - 1)));
        return true;
      }
    }
    if (tok.size() == 1) {
      const unsigned char c = static_cast<unsigned char>(tok[0]);
      if (c >= 'a' && c <= 'z') {
        vks.push_back(static_cast<std::uint16_t>('A' + (c - 'a')));
        return true;
      }
      if (c >= '0' && c <= '9') {
        vks.push_back(static_cast<std::uint16_t>(c));
        return true;
      }
    }
    return false;
  };

  for (char ch : comboSpec) {
    if (ch == '+' || ch == ' ') {
      if (!pushToken(cur))
        return std::nullopt;
      cur.clear();
    } else {
      cur.push_back(ch);
    }
  }
  if (!pushToken(cur) || vks.empty())
    return std::nullopt;
  return vks;
}

InputActionReceipt PressHotkeyScoped(std::uint64_t hwndValue,
                                     std::uint32_t expectedPid,
                                     std::string_view comboSpec,
                                     std::atomic<bool> &cancelFlag) {
  InputActionReceipt r{};
  if (cancelFlag.load(std::memory_order_acquire)) {
    r.cancelled = true;
    return r;
  }
  const auto vks = ParseHotkeySpec(comboSpec);
  if (!vks.has_value() || vks->empty()) {
    r.errorCode = "INVALID_HOTKEY";
    r.errorDetail = "Unsupported or empty hotkey specification.";
    return r;
  }
  if (hwndValue != 0) {
    const InputActionReceipt focusRes =
        FocusWindowSafely(hwndValue, expectedPid);
    if (!focusRes.ok)
      return focusRes;
    ::Sleep(40);
  }

  auto isExtendedVk = [](std::uint16_t vk) noexcept -> bool {
    return vk == VK_LWIN || vk == VK_RWIN || vk == VK_INSERT ||
           vk == VK_DELETE || vk == VK_HOME || vk == VK_END || vk == VK_PRIOR ||
           vk == VK_NEXT || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP ||
           vk == VK_DOWN;
  };

  for (std::uint16_t vk : *vks) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.dwFlags = isExtendedVk(vk) ? KEYEVENTF_EXTENDEDKEY : 0;
    ::SendInput(1, &in, sizeof(INPUT));
    ::Sleep(15);
  }
  for (auto it = vks->rbegin(); it != vks->rend(); ++it) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = *it;
    in.ki.dwFlags =
        KEYEVENTF_KEYUP | (isExtendedVk(*it) ? KEYEVENTF_EXTENDEDKEY : 0);
    ::SendInput(1, &in, sizeof(INPUT));
    ::Sleep(10);
  }

  if (cancelFlag.load(std::memory_order_acquire)) {
    r.cancelled = true;
    return r;
  }
  r.ok = true;
  return r;
}

InputActionReceipt ScrollWindowScoped(std::uint64_t hwndValue,
                                      const RectPx &expectedRectPx,
                                      std::int32_t wheelDelta,
                                      std::atomic<bool> &cancelFlag) {
  InputActionReceipt r{};
  if (cancelFlag.load(std::memory_order_acquire)) {
    r.cancelled = true;
    return r;
  }
  if (!VerifyWindowGeometryUnchanged(hwndValue, expectedRectPx)) {
    r.errorCode = "GEOMETRY_DRIFT";
    r.errorDetail = "Window geometry drifted before scroll.";
    return r;
  }
  INPUT wheel{};
  wheel.type = INPUT_MOUSE;
  wheel.mi.dwFlags = MOUSEEVENTF_WHEEL;
  wheel.mi.mouseData = static_cast<DWORD>(wheelDelta);
  if (::SendInput(1, &wheel, sizeof(INPUT)) != 1) {
    r.errorCode = "SENDINPUT_FAILED";
    return r;
  }
  r.ok = true;
  return r;
}

} // namespace klyro::core
