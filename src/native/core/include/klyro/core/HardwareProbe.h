#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace klyro::core {

struct HardwareProfile {
    std::string cpuName;
    std::uint32_t logicalCores{0};
    std::uint64_t totalRamMb{0};
    std::uint64_t availableRamMb{0};
    std::string gpuName;
    std::uint64_t dedicatedVramMb{0};
    bool hasDiscreteGpu{false};
    std::uint64_t freeDiskMb{0};
    std::string hardwareTier;  // "high_vram" | "mid_vram" | "low_vram_or_ram" | "cpu_light"
    bool ollamaInstalled{false};
    std::string ollamaExecutablePath;
};

struct ModelRecommendation {
    std::string tag;
    std::string displayName;
    double estimatedDownloadGb{0.0};
    bool recommended{false};
    bool fitsHardware{false};
    bool diskSpaceSufficient{false};
    bool supportsVision{false};
    bool supportsHebrew{false};
    std::string reason;
};

// Probes the current Windows 11 machine (CPU, RAM, DXGI GPU/VRAM, %LOCALAPPDATA% free disk, local ollama.exe).
HardwareProfile ProbeLocalHardware();

// Pure deterministic recommendation engine (unit-testable with synthetic hardware profiles).
std::string ClassifyHardwareTier(const HardwareProfile& hw);
std::vector<ModelRecommendation> RecommendModelsForHardware(const HardwareProfile& hw);

// Setup state persistence (%LOCALAPPDATA%\Klyro\setup_state.json).
std::filesystem::path DefaultSetupStatePath();
bool LoadFirstRunCompleted(const std::filesystem::path& statePath);
bool SaveFirstRunCompleted(const std::filesystem::path& statePath, bool completed);

// Consent-gated helper: launches installed ollama.exe serve detached (no shell).
bool StartInstalledOllamaService(const std::string& ollamaExecutablePath, std::string& outMessage);

}  // namespace klyro::core
