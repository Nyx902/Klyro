#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

struct FileEntryInfo {
    std::string relativePath;
    bool isDirectory{false};
    std::uint64_t sizeBytes{0};
};

struct FileSearchMatch {
    std::string relativePath;
    std::size_t byteOffset{0};
    std::string snippet;
};

struct FileOpReceipt {
    bool ok{false};
    bool verified{false};
    std::string canonicalPath;
    std::string sha256Hex;
    std::string errorCode;
    std::string errorDetail;
};

// Path safety validators
bool IsPathWithinScope(const std::filesystem::path& scopedRoot, const std::filesystem::path& candidatePath);
bool IsRestrictedSystemPath(const std::filesystem::path& candidatePath);

// Bounded, Unicode/Hebrew-safe filesystem broker operations
std::vector<FileEntryInfo> ListDirectoryScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetDir,
    std::size_t maxEntries = 200);

bool ReadTextFileScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetFile,
    std::string& outContentUtf8,
    std::string& outError,
    std::size_t maxBytes = 262144);

FileOpReceipt WriteTextFileAtomicScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetFile,
    std::string_view contentUtf8,
    bool allowOverwrite = false);

FileOpReceipt MoveOrRenameFileScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& sourceFile,
    const std::filesystem::path& destFile,
    bool allowOverwrite = false);

std::vector<FileSearchMatch> SearchTextInScope(
    const std::filesystem::path& scopedRoot,
    std::string_view queryUtf8,
    std::size_t maxFiles = 200);

std::string HashFileSha256Scoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetFile,
    std::string& outError);

}  // namespace klyro::core
