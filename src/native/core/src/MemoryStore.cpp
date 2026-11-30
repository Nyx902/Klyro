#include "klyro/core/MemoryStore.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <winsqlite/winsqlite3.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

constexpr std::size_t kMaxMemories = 500;
constexpr std::size_t kMaxDiagnostics = 100;

std::string SafeGetString(const JsonObject &obj, std::wstring_view key) {
  if (!obj.HasKey(key))
    return {};
  IJsonValue v = obj.Lookup(key);
  return (v.ValueType() == JsonValueType::String)
             ? winrt::to_string(v.GetString())
             : std::string{};
}

std::string SqliteColStr(sqlite3_stmt *stmt, int col) {
  const unsigned char *txt = sqlite3_column_text(stmt, col);
  return txt ? reinterpret_cast<const char *>(txt) : std::string{};
}

std::string ToLowerAscii(std::string_view s) {
  std::string r(s);
  std::transform(r.begin(), r.end(), r.begin(), [](unsigned char c) {
    return (c < 128) ? static_cast<char>(std::tolower(c))
                     : static_cast<char>(c);
  });
  return r;
}

bool IsTokenChar(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ||
         c == '.' || c == '=' || c == '/';
}

void RedactAfterPrefix(std::string &text, std::string_view prefix,
                       std::string_view replacement) {
  std::size_t pos = 0;
  while ((pos = text.find(prefix, pos)) != std::string::npos) {
    std::size_t start = pos + prefix.size();
    while (start < text.size() && text[start] == ' ') {
      ++start;
    }
    std::size_t end = start;
    while (end < text.size() && IsTokenChar(text[end])) {
      ++end;
    }
    if (end > start) {
      text.replace(start, end - start, replacement);
      pos = start + replacement.size();
    } else {
      pos = start;
    }
  }
}

void RedactUsersPath(std::string &text) {
  std::string lower = ToLowerAscii(text);
  const std::string needle = "\\users\\";
  std::size_t pos = 0;
  while ((pos = lower.find(needle, pos)) != std::string::npos) {
    const std::size_t userStart = pos + needle.size();
    std::size_t userEnd = userStart;
    while (userEnd < text.size() && text[userEnd] != '\\' &&
           text[userEnd] != '/' &&
           !std::isspace(static_cast<unsigned char>(text[userEnd])) &&
           text[userEnd] != '"') {
      ++userEnd;
    }
    if (userEnd > userStart) {
      const std::string repl = "<redacted>";
      text.replace(userStart, userEnd - userStart, repl);
      lower.replace(userStart, userEnd - userStart, repl);
      pos = userStart + repl.size();
    } else {
      pos = userStart;
    }
  }
}

bool HasSqliteExtension(const std::filesystem::path &p) {
  const std::string ext =
      ToLowerAscii(winrt::to_string(p.extension().wstring()));
  return ext == ".db" || ext == ".sqlite" || ext == ".sqlite3";
}

} // namespace

std::string ScrubSensitiveText(std::string_view raw) {
  std::string out(raw);
  RedactAfterPrefix(out, "Bearer ", "<redacted_token>");
  RedactAfterPrefix(out, "bearer ", "<redacted_token>");
  RedactAfterPrefix(out, "sk-", "<redacted_key>");
  RedactAfterPrefix(out, "password=", "<redacted>");
  RedactAfterPrefix(out, "token=", "<redacted>");
  RedactAfterPrefix(out, "api_key=", "<redacted>");
  RedactUsersPath(out);
  return out;
}

std::filesystem::path DefaultMemoryStorePath() {
  wchar_t *localAppData = nullptr;
  std::size_t len = 0;
  std::filesystem::path base;
  if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 &&
      localAppData != nullptr) {
    base = std::filesystem::path(localAppData) / L"Klyro";
    std::free(localAppData);
  } else {
    std::error_code ec;
    base = std::filesystem::temp_directory_path(ec) / L"Klyro";
  }
  return base / L"memory_store.json";
}

