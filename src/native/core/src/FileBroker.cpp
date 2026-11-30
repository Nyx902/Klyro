#include "klyro/core/FileBroker.h"
#include "klyro/core/TaskEngine.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <winrt/base.h>

#include <algorithm>
#include <cwctype>
#include <fstream>

namespace klyro::core {
namespace {

std::wstring ToLowerWide(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

std::string PathToUtf8(const std::filesystem::path& p) {
    return winrt::to_string(p.wstring());
}

}  // namespace

bool IsRestrictedSystemPath(const std::filesystem::path& candidatePath) {
    std::error_code ec;
    const std::filesystem::path norm = std::filesystem::weakly_canonical(candidatePath, ec);
    const std::wstring lower = ToLowerWide((ec ? candidatePath : norm).wstring());

    static constexpr std::wstring_view kRestrictedFragments[] = {
        L"\\windows\\",
        L"\\windows",
        L"\\program files\\",
        L"\\program files (x86)\\",
        L"\\programdata\\",
        L"\\appdata\\local\\google\\chrome\\user data",
        L"\\appdata\\local\\microsoft\\edge\\user data",
        L"\\appdata\\roaming\\mozilla\\firefox\\profiles",
        L"\\appdata\\local\\microsoft\\credentials",
        L"\\appdata\\roaming\\microsoft\\credentials",
        L"\\.ssh\\",
        L"\\.aws\\",
    };

    for (std::wstring_view frag : kRestrictedFragments) {
        if (lower.find(frag) != std::wstring::npos) {
            return true;
        }
    }
    return false;
}

bool IsPathWithinScope(const std::filesystem::path& scopedRoot, const std::filesystem::path& candidatePath) {
    if (scopedRoot.empty() || candidatePath.empty()) {
        return false;
    }
    std::error_code ec1, ec2;
    const std::filesystem::path normRoot = std::filesystem::weakly_canonical(scopedRoot, ec1);
    const std::filesystem::path normCand = std::filesystem::weakly_canonical(candidatePath, ec2);
    if (ec1 || ec2) {
        return false;
    }

    std::wstring rootStr = ToLowerWide(normRoot.wstring());
    std::wstring candStr = ToLowerWide(normCand.wstring());

    while (rootStr.size() > 3 && (rootStr.back() == L'\\' || rootStr.back() == L'/')) {
        rootStr.pop_back();
    }

    if (candStr.size() < rootStr.size()) {
        return false;
    }
    if (candStr.compare(0, rootStr.size(), rootStr) != 0) {
        return false;
    }
    if (candStr.size() == rootStr.size()) {
        return true;
    }
    const wchar_t sep = candStr[rootStr.size()];
    return sep == L'\\' || sep == L'/';
}

std::vector<FileEntryInfo> ListDirectoryScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetDir,
    std::size_t maxEntries) {
    std::vector<FileEntryInfo> out;
    if (!IsPathWithinScope(scopedRoot, targetDir) || IsRestrictedSystemPath(targetDir)) {
        return out;
    }

    std::error_code ec;
    if (!std::filesystem::exists(targetDir, ec) || !std::filesystem::is_directory(targetDir, ec)) {
        return out;
    }

    for (auto it = std::filesystem::recursive_directory_iterator(
             targetDir, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (out.size() >= maxEntries) {
            break;
        }
        const auto& entry = *it;
        std::error_code relEc;
        const auto rel = std::filesystem::relative(entry.path(), scopedRoot, relEc);
        FileEntryInfo info{};
        info.relativePath = PathToUtf8(relEc ? entry.path().filename() : rel);
        info.isDirectory = entry.is_directory(relEc);
        info.sizeBytes = info.isDirectory ? 0 : entry.file_size(relEc);
        out.push_back(std::move(info));
    }
    return out;
}

bool ReadTextFileScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetFile,
    std::string& outContentUtf8,
    std::string& outError,
    std::size_t maxBytes) {
    if (!IsPathWithinScope(scopedRoot, targetFile)) {
        outError = "PATH_OUT_OF_SCOPE";
        return false;
    }
    if (IsRestrictedSystemPath(targetFile)) {
        outError = "RESTRICTED_PATH";
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(targetFile, ec) || !std::filesystem::is_regular_file(targetFile, ec)) {
        outError = "FILE_NOT_FOUND";
        return false;
    }
    const auto sz = std::filesystem::file_size(targetFile, ec);
    if (ec || sz > maxBytes) {
        outError = "FILE_TOO_LARGE";
        return false;
    }
    std::ifstream in(targetFile, std::ios::binary);
    if (!in.is_open()) {
        outError = "FILE_OPEN_FAILED";
        return false;
    }
    outContentUtf8.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return true;
}

FileOpReceipt WriteTextFileAtomicScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetFile,
    std::string_view contentUtf8,
    bool allowOverwrite) {
    FileOpReceipt receipt{};
    if (!IsPathWithinScope(scopedRoot, targetFile)) {
        receipt.errorCode = "PATH_OUT_OF_SCOPE";
        receipt.errorDetail = "Target file escapes the authorized task root.";
        return receipt;
    }
    if (IsRestrictedSystemPath(targetFile)) {
        receipt.errorCode = "RESTRICTED_PATH";
        receipt.errorDetail = "Refused write to a restricted system or credential directory.";
        return receipt;
    }

    std::error_code ec;
    const bool exists = std::filesystem::exists(targetFile, ec);
    if (exists && !allowOverwrite) {
        receipt.errorCode = "OVERWRITE_REQUIRES_APPROVAL";
        receipt.errorDetail = "Target file already exists and overwrite was not explicitly authorized.";
        return receipt;
    }

    if (targetFile.has_parent_path()) {
        std::filesystem::create_directories(targetFile.parent_path(), ec);
    }

    const std::wstring tmpPath = targetFile.wstring() + L".klyro.tmp";
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            receipt.errorCode = "WRITE_FAILED";
            receipt.errorDetail = "Could not open temporary file for atomic write.";
            return receipt;
        }
        out.write(contentUtf8.data(), static_cast<std::streamsize>(contentUtf8.size()));
        out.flush();
        if (!out.good()) {
            receipt.errorCode = "WRITE_FAILED";
            receipt.errorDetail = "Failed writing file contents.";
            return receipt;
        }
    }

    const DWORD flags = MOVEFILE_WRITE_THROUGH | (allowOverwrite ? MOVEFILE_REPLACE_EXISTING : 0u);
    if (!::MoveFileExW(tmpPath.c_str(), targetFile.c_str(), flags)) {
        ::DeleteFileW(tmpPath.c_str());
        receipt.errorCode = "ATOMIC_RENAME_FAILED";
        receipt.errorDetail = "Atomic replace failed (Win32 error " + std::to_string(::GetLastError()) + ").";
        return receipt;
    }

    // Postcondition verification: read back and verify SHA-256 hash matches written payload.
    const std::string expectedHash = ComputeSha256Hex(contentUtf8);
    std::string readBack;
    std::string readErr;
    if (!ReadTextFileScoped(scopedRoot, targetFile, readBack, readErr, contentUtf8.size() + 64)) {
        receipt.errorCode = "POSTCONDITION_READBACK_FAILED";
        receipt.errorDetail = readErr;
        return receipt;
    }

    const std::string actualHash = ComputeSha256Hex(readBack);
    receipt.ok = true;
    receipt.verified = (actualHash == expectedHash);
    receipt.canonicalPath = PathToUtf8(std::filesystem::weakly_canonical(targetFile, ec));
    receipt.sha256Hex = actualHash;
    if (!receipt.verified) {
        receipt.errorCode = "HASH_MISMATCH";
        receipt.errorDetail = "Read-back SHA-256 did not match written payload.";
    }
    return receipt;
}

