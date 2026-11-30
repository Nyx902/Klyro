#pragma once

#include "klyro/core/NotchGeometry.h"

#include <cstdint>
#include <string>
#include <vector>

namespace klyro::core {

struct SomAnnotateItem {
    int id{0};
    RectPx screenRectPx{};
    std::string label;
};

struct WindowCaptureResult {
    bool ok{false};
    std::uint64_t hwnd{0};
    std::int32_t originX{0};
    std::int32_t originY{0};
    std::int32_t physicalWidthPx{0};
    std::int32_t physicalHeightPx{0};
    std::int32_t widthPx{0};
    std::int32_t heightPx{0};
    std::uint32_t dpi{96};
    bool usedDesktopFallback{false};
    std::string capturedAtUtc;
    std::string pngBase64;
    std::string errorDetail;
};

// Captures a single explicitly authorized target window in-memory as PNG Base64.
// Downscales proportionally if wider than maxWidthPx. Optional SoM overlays draw crisp [id] tags.
WindowCaptureResult CaptureWindowPngBase64(
    std::uint64_t hwndValue,
    std::int32_t maxWidthPx = 960,
    const std::vector<SomAnnotateItem>& somItems = {});

}  // namespace klyro::core
