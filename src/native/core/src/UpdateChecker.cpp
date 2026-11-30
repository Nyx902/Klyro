#include "klyro/core/UpdateChecker.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <bcrypt.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <vector>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

std::string SafeGetString(const JsonObject& obj, std::wstring_view key) {
    if (!obj.HasKey(key)) return {};
    IJsonValue v = obj.Lookup(key);
    return (v.ValueType() == JsonValueType::String) ? winrt::to_string(v.GetString()) : std::string{};
}

bool IsValidSha256Hex(std::string_view s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

bool ParseUint(std::string_view s, std::uint32_t& out) {
    if (s.empty() || s.size() > 9) return false;
    std::uint32_t val = 0;
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        val = val * 10u + static_cast<std::uint32_t>(c - '0');
    }
    out = val;
    return true;
}

}  // namespace

std::optional<SemVer> ParseSemVer(std::string_view text) {
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
        text.remove_prefix(1);
    }
    std::string_view core = text;
    std::string prerelease;
    const std::size_t dash = text.find('-');
    if (dash != std::string_view::npos) {
        core = text.substr(0, dash);
        prerelease = std::string(text.substr(dash + 1));
    }

    const std::size_t d1 = core.find('.');
    if (d1 == std::string_view::npos) return std::nullopt;
    const std::size_t d2 = core.find('.', d1 + 1);
    if (d2 == std::string_view::npos) return std::nullopt;
    if (core.find('.', d2 + 1) != std::string_view::npos) return std::nullopt;

    SemVer v{};
    if (!ParseUint(core.substr(0, d1), v.major) ||
        !ParseUint(core.substr(d1 + 1, d2 - d1 - 1), v.minor) ||
        !ParseUint(core.substr(d2 + 1), v.patch)) {
        return std::nullopt;
    }
    v.prerelease = std::move(prerelease);
    return v;
}

int CompareSemVer(const SemVer& a, const SemVer& b) noexcept {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.prerelease == b.prerelease) return 0;
    if (a.prerelease.empty()) return 1;   // stable > prerelease
    if (b.prerelease.empty()) return -1;  // prerelease < stable
    return a.prerelease < b.prerelease ? -1 : 1;
}

std::optional<UpdateManifest> ParseUpdateManifestJson(std::string_view jsonUtf8, std::string& outError) {
    JsonObject root;
    if (!JsonObject::TryParse(winrt::to_hstring(jsonUtf8), root)) {
        outError = "Manifest is not valid JSON.";
        return std::nullopt;
    }

    UpdateManifest m{};
    m.version = SafeGetString(root, L"version");
    m.publishedAtUtc = SafeGetString(root, L"publishedAtUtc");
    m.sha256Hex = SafeGetString(root, L"sha256");
    m.downloadUrl = SafeGetString(root, L"downloadUrl");
    m.releaseNotes = SafeGetString(root, L"releaseNotes");

    if (!ParseSemVer(m.version).has_value()) {
        outError = "Manifest version is not valid SemVer.";
        return std::nullopt;
    }
    if (!IsValidSha256Hex(m.sha256Hex)) {
        outError = "Manifest sha256 must be a 64-character hex string.";
        return std::nullopt;
    }
    if (m.downloadUrl.rfind("https://", 0) != 0) {
        outError = "Manifest downloadUrl must use HTTPS.";
        return std::nullopt;
    }
    return m;
}

UpdateCheckEvaluation EvaluateUpdateManifest(std::string_view currentVersion, const UpdateManifest& manifest) {
    UpdateCheckEvaluation eval{};
    eval.currentVersion = std::string(currentVersion);
    eval.candidateVersion = manifest.version;

    const auto cur = ParseSemVer(currentVersion);
    const auto cand = ParseSemVer(manifest.version);
    if (!cur.has_value() || !cand.has_value()) {
        eval.errorDetail = "Invalid SemVer in current or candidate version.";
        return eval;
    }

    eval.valid = true;
    eval.updateAvailable = (CompareSemVer(*cand, *cur) > 0);
    return eval;
}

std::string ComputeFileSha256Hex(const std::filesystem::path& filePath, std::string& outError) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) {
        outError = "Could not open file for SHA-256 verification.";
        return {};
    }

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::array<unsigned char, 32> digest{};

    if (::BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        outError = "BCryptOpenAlgorithmProvider failed.";
        return {};
    }
    if (::BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
        ::BCryptCloseAlgorithmProvider(hAlg, 0);
        outError = "BCryptCreateHash failed.";
        return {};
    }

    std::vector<char> buf(65536);
    bool hashOk = true;
    while (ifs.good()) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            if (::BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(got), 0) != 0) {
                hashOk = false;
                break;
            }
        }
    }
    if (hashOk && ::BCryptFinishHash(hHash, digest.data(), static_cast<ULONG>(digest.size()), 0) != 0) {
        hashOk = false;
    }

    ::BCryptDestroyHash(hHash);
    ::BCryptCloseAlgorithmProvider(hAlg, 0);

    if (!hashOk) {
        outError = "CNG SHA-256 hash computation failed.";
        return {};
    }

    std::string hex;
    hex.reserve(64);
    for (unsigned char b : digest) {
        char pair[3]{};
        std::snprintf(pair, sizeof(pair), "%02x", static_cast<unsigned>(b));
        hex.append(pair, 2);
    }
    return hex;
}

bool VerifyFileSha256Hex(
    const std::filesystem::path& filePath,
    std::string_view expectedSha256Hex,
    std::string& outError) {
    if (!IsValidSha256Hex(expectedSha256Hex)) {
        outError = "Expected SHA-256 hash is malformed.";
        return false;
    }
    const std::string actual = ComputeFileSha256Hex(filePath, outError);
    if (actual.empty()) {
        return false;
    }
    std::string expectedLower(expectedSha256Hex);
    std::transform(expectedLower.begin(), expectedLower.end(), expectedLower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (actual != expectedLower) {
        outError = "SHA-256 mismatch: package integrity verification failed.";
        return false;
    }
    return true;
}

}  // namespace klyro::core
