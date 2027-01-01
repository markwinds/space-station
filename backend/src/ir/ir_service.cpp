#include "ir/ir_service.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>

namespace spacestation::ir
{
namespace
{
std::string FormatUtcNow()
{
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm{};
#if defined(_WIN32)
    gmtime_s(&utc_tm, &time);
#else
    gmtime_r(&time, &utc_tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&utc_tm, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

std::string GenerateId(const std::string& prefix)
{
    static thread_local std::mt19937_64 rng(std::random_device{}());
    std::uniform_int_distribution<std::uint64_t> dist;
    std::ostringstream oss;
    oss << prefix << "_" << std::hex << std::setw(12) << std::setfill('0') << (dist(rng) & 0xFFFFFFFFFFFFULL);
    return oss.str();
}

std::string Trim(std::string value)
{
    const auto not_space = [](unsigned char ch) { return !std::isspace(ch); };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
    return value;
}

std::string SafeColumnText(sqlite3_stmt* stmt, int col)
{
    const auto* ptr = sqlite3_column_text(stmt, col);
    return ptr ? reinterpret_cast<const char*>(ptr) : std::string{};
}

nlohmann::json ParseJsonOrDefault(const std::string& text, nlohmann::json fallback)
{
    if (text.empty()) return fallback;
    try
    {
        return nlohmann::json::parse(text);
    }
    catch (...)
    {
        return fallback;
    }
}

nlohmann::json NormalizeAcState(const nlohmann::json& input)
{
    nlohmann::json state = {
        {"power", false},
        {"mode", "cool"},
        {"temp", 26},
        {"fan", "auto"},
        {"swingV", true},
        {"swingH", false},
        {"turbo", false},
        {"light", true},
        {"sleep", false},
        {"quiet", false},
        {"model", "yap0f"},
    };
    if (!input.is_object()) return state;

    if (input.contains("power") && input["power"].is_boolean()) state["power"] = input["power"].get<bool>();
    if (input.contains("mode") && input["mode"].is_string())
    {
        const auto m = input["mode"].get<std::string>();
        if (m == "auto" || m == "cool" || m == "dry" || m == "fan" || m == "heat")
        {
            state["mode"] = m;
        }
    }
    if (input.contains("temp") && input["temp"].is_number_integer())
    {
        state["temp"] = std::clamp(input["temp"].get<int>(), 16, 30);
    }
    if (input.contains("fan") && input["fan"].is_string())
    {
        const auto f = input["fan"].get<std::string>();
        if (f == "auto" || f == "low" || f == "mid" || f == "high" ||
            f == "1" || f == "2" || f == "3" || f == "4" || f == "5")
        {
            state["fan"] = f;
        }
    }
    for (const char* key : {"swingV", "swingH", "turbo", "light", "sleep", "quiet"})
    {
        if (input.contains(key) && input[key].is_boolean())
        {
            state[key] = input[key].get<bool>();
        }
    }
    if (input.contains("model") && input["model"].is_string())
    {
        const auto model = Trim(input["model"].get<std::string>());
        if (!model.empty()) state["model"] = model;
    }
    return state;
}

nlohmann::json NormalizeButton(const nlohmann::json& input)
{
    if (!input.is_object())
    {
        throw std::invalid_argument("按键数据必须是 JSON 对象");
    }
    const auto label = Trim(input.value("label", std::string{}));
    if (label.empty())
    {
        throw std::invalid_argument("按键名称不能为空");
    }
    const auto type = Trim(input.value("type", std::string{"key"}));
    if (type != "key" && type != "raw")
    {
        throw std::invalid_argument("按键类型仅支持 key 或 raw");
    }

    nlohmann::json btn = {
        {"id", Trim(input.value("id", std::string{}))},
        {"label", label},
        {"type", type},
        {"protocol", Trim(input.value("protocol", std::string{type == "raw" ? "raw" : "nec"}))},
    };
    if (btn["id"].get<std::string>().empty())
    {
        btn["id"] = GenerateId("btn");
    }
    if (type == "key")
    {
        const auto code = Trim(input.value("code", std::string{}));
        if (code.empty())
        {
            throw std::invalid_argument("标准协议按键缺少 code");
        }
        btn["code"] = code;
        btn["bits"] = std::clamp(input.value("bits", 32), 1, 256);
    }
    else
    {
        if (!input.contains("timings") || !input["timings"].is_array() || input["timings"].empty())
        {
            throw std::invalid_argument("原始脉冲按键缺少 timings 数组");
        }
        nlohmann::json timings = nlohmann::json::array();
        for (const auto& item : input["timings"])
        {
            if (item.is_number_integer())
            {
                const int val = item.get<int>();
                if (val > 0 && val <= 65535) timings.push_back(val);
            }
        }
        if (timings.empty())
        {
            throw std::invalid_argument("timings 数组没有有效的微秒值");
        }
        btn["freqKhz"] = std::clamp(input.value("freqKhz", 38), 20, 60);
        btn["timings"] = std::move(timings);
    }
    return btn;
}

void ExecSql(sqlite3* db, const char* sql)
{
    char* err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK)
    {
        std::string msg = err ? err : sqlite3_errmsg(db);
        sqlite3_free(err);
        throw std::runtime_error("SQLite error: " + msg);
    }
}
} // namespace

IrService::IrService(std::filesystem::path db_path) : db_path_(std::move(db_path))
{
    std::lock_guard lock(mutex_);
    OpenAndMigrateLocked();
    SeedDefaultRemoteLocked();
}

IrService::~IrService()
{
    std::lock_guard lock(mutex_);
    if (db_)
    {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

void IrService::SetEventCallback(EventCallback callback)
{
    std::lock_guard lock(mutex_);
    event_callback_ = std::move(callback);
}

void IrService::EmitEvent(const nlohmann::json& event) const
{
    EventCallback cb;
    {
        std::lock_guard lock(mutex_);
        cb = event_callback_;
    }
    if (cb)
    {
        cb(event);
    }
}

void IrService::OpenAndMigrateLocked()
{
    std::error_code ec;
    if (db_path_.has_parent_path())
    {
        std::filesystem::create_directories(db_path_.parent_path(), ec);
    }
    if (sqlite3_open(db_path_.string().c_str(), &db_) != SQLITE_OK)
    {
        const std::string err = db_ ? sqlite3_errmsg(db_) : "unknown";
        if (db_)
        {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        throw std::runtime_error("Failed to open IR SQLite DB: " + err);
    }
    sqlite3_busy_timeout(db_, 5000);
    ExecSql(db_, "PRAGMA journal_mode=WAL;");
    ExecSql(db_, R"SQL(
        CREATE TABLE IF NOT EXISTS ir_remotes (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            kind TEXT NOT NULL,
            protocol TEXT NOT NULL,
            device_id TEXT NOT NULL DEFAULT '',
            state_json TEXT NOT NULL DEFAULT '{}',
            buttons_json TEXT NOT NULL DEFAULT '[]',
            sort_order INTEGER NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS ir_logs (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id TEXT NOT NULL,
            direction TEXT NOT NULL,
            summary TEXT NOT NULL,
            payload_json TEXT NOT NULL,
            created_at TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS ir_devices (
            mac TEXT PRIMARY KEY,
            alias TEXT NOT NULL DEFAULT '',
            last_ip TEXT NOT NULL DEFAULT '',
            firmware TEXT NOT NULL DEFAULT '',
            last_seen_at TEXT NOT NULL DEFAULT '',
            updated_at TEXT NOT NULL DEFAULT '',
            sort_order INTEGER NOT NULL DEFAULT 0
        );
    )SQL");
    // Safe migration for existing DBs created before sort_order existed
    sqlite3_exec(db_, "ALTER TABLE ir_devices ADD COLUMN sort_order INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
}

void IrService::SeedDefaultRemoteLocked()
{
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM ir_remotes;", -1, &stmt, nullptr) != SQLITE_OK)
    {
        return;
    }
    int count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW)
    {
        count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    if (count > 0) return;

    const auto now = FormatUtcNow();
    const auto state_str = NormalizeAcState(nlohmann::json::object()).dump();
    const char* sql = R"SQL(
        INSERT INTO ir_remotes (id, name, kind, protocol, device_id, state_json, buttons_json, sort_order, created_at, updated_at)
        VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, 0, ?8, ?9);
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_text(stmt, 1, "rem_gree_default", -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 2, "格力空调", -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 3, "ac", -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 4, "gree", -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 5, "", -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 6, state_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, "[]", -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 8, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 9, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

nlohmann::json IrService::RowToRemoteJson(sqlite3_stmt* stmt) const
{
    const auto kind = SafeColumnText(stmt, 2);
    auto state = ParseJsonOrDefault(SafeColumnText(stmt, 5), nlohmann::json::object());
    if (kind == "ac")
    {
        state = NormalizeAcState(state);
    }
    auto buttons = ParseJsonOrDefault(SafeColumnText(stmt, 6), nlohmann::json::array());
    if (!buttons.is_array()) buttons = nlohmann::json::array();

    return {
        {"id", SafeColumnText(stmt, 0)},
        {"name", SafeColumnText(stmt, 1)},
        {"kind", kind},
        {"protocol", SafeColumnText(stmt, 3)},
        {"deviceId", SafeColumnText(stmt, 4)},
        {"state", std::move(state)},
        {"buttons", std::move(buttons)},
        {"sortOrder", sqlite3_column_int(stmt, 7)},
        {"createdAt", SafeColumnText(stmt, 8)},
        {"updatedAt", SafeColumnText(stmt, 9)},
    };
}

nlohmann::json IrService::ListRemotes() const
{
    std::lock_guard lock(mutex_);
    nlohmann::json items = nlohmann::json::array();
    const char* sql =
        "SELECT id, name, kind, protocol, device_id, state_json, buttons_json, sort_order, created_at, updated_at "
        "FROM ir_remotes ORDER BY sort_order ASC, created_at ASC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        items.push_back(RowToRemoteJson(stmt));
    }
    sqlite3_finalize(stmt);
    return items;
}

nlohmann::json IrService::GetRemote(const std::string& id) const
{
    std::lock_guard lock(mutex_);
    const char* sql =
        "SELECT id, name, kind, protocol, device_id, state_json, buttons_json, sort_order, created_at, updated_at "
        "FROM ir_remotes WHERE id = ?1;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
    sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    nlohmann::json result;
    if (sqlite3_step(stmt) == SQLITE_ROW)
    {
        result = RowToRemoteJson(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

nlohmann::json IrService::CreateRemote(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("请求体必须是 JSON 对象");
    const auto name = Trim(payload.value("name", std::string{}));
    if (name.empty()) throw std::invalid_argument("遥控器名称不能为空");

    const auto kind = Trim(payload.value("kind", std::string{"ac"}));
    if (kind != "ac" && kind != "custom")
    {
        throw std::invalid_argument("遥控器类型仅支持 ac 或 custom");
    }
    const auto protocol = Trim(payload.value("protocol", std::string{kind == "ac" ? "gree" : "nec"}));
    const auto device_id = Trim(payload.value("deviceId", std::string{}));
    const auto id = GenerateId("rem");
    const auto now = FormatUtcNow();

    const auto state = kind == "ac" ? NormalizeAcState(payload.value("state", nlohmann::json::object()))
                                    : nlohmann::json::object();
    nlohmann::json buttons = nlohmann::json::array();
    if (kind == "custom" && payload.contains("buttons") && payload["buttons"].is_array())
    {
        for (const auto& btn : payload["buttons"])
        {
            buttons.push_back(NormalizeButton(btn));
        }
    }

    const auto state_str = state.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    const auto buttons_str = buttons.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            INSERT INTO ir_remotes (id, name, kind, protocol, device_id, state_json, buttons_json, sort_order, created_at, updated_at)
            VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, (SELECT COALESCE(MAX(sort_order), -1) + 1 FROM ir_remotes), ?8, ?9);
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, kind.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, protocol.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, device_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, state_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, buttons_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 8, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 9, now.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }

    auto created = GetRemote(id);
    EmitEvent({{"type", "remotes_changed"}, {"remotes", ListRemotes()}});
    return created;
}

nlohmann::json IrService::UpdateRemote(const std::string& id, const nlohmann::json& payload)
{
    auto existing = GetRemote(id);
    if (existing.is_null()) throw std::invalid_argument("找不到指定的遥控器: " + id);
    if (!payload.is_object()) throw std::invalid_argument("请求体必须是 JSON 对象");

    const auto name = payload.contains("name") ? Trim(payload.value("name", std::string{})) : existing["name"].get<std::string>();
    if (name.empty()) throw std::invalid_argument("遥控器名称不能为空");

    const auto kind = existing["kind"].get<std::string>();
    const auto protocol = payload.contains("protocol") ? Trim(payload.value("protocol", std::string{}))
                                                       : existing["protocol"].get<std::string>();
    const auto device_id = payload.contains("deviceId") ? Trim(payload.value("deviceId", std::string{}))
                                                        : existing["deviceId"].get<std::string>();

    nlohmann::json state = existing["state"];
    if (payload.contains("state") && kind == "ac")
    {
        state = NormalizeAcState(payload["state"]);
    }

    nlohmann::json buttons = existing["buttons"];
    if (payload.contains("buttons") && payload["buttons"].is_array() && kind == "custom")
    {
        buttons = nlohmann::json::array();
        for (const auto& btn : payload["buttons"])
        {
            buttons.push_back(NormalizeButton(btn));
        }
    }

    const auto now = FormatUtcNow();
    const auto state_str = state.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    const auto buttons_str = buttons.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            UPDATE ir_remotes
            SET name = ?1, protocol = ?2, device_id = ?3, state_json = ?4, buttons_json = ?5, updated_at = ?6
            WHERE id = ?7;
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, protocol.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, device_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, state_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, buttons_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, id.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }

    auto updated = GetRemote(id);
    EmitEvent({{"type", "remotes_changed"}, {"remotes", ListRemotes()}});
    return updated;
}

void IrService::DeleteRemote(const std::string& id)
{
    {
        std::lock_guard lock(mutex_);
        const char* sql = "DELETE FROM ir_remotes WHERE id = ?1;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    EmitEvent({{"type", "remotes_changed"}, {"remotes", ListRemotes()}});
}

nlohmann::json IrService::UpdateAcState(const std::string& id, const nlohmann::json& state)
{
    return UpdateRemote(id, {{"state", state}});
}

nlohmann::json IrService::AddCustomButton(const std::string& remote_id, const nlohmann::json& button)
{
    auto existing = GetRemote(remote_id);
    if (existing.is_null()) throw std::invalid_argument("找不到指定的遥控器: " + remote_id);
    if (existing["kind"] != "custom") throw std::invalid_argument("仅自定义遥控器支持添加按键");

    auto normalized = NormalizeButton(button);
    auto buttons = existing["buttons"];
    if (!buttons.is_array()) buttons = nlohmann::json::array();
    buttons.push_back(normalized);
    return UpdateRemote(remote_id, {{"buttons", buttons}});
}

nlohmann::json IrService::DeleteCustomButton(const std::string& remote_id, const std::string& button_id)
{
    auto existing = GetRemote(remote_id);
    if (existing.is_null()) throw std::invalid_argument("找不到指定的遥控器: " + remote_id);
    nlohmann::json filtered = nlohmann::json::array();
    if (existing["buttons"].is_array())
    {
        for (const auto& btn : existing["buttons"])
        {
            if (btn.value("id", "") != button_id)
            {
                filtered.push_back(btn);
            }
        }
    }
    return UpdateRemote(remote_id, {{"buttons", filtered}});
}

nlohmann::json IrService::ListLogs(int limit) const
{
    std::lock_guard lock(mutex_);
    const int safe_limit = std::clamp(limit, 1, 200);
    nlohmann::json items = nlohmann::json::array();
    const char* sql =
        "SELECT id, device_id, direction, summary, payload_json, created_at "
        "FROM ir_logs ORDER BY id DESC LIMIT ?1;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
    sqlite3_bind_int(stmt, 1, safe_limit);
    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        items.push_back({
            {"id", sqlite3_column_int64(stmt, 0)},
            {"deviceId", SafeColumnText(stmt, 1)},
            {"direction", SafeColumnText(stmt, 2)},
            {"summary", SafeColumnText(stmt, 3)},
            {"payload", ParseJsonOrDefault(SafeColumnText(stmt, 4), nlohmann::json::object())},
            {"createdAt", SafeColumnText(stmt, 5)},
        });
    }
    sqlite3_finalize(stmt);
    return items;
}

nlohmann::json IrService::RecordLog(const std::string& device_id,
                                    const std::string& direction,
                                    const std::string& summary,
                                    const nlohmann::json& payload)
{
    const auto now = FormatUtcNow();
    const auto payload_str = payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    std::int64_t row_id = 0;

    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            INSERT INTO ir_logs (device_id, direction, summary, payload_json, created_at)
            VALUES (?1, ?2, ?3, ?4, ?5);
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, device_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, direction.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, summary.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 4, payload_str.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 5, now.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) == SQLITE_DONE)
            {
                row_id = sqlite3_last_insert_rowid(db_);
            }
            sqlite3_finalize(stmt);
        }
        // Prune to keep latest 200 entries
        ExecSql(db_, "DELETE FROM ir_logs WHERE id NOT IN (SELECT id FROM ir_logs ORDER BY id DESC LIMIT 200);");
    }

    nlohmann::json entry = {
        {"id", row_id},
        {"deviceId", device_id},
        {"direction", direction},
        {"summary", summary},
        {"payload", payload},
        {"createdAt", now},
    };
    EmitEvent({{"type", "log"}, {"entry", entry}});
    return entry;
}

void IrService::ClearLogs()
{
    {
        std::lock_guard lock(mutex_);
        ExecSql(db_, "DELETE FROM ir_logs;");
    }
    EmitEvent({{"type", "logs_cleared"}});
}

void IrService::UpsertDeviceMetadata(const std::string& mac,
                                     const std::string& default_name,
                                     const std::string& ip,
                                     const std::string& firmware)
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) return;
    const auto now = FormatUtcNow();
    std::lock_guard lock(mutex_);
    const char* sql = R"SQL(
        INSERT INTO ir_devices (mac, alias, last_ip, firmware, last_seen_at, updated_at, sort_order)
        VALUES (?1, ?2, ?3, ?4, ?5, ?5, (SELECT COALESCE(MAX(sort_order), -1) + 1 FROM ir_devices))
        ON CONFLICT(mac) DO UPDATE SET
            last_ip = excluded.last_ip,
            firmware = excluded.firmware,
            last_seen_at = excluded.last_seen_at;
    )SQL";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, default_name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, ip.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, firmware.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void IrService::EnsureDeviceHasRemote(const std::string& mac)
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) return;

