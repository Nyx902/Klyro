#pragma once

#include <string_view>

namespace klyro::core {

inline constexpr std::wstring_view kVirtualHostName = L"app.klyro.local";
inline constexpr std::wstring_view kAllowedOriginExact = L"https://app.klyro.local";
inline constexpr std::wstring_view kDefaultEntryUri = L"https://app.klyro.local/index.html";
inline constexpr std::wstring_view kSelfTestEntryUri = L"https://app.klyro.local/index.html?selftest=1";

// Returns true iff sourceUrl belongs strictly to https://app.klyro.local (no alternate port,
// userinfo, subdomain suffix, or non-HTTPS scheme).
bool IsAllowedBridgeOrigin(std::wstring_view sourceUrl) noexcept;

// Returns true iff navigationUri targets the packaged local virtual host strictly.
bool IsAllowedNavigationUri(std::wstring_view navigationUri) noexcept;

}  // namespace klyro::core
