#include "klyro/core/McpBroker.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string SafeGetString(const JsonObject& obj, std::wstring_view key) {
    if (!obj.HasKey(key)) return {};
    const IJsonValue val = obj.Lookup(key);
    if (val.ValueType() != JsonValueType::String) return {};
    return winrt::to_string(val.GetString());
}

std::wstring QuoteWin32Arg(std::wstring_view arg) {
    if (arg.empty()) return L"\"\"";
    if (arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
        return std::wstring(arg);
    }
    std::wstring out = L"\"";
    for (auto it = arg.begin();; ++it) {
        unsigned numBackslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++numBackslashes;
        }
        if (it == arg.end()) {
            out.append(numBackslashes * 2u, L'\\');
            break;
        } else if (*it == L'"') {
            out.append(numBackslashes * 2u + 1u, L'\\');
            out.push_back(L'"');
        } else {
            out.append(numBackslashes, L'\\');
            out.push_back(*it);
        }
    }
    out.push_back(L'"');
    return out;
}

std::vector<std::string> RunStdioJsonRpcSession(
    const McpServerConfig& server,
    const std::vector<std::string>& requestsToSend,
    std::size_t expectedResponseCount,
    std::uint32_t timeoutMs,
    std::atomic<bool>& cancelFlag,
    std::string& outError) {
    std::vector<std::string> responses;
    if (server.executablePath.empty() || !std::filesystem::exists(server.executablePath)) {
        outError = "MCP server executable does not exist on disk.";
        return responses;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE childStdoutRead = nullptr, childStdoutWrite = nullptr;
    HANDLE childStdinRead = nullptr, childStdinWrite = nullptr;
    if (!::CreatePipe(&childStdoutRead, &childStdoutWrite, &sa, 0) ||
        !::CreatePipe(&childStdinRead, &childStdinWrite, &sa, 0)) {
        if (childStdoutRead) ::CloseHandle(childStdoutRead);
        if (childStdoutWrite) ::CloseHandle(childStdoutWrite);
        if (childStdinRead) ::CloseHandle(childStdinRead);
        if (childStdinWrite) ::CloseHandle(childStdinWrite);
        outError = "Failed to create stdio pipes for MCP child process.";
        return responses;
    }
    ::SetHandleInformation(childStdoutRead, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(childStdinWrite, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmdLine = QuoteWin32Arg(server.executablePath.wstring());
    for (const std::wstring& a : server.args) {
        cmdLine.push_back(L' ');
        cmdLine.append(QuoteWin32Arg(a));
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = childStdinRead;
    si.hStdOutput = childStdoutWrite;
    si.hStdError = childStdoutWrite;

    PROCESS_INFORMATION pi{};
    const std::wstring workDirW = server.workingDir.empty()
                                      ? server.executablePath.parent_path().wstring()
                                      : server.workingDir.wstring();
    const BOOL ok = ::CreateProcessW(
        server.executablePath.c_str(),
        cmdLine.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        workDirW.empty() ? nullptr : workDirW.c_str(),
        &si,
        &pi);

    ::CloseHandle(childStdoutWrite);
    ::CloseHandle(childStdinRead);

    if (!ok) {
        ::CloseHandle(childStdoutRead);
        ::CloseHandle(childStdinWrite);
        outError = "CreateProcessW failed for MCP server.";
        return responses;
    }

    for (const std::string& msg : requestsToSend) {
        const std::string line = msg + "\n";
        DWORD written = 0;
        ::WriteFile(childStdinWrite, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    }

    std::string buffer;
    char chunk[4096];
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (responses.size() < expectedResponseCount) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            outError = "Cancelled.";
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            outError = "MCP stdio server timed out awaiting response.";
            break;
        }
        DWORD avail = 0;
        if (!::PeekNamedPipe(childStdoutRead, nullptr, 0, nullptr, &avail, nullptr)) {
            break;
        }
        if (avail == 0) {
            DWORD exitCode = 0;
            if (::GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode != STILL_ACTIVE) {
                // Drain any final bytes already flushed to the pipe before breaking.
                if (!::PeekNamedPipe(childStdoutRead, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) {
                    break;
                }
            } else {
                ::Sleep(15);
                continue;
            }
        }
        DWORD bytesRead = 0;
        if (!::ReadFile(childStdoutRead, chunk, sizeof(chunk), &bytesRead, nullptr) || bytesRead == 0) {
            break;
        }
        buffer.append(chunk, bytesRead);
        std::size_t nl = 0;
        while ((nl = buffer.find('\n')) != std::string::npos) {
            std::string line = buffer.substr(0, nl);
            buffer.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty() && line.front() == '{') {
                responses.push_back(std::move(line));
            }
        }
    }
    if (!buffer.empty() && buffer.front() == '{') {
        if (buffer.back() == '\r') buffer.pop_back();
        responses.push_back(std::move(buffer));
    }

    ::CloseHandle(childStdinWrite);
    ::TerminateProcess(pi.hProcess, 0);
    ::WaitForSingleObject(pi.hProcess, 500);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    ::CloseHandle(childStdoutRead);
    return responses;
}

}  // namespace

RiskLevel ClassifyMcpToolRisk(std::string_view toolName, std::string_view description) noexcept {
    const std::string text = ToLowerAscii(std::string(toolName) + " " + std::string(description));
    for (const char* mutKw : {"write", "create", "edit", "delete", "remove", "exec", "shell", "run",
                              "command", "send", "post", "click", "type", "drop", "modify", "kill"}) {
        if (text.find(mutKw) != std::string::npos) {
            return RiskLevel::R3_Sensitive;
        }
    }
    return RiskLevel::R0_Observe;
}

std::string BuildMcpInitializeRequestJson(int id) {
    JsonObject params;
    params.Insert(L"protocolVersion", JsonValue::CreateStringValue(L"2024-11-05"));
    params.Insert(L"capabilities", JsonObject{});
    JsonObject clientInfo;
    clientInfo.Insert(L"name", JsonValue::CreateStringValue(L"Klyro"));
    clientInfo.Insert(L"version", JsonValue::CreateStringValue(L"1.0.0"));
    params.Insert(L"clientInfo", clientInfo);

    JsonObject req;
    req.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
    req.Insert(L"id", JsonValue::CreateNumberValue(static_cast<double>(id)));
    req.Insert(L"method", JsonValue::CreateStringValue(L"initialize"));
    req.Insert(L"params", params);
    return winrt::to_string(req.Stringify());
}

std::string BuildMcpInitializedNotificationJson() {
    JsonObject req;
    req.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
    req.Insert(L"method", JsonValue::CreateStringValue(L"notifications/initialized"));
    return winrt::to_string(req.Stringify());
}

std::string BuildMcpListToolsRequestJson(int id) {
    JsonObject req;
    req.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
    req.Insert(L"id", JsonValue::CreateNumberValue(static_cast<double>(id)));
    req.Insert(L"method", JsonValue::CreateStringValue(L"tools/list"));
    req.Insert(L"params", JsonObject{});
    return winrt::to_string(req.Stringify());
}

std::string BuildMcpCallToolRequestJson(int id, std::string_view toolName, std::string_view argumentsJson) {
    JsonObject params;
    params.Insert(L"name", JsonValue::CreateStringValue(winrt::to_hstring(toolName)));
    JsonObject argsObj{nullptr};
    if (!argumentsJson.empty() && JsonObject::TryParse(winrt::to_hstring(argumentsJson), argsObj)) {
        params.Insert(L"arguments", argsObj);
    } else {
        params.Insert(L"arguments", JsonObject{});
    }

    JsonObject req;
    req.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
    req.Insert(L"id", JsonValue::CreateNumberValue(static_cast<double>(id)));
    req.Insert(L"method", JsonValue::CreateStringValue(L"tools/call"));
    req.Insert(L"params", params);
    return winrt::to_string(req.Stringify());
}

std::vector<McpToolDescriptor> ParseMcpToolsListResponse(
    std::string_view serverId,
    std::string_view jsonRpcLine) {
    std::vector<McpToolDescriptor> tools;
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(jsonRpcLine), root)) return tools;
    if (!root.HasKey(L"result") || root.Lookup(L"result").ValueType() != JsonValueType::Object) return tools;
    const JsonObject result = root.GetNamedObject(L"result");
    if (!result.HasKey(L"tools") || result.Lookup(L"tools").ValueType() != JsonValueType::Array) return tools;

    const JsonArray arr = result.GetNamedArray(L"tools");
    for (uint32_t i = 0; i < arr.Size(); ++i) {
        if (arr.GetAt(i).ValueType() != JsonValueType::Object) continue;
        const JsonObject item = arr.GetAt(i).GetObject();
        McpToolDescriptor d{};
        d.serverId = std::string(serverId);
        d.name = SafeGetString(item, L"name");
        if (d.name.empty()) continue;
        d.description = SafeGetString(item, L"description");
        if (item.HasKey(L"inputSchema") && item.Lookup(L"inputSchema").ValueType() == JsonValueType::Object) {
            d.inputSchemaJson = winrt::to_string(item.GetNamedObject(L"inputSchema").Stringify());
        } else {
            d.inputSchemaJson = R"({"type":"object"})";
        }
        d.risk = ClassifyMcpToolRisk(d.name, d.description);
        tools.push_back(std::move(d));
    }
    return tools;
}

