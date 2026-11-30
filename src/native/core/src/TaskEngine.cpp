#include "klyro/core/TaskEngine.h"
#include "klyro/core/SystemInfo.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <bcrypt.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

constexpr std::uint64_t kApprovalTtlMs = 120000;  // 2 minutes

std::string SafeGetString(const JsonObject& obj, std::wstring_view key) {
    if (!obj.HasKey(key)) return {};
    IJsonValue v = obj.Lookup(key);
    return (v.ValueType() == JsonValueType::String) ? winrt::to_string(v.GetString()) : std::string{};
}

}  // namespace

PolicyDecision ClassifyOperationPolicy(std::string_view operation, RiskLevel& outRisk) noexcept {
    if (operation == "fixture.observe" || operation == "fixture.verify_summary" ||
        operation == "uia.inspect" || operation == "uia.find" || operation == "uia.list_windows" ||
        operation == "screen.capture" || operation == "screen.ocr" ||
        operation == "file.stat" || operation == "file.list" || operation == "file.read" ||
        operation == "file.search" || operation == "mcp.list" || operation == "agent.wait") {
        outRisk = RiskLevel::R0_Observe;
        return PolicyDecision::Allow;
    }
    if (operation == "fixture.draft_note" || operation == "uia.focus" ||
        operation == "uia.window_state_safe" || operation == "uia.invoke" || operation == "uia.set_value" ||
        operation == "input.click" || operation == "input.double_click" ||
        operation == "input.right_click" || operation == "input.middle_click" ||
        operation == "input.drag" || operation == "input.type" || operation == "input.hotkey" ||
        operation == "input.scroll" || operation == "app.launch" || operation == "browser.open_url" ||
        operation == "mcp.read_tool") {
        outRisk = RiskLevel::R1_Reversible;
        return PolicyDecision::Allow;
    }
    if (operation == "fixture.create_file" || operation == "file.write_new") {
        outRisk = RiskLevel::R2_Mutating;
        return PolicyDecision::Allow;
    }
    if (operation == "fixture.send_message" || operation == "fixture.delete_file" ||
        operation == "shell.execute" || operation == "file.overwrite" || operation == "file.delete" ||
        operation == "window.close" || operation == "input.sensitive_click" ||
        operation == "mcp.mutating_tool" || operation == "browser.purchase_or_submit" ||
        operation == "desktop_control.approve_session") {
        outRisk = RiskLevel::R3_Sensitive;
        return PolicyDecision::RequireApproval;
    }
    // Any critical or unrecognized operation is denied by default (fail-closed).
    outRisk = RiskLevel::R4_Critical;
    return PolicyDecision::Deny;
}

