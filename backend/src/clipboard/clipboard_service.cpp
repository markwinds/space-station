#include "clipboard/clipboard_service.hpp"

#include <openssl/rand.h>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace spacestation::clipboard
{
namespace
{
constexpr std::size_t kMaxTextBytes = 2ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaxFileBytes = 64ULL * 1024ULL * 1024ULL;
constexpr int kMaxUnpinnedItems = 200;
constexpr int kDefaultTtlSeconds = 86400; // 24 hours
constexpr int kMaxTtlSeconds = 30 * 86400;

struct StmtGuard
{
    sqlite3_stmt* stmt{nullptr};
    ~StmtGuard()
    {
        if (stmt) sqlite3_finalize(stmt);
    }
};

std::int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string GenerateId()
{
    std::array<unsigned char, 12> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("生成剪切板条目 ID 失败。");
    }
    constexpr char hex[] = "0123456789abcdef";
    std::string out = "cb-";
    out.reserve(3 + bytes.size() * 2);
    for (unsigned char b : bytes)
    {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 0x0F]);
    }
    return out;
}

std::string Trim(std::string_view input)
{
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = input.find_last_not_of(" \t\r\n");
    return std::string(input.substr(first, last - first + 1));
}

std::string ToLowerAscii(std::string_view input)
{
    std::string out(input);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string SanitizeFilename(std::string name)
{
    // Keep basename only and strip control characters / path separators
    const auto slash = name.find_last_of("/\\");
    if (slash != std::string::npos)
    {
        name = name.substr(slash + 1);
    }
    std::string clean;
    clean.reserve(std::min<std::size_t>(name.size(), 180));
    for (unsigned char ch : name)
    {
        if (clean.size() >= 180) break;
        if (ch < 32 || ch == 127) continue;
        clean.push_back(static_cast<char>(ch));
    }
    clean = Trim(clean);
    return clean.empty() ? "clipboard-file.bin" : clean;
}

std::string SanitizeDeviceLabel(std::string label)
{
    label = Trim(label);
    if (label.size() > 64) label.resize(64);
    return label;
}

bool IsImageMime(const std::string& mime, const std::string& filename)
{
    const auto lower_mime = ToLowerAscii(mime);
    if (lower_mime.starts_with("image/") && lower_mime != "image/svg+xml")
    {
        return true;
    }
    const auto ext = ToLowerAscii(std::filesystem::path(filename).extension().string());
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".gif" || ext == ".webp" || ext == ".bmp" ||
           ext == ".avif";
}

std::string InferMimeType(const std::string& mime, const std::string& filename)
{
    const auto trimmed = Trim(mime);
    if (!trimmed.empty() && trimmed != "application/octet-stream")
    {
        return trimmed;
    }
    const auto ext = ToLowerAscii(std::filesystem::path(filename).extension().string());
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif") return "image/gif";
    if (ext == ".webp") return "image/webp";
    if (ext == ".bmp") return "image/bmp";
    if (ext == ".pdf") return "application/pdf";
    if (ext == ".txt" || ext == ".log" || ext == ".md") return "text/plain; charset=utf-8";
    if (ext == ".json") return "application/json";
    if (ext == ".zip") return "application/zip";
    return "application/octet-stream";
}

void ExecSql(sqlite3* db, const char* sql)
{
    char* errmsg = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &errmsg) != SQLITE_OK)
    {
        std::string msg = errmsg ? errmsg : "unknown sqlite error";
        sqlite3_free(errmsg);
        throw std::runtime_error("剪切板数据库执行失败: " + msg);
    }
}