    bool changed = false;
    {
        std::lock_guard lock(mutex_);
        // 1. Check if this device already has at least one remote bound
        sqlite3_stmt* stmt = nullptr;
        int count = 0;
        if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM ir_remotes WHERE device_id = ?1;", -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
            sqlite3_finalize(stmt);
        }
        if (count > 0) return;

        // 2. If there is a legacy unbound default remote, claim it for this device
        const auto now = FormatUtcNow();
        if (sqlite3_prepare_v2(db_,
                               "UPDATE ir_remotes SET device_id = ?1, updated_at = ?2 WHERE device_id = '';",
                               -1,
                               &stmt,
                               nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, now.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            const int changes = sqlite3_changes(db_);
            sqlite3_finalize(stmt);
            if (changes > 0)
            {
                changed = true;
            }
        }

        // 3. Otherwise create a fresh independent Gree AC remote for this device
        if (!changed)
        {
            const auto id = GenerateId("rem");
            const auto state_str = NormalizeAcState(nlohmann::json::object()).dump();
            const char* insert_sql = R"SQL(
                INSERT INTO ir_remotes (id, name, kind, protocol, device_id, state_json, buttons_json, sort_order, created_at, updated_at)
                VALUES (?1, ?2, 'ac', 'gree', ?3, ?4, '[]', (SELECT COALESCE(MAX(sort_order), -1) + 1 FROM ir_remotes), ?5, ?6);
            )SQL";
            if (sqlite3_prepare_v2(db_, insert_sql, -1, &stmt, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, "格力空调", -1, SQLITE_STATIC);
                sqlite3_bind_text(stmt, 3, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 4, state_str.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 5, now.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 6, now.c_str(), -1, SQLITE_TRANSIENT);
                if (sqlite3_step(stmt) == SQLITE_DONE)
                {
                    changed = true;
                }
                sqlite3_finalize(stmt);
            }
        }
    }

    if (changed)
    {
        EmitEvent({{"type", "remotes_changed"}, {"remotes", ListRemotes()}});
    }
}