bool IsAppAutomationAllowed(std::string_view processName, std::string_view windowTitle) noexcept {
    auto lowerStr = [](std::string_view sv) {
        std::string out(sv);
        for (char& ch : out) {
            if (static_cast<unsigned char>(ch) < 128) {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
        }
        return out;
    };
    const std::string proc = lowerStr(processName);
    const std::string title = lowerStr(windowTitle);

    // Block automated tampering with critical OS elevation/credential/registry shells (windows-computer-use-mcp pattern).
    for (const char* denied : {"credentialuibroker.exe", "consent.exe", "lockapp.exe",
                               "regedit.exe", "taskmgr.exe", "mmc.exe", "netplwiz.exe"}) {
        if (proc == denied) return false;
    }
    if (title.find("user account control") != std::string::npos ||
        title.find("windows security") != std::string::npos) {
        return false;
    }
    return true;
}

bool IsDestructiveOrSensitiveLabel(std::string_view labelUtf8, std::string_view hotkeySpec) noexcept {
    std::string combined(labelUtf8);
    if (!hotkeySpec.empty()) {
        combined.push_back(' ');
        combined.append(hotkeySpec);
    }
    for (char& ch : combined) {
        if (static_cast<unsigned char>(ch) < 128) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
    }
    for (const char* kw : {"delete", "erase", "remove", "uninstall", "format", "shutdown",
                           "restart", "purchase", "buy now", "checkout", "pay now",
                           "submit", "send message", "send email", "transfer",
                           "alt+f4", "ctrl+enter"}) {
        if (combined.find(kw) != std::string::npos) {
            return true;
        }
    }
    for (const char* heKw : {"מחק", "הסר", "פרמט", "כיבוי", "שלח", "תשלום", "שלם", "רכוש"}) {
        if (combined.find(heKw) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string ComputeSha256Hex(std::string_view inputUtf8) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::array<unsigned char, 32> hash{};

    bool ok = false;
    if (::BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        if (::BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) == 0) {
            if (::BCryptHashData(
                    hHash,
                    reinterpret_cast<PUCHAR>(const_cast<char*>(inputUtf8.data())),
                    static_cast<ULONG>(inputUtf8.size()),
                    0) == 0 &&
                ::BCryptFinishHash(hHash, hash.data(), static_cast<ULONG>(hash.size()), 0) == 0) {
                ok = true;
            }
            ::BCryptDestroyHash(hHash);
        }
        ::BCryptCloseAlgorithmProvider(hAlg, 0);
    }

    if (!ok) {
        return "sha256_error";
    }

    std::string hex;
    hex.reserve(64);
    for (unsigned char byte : hash) {
        char buf[3]{};
        std::snprintf(buf, sizeof(buf), "%02x", static_cast<unsigned>(byte));
        hex.append(buf, 2);
    }
    return hex;
}

std::string ComputeApprovalDigest(const ApprovalChallenge& c) {
    const std::string canonical =
        c.taskId + "|" + c.actionId + "|" + c.operation + "|" + c.targetApp + "|" + c.targetDetail + "|" + c.previewText;
    return ComputeSha256Hex(canonical);
}

std::string RiskLevelToString(RiskLevel risk) {
    switch (risk) {
        case RiskLevel::R0_Observe:
            return "R0_observe";
        case RiskLevel::R1_Reversible:
            return "R1_reversible";
        case RiskLevel::R2_Mutating:
            return "R2_mutating";
        case RiskLevel::R3_Sensitive:
            return "R3_sensitive";
        case RiskLevel::R4_Critical:
            return "R4_critical";
    }
    return "R4_critical";
}

std::string TaskStatusToString(TaskStatus status) {
    switch (status) {
        case TaskStatus::Queued:
            return "queued";
        case TaskStatus::Running:
            return "running";
        case TaskStatus::AwaitingApproval:
            return "awaiting_approval";
        case TaskStatus::Completed:
            return "completed";
        case TaskStatus::PartiallyCompleted:
            return "partially_completed";
        case TaskStatus::Failed:
            return "failed";
        case TaskStatus::Cancelled:
            return "cancelled";
    }
    return "failed";
}

std::string StepStatusToString(StepStatus status) {
    switch (status) {
        case StepStatus::Pending:
            return "pending";
        case StepStatus::Attempted:
            return "attempted";
        case StepStatus::AwaitingApproval:
            return "awaiting_approval";
        case StepStatus::Verified:
            return "verified";
        case StepStatus::Denied:
            return "denied";
        case StepStatus::Cancelled:
            return "cancelled";
    }
    return "pending";
}

std::optional<ApprovalDecision> ParseApprovalDecision(std::string_view value) noexcept {
    if (value == "approve_once") return ApprovalDecision::ApproveOnce;
    if (value == "deny") return ApprovalDecision::Deny;
    if (value == "cancel_task") return ApprovalDecision::CancelTask;
    return std::nullopt;
}

TaskEngine::TaskEngine(std::filesystem::path persistencePath)
    : m_persistencePath(std::move(persistencePath)) {}

std::uint64_t TaskEngine::NowEpochMs() noexcept {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

void TaskEngine::LoadFromDisk() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_persistencePath.empty()) {
        return;
    }
    std::error_code ec;
    if (!std::filesystem::exists(m_persistencePath, ec)) {
        return;
    }

    std::ifstream in(m_persistencePath, std::ios::binary);
    if (!in.is_open()) {
        return;
    }
    const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(raw), root) ||
        !root.HasKey(L"tasks") ||
        root.Lookup(L"tasks").ValueType() != JsonValueType::Array) {
        return;
    }

    m_tasks.clear();
    JsonArray arr = root.GetNamedArray(L"tasks");
    for (uint32_t i = 0; i < arr.Size(); ++i) {
        IJsonValue item = arr.GetAt(i);
        if (item.ValueType() != JsonValueType::Object) continue;
        JsonObject tObj = item.GetObject();
        TaskRecord rec{};
        rec.taskId = SafeGetString(tObj, L"taskId");
        rec.prompt = SafeGetString(tObj, L"prompt");
        rec.planSummary = SafeGetString(tObj, L"planSummary");
        rec.createdAtUtc = SafeGetString(tObj, L"createdAtUtc");
        rec.summaryMessage = SafeGetString(tObj, L"summaryMessage");
        const std::string statusStr = SafeGetString(tObj, L"status");

        // Crash-recovery invariant: never replay uncertain in-flight tasks or stale approvals!
        if (statusStr == "completed") {
            rec.status = TaskStatus::Completed;
        } else if (statusStr == "partially_completed") {
            rec.status = TaskStatus::PartiallyCompleted;
        } else if (statusStr == "cancelled") {
            rec.status = TaskStatus::Cancelled;
        } else if (statusStr == "queued") {
            rec.status = TaskStatus::Queued;
        } else {
            rec.status = TaskStatus::Cancelled;
            rec.summaryMessage = "Interrupted by restart; uncertain side effects were not replayed.";
        }

        if (!rec.taskId.empty()) {
            m_tasks.push_back(std::move(rec));
        }
    }
}

