#include "klyro/core/NotchGeometry.h"

#include <algorithm>
#include <cmath>

namespace klyro::core {
namespace {

std::int32_t DipToPx(std::int32_t dip, std::uint32_t dpi) noexcept {
    const std::uint32_t safeDpi = (dpi >= 96u && dpi <= 480u) ? dpi : 96u;
    return static_cast<std::int32_t>(std::lround(static_cast<double>(dip) * static_cast<double>(safeDpi) / 96.0));
}

}  // namespace

RectPx ComputeNotchRectPx(
    const RectPx& workAreaPx,
    std::uint32_t dpi,
    NotchState state,
    std::int32_t requestedExpandedHeightDip) noexcept {
    const std::int32_t topMarginPx = DipToPx(kNotchTopMarginDip, dpi);
    const std::int32_t sideMarginPx = DipToPx(kNotchSideMarginDip, dpi);

    const std::int32_t clampedHeightDip = std::clamp(
        requestedExpandedHeightDip,
        kNotchExpandedMinHeightDip,
        kNotchExpandedMaxHeightDip);

    const std::int32_t desiredWidthDip =
        (state == NotchState::Expanded) ? kNotchExpandedWidthDip : kNotchCollapsedWidthDip;
    const std::int32_t desiredHeightDip =
        (state == NotchState::Expanded) ? clampedHeightDip : kNotchCollapsedHeightDip;

    const std::int32_t maxAvailWidth = std::max(1, workAreaPx.width - (2 * sideMarginPx));
    const std::int32_t maxAvailHeight = std::max(1, workAreaPx.height - (2 * topMarginPx));

    const std::int32_t widthPx = std::min(DipToPx(desiredWidthDip, dpi), maxAvailWidth);
    const std::int32_t heightPx = std::min(DipToPx(desiredHeightDip, dpi), maxAvailHeight);

    const std::int32_t centeredX = workAreaPx.x + (workAreaPx.width - widthPx) / 2;
    const std::int32_t minX = workAreaPx.x + sideMarginPx;
    const std::int32_t maxX = std::max(minX, workAreaPx.x + workAreaPx.width - sideMarginPx - widthPx);
    const std::int32_t clampedX = std::clamp(centeredX, minX, maxX);

    const std::int32_t clampedY = workAreaPx.y + topMarginPx;

    return RectPx{
        .x = clampedX,
        .y = clampedY,
        .width = widthPx,
        .height = heightPx,
    };
}

RectPx ComputeCursorAnchoredRectPx(
    const RectPx& workAreaPx,
    std::uint32_t dpi,
    NotchState state,
    const PointPx& cursorPx,
    std::int32_t requestedExpandedHeightDip) noexcept {
    const std::int32_t topMarginPx = DipToPx(kNotchTopMarginDip, dpi);
    const std::int32_t sideMarginPx = DipToPx(kNotchSideMarginDip, dpi);
    const std::int32_t offsetPx = DipToPx(kCursorAnchorOffsetDip, dpi);

    const std::int32_t clampedHeightDip = std::clamp(
        requestedExpandedHeightDip,
        kNotchExpandedMinHeightDip,
        kNotchExpandedMaxHeightDip);

    const std::int32_t desiredWidthDip =
        (state == NotchState::Expanded) ? kNotchExpandedWidthDip : kNotchCollapsedWidthDip;
    const std::int32_t desiredHeightDip =
        (state == NotchState::Expanded) ? clampedHeightDip : kNotchCollapsedHeightDip;

    const std::int32_t maxAvailWidth = std::max(1, workAreaPx.width - (2 * sideMarginPx));
    const std::int32_t maxAvailHeight = std::max(1, workAreaPx.height - (2 * topMarginPx));

    const std::int32_t widthPx = std::min(DipToPx(desiredWidthDip, dpi), maxAvailWidth);
    const std::int32_t heightPx = std::min(DipToPx(desiredHeightDip, dpi), maxAvailHeight);

    const std::int32_t minX = workAreaPx.x + sideMarginPx;
    const std::int32_t maxX = std::max(minX, workAreaPx.x + workAreaPx.width - sideMarginPx - widthPx);
    const std::int32_t minY = workAreaPx.y + topMarginPx;
    const std::int32_t maxY = std::max(minY, workAreaPx.y + workAreaPx.height - topMarginPx - heightPx);

    // Prefer bottom-right of cursor; flip to left or above if overflowing the monitor work area.
    std::int32_t candidateX = cursorPx.x + offsetPx;
    if (candidateX > maxX) {
        candidateX = cursorPx.x - offsetPx - widthPx;
    }
    std::int32_t candidateY = cursorPx.y + offsetPx;
    if (candidateY > maxY) {
        candidateY = cursorPx.y - offsetPx - heightPx;
    }

    return RectPx{
        .x = std::clamp(candidateX, minX, maxX),
        .y = std::clamp(candidateY, minY, maxY),
        .width = widthPx,
        .height = heightPx,
    };
}

std::string NotchStateToString(NotchState state) {
    switch (state) {
        case NotchState::Hidden:
            return "hidden";
        case NotchState::Collapsed:
            return "collapsed";
        case NotchState::Expanded:
            return "expanded";
    }
    return "collapsed";
}

std::optional<NotchState> ParseNotchState(std::string_view value) noexcept {
    if (value == "hidden") {
        return NotchState::Hidden;
    }
    if (value == "collapsed") {
        return NotchState::Collapsed;
    }
    if (value == "expanded") {
        return NotchState::Expanded;
    }
    return std::nullopt;
}

std::string AnchorModeToString(AnchorMode mode) {
    switch (mode) {
        case AnchorMode::TopNotch:
            return "top_notch";
        case AnchorMode::Cursor:
            return "cursor";
    }
    return "top_notch";
}

std::optional<AnchorMode> ParseAnchorMode(std::string_view value) noexcept {
    if (value == "top_notch") {
        return AnchorMode::TopNotch;
    }
    if (value == "cursor") {
        return AnchorMode::Cursor;
    }
    return std::nullopt;
}

std::optional<HotkeySpec> ValidateHotkeySpec(
    const std::vector<std::string>& modifiers,
    std::string_view keyName) noexcept {
    HotkeySpec spec{};
    spec.ctrl = false;
    spec.alt = false;
    spec.shift = false;
    spec.win = false;

    for (const std::string& mod : modifiers) {
        if (mod == "Ctrl") {
            spec.ctrl = true;
        } else if (mod == "Alt") {
            spec.alt = true;
        } else if (mod == "Shift") {
            spec.shift = true;
        } else if (mod == "Win") {
            spec.win = true;
        } else {
            return std::nullopt;
        }
    }

    if (!spec.ctrl && !spec.alt && !spec.shift && !spec.win) {
        return std::nullopt;
    }

    if (keyName == "Space") {
        spec.key = ' ';
        return spec;
    }
    if (keyName.size() == 1) {
        char c = keyName[0];
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - ('a' - 'A'));
        }
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            spec.key = c;
            return spec;
        }
    }
    return std::nullopt;
}

std::string FormatHotkeyDisplay(const HotkeySpec& spec) {
    std::string out;
    auto appendPart = [&](std::string_view part) {
        if (!out.empty()) {
            out += "+";
        }
        out += part;
    };
    if (spec.ctrl) appendPart("Ctrl");
    if (spec.alt) appendPart("Alt");
    if (spec.shift) appendPart("Shift");
    if (spec.win) appendPart("Win");
    if (spec.key == ' ') {
        appendPart("Space");
    } else {
        appendPart(std::string_view(&spec.key, 1));
    }
    return out;
}

std::uint32_t HotkeyKeyToVirtualKey(char key) noexcept {
    if (key == ' ') {
        return 0x20u;  // VK_SPACE
    }
    return static_cast<std::uint32_t>(static_cast<unsigned char>(key));
}

}  // namespace klyro::core
