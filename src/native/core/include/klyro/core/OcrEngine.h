#pragma once

// Zero-dependency Windows 11 built-in OCR via C++/WinRT Windows.Media.Ocr.OcrEngine.
// Pattern adapted cleanly from sandraschi/windows-computer-use-mcp
// (commit a53f7a73a11b064250fa0cea78ef9d668401a086c, MIT).

#include "klyro/core/NotchGeometry.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

struct OcrWordBox {
    std::string text;
    RectPx boundingRectPx{};
};

struct OcrLineResult {
    std::string text;
    RectPx boundingRectPx{};
    std::vector<OcrWordBox> words;
};

struct OcrScreenResult {
    bool ok{false};
    std::string languageTag;
    std::string fullText;
    std::vector<OcrLineResult> lines;
    std::string errorDetail;
};

// Recognizes text and screen-pixel word/line bounding boxes from an in-memory BGRA8 buffer.
OcrScreenResult RecognizeTextFromBgraBuffer(
    const std::uint8_t* bgraPixels,
    std::int32_t widthPx,
    std::int32_t heightPx,
    std::int32_t originX = 0,
    std::int32_t originY = 0,
    double scaleToScreenX = 1.0,
    double scaleToScreenY = 1.0,
    std::string_view preferredLanguageTag = "");

// Recognizes text and bounding boxes from in-memory PNG bytes.
OcrScreenResult RecognizeTextFromPngBytes(
    const std::vector<std::uint8_t>& pngBytes,
    std::int32_t originX = 0,
    std::int32_t originY = 0,
    double scaleToScreenX = 1.0,
    double scaleToScreenY = 1.0,
    std::string_view preferredLanguageTag = "");

// Captures a visible window at native scale in memory and runs Windows.Media.Ocr on it.
OcrScreenResult RecognizeWindowTextOcr(
    std::uint64_t hwndValue,
    std::string_view preferredLanguageTag = "");

}  // namespace klyro::core
