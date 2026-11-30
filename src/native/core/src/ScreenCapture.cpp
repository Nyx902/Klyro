#include "klyro/core/ScreenCapture.h"
#include "klyro/core/SystemInfo.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <wincodec.h>
#include <wincrypt.h>
#include <wrl/client.h>

#include <winrt/base.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace klyro::core {
namespace {

using Microsoft::WRL::ComPtr;

struct ScopedComInit {
  bool initialized{false};
  ScopedComInit() {
    const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr))
      initialized = true;
  }
  ~ScopedComInit() {
    if (initialized)
      ::CoUninitialize();
  }
};

std::string EncodeBase64(const std::vector<unsigned char> &bytes) {
  if (bytes.empty())
    return {};
  DWORD outLen = 0;
  if (!::CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                              nullptr, &outLen) ||
      outLen == 0) {
    return {};
  }
  std::string out(outLen, '\0');
  if (!::CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                              out.data(), &outLen)) {
    return {};
  }
  while (!out.empty() && out.back() == '\0') {
    out.pop_back();
  }
  return out;
}

// Independently checks a 5x5 grid of DIB pixels to detect completely
// black/empty captures (e.g. hardware-accelerated DirectX/Chromium surfaces
// under PrintWindow). Note: bmp MUST NOT be selected into any DC during
// ::GetDIBits.
bool HasVisiblePixels(HDC refDc, HBITMAP bmp, int w, int h) noexcept {
  if (!refDc || !bmp || w <= 0 || h <= 0)
    return false;

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = w;
  bmi.bmiHeader.biHeight = -h; // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  std::vector<std::uint8_t> row(static_cast<std::size_t>(w) * 4u, 0);
  constexpr int kSamples = 5;
  for (int sy = 1; sy <= kSamples; ++sy) {
    const int y = std::clamp((h * sy) / (kSamples + 1), 0, h - 1);
    if (::GetDIBits(refDc, bmp, static_cast<UINT>(y), 1, row.data(), &bmi,
                    DIB_RGB_COLORS) != 1) {
      continue;
    }
    for (int sx = 1; sx <= kSamples; ++sx) {
      const int x = std::clamp((w * sx) / (kSamples + 1), 0, w - 1);
      const std::size_t idx = static_cast<std::size_t>(x) * 4u;
      if (row[idx] != 0 || row[idx + 1] != 0 || row[idx + 2] != 0) {
        return true;
      }
    }
  }
  return false;
}

