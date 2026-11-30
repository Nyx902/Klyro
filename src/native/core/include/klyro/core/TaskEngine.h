#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

enum class RiskLevel {
    R0_Observe,
    R1_Reversible,
    R2_Mutating,
    R3_Sensitive,
    R4_Critical,
};

enum class PolicyDecision {
    Allow,
    RequireApproval,
    Deny,
};

enum class TaskStatus {
    Queued,
    Running,
    AwaitingApproval,
    Completed,
    PartiallyCompleted,
    Failed,
    Cancelled,
};

enum class StepStatus {
    Pending,
    Attempted,
    AwaitingApproval,
    Verified,
    Denied,
    Cancelled,
};

enum class ApprovalDecision {
    ApproveOnce,
    Deny,
    CancelTask,
};

struct ApprovalChallenge {
    std::string actionId;
    std::string taskId;
    RiskLevel risk{RiskLevel::R3_Sensitive};
    std::string operation;
    std::string targetApp;
    std::string targetDetail;
    std::string sideEffectSummary;
    std::string previewText;
    std::string previewDigest;  // SHA-256 hex of normalized challenge fields
    std::uint64_t expiresAtEpochMs{0};
    std::string expiresAtUtc;
};

struct TaskStep {
    std::string actionId;
    std::string operation;
    std::string title;
    std::string targetApp;
    std::string targetDetail;
    std::string previewText;
    RiskLevel risk{RiskLevel::R0_Observe};
    StepStatus status{StepStatus::Pending};
    std::string evidence;
    std::string updatedAtUtc;
};

struct TaskRecord {
    std::string taskId;
    std::string prompt;
    TaskStatus status{TaskStatus::Queued};
    std::string planSummary;
    std::size_t currentStepIndex{0};
    std::uint32_t verifiedSteps{0};
    std::string summaryMessage;
    std::string createdAtUtc;
    bool isExternalAgentDriven{false};
    std::vector<TaskStep> steps;
    std::optional<ApprovalChallenge> pendingApproval;
};

struct LiveStepAuthResult {
    bool allowed{false};
    bool cancelled{false};
    bool denied{false};
    bool timedOut{false};
    bool rateLimited{false};
    std::string actionId;
    RiskLevel risk{RiskLevel::R0_Observe};
    std::string message;
};

struct TaskQueueSnapshot {
    std::string activeTaskId;
    std::uint64_t leaseEpoch{0};
    std::uint32_t emergencyStopCount{0};
    std::vector<TaskRecord> tasks;
};

struct ApprovalSubmitResult {
    bool accepted{false};
    std::string errorCode;
    std::string message;
};

// Pure deterministic policy & crypto helpers
PolicyDecision ClassifyOperationPolicy(std::string_view operation, RiskLevel& outRisk) noexcept;
bool IsAppAutomationAllowed(std::string_view processName, std::string_view windowTitle) noexcept;
bool IsDestructiveOrSensitiveLabel(std::string_view labelUtf8, std::string_view hotkeySpec = "") noexcept;
std::string ComputeSha256Hex(std::string_view inputUtf8);
std::string ComputeApprovalDigest(const ApprovalChallenge& challenge);
std::string RiskLevelToString(RiskLevel risk);
std::string TaskStatusToString(TaskStatus status);
std::string StepStatusToString(StepStatus status);
std::optional<ApprovalDecision> ParseApprovalDecision(std::string_view value) noexcept;

// Thread-safe durable task queue with a single active execution lease, deterministic R0-R4
// permission broker, SHA-256 approval challenges, and independent native Emergency Stop.
class TaskEngine {
public:
    explicit TaskEngine(std::filesystem::path persistencePath = {});

    // Loads persisted queue, safely reconciling any previously in-flight tasks without replay.
    void LoadFromDisk();

    // Enqueues a bounded fixture tool task. If no task holds the lease, it becomes active.
    std::string SubmitFixtureTask(std::string prompt, bool includeSensitiveStep);

    // Enqueues a real computer-use agent task under the single-lease queue and R0-R4 broker.
    std::string BeginLiveAgentTask(std::string prompt, std::string planSummary);

    // Blocks until this task holds the active lease (or cancelFlag/EmergencyStop fires).
    bool WaitUntilTaskActive(std::string_view taskId, std::atomic<bool>& cancelFlag);

    // Enforces policy, app allowlist, rolling 60s rate limit, and R3 SHA-256 ApprovalChallenge before executing a real step.
    LiveStepAuthResult AuthorizeAndAwaitStep(
        std::string_view taskId,
        std::string operation,
        std::string title,
        std::string targetApp,
        std::string targetDetail,
        std::string previewText,
        std::string sideEffectSummary,
        std::atomic<bool>& cancelFlag,
        const std::function<void(const TaskQueueSnapshot&)>& onSnapshotUpdated = nullptr);

    // Records execution evidence after an authorized step finishes (verified or failed).
    void RecordLiveStepOutcome(
        std::string_view taskId,
        std::string_view actionId,
        bool verified,
        std::string evidence,
        const std::function<void(const TaskQueueSnapshot&)>& onSnapshotUpdated = nullptr);

    // Releases the active lease upon completion/cancellation/error and promotes queued tasks.
    void FinishLiveAgentTask(
        std::string_view taskId,
        TaskStatus finalStatus,
        std::string summaryMessage,
        const std::function<void(const TaskQueueSnapshot&)>& onSnapshotUpdated = nullptr);

    // Advances the active task by one bounded step (returns true if state changed).
    // Never executes an R3 step without a matching approval token, and never executes R4.
    bool StepOnce();

    // Submits a user decision for a pending approval challenge (validates actionId, digest, TTL).
    ApprovalSubmitResult SubmitApprovalDecision(
        std::string_view taskId,
        std::string_view actionId,
        std::string_view previewDigest,
        ApprovalDecision decision);

    // Cancels a specific queued or active task cleanly.
    bool CancelTask(std::string_view taskId, std::string_view reason);

    // Immediate deterministic Emergency Stop: revokes active lease, clears approvals, cancels active task.
    void EmergencyStopAll(std::string_view reason);

    TaskQueueSnapshot GetSnapshot() const;
    bool HasRunnableWork() const;

private:
    void PersistLocked() const;
    void PromoteNextQueuedLocked();
    TaskRecord* FindTaskLocked(std::string_view taskId);
    static std::uint64_t NowEpochMs() noexcept;

    std::filesystem::path m_persistencePath;
    mutable std::mutex m_mutex;
    std::condition_variable m_approvalCv;
    std::uint64_t m_idCounter{0};
    std::uint64_t m_leaseEpoch{0};
    std::uint32_t m_emergencyStopCount{0};
    std::string m_activeTaskId;
    std::string m_approvedActionId;  // Single-use token granted for the currently paused R3 step
    std::deque<std::uint64_t> m_mutationTimestampsMs;
    std::vector<TaskRecord> m_tasks;
};

}  // namespace klyro::core
