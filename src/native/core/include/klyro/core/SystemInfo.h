#pragma once

#include <cstdint>
#include <string>

namespace klyro::core {

inline constexpr const char* kKlyroAppVersion = "1.0.0-rc.1";
inline constexpr const char* kKlyroDeploymentMode = "unpackaged-self-contained";

struct RuntimeSystemInfo {
    std::string appVersion;
    std::string osBuild;
    std::string arch;
    std::string deploymentMode;
    std::uint32_t processId{0};
};

RuntimeSystemInfo QueryRuntimeSystemInfo();
std::string CurrentUtcIso8601();

}  // namespace klyro::core
