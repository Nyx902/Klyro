#include "pch.h"
#include "TrayAndHotkeyController.h"

#include <array>
#include <cstdint>

namespace klyro::shell {

TrayAndHotkeyController::~TrayAndHotkeyController() {
    Shutdown();
}

HICON TrayAndHotkeyController::CreateKlyroTrayIcon() {
    constexpr int size = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = size;
    bi.bV5Height = -size;  // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = ::GetDC(nullptr);
    HBITMAP colorBmp = ::CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ::ReleaseDC(nullptr, hdc);
    if (!colorBmp || !bits) {
        if (colorBmp) ::DeleteObject(colorBmp);
        return nullptr;
    }

    auto* pixels = static_cast<std::uint32_t*>(bits);
    constexpr std::uint32_t bg = 0xFF13161Cu;      // ARGB dark charcoal
    constexpr std::uint32_t border = 0xFF2B3440u;  // subtle neutral border
    constexpr std::uint32_t accent = 0xFF4FD1C5u;  // Klyro teal accent

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const bool isCorner =
                (x < 3 && y < 3) || (x >= size - 3 && y < 3) ||
                (x < 3 && y >= size - 3) || (x >= size - 3 && y >= size - 3);
            if (isCorner) {
                pixels[y * size + x] = 0x00000000u;
                continue;
            }
            const bool isEdge = (x == 0 || y == 0 || x == size - 1 || y == size - 1);
            pixels[y * size + x] = isEdge ? border : bg;
        }
    }

    auto plot = [&](int x, int y) {
        if (x >= 2 && x < size - 2 && y >= 2 && y < size - 2) {
            pixels[y * size + x] = accent;
        }
    };

    // Original minimal geometric "K" glyph
    for (int y = 7; y <= 24; ++y) {
        plot(9, y);
        plot(10, y);
        plot(11, y);
    }
    for (int step = 0; step <= 9; ++step) {
        plot(12 + step, 16 - step);
        plot(13 + step, 16 - step);
        plot(12 + step, 15 + step);
        plot(13 + step, 15 + step);
    }

    HBITMAP maskBmp = ::CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = colorBmp;
    ii.hbmMask = maskBmp;
    HICON icon = ::CreateIconIndirect(&ii);

    ::DeleteObject(colorBmp);
    if (maskBmp) ::DeleteObject(maskBmp);
    return icon;
}

UINT TrayAndHotkeyController::ToWin32Modifiers(const klyro::core::HotkeySpec& spec) noexcept {
    UINT mods = MOD_NOREPEAT;
    if (spec.ctrl) mods |= MOD_CONTROL;
    if (spec.alt) mods |= MOD_ALT;
    if (spec.shift) mods |= MOD_SHIFT;
    if (spec.win) mods |= MOD_WIN;
    return mods;
}

void TrayAndHotkeyController::Initialize(HWND hwnd, bool registerTrayIcon) {
    m_hwnd = hwnd;
    if (!m_hwnd || !registerTrayIcon) {
        return;
    }

    m_trayIcon = CreateKlyroTrayIcon();

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = m_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kTrayCallbackMessage;
    nid.hIcon = m_trayIcon ? m_trayIcon : ::LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"Klyro - Private Local Desktop Agent");

    if (::Shell_NotifyIconW(NIM_ADD, &nid)) {
        m_trayAdded = true;
    }
}

void TrayAndHotkeyController::Shutdown() {
    if (m_hwnd && m_hotkeyRegistered) {
        ::UnregisterHotKey(m_hwnd, kGlobalHotkeyId);
        m_hotkeyRegistered = false;
    }
    if (m_hwnd && m_emergencyHotkeyRegistered) {
        ::UnregisterHotKey(m_hwnd, kEmergencyStopHotkeyId);
        m_emergencyHotkeyRegistered = false;
    }
    if (m_hwnd && m_trayAdded) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = m_hwnd;
        nid.uID = 1;
        ::Shell_NotifyIconW(NIM_DELETE, &nid);
        m_trayAdded = false;
    }
    if (m_trayIcon) {
        ::DestroyIcon(m_trayIcon);
        m_trayIcon = nullptr;
    }
    m_hwnd = nullptr;
}

