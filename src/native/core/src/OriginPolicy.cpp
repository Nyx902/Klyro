#include "klyro/core/OriginPolicy.h"

#include <cwctype>

namespace klyro::core {
namespace {

bool EqualsCaseInsensitiveAscii(std::wstring_view a, std::wstring_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const wchar_t ca = a[i];
        const wchar_t cb = b[i];
        const wchar_t la = (ca >= L'A' && ca <= L'Z') ? static_cast<wchar_t>(ca + (L'a' - L'A')) : ca;
        const wchar_t lb = (cb >= L'A' && cb <= L'Z') ? static_cast<wchar_t>(cb + (L'a' - L'A')) : cb;
        if (la != lb) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool IsAllowedBridgeOrigin(std::wstring_view sourceUrl) noexcept {
    if (sourceUrl.size() < kAllowedOriginExact.size()) {
        return false;
    }
    const std::wstring_view prefix = sourceUrl.substr(0, kAllowedOriginExact.size());
    if (!EqualsCaseInsensitiveAscii(prefix, kAllowedOriginExact)) {
        return false;
    }
    if (sourceUrl.size() == kAllowedOriginExact.size()) {
        return true;
    }
    const wchar_t boundary = sourceUrl[kAllowedOriginExact.size()];
    return boundary == L'/' || boundary == L'?' || boundary == L'#';
}

bool IsAllowedNavigationUri(std::wstring_view navigationUri) noexcept {
    return IsAllowedBridgeOrigin(navigationUri);
}

}  // namespace klyro::core
