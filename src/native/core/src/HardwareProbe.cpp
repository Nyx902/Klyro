#include "klyro/core/HardwareProbe.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace klyro::core {
namespace {

using Microsoft::WRL::ComPtr;

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<std::size_t>(needed), '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string ReadCpuBrandString() {
    wchar_t buf[256]{};
    DWORD bytes = sizeof(buf);
    const LSTATUS status = ::RegGetValueW(
        HKEY_LOCAL_MACHINE,
        L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
        L"ProcessorNameString",
        RRF_RT_REG_SZ,
        nullptr,
        buf,
        &bytes);
    if (status != ERROR_SUCCESS) {
        return "Unknown x64 CPU";
    }
    std::string brand = WideToUtf8(buf);
    while (!brand.empty() && (brand.back() == ' ' || brand.back() == '\0')) {
        brand.pop_back();
    }
    return brand.empty() ? "Unknown x64 CPU" : brand;
}

std::filesystem::path DetectOllamaExecutable() {
    std::error_code ec;
    wchar_t* localAppData = nullptr;
    std::size_t len = 0;
    if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 && localAppData != nullptr) {
        std::filesystem::path candidate = std::filesystem::path(localAppData) / L"Programs" / L"Ollama" / L"ollama.exe";
        std::free(localAppData);
        if (std::filesystem::exists(candidate, ec) && std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }

    wchar_t foundPath[MAX_PATH]{};
    if (::SearchPathW(nullptr, L"ollama.exe", nullptr, MAX_PATH, foundPath, nullptr) > 0) {
        return std::filesystem::path(foundPath);
    }
    return {};
}

}  // namespace

std::string ClassifyHardwareTier(const HardwareProfile& hw) {
    if (hw.dedicatedVramMb >= 12000) {
        return "high_vram";
    }
    if (hw.dedicatedVramMb >= 6000) {
        return "mid_vram";
    }
    if (hw.totalRamMb >= 15000) {
        return "low_vram_or_ram";
    }
    return "cpu_light";
}

HardwareProfile ProbeLocalHardware() {
    HardwareProfile hw{};

    SYSTEM_INFO sysInfo{};
    ::GetNativeSystemInfo(&sysInfo);
    hw.logicalCores = sysInfo.dwNumberOfProcessors;
    hw.cpuName = ReadCpuBrandString();

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (::GlobalMemoryStatusEx(&mem)) {
        hw.totalRamMb = mem.ullTotalPhys / (1024ULL * 1024ULL);
        hw.availableRamMb = mem.ullAvailPhys / (1024ULL * 1024ULL);
    }

    // DXGI GPU & dedicated VRAM probe (ignores software WARP adapter).
    ComPtr<IDXGIFactory1> factory;
    if (SUCCEEDED(::CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && factory) {
        std::uint64_t bestVram = 0;
        std::string bestName;
        for (UINT idx = 0;; ++idx) {
            ComPtr<IDXGIAdapter1> adapter;
            if (factory->EnumAdapters1(idx, &adapter) == DXGI_ERROR_NOT_FOUND) {
                break;
            }
            if (!adapter) continue;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(adapter->GetDesc1(&desc))) continue;
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) continue;

            const std::uint64_t vramMb = static_cast<std::uint64_t>(desc.DedicatedVideoMemory) / (1024ULL * 1024ULL);
            if (bestName.empty() || vramMb > bestVram) {
                bestVram = vramMb;
                bestName = WideToUtf8(desc.Description);
            }
        }
        hw.gpuName = bestName.empty() ? "Integrated / Unknown GPU" : bestName;
        hw.dedicatedVramMb = bestVram;
        hw.hasDiscreteGpu = (bestVram >= 2048);
    } else {
        hw.gpuName = "Unknown GPU";
    }

    // Free disk space on %LOCALAPPDATA% drive.
    std::wstring diskProbePath = L"C:\\";
    wchar_t* localAppData = nullptr;
    std::size_t len = 0;
    if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 && localAppData != nullptr) {
        diskProbePath = localAppData;
        std::free(localAppData);
    }
    ULARGE_INTEGER freeBytesAvail{};
    if (::GetDiskFreeSpaceExW(diskProbePath.c_str(), &freeBytesAvail, nullptr, nullptr)) {
        hw.freeDiskMb = freeBytesAvail.QuadPart / (1024ULL * 1024ULL);
    }

    const auto ollamaPath = DetectOllamaExecutable();
    if (!ollamaPath.empty()) {
        hw.ollamaInstalled = true;
        hw.ollamaExecutablePath = WideToUtf8(ollamaPath.wstring());
    }

    hw.hardwareTier = ClassifyHardwareTier(hw);
    return hw;
}

