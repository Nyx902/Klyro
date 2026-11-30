#include "pch.h"
#include "OverlayWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace klyro::shell {
namespace {

constexpr wchar_t kOverlayClassName[] = L"KlyroHighlightOverlayClass";
constexpr UINT_PTR kAutoHideTimerId = 1;
constexpr UINT_PTR kTrackTimerId = 2;

std::uint32_t PremultiplyBgra(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) noexcept {
    const std::uint32_t pr = (static_cast<std::uint32_t>(r) * a) / 255u;
    const std::uint32_t pg = (static_cast<std::uint32_t>(g) * a) / 255u;
    const std::uint32_t pb = (static_cast<std::uint32_t>(b) * a) / 255u;
    return (static_cast<std::uint32_t>(a) << 24) | (pr << 16) | (pg << 8) | pb;
}

}  // namespace

OverlayWindow::~OverlayWindow() {
    if (m_hwnd) {
        ::KillTimer(m_hwnd, kAutoHideTimerId);
        ::KillTimer(m_hwnd, kTrackTimerId);
        ::DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_classRegistered) {
        ::UnregisterClassW(kOverlayClassName, ::GetModuleHandleW(nullptr));
        m_classRegistered = false;
    }
}

LRESULT CALLBACK OverlayWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    auto* self = reinterpret_cast<OverlayWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_TIMER && wParam == kAutoHideTimerId) {
        ::KillTimer(hwnd, kAutoHideTimerId);
        ::KillTimer(hwnd, kTrackTimerId);
        ::ShowWindow(hwnd, SW_HIDE);
        return 0;
    }
    if (msg == WM_TIMER && wParam == kTrackTimerId && self && self->m_trackedHwnd) {
        if (!::IsWindow(self->m_trackedHwnd) || !::IsWindowVisible(self->m_trackedHwnd)) {
            self->Hide();
            return 0;
        }
        RECT currentRect{};
        if (::GetWindowRect(self->m_trackedHwnd, &currentRect)) {
            const int dx = currentRect.left - self->m_trackedWindowRect.left;
            const int dy = currentRect.top - self->m_trackedWindowRect.top;
            if (dx != 0 || dy != 0) {
                self->m_trackedWindowRect = currentRect;
                ::OffsetRect(&self->m_overlayRect, dx, dy);
                ::SetWindowPos(
                    hwnd,
                    HWND_TOPMOST,
                    self->m_overlayRect.left,
                    self->m_overlayRect.top,
                    0,
                    0,
                    SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
        return 0;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool OverlayWindow::EnsureCreated() {
    if (m_hwnd && ::IsWindow(m_hwnd)) {
        return true;
    }

    HINSTANCE hInst = ::GetModuleHandleW(nullptr);
    if (!m_classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &OverlayWindow::WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kOverlayClassName;
        if (::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            m_classRegistered = true;
        }
    }

    m_hwnd = ::CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kOverlayClassName,
        L"KlyroOverlay",
        WS_POPUP,
        0,
        0,
        1,
        1,
        nullptr,
        nullptr,
        hInst,
        this);
    return m_hwnd != nullptr;
}

bool OverlayWindow::ShowHighlight(const klyro::core::RectPx& targetRectPx, std::uint32_t durationMs) {
    if (targetRectPx.width <= 0 || targetRectPx.height <= 0) {
        return false;
    }
    if (!EnsureCreated()) {
        return false;
    }

    constexpr int pad = 4;
    const int w = std::clamp(targetRectPx.width + pad * 2, 12, 3840);
    const int h = std::clamp(targetRectPx.height + pad * 2, 12, 2160);
    const int x = targetRectPx.x - pad;
    const int y = targetRectPx.y - pad;

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = w;
    bi.bV5Height = -h;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screenDc = ::GetDC(nullptr);
    HDC memDc = ::CreateCompatibleDC(screenDc);
    HBITMAP dib = ::CreateDIBSection(screenDc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) ::DeleteObject(dib);
        ::DeleteDC(memDc);
        ::ReleaseDC(nullptr, screenDc);
        return false;
    }

    auto* pixels = static_cast<std::uint32_t*>(bits);
    const std::uint32_t borderColor = PremultiplyBgra(79, 209, 197, 235);  // #4FD1C5
    const std::uint32_t fillColor = PremultiplyBgra(79, 209, 197, 28);
    constexpr int thickness = 3;

    for (int py = 0; py < h; ++py) {
        const bool isBorderY = (py < thickness || py >= h - thickness);
        for (int px = 0; px < w; ++px) {
            const bool isBorderX = (px < thickness || px >= w - thickness);
            pixels[py * w + px] = (isBorderX || isBorderY) ? borderColor : fillColor;
        }
    }

    HGDIOBJ oldBmp = ::SelectObject(memDc, dib);
    POINT ptDst{x, y};
    SIZE szWnd{w, h};
    POINT ptSrc{0, 0};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    const BOOL updated = ::UpdateLayeredWindow(m_hwnd, screenDc, &ptDst, &szWnd, memDc, &ptSrc, 0, &blend, ULW_ALPHA);

    ::SelectObject(memDc, oldBmp);
    ::DeleteObject(dib);
    ::DeleteDC(memDc);
    ::ReleaseDC(nullptr, screenDc);

    if (!updated) {
        return false;
    }

    ::SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ::KillTimer(m_hwnd, kAutoHideTimerId);
    ::SetTimer(m_hwnd, kAutoHideTimerId, durationMs, nullptr);
    return true;
}

bool OverlayWindow::ShowGuidanceCue(
    const klyro::core::RectPx& targetRectPx,
    std::wstring_view label,
    std::uint64_t targetHwnd,
    std::uint32_t durationMs) {
    if (targetRectPx.width <= 0 || targetRectPx.height <= 0) {
        return false;
    }
    if (!EnsureCreated()) {
        return false;
    }

    constexpr int pad = 10;
    const int labelHeight = label.empty() ? 0 : 42;
    const int labelMinWidth = label.empty() ? 0 : 220;
    const int ringW = targetRectPx.width + pad * 2;
    const int w = std::clamp(std::max(ringW, labelMinWidth), 80, 1200);
    const int h = std::clamp(targetRectPx.height + pad * 2 + labelHeight, 40, 1000);
    const int x = targetRectPx.x - pad;
    const int y = targetRectPx.y - pad - labelHeight;

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = w;
    bi.bV5Height = -h;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screenDc = ::GetDC(nullptr);
    HDC memDc = ::CreateCompatibleDC(screenDc);
    HBITMAP dib = ::CreateDIBSection(screenDc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) ::DeleteObject(dib);
        ::DeleteDC(memDc);
        ::ReleaseDC(nullptr, screenDc);
        return false;
    }

    auto* pixels = static_cast<std::uint32_t*>(bits);
    std::fill_n(pixels, static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0u);

    // Draw spotlight ring around targetRectPx (bottom region of overlay)
    const int ringTop = labelHeight;
    const int ringBottom = h;
    const int ringRight = std::min(w, ringW);
    const std::uint32_t ringBorder = PremultiplyBgra(251, 191, 36, 245);  // Warm amber pointer ring
    const std::uint32_t ringFill = PremultiplyBgra(251, 191, 36, 26);
    constexpr int thickness = 3;
    for (int py = ringTop; py < ringBottom; ++py) {
        const bool isBorderY = (py < ringTop + thickness || py >= ringBottom - thickness);
        for (int px = 0; px < ringRight; ++px) {
            const bool isBorderX = (px < thickness || px >= ringRight - thickness);
            pixels[py * w + px] = (isBorderX || isBorderY) ? ringBorder : ringFill;
        }
    }

    // Draw dark matte pill tooltip above the ring if label is present
    if (!label.empty()) {
        const int pillH = 30;
        const std::uint32_t pillBg = PremultiplyBgra(20, 20, 24, 242);
        const std::uint32_t pillBorder = PremultiplyBgra(251, 191, 36, 200);
        for (int py = 0; py < pillH; ++py) {
            const bool edgeY = (py == 0 || py == pillH - 1);
            for (int px = 0; px < w; ++px) {
                const bool edgeX = (px == 0 || px == w - 1);
                pixels[py * w + px] = (edgeX || edgeY) ? pillBorder : pillBg;
            }
        }
        // Pointer stem + downward arrowhead triangle from pill down to spotlight ring
        const int stemX = std::clamp(ringRight / 2, 12, w - 12);
        const int arrowTipY = labelHeight - 1;
        for (int py = pillH; py < labelHeight; ++py) {
            const int distFromTip = arrowTipY - py;
            const int halfWidth = (distFromTip <= 5) ? std::max(1, distFromTip + 1) : 2;
            for (int dx = -halfWidth; dx <= halfWidth; ++dx) {
                const int px = stemX + dx;
                if (px >= 0 && px < w) {
                    pixels[py * w + px] = pillBorder;
                }
            }
        }
    }

    HGDIOBJ oldBmp = ::SelectObject(memDc, dib);
    if (!label.empty()) {
        ::SetBkMode(memDc, TRANSPARENT);
        ::SetTextColor(memDc, RGB(244, 244, 245));
        HFONT font = ::CreateFontW(
            -14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HGDIOBJ oldFont = font ? ::SelectObject(memDc, font) : nullptr;
        RECT textRc{10, 2, w - 10, 28};
        ::DrawTextW(memDc, label.data(), static_cast<int>(label.size()), &textRc,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (oldFont) ::SelectObject(memDc, oldFont);
        if (font) ::DeleteObject(font);
    }

    POINT ptDst{x, y};
    SIZE szWnd{w, h};
    POINT ptSrc{0, 0};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    const BOOL updated = ::UpdateLayeredWindow(m_hwnd, screenDc, &ptDst, &szWnd, memDc, &ptSrc, 0, &blend, ULW_ALPHA);

    ::SelectObject(memDc, oldBmp);
    ::DeleteObject(dib);
    ::DeleteDC(memDc);
    ::ReleaseDC(nullptr, screenDc);

    if (!updated) {
        return false;
    }

    m_overlayRect = RECT{x, y, x + w, y + h};
    m_trackedHwnd = nullptr;
    ::KillTimer(m_hwnd, kTrackTimerId);
    if (targetHwnd != 0) {
        HWND target = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(targetHwnd));
        if (::IsWindow(target) && ::GetWindowRect(target, &m_trackedWindowRect)) {
            m_trackedHwnd = target;
            ::SetTimer(m_hwnd, kTrackTimerId, 60, nullptr);
        }
    }

    ::SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ::KillTimer(m_hwnd, kAutoHideTimerId);
    ::SetTimer(m_hwnd, kAutoHideTimerId, durationMs, nullptr);
    return true;
}

bool OverlayWindow::ShowControlBorderGlow(std::uint64_t targetHwnd) {
    if (!EnsureCreated()) {
        return false;
    }

    int x = 0;
    int y = 0;
    int w = std::clamp(::GetSystemMetrics(SM_CXSCREEN), 320, 3840);
    int h = std::clamp(::GetSystemMetrics(SM_CYSCREEN), 240, 2160);

    HMONITOR hMon = nullptr;
    if (targetHwnd != 0) {
        HWND target = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(targetHwnd));
        if (::IsWindow(target)) {
            hMon = ::MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST);
        }
    }
    if (!hMon) {
        POINT pt{};
        if (::GetCursorPos(&pt)) {
            hMon = ::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        }
    }
    if (hMon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (::GetMonitorInfoW(hMon, &mi)) {
            x = mi.rcMonitor.left;
            y = mi.rcMonitor.top;
            w = std::clamp(static_cast<int>(mi.rcMonitor.right - mi.rcMonitor.left), 320, 3840);
            h = std::clamp(static_cast<int>(mi.rcMonitor.bottom - mi.rcMonitor.top), 240, 2160);
        }
    }

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = w;
    bi.bV5Height = -h;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screenDc = ::GetDC(nullptr);
    HDC memDc = ::CreateCompatibleDC(screenDc);
    HBITMAP dib = ::CreateDIBSection(screenDc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) ::DeleteObject(dib);
        ::DeleteDC(memDc);
        ::ReleaseDC(nullptr, screenDc);
        return false;
    }

    auto* pixels = static_cast<std::uint32_t*>(bits);
    std::fill_n(pixels, static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0u);

    constexpr int glowDepth = 46;
    constexpr int coreThickness = 3;

    // Sample neon gradient around perimeter matching the user's magenta -> gold -> violet -> cyan glow reference.
    auto samplePerimeterRgb = [&](int px, int py, std::uint8_t& outR, std::uint8_t& outG, std::uint8_t& outB) {
        const double nx = static_cast<double>(px) / static_cast<double>(w - 1);
        const double ny = static_cast<double>(py) / static_cast<double>(h - 1);

        // Top edge blend: magenta (left) -> warm amber/gold (center) -> violet/blue (right)
        double rTop = 0.0, gTop = 0.0, bTop = 0.0;
        if (nx < 0.5) {
            const double t = nx * 2.0;
            rTop = 236.0 * (1.0 - t) + 255.0 * t;
            gTop = 32.0 * (1.0 - t) + 172.0 * t;
            bTop = 205.0 * (1.0 - t) + 16.0 * t;
        } else {
            const double t = (nx - 0.5) * 2.0;
            rTop = 255.0 * (1.0 - t) + 112.0 * t;
            gTop = 172.0 * (1.0 - t) + 64.0 * t;
            bTop = 16.0 * (1.0 - t) + 255.0 * t;
        }

        // Bottom edge blend: bright magenta/purple (left) -> electric blue -> bright cyan (right)
        double rBot = 0.0, gBot = 0.0, bBot = 0.0;
        if (nx < 0.5) {
            const double t = nx * 2.0;
            rBot = 212.0 * (1.0 - t) + 64.0 * t;
            gBot = 46.0 * (1.0 - t) + 92.0 * t;
            bBot = 245.0 * (1.0 - t) + 255.0 * t;
        } else {
            const double t = (nx - 0.5) * 2.0;
            rBot = 64.0 * (1.0 - t) + 0.0 * t;
            gBot = 92.0 * (1.0 - t) + 196.0 * t;
            bBot = 255.0 * (1.0 - t) + 255.0 * t;
        }

        const double r = rTop * (1.0 - ny) + rBot * ny;
        const double g = gTop * (1.0 - ny) + gBot * ny;
        const double b = bTop * (1.0 - ny) + bBot * ny;
        outR = static_cast<std::uint8_t>(std::clamp(r, 0.0, 255.0));
        outG = static_cast<std::uint8_t>(std::clamp(g, 0.0, 255.0));
        outB = static_cast<std::uint8_t>(std::clamp(b, 0.0, 255.0));
    };

    for (int py = 0; py < h; ++py) {
        const int dy = std::min(py, h - 1 - py);
        const bool inBandY = (dy < glowDepth);
        for (int px = 0; px < w; ++px) {
            const int dx = std::min(px, w - 1 - px);
            if (!inBandY && dx >= glowDepth) {
                // Skip interior fast — keep 100% transparent center.
                px = w - glowDepth - 1;
                continue;
            }
            const int d = std::min(dx, dy);
            if (d >= glowDepth) continue;

            std::uint8_t r = 0, g = 0, b = 0;
            samplePerimeterRgb(px, py, r, g, b);

            std::uint8_t a = 0;
            if (d < coreThickness) {
                a = 240;
            } else {
                const double norm = static_cast<double>(d - coreThickness) / static_cast<double>(glowDepth - coreThickness);
                const double falloff = std::pow(1.0 - norm, 2.5);
                a = static_cast<std::uint8_t>(std::clamp(falloff * 185.0, 0.0, 255.0));
            }
            pixels[static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px)] =
                PremultiplyBgra(r, g, b, a);
        }
    }

    HGDIOBJ oldBmp = ::SelectObject(memDc, dib);
    POINT ptDst{x, y};
    SIZE szWnd{w, h};
    POINT ptSrc{0, 0};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    const BOOL updated = ::UpdateLayeredWindow(m_hwnd, screenDc, &ptDst, &szWnd, memDc, &ptSrc, 0, &blend, ULW_ALPHA);

    ::SelectObject(memDc, oldBmp);
    ::DeleteObject(dib);
    ::DeleteDC(memDc);
    ::ReleaseDC(nullptr, screenDc);

    if (!updated) {
        return false;
    }

    ::KillTimer(m_hwnd, kAutoHideTimerId);
    ::SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return true;
}

void OverlayWindow::Hide() {
    m_trackedHwnd = nullptr;
    if (m_hwnd && ::IsWindow(m_hwnd)) {
        ::KillTimer(m_hwnd, kAutoHideTimerId);
        ::KillTimer(m_hwnd, kTrackTimerId);
        ::ShowWindow(m_hwnd, SW_HIDE);
    }
}

}  // namespace klyro::shell
