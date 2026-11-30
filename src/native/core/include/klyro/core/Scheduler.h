#pragma once

// Local permission-aware scheduled routines and reminders.
// Pattern adapted cleanly from MastLLM/OpenTARS
// (commit a283ee27580a55d59d66feb9de24225b7783fde5, MIT):
// enforces minimum 5-minute interval, locked-desktop skip, and TaskEngine R3 approvals.

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

struct sqlite3;

namespace klyro::core {

inline constexpr std::uint32_t kMinScheduleIntervalMinutes = 5;

struct ScheduleJob {
    std::string id;
    std::string title;
    std::string prompt;
    std::uint32_t intervalMinutes{60};
    bool requireApprovalOnSensitive{true};
    bool enabled{true};
    std::uint64_t lastRunEpochMs{0};
    std::uint64_t nextRunEpochMs{0};
    std::string lastStatus{"idle"};
    std::string lastMessage;
};

// Pure helpers (unit-testable offline)
std::uint32_t ClampScheduleIntervalMinutes(std::uint32_t requestedMinutes) noexcept;
bool IsInteractiveDesktopUnlocked() noexcept;
std::filesystem::path DefaultSchedulerDbPath();

// Persistent local routine scheduler backed by Windows inbox winsqlite3.
class LocalScheduler {
public:
    explicit LocalScheduler(std::filesystem::path dbPath = DefaultSchedulerDbPath());
    ~LocalScheduler();

    LocalScheduler(const LocalScheduler&) = delete;
    LocalScheduler& operator=(const LocalScheduler&) = delete;

    std::vector<ScheduleJob> UpsertJob(
        std::string_view id,
        std::string_view title,
        std::string_view prompt,
        std::uint32_t intervalMinutes,
        bool enabled = true,
        bool requireApprovalOnSensitive = true);

    std::vector<ScheduleJob> ToggleJob(std::string_view id, bool enabled);
    std::vector<ScheduleJob> DeleteJob(std::string_view id);
    std::vector<ScheduleJob> ListJobs() const;

    // Evaluates due enabled jobs cleanly without busy-waiting; returns count triggered or updated.
    std::size_t PollDueJobs(
        std::uint64_t nowEpochMs,
        bool desktopUnlocked,
        bool taskEngineBusy,
        const std::function<bool(const ScheduleJob&, std::string& outMsg)>& runner);

    using DueJobRunner = std::function<bool(const ScheduleJob&, std::string& outMsg)>;
    void Start(
        DueJobRunner runner,
        std::function<bool()> isEngineBusy);
    void Stop();

private:
    void OpenAndInitDbLocked();
    void CloseDbLocked() noexcept;
    std::vector<ScheduleJob> LoadAllLocked() const;
    static std::uint64_t NowEpochMs() noexcept;

    std::filesystem::path m_dbPath;
    mutable std::mutex m_mutex;
    sqlite3* m_db{nullptr};

    std::mutex m_workerMutex;
    std::condition_variable m_workerCv;
    bool m_stopRequested{false};
    std::thread m_workerThread;
};

}  // namespace klyro::core