void TaskEngine::PersistLocked() const {
    if (m_persistencePath.empty()) {
        return;
    }
    std::error_code ec;
    if (m_persistencePath.has_parent_path()) {
        std::filesystem::create_directories(m_persistencePath.parent_path(), ec);
    }

    JsonArray tasksArr;
    for (const TaskRecord& t : m_tasks) {
        JsonObject obj;
        obj.Insert(L"taskId", JsonValue::CreateStringValue(winrt::to_hstring(t.taskId)));
        obj.Insert(L"prompt", JsonValue::CreateStringValue(winrt::to_hstring(t.prompt)));
        obj.Insert(L"status", JsonValue::CreateStringValue(winrt::to_hstring(TaskStatusToString(t.status))));
        obj.Insert(L"planSummary", JsonValue::CreateStringValue(winrt::to_hstring(t.planSummary)));
        obj.Insert(L"summaryMessage", JsonValue::CreateStringValue(winrt::to_hstring(t.summaryMessage)));
        obj.Insert(L"createdAtUtc", JsonValue::CreateStringValue(winrt::to_hstring(t.createdAtUtc)));
        obj.Insert(L"verifiedSteps", JsonValue::CreateNumberValue(static_cast<double>(t.verifiedSteps)));
        tasksArr.Append(obj);
    }

    JsonObject root;
    root.Insert(L"schemaVersion", JsonValue::CreateNumberValue(1));
    root.Insert(L"tasks", tasksArr);
    const std::string serialized = winrt::to_string(root.Stringify());

    const auto tmpPath = m_persistencePath.wstring() + L".tmp";
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return;
        }
        out.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
        out.flush();
    }
    ::MoveFileExW(tmpPath.c_str(), m_persistencePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

TaskRecord* TaskEngine::FindTaskLocked(std::string_view taskId) {
    for (TaskRecord& t : m_tasks) {
        if (t.taskId == taskId) {
            return &t;
        }
    }
    return nullptr;
}

void TaskEngine::PromoteNextQueuedLocked() {
    if (!m_activeTaskId.empty()) {
        return;
    }
    for (TaskRecord& t : m_tasks) {
        if (t.status == TaskStatus::Queued) {
            t.status = TaskStatus::Running;
            m_activeTaskId = t.taskId;
            ++m_leaseEpoch;
            m_approvedActionId.clear();
            return;
        }
    }
}

std::string TaskEngine::SubmitFixtureTask(std::string prompt, bool includeSensitiveStep) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const std::uint64_t seq = ++m_idCounter;
    const std::string now = CurrentUtcIso8601();

    TaskRecord rec{};
    rec.taskId = "task_" + std::to_string(seq) + "_" + std::to_string(NowEpochMs() % 100000);
    rec.prompt = prompt.empty() ? "Fixture verification task" : std::move(prompt);
    rec.status = TaskStatus::Queued;
    rec.createdAtUtc = now;
    rec.planSummary = includeSensitiveStep
                          ? "Bounded 4-step fixture plan: observe target (R0), prepare draft (R1), request explicit approval before external send (R3), and verify summary (R0)."
                          : "Bounded 3-step fixture plan: observe target (R0), prepare draft (R1), and verify summary (R0).";

    auto makeStep = [&](int idx, std::string op, std::string title, std::string targetApp, std::string detail, std::string preview) {
        RiskLevel risk = RiskLevel::R0_Observe;
        ClassifyOperationPolicy(op, risk);
        return TaskStep{
            .actionId = rec.taskId + "_act_" + std::to_string(idx),
            .operation = std::move(op),
            .title = std::move(title),
            .targetApp = std::move(targetApp),
            .targetDetail = std::move(detail),
            .previewText = std::move(preview),
            .risk = risk,
            .status = StepStatus::Pending,
            .evidence = {},
            .updatedAtUtc = now,
        };
    };

    rec.steps.push_back(makeStep(
        1,
        "fixture.observe",
        "Inspect fixture target window state",
        "KlyroFixtureTarget",
        "Window: FixtureWorkspace",
        "Read-only structural observation."));
    rec.steps.push_back(makeStep(
        2,
        "fixture.draft_note",
        "Prepare reversible draft text",
        "KlyroFixtureTarget",
        "Draft buffer",
        rec.prompt));

    if (includeSensitiveStep) {
        rec.steps.push_back(makeStep(
            3,
            "fixture.send_message",
            "Send external message (simulated fixture boundary)",
            "FixtureMessenger",
            "Recipient: TestContact (fixture-only)",
            "Draft message for: " + rec.prompt));
        rec.steps.push_back(makeStep(
            4,
            "fixture.verify_summary",
            "Verify final fixture state and record receipt",
            "KlyroFixtureTarget",
            "Receipt log",
            "Confirm postcondition matches."));
    } else {
        rec.steps.push_back(makeStep(
            3,
            "fixture.verify_summary",
            "Verify final fixture state and record receipt",
            "KlyroFixtureTarget",
            "Receipt log",
            "Confirm postcondition matches."));
    }

    const std::string createdId = rec.taskId;
    m_tasks.push_back(std::move(rec));

    // Keep bounded history in memory (max 25 recent tasks)
    if (m_tasks.size() > 25) {
        m_tasks.erase(m_tasks.begin());
    }

    PromoteNextQueuedLocked();
    PersistLocked();
    return createdId;
}

