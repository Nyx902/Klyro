#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

struct HardwareProfile;

struct InstalledModelInfo {
    std::string name;
    std::string digest;
    std::uint64_t sizeBytes{0};
    std::string family;
    std::string parameterSize;
    std::string quantizationLevel;
    std::vector<std::string> capabilities;  // e.g. "completion", "vision", "tools", "thinking", "embedding"
    bool supportsVision{false};
    bool supportsTools{false};
    bool supportsThinking{false};
    bool isCloudTag{false};
    std::uint32_t contextLength{0};
};

struct OllamaToolCall {
    std::string id;
    std::string name;
    std::string argumentsJson;
};

enum class ModelRuntimeStatus {
    Ready,
    NoModels,
    ServiceStopped,
    Error,
};

struct ModelHealthResult {
    ModelRuntimeStatus status{ModelRuntimeStatus::ServiceStopped};
    std::string endpoint;
    std::string engineVersion;
    std::vector<InstalledModelInfo> models;
    std::string message;
};

struct ChatMessage {
    std::string role;     // "user", "assistant", or "tool"
    std::string content;  // UTF-8 text
    std::vector<std::string> imagesBase64;  // Optional PNG/JPEG Base64 frames for vision models
    std::string toolName;                   // Optional tool name when role == "tool"
    std::vector<OllamaToolCall> toolCalls;  // Optional structured tool calls on assistant turn
};

enum class ReasoningEffort {
    Low,
    Balanced,
    High,
};

struct ChatStreamRequest {
    std::string chatId;
    std::string model;
    ReasoningEffort effort{ReasoningEffort::Balanced};
    std::vector<ChatMessage> messages;
    bool forceCpuFallback{false};
    std::string systemPromptOverride;
    std::vector<std::string> toolDefinitionsJson;  // Optional Ollama /api/chat "tools" schemas
    std::uint32_t numCtx{8192};                    // Dynamic context length (OpenTARS pattern)
    std::optional<bool> thinkOverride;
    std::function<void(const std::vector<OllamaToolCall>&)> onToolCalls;
};

struct ChatStreamResult {
    bool completed{false};
    bool cancelled{false};
    std::string errorCode;
    std::string errorMessage;
    std::uint32_t evalCount{0};
    std::uint64_t durationMs{0};
    std::string accumulatedContent;
    std::string accumulatedThinking;
    std::vector<OllamaToolCall> toolCalls;
};

struct OllamaStreamLineResult {
    bool valid{false};
    bool done{false};
    std::string delta;
    std::string thinkingDelta;
    std::vector<OllamaToolCall> toolCalls;
    std::string errorMessage;
    std::uint32_t evalCount{0};
};

struct ModelPullProgress {
    bool valid{false};
    std::string status;
    std::uint64_t completedBytes{0};
    std::uint64_t totalBytes{0};
    bool done{false};
    std::string errorMessage;
};

struct ModelPullResult {
    bool ok{false};
    bool cancelled{false};
    std::string errorMessage;
};

struct ModelDeleteResult {
    bool ok{false};
    std::string errorMessage;
};

struct OllamaConfig {
    std::string host{"127.0.0.1"};
    std::uint16_t port{11434};
    std::uint32_t connectTimeoutMs{2500};
    std::uint32_t requestTimeoutMs{90000};
};

// Pure helpers (unit-testable without network)
bool IsAllowedLocalModelHost(std::string_view host) noexcept;
bool IsCloudOllamaModelTag(std::string_view modelName) noexcept;
std::uint32_t RecommendOllamaNumCtx(const HardwareProfile& hw, std::uint32_t modelContextLength = 0) noexcept;
std::string ModelRuntimeStatusToString(ModelRuntimeStatus status);
std::optional<ReasoningEffort> ParseReasoningEffort(std::string_view value) noexcept;
std::vector<InstalledModelInfo> ParseOllamaTagsJson(std::string_view jsonUtf8);
bool ParseOllamaShowJson(std::string_view jsonUtf8, InstalledModelInfo& inOutModel);
std::vector<InstalledModelInfo> DiscoverOllamaModelsOnDisk(const std::filesystem::path& modelsRoot = {});
std::optional<std::string> ParseOllamaVersionJson(std::string_view jsonUtf8);
OllamaStreamLineResult ParseOllamaChatStreamLine(std::string_view lineUtf8);
ModelPullProgress ParseOllamaPullStreamLine(std::string_view lineUtf8);
std::string BuildOllamaChatRequestBodyJson(const ChatStreamRequest& request);

// Replaceable local inference engine interface (Ollama in V1; llama.cpp adapter later).
class ILocalModelEngine {
public:
    virtual ~ILocalModelEngine() = default;
    virtual ModelHealthResult CheckHealth() = 0;
    virtual ChatStreamResult StreamChat(
        const ChatStreamRequest& request,
        std::atomic<bool>& cancelFlag,
        const std::function<void(std::string_view delta)>& onDelta) = 0;
    virtual void CancelActiveRequest() noexcept = 0;
};

class OllamaClient final : public ILocalModelEngine {
public:
    explicit OllamaClient(OllamaConfig config = {});
    ~OllamaClient() override;

    OllamaClient(const OllamaClient&) = delete;
    OllamaClient& operator=(const OllamaClient&) = delete;

    ModelHealthResult CheckHealth() override;
    ChatStreamResult StreamChat(
        const ChatStreamRequest& request,
        std::atomic<bool>& cancelFlag,
        const std::function<void(std::string_view delta)>& onDelta) override;
    void CancelActiveRequest() noexcept override;

    ModelPullResult PullModel(
        const std::string& modelName,
        std::atomic<bool>& cancelFlag,
        const std::function<void(const ModelPullProgress&)>& onProgress);
    void CancelActivePull() noexcept;
    ModelDeleteResult DeleteModel(const std::string& modelName);
    bool ProbeModelCapabilities(InstalledModelInfo& inOutModel);

    std::string EndpointString() const;

    // Exposed internally for OllamaClient helper functions inside OllamaClient.cpp
    struct HttpResponse {
        bool transportOk{false};
        bool timedOut{false};
        std::uint32_t statusCode{0};
        std::string body;
        std::string errorDetail;
    };

private:
    HttpResponse PerformGet(std::wstring_view path, std::uint32_t timeoutMs);
    HttpResponse PerformPostJson(std::wstring_view path, std::string_view jsonBody, std::uint32_t timeoutMs);
    void TrackActiveRequestHandle(void* handle) noexcept;
    void ClearActiveRequestHandle(void* handle) noexcept;

    OllamaConfig m_config;
    std::mutex m_activeHandleMutex;
    void* m_activeRequestHandle{nullptr};
    std::mutex m_pullHandleMutex;
    void* m_activePullHandle{nullptr};
};

}  // namespace klyro::core
