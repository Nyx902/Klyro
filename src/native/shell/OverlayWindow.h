#pragma once

#include "klyro/core/NotchGeometry.h"

#include <Windows.h>

#include <cstdint>
#include <string_view>

namespace klyro::shell {

// Lightweight transparent click-through Win32 layered overlay window for highlighting
// target controls without stealing focus or intercepting user input.
class OverlayWindow {
public:
    OverlayWindow() = default;
    ~OverlayWindow();

    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    bool ShowHighlight(const klyro::core::RectPx& targetRectPx, std::uint32_t durationMs = 2500);
    bool ShowGuidanceCue(
        const klyro::core::RectPx& targetRectPx,
        std::wstring_view label,
        std::uint64_t targetHwnd = 0,
        std::uint32_t durationMs = 5000);
    bool ShowControlBorderGlow(std::uint64_t targetHwnd = 0);
    void Hide();

private:
    bool EnsureCreated();
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND m_hwnd{nullptr};
    bool m_classRegistered{false};
    HWND m_trackedHwnd{nullptr};
    RECT m_trackedWindowRect{};
    RECT m_overlayRect{};
};

}  // namespace klyro::shell
