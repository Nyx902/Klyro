#pragma once

// Visual action parsing and coordinate normalization utilities.
// Multi-format VLM action grammar and [0,1000] / smart-resize coordinate normalization
// adapted cleanly to dependency-free C++20 from bytedance/UI-TARS-desktop
// (commit 3ac2cb8d946d78d5ff92ad17b318eaafa18c178c, Apache-2.0).

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace klyro::core {

struct ScreenCoordinate {
    double normX{0.0};
    double normY{0.0};
    int pixelX{0};
    int pixelY{0};
    bool hasCoords{false};
    double rawX1{0.0};
    double rawY1{0.0};
    double rawX2{0.0};
    double rawY2{0.0};
    bool isBox{false};
};

struct CaptureFrameGeometry {
    int originX{0};
    int originY{0};
    int physicalWidth{0};
    int physicalHeight{0};
    int capturedWidth{0};
    int capturedHeight{0};
};

struct ParsedToolAction {
    std::string type;          // Normalized canonical action type (e.g., "click", "double_click", "type", "hotkey", "drag", "scroll", "finished")
    std::string rawToolName;   // Original tool/function name before alias normalization
    std::string rawActionStr;
    std::string content;       // Typed text, URL, answer, etc.
    std::string key;           // Single key or hotkey combo (e.g. "ctrl+s", "enter")
    std::string direction;     // "up" | "down" | "left" | "right"
    int amount{3};
    int somId{-1};
    std::string target;
    std::string extra;
    std::string argumentsJson;
    ScreenCoordinate start;
    ScreenCoordinate end;
    bool fromNativeToolCall{false};
    bool fromXml{false};
    bool fromKlyroTag{false};
};

struct ParseActionResult {
    std::string thought;
    std::string reflection;
    std::vector<ParsedToolAction> actions;
    bool hasTerminalAnswer{false};
    std::string answerText;
};

// Adapted from UI-TARS smartResizeForV15 (coordinateNormalizer.ts).
std::pair<int, int> SmartResizeDimensions(
    int width,
    int height,
    int factor = 28,
    int minPixels = 100 * 28 * 28,
    int maxPixels = 16384 * 28 * 28) noexcept;

// Maps raw coordinates (norm [0, basisX/Y]) into normalized [0,1] and clamped physical screen pixels.
ScreenCoordinate MapRawPointToScreen(
    double rawX1,
    double rawY1,
    std::optional<double> rawX2,
    std::optional<double> rawY2,
    const CaptureFrameGeometry& geom = {},
    double coordBasisX = 1000.0,
    double coordBasisY = 1000.0) noexcept;

// Parses strings like "(100,200)", "[1, 1]", "1 2 3 4", "<point>17 58</point>", "<bbox>637 964 637 964</bbox>".
std::optional<ScreenCoordinate> ParsePointOrBoxString(
    std::string_view text,
    const CaptureFrameGeometry& geom = {},
    double coordBasisX = 1000.0,
    double coordBasisY = 1000.0) noexcept;

// Normalizes UI-TARS / Klyro / MCP action aliases into canonical action names.
std::string NormalizeActionTypeName(std::string_view rawName);

// Parses a JSON tool call payload `{"name":"...","arguments":...}` (used by Ollama tool_calls and <tool_call>).
std::optional<ParsedToolAction> ParseFunctionCallJson(
    std::string_view jsonUtf8,
    const CaptureFrameGeometry& geom = {},
    double coordBasisX = 1000.0,
    double coordBasisY = 1000.0);

// Parses an arbitrary VLM response across Thought/Action, <think>/<answer>, <seed:tool_call>, JSON, and [[KLYRO_ACTION:...]].
ParseActionResult ParseModelActions(
    std::string_view replyUtf8,
    const CaptureFrameGeometry& geom = {},
    double coordBasisX = 1000.0,
    double coordBasisY = 1000.0);

}  // namespace klyro::core