McpCallResult ParseMcpCallToolResponse(std::string_view jsonRpcLine) {
    McpCallResult res{};
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(jsonRpcLine), root)) {
        res.errorDetail = "Invalid JSON-RPC response.";
        return res;
    }
    if (root.HasKey(L"error") && root.Lookup(L"error").ValueType() == JsonValueType::Object) {
        const JsonObject err = root.GetNamedObject(L"error");
        res.errorDetail = SafeGetString(err, L"message");
        if (res.errorDetail.empty()) res.errorDetail = "MCP server returned JSON-RPC error.";
        return res;
    }
    if (!root.HasKey(L"result") || root.Lookup(L"result").ValueType() != JsonValueType::Object) {
        res.errorDetail = "Missing result field in MCP tools/call response.";
        return res;
    }
    const JsonObject result = root.GetNamedObject(L"result");
    const bool isError = result.HasKey(L"isError") &&
                         result.Lookup(L"isError").ValueType() == JsonValueType::Boolean &&
                         result.GetNamedBoolean(L"isError");

    std::ostringstream oss;
    if (result.HasKey(L"content") && result.Lookup(L"content").ValueType() == JsonValueType::Array) {
        const JsonArray arr = result.GetNamedArray(L"content");
        for (uint32_t i = 0; i < arr.Size(); ++i) {
            if (arr.GetAt(i).ValueType() != JsonValueType::Object) continue;
            const std::string t = SafeGetString(arr.GetAt(i).GetObject(), L"text");
            if (!t.empty()) {
                if (oss.tellp() > 0) oss << "\n";
                oss << t;
            }
        }
    }
    if (oss.tellp() == 0) {
        oss << winrt::to_string(result.Stringify());
    }
    res.contentText = oss.str();
    res.ok = !isError;
    if (isError) res.errorDetail = res.contentText;
    return res;
}

