#include "klyro/core/OcrEngine.h"
#include "klyro/core/ScreenCapture.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <objbase.h>
#include <wincrypt.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/base.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace klyro::core {
namespace {

using winrt::Windows::Globalization::Language;
using winrt::Windows::Graphics::Imaging::BitmapAlphaMode;
using winrt::Windows::Graphics::Imaging::BitmapDecoder;
using winrt::Windows::Graphics::Imaging::BitmapPixelFormat;
using winrt::Windows::Graphics::Imaging::SoftwareBitmap;
using winrt::Windows::Media::Ocr::OcrEngine;
using winrt::Windows::Media::Ocr::OcrLine;
using winrt::Windows::Media::Ocr::OcrResult;
using winrt::Windows::Media::Ocr::OcrWord;
using winrt::Windows::Storage::Streams::DataWriter;
using winrt::Windows::Storage::Streams::IBuffer;
using winrt::Windows::Storage::Streams::InMemoryRandomAccessStream;

struct ScopedMtaCom {
    bool initialized{false};
    ScopedMtaCom() {
        const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(hr)) {
            initialized = true;
        }
    }
    ~ScopedMtaCom() {
        if (initialized) {
            ::CoUninitialize();
        }
    }
};

OcrEngine CreateBestOcrEngine(std::string_view preferredLanguageTag, std::string& outTag) {
    if (!preferredLanguageTag.empty()) {
        try {
            Language lang(winrt::to_hstring(preferredLanguageTag));
            if (OcrEngine::IsLanguageSupported(lang)) {
                if (OcrEngine eng = OcrEngine::TryCreateFromLanguage(lang)) {
                    outTag = std::string(preferredLanguageTag);
                    return eng;
                }
            }
        } catch (...) {
        }
    }

    if (OcrEngine eng = OcrEngine::TryCreateFromUserProfileLanguages()) {
        outTag = winrt::to_string(eng.RecognizerLanguage().LanguageTag());
        return eng;
    }

    for (const wchar_t* fallbackTag : {L"en-US", L"he-IL"}) {
        try {
            Language lang(fallbackTag);
            if (OcrEngine::IsLanguageSupported(lang)) {
                if (OcrEngine eng = OcrEngine::TryCreateFromLanguage(lang)) {
                    outTag = winrt::to_string(eng.RecognizerLanguage().LanguageTag());
                    return eng;
                }
            }
        } catch (...) {
        }
    }

    const auto langs = OcrEngine::AvailableRecognizerLanguages();
    if (langs.Size() > 0) {
        if (OcrEngine eng = OcrEngine::TryCreateFromLanguage(langs.GetAt(0))) {
            outTag = winrt::to_string(eng.RecognizerLanguage().LanguageTag());
            return eng;
        }
    }
    return nullptr;
}

RectPx MapWinRtRect(
    const winrt::Windows::Foundation::Rect& r,
    std::int32_t originX,
    std::int32_t originY,
    double scaleX,
    double scaleY) noexcept {
    const double sx = (scaleX > 0.0) ? scaleX : 1.0;
    const double sy = (scaleY > 0.0) ? scaleY : 1.0;
    return RectPx{
        .x = originX + static_cast<std::int32_t>(std::lround(r.X * sx)),
        .y = originY + static_cast<std::int32_t>(std::lround(r.Y * sy)),
        .width = std::max(1, static_cast<std::int32_t>(std::lround(r.Width * sx))),
        .height = std::max(1, static_cast<std::int32_t>(std::lround(r.Height * sy))),
    };
}

OcrScreenResult RunEngineOnSoftwareBitmap(
    const SoftwareBitmap& bmp,
    std::int32_t originX,
    std::int32_t originY,
    double scaleX,
    double scaleY,
    std::string_view preferredLanguageTag) {
    OcrScreenResult out{};
    if (!bmp) {
        out.errorDetail = "Null SoftwareBitmap passed to OCR.";
        return out;
    }

    OcrEngine engine = CreateBestOcrEngine(preferredLanguageTag, out.languageTag);
    if (!engine) {
        out.errorDetail = "No Windows.Media.Ocr language packs are available on this system.";
        return out;
    }

    SoftwareBitmap bgraBmp = bmp;
    if (bmp.BitmapPixelFormat() != BitmapPixelFormat::Bgra8 ||
        bmp.BitmapAlphaMode() != BitmapAlphaMode::Premultiplied) {
        bgraBmp = SoftwareBitmap::Convert(bmp, BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied);
    }

    const OcrResult ocr = engine.RecognizeAsync(bgraBmp).get();
    out.fullText = winrt::to_string(ocr.Text());
    for (const OcrLine& line : ocr.Lines()) {
        OcrLineResult lr{};
        lr.text = winrt::to_string(line.Text());
        bool hasBox = false;
        int minX = 0, minY = 0, maxR = 0, maxB = 0;

        for (const OcrWord& word : line.Words()) {
            OcrWordBox wb{};
            wb.text = winrt::to_string(word.Text());
            wb.boundingRectPx = MapWinRtRect(word.BoundingRect(), originX, originY, scaleX, scaleY);
            if (!hasBox) {
                minX = wb.boundingRectPx.x;
                minY = wb.boundingRectPx.y;
                maxR = wb.boundingRectPx.x + wb.boundingRectPx.width;
                maxB = wb.boundingRectPx.y + wb.boundingRectPx.height;
                hasBox = true;
            } else {
                minX = std::min(minX, wb.boundingRectPx.x);
                minY = std::min(minY, wb.boundingRectPx.y);
                maxR = std::max(maxR, wb.boundingRectPx.x + wb.boundingRectPx.width);
                maxB = std::max(maxB, wb.boundingRectPx.y + wb.boundingRectPx.height);
            }
            lr.words.push_back(std::move(wb));
        }

        if (hasBox) {
            lr.boundingRectPx = RectPx{minX, minY, std::max(1, maxR - minX), std::max(1, maxB - minY)};
        }
        out.lines.push_back(std::move(lr));
    }

    out.ok = true;
    return out;
}