std::filesystem::path DefaultMemoryDbPath() {
  wchar_t *localAppData = nullptr;
  std::size_t len = 0;
  std::filesystem::path base;
  if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 &&
      localAppData != nullptr) {
    base = std::filesystem::path(localAppData) / L"Klyro";
    std::free(localAppData);
  } else {
    std::error_code ec;
    base = std::filesystem::temp_directory_path(ec) / L"Klyro";
  }
  return base / L"klyro.db";
}

MemoryStore::MemoryStore(std::filesystem::path storagePath)
    : m_storagePath(std::move(storagePath)) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (!m_storagePath.empty() && HasSqliteExtension(m_storagePath)) {
    InitSqliteLocked();
  } else {
    LoadFromDiskLocked();
  }
}

MemoryStore::~MemoryStore() {
  std::lock_guard<std::mutex> lock(m_mutex);
  CloseSqliteLocked();
}

bool MemoryStore::IsSqliteBacked() const noexcept {
  std::lock_guard<std::mutex> lock(m_mutex);
  return m_sqliteDb != nullptr;
}

void MemoryStore::CloseSqliteLocked() noexcept {
  if (m_sqliteDb != nullptr) {
    sqlite3_close_v2(static_cast<sqlite3 *>(m_sqliteDb));
    m_sqliteDb = nullptr;
  }
}