McpBroker::McpBroker(std::filesystem::path configPath) : m_configPath(std::move(configPath)) {}

void McpBroker::LoadConfig() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_servers.clear();
    if (m_configPath.empty() || !std::filesystem::exists(m_configPath)) return;

    std::ifstream ifs(m_configPath, std::ios::binary);
    if (!ifs.is_open()) return;
    std::ostringstream ss;
    ss << ifs.rdbuf();

    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(ss.str()), root)) return;
    if (!root.HasKey(L"servers") || root.Lookup(L"servers").ValueType() != JsonValueType::Array) return;
    const JsonArray arr = root.GetNamedArray(L"servers");
    for (uint32_t i = 0; i < arr.Size(); ++i) {
        if (arr.GetAt(i).ValueType() != JsonValueType::Object) continue;
        const JsonObject item = arr.GetAt(i).GetObject();
        McpServerConfig s{};
        s.id = SafeGetString(item, L"id");
        const std::string exe = SafeGetString(item, L"executablePath");
        if (s.id.empty() || exe.empty()) continue;
        s.executablePath = std::filesystem::path(winrt::to_hstring(exe).c_str());
        if (const std::string wd = SafeGetString(item, L"workingDir"); !wd.empty()) {
            s.workingDir = std::filesystem::path(winrt::to_hstring(wd).c_str());
        }
        s.enabled = item.HasKey(L"enabled") && item.Lookup(L"enabled").ValueType() == JsonValueType::Boolean &&
                    item.GetNamedBoolean(L"enabled");
        if (item.HasKey(L"args") && item.Lookup(L"args").ValueType() == JsonValueType::Array) {
            const JsonArray argsArr = item.GetNamedArray(L"args");
            for (uint32_t j = 0; j < argsArr.Size(); ++j) {
                if (argsArr.GetAt(j).ValueType() == JsonValueType::String) {
                    s.args.push_back(std::wstring(argsArr.GetAt(j).GetString()));
                }
            }
        }
        m_servers.push_back(std::move(s));
    }
}

