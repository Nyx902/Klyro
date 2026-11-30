#include "klyro/core/Scheduler.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <winsqlite/winsqlite3.h>
#include <winrt/base.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace klyro::core {
namespace {

std::string SafeColStr(sqlite3_stmt* stmt, int col) {
    const unsigned char* txt = sqlite3_column_text(stmt, col);
    return txt ? reinterpret_cast<const char*>(txt) : std::string{};
}

}  // namespace

std::uint32_t ClampScheduleIntervalMinutes(std::uint32_t requestedMinutes) noexcept {
    return std::max<std::uint32_t>(kMinScheduleIntervalMinutes, requestedMinutes);
}

bool IsInteractiveDesktopUnlocked() noexcept {
    // OpenInputDesktop succeeds on an unlocked interactive session and fails (ERROR_ACCESS_DENIED)
    // or returns Winlogon/Screen-saver desktop when locked on Windows 11.
    HDESK hDesk = ::OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!hDesk) {
        return false;
    }
    wchar_t nameBuf[128]{};
    DWORD needed = 0;
    bool isDefault = false;
    if (::GetUserObjectInformationW(hDesk, UOI_NAME, nameBuf, sizeof(nameBuf), &needed)) {
        isDefault = (_wcsicmp(nameBuf, L"Default") == 0);
    }
    ::CloseDesktop(hDesk);
    return isDefault;
}

std::filesystem::path DefaultSchedulerDbPath() {
    wchar_t* localAppData = nullptr;
    std::size_t len = 0;
    std::filesystem::path base;
    if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 && localAppData != nullptr) {
        base = std::filesystem::path(localAppData) / L"Klyro";
        std::free(localAppData);
    } else {
        std::error_code ec;
        base = std::filesystem::temp_directory_path(ec) / L"Klyro";
    }
    return base / L"klyro.db";
}

std::uint64_t LocalScheduler::NowEpochMs() noexcept {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

LocalScheduler::LocalScheduler(std::filesystem::path dbPath) : m_dbPath(std::move(dbPath)) {
    std::lock_guard<std::mutex> lock(m_mutex);
    OpenAndInitDbLocked();
}

LocalScheduler::~LocalScheduler() {
    Stop();
    std::lock_guard<std::mutex> lock(m_mutex);
    CloseDbLocked();
}

void LocalScheduler::CloseDbLocked() noexcept {
    if (m_db) {
        sqlite3_close_v2(m_db);
        m_db = nullptr;
    }
}

void LocalScheduler::OpenAndInitDbLocked() {
    if (m_dbPath.empty()) return;
    std::error_code ec;
    if (m_dbPath.has_parent_path()) {
        std::filesystem::create_directories(m_dbPath.parent_path(), ec);
    }
    const std::string pathUtf8 = winrt::to_string(m_dbPath.wstring());
    if (sqlite3_open_v2(
            pathUtf8.c_str(),
            &m_db,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
            nullptr) != SQLITE_OK) {
        CloseDbLocked();
        return;
    }
    sqlite3_busy_timeout(m_db, 3000);
    sqlite3_exec(m_db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(
        m_db,
        "CREATE TABLE IF NOT EXISTS schedules ("
        "id TEXT PRIMARY KEY,"
        "title TEXT NOT NULL,"
        "prompt TEXT NOT NULL,"
        "interval_minutes INTEGER NOT NULL,"
        "require_approval INTEGER NOT NULL DEFAULT 1,"
        "enabled INTEGER NOT NULL DEFAULT 1,"
        "last_run_epoch_ms INTEGER NOT NULL DEFAULT 0,"
        "next_run_epoch_ms INTEGER NOT NULL DEFAULT 0,"
        "last_status TEXT NOT NULL DEFAULT 'idle',"
        "last_message TEXT NOT NULL DEFAULT '');",
        nullptr,
        nullptr,
        nullptr);
}

std::vector<ScheduleJob> LocalScheduler::LoadAllLocked() const {
    std::vector<ScheduleJob> jobs;
    if (!m_db) return jobs;

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(
            m_db,
            "SELECT id, title, prompt, interval_minutes, require_approval, enabled, "
            "last_run_epoch_ms, next_run_epoch_ms, last_status, last_message "
            "FROM schedules ORDER BY title ASC;",
            -1,
            &stmt,
            nullptr) != SQLITE_OK) {
        return jobs;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        ScheduleJob j{};
        j.id = SafeColStr(stmt, 0);
        j.title = SafeColStr(stmt, 1);
        j.prompt = SafeColStr(stmt, 2);
        j.intervalMinutes = static_cast<std::uint32_t>(sqlite3_column_int(stmt, 3));
        j.requireApprovalOnSensitive = (sqlite3_column_int(stmt, 4) != 0);
        j.enabled = (sqlite3_column_int(stmt, 5) != 0);
        j.lastRunEpochMs = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 6));
        j.nextRunEpochMs = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 7));
        j.lastStatus = SafeColStr(stmt, 8);
        j.lastMessage = SafeColStr(stmt, 9);
        jobs.push_back(std::move(j));
    }
    sqlite3_finalize(stmt);
    return jobs;
}