StmtGuard Prepare(sqlite3* db, const char* sql)
{
    StmtGuard guard;
    if (sqlite3_prepare_v2(db, sql, -1, &guard.stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(std::string("剪切板数据库语句准备失败: ") + sqlite3_errmsg(db));
    }
    return guard;
}

std::string ColText(sqlite3_stmt* stmt, int col)
{
    const auto* ptr = reinterpret_cast<const char*>(sqlite3_column_text(stmt, col));
    return ptr ? std::string(ptr) : std::string{};
}

nlohmann::json RowToJson(sqlite3_stmt* stmt, bool reveal_burn_content = false)
{
    const auto id = ColText(stmt, 0);
    const auto kind = ColText(stmt, 1);
    const auto content = ColText(stmt, 2);
    const auto filename = ColText(stmt, 3);
    const auto mime_type = ColText(stmt, 4);
    const auto size_bytes = static_cast<std::int64_t>(sqlite3_column_int64(stmt, 5));
    const auto device_label = ColText(stmt, 7);
    const bool pinned = sqlite3_column_int(stmt, 8) != 0;
    const bool burn = sqlite3_column_int(stmt, 9) != 0;
    const auto created_at_ms = static_cast<std::int64_t>(sqlite3_column_int64(stmt, 10));
    const auto expires_at_ms = static_cast<std::int64_t>(sqlite3_column_int64(stmt, 11));

    const bool masked = burn && !reveal_burn_content;
    return {
        {"id", id},
        {"kind", kind},
        {"content", (kind == "text" && !masked) ? content : std::string{}},
        {"filename", filename},
        {"mimeType", mime_type},
        {"sizeBytes", size_bytes},
        {"deviceLabel", device_label},
        {"pinned", pinned},
        {"burnAfterRead", burn},
        {"masked", masked},
        {"createdAtMs", created_at_ms},
        {"expiresAtMs", expires_at_ms},
    };
}

int ClampTtlSeconds(int ttl_seconds)
{
    if (ttl_seconds <= 0) return 0; // never expire
    return std::clamp(ttl_seconds, 60, kMaxTtlSeconds);
}
} // namespace

ClipboardService::ClipboardService(std::filesystem::path storage_dir, bool start_worker)
    : storage_dir_(std::move(storage_dir)),
      db_path_(storage_dir_ / "clipboard.db"),
      blobs_dir_(storage_dir_ / "blobs")
{
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();
        PurgeExpiredUnlocked();
    }
    if (start_worker)
    {
        sweeper_thread_ = std::jthread([this](std::stop_token token) { RunSweeperLoop(token); });
    }
}

ClipboardService::~ClipboardService()
{
    Stop();
    std::lock_guard lock(mutex_);
    CloseDatabaseUnlocked();
}

void ClipboardService::SetEventCallback(EventCallback callback)
{
    std::lock_guard lock(callback_mutex_);
    event_callback_ = std::move(callback);
}

void ClipboardService::Stop()
{
    if (sweeper_thread_.joinable())
    {
        sweeper_thread_.request_stop();
        sweeper_cv_.notify_all();
        sweeper_thread_.join();
    }
}

void ClipboardService::EnsureDatabaseUnlocked()
{
    if (db_) return;
    std::filesystem::create_directories(storage_dir_);
    std::filesystem::create_directories(blobs_dir_);
    if (sqlite3_open(db_path_.string().c_str(), &db_) != SQLITE_OK)
    {
        std::string msg = db_ ? sqlite3_errmsg(db_) : "unknown sqlite error";
        if (db_) sqlite3_close(db_);
        db_ = nullptr;
        throw std::runtime_error("打开剪切板数据库失败: " + msg);
    }
    ExecSql(db_, "PRAGMA journal_mode=WAL;");
    ExecSql(db_, "PRAGMA synchronous=NORMAL;");
    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS clipboard_items ("
            "id TEXT PRIMARY KEY,"
            "kind TEXT NOT NULL,"
            "content TEXT NOT NULL DEFAULT '',"
            "filename TEXT NOT NULL DEFAULT '',"
            "mime_type TEXT NOT NULL DEFAULT '',"
            "size_bytes INTEGER NOT NULL DEFAULT 0,"
            "blob_name TEXT NOT NULL DEFAULT '',"
            "device_label TEXT NOT NULL DEFAULT '',"
            "pinned INTEGER NOT NULL DEFAULT 0,"
            "burn_after_read INTEGER NOT NULL DEFAULT 0,"
            "created_at_ms INTEGER NOT NULL,"
            "expires_at_ms INTEGER NOT NULL DEFAULT 0"
            ");");
    ExecSql(db_, "CREATE INDEX IF NOT EXISTS idx_clipboard_order ON clipboard_items(pinned DESC, created_at_ms DESC);");
}