FileOpReceipt MoveOrRenameFileScoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& sourceFile,
    const std::filesystem::path& destFile,
    bool allowOverwrite) {
    FileOpReceipt receipt{};
    if (!IsPathWithinScope(scopedRoot, sourceFile) || !IsPathWithinScope(scopedRoot, destFile)) {
        receipt.errorCode = "PATH_OUT_OF_SCOPE";
        receipt.errorDetail = "Source or destination escapes the authorized task root.";
        return receipt;
    }
    if (IsRestrictedSystemPath(sourceFile) || IsRestrictedSystemPath(destFile)) {
        receipt.errorCode = "RESTRICTED_PATH";
        receipt.errorDetail = "Refused move involving restricted path.";
        return receipt;
    }

    std::error_code ec;
    if (!std::filesystem::exists(sourceFile, ec)) {
        receipt.errorCode = "SOURCE_NOT_FOUND";
        receipt.errorDetail = "Source file does not exist.";
        return receipt;
    }
    if (std::filesystem::exists(destFile, ec) && !allowOverwrite) {
        receipt.errorCode = "DESTINATION_EXISTS";
        receipt.errorDetail = "Destination exists and overwrite was not authorized.";
        return receipt;
    }

    std::string hashErr;
    const std::string beforeHash = HashFileSha256Scoped(scopedRoot, sourceFile, hashErr);

    if (destFile.has_parent_path()) {
        std::filesystem::create_directories(destFile.parent_path(), ec);
    }

    const DWORD flags = MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH |
                        (allowOverwrite ? MOVEFILE_REPLACE_EXISTING : 0u);
    if (!::MoveFileExW(sourceFile.c_str(), destFile.c_str(), flags)) {
        receipt.errorCode = "MOVE_FAILED";
        receipt.errorDetail = "MoveFileExW failed (Win32 error " + std::to_string(::GetLastError()) + ").";
        return receipt;
    }

    const bool oldMissing = !std::filesystem::exists(sourceFile, ec);
    const bool newExists = std::filesystem::exists(destFile, ec);
    const std::string afterHash = HashFileSha256Scoped(scopedRoot, destFile, hashErr);

    receipt.ok = true;
    receipt.verified = oldMissing && newExists && !beforeHash.empty() && (beforeHash == afterHash);
    receipt.canonicalPath = PathToUtf8(std::filesystem::weakly_canonical(destFile, ec));
    receipt.sha256Hex = afterHash;
    return receipt;
}