std::vector<ScheduleJob> LocalScheduler::UpsertJob(
    std::string_view id,
    std::string_view title,
    std::string_view prompt,
    std::uint32_t intervalMinutes,
    bool enabled,
    bool requireApprovalOnSensitive) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db || title.empty() || prompt.empty()) return LoadAllLocked();

    const std::uint64_t nowMs = NowEpochMs();
    const std::uint32_t clamped = ClampScheduleIntervalMinutes(intervalMinutes);
    const std::string jobId = id.empty() ? ("sched_" + std::to_string(nowMs)) : std::string(id);
    const std::uint64_t nextRunMs = nowMs + static_cast<std::uint64_t>(clamped) * 60000ULL;

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(
            m_db,
            "INSERT INTO schedules (id, title, prompt, interval_minutes, require_approval, enabled, last_run_epoch_ms, next_run_epoch_ms, last_status, last_message) "
            "VALUES (?1, ?2, ?3, ?4, ?5, ?6, 0, ?7, 'idle', '') "
            "ON CONFLICT(id) DO UPDATE SET "
            "title=excluded.title, prompt=excluded.prompt, interval_minutes=excluded.interval_minutes, "
            "require_approval=excluded.require_approval, enabled=excluded.enabled;",
            -1,
            &stmt,
            nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, jobId.c_str(), static_cast<int>(jobId.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, title.data(), static_cast<int>(title.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, prompt.data(), static_cast<int>(prompt.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 4, static_cast<int>(clamped));
        sqlite3_bind_int(stmt, 5, requireApprovalOnSensitive ? 1 : 0);
        sqlite3_bind_int(stmt, 6, enabled ? 1 : 0);
        sqlite3_bind_int64(stmt, 7, static_cast<sqlite3_int64>(nextRunMs));
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    return LoadAllLocked();
}

std::vector<ScheduleJob> LocalScheduler::ToggleJob(std::string_view id, bool enabled) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db || id.empty()) return LoadAllLocked();
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE schedules SET enabled=?1 WHERE id=?2;", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, enabled ? 1 : 0);
        sqlite3_bind_text(stmt, 2, id.data(), static_cast<int>(id.size()), SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    return LoadAllLocked();
}

std::vector<ScheduleJob> LocalScheduler::DeleteJob(std::string_view id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db || id.empty()) return LoadAllLocked();
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM schedules WHERE id=?1;", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, id.data(), static_cast<int>(id.size()), SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    return LoadAllLocked();
}

std::vector<ScheduleJob> LocalScheduler::ListJobs() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return LoadAllLocked();
}

std::size_t LocalScheduler::PollDueJobs(
    std::uint64_t nowEpochMs,
    bool desktopUnlocked,
    bool taskEngineBusy,
    const std::function<bool(const ScheduleJob&, std::string& outMsg)>& runner) {
    std::vector<ScheduleJob> due;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& j : LoadAllLocked()) {
            if (j.enabled && j.nextRunEpochMs <= nowEpochMs) {
                due.push_back(j);
            }
        }
    }
    if (due.empty()) return 0;

    std::size_t processed = 0;
    for (const ScheduleJob& job : due) {
        std::string status;
        std::string message;
        const std::uint64_t nextMs =
            nowEpochMs + static_cast<std::uint64_t>(ClampScheduleIntervalMinutes(job.intervalMinutes)) * 60000ULL;

        if (!desktopUnlocked) {
            // OpenTARS rule: do not run GUI automation blindly while Windows is locked; record honest skip.
            status = "skipped_locked";
            message = "Skipped scheduled run because the Windows session is locked.";
        } else if (taskEngineBusy) {
            // Never preempt active user task lease; defer 1 minute cleanly.
            status = "deferred_busy";
            message = "Deferred because another Klyro task currently holds the active lease.";
        } else if (runner) {
            const bool ok = runner(job, message);
            status = ok ? "completed" : "error";
            if (message.empty()) message = ok ? "Scheduled task queued." : "Scheduled run failed.";
            taskEngineBusy = true;  // Only trigger at most one scheduled task per poll tick to keep lease serialized
        }

        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_db) {
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(
                    m_db,
                    "UPDATE schedules SET last_run_epoch_ms=?1, next_run_epoch_ms=?2, last_status=?3, last_message=?4 WHERE id=?5;",
                    -1,
                    &stmt,
                    nullptr) == SQLITE_OK) {
                const std::uint64_t effectiveNext = (status == "deferred_busy") ? (nowEpochMs + 60000ULL) : nextMs;
                sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(nowEpochMs));
                sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(effectiveNext));
                sqlite3_bind_text(stmt, 3, status.c_str(), static_cast<int>(status.size()), SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 4, message.c_str(), static_cast<int>(message.size()), SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 5, job.id.c_str(), static_cast<int>(job.id.size()), SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
                ++processed;
            }
        }
    }
    return processed;
}

void LocalScheduler::Start(DueJobRunner runner, std::function<bool()> isEngineBusy) {
    Stop();
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_stopRequested = false;
    }
    m_workerThread = std::thread([this, runner = std::move(runner), isEngineBusy = std::move(isEngineBusy)]() {
        for (;;) {
            {
                std::unique_lock<std::mutex> lock(m_workerMutex);
                if (m_workerCv.wait_for(lock, std::chrono::seconds(15), [this]() { return m_stopRequested; })) {
                    break;
                }
            }
            const bool unlocked = IsInteractiveDesktopUnlocked();
            const bool busy = isEngineBusy ? isEngineBusy() : false;
            PollDueJobs(NowEpochMs(), unlocked, busy, runner);
        }
    });
}

void LocalScheduler::Stop() {
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_stopRequested = true;
    }
    m_workerCv.notify_all();
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
}

}  // namespace klyro::core