void MemoryStore::InitSqliteLocked() {
  std::error_code ec;
  if (m_storagePath.has_parent_path()) {
    std::filesystem::create_directories(m_storagePath.parent_path(), ec);
  }

  auto openAndVerify = [this](bool verifyQuickCheck) -> sqlite3 * {
    sqlite3 *db = nullptr;
    const std::string pathUtf8 = winrt::to_string(m_storagePath.wstring());
    if (sqlite3_open_v2(pathUtf8.c_str(), &db,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                        nullptr) != SQLITE_OK) {
      if (db)
        sqlite3_close_v2(db);
      return nullptr;
    }
    sqlite3_busy_timeout(db, 3000);
    if (verifyQuickCheck) {
      sqlite3_stmt *stmt = nullptr;
      bool ok = false;
      if (sqlite3_prepare_v2(db, "PRAGMA quick_check(1);", -1, &stmt,
                             nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
          ok = (SqliteColStr(stmt, 0) == "ok");
        }
        sqlite3_finalize(stmt);
      }
      if (!ok) {
        sqlite3_close_v2(db);
        return nullptr;
      }
    }
    return db;
  };

  const bool existedBefore = std::filesystem::exists(m_storagePath, ec) &&
                             std::filesystem::file_size(m_storagePath, ec) > 0;
  sqlite3 *db = openAndVerify(existedBefore);
  if (!db && existedBefore) {
    const std::filesystem::path quarantine =
        m_storagePath.wstring() + L".corrupt.bak";
    std::filesystem::remove(quarantine, ec);
    std::filesystem::rename(m_storagePath, quarantine, ec);
    m_recoveredFromCorruption = true;
    db = openAndVerify(false);
  }
  if (!db) {
    return;
  }

  m_sqliteDb = db;
  sqlite3_exec(db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
  sqlite3_exec(
      db,
      "CREATE TABLE IF NOT EXISTS memories ("
      "id TEXT PRIMARY KEY, category TEXT NOT NULL, title TEXT NOT NULL, "
      "content TEXT NOT NULL,"
      "created_at TEXT NOT NULL, updated_at TEXT NOT NULL);"
      "CREATE TABLE IF NOT EXISTS experience_traces ("
      "id TEXT PRIMARY KEY, goal TEXT NOT NULL, app_name TEXT NOT NULL, "
      "steps_summary TEXT NOT NULL,"
      "success INTEGER NOT NULL, created_at TEXT NOT NULL);"
      "CREATE TABLE IF NOT EXISTS control_vocab ("
      "app_name TEXT NOT NULL, phrase TEXT NOT NULL, target_control TEXT NOT "
      "NULL,"
      "hit_count INTEGER NOT NULL DEFAULT 1, updated_at TEXT NOT NULL, PRIMARY "
      "KEY(app_name, phrase));"
      "CREATE TABLE IF NOT EXISTS conversations ("
      "seq INTEGER PRIMARY KEY AUTOINCREMENT, chat_id TEXT NOT NULL, role TEXT "
      "NOT NULL,"
      "model TEXT NOT NULL, content TEXT NOT NULL, created_at TEXT NOT NULL);",
      nullptr, nullptr, nullptr);

  ReloadItemsFromSqliteLocked();
  if (m_items.empty()) {
    MigrateLegacyJsonIfPresentLocked();
  }
}

void MemoryStore::MigrateLegacyJsonIfPresentLocked() {
  const std::filesystem::path legacyPath =
      m_storagePath.parent_path() / L"memory_store.json";
  std::error_code ec;
  if (!std::filesystem::exists(legacyPath, ec))
    return;

  std::ifstream ifs(legacyPath, std::ios::binary);
  if (!ifs.is_open())
    return;
  std::ostringstream ss;
  ss << ifs.rdbuf();
  ifs.close();

  JsonObject root{nullptr};
  if (!JsonObject::TryParse(winrt::to_hstring(ss.str()), root) ||
      !root.HasKey(L"items"))
    return;
  const IJsonValue itemsVal = root.Lookup(L"items");
  if (itemsVal.ValueType() != JsonValueType::Array)
    return;

  sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
  const JsonArray arr = itemsVal.GetArray();
  for (std::uint32_t i = 0; i < arr.Size() && i < kMaxMemories; ++i) {
    if (arr.GetAt(i).ValueType() != JsonValueType::Object)
      continue;
    const JsonObject o = arr.GetAt(i).GetObject();
    const std::string id = SafeGetString(o, L"id");
    const std::string cat = NormalizeCategory(SafeGetString(o, L"category"));
    const std::string title = SafeGetString(o, L"title");
    const std::string content = SafeGetString(o, L"content");
    const std::string created = SafeGetString(o, L"createdAtUtc");
    const std::string updated = SafeGetString(o, L"updatedAtUtc");
    if (id.empty() || title.empty())
      continue;

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db,
                           "INSERT OR IGNORE INTO memories (id, category, "
                           "title, content, created_at, updated_at) "
                           "VALUES (?1, ?2, ?3, ?4, ?5, ?6);",
                           -1, &stmt, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, id.c_str(), static_cast<int>(id.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 2, cat.c_str(), static_cast<int>(cat.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 3, title.c_str(), static_cast<int>(title.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 4, content.c_str(),
                        static_cast<int>(content.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 5, created.c_str(),
                        static_cast<int>(created.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 6, updated.c_str(),
                        static_cast<int>(updated.size()), SQLITE_TRANSIENT);
      sqlite3_step(stmt);
      sqlite3_finalize(stmt);
    }
  }
  ReloadItemsFromSqliteLocked();
}

void MemoryStore::ReloadItemsFromSqliteLocked() {
  m_items.clear();
  sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
  if (!db)
    return;

  sqlite3_stmt *stmt = nullptr;
  if (sqlite3_prepare_v2(db,
                         "SELECT id, category, title, content, created_at, "
                         "updated_at FROM memories "
                         "ORDER BY rowid DESC LIMIT 500;",
                         -1, &stmt, nullptr) != SQLITE_OK) {
    return;
  }
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    MemoryItem it{};
    it.id = SqliteColStr(stmt, 0);
    it.category = NormalizeCategory(SqliteColStr(stmt, 1));
    it.title = SqliteColStr(stmt, 2);
    it.content = SqliteColStr(stmt, 3);
    it.createdAtUtc = SqliteColStr(stmt, 4);
    it.updatedAtUtc = SqliteColStr(stmt, 5);
    m_items.push_back(std::move(it));
    ++m_nextIdSeq;
  }
  sqlite3_finalize(stmt);
}

std::string MemoryStore::NormalizeCategory(std::string_view category) {
  if (category == "preference" || category == "fact" ||
      category == "workflow" || category == "note") {
    return std::string(category);
  }
  return "note";
}

bool MemoryStore::ContainsCaseInsensitive(std::string_view haystack,
                                          std::string_view needle) {
  if (needle.empty())
    return true;
  return ToLowerAscii(haystack).find(ToLowerAscii(needle)) != std::string::npos;
}

void MemoryStore::LoadFromDiskLocked() {
  if (m_storagePath.empty())
    return;
  std::error_code ec;
  if (!std::filesystem::exists(m_storagePath, ec)) {
    return;
  }

  std::ifstream ifs(m_storagePath, std::ios::binary);
  if (!ifs.is_open()) {
    return;
  }
  std::ostringstream ss;
  ss << ifs.rdbuf();
  ifs.close();
  const std::string raw = ss.str();

  JsonObject root;
  if (!JsonObject::TryParse(winrt::to_hstring(raw), root) ||
      !root.HasKey(L"items")) {
    // Crash recovery: quarantine corrupt store file and start clean.
    const std::filesystem::path quarantine =
        m_storagePath.wstring() + L".corrupt.bak";
    std::filesystem::rename(m_storagePath, quarantine, ec);
    m_items.clear();
    m_recoveredFromCorruption = true;
    return;
  }

  IJsonValue itemsVal = root.Lookup(L"items");
  if (itemsVal.ValueType() != JsonValueType::Array) {
    m_recoveredFromCorruption = true;
    return;
  }

  m_items.clear();
  JsonArray arr = itemsVal.GetArray();
  for (std::uint32_t i = 0; i < arr.Size() && m_items.size() < kMaxMemories;
       ++i) {
    if (arr.GetAt(i).ValueType() != JsonValueType::Object)
      continue;
    JsonObject o = arr.GetAt(i).GetObject();
    MemoryItem item{};
    item.id = SafeGetString(o, L"id");
    item.category = NormalizeCategory(SafeGetString(o, L"category"));
    item.title = SafeGetString(o, L"title");
    item.content = SafeGetString(o, L"content");
    item.createdAtUtc = SafeGetString(o, L"createdAtUtc");
    item.updatedAtUtc = SafeGetString(o, L"updatedAtUtc");
    if (!item.id.empty() && !item.title.empty()) {
      m_items.push_back(std::move(item));
      ++m_nextIdSeq;
    }
  }
}

bool MemoryStore::SaveToDiskLocked() const {
  if (m_storagePath.empty() || m_sqliteDb != nullptr)
    return true;

  std::error_code ec;
  if (m_storagePath.has_parent_path()) {
    std::filesystem::create_directories(m_storagePath.parent_path(), ec);
  }

  JsonArray arr;
  for (const auto &item : m_items) {
    JsonObject o;
    o.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(item.id)));
    o.Insert(L"category",
             JsonValue::CreateStringValue(winrt::to_hstring(item.category)));
    o.Insert(L"title",
             JsonValue::CreateStringValue(winrt::to_hstring(item.title)));
    o.Insert(L"content",
             JsonValue::CreateStringValue(winrt::to_hstring(item.content)));
    o.Insert(L"createdAtUtc", JsonValue::CreateStringValue(
                                  winrt::to_hstring(item.createdAtUtc)));
    o.Insert(L"updatedAtUtc", JsonValue::CreateStringValue(
                                  winrt::to_hstring(item.updatedAtUtc)));
    arr.Append(o);
  }

  JsonObject root;
  root.Insert(L"schemaVersion", JsonValue::CreateNumberValue(1));
  root.Insert(L"savedAtUtc", JsonValue::CreateStringValue(
                                 winrt::to_hstring(CurrentUtcIso8601())));
  root.Insert(L"items", arr);

  const std::string serialized = winrt::to_string(root.Stringify());
  const std::filesystem::path tmp = m_storagePath.wstring() + L".tmp";
  {
    std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open())
      return false;
    ofs.write(serialized.data(),
              static_cast<std::streamsize>(serialized.size()));
    ofs.flush();
    if (!ofs.good())
      return false;
  }
  return ::MoveFileExW(tmp.c_str(), m_storagePath.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

MemorySnapshot MemoryStore::List(std::string_view queryUtf8) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  MemorySnapshot snap{};
  snap.totalCount = static_cast<std::uint32_t>(m_items.size());
  snap.recoveredFromCorruption = m_recoveredFromCorruption;
  for (const auto &item : m_items) {
    if (queryUtf8.empty() || ContainsCaseInsensitive(item.title, queryUtf8) ||
        ContainsCaseInsensitive(item.content, queryUtf8) ||
        ContainsCaseInsensitive(item.category, queryUtf8)) {
      snap.items.push_back(item);
    }
  }
  return snap;
}

MemorySnapshot MemoryStore::Upsert(std::string_view id,
                                   std::string_view category,
                                   std::string_view title,
                                   std::string_view content) {
  std::lock_guard<std::mutex> lock(m_mutex);
  const std::string now = CurrentUtcIso8601();
  const std::string normCat = NormalizeCategory(category);

  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    std::string targetId(id);
    bool updatedExisting = false;
    if (!targetId.empty()) {
      sqlite3_stmt *chk = nullptr;
      if (sqlite3_prepare_v2(db, "SELECT 1 FROM memories WHERE id=?1;", -1,
                             &chk, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(chk, 1, targetId.c_str(),
                          static_cast<int>(targetId.size()), SQLITE_TRANSIENT);
        updatedExisting = (sqlite3_step(chk) == SQLITE_ROW);
        sqlite3_finalize(chk);
      }
    }
    if (targetId.empty()) {
      targetId = "mem_" + std::to_string(m_nextIdSeq++) + "_" +
                 std::to_string(::GetTickCount64());
    }

    sqlite3_stmt *stmt = nullptr;
    const char *sql = updatedExisting
                          ? "UPDATE memories SET category=?1, title=?2, "
                            "content=?3, updated_at=?4 WHERE id=?5;"
                          : "INSERT OR REPLACE INTO memories (id, category, "
                            "title, content, created_at, updated_at) "
                            "VALUES (?5, ?1, ?2, ?3, ?4, ?4);";
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, normCat.c_str(),
                        static_cast<int>(normCat.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 2, title.data(), static_cast<int>(title.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 3, content.data(),
                        static_cast<int>(content.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 4, now.c_str(), static_cast<int>(now.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 5, targetId.c_str(),
                        static_cast<int>(targetId.size()), SQLITE_TRANSIENT);
      sqlite3_step(stmt);
      sqlite3_finalize(stmt);
    }
    ReloadItemsFromSqliteLocked();
    return MemorySnapshot{m_items, static_cast<std::uint32_t>(m_items.size()),
                          m_recoveredFromCorruption};
  }

  if (!id.empty()) {
    for (auto &existing : m_items) {
      if (existing.id == id) {
        existing.category = normCat;
        existing.title = std::string(title);
        existing.content = std::string(content);
        existing.updatedAtUtc = now;
        SaveToDiskLocked();
        return MemorySnapshot{m_items,
                              static_cast<std::uint32_t>(m_items.size()),
                              m_recoveredFromCorruption};
      }
    }
  }

  if (m_items.size() >= kMaxMemories) {
    m_items.erase(m_items.begin());
  }

  MemoryItem item{};
  item.id = "mem_" + std::to_string(m_nextIdSeq++) + "_" +
            std::to_string(::GetTickCount64());
  item.category = normCat;
  item.title = std::string(title);
  item.content = std::string(content);
  item.createdAtUtc = now;
  item.updatedAtUtc = now;
  m_items.insert(m_items.begin(), std::move(item));
  SaveToDiskLocked();

  return MemorySnapshot{m_items, static_cast<std::uint32_t>(m_items.size()),
                        m_recoveredFromCorruption};
}

MemorySnapshot MemoryStore::Delete(std::string_view id) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, "DELETE FROM memories WHERE id=?1;", -1, &stmt,
                           nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, id.data(), static_cast<int>(id.size()),
                        SQLITE_TRANSIENT);
      sqlite3_step(stmt);
      sqlite3_finalize(stmt);
    }
    ReloadItemsFromSqliteLocked();
    return MemorySnapshot{m_items, static_cast<std::uint32_t>(m_items.size()),
                          m_recoveredFromCorruption};
  }

  m_items.erase(
      std::remove_if(m_items.begin(), m_items.end(),
                     [&](const MemoryItem &it) { return it.id == id; }),
      m_items.end());
  SaveToDiskLocked();
  return MemorySnapshot{m_items, static_cast<std::uint32_t>(m_items.size()),
                        m_recoveredFromCorruption};
}

