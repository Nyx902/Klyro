#pragma once

#include "klyro/core/SystemInfo.h"

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

struct MemoryItem {
    std::string id;
    std::string category;  // "preference" | "fact" | "workflow" | "note"
    std::string title;
    std::string content;
    std::string createdAtUtc;
    std::string updatedAtUtc;
};

struct MemorySnapshot {
    std::vector<MemoryItem> items;
    std::uint32_t totalCount{0};
    bool recoveredFromCorruption{false};
};

struct ExperienceTrace {
    std::string id;
    std::string goal;
    std::string appName;
    std::string stepsSummary;
    bool success{false};
    std::string createdAtUtc;
};

struct ControlAlias {
    std::string appName;
    std::string phrase;
    std::string targetControl;
    std::uint32_t hitCount{1};
    std::string updatedAtUtc;
};

struct PersistedChatMessage {
    std::string chatId;
    std::string role;
    std::string model;
    std::string content;
    std::string createdAtUtc;
};

// Pure secret & path scrubber for local diagnostic exports.
std::string ScrubSensitiveText(std::string_view raw);

std::filesystem::path DefaultMemoryStorePath();
std::filesystem::path DefaultMemoryDbPath();

class MemoryStore {
public:
    explicit MemoryStore(std::filesystem::path storagePath = DefaultMemoryStorePath());
    ~MemoryStore();

    MemoryStore(const MemoryStore&) = delete;
    MemoryStore& operator=(const MemoryStore&) = delete;

    bool IsSqliteBacked() const noexcept;

    MemorySnapshot List(std::string_view queryUtf8 = "") const;
    MemorySnapshot Upsert(
        std::string_view id,
        std::string_view category,
        std::string_view title,
        std::string_view content);
    MemorySnapshot Delete(std::string_view id);
    MemorySnapshot WipeAll();
    std::string ExportJson() const;

    // Experience traces (screen-use / UFO pattern)
    void RecordExperienceTrace(
        std::string_view goal,
        std::string_view appName,
        std::string_view stepsSummary,
        bool success);
    std::vector<ExperienceTrace> RecallRelevantExperiences(
        std::string_view queryUtf8,
        std::size_t maxResults = 4) const;

    // Learned control alias vocabulary (screen-use vocab.json pattern)
    void LearnControlAlias(
        std::string_view appName,
        std::string_view phrase,
        std::string_view targetControl);
    std::string LookupControlAlias(
        std::string_view appName,
        std::string_view phrase) const;

    // Persistent conversation history
    void SaveChatMessage(
        std::string_view chatId,
        std::string_view role,
        std::string_view model,
        std::string_view content);
    std::vector<PersistedChatMessage> LoadChatHistory(
        std::string_view chatId,
        std::size_t maxMessages = 60) const;

    void RecordDiagnostic(std::string_view level, std::string_view component, std::string_view message);
    std::string ExportScrubbedDiagnosticsJson(const RuntimeSystemInfo& hostInfo) const;

private:
    struct DiagnosticEntry {
        std::string timestampUtc;
        std::string level;
        std::string component;
        std::string message;
    };

    void LoadFromDiskLocked();
    bool SaveToDiskLocked() const;
    void InitSqliteLocked();
    void CloseSqliteLocked() noexcept;
    void MigrateLegacyJsonIfPresentLocked();
    void ReloadItemsFromSqliteLocked();
    static std::string NormalizeCategory(std::string_view category);
    static bool ContainsCaseInsensitive(std::string_view haystack, std::string_view needle);

    std::filesystem::path m_storagePath;
    mutable std::mutex m_mutex;
    void* m_sqliteDb{nullptr};  // sqlite3*
    std::vector<MemoryItem> m_items;
    std::vector<ExperienceTrace> m_traces;
    std::vector<ControlAlias> m_aliases;
    std::vector<PersistedChatMessage> m_chatMessages;
    std::vector<DiagnosticEntry> m_diagnostics;
    std::uint64_t m_nextIdSeq{1};
    bool m_recoveredFromCorruption{false};
};

}  // namespace klyro::core