HotkeyApplyResult TrayAndHotkeyController::ApplyHotkey(const klyro::core::HotkeySpec& spec) {
    HotkeyApplyResult result{};
    result.shortcutDisplay = klyro::core::FormatHotkeyDisplay(spec);

    if (!m_hwnd) {
        result.registered = false;
        result.collisionDetected = false;
        result.message = "Window handle not ready for global hotkey registration.";
        return result;
    }

    const bool hadPrevious = m_hotkeyRegistered;
    const klyro::core::HotkeySpec previousSpec = m_currentSpec;

    if (hadPrevious) {
        ::UnregisterHotKey(m_hwnd, kGlobalHotkeyId);
        m_hotkeyRegistered = false;
    }

    const UINT mods = ToWin32Modifiers(spec);
    const UINT vk = klyro::core::HotkeyKeyToVirtualKey(spec.key);
    if (::RegisterHotKey(m_hwnd, kGlobalHotkeyId, mods, vk)) {
        m_currentSpec = spec;
        m_hotkeyRegistered = true;
        result.registered = true;
        result.collisionDetected = false;
        result.message = "Global shortcut active.";
        return result;
    }

    const DWORD err = ::GetLastError();
    result.collisionDetected = (err == ERROR_HOTKEY_ALREADY_REGISTERED);
    result.registered = false;

    // Restore previous hotkey if one was active so the user does not lose their working shortcut.
    if (hadPrevious) {
        const UINT prevMods = ToWin32Modifiers(previousSpec);
        const UINT prevVk = klyro::core::HotkeyKeyToVirtualKey(previousSpec.key);
        if (::RegisterHotKey(m_hwnd, kGlobalHotkeyId, prevMods, prevVk)) {
            m_currentSpec = previousSpec;
            m_hotkeyRegistered = true;
            result.shortcutDisplay = klyro::core::FormatHotkeyDisplay(previousSpec);
            result.registered = true;
            result.message = result.collisionDetected
                ? "Requested shortcut is already in use by another app; kept previous shortcut."
                : "Could not register requested shortcut; kept previous shortcut.";
            return result;
        }
    }

    result.message = result.collisionDetected
        ? "Shortcut collision detected: another application owns this key combination."
        : "Windows declined global hotkey registration.";
    return result;
}

bool TrayAndHotkeyController::RegisterEmergencyStopHotkey() {
    if (!m_hwnd) {
        return false;
    }
    if (m_emergencyHotkeyRegistered) {
        ::UnregisterHotKey(m_hwnd, kEmergencyStopHotkeyId);
        m_emergencyHotkeyRegistered = false;
    }
    // Independent native panic shortcut: Alt+Shift+X
    if (::RegisterHotKey(m_hwnd, kEmergencyStopHotkeyId, MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, static_cast<UINT>('X'))) {
        m_emergencyHotkeyRegistered = true;
        return true;
    }
    return false;
}

void TrayAndHotkeyController::ShowContextMenu(klyro::core::NotchState currentState) const {
    if (!m_hwnd) {
        return;
    }
    HMENU menu = ::CreatePopupMenu();
    if (!menu) {
        return;
    }

    const wchar_t* toggleLabel =
        (currentState == klyro::core::NotchState::Expanded) ? L"Collapse to Notch" : L"Expand Klyro";
    const wchar_t* hideLabel =
        (currentState == klyro::core::NotchState::Hidden) ? L"Show Notch" : L"Hide Notch";

    ::AppendMenuW(menu, MF_STRING, kMenuCmdToggleExpand, toggleLabel);
    ::AppendMenuW(menu, MF_STRING, kMenuCmdToggleHide, hideLabel);
    ::AppendMenuW(menu, MF_STRING, kMenuCmdEmergencyStop, L"Emergency Stop (Alt+Shift+X)");
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, MF_STRING, kMenuCmdQuit, L"Quit Klyro");

    POINT pt{};
    ::GetCursorPos(&pt);
    ::SetForegroundWindow(m_hwnd);
    ::TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, m_hwnd, nullptr);
    ::PostMessageW(m_hwnd, WM_NULL, 0, 0);
    ::DestroyMenu(menu);
}

}  // namespace klyro::shell
