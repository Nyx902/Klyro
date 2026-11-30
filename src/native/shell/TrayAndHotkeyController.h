#pragma once

#include "klyro/core/NotchGeometry.h"

#include <Windows.h>

#include <string>

namespace klyro::shell {

inline constexpr UINT kTrayCallbackMessage = WM_APP + 101;
inline constexpr int kGlobalHotkeyId = 1;
inline constexpr int kEmergencyStopHotkeyId = 2;

inline constexpr UINT kMenuCmdToggleExpand = 4001;
inline constexpr UINT kMenuCmdToggleHide = 4002;
inline constexpr UINT kMenuCmdEmergencyStop = 4004;
inline constexpr UINT kMenuCmdQuit = 4003;

struct HotkeyApplyResult {
    std::string shortcutDisplay;
    bool registered{false};
    bool collisionDetected{false};
    std::string message;
};

class TrayAndHotkeyController {
public:
    TrayAndHotkeyController() = default;
    ~TrayAndHotkeyController();

    TrayAndHotkeyController(const TrayAndHotkeyController&) = delete;
    TrayAndHotkeyController& operator=(const TrayAndHotkeyController&) = delete;

    void Initialize(HWND hwnd, bool registerTrayIcon);
    void Shutdown();

    HotkeyApplyResult ApplyHotkey(const klyro::core::HotkeySpec& spec);
    bool RegisterEmergencyStopHotkey();
    void ShowContextMenu(klyro::core::NotchState currentState) const;

    const klyro::core::HotkeySpec& CurrentSpec() const noexcept { return m_currentSpec; }
    bool IsHotkeyRegistered() const noexcept { return m_hotkeyRegistered; }

private:
    static HICON CreateKlyroTrayIcon();
    static UINT ToWin32Modifiers(const klyro::core::HotkeySpec& spec) noexcept;

    HWND m_hwnd{nullptr};
    HICON m_trayIcon{nullptr};
    bool m_trayAdded{false};
    bool m_hotkeyRegistered{false};
    bool m_emergencyHotkeyRegistered{false};
    klyro::core::HotkeySpec m_currentSpec{};
};

}  // namespace klyro::shell
