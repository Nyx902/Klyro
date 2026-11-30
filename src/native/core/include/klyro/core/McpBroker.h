#pragma once

// Supervised stdio-only MCP (Model Context Protocol) tool broker.
// Design pattern adapted from microsoft/UFO (commit eae3c0a8d168c47cb10df0652e293e092eda1078, MIT).
// Never exposes an unauthenticated HTTP/WebSocket control endpoint.

#include "klyro/core/TaskEngine.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

struct McpServerConfig {
    std::string id;
    std::filesystem::path executablePath;
    std::vector<std::wstring> args;
    std::filesystem::path workingDir;
    bool enabled{false};
};

struct McpToolDescriptor {
    std::string serverId;
    std::string name;
    std::string description;
    std::string inputSchemaJson;
    RiskLevel risk{RiskLevel::R0_Observe};
};

struct McpCallResult {
    bool ok{false};
    std::string contentText;
    std::string errorDetail;
};

// Pure JSON-RPC 2.0 MCP helpers (unit-testable offline).
RiskLevel ClassifyMcpToolRisk(std::string_view toolName, std::string_view description) noexcept;
std::string BuildMcpInitializeRequestJson(int id = 1);
std::string BuildMcpInitializedNotificationJson();
std::string BuildMcpListToolsRequestJson(int id = 2);
std::string BuildMcpCallToolRequestJson(int id, std::string_view toolName, std::string_view argumentsJson);
std::vector<McpToolDescriptor> ParseMcpToolsListResponse(
    std::string_view serverId,
    std::string_view jsonRpcLine);
McpCallResult ParseMcpCallToolResponse(std::string_view jsonRpcLine);

// Manages explicitly allowlisted local stdio MCP child-process servers behind Klyro's TaskEngine.
class McpBroker {
public:
    explicit McpBroker(std::filesystem::path configPath = {});

    void LoadConfig();
    void SaveConfig() const;

    bool AddOrUpdateServer(const McpServerConfig& cfg, std::string& outError);
    bool RemoveServer(std::string_view serverId);
    std::vector<McpServerConfig> ListServers() const;

    // Launches a short-lived supervised stdio session, completes MCP initialize, and lists tools.
    std::vector<McpToolDescriptor> DiscoverTools(
        std::string_view serverId,
        std::atomic<bool>& cancelFlag,
        std::string& outError);

    // Invokes a tool on an enabled allowlisted stdio MCP server. Caller must hold TaskEngine clearance.
    McpCallResult InvokeTool(
        std::string_view serverId,
        std::string_view toolName,
        std::string_view argumentsJson,
        std::atomic<bool>& cancelFlag,
        std::uint32_t timeoutMs = 15000);

private:
    std::filesystem::path m_configPath;
    mutable std::mutex m_mutex;
    std::vector<McpServerConfig> m_servers;
};

}  // namespace klyro::core