MemorySnapshot MemoryStore::WipeAll() {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_exec(db, "DELETE FROM memories;", nullptr, nullptr, nullptr);
  }
  m_items.clear();
  SaveToDiskLocked();
  return MemorySnapshot{m_items, 0, m_recoveredFromCorruption};
}

std::string MemoryStore::ExportJson() const {
  std::lock_guard<std::mutex> lock(m_mutex);
  JsonArray arr;
  for (const auto &item : m_items) {
    JsonObject o;
    o.Insert(L"id", JsonValue::CreateStringValue(winrt::to_hstring(item.id)));
    o.Insert(L"category",
             JsonValue::CreateStringValue(winrt::to_hstring(item.category)));
    o.Insert(L"title",
             JsonValue::CreateStringValue(winrt::to_hstring(item.title)));
    o.Insert(L"content",
             JsonValue::CreateStringValue(winrt::to_hstring(item.content)));
    o.Insert(L"createdAtUtc", JsonValue::CreateStringValue(
                                  winrt::to_hstring(item.createdAtUtc)));
    o.Insert(L"updatedAtUtc", JsonValue::CreateStringValue(
                                  winrt::to_hstring(item.updatedAtUtc)));
    arr.Append(o);
  }
  JsonObject root;
  root.Insert(L"exportedAtUtc", JsonValue::CreateStringValue(
                                    winrt::to_hstring(CurrentUtcIso8601())));
  root.Insert(L"count", JsonValue::CreateNumberValue(
                            static_cast<double>(m_items.size())));
  root.Insert(L"memories", arr);
  return winrt::to_string(root.Stringify());
}