void ClipboardService::CloseDatabaseUnlocked()
{
    if (db_)
    {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

void ClipboardService::RemoveBlobFile(const std::string& blob_name) const
{
    if (blob_name.empty()) return;
    std::error_code ec;
    std::filesystem::remove(blobs_dir_ / blob_name, ec);
}

void ClipboardService::EmitEvent(const nlohmann::json& event) const
{
    EventCallback cb;
    {
        std::lock_guard lock(callback_mutex_);
        cb = event_callback_;
    }
    if (cb)
    {
        try
        {
            cb(event);
        }
        catch (...)
        {
        }
    }
}

int ClipboardService::PurgeExpiredUnlocked(std::vector<std::string>* out_removed_ids)
{
    EnsureDatabaseUnlocked();
    const auto now = NowMs();

    std::vector<std::pair<std::string, std::string>> expired;
    {
        const auto stmt = Prepare(
            db_,
            "SELECT id, blob_name FROM clipboard_items "
            "WHERE pinned = 0 AND expires_at_ms > 0 AND expires_at_ms <= ?");
        sqlite3_bind_int64(stmt.stmt, 1, now);
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            expired.emplace_back(ColText(stmt.stmt, 0), ColText(stmt.stmt, 1));
        }
    }
    if (expired.empty()) return 0;

    const auto del = Prepare(db_, "DELETE FROM clipboard_items WHERE id = ?");
    for (const auto& [id, blob] : expired)
    {
        sqlite3_reset(del.stmt);
        sqlite3_bind_text(del.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del.stmt);
        RemoveBlobFile(blob);
        if (out_removed_ids) out_removed_ids->push_back(id);
    }
    return static_cast<int>(expired.size());
}

void ClipboardService::PruneOverflowUnlocked(std::vector<std::string>* out_removed_ids)
{
    std::vector<std::pair<std::string, std::string>> overflow;
    {
        const auto stmt = Prepare(
            db_,
            "SELECT id, blob_name FROM clipboard_items "
            "WHERE pinned = 0 ORDER BY created_at_ms DESC LIMIT -1 OFFSET ?");
        sqlite3_bind_int(stmt.stmt, 1, kMaxUnpinnedItems);
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            overflow.emplace_back(ColText(stmt.stmt, 0), ColText(stmt.stmt, 1));
        }
    }
    if (overflow.empty()) return;

    const auto del = Prepare(db_, "DELETE FROM clipboard_items WHERE id = ?");
    for (const auto& [id, blob] : overflow)
    {
        sqlite3_reset(del.stmt);
        sqlite3_bind_text(del.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del.stmt);
        RemoveBlobFile(blob);
        if (out_removed_ids) out_removed_ids->push_back(id);
    }
}

