#include "klyro/core/ProcessBroker.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <algorithm>
#include <chrono>

namespace klyro::core {
namespace {

std::wstring QuoteWin32Arg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return arg;
    }
    std::wstring quoted = L"\"";
    for (auto it = arg.begin(); ; ++it) {
        std::size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == arg.end()) {
            quoted.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            quoted.append(backslashes * 2 + 1, L'\\');
            quoted.push_back(L'"');
        } else {
            quoted.append(backslashes, L'\\');
            quoted.push_back(*it);
        }
    }
    quoted.push_back(L'"');
    return quoted;
}

}  // namespace

ProcessExecResult ExecuteProgramBounded(
    const std::filesystem::path& executablePath,
    const std::vector<std::wstring>& args,
    const std::filesystem::path& workingDir,
    std::uint32_t timeoutMs,
    std::atomic<bool>& cancelFlag) {
    ProcessExecResult res{};
    if (cancelFlag.load(std::memory_order_acquire)) {
        res.cancelled = true;
        return res;
    }
    if (executablePath.empty()) {
        res.errorDetail = "Executable path is required.";
        return res;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!::CreatePipe(&readPipe, &writePipe, &sa, 0)) {
        res.errorDetail = "CreatePipe failed.";
        return res;
    }
    ::SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmdLine = QuoteWin32Arg(executablePath.wstring());
    for (const std::wstring& a : args) {
        cmdLine += L' ';
        cmdLine += QuoteWin32Arg(a);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;

    PROCESS_INFORMATION pi{};
    const wchar_t* cwdPtr = workingDir.empty() ? nullptr : workingDir.c_str();
    const BOOL started = ::CreateProcessW(
        executablePath.c_str(),
        cmdLine.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        cwdPtr,
        &si,
        &pi);

    ::CloseHandle(writePipe);

    if (!started) {
        ::CloseHandle(readPipe);
        res.errorDetail = "CreateProcessW failed (Win32 error " + std::to_string(::GetLastError()) + ").";
        return res;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    constexpr std::size_t kMaxOutputBytes = 65536;
    char buf[1024];

    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            res.cancelled = true;
            ::TerminateProcess(pi.hProcess, 1);
            break;
        }

        DWORD avail = 0;
        if (::PeekNamedPipe(readPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD bytesRead = 0;
            const DWORD toRead = avail > sizeof(buf) ? static_cast<DWORD>(sizeof(buf)) : avail;
            if (::ReadFile(readPipe, buf, toRead, &bytesRead, nullptr) && bytesRead > 0) {
                if (res.stdoutText.size() < kMaxOutputBytes) {
                    const std::size_t room = kMaxOutputBytes - res.stdoutText.size();
                    res.stdoutText.append(buf, std::min<std::size_t>(bytesRead, room));
                }
            }
        }

        const DWORD waitRes = ::WaitForSingleObject(pi.hProcess, 25);
        if (waitRes == WAIT_OBJECT_0) {
            // Drain any remaining buffered pipe output
            while (::PeekNamedPipe(readPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                DWORD bytesRead = 0;
                const DWORD toRead = avail > sizeof(buf) ? static_cast<DWORD>(sizeof(buf)) : avail;
                if (!::ReadFile(readPipe, buf, toRead, &bytesRead, nullptr) || bytesRead == 0) break;
                if (res.stdoutText.size() < kMaxOutputBytes) {
                    const std::size_t room = kMaxOutputBytes - res.stdoutText.size();
                    res.stdoutText.append(buf, std::min<std::size_t>(bytesRead, room));
                }
            }
            DWORD exitCode = 0;
            ::GetExitCodeProcess(pi.hProcess, &exitCode);
            res.exitCode = static_cast<std::uint32_t>(exitCode);
            res.ok = (exitCode == 0);
            break;
        }

        if (std::chrono::steady_clock::now() >= deadline) {
            res.timedOut = true;
            ::TerminateProcess(pi.hProcess, 1);
            res.errorDetail = "Process timed out after " + std::to_string(timeoutMs) + "ms.";
            break;
        }
    }

    ::CloseHandle(readPipe);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return res;
}

}  // namespace klyro::core