std::string IrService::GetDeviceAlias(const std::string& mac) const
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) return {};
    std::lock_guard lock(mutex_);
    const char* sql = "SELECT alias FROM ir_devices WHERE mac = ?1;";
    sqlite3_stmt* stmt = nullptr;
    std::string alias;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW)
        {
            alias = SafeColumnText(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    return alias;
}

nlohmann::json IrService::SetDeviceAlias(const std::string& mac, const std::string& alias)
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) throw std::invalid_argument("设备 MAC/ID 不能为空");
    const auto clean_alias = Trim(alias);
    if (clean_alias.empty()) throw std::invalid_argument("设备别名不能为空");
    const auto now = FormatUtcNow();

    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            INSERT INTO ir_devices (mac, alias, updated_at)
            VALUES (?1, ?2, ?3)
            ON CONFLICT(mac) DO UPDATE SET
                alias = excluded.alias,
                updated_at = excluded.updated_at;
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, clean_alias.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, now.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
    }
    return {{"ok", true}, {"mac", clean_mac}, {"alias", clean_alias}};
}

std::unordered_map<std::string, int> IrService::GetDeviceSortOrders() const
{
    std::unordered_map<std::string, int> orders;
    std::lock_guard lock(mutex_);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT mac, sort_order FROM ir_devices;", -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            orders[SafeColumnText(stmt, 0)] = sqlite3_column_int(stmt, 1);
        }
        sqlite3_finalize(stmt);
    }
    return orders;
}