void MemoryStore::RecordExperienceTrace(std::string_view goal,
                                        std::string_view appName,
                                        std::string_view stepsSummary,
                                        bool success) {
  if (goal.empty())
    return;
  std::lock_guard<std::mutex> lock(m_mutex);
  const std::string now = CurrentUtcIso8601();
  const std::string id = "exp_" + std::to_string(m_nextIdSeq++) + "_" +
                         std::to_string(::GetTickCount64());

  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO experience_traces (id, goal, app_name, "
                           "steps_summary, success, created_at) "
                           "VALUES (?1, ?2, ?3, ?4, ?5, ?6);",
                           -1, &stmt, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, id.c_str(), static_cast<int>(id.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 2, goal.data(), static_cast<int>(goal.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 3, appName.data(),
                        static_cast<int>(appName.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 4, stepsSummary.data(),
                        static_cast<int>(stepsSummary.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_int(stmt, 5, success ? 1 : 0);
      sqlite3_bind_text(stmt, 6, now.c_str(), static_cast<int>(now.size()),
                        SQLITE_TRANSIENT);
      sqlite3_step(stmt);
      sqlite3_finalize(stmt);
    }
    return;
  }

  m_traces.push_back(ExperienceTrace{id, std::string(goal),
                                     std::string(appName),
                                     std::string(stepsSummary), success, now});
}

std::vector<ExperienceTrace>
MemoryStore::RecallRelevantExperiences(std::string_view queryUtf8,
                                       std::size_t maxResults) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  std::vector<ExperienceTrace> pool;
  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "SELECT id, goal, app_name, steps_summary, success, created_at "
            "FROM experience_traces WHERE success=1 ORDER BY rowid DESC LIMIT "
            "60;",
            -1, &stmt, nullptr) == SQLITE_OK) {
      while (sqlite3_step(stmt) == SQLITE_ROW) {
        pool.push_back(ExperienceTrace{
            SqliteColStr(stmt, 0),
            SqliteColStr(stmt, 1),
            SqliteColStr(stmt, 2),
            SqliteColStr(stmt, 3),
            sqlite3_column_int(stmt, 4) != 0,
            SqliteColStr(stmt, 5),
        });
      }
      sqlite3_finalize(stmt);
    }
  } else {
    for (const auto &t : m_traces) {
      if (t.success)
        pool.push_back(t);
    }
  }

  // Rank simple token overlap cleanly (no external vector dependency required).
  std::vector<std::string> tokens;
  std::string cur;
  for (char ch : ToLowerAscii(queryUtf8)) {
    if (std::isalnum(static_cast<unsigned char>(ch)) ||
        static_cast<unsigned char>(ch) >= 128) {
      cur.push_back(ch);
    } else if (!cur.empty()) {
      if (cur.size() >= 3)
        tokens.push_back(cur);
      cur.clear();
    }
  }
  if (cur.size() >= 3)
    tokens.push_back(cur);

  std::vector<std::pair<int, ExperienceTrace>> scored;
  for (const auto &t : pool) {
    const std::string hay =
        ToLowerAscii(t.goal + " " + t.appName + " " + t.stepsSummary);
    int score = tokens.empty() ? 1 : 0;
    for (const auto &tok : tokens) {
      if (hay.find(tok) != std::string::npos)
        ++score;
    }
    if (score > 0) {
      scored.push_back({score, t});
    }
  }
  std::stable_sort(
      scored.begin(), scored.end(),
      [](const auto &a, const auto &b) { return a.first > b.first; });

  std::vector<ExperienceTrace> out;
  for (std::size_t i = 0; i < scored.size() && out.size() < maxResults; ++i) {
    out.push_back(std::move(scored[i].second));
  }
  return out;
}