bool TaskEngine::StepOnce() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_activeTaskId.empty()) {
        PromoteNextQueuedLocked();
        if (m_activeTaskId.empty()) {
            return false;
        }
    }

    TaskRecord* task = FindTaskLocked(m_activeTaskId);
    if (!task) {
        m_activeTaskId.clear();
        PromoteNextQueuedLocked();
        return false;
    }

    if (task->status == TaskStatus::AwaitingApproval) {
        // Check TTL expiration
        if (task->pendingApproval.has_value() && NowEpochMs() > task->pendingApproval->expiresAtEpochMs) {
            if (task->currentStepIndex < task->steps.size()) {
                task->steps[task->currentStepIndex].status = StepStatus::Denied;
                task->steps[task->currentStepIndex].evidence = "Approval challenge expired.";
                task->steps[task->currentStepIndex].updatedAtUtc = CurrentUtcIso8601();
            }
            task->pendingApproval.reset();
            task->status = (task->verifiedSteps > 0) ? TaskStatus::PartiallyCompleted : TaskStatus::Cancelled;
            task->summaryMessage = "Approval timed out; sensitive step was not executed.";
            m_activeTaskId.clear();
            m_approvedActionId.clear();
            PromoteNextQueuedLocked();
            PersistLocked();
            return true;
        }
        return false;
    }

    if (task->status != TaskStatus::Running || task->isExternalAgentDriven) {
        if (task->status != TaskStatus::Running) {
            m_activeTaskId.clear();
            PromoteNextQueuedLocked();
        }
        return false;
    }

    if (task->currentStepIndex >= task->steps.size()) {
        task->status = TaskStatus::Completed;
        task->summaryMessage = "Verified " + std::to_string(task->verifiedSteps) + " of " +
                               std::to_string(task->steps.size()) + " fixture steps.";
        m_activeTaskId.clear();
        m_approvedActionId.clear();
        PromoteNextQueuedLocked();
        PersistLocked();
        return true;
    }

    TaskStep& step = task->steps[task->currentStepIndex];
    RiskLevel computedRisk = RiskLevel::R4_Critical;
    const PolicyDecision policy = ClassifyOperationPolicy(step.operation, computedRisk);
    step.risk = computedRisk;
    const std::string now = CurrentUtcIso8601();

    if (policy == PolicyDecision::Deny) {
        step.status = StepStatus::Denied;
        step.evidence = "Blocked by deterministic R4 policy.";
        step.updatedAtUtc = now;
        task->status = (task->verifiedSteps > 0) ? TaskStatus::PartiallyCompleted : TaskStatus::Failed;
        task->summaryMessage = "Stopped: operation '" + step.operation + "' is disallowed in V1.";
        m_activeTaskId.clear();
        m_approvedActionId.clear();
        PromoteNextQueuedLocked();
        PersistLocked();
        return true;
    }

    if (policy == PolicyDecision::RequireApproval && m_approvedActionId != step.actionId) {
        ApprovalChallenge challenge{};
        challenge.actionId = step.actionId;
        challenge.taskId = task->taskId;
        challenge.risk = computedRisk;
        challenge.operation = step.operation;
        challenge.targetApp = step.targetApp;
        challenge.targetDetail = step.targetDetail;
        challenge.sideEffectSummary = "External message action (fixture boundary) requires explicit consent.";
        challenge.previewText = step.previewText;
        challenge.previewDigest = ComputeApprovalDigest(challenge);
        challenge.expiresAtEpochMs = NowEpochMs() + kApprovalTtlMs;
        challenge.expiresAtUtc = now;

        step.status = StepStatus::AwaitingApproval;
        step.updatedAtUtc = now;
        task->status = TaskStatus::AwaitingApproval;
        task->pendingApproval = std::move(challenge);
        PersistLocked();
        return true;
    }

    // Consume single-use approval token if this was an R3 step.
    if (m_approvedActionId == step.actionId) {
        m_approvedActionId.clear();
    }

    // Deterministic fixture execution + postcondition verification.
    step.status = StepStatus::Verified;
    step.evidence = "Fixture postcondition verified (" + RiskLevelToString(computedRisk) + ").";
    step.updatedAtUtc = now;
    ++task->verifiedSteps;
    ++task->currentStepIndex;

    if (task->currentStepIndex >= task->steps.size()) {
        task->status = TaskStatus::Completed;
        task->summaryMessage = "Verified " + std::to_string(task->verifiedSteps) + " of " +
                               std::to_string(task->steps.size()) + " fixture steps.";
        m_activeTaskId.clear();
        PromoteNextQueuedLocked();
    }

    PersistLocked();
    return true;
}