nlohmann::json ClipboardService::ListItems(const std::string& kind_filter, const std::string& query)
{
    std::vector<std::string> expired_ids;
    nlohmann::json items = nlohmann::json::array();
    std::int64_t total_bytes = 0;

    {
        std::lock_guard lock(mutex_);
        PurgeExpiredUnlocked(&expired_ids);

        const auto stmt = Prepare(
            db_,
            "SELECT id, kind, content, filename, mime_type, size_bytes, blob_name, device_label, "
            "pinned, burn_after_read, created_at_ms, expires_at_ms "
            "FROM clipboard_items ORDER BY pinned DESC, created_at_ms DESC");

        const auto lower_q = ToLowerAscii(Trim(query));
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            auto item = RowToJson(stmt.stmt, false);
            total_bytes += item.value("sizeBytes", std::int64_t{0});

            if (!kind_filter.empty() && kind_filter != "all")
            {
                if (kind_filter == "pinned")
                {
                    if (!item.value("pinned", false)) continue;
                }
                else if (item.value("kind", "") != kind_filter)
                {
                    continue;
                }
            }
            if (!lower_q.empty())
            {
                const auto haystack = ToLowerAscii(
                    item.value("content", "") + " " + item.value("filename", "") + " " +
                    item.value("deviceLabel", ""));
                if (haystack.find(lower_q) == std::string::npos) continue;
            }
            items.push_back(std::move(item));
        }
    }

    for (const auto& id : expired_ids)
    {
        EmitEvent({{"type", "deleted"}, {"id", id}, {"reason", "expired"}});
    }

    return {
        {"ok", true},
        {"items", std::move(items)},
        {"totalBytes", total_bytes},
        {"serverTimeMs", NowMs()},
    };
}

nlohmann::json ClipboardService::CreateTextItem(const nlohmann::json& payload)
{
    if (!payload.is_object())
    {
        throw std::invalid_argument("请求参数必须是 JSON 对象。");
    }
    const auto content = payload.value("content", std::string{});
    if (Trim(content).empty())
    {
        throw std::invalid_argument("剪切板内容不能为空。");
    }
    if (content.size() > kMaxTextBytes)
    {
        throw std::invalid_argument("文本长度不能超过 2 MB。");
    }

    const auto device_label = SanitizeDeviceLabel(payload.value("deviceLabel", std::string{}));
    const bool pinned = payload.value("pinned", false);
    const bool burn = !pinned && payload.value("burnAfterRead", false);
    const int ttl_sec = payload.contains("ttlSeconds") && payload["ttlSeconds"].is_number_integer()
                            ? ClampTtlSeconds(payload["ttlSeconds"].get<int>())
                            : kDefaultTtlSeconds;

    const auto id = GenerateId();
    const auto now = NowMs();
    const std::int64_t expires_at = (ttl_sec > 0 && !pinned) ? (now + static_cast<std::int64_t>(ttl_sec) * 1000LL) : 0;

    nlohmann::json created;
    std::vector<std::string> pruned_ids;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto stmt = Prepare(
            db_,
            "INSERT INTO clipboard_items "
            "(id, kind, content, filename, mime_type, size_bytes, blob_name, device_label, pinned, burn_after_read, created_at_ms, expires_at_ms) "
            "VALUES (?, 'text', ?, '', 'text/plain; charset=utf-8', ?, '', ?, ?, ?, ?, ?)");
        sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, content.c_str(), static_cast<int>(content.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt.stmt, 3, static_cast<sqlite3_int64>(content.size()));
        sqlite3_bind_text(stmt.stmt, 4, device_label.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 5, pinned ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 6, burn ? 1 : 0);
        sqlite3_bind_int64(stmt.stmt, 7, now);
        sqlite3_bind_int64(stmt.stmt, 8, expires_at);

        if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
        {
            throw std::runtime_error(std::string("保存剪切板文本失败: ") + sqlite3_errmsg(db_));
        }

        PruneOverflowUnlocked(&pruned_ids);

        created = {
            {"id", id},
            {"kind", "text"},
            {"content", burn ? std::string{} : content},
            {"filename", ""},
            {"mimeType", "text/plain; charset=utf-8"},
            {"sizeBytes", static_cast<std::int64_t>(content.size())},
            {"deviceLabel", device_label},
            {"pinned", pinned},
            {"burnAfterRead", burn},
            {"masked", burn},
            {"createdAtMs", now},
            {"expiresAtMs", expires_at},
        };
    }

    EmitEvent({{"type", "created"}, {"item", created}});
    for (const auto& removed_id : pruned_ids)
    {
        EmitEvent({{"type", "deleted"}, {"id", removed_id}, {"reason", "pruned"}});
    }
    return {{"ok", true}, {"item", std::move(created)}};
}