void McpBroker::SaveConfig() const {
    if (m_configPath.empty()) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    std::error_code ec;
    std::filesystem::create_directories(m_configPath.parent_path(), ec);

    JsonArray arr;
    for (const McpServerConfig& s : m_servers) {
        JsonObject item;
        item.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(s.id)));
        item.Insert(L"executablePath", JsonValue::CreateStringValue(winrt::hstring(s.executablePath.wstring())));
        item.Insert(L"workingDir", JsonValue::CreateStringValue(winrt::hstring(s.workingDir.wstring())));
        item.Insert(L"enabled", JsonValue::CreateBooleanValue(s.enabled));
        JsonArray argsArr;
        for (const std::wstring& a : s.args) {
            argsArr.Append(JsonValue::CreateStringValue(winrt::hstring(a)));
        }
        item.Insert(L"args", argsArr);
        arr.Append(item);
    }
    JsonObject root;
    root.Insert(L"schemaVersion", JsonValue::CreateNumberValue(1));
    root.Insert(L"servers", arr);

    std::ofstream ofs(m_configPath, std::ios::binary | std::ios::trunc);
    if (ofs.is_open()) {
        const std::string out = winrt::to_string(root.Stringify());
        ofs.write(out.data(), static_cast<std::streamsize>(out.size()));
    }
}

bool McpBroker::AddOrUpdateServer(const McpServerConfig& cfg, std::string& outError) {
    if (cfg.id.empty() || cfg.executablePath.empty()) {
        outError = "MCP server id and executablePath are required.";
        return false;
    }
    if (!cfg.executablePath.is_absolute() || !std::filesystem::exists(cfg.executablePath)) {
        outError = "MCP server executablePath must be an existing absolute path.";
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = std::find_if(m_servers.begin(), m_servers.end(), [&](const McpServerConfig& s) {
            return s.id == cfg.id;
        });
        if (it != m_servers.end()) {
            *it = cfg;
        } else {
            m_servers.push_back(cfg);
        }
    }
    SaveConfig();
    return true;
}

bool McpBroker::RemoveServer(std::string_view serverId) {
    bool removed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto prev = m_servers.size();
        m_servers.erase(
            std::remove_if(m_servers.begin(), m_servers.end(), [&](const McpServerConfig& s) {
                return s.id == serverId;
            }),
            m_servers.end());
        removed = m_servers.size() != prev;
    }
    if (removed) SaveConfig();
    return removed;
}

std::vector<McpServerConfig> McpBroker::ListServers() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_servers;
}

std::vector<McpToolDescriptor> McpBroker::DiscoverTools(
    std::string_view serverId,
    std::atomic<bool>& cancelFlag,
    std::string& outError) {
    std::optional<McpServerConfig> target;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& s : m_servers) {
            if (s.id == serverId && s.enabled) {
                target = s;
                break;
            }
        }
    }
    if (!target.has_value()) {
        outError = "MCP server is missing or disabled in allowlist.";
        return {};
    }

    const std::vector<std::string> reqs{
        BuildMcpInitializeRequestJson(1),
        BuildMcpInitializedNotificationJson(),
        BuildMcpListToolsRequestJson(2),
    };
    const auto resps = RunStdioJsonRpcSession(*target, reqs, 2, 10000, cancelFlag, outError);
    if (resps.empty()) return {};
    for (const std::string& line : resps) {
        auto parsed = ParseMcpToolsListResponse(target->id, line);
        if (!parsed.empty()) return parsed;
    }
    return {};
}

McpCallResult McpBroker::InvokeTool(
    std::string_view serverId,
    std::string_view toolName,
    std::string_view argumentsJson,
    std::atomic<bool>& cancelFlag,
    std::uint32_t timeoutMs) {
    McpCallResult errRes{};
    std::optional<McpServerConfig> target;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& s : m_servers) {
            if (s.id == serverId && s.enabled) {
                target = s;
                break;
            }
        }
    }
    if (!target.has_value()) {
        errRes.errorDetail = "MCP server is missing or disabled in allowlist.";
        return errRes;
    }

    const std::vector<std::string> reqs{
        BuildMcpInitializeRequestJson(1),
        BuildMcpInitializedNotificationJson(),
        BuildMcpCallToolRequestJson(2, toolName, argumentsJson),
    };
    std::string sessionErr;
    const auto resps = RunStdioJsonRpcSession(*target, reqs, 2, timeoutMs, cancelFlag, sessionErr);
    if (resps.size() < 2) {
        errRes.errorDetail = sessionErr.empty() ? "MCP server did not return a tools/call response." : sessionErr;
        return errRes;
    }
    return ParseMcpCallToolResponse(resps.back());
}

}  // namespace klyro::core