ApprovalSubmitResult TaskEngine::SubmitApprovalDecision(
    std::string_view taskId,
    std::string_view actionId,
    std::string_view previewDigest,
    ApprovalDecision decision) {
    std::lock_guard<std::mutex> lock(m_mutex);
    ApprovalSubmitResult res{};

    if (m_activeTaskId != taskId) {
        res.errorCode = "NO_ACTIVE_TASK";
        res.message = "Task does not hold the active execution lease.";
        return res;
    }
    TaskRecord* task = FindTaskLocked(taskId);
    if (!task || task->status != TaskStatus::AwaitingApproval || !task->pendingApproval.has_value()) {
        res.errorCode = "NO_PENDING_APPROVAL";
        res.message = "Task is not awaiting approval.";
        return res;
    }

    const ApprovalChallenge& challenge = *task->pendingApproval;
    if (challenge.actionId != actionId) {
        res.errorCode = "ACTION_ID_MISMATCH";
        res.message = "Approval actionId does not match the pending challenge.";
        return res;
    }
    if (challenge.previewDigest != previewDigest) {
        res.errorCode = "DIGEST_MISMATCH";
        res.message = "Approval previewDigest mismatch; action refused.";
        return res;
    }
    if (NowEpochMs() > challenge.expiresAtEpochMs) {
        res.errorCode = "APPROVAL_EXPIRED";
        res.message = "Approval challenge expired.";
        return res;
    }

    const std::string now = CurrentUtcIso8601();

    if (decision == ApprovalDecision::ApproveOnce) {
        m_approvedActionId = challenge.actionId;
        task->pendingApproval.reset();
        task->status = TaskStatus::Running;
        PersistLocked();
        m_approvalCv.notify_all();
        res.accepted = true;
        res.message = "Scoped one-time approval granted.";
        return res;
    }

    if (decision == ApprovalDecision::Deny) {
        if (task->currentStepIndex < task->steps.size()) {
            task->steps[task->currentStepIndex].status = StepStatus::Denied;
            task->steps[task->currentStepIndex].evidence = "Denied by user.";
            task->steps[task->currentStepIndex].updatedAtUtc = now;
        }
        task->pendingApproval.reset();
        task->status = (task->verifiedSteps > 0) ? TaskStatus::PartiallyCompleted : TaskStatus::Cancelled;
        task->summaryMessage = "User denied sensitive step (" + std::to_string(task->verifiedSteps) + "/" +
                               std::to_string(task->steps.size()) + " steps verified).";
        m_activeTaskId.clear();
        m_approvedActionId.clear();
        PromoteNextQueuedLocked();
        PersistLocked();
        m_approvalCv.notify_all();
        res.accepted = true;
        res.message = "Action denied; task stopped safely.";
        return res;
    }

    // CancelTask
    for (std::size_t i = task->currentStepIndex; i < task->steps.size(); ++i) {
        task->steps[i].status = StepStatus::Cancelled;
        task->steps[i].updatedAtUtc = now;
    }
    task->pendingApproval.reset();
    task->status = TaskStatus::Cancelled;
    task->summaryMessage = "Cancelled from approval dialog.";
    m_activeTaskId.clear();
    m_approvedActionId.clear();
    PromoteNextQueuedLocked();
    PersistLocked();
    m_approvalCv.notify_all();
    res.accepted = true;
    res.message = "Task cancelled.";
    return res;
}