nlohmann::json ClipboardService::CreateFileItem(const std::string& filename,
                                                const std::string& mime_type,
                                                const std::string& data,
                                                const std::string& device_label,
                                                int ttl_seconds,
                                                bool burn_after_read,
                                                bool pinned)
{
    if (data.empty())
    {
        throw std::invalid_argument("上传的文件内容为空。");
    }
    if (data.size() > kMaxFileBytes)
    {
        throw std::invalid_argument("单个文件不能超过 64 MB。");
    }

    const auto clean_name = SanitizeFilename(filename);
    const auto resolved_mime = InferMimeType(mime_type, clean_name);
    const std::string kind = IsImageMime(resolved_mime, clean_name) ? "image" : "file";
    const auto clean_device = SanitizeDeviceLabel(device_label);
    const bool burn = !pinned && burn_after_read;
    const int ttl_sec = ClampTtlSeconds(ttl_seconds);

    const auto id = GenerateId();
    const auto blob_name = id + ".bin";
    const auto now = NowMs();
    const std::int64_t expires_at = (ttl_sec > 0 && !pinned) ? (now + static_cast<std::int64_t>(ttl_sec) * 1000LL) : 0;

    nlohmann::json created;
    std::vector<std::string> pruned_ids;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto blob_path = blobs_dir_ / blob_name;
        {
            std::ofstream out(blob_path, std::ios::binary | std::ios::trunc);
            if (!out)
            {
                throw std::runtime_error("写入剪切板文件失败。");
            }
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            out.flush();
            if (!out)
            {
                RemoveBlobFile(blob_name);
                throw std::runtime_error("保存剪切板文件数据失败。");
            }
        }

        const auto stmt = Prepare(
            db_,
            "INSERT INTO clipboard_items "
            "(id, kind, content, filename, mime_type, size_bytes, blob_name, device_label, pinned, burn_after_read, created_at_ms, expires_at_ms) "
            "VALUES (?, ?, '', ?, ?, ?, ?, ?, ?, ?, ?, ?)");
        sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, kind.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, clean_name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 4, resolved_mime.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(data.size()));
        sqlite3_bind_text(stmt.stmt, 6, blob_name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 7, clean_device.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 8, pinned ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 9, burn ? 1 : 0);
        sqlite3_bind_int64(stmt.stmt, 10, now);
        sqlite3_bind_int64(stmt.stmt, 11, expires_at);

        if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
        {
            RemoveBlobFile(blob_name);
            throw std::runtime_error(std::string("保存剪切板文件记录失败: ") + sqlite3_errmsg(db_));
        }

        PruneOverflowUnlocked(&pruned_ids);

        created = {
            {"id", id},
            {"kind", kind},
            {"content", ""},
            {"filename", clean_name},
            {"mimeType", resolved_mime},
            {"sizeBytes", static_cast<std::int64_t>(data.size())},
            {"deviceLabel", clean_device},
            {"pinned", pinned},
            {"burnAfterRead", burn},
            {"masked", burn},
            {"createdAtMs", now},
            {"expiresAtMs", expires_at},
        };
    }

    EmitEvent({{"type", "created"}, {"item", created}});
    for (const auto& removed_id : pruned_ids)
    {
        EmitEvent({{"type", "deleted"}, {"id", removed_id}, {"reason", "pruned"}});
    }
    return {{"ok", true}, {"item", std::move(created)}};
}