void DrawSomAnnotationsOnDc(HDC dc, const RECT &windowRect, int targetW,
                            int targetH,
                            const std::vector<SomAnnotateItem> &somItems) {
  if (!dc || somItems.empty() || targetW <= 0 || targetH <= 0)
    return;

  // Set-of-Mark high-contrast palette (cyan border + dark badge)
  HPEN borderPen = ::CreatePen(PS_SOLID, 2, RGB(34, 211, 238));
  HBRUSH nullBrush = static_cast<HBRUSH>(::GetStockObject(NULL_BRUSH));
  HBRUSH badgeBrush = ::CreateSolidBrush(RGB(11, 15, 23));
  HFONT badgeFont =
      ::CreateFontW(-13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                    DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

  HGDIOBJ oldPen = ::SelectObject(dc, borderPen);
  HGDIOBJ oldBrush = ::SelectObject(dc, nullBrush);
  HGDIOBJ oldFont = ::SelectObject(dc, badgeFont);
  const int oldBk = ::SetBkMode(dc, TRANSPARENT);
  const COLORREF oldTextColor = ::SetTextColor(dc, RGB(248, 250, 252));

  for (const SomAnnotateItem &item : somItems) {
    if (item.id <= 0)
      continue;
    const int x1 =
        std::clamp(item.screenRectPx.x - static_cast<int>(windowRect.left), 0,
                   targetW - 2);
    const int y1 = std::clamp(
        item.screenRectPx.y - static_cast<int>(windowRect.top), 0, targetH - 2);
    const int x2 = std::clamp(x1 + item.screenRectPx.width, x1 + 2, targetW);
    const int y2 = std::clamp(y1 + item.screenRectPx.height, y1 + 2, targetH);

    ::SelectObject(dc, nullBrush);
    ::Rectangle(dc, x1, y1, x2, y2);

    const std::wstring tag = L"[" + std::to_wstring(item.id) + L"]";
    SIZE textSz{};
    ::GetTextExtentPoint32W(dc, tag.c_str(), static_cast<int>(tag.size()),
                            &textSz);
    const int pillW =
        std::min<int>(targetW - x1, static_cast<int>(textSz.cx) + 8);
    const int pillH =
        std::min<int>(targetH - y1, static_cast<int>(textSz.cy) + 4);
    if (pillW > 8 && pillH > 8) {
      const int pillY = (y1 >= pillH + 2) ? (y1 - pillH) : y1;
      RECT pillRc{x1, pillY, x1 + pillW, pillY + pillH};
      ::FillRect(dc, &pillRc, badgeBrush);
      ::SelectObject(dc, nullBrush);
      ::Rectangle(dc, pillRc.left, pillRc.top, pillRc.right, pillRc.bottom);
      ::DrawTextW(dc, tag.c_str(), static_cast<int>(tag.size()), &pillRc,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
  }

  ::SetTextColor(dc, oldTextColor);
  ::SetBkMode(dc, oldBk);
  ::SelectObject(dc, oldFont);
  ::SelectObject(dc, oldBrush);
  ::SelectObject(dc, oldPen);
  ::DeleteObject(badgeFont);
  ::DeleteObject(badgeBrush);
  ::DeleteObject(borderPen);
}

} // namespace

WindowCaptureResult
CaptureWindowPngBase64(std::uint64_t hwndValue, std::int32_t maxWidthPx,
                       const std::vector<SomAnnotateItem> &somItems) {
  WindowCaptureResult res{};
  res.hwnd = hwndValue;
  res.capturedAtUtc = CurrentUtcIso8601();

  HWND hwnd = reinterpret_cast<HWND>(hwndValue);
  if (!hwnd || !::IsWindow(hwnd) || !::IsWindowVisible(hwnd) ||
      ::IsIconic(hwnd)) {
    res.errorDetail = "Target window is not visible or is minimized.";
    return res;
  }

  RECT rc{};
  if (!::GetWindowRect(hwnd, &rc)) {
    res.errorDetail = "Failed to query window bounds.";
    return res;
  }
  const int srcW = rc.right - rc.left;
  const int srcH = rc.bottom - rc.top;
  if (srcW <= 0 || srcH <= 0) {
    res.errorDetail = "Window has empty bounds.";
    return res;
  }

  res.originX = rc.left;
  res.originY = rc.top;
  res.physicalWidthPx = srcW;
  res.physicalHeightPx = srcH;

  const UINT dpi = ::GetDpiForWindow(hwnd);
  res.dpi = (dpi >= 96u) ? dpi : 96u;

  HDC screenDc = ::GetDC(nullptr);
  HDC srcDc = ::CreateCompatibleDC(screenDc);
  HBITMAP srcBmp = ::CreateCompatibleBitmap(screenDc, srcW, srcH);
  HGDIOBJ oldSrc = ::SelectObject(srcDc, srcBmp);

  // 3-tier UFO-inspired capture cascade with non-blank DIB pixel validation:
  // (1) PW_RENDERFULLCONTENT -> (2) PW_CLIENTONLY / 0 -> (3) Desktop BitBlt
  // fallback.
  auto checkHasPixels = [&]() -> bool {
    ::SelectObject(srcDc, oldSrc);
    const bool okPx = HasVisiblePixels(screenDc, srcBmp, srcW, srcH);
    ::SelectObject(srcDc, srcBmp);
    return okPx;
  };

  BOOL captured = ::PrintWindow(hwnd, srcDc, PW_RENDERFULLCONTENT);
  if (!captured || !checkHasPixels()) {
    captured = ::PrintWindow(hwnd, srcDc, PW_CLIENTONLY);
    if (!captured || !checkHasPixels()) {
      captured = ::PrintWindow(hwnd, srcDc, 0);
    }
  }
  if (!captured || !checkHasPixels()) {
    if (::BitBlt(srcDc, 0, 0, srcW, srcH, screenDc, rc.left, rc.top, SRCCOPY)) {
      captured = TRUE;
      res.usedDesktopFallback = true;
    }
  }

  if (captured && !somItems.empty()) {
    DrawSomAnnotationsOnDc(srcDc, rc, srcW, srcH, somItems);
  }

  int dstW = srcW;
  int dstH = srcH;
  if (maxWidthPx > 0 && srcW > maxWidthPx) {
    const double scale =
        static_cast<double>(maxWidthPx) / static_cast<double>(srcW);
    dstW = maxWidthPx;
    dstH = std::max(
        1, static_cast<int>(std::lround(static_cast<double>(srcH) * scale)));
  }

  HBITMAP finalBmp = srcBmp;
  HDC dstDc = nullptr;
  HBITMAP scaledBmp = nullptr;
  HGDIOBJ oldDst = nullptr;
  if (dstW != srcW || dstH != srcH) {
    dstDc = ::CreateCompatibleDC(screenDc);
    scaledBmp = ::CreateCompatibleBitmap(screenDc, dstW, dstH);
    oldDst = ::SelectObject(dstDc, scaledBmp);
    ::SetStretchBltMode(dstDc, HALFTONE);
    ::StretchBlt(dstDc, 0, 0, dstW, dstH, srcDc, 0, 0, srcW, srcH, SRCCOPY);
    finalBmp = scaledBmp;
  }

  std::vector<unsigned char> pngBytes;
  if (captured) {
    ScopedComInit com;
    ComPtr<IWICImagingFactory> factory;
    if (SUCCEEDED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                     CLSCTX_INPROC_SERVER,
                                     IID_PPV_ARGS(&factory))) &&
        factory) {
      ComPtr<IWICBitmap> wicBitmap;
      ComPtr<IStream> memStream;
      ComPtr<IWICBitmapEncoder> encoder;
      ComPtr<IWICBitmapFrameEncode> frame;
      if (SUCCEEDED(factory->CreateBitmapFromHBITMAP(
              finalBmp, nullptr, WICBitmapIgnoreAlpha, &wicBitmap)) &&
          SUCCEEDED(::CreateStreamOnHGlobal(nullptr, TRUE, &memStream)) &&
          SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr,
                                           &encoder)) &&
          SUCCEEDED(
              encoder->Initialize(memStream.Get(), WICBitmapEncoderNoCache)) &&
          SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
          SUCCEEDED(frame->Initialize(nullptr)) &&
          SUCCEEDED(frame->SetSize(static_cast<UINT>(dstW),
                                   static_cast<UINT>(dstH))) &&
          SUCCEEDED(frame->WriteSource(wicBitmap.Get(), nullptr)) &&
          SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit())) {
        STATSTG stat{};
        if (SUCCEEDED(memStream->Stat(&stat, STATFLAG_NONAME)) &&
            stat.cbSize.QuadPart > 0 &&
            stat.cbSize.QuadPart <= 4 * 1024 * 1024) {
          LARGE_INTEGER zero{};
          memStream->Seek(zero, STREAM_SEEK_SET, nullptr);
          pngBytes.resize(static_cast<std::size_t>(stat.cbSize.QuadPart));
          ULONG readBytes = 0;
          if (FAILED(memStream->Read(pngBytes.data(),
                                     static_cast<ULONG>(pngBytes.size()),
                                     &readBytes)) ||
              readBytes != pngBytes.size()) {
            pngBytes.clear();
          }
        }
      }
    }
  }

  if (dstDc) {
    ::SelectObject(dstDc, oldDst);
    ::DeleteObject(scaledBmp);
    ::DeleteDC(dstDc);
  }
  ::SelectObject(srcDc, oldSrc);
  ::DeleteObject(srcBmp);
  ::DeleteDC(srcDc);
  ::ReleaseDC(nullptr, screenDc);

  if (pngBytes.empty()) {
    res.errorDetail = "Window capture or in-memory PNG encoding failed.";
    return res;
  }

  res.ok = true;
  res.widthPx = dstW;
  res.heightPx = dstH;
  res.pngBase64 = EncodeBase64(pngBytes);
  return res;
}

} // namespace klyro::core