std::vector<ModelRecommendation> RecommendModelsForHardware(const HardwareProfile& hw) {
    const std::string tier = hw.hardwareTier.empty() ? ClassifyHardwareTier(hw) : hw.hardwareTier;
    const auto hasDiskFor = [&](double gb) {
        const std::uint64_t requiredMb = static_cast<std::uint64_t>((gb + 4.0) * 1024.0);
        return hw.freeDiskMb >= requiredMb;
    };

    std::vector<ModelRecommendation> out;

    if (tier == "high_vram") {
        out.push_back({
            "qwen2.5:14b",
            "Qwen 2.5 14B (Primary)",
            9.0,
            true,
            true,
            hasDiskFor(9.0),
            false,
            true,
            "Best balance of Hebrew/English reasoning and tool planning for 12+ GB VRAM.",
        });
        out.push_back({
            "qwen2.5vl:7b",
            "Qwen 2.5 VL 7B (Vision)",
            6.0,
            true,
            true,
            hasDiskFor(6.0),
            true,
            true,
            "Recommended local vision model for screenshot understanding on 12+ GB VRAM.",
        });
        out.push_back({
            "qwen2.5:7b",
            "Qwen 2.5 7B (Fast)",
            4.7,
            false,
            true,
            hasDiskFor(4.7),
            false,
            true,
            "Faster lightweight alternative for quick prompts.",
        });
    } else if (tier == "mid_vram") {
        out.push_back({
            "qwen2.5:7b",
            "Qwen 2.5 7B (Primary)",
            4.7,
            true,
            true,
            hasDiskFor(4.7),
            false,
            true,
            "Strong Hebrew/English text & planning model sized for 6-11 GB VRAM.",
        });
        out.push_back({
            "qwen2.5vl:7b",
            "Qwen 2.5 VL 7B (Vision)",
            6.0,
            false,
            true,
            hasDiskFor(6.0),
            true,
            true,
            "Optional local vision model for screenshot inspection.",
        });
        out.push_back({
            "llama3.2:3b",
            "Llama 3.2 3B (Fast Fallback)",
            2.0,
            false,
            true,
            hasDiskFor(2.0),
            false,
            false,
            "Ultra-fast compact fallback.",
        });
    } else if (tier == "low_vram_or_ram") {
        out.push_back({
            "qwen2.5:3b",
            "Qwen 2.5 3B (Primary)",
            1.9,
            true,
            true,
            hasDiskFor(1.9),
            false,
            true,
            "Responsive Hebrew/English model for CPU/hybrid execution on 16+ GB RAM.",
        });
        out.push_back({
            "llama3.2:3b",
            "Llama 3.2 3B (Fast)",
            2.0,
            false,
            true,
            hasDiskFor(2.0),
            false,
            false,
            "Lightweight English assistant for low-VRAM machines.",
        });
        out.push_back({
            "qwen2.5:7b",
            "Qwen 2.5 7B (Heavier CPU)",
            4.7,
            false,
            hw.totalRamMb >= 16000,
            hasDiskFor(4.7),
            false,
            true,
            "Higher quality but slower on CPU-only inference.",
        });
    } else {
        out.push_back({
            "qwen2.5:1.5b",
            "Qwen 2.5 1.5B (CPU Light)",
            1.0,
            true,
            true,
            hasDiskFor(1.0),
            false,
            true,
            "Compact multilingual model suitable for <16 GB RAM CPU-only setups.",
        });
        out.push_back({
            "llama3.2:1b",
            "Llama 3.2 1B (Minimal)",
            1.3,
            false,
            true,
            hasDiskFor(1.3),
            false,
            false,
            "Smallest fast fallback for constrained memory.",
        });
    }

    return out;
}

std::filesystem::path DefaultSetupStatePath() {
    wchar_t* localAppData = nullptr;
    std::size_t len = 0;
    std::filesystem::path base;
    if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 && localAppData != nullptr) {
        base = std::filesystem::path(localAppData) / L"Klyro";
        std::free(localAppData);
    } else {
        base = std::filesystem::temp_directory_path() / L"Klyro";
    }
    return base / L"setup_state.json";
}

bool LoadFirstRunCompleted(const std::filesystem::path& statePath) {
    std::ifstream ifs(statePath);
    if (!ifs.is_open()) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string content = ss.str();
    return content.find("\"firstRunCompleted\":true") != std::string::npos ||
           content.find("\"firstRunCompleted\": true") != std::string::npos;
}

bool SaveFirstRunCompleted(const std::filesystem::path& statePath, bool completed) {
    std::error_code ec;
    if (statePath.has_parent_path()) {
        std::filesystem::create_directories(statePath.parent_path(), ec);
    }
    const std::filesystem::path tmp = statePath.wstring() + L".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs << "{\"firstRunCompleted\":" << (completed ? "true" : "false") << "}\n";
        ofs.flush();
        if (!ofs.good()) return false;
    }
    return ::MoveFileExW(tmp.c_str(), statePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool StartInstalledOllamaService(const std::string& ollamaExecutablePath, std::string& outMessage) {
    if (ollamaExecutablePath.empty()) {
        outMessage = "Ollama executable was not found on this machine.";
        return false;
    }
    const std::wstring exeW = Utf8ToWide(ollamaExecutablePath);
    std::error_code ec;
    if (!std::filesystem::exists(exeW, ec)) {
        outMessage = "Ollama executable path does not exist.";
        return false;
    }

    std::wstring cmdLine = L"\"" + exeW + L"\" serve";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    const BOOL ok = ::CreateProcessW(
        exeW.c_str(),
        cmdLine.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NO_WINDOW | DETACHED_PROCESS,
        nullptr,
        nullptr,
        &si,
        &pi);
    if (!ok) {
        outMessage = "Failed to start Ollama (Win32 error " + std::to_string(::GetLastError()) + ").";
        return false;
    }
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    outMessage = "Started local Ollama service.";
    return true;
}

}  // namespace klyro::core
