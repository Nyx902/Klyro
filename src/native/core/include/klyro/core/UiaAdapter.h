#pragma once

#include "klyro/core/NotchGeometry.h"
#include "klyro/core/ScreenCapture.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

struct WindowInfo {
    std::uint64_t hwnd{0};
    std::uint32_t pid{0};
    std::string title;
    std::string processName;
    RectPx rectPx{};
    std::uint32_t dpi{96};
    bool isForeground{false};
};

struct UiaElementNode {
    std::string automationId;
    std::string name;
    std::string controlType;
    RectPx boundingRectPx{};
    std::int32_t depth{0};
    bool isEnabled{false};
    bool isOffscreen{false};
    bool isPassword{false};
    int somId{0};
    std::string runtimeId;
    bool isSelected{false};
    bool isExpanded{false};
    std::optional<bool> toggleChecked;
    std::string valuePreview;
};

struct UiaInspectResult {
    bool ok{false};
    std::uint64_t hwnd{0};
    std::string windowTitle;
    std::uint32_t dpi{96};
    bool truncated{false};
    std::string errorCategory;
    std::string errorDetail;
    std::vector<UiaElementNode> nodes;
};

struct UiaActionReceipt {
    bool ok{false};
    bool verified{false};
    std::string methodUsed;
    std::string controlName;
    RectPx boundingRectPx{};
    std::string errorCategory;
    std::string errorDetail;
};

// Enumerates visible, non-cloaked top-level Windows 11 windows (excluding excludePid when non-zero).
std::vector<WindowInfo> EnumerateEligibleWindows(std::uint32_t excludePid = 0, std::size_t maxWindows = 40);

// Inspects a target window's UI Automation tree with strict depth, node count, and time caps.
// Redacts password fields automatically.
UiaInspectResult InspectWindowUia(
    std::uint64_t hwndValue,
    std::int32_t maxDepth = 4,
    std::size_t maxNodes = 120,
    std::uint32_t timeoutMs = 2000);

// Invokes a semantic control via UIA InvokePattern (or TogglePattern for checkboxes).
UiaActionReceipt InvokeControlUia(
    std::uint64_t hwndValue,
    std::string_view automationId,
    std::string_view fallbackName = "");

// Sets text on a non-password control via UIA ValuePattern and verifies the read-back postcondition.
UiaActionReceipt SetControlValueUia(
    std::uint64_t hwndValue,
    std::string_view automationId,
    std::string_view valueUtf8);

// Reads accessible text (ValuePattern or Name) for postcondition verification; blocks password fields.
bool GetControlTextUia(
    std::uint64_t hwndValue,
    std::string_view automationId,
    std::string& outText,
    std::string& outError);

// Deep Electron/Chromium-friendly descendant lookup by accessible Name.
// When exactMatch is true, requires full trimmed lowercase equality; searchReverse scans modal overlays mounted at DOM end first.
std::optional<UiaElementNode> FindDeepControlByNameUia(
    std::uint64_t hwndValue,
    const std::vector<std::string>& nameSubstrings,
    std::string_view requiredControlType = "",
    bool exactMatch = false,
    bool searchReverse = false);

// Finds an enabled, visible control whose bounding rect falls within the given window-relative pixel region.
std::optional<UiaElementNode> FindControlInWindowRegionUia(
    std::uint64_t hwndValue,
    std::int32_t relLeftPx,
    std::int32_t relTopPx,
    std::int32_t relRightPx,
    std::int32_t relBottomPx,
    std::int32_t minWidthPx = 60,
    std::int32_t minHeightPx = 20,
    std::int32_t maxHeightPx = 80,
    std::string_view requiredControlType = "Button");

// Builds Set-of-Mark overlay descriptors from interactive visible nodes in an inspected tree.
std::vector<SomAnnotateItem> BuildSomOverlayItems(const UiaInspectResult& inspect);

// Computes a deterministic fingerprint excluding transient handles for popup/stuck-loop reflection.
std::string ComputeUiaTreeFingerprint(const UiaInspectResult& inspect);

// Produces a compact readable diff summary between two sequential UIA trees.
std::string DiffUiaInspectTrees(const UiaInspectResult& before, const UiaInspectResult& after);

// Checks whether a previously inspected UIA element still exists on screen at roughly the same location.
bool IsElementStillValidUia(std::uint64_t hwndValue, const UiaElementNode& node);

// Manages window state ("focus", "minimize", "maximize", "restore", "topmost", "untopmost", "close").
UiaActionReceipt SetWindowStateUia(std::uint64_t hwndValue, std::string_view stateName);

}  // namespace klyro::core