std::vector<FileSearchMatch> SearchTextInScope(
    const std::filesystem::path& scopedRoot,
    std::string_view queryUtf8,
    std::size_t maxFiles) {
    std::vector<FileSearchMatch> matches;
    if (queryUtf8.empty() || IsRestrictedSystemPath(scopedRoot)) {
        return matches;
    }

    std::error_code ec;
    if (!std::filesystem::exists(scopedRoot, ec)) {
        return matches;
    }

    std::size_t scanned = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(
             scopedRoot, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (scanned >= maxFiles) break;
        const auto& entry = *it;
        if (!entry.is_regular_file(ec)) continue;
        ++scanned;

        std::string content;
        std::string err;
        if (!ReadTextFileScoped(scopedRoot, entry.path(), content, err, 262144)) {
            continue;
        }
        const std::size_t pos = content.find(queryUtf8);
        if (pos != std::string::npos) {
            const std::size_t start = (pos > 24) ? (pos - 24) : 0;
            const std::size_t len = std::min<std::size_t>(96, content.size() - start);
            std::error_code relEc;
            const auto rel = std::filesystem::relative(entry.path(), scopedRoot, relEc);
            matches.push_back(FileSearchMatch{
                .relativePath = PathToUtf8(relEc ? entry.path().filename() : rel),
                .byteOffset = pos,
                .snippet = content.substr(start, len),
            });
        }
    }
    return matches;
}

std::string HashFileSha256Scoped(
    const std::filesystem::path& scopedRoot,
    const std::filesystem::path& targetFile,
    std::string& outError) {
    std::string content;
    if (!ReadTextFileScoped(scopedRoot, targetFile, content, outError, 4 * 1024 * 1024)) {
        return {};
    }
    return ComputeSha256Hex(content);
}

}  // namespace klyro::core