void MemoryStore::LearnControlAlias(std::string_view appName,
                                    std::string_view phrase,
                                    std::string_view targetControl) {
  if (appName.empty() || phrase.empty() || targetControl.empty())
    return;
  std::lock_guard<std::mutex> lock(m_mutex);
  const std::string appLow = ToLowerAscii(appName);
  const std::string phraseLow = ToLowerAscii(phrase);
  const std::string now = CurrentUtcIso8601();

  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO control_vocab (app_name, phrase, "
                           "target_control, hit_count, updated_at) "
                           "VALUES (?1, ?2, ?3, 1, ?4) "
                           "ON CONFLICT(app_name, phrase) DO UPDATE SET "
                           "target_control=excluded.target_control, "
                           "hit_count=control_vocab.hit_count+1, "
                           "updated_at=excluded.updated_at;",
                           -1, &stmt, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, appLow.c_str(),
                        static_cast<int>(appLow.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 2, phraseLow.c_str(),
                        static_cast<int>(phraseLow.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 3, targetControl.data(),
                        static_cast<int>(targetControl.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 4, now.c_str(), static_cast<int>(now.size()),
                        SQLITE_TRANSIENT);
      sqlite3_step(stmt);
      sqlite3_finalize(stmt);
    }
    return;
  }

  for (auto &a : m_aliases) {
    if (a.appName == appLow && a.phrase == phraseLow) {
      a.targetControl = std::string(targetControl);
      ++a.hitCount;
      a.updatedAtUtc = now;
      return;
    }
  }
  m_aliases.push_back(
      ControlAlias{appLow, phraseLow, std::string(targetControl), 1, now});
}

std::string MemoryStore::LookupControlAlias(std::string_view appName,
                                            std::string_view phrase) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  const std::string appLow = ToLowerAscii(appName);
  const std::string phraseLow = ToLowerAscii(phrase);

  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_stmt *stmt = nullptr;
    std::string found;
    if (sqlite3_prepare_v2(db,
                           "SELECT target_control FROM control_vocab WHERE "
                           "app_name=?1 AND phrase=?2;",
                           -1, &stmt, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, appLow.c_str(),
                        static_cast<int>(appLow.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 2, phraseLow.c_str(),
                        static_cast<int>(phraseLow.size()), SQLITE_TRANSIENT);
      if (sqlite3_step(stmt) == SQLITE_ROW) {
        found = SqliteColStr(stmt, 0);
      }
      sqlite3_finalize(stmt);
    }
    return found;
  }

  for (const auto &a : m_aliases) {
    if (a.appName == appLow && a.phrase == phraseLow)
      return a.targetControl;
  }
  return {};
}

