#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace klyro::core {

struct SemVer {
    std::uint32_t major{0};
    std::uint32_t minor{0};
    std::uint32_t patch{0};
    std::string prerelease;
};

struct UpdateManifest {
    std::string version;
    std::string publishedAtUtc;
    std::string sha256Hex;
    std::string downloadUrl;
    std::string releaseNotes;
};

struct UpdateCheckEvaluation {
    bool valid{false};
    bool updateAvailable{false};
    std::string currentVersion;
    std::string candidateVersion;
    std::string errorDetail;
};

std::optional<SemVer> ParseSemVer(std::string_view text);
// Returns -1 if a < b, 0 if a == b, +1 if a > b.
int CompareSemVer(const SemVer& a, const SemVer& b) noexcept;

// Parses and validates a release manifest (requires HTTPS URL and 64-char hex SHA-256).
std::optional<UpdateManifest> ParseUpdateManifestJson(std::string_view jsonUtf8, std::string& outError);

// Evaluates whether a validated manifest is newer than currentVersion (never auto-installs).
UpdateCheckEvaluation EvaluateUpdateManifest(std::string_view currentVersion, const UpdateManifest& manifest);

// Streams a file through Windows CNG SHA-256 and compares against expectedHex (case-insensitive).
std::string ComputeFileSha256Hex(const std::filesystem::path& filePath, std::string& outError);
bool VerifyFileSha256Hex(
    const std::filesystem::path& filePath,
    std::string_view expectedSha256Hex,
    std::string& outError);

}  // namespace klyro::core
