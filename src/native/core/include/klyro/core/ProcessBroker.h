#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace klyro::core {

struct ProcessExecResult {
    bool ok{false};
    bool timedOut{false};
    bool cancelled{false};
    std::uint32_t exitCode{0};
    std::string stdoutText;
    std::string errorDetail;
};

// Safely executes an explicit executable path with a quoted argument array via CreateProcessW
// (never concatenates raw shell command strings). Enforces finite timeout and atomic cancellation.
ProcessExecResult ExecuteProgramBounded(
    const std::filesystem::path& executablePath,
    const std::vector<std::wstring>& args,
    const std::filesystem::path& workingDir,
    std::uint32_t timeoutMs,
    std::atomic<bool>& cancelFlag);

}  // namespace klyro::core