void MemoryStore::SaveChatMessage(std::string_view chatId,
                                  std::string_view role, std::string_view model,
                                  std::string_view content) {
  if (chatId.empty() || role.empty() || content.empty())
    return;
  std::lock_guard<std::mutex> lock(m_mutex);
  const std::string now = CurrentUtcIso8601();

  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO conversations (chat_id, role, model, "
                           "content, created_at) VALUES (?1, ?2, ?3, ?4, ?5);",
                           -1, &stmt, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, chatId.data(), static_cast<int>(chatId.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 2, role.data(), static_cast<int>(role.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 3, model.data(), static_cast<int>(model.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 4, content.data(),
                        static_cast<int>(content.size()), SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt, 5, now.c_str(), static_cast<int>(now.size()),
                        SQLITE_TRANSIENT);
      sqlite3_step(stmt);
      sqlite3_finalize(stmt);
    }
    return;
  }

  m_chatMessages.push_back(
      PersistedChatMessage{std::string(chatId), std::string(role),
                           std::string(model), std::string(content), now});
}

std::vector<PersistedChatMessage>
MemoryStore::LoadChatHistory(std::string_view chatId,
                             std::size_t maxMessages) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  std::vector<PersistedChatMessage> out;
  if (m_sqliteDb != nullptr) {
    sqlite3 *db = static_cast<sqlite3 *>(m_sqliteDb);
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db,
                           "SELECT chat_id, role, model, content, created_at "
                           "FROM conversations "
                           "WHERE chat_id=?1 ORDER BY seq ASC LIMIT ?2;",
                           -1, &stmt, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(stmt, 1, chatId.data(), static_cast<int>(chatId.size()),
                        SQLITE_TRANSIENT);
      sqlite3_bind_int(stmt, 2, static_cast<int>(maxMessages));
      while (sqlite3_step(stmt) == SQLITE_ROW) {
        out.push_back(PersistedChatMessage{
            SqliteColStr(stmt, 0),
            SqliteColStr(stmt, 1),
            SqliteColStr(stmt, 2),
            SqliteColStr(stmt, 3),
            SqliteColStr(stmt, 4),
        });
      }
      sqlite3_finalize(stmt);
    }
    return out;
  }

  for (const auto &m : m_chatMessages) {
    if (m.chatId == chatId && out.size() < maxMessages)
      out.push_back(m);
  }
  return out;
}