nlohmann::json IrService::ReorderDevices(const std::vector<std::string>& ordered_macs)
{
    const auto now = FormatUtcNow();
    std::lock_guard lock(mutex_);
    ExecSql(db_, "BEGIN IMMEDIATE;");
    try
    {
        const char* sql = R"SQL(
            INSERT INTO ir_devices (mac, alias, sort_order, updated_at)
            VALUES (?1, '', ?2, ?3)
            ON CONFLICT(mac) DO UPDATE SET
                sort_order = excluded.sort_order,
                updated_at = excluded.updated_at;
        )SQL";
        int idx = 0;
        for (const auto& raw_mac : ordered_macs)
        {
            const auto mac = Trim(raw_mac);
            if (mac.empty()) continue;
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
            {
                throw std::runtime_error(sqlite3_errmsg(db_));
            }
            sqlite3_bind_text(stmt, 1, mac.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 2, idx++);
            sqlite3_bind_text(stmt, 3, now.c_str(), -1, SQLITE_TRANSIENT);
            const int rc = sqlite3_step(stmt);
            sqlite3_finalize(stmt);
            if (rc != SQLITE_DONE)
            {
                throw std::runtime_error(sqlite3_errmsg(db_));
            }
        }
        ExecSql(db_, "COMMIT;");
    }
    catch (...)
    {
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw;
    }
    return {{"ok", true}};
}
} // namespace spacestation::ir