bool TaskEngine::CancelTask(std::string_view taskId, std::string_view reason) {
    std::lock_guard<std::mutex> lock(m_mutex);
    TaskRecord* task = FindTaskLocked(taskId);
    if (!task) {
        return false;
    }
    if (task->status == TaskStatus::Completed || task->status == TaskStatus::Cancelled ||
        task->status == TaskStatus::PartiallyCompleted) {
        return false;
    }

    const std::string now = CurrentUtcIso8601();
    for (TaskStep& step : task->steps) {
        if (step.status != StepStatus::Verified) {
            step.status = StepStatus::Cancelled;
            step.updatedAtUtc = now;
        }
    }
    task->pendingApproval.reset();
    task->status = TaskStatus::Cancelled;
    task->summaryMessage = reason.empty() ? "Cancelled by user." : std::string(reason);

    if (m_activeTaskId == taskId) {
        m_activeTaskId.clear();
        m_approvedActionId.clear();
        ++m_leaseEpoch;
        PromoteNextQueuedLocked();
    }
    PersistLocked();
    m_approvalCv.notify_all();
    return true;
}

void TaskEngine::EmergencyStopAll(std::string_view reason) {
    std::lock_guard<std::mutex> lock(m_mutex);
    ++m_leaseEpoch;
    ++m_emergencyStopCount;
    m_approvedActionId.clear();
    const std::string now = CurrentUtcIso8601();
    const std::string msg =
        reason.empty() ? "Emergency Stop activated; execution lease revoked." : std::string(reason);

    for (TaskRecord& t : m_tasks) {
        if (t.status == TaskStatus::Running || t.status == TaskStatus::AwaitingApproval ||
            t.status == TaskStatus::Queued) {
            for (TaskStep& s : t.steps) {
                if (s.status != StepStatus::Verified) {
                    s.status = StepStatus::Cancelled;
                    s.updatedAtUtc = now;
                }
            }
            t.pendingApproval.reset();
            t.status = TaskStatus::Cancelled;
            t.summaryMessage = msg;
        }
    }
    m_activeTaskId.clear();
    PersistLocked();
    m_approvalCv.notify_all();
}

std::string TaskEngine::BeginLiveAgentTask(std::string prompt, std::string planSummary) {
    std::lock_guard<std::mutex> lock(m_mutex);
    TaskRecord rec{};
    rec.taskId = "tsk_" + std::to_string(++m_idCounter) + "_" + std::to_string(NowEpochMs() % 100000);
    rec.prompt = std::move(prompt);
    rec.status = TaskStatus::Queued;
    rec.isExternalAgentDriven = true;
    rec.createdAtUtc = CurrentUtcIso8601();
    rec.planSummary = std::move(planSummary);

    const std::string createdId = rec.taskId;
    m_tasks.push_back(std::move(rec));
    if (m_tasks.size() > 25) {
        m_tasks.erase(m_tasks.begin());
    }
    PromoteNextQueuedLocked();
    PersistLocked();
    m_approvalCv.notify_all();
    return createdId;
}

bool TaskEngine::WaitUntilTaskActive(std::string_view taskId, std::atomic<bool>& cancelFlag) {
    std::unique_lock<std::mutex> lock(m_mutex);
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return false;
        }
        TaskRecord* task = FindTaskLocked(taskId);
        if (!task || task->status == TaskStatus::Cancelled || task->status == TaskStatus::Failed) {
            return false;
        }
        if (m_activeTaskId == taskId && task->status == TaskStatus::Running) {
            return true;
        }
        m_approvalCv.wait_for(lock, std::chrono::milliseconds(120));
    }
}

