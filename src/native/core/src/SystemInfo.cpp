#include "klyro/core/SystemInfo.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <winternl.h>

#include <cstdio>

namespace klyro::core {
namespace {

using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);

std::string QueryOsBuildString() {
    HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
    if (ntdll != nullptr) {
        auto rtlGetVersion =
            reinterpret_cast<RtlGetVersionFn>(::GetProcAddress(ntdll, "RtlGetVersion"));
        if (rtlGetVersion != nullptr) {
            RTL_OSVERSIONINFOW info{};
            info.dwOSVersionInfoSize = sizeof(info);
            if (rtlGetVersion(&info) == 0) {
                char buf[64]{};
                const char* family =
                    (info.dwMajorVersion == 10 && info.dwBuildNumber >= 22000) ? "Windows 11" : "Windows";
                std::snprintf(
                    buf,
                    sizeof(buf),
                    "%s (%lu.%lu.%lu)",
                    family,
                    info.dwMajorVersion,
                    info.dwMinorVersion,
                    info.dwBuildNumber);
                return std::string(buf);
            }
        }
    }
    return "Windows 11 (unknown build)";
}

}  // namespace

RuntimeSystemInfo QueryRuntimeSystemInfo() {
    RuntimeSystemInfo info{};
    info.appVersion = kKlyroAppVersion;
    info.osBuild = QueryOsBuildString();
#if defined(_M_AMD64)
    info.arch = "x64";
#elif defined(_M_ARM64)
    info.arch = "arm64";
#else
    info.arch = "unknown";
#endif
    info.deploymentMode = kKlyroDeploymentMode;
    info.processId = static_cast<std::uint32_t>(::GetCurrentProcessId());
    return info;
}

std::string CurrentUtcIso8601() {
    SYSTEMTIME st{};
    ::GetSystemTime(&st);
    char buf[32]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
        static_cast<unsigned>(st.wYear),
        static_cast<unsigned>(st.wMonth),
        static_cast<unsigned>(st.wDay),
        static_cast<unsigned>(st.wHour),
        static_cast<unsigned>(st.wMinute),
        static_cast<unsigned>(st.wSecond),
        static_cast<unsigned>(st.wMilliseconds));
    return std::string(buf);
}

}  // namespace klyro::core