std::optional<nlohmann::json> ClipboardService::UpdateItem(const std::string& id, const nlohmann::json& patch)
{
    if (id.empty() || !patch.is_object()) return std::nullopt;
    nlohmann::json updated;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto sel = Prepare(
            db_,
            "SELECT id, kind, content, filename, mime_type, size_bytes, blob_name, device_label, "
            "pinned, burn_after_read, created_at_ms, expires_at_ms FROM clipboard_items WHERE id = ?");
        sqlite3_bind_text(sel.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(sel.stmt) != SQLITE_ROW) return std::nullopt;

        const bool cur_pinned = sqlite3_column_int(sel.stmt, 8) != 0;
        const bool cur_burn = sqlite3_column_int(sel.stmt, 9) != 0;
        const auto cur_expires = static_cast<std::int64_t>(sqlite3_column_int64(sel.stmt, 11));

        const bool next_pinned = patch.contains("pinned") && patch["pinned"].is_boolean()
                                     ? patch["pinned"].get<bool>()
                                     : cur_pinned;
        const bool next_burn = next_pinned ? false : cur_burn;
        std::int64_t next_expires = cur_expires;
        if (next_pinned)
        {
            next_expires = 0;
        }
        else if (cur_pinned && !next_pinned && cur_expires == 0)
        {
            next_expires = NowMs() + static_cast<std::int64_t>(kDefaultTtlSeconds) * 1000LL;
        }

        const auto upd = Prepare(
            db_, "UPDATE clipboard_items SET pinned = ?, burn_after_read = ?, expires_at_ms = ? WHERE id = ?");
        sqlite3_bind_int(upd.stmt, 1, next_pinned ? 1 : 0);
        sqlite3_bind_int(upd.stmt, 2, next_burn ? 1 : 0);
        sqlite3_bind_int64(upd.stmt, 3, next_expires);
        sqlite3_bind_text(upd.stmt, 4, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(upd.stmt);

        const auto sel2 = Prepare(
            db_,
            "SELECT id, kind, content, filename, mime_type, size_bytes, blob_name, device_label, "
            "pinned, burn_after_read, created_at_ms, expires_at_ms FROM clipboard_items WHERE id = ?");
        sqlite3_bind_text(sel2.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(sel2.stmt) != SQLITE_ROW) return std::nullopt;
        updated = RowToJson(sel2.stmt, false);
    }

    EmitEvent({{"type", "updated"}, {"item", updated}});
    return updated;
}