void MemoryStore::RecordDiagnostic(std::string_view level,
                                   std::string_view component,
                                   std::string_view message) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (m_diagnostics.size() >= kMaxDiagnostics) {
    m_diagnostics.erase(m_diagnostics.begin());
  }
  m_diagnostics.push_back(DiagnosticEntry{
      .timestampUtc = CurrentUtcIso8601(),
      .level = std::string(level),
      .component = std::string(component),
      .message = ScrubSensitiveText(message),
  });
}

std::string MemoryStore::ExportScrubbedDiagnosticsJson(
    const RuntimeSystemInfo &hostInfo) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  JsonArray events;
  for (const auto &e : m_diagnostics) {
    JsonObject o;
    o.Insert(L"timestampUtc",
             JsonValue::CreateStringValue(winrt::to_hstring(e.timestampUtc)));
    o.Insert(L"level",
             JsonValue::CreateStringValue(winrt::to_hstring(e.level)));
    o.Insert(L"component",
             JsonValue::CreateStringValue(winrt::to_hstring(e.component)));
    o.Insert(L"message", JsonValue::CreateStringValue(
                             winrt::to_hstring(ScrubSensitiveText(e.message))));
    events.Append(o);
  }
  JsonObject root;
  root.Insert(L"exportedAtUtc", JsonValue::CreateStringValue(
                                    winrt::to_hstring(CurrentUtcIso8601())));
  root.Insert(L"scrubbed", JsonValue::CreateBooleanValue(true));
  root.Insert(L"appVersion", JsonValue::CreateStringValue(
                                 winrt::to_hstring(hostInfo.appVersion)));
  root.Insert(L"osBuild", JsonValue::CreateStringValue(
                              winrt::to_hstring(hostInfo.osBuild)));
  root.Insert(L"arch",
              JsonValue::CreateStringValue(winrt::to_hstring(hostInfo.arch)));
  root.Insert(L"memoryCount", JsonValue::CreateNumberValue(
                                  static_cast<double>(m_items.size())));
  root.Insert(L"recoveredFromCorruption",
              JsonValue::CreateBooleanValue(m_recoveredFromCorruption));
  root.Insert(L"events", events);
  return winrt::to_string(root.Stringify());
}

} // namespace klyro::core
