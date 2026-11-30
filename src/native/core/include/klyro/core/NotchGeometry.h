#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

enum class NotchState {
    Hidden,
    Collapsed,
    Expanded,
};

enum class AnchorMode {
    TopNotch,
    Cursor,
};

struct PointPx {
    std::int32_t x{0};
    std::int32_t y{0};
};

struct RectPx {
    std::int32_t x{0};
    std::int32_t y{0};
    std::int32_t width{0};
    std::int32_t height{0};
};

struct HotkeySpec {
    bool ctrl{false};
    bool alt{true};
    bool shift{true};
    bool win{false};
    char key{'K'};  // Uppercase ASCII 'A'-'Z', '0'-'9', or ' ' (Space)
};

inline constexpr std::int32_t kNotchCollapsedWidthDip = 264;
inline constexpr std::int32_t kNotchCollapsedHeightDip = 48;
inline constexpr std::int32_t kNotchExpandedWidthDip = 640;
inline constexpr std::int32_t kNotchExpandedDefaultHeightDip = 520;
inline constexpr std::int32_t kNotchExpandedMinHeightDip = 260;
inline constexpr std::int32_t kNotchExpandedMaxHeightDip = 720;
inline constexpr std::int32_t kNotchTopMarginDip = 10;
inline constexpr std::int32_t kNotchSideMarginDip = 16;
inline constexpr std::int32_t kCursorAnchorOffsetDip = 18;

// Computes physical pixel bounds for the top-center notch clamped strictly inside
// the target monitor work area (supports negative virtual origins and arbitrary DPI).
RectPx ComputeNotchRectPx(
    const RectPx& workAreaPx,
    std::uint32_t dpi,
    NotchState state,
    std::int32_t requestedExpandedHeightDip = kNotchExpandedDefaultHeightDip) noexcept;

// Computes physical pixel bounds anchored near the mouse cursor, flipping cleanly
// when near monitor edges and clamped strictly inside the target monitor work area.
RectPx ComputeCursorAnchoredRectPx(
    const RectPx& workAreaPx,
    std::uint32_t dpi,
    NotchState state,
    const PointPx& cursorPx,
    std::int32_t requestedExpandedHeightDip = kNotchExpandedDefaultHeightDip) noexcept;

std::string NotchStateToString(NotchState state);
std::optional<NotchState> ParseNotchState(std::string_view value) noexcept;
std::string AnchorModeToString(AnchorMode mode);
std::optional<AnchorMode> ParseAnchorMode(std::string_view value) noexcept;

// Parses and validates a user hotkey specification (requires at least one modifier + valid key).
std::optional<HotkeySpec> ValidateHotkeySpec(
    const std::vector<std::string>& modifiers,
    std::string_view keyName) noexcept;

std::string FormatHotkeyDisplay(const HotkeySpec& spec);
std::uint32_t HotkeyKeyToVirtualKey(char key) noexcept;

}  // namespace klyro::core