LiveStepAuthResult TaskEngine::AuthorizeAndAwaitStep(
    std::string_view taskId,
    std::string operation,
    std::string title,
    std::string targetApp,
    std::string targetDetail,
    std::string previewText,
    std::string sideEffectSummary,
    std::atomic<bool>& cancelFlag,
    const std::function<void(const TaskQueueSnapshot&)>& onSnapshotUpdated) {
    LiveStepAuthResult res{};
    auto emitSnap = [&](const TaskQueueSnapshot& snap) {
        if (onSnapshotUpdated) onSnapshotUpdated(snap);
    };

    std::string actionId;
    std::optional<TaskQueueSnapshot> snapToEmit;
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        if (cancelFlag.load(std::memory_order_acquire)) {
            res.cancelled = true;
            return res;
        }
        TaskRecord* task = FindTaskLocked(taskId);
        if (!task || m_activeTaskId != taskId || task->status == TaskStatus::Cancelled) {
            res.cancelled = true;
            res.message = "Task lease is no longer active.";
            return res;
        }

        if (!IsAppAutomationAllowed(targetApp, targetDetail)) {
            res.denied = true;
            res.risk = RiskLevel::R4_Critical;
            res.message = "Automation against OS security/registry target is blocked by security policy.";
            return res;
        }

        RiskLevel computedRisk = RiskLevel::R4_Critical;
        const PolicyDecision policy = ClassifyOperationPolicy(operation, computedRisk);
        res.risk = computedRisk;

        // Enforce 60s rolling MutationGate rate limit on R1/R2/R3 steps (45 mutations / min cap).
        if (computedRisk != RiskLevel::R0_Observe) {
            const std::uint64_t nowMs = NowEpochMs();
            while (!m_mutationTimestampsMs.empty() && nowMs > m_mutationTimestampsMs.front() + 60000ULL) {
                m_mutationTimestampsMs.pop_front();
            }
            if (m_mutationTimestampsMs.size() >= 45) {
                res.rateLimited = true;
                res.message = "Rolling 60-second mutation rate limit (45 steps/min) reached.";
                return res;
            }
        }

        const std::string now = CurrentUtcIso8601();
        actionId = std::string(taskId) + "_step_" + std::to_string(task->steps.size() + 1);
        res.actionId = actionId;

        TaskStep step{};
        step.actionId = actionId;
        step.operation = std::move(operation);
        step.title = std::move(title);
        step.targetApp = std::move(targetApp);
        step.targetDetail = std::move(targetDetail);
        step.previewText = std::move(previewText);
        step.risk = computedRisk;
        step.updatedAtUtc = now;

        if (policy == PolicyDecision::Deny) {
            step.status = StepStatus::Denied;
            step.evidence = "Blocked by deterministic R4 fail-closed policy.";
            task->steps.push_back(std::move(step));
            task->currentStepIndex = task->steps.size();
            PersistLocked();
            res.denied = true;
            res.message = "Operation '" + step.operation + "' is denied under fail-closed policy.";
            snapToEmit = TaskQueueSnapshot{m_activeTaskId, m_leaseEpoch, m_emergencyStopCount, m_tasks};
        } else if (policy == PolicyDecision::RequireApproval) {
            ApprovalChallenge ch{};
            ch.actionId = actionId;
            ch.taskId = std::string(taskId);
            ch.risk = computedRisk;
            ch.operation = step.operation;
            ch.targetApp = step.targetApp;
            ch.targetDetail = step.targetDetail;
            ch.sideEffectSummary = sideEffectSummary.empty()
                                       ? "Sensitive operation requires explicit one-time user consent."
                                       : std::move(sideEffectSummary);
            ch.previewText = step.previewText;
            ch.previewDigest = ComputeApprovalDigest(ch);
            ch.expiresAtEpochMs = NowEpochMs() + kApprovalTtlMs;
            ch.expiresAtUtc = now;

            step.status = StepStatus::AwaitingApproval;
            task->steps.push_back(std::move(step));
            task->currentStepIndex = task->steps.size() - 1;
            task->status = TaskStatus::AwaitingApproval;
            task->pendingApproval = std::move(ch);
            PersistLocked();
            snapToEmit = TaskQueueSnapshot{m_activeTaskId, m_leaseEpoch, m_emergencyStopCount, m_tasks};
        } else {
            step.status = StepStatus::Attempted;
            task->steps.push_back(std::move(step));
            task->currentStepIndex = task->steps.size() - 1;
            if (computedRisk != RiskLevel::R0_Observe) {
                m_mutationTimestampsMs.push_back(NowEpochMs());
            }
            PersistLocked();
            res.allowed = true;
            snapToEmit = TaskQueueSnapshot{m_activeTaskId, m_leaseEpoch, m_emergencyStopCount, m_tasks};
        }
    }

    if (snapToEmit.has_value()) emitSnap(*snapToEmit);
    if (res.denied || res.allowed) return res;

    // Wait cleanly for R3 SHA-256 approval challenge resolution, cancellation, or TTL expiry.
    std::unique_lock<std::mutex> lock(m_mutex);
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            TaskRecord* task = FindTaskLocked(taskId);
            if (task) {
                task->pendingApproval.reset();
                task->status = TaskStatus::Cancelled;
            }
            res.cancelled = true;
            res.message = "Cancelled while waiting for approval.";
            return res;
        }
        TaskRecord* task = FindTaskLocked(taskId);
        if (!task || m_activeTaskId != taskId || task->status == TaskStatus::Cancelled) {
            res.cancelled = true;
            res.message = "Task cancelled or denied while awaiting approval.";
            return res;
        }
        if (task->status == TaskStatus::PartiallyCompleted || task->status == TaskStatus::Failed) {
            res.denied = true;
            res.message = "Sensitive action denied by user.";
            return res;
        }
        if (task->status == TaskStatus::Running && m_approvedActionId == actionId) {
            m_approvedActionId.clear();
            if (task->currentStepIndex < task->steps.size()) {
                task->steps[task->currentStepIndex].status = StepStatus::Attempted;
                task->steps[task->currentStepIndex].updatedAtUtc = CurrentUtcIso8601();
            }
            m_mutationTimestampsMs.push_back(NowEpochMs());
            PersistLocked();
            res.allowed = true;
            res.message = "Approved once via SHA-256 challenge.";
            return res;
        }
        if (task->pendingApproval.has_value() && NowEpochMs() > task->pendingApproval->expiresAtEpochMs) {
            if (task->currentStepIndex < task->steps.size()) {
                task->steps[task->currentStepIndex].status = StepStatus::Denied;
                task->steps[task->currentStepIndex].evidence = "Approval challenge expired.";
            }
            task->pendingApproval.reset();
            task->status = (task->verifiedSteps > 0) ? TaskStatus::PartiallyCompleted : TaskStatus::Cancelled;
            PersistLocked();
            res.timedOut = true;
            res.denied = true;
            res.message = "Approval challenge expired.";
            return res;
        }
        m_approvalCv.wait_for(lock, std::chrono::milliseconds(150));
    }
}