std::optional<nlohmann::json> ClipboardService::ConsumeTextItem(const std::string& id)
{
    if (id.empty()) return std::nullopt;
    nlohmann::json item;
    bool burned = false;
    {
        std::lock_guard lock(mutex_);
        PurgeExpiredUnlocked();

        const auto sel = Prepare(
            db_,
            "SELECT id, kind, content, filename, mime_type, size_bytes, blob_name, device_label, "
            "pinned, burn_after_read, created_at_ms, expires_at_ms FROM clipboard_items WHERE id = ?");
        sqlite3_bind_text(sel.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(sel.stmt) != SQLITE_ROW) return std::nullopt;

        item = RowToJson(sel.stmt, true);
        burned = sqlite3_column_int(sel.stmt, 9) != 0;
        const auto blob_name = ColText(sel.stmt, 6);

        if (burned)
        {
            const auto del = Prepare(db_, "DELETE FROM clipboard_items WHERE id = ?");
            sqlite3_bind_text(del.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(del.stmt);
            RemoveBlobFile(blob_name);
        }
    }

    if (burned)
    {
        EmitEvent({{"type", "deleted"}, {"id", id}, {"reason", "burned"}});
    }
    return nlohmann::json{{"ok", true}, {"item", std::move(item)}, {"burned", burned}};
}

std::optional<BlobDownload> ClipboardService::ReadItemBlob(const std::string& id, bool consume_if_burn)
{
    if (id.empty()) return std::nullopt;
    BlobDownload result;
    {
        std::lock_guard lock(mutex_);
        PurgeExpiredUnlocked();

        const auto sel = Prepare(
            db_,
            "SELECT id, filename, mime_type, blob_name, burn_after_read FROM clipboard_items WHERE id = ?");
        sqlite3_bind_text(sel.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(sel.stmt) != SQLITE_ROW) return std::nullopt;

        const auto blob_name = ColText(sel.stmt, 3);
        const bool is_burn = sqlite3_column_int(sel.stmt, 4) != 0;
        if (blob_name.empty()) return std::nullopt;
        if (is_burn && !consume_if_burn)
        {
            return std::nullopt;
        }

        const auto path = blobs_dir_ / blob_name;
        std::ifstream input(path, std::ios::binary);
        if (!input) return std::nullopt;

        result.id = ColText(sel.stmt, 0);
        result.filename = ColText(sel.stmt, 1);
        result.mime_type = ColText(sel.stmt, 2);
        result.data.assign((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        result.burned = is_burn;
        input.close();

        if (is_burn)
        {
            const auto del = Prepare(db_, "DELETE FROM clipboard_items WHERE id = ?");
            sqlite3_bind_text(del.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(del.stmt);
            RemoveBlobFile(blob_name);
        }
    }

    if (result.burned)
    {
        EmitEvent({{"type", "deleted"}, {"id", id}, {"reason", "burned"}});
    }
    return result;
}

bool ClipboardService::DeleteItem(const std::string& id)
{
    if (id.empty()) return false;
    bool deleted = false;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        std::string blob_name;
        {
            const auto sel = Prepare(db_, "SELECT blob_name FROM clipboard_items WHERE id = ?");
            sqlite3_bind_text(sel.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(sel.stmt) != SQLITE_ROW) return false;
            blob_name = ColText(sel.stmt, 0);
        }
        const auto del = Prepare(db_, "DELETE FROM clipboard_items WHERE id = ?");
        sqlite3_bind_text(del.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del.stmt);
        deleted = sqlite3_changes(db_) > 0;
        if (deleted)
        {
            RemoveBlobFile(blob_name);
        }
    }

    if (deleted)
    {
        EmitEvent({{"type", "deleted"}, {"id", id}, {"reason", "manual"}});
    }
    return deleted;
}

int ClipboardService::ClearItems(bool keep_pinned)
{
    int removed = 0;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const char* sel_sql = keep_pinned
                                  ? "SELECT blob_name FROM clipboard_items WHERE pinned = 0"
                                  : "SELECT blob_name FROM clipboard_items";
        std::vector<std::string> blobs;
        {
            const auto sel = Prepare(db_, sel_sql);
            while (sqlite3_step(sel.stmt) == SQLITE_ROW)
            {
                const auto b = ColText(sel.stmt, 0);
                if (!b.empty()) blobs.push_back(b);
            }
        }
        ExecSql(db_, keep_pinned ? "DELETE FROM clipboard_items WHERE pinned = 0;" : "DELETE FROM clipboard_items;");
        removed = sqlite3_changes(db_);
        for (const auto& b : blobs)
        {
            RemoveBlobFile(b);
        }
    }

    if (removed > 0)
    {
        EmitEvent({{"type", "cleared"}, {"keepPinned", keep_pinned}, {"removed", removed}});
    }
    return removed;
}

int ClipboardService::PurgeExpired()
{
    std::vector<std::string> expired_ids;
    int removed = 0;
    {
        std::lock_guard lock(mutex_);
        removed = PurgeExpiredUnlocked(&expired_ids);
    }
    for (const auto& id : expired_ids)
    {
        EmitEvent({{"type", "deleted"}, {"id", id}, {"reason", "expired"}});
    }
    return removed;
}

void ClipboardService::RunSweeperLoop(std::stop_token token)
{
    std::unique_lock lock(mutex_);
    while (!token.stop_requested())
    {
        sweeper_cv_.wait_for(lock, token, std::chrono::seconds(30), [&] { return token.stop_requested(); });
        if (token.stop_requested()) break;
        std::vector<std::string> expired_ids;
        try
        {
            PurgeExpiredUnlocked(&expired_ids);
        }
        catch (...)
        {
        }
        lock.unlock();
        for (const auto& id : expired_ids)
        {
            EmitEvent({{"type", "deleted"}, {"id", id}, {"reason", "expired"}});
        }
        lock.lock();
    }
}
} // namespace spacestation::clipboard