std::vector<std::uint8_t> DecodeBase64Bytes(std::string_view b64) {
    if (b64.empty()) return {};
    DWORD binLen = 0;
    if (!::CryptStringToBinaryA(
            b64.data(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64, nullptr, &binLen, nullptr, nullptr) ||
        binLen == 0) {
        return {};
    }
    std::vector<std::uint8_t> out(binLen);
    if (!::CryptStringToBinaryA(
            b64.data(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64, out.data(), &binLen, nullptr, nullptr)) {
        return {};
    }
    out.resize(binLen);
    return out;
}

}  // namespace

OcrScreenResult RecognizeTextFromBgraBuffer(
    const std::uint8_t* bgraPixels,
    std::int32_t widthPx,
    std::int32_t heightPx,
    std::int32_t originX,
    std::int32_t originY,
    double scaleToScreenX,
    double scaleToScreenY,
    std::string_view preferredLanguageTag) {
    OcrScreenResult out{};
    if (!bgraPixels || widthPx <= 0 || heightPx <= 0) {
        out.errorDetail = "Invalid BGRA pixel buffer or dimensions.";
        return out;
    }

    try {
        ScopedMtaCom com;
        const std::size_t byteCount = static_cast<std::size_t>(widthPx) * static_cast<std::size_t>(heightPx) * 4u;
        DataWriter writer;
        writer.WriteBytes(winrt::array_view<const std::uint8_t>(bgraPixels, bgraPixels + byteCount));
        IBuffer buf = writer.DetachBuffer();

        SoftwareBitmap bmp = SoftwareBitmap::CreateCopyFromBuffer(
            buf,
            BitmapPixelFormat::Bgra8,
            widthPx,
            heightPx,
            BitmapAlphaMode::Premultiplied);
        return RunEngineOnSoftwareBitmap(
            bmp, originX, originY, scaleToScreenX, scaleToScreenY, preferredLanguageTag);
    } catch (const winrt::hresult_error& e) {
        out.errorDetail = "WinRT OCR failure: " + winrt::to_string(e.message());
        return out;
    } catch (...) {
        out.errorDetail = "Unexpected exception during Windows.Media.Ocr.";
        return out;
    }
}

OcrScreenResult RecognizeTextFromPngBytes(
    const std::vector<std::uint8_t>& pngBytes,
    std::int32_t originX,
    std::int32_t originY,
    double scaleToScreenX,
    double scaleToScreenY,
    std::string_view preferredLanguageTag) {
    OcrScreenResult out{};
    if (pngBytes.empty()) {
        out.errorDetail = "PNG byte buffer is empty.";
        return out;
    }

    try {
        ScopedMtaCom com;
        InMemoryRandomAccessStream stream;
        DataWriter writer(stream);
        writer.WriteBytes(pngBytes);
        writer.StoreAsync().get();
        writer.FlushAsync().get();
        writer.DetachStream();
        stream.Seek(0);

        BitmapDecoder decoder = BitmapDecoder::CreateAsync(stream).get();
        SoftwareBitmap bmp = decoder.GetSoftwareBitmapAsync(
            BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied).get();
        return RunEngineOnSoftwareBitmap(
            bmp, originX, originY, scaleToScreenX, scaleToScreenY, preferredLanguageTag);
    } catch (const winrt::hresult_error& e) {
        out.errorDetail = "WinRT PNG OCR failure: " + winrt::to_string(e.message());
        return out;
    } catch (...) {
        out.errorDetail = "Unexpected exception decoding PNG for OCR.";
        return out;
    }
}

OcrScreenResult RecognizeWindowTextOcr(
    std::uint64_t hwndValue,
    std::string_view preferredLanguageTag) {
    const WindowCaptureResult cap = CaptureWindowPngBase64(hwndValue, 0);
    if (!cap.ok || cap.pngBase64.empty()) {
        OcrScreenResult err{};
        err.errorDetail = cap.errorDetail.empty() ? "Window capture failed prior to OCR." : cap.errorDetail;
        return err;
    }

    const std::vector<std::uint8_t> png = DecodeBase64Bytes(cap.pngBase64);
    const double sx = (cap.widthPx > 0 && cap.physicalWidthPx > 0)
                          ? (static_cast<double>(cap.physicalWidthPx) / static_cast<double>(cap.widthPx))
                          : 1.0;
    const double sy = (cap.heightPx > 0 && cap.physicalHeightPx > 0)
                          ? (static_cast<double>(cap.physicalHeightPx) / static_cast<double>(cap.heightPx))
                          : 1.0;
    return RecognizeTextFromPngBytes(png, cap.originX, cap.originY, sx, sy, preferredLanguageTag);
}

}  // namespace klyro::core