void TaskEngine::RecordLiveStepOutcome(
    std::string_view taskId,
    std::string_view actionId,
    bool verified,
    std::string evidence,
    const std::function<void(const TaskQueueSnapshot&)>& onSnapshotUpdated) {
    std::optional<TaskQueueSnapshot> snapToEmit;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        TaskRecord* task = FindTaskLocked(taskId);
        if (!task) return;
        for (TaskStep& s : task->steps) {
            if (s.actionId == actionId) {
                s.status = verified ? StepStatus::Verified : StepStatus::Attempted;
                s.evidence = std::move(evidence);
                s.updatedAtUtc = CurrentUtcIso8601();
                if (verified) ++task->verifiedSteps;
                break;
            }
        }
        task->currentStepIndex = task->steps.size();
        PersistLocked();
        snapToEmit = TaskQueueSnapshot{m_activeTaskId, m_leaseEpoch, m_emergencyStopCount, m_tasks};
    }
    if (onSnapshotUpdated && snapToEmit.has_value()) {
        onSnapshotUpdated(*snapToEmit);
    }
}

void TaskEngine::FinishLiveAgentTask(
    std::string_view taskId,
    TaskStatus finalStatus,
    std::string summaryMessage,
    const std::function<void(const TaskQueueSnapshot&)>& onSnapshotUpdated) {
    std::optional<TaskQueueSnapshot> snapToEmit;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        TaskRecord* task = FindTaskLocked(taskId);
        if (task) {
            if (task->status == TaskStatus::Running || task->status == TaskStatus::Queued ||
                task->status == TaskStatus::AwaitingApproval) {
                task->pendingApproval.reset();
                task->status = finalStatus;
                task->summaryMessage = std::move(summaryMessage);
            }
        }
        if (m_activeTaskId == taskId) {
            m_activeTaskId.clear();
            m_approvedActionId.clear();
            ++m_leaseEpoch;
            PromoteNextQueuedLocked();
        }
        PersistLocked();
        m_approvalCv.notify_all();
        snapToEmit = TaskQueueSnapshot{m_activeTaskId, m_leaseEpoch, m_emergencyStopCount, m_tasks};
    }
    if (onSnapshotUpdated && snapToEmit.has_value()) {
        onSnapshotUpdated(*snapToEmit);
    }
}

TaskQueueSnapshot TaskEngine::GetSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return TaskQueueSnapshot{
        .activeTaskId = m_activeTaskId,
        .leaseEpoch = m_leaseEpoch,
        .emergencyStopCount = m_emergencyStopCount,
        .tasks = m_tasks,
    };
}

bool TaskEngine::HasRunnableWork() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_activeTaskId.empty()) {
        for (const TaskRecord& t : m_tasks) {
            if (t.status == TaskStatus::Queued) return true;
        }
        return false;
    }
    for (const TaskRecord& t : m_tasks) {
        if (t.taskId == m_activeTaskId) {
            return t.status == TaskStatus::Running && !t.isExternalAgentDriven;
        }
    }
    return false;
}

}  // namespace klyro::core
