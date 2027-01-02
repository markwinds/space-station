#include "ir/ir_service.hpp"
#include "ir/ir_presets.hpp"

#include <openssl/evp.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>

namespace spacestation::ir
{
namespace
{
constexpr int kSchemaVersion = 3;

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

nlohmann::json NormalizeAcState(const nlohmann::json& input, const std::string& default_model = "yap0f")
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
        {"model", default_model},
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
    if (!input.is_object()) throw std::invalid_argument("按键数据必须是 JSON 对象");
    const auto label = Trim(input.value("label", std::string{}));
    if (label.empty()) throw std::invalid_argument("按键名称不能为空");

    const auto type = Trim(input.value("type", std::string{"key"}));
    if (type != "key" && type != "raw") throw std::invalid_argument("按键类型仅支持 key 或 raw");

    nlohmann::json btn = {
        {"id", Trim(input.value("id", std::string{}))},
        {"label", label},
        {"type", type},
        {"protocol", Trim(input.value("protocol", std::string{type == "raw" ? "raw" : "nec"}))},
        {"span", std::clamp(input.value("span", 1), 1, 3)},
        {"icon", Trim(input.value("icon", std::string{}))},
        {"color", Trim(input.value("color", std::string{"default"}))},
    };
    if (btn["id"].get<std::string>().empty()) btn["id"] = GenerateId("btn");

    if (type == "key")
    {
        const auto code = Trim(input.value("code", std::string{}));
        if (code.empty()) throw std::invalid_argument("标准协议按键缺少 code");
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
        if (timings.empty()) throw std::invalid_argument("timings 数组没有有效的微秒值");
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

int QueryUserVersion(sqlite3* db)
{
    sqlite3_stmt* stmt = nullptr;
    int version = 0;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version;", -1, &stmt, nullptr) == SQLITE_OK)
    {
        if (sqlite3_step(stmt) == SQLITE_ROW) version = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }
    return version;
}
} // namespace

IrService::IrService(std::filesystem::path db_path) : db_path_(std::move(db_path))
{
    std::lock_guard lock(mutex_);
    OpenAndMigrateLocked();
    SeedBuiltinTemplatesLocked();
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
    if (cb) cb(event);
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
    ExecSql(db_, "PRAGMA foreign_keys=ON;");

    const int current_version = QueryUserVersion(db_);
    if (current_version < kSchemaVersion)
    {
        // Clean v2 rebuild (no legacy compatibility needed)
        ExecSql(db_, R"SQL(
            DROP TABLE IF EXISTS ir_device_remotes;
            DROP TABLE IF EXISTS ir_remote_templates;
            DROP TABLE IF EXISTS ir_remotes;
            DROP TABLE IF EXISTS ir_devices;
            DROP TABLE IF EXISTS ir_logs;
        )SQL");
    }

    ExecSql(db_, R"SQL(
        CREATE TABLE IF NOT EXISTS ir_devices (
            mac TEXT PRIMARY KEY,
            alias TEXT NOT NULL DEFAULT '',
            last_ip TEXT NOT NULL DEFAULT '',
            firmware TEXT NOT NULL DEFAULT '',
            last_seen_at TEXT NOT NULL DEFAULT '',
            updated_at TEXT NOT NULL DEFAULT '',
            sort_order INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS ir_remote_templates (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            brand TEXT NOT NULL DEFAULT '',
            category TEXT NOT NULL DEFAULT 'custom',
            kind TEXT NOT NULL,
            protocol TEXT NOT NULL,
            model TEXT NOT NULL DEFAULT '',
            buttons_json TEXT NOT NULL DEFAULT '[]',
            is_builtin INTEGER NOT NULL DEFAULT 0,
            sort_order INTEGER NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS ir_device_remotes (
            id TEXT PRIMARY KEY,
            device_mac TEXT NOT NULL,
            template_id TEXT NOT NULL,
            custom_name TEXT NOT NULL DEFAULT '',
            state_json TEXT NOT NULL DEFAULT '{}',
            sort_order INTEGER NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL,
            FOREIGN KEY (template_id) REFERENCES ir_remote_templates(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS ir_logs (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id TEXT NOT NULL,
            direction TEXT NOT NULL,
            summary TEXT NOT NULL,
            payload_json TEXT NOT NULL,
            created_at TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS ir_scenes (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            icon TEXT NOT NULL DEFAULT '⚡',
            actions_json TEXT NOT NULL DEFAULT '[]',
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS ir_schedules (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            enabled INTEGER NOT NULL DEFAULT 1,
            kind TEXT NOT NULL,
            time_hhmm TEXT NOT NULL DEFAULT '',
            tz_offset_min INTEGER NOT NULL DEFAULT 480,
            target_type TEXT NOT NULL,
            target_json TEXT NOT NULL DEFAULT '{}',
            last_run_at TEXT NOT NULL DEFAULT '',
            next_run_at TEXT NOT NULL DEFAULT '',
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL
        );
        PRAGMA user_version = 3;
    )SQL");
}

void IrService::SeedBuiltinTemplatesLocked()
{
    const auto now = FormatUtcNow();
    const char* sql = R"SQL(
        INSERT OR IGNORE INTO ir_remote_templates
        (id, name, brand, category, kind, protocol, model, buttons_json, is_builtin, sort_order, created_at, updated_at)
        VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, 1, ?9, ?10, ?11);
    )SQL";
    int order = 0;
    for (const auto& preset : IrPresetLibrary::All())
    {
        const auto buttons_str = preset.ToButtonsJson().dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, preset.id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, preset.name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, preset.brand.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 4, preset.category.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 5, preset.kind.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 6, preset.protocol.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 7, preset.model.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 8, buttons_str.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 9, order++);
            sqlite3_bind_text(stmt, 10, now.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 11, now.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }
}

nlohmann::json IrService::RowToTemplateJson(sqlite3_stmt* stmt) const
{
    auto buttons = ParseJsonOrDefault(SafeColumnText(stmt, 7), nlohmann::json::array());
    if (!buttons.is_array()) buttons = nlohmann::json::array();
    return {
        {"id", SafeColumnText(stmt, 0)},
        {"name", SafeColumnText(stmt, 1)},
        {"brand", SafeColumnText(stmt, 2)},
        {"category", SafeColumnText(stmt, 3)},
        {"kind", SafeColumnText(stmt, 4)},
        {"protocol", SafeColumnText(stmt, 5)},
        {"model", SafeColumnText(stmt, 6)},
        {"buttons", std::move(buttons)},
        {"isBuiltin", sqlite3_column_int(stmt, 8) != 0},
        {"sortOrder", sqlite3_column_int(stmt, 9)},
        {"createdAt", SafeColumnText(stmt, 10)},
        {"updatedAt", SafeColumnText(stmt, 11)},
    };
}

nlohmann::json IrService::RowToBindingJson(sqlite3_stmt* stmt) const
{
    const auto kind = SafeColumnText(stmt, 9);
    const auto model = SafeColumnText(stmt, 11);
    auto state = ParseJsonOrDefault(SafeColumnText(stmt, 4), nlohmann::json::object());
    if (kind == "ac")
    {
        state = NormalizeAcState(state, model.empty() ? "yap0f" : model);
    }
    auto buttons = ParseJsonOrDefault(SafeColumnText(stmt, 12), nlohmann::json::array());
    if (!buttons.is_array()) buttons = nlohmann::json::array();

    const auto custom_name = SafeColumnText(stmt, 3);
    const auto tpl_name = SafeColumnText(stmt, 8);
    return {
        {"id", SafeColumnText(stmt, 0)},
        {"deviceMac", SafeColumnText(stmt, 1)},
        {"templateId", SafeColumnText(stmt, 2)},
        {"customName", custom_name},
        {"name", custom_name.empty() ? tpl_name : custom_name},
        {"templateName", tpl_name},
        {"kind", kind},
        {"protocol", SafeColumnText(stmt, 10)},
        {"model", model},
        {"state", std::move(state)},
        {"buttons", std::move(buttons)},
        {"sortOrder", sqlite3_column_int(stmt, 5)},
        {"createdAt", SafeColumnText(stmt, 6)},
        {"updatedAt", SafeColumnText(stmt, 7)},
    };
}

// --- Templates ---

nlohmann::json IrService::ListTemplates() const
{
    std::lock_guard lock(mutex_);
    nlohmann::json items = nlohmann::json::array();
    const char* sql =
        "SELECT id, name, brand, category, kind, protocol, model, buttons_json, is_builtin, sort_order, created_at, updated_at "
        "FROM ir_remote_templates ORDER BY sort_order ASC, created_at ASC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) items.push_back(RowToTemplateJson(stmt));
    sqlite3_finalize(stmt);
    return items;
}

nlohmann::json IrService::GetTemplate(const std::string& id) const
{
    std::lock_guard lock(mutex_);
    const char* sql =
        "SELECT id, name, brand, category, kind, protocol, model, buttons_json, is_builtin, sort_order, created_at, updated_at "
        "FROM ir_remote_templates WHERE id = ?1;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
    sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    nlohmann::json res;
    if (sqlite3_step(stmt) == SQLITE_ROW) res = RowToTemplateJson(stmt);
    sqlite3_finalize(stmt);
    return res;
}

nlohmann::json IrService::CreateTemplate(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("请求体必须是 JSON 对象");
    const auto name = Trim(payload.value("name", std::string{}));
    if (name.empty()) throw std::invalid_argument("遥控器模板名称不能为空");

    const auto kind = Trim(payload.value("kind", std::string{"custom"}));
    if (kind != "ac" && kind != "custom") throw std::invalid_argument("类型仅支持 ac 或 custom");

    const auto protocol = Trim(payload.value("protocol", std::string{kind == "ac" ? "gree" : "nec"}));
    const auto model = Trim(payload.value("model", std::string{protocol == "gree" ? "yap0f" : ""}));
    const auto brand = Trim(payload.value("brand", std::string{}));
    const auto category = Trim(payload.value("category", std::string{kind == "ac" ? "ac" : "custom"}));

    nlohmann::json buttons = nlohmann::json::array();
    if (payload.contains("buttons") && payload["buttons"].is_array())
    {
        for (const auto& btn : payload["buttons"]) buttons.push_back(NormalizeButton(btn));
    }

    const auto id = GenerateId("tpl");
    const auto now = FormatUtcNow();
    const auto buttons_str = buttons.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            INSERT INTO ir_remote_templates
            (id, name, brand, category, kind, protocol, model, buttons_json, is_builtin, sort_order, created_at, updated_at)
            VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, 0, (SELECT COALESCE(MAX(sort_order), -1) + 1 FROM ir_remote_templates), ?9, ?10);
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, brand.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, category.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, kind.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, protocol.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, model.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 8, buttons_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 9, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 10, now.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }

    auto created = GetTemplate(id);
    EmitEvent({{"type", "templates_changed"}, {"templates", ListTemplates()}, {"bindings", ListBindings()}});
    return created;
}

nlohmann::json IrService::UpdateTemplate(const std::string& id, const nlohmann::json& payload)
{
    auto existing = GetTemplate(id);
    if (existing.is_null()) throw std::invalid_argument("找不到遥控器模板: " + id);
    if (!payload.is_object()) throw std::invalid_argument("请求体必须是 JSON 对象");

    const auto name = payload.contains("name") ? Trim(payload.value("name", std::string{})) : existing["name"].get<std::string>();
    if (name.empty()) throw std::invalid_argument("遥控器模板名称不能为空");
    const auto protocol = payload.contains("protocol") ? Trim(payload.value("protocol", std::string{})) : existing["protocol"].get<std::string>();
    const auto model = payload.contains("model") ? Trim(payload.value("model", std::string{})) : existing["model"].get<std::string>();

    nlohmann::json buttons = existing["buttons"];
    if (payload.contains("buttons") && payload["buttons"].is_array())
    {
        buttons = nlohmann::json::array();
        for (const auto& btn : payload["buttons"]) buttons.push_back(NormalizeButton(btn));
    }

    const auto now = FormatUtcNow();
    const auto buttons_str = buttons.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            UPDATE ir_remote_templates
            SET name = ?1, protocol = ?2, model = ?3, buttons_json = ?4, updated_at = ?5
            WHERE id = ?6;
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, protocol.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, model.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, buttons_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, id.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }

    auto updated = GetTemplate(id);
    EmitEvent({{"type", "templates_changed"}, {"templates", ListTemplates()}, {"bindings", ListBindings()}});
    return updated;
}

void IrService::DeleteTemplate(const std::string& id)
{
    {
        std::lock_guard lock(mutex_);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM ir_remote_templates WHERE id = ?1;", -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    EmitEvent({{"type", "templates_changed"}, {"templates", ListTemplates()}, {"bindings", ListBindings()}});
}

nlohmann::json IrService::AddTemplateButton(const std::string& template_id, const nlohmann::json& button)
{
    auto existing = GetTemplate(template_id);
    if (existing.is_null()) throw std::invalid_argument("找不到遥控器模板: " + template_id);
    auto normalized = NormalizeButton(button);
    auto buttons = existing["buttons"];
    if (!buttons.is_array()) buttons = nlohmann::json::array();
    buttons.push_back(normalized);
    return UpdateTemplate(template_id, {{"buttons", buttons}});
}

nlohmann::json IrService::DeleteTemplateButton(const std::string& template_id, const std::string& button_id)
{
    auto existing = GetTemplate(template_id);
    if (existing.is_null()) throw std::invalid_argument("找不到遥控器模板: " + template_id);
    nlohmann::json filtered = nlohmann::json::array();
    if (existing["buttons"].is_array())
    {
        for (const auto& btn : existing["buttons"])
        {
            if (btn.value("id", "") != button_id) filtered.push_back(btn);
        }
    }
    return UpdateTemplate(template_id, {{"buttons", filtered}});
}

nlohmann::json IrService::MatchPresets(const nlohmann::json& signals) const
{
    std::vector<CapturedSignalInput> inputs;
    if (signals.is_array())
    {
        for (const auto& s : signals)
        {
            if (!s.is_object()) continue;
            CapturedSignalInput in;
            in.protocol = s.value("protocol", std::string{});
            in.kind = s.value("kind", std::string{});
            in.code = s.value("code", std::string{});
            in.bits = s.value("bits", 0);
            if (s.contains("acState") && s["acState"].is_object()) in.ac_state = s["acState"];
            inputs.push_back(std::move(in));
        }
    }

    auto matches = IrPresetLibrary::Match(inputs, 6);
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& m : matches) arr.push_back(m.ToJson());
    return arr;
}

nlohmann::json IrService::QuickBuildFromPreset(
    const std::string& preset_id,
    const std::string& device_mac,
    const std::string& custom_name,
    const nlohmann::json& initial_ac_state)
{
    const auto* preset = IrPresetLibrary::FindById(preset_id);
    if (!preset) throw std::invalid_argument("找不到预置遥控器型号: " + preset_id);

    // Reuse the built-in template if it exists, otherwise create a fresh template from the preset
    nlohmann::json tpl = GetTemplate(preset->id);
    if (tpl.is_null())
    {
        tpl = CreateTemplate({
            {"name", custom_name.empty() ? preset->name : custom_name},
            {"brand", preset->brand},
            {"category", preset->category},
            {"kind", preset->kind},
            {"protocol", preset->protocol},
            {"model", preset->model},
            {"buttons", preset->ToButtonsJson()},
        });
    }

    nlohmann::json binding = nullptr;
    const auto clean_mac = Trim(device_mac);
    if (!clean_mac.empty())
    {
        binding = BindTemplateToDevice(clean_mac, tpl["id"].get<std::string>(), custom_name);
        if (preset->kind == "ac" && initial_ac_state.is_object() && !initial_ac_state.empty())
        {
            binding = UpdateBindingAcState(binding["id"].get<std::string>(), initial_ac_state);
        }
    }

    return {
        {"template", std::move(tpl)},
        {"binding", std::move(binding)},
    };
}

// --- Bindings (Many-to-Many Device <-> Template with Per-Device State) ---

nlohmann::json IrService::ListBindings(const std::string& device_mac) const
{
    std::lock_guard lock(mutex_);
    nlohmann::json items = nlohmann::json::array();
    const bool filter = !device_mac.empty();
    const char* sql = filter
        ? "SELECT b.id, b.device_mac, b.template_id, b.custom_name, b.state_json, b.sort_order, b.created_at, b.updated_at, "
          "t.name, t.kind, t.protocol, t.model, t.buttons_json "
          "FROM ir_device_remotes b JOIN ir_remote_templates t ON b.template_id = t.id "
          "WHERE b.device_mac = ?1 ORDER BY b.sort_order ASC, b.created_at ASC;"
        : "SELECT b.id, b.device_mac, b.template_id, b.custom_name, b.state_json, b.sort_order, b.created_at, b.updated_at, "
          "t.name, t.kind, t.protocol, t.model, t.buttons_json "
          "FROM ir_device_remotes b JOIN ir_remote_templates t ON b.template_id = t.id "
          "ORDER BY b.device_mac ASC, b.sort_order ASC, b.created_at ASC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
    if (filter) sqlite3_bind_text(stmt, 1, device_mac.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) items.push_back(RowToBindingJson(stmt));
    sqlite3_finalize(stmt);
    return items;
}

nlohmann::json IrService::GetBinding(const std::string& binding_id) const
{
    std::lock_guard lock(mutex_);
    const char* sql =
        "SELECT b.id, b.device_mac, b.template_id, b.custom_name, b.state_json, b.sort_order, b.created_at, b.updated_at, "
        "t.name, t.kind, t.protocol, t.model, t.buttons_json "
        "FROM ir_device_remotes b JOIN ir_remote_templates t ON b.template_id = t.id "
        "WHERE b.id = ?1;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
    sqlite3_bind_text(stmt, 1, binding_id.c_str(), -1, SQLITE_TRANSIENT);
    nlohmann::json res;
    if (sqlite3_step(stmt) == SQLITE_ROW) res = RowToBindingJson(stmt);
    sqlite3_finalize(stmt);
    return res;
}

nlohmann::json IrService::BindTemplateToDevice(const std::string& device_mac,
                                               const std::string& template_id,
                                               const std::string& custom_name)
{
    const auto mac = Trim(device_mac);
    if (mac.empty()) throw std::invalid_argument("设备 MAC 不能为空");
    auto tpl = GetTemplate(template_id);
    if (tpl.is_null()) throw std::invalid_argument("找不到遥控器模板: " + template_id);

    const auto id = GenerateId("bnd");
    const auto now = FormatUtcNow();
    const auto clean_name = Trim(custom_name);
    const auto state = tpl["kind"] == "ac"
                           ? NormalizeAcState(nlohmann::json::object(), tpl.value("model", std::string{"yap0f"}))
                           : nlohmann::json::object();
    const auto state_str = state.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            INSERT INTO ir_device_remotes (id, device_mac, template_id, custom_name, state_json, sort_order, created_at, updated_at)
            VALUES (?1, ?2, ?3, ?4, ?5, (SELECT COALESCE(MAX(sort_order), -1) + 1 FROM ir_device_remotes WHERE device_mac = ?2), ?6, ?7);
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, mac.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, template_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, clean_name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, state_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, now.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }

    auto created = GetBinding(id);
    EmitEvent({{"type", "bindings_changed"}, {"bindings", ListBindings()}});
    return created;
}

nlohmann::json IrService::UpdateBinding(const std::string& binding_id, const nlohmann::json& payload)
{
    auto existing = GetBinding(binding_id);
    if (existing.is_null()) throw std::invalid_argument("找不到设备遥控器绑定: " + binding_id);
    if (!payload.is_object()) throw std::invalid_argument("请求体必须是 JSON 对象");

    const auto custom_name = payload.contains("customName") ? Trim(payload.value("customName", std::string{}))
                                                            : existing["customName"].get<std::string>();
    nlohmann::json state = existing["state"];
    if (payload.contains("state") && existing["kind"] == "ac")
    {
        state = NormalizeAcState(payload["state"], existing.value("model", std::string{"yap0f"}));
    }
    const auto now = FormatUtcNow();
    const auto state_str = state.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

    {
        std::lock_guard lock(mutex_);
        const char* sql = "UPDATE ir_device_remotes SET custom_name = ?1, state_json = ?2, updated_at = ?3 WHERE id = ?4;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, custom_name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, state_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, binding_id.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }

    auto updated = GetBinding(binding_id);
    EmitEvent({{"type", "bindings_changed"}, {"bindings", ListBindings()}});
    return updated;
}

nlohmann::json IrService::UpdateBindingAcState(const std::string& binding_id, const nlohmann::json& state)
{
    return UpdateBinding(binding_id, {{"state", state}});
}

nlohmann::json IrService::CopyBindingState(const std::string& source_binding_id, const std::string& target_binding_id)
{
    auto src = GetBinding(source_binding_id);
    if (src.is_null()) throw std::invalid_argument("找不到源遥控器绑定: " + source_binding_id);
    auto dst = GetBinding(target_binding_id);
    if (dst.is_null()) throw std::invalid_argument("找不到目标遥控器绑定: " + target_binding_id);
    if (src["kind"] != "ac" || dst["kind"] != "ac")
    {
        throw std::invalid_argument("仅空调遥控器支持状态复制");
    }
    auto state = src["state"];
    // Keep target's protocol model if target uses a different model
    const auto dst_model = dst.value("model", std::string{});
    if (!dst_model.empty()) state["model"] = dst_model;
    return UpdateBindingAcState(target_binding_id, state);
}

void IrService::DeleteBinding(const std::string& binding_id)
{
    {
        std::lock_guard lock(mutex_);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM ir_device_remotes WHERE id = ?1;", -1, &stmt, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        sqlite3_bind_text(stmt, 1, binding_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    EmitEvent({{"type", "bindings_changed"}, {"bindings", ListBindings()}});
}

void IrService::EnsureDeviceHasDefaultBinding(const std::string& mac)
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) return;

    int count = 0;
    {
        std::lock_guard lock(mutex_);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM ir_device_remotes WHERE device_mac = ?1;", -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
            sqlite3_finalize(stmt);
        }
    }
    if (count == 0 && !GetTemplate("preset_ac_gree_yap0f").is_null())
    {
        BindTemplateToDevice(clean_mac, "preset_ac_gree_yap0f", "格力空调");
    }
}

// --- Devices ---

nlohmann::json IrService::ListSavedDevices() const
{
    std::lock_guard lock(mutex_);
    nlohmann::json items = nlohmann::json::array();
    const char* sql =
        "SELECT mac, alias, last_ip, firmware, last_seen_at, sort_order "
        "FROM ir_devices ORDER BY sort_order ASC, mac ASC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const auto mac = SafeColumnText(stmt, 0);
            const auto alias = SafeColumnText(stmt, 1);
            items.push_back({
                {"deviceId", mac},
                {"mac", mac},
                {"name", alias.empty() ? mac : alias},
                {"ip", SafeColumnText(stmt, 2)},
                {"firmware", SafeColumnText(stmt, 3)},
                {"lastSeenAt", SafeColumnText(stmt, 4)},
                {"sortOrder", sqlite3_column_int(stmt, 5)},
                {"online", false},
                {"rssi", 0},
                {"hasRx", true},
                {"learnMode", false},
            });
        }
        sqlite3_finalize(stmt);
    }
    return items;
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

std::string IrService::GetDeviceAlias(const std::string& mac) const
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) return {};
    std::lock_guard lock(mutex_);
    sqlite3_stmt* stmt = nullptr;
    std::string alias;
    if (sqlite3_prepare_v2(db_, "SELECT alias FROM ir_devices WHERE mac = ?1;", -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) alias = SafeColumnText(stmt, 0);
        sqlite3_finalize(stmt);
    }
    return alias;
}

nlohmann::json IrService::SetDeviceAlias(const std::string& mac, const std::string& alias)
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) throw std::invalid_argument("设备 MAC 不能为空");
    const auto clean_alias = Trim(alias);
    if (clean_alias.empty()) throw std::invalid_argument("设备别名不能为空");
    const auto now = FormatUtcNow();

    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            INSERT INTO ir_devices (mac, alias, updated_at, sort_order)
            VALUES (?1, ?2, ?3, (SELECT COALESCE(MAX(sort_order), -1) + 1 FROM ir_devices))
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
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }
    return {{"ok", true}, {"mac", clean_mac}, {"alias", clean_alias}};
}

void IrService::DeleteDevice(const std::string& mac)
{
    const auto clean_mac = Trim(mac);
    if (clean_mac.empty()) return;
    {
        std::lock_guard lock(mutex_);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM ir_device_remotes WHERE device_mac = ?1;", -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
        if (sqlite3_prepare_v2(db_, "DELETE FROM ir_devices WHERE mac = ?1;", -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, clean_mac.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }
    EmitEvent({{"type", "bindings_changed"}, {"bindings", ListBindings()}});
}

std::unordered_map<std::string, int> IrService::GetDeviceSortOrders() const
{
    std::unordered_map<std::string, int> orders;
    std::lock_guard lock(mutex_);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT mac, sort_order FROM ir_devices;", -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW) orders[SafeColumnText(stmt, 0)] = sqlite3_column_int(stmt, 1);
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
            if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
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

// --- Logs ---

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
            if (sqlite3_step(stmt) == SQLITE_DONE) row_id = sqlite3_last_insert_rowid(db_);
            sqlite3_finalize(stmt);
        }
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

// --- Signed OTA Firmware Hosting ---

int IrService::CompareVersions(const std::string& a, const std::string& b)
{
    auto parse = [](const std::string& s) {
        std::vector<int> parts;
        size_t i = 0;
        if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) i = 1;
        while (i < s.size())
        {
            int val = 0;
            bool has_digit = false;
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])))
            {
                val = val * 10 + (s[i] - '0');
                has_digit = true;
                ++i;
            }
            if (has_digit) parts.push_back(val);
            while (i < s.size() && s[i] != '.') ++i;
            if (i < s.size() && s[i] == '.') ++i;
        }
        while (parts.size() < 3) parts.push_back(0);
        return parts;
    };
    const auto pa = parse(a);
    const auto pb = parse(b);
    const size_t n = std::max(pa.size(), pb.size());
    for (size_t i = 0; i < n; ++i)
    {
        const int va = i < pa.size() ? pa[i] : 0;
        const int vb = i < pb.size() ? pb[i] : 0;
        if (va < vb) return -1;
        if (va > vb) return 1;
    }
    return 0;
}

std::filesystem::path IrService::GetFirmwareBinaryPath() const
{
    return db_path_.parent_path() / "ir-firmware" / "latest.bin";
}

nlohmann::json IrService::GetFirmwareInfo() const
{
    std::lock_guard lock(mutex_);
    const auto dir = db_path_.parent_path() / "ir-firmware";
    const auto meta_path = dir / "meta.json";
    const auto bin_path = dir / "latest.bin";

    nlohmann::json meta = {
        {"hasFirmware", false},
        {"version", ""},
        {"size", 0},
        {"sha256", ""},
        {"sig", ""},
        {"uploadedAt", ""},
        {"autoUpgrade", false},
    };

    std::ifstream ifs(meta_path);
    if (ifs)
    {
        try
        {
            auto parsed = nlohmann::json::parse(ifs);
            if (parsed.is_object())
            {
                for (auto& [k, v] : parsed.items()) meta[k] = v;
            }
        }
        catch (...)
        {
        }
    }

    std::error_code ec;
    const bool bin_exists = std::filesystem::exists(bin_path, ec) && !ec;
    meta["hasFirmware"] = bin_exists && !meta.value("version", std::string{}).empty() && !meta.value("sig", std::string{}).empty();
    return meta;
}

nlohmann::json IrService::SaveSignedFirmwarePackage(const std::string& raw_ssfw)
{
    if (raw_ssfw.size() < 16 || raw_ssfw.compare(0, 4, "SSFW") != 0)
    {
        throw std::invalid_argument("无效的固件包格式（需使用 esp-pkg 生成的 .ssfw 签名包）");
    }

    const uint32_t header_len =
        static_cast<uint32_t>(static_cast<uint8_t>(raw_ssfw[4])) |
        (static_cast<uint32_t>(static_cast<uint8_t>(raw_ssfw[5])) << 8) |
        (static_cast<uint32_t>(static_cast<uint8_t>(raw_ssfw[6])) << 16) |
        (static_cast<uint32_t>(static_cast<uint8_t>(raw_ssfw[7])) << 24);

    if (header_len == 0 || header_len > 16384 || 8ULL + header_len >= raw_ssfw.size())
    {
        throw std::invalid_argument("固件包头长度无效");
    }

    nlohmann::json hdr;
    try
    {
        hdr = nlohmann::json::parse(raw_ssfw.substr(8, header_len));
    }
    catch (...)
    {
        throw std::invalid_argument("固件包头 JSON 解析失败");
    }

    const auto version = Trim(hdr.value("version", std::string{}));
    const auto expected_sha = Trim(hdr.value("sha256", std::string{}));
    const auto sig = Trim(hdr.value("sig", std::string{}));
    const size_t expected_size = hdr.value("size", static_cast<size_t>(0));
    const size_t bin_offset = 8 + header_len;
    const size_t bin_size = raw_ssfw.size() - bin_offset;

    if (version.empty() || expected_sha.size() != 64 || sig.size() < 16)
    {
        throw std::invalid_argument("固件包缺少版本号、SHA-256 或 ECDSA 签名");
    }
    if (expected_size != bin_size || bin_size < 65536 || bin_size > 2000000)
    {
        throw std::invalid_argument("固件大小校验失败（双 OTA 分区要求 64KB ~ 1.9MB）");
    }

    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digest_len = 0;
    if (EVP_Digest(raw_ssfw.data() + bin_offset, bin_size, digest, &digest_len, EVP_sha256(), nullptr) != 1 || digest_len != 32)
    {
        throw std::runtime_error("计算固件 SHA-256 失败");
    }
    std::ostringstream sha_oss;
    sha_oss << std::hex << std::setfill('0');
    for (unsigned int i = 0; i < digest_len; ++i)
    {
        sha_oss << std::setw(2) << static_cast<int>(digest[i]);
    }
    const auto actual_sha = sha_oss.str();
    std::string expected_lower = expected_sha;
    std::transform(expected_lower.begin(), expected_lower.end(), expected_lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (actual_sha != expected_lower)
    {
        throw std::invalid_argument("固件 SHA-256 校验不匹配，文件可能已损坏");
    }

    auto existing = GetFirmwareInfo();
    const bool keep_auto = existing.value("autoUpgrade", false);

    nlohmann::json meta = {
        {"hasFirmware", true},
        {"version", version},
        {"size", bin_size},
        {"sha256", actual_sha},
        {"sig", sig},
        {"uploadedAt", FormatUtcNow()},
        {"autoUpgrade", keep_auto},
    };

    {
        std::lock_guard lock(mutex_);
        const auto dir = db_path_.parent_path() / "ir-firmware";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        const auto bin_path = dir / "latest.bin";
        const auto bin_tmp = dir / "latest.bin.tmp";
        {
            std::ofstream ofs(bin_tmp, std::ios::binary | std::ios::trunc);
            if (!ofs) throw std::runtime_error("无法写入固件文件");
            ofs.write(raw_ssfw.data() + bin_offset, static_cast<std::streamsize>(bin_size));
            if (!ofs) throw std::runtime_error("写入固件文件失败");
        }
        std::filesystem::rename(bin_tmp, bin_path);

        const auto meta_path = dir / "meta.json";
        std::ofstream mfs(meta_path, std::ios::trunc);
        mfs << meta.dump(2);
    }

    EmitEvent({{"type", "firmware_changed"}, {"firmware", meta}});
    return meta;
}

nlohmann::json IrService::SetFirmwareAutoUpgrade(bool enabled)
{
    auto meta = GetFirmwareInfo();
    meta["autoUpgrade"] = enabled;
    {
        std::lock_guard lock(mutex_);
        const auto dir = db_path_.parent_path() / "ir-firmware";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::ofstream mfs(dir / "meta.json", std::ios::trunc);
        mfs << meta.dump(2);
    }
    EmitEvent({{"type", "firmware_changed"}, {"firmware", meta}});
    return meta;
}

// --- One-Tap Scenes ---

namespace
{
std::string FormatUtcTimePoint(std::time_t t)
{
    std::tm utc_tm{};
#if defined(_WIN32)
    gmtime_s(&utc_tm, &t);
#else
    gmtime_r(&t, &utc_tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&utc_tm, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

// Compute the next UTC run timestamp for recurring schedules ("daily" | "weekdays" | "weekends")
std::string ComputeNextRecurringRunUtc(const std::string& kind, const std::string& time_hhmm, int tz_offset_min, std::time_t after_utc)
{
    int hour = 0;
    int minute = 0;
    if (time_hhmm.size() < 4) return "";
    const auto colon = time_hhmm.find(':');
    if (colon == std::string::npos) return "";
    try
    {
        hour = std::stoi(time_hhmm.substr(0, colon));
        minute = std::stoi(time_hhmm.substr(colon + 1));
    }
    catch (...)
    {
        return "";
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return "";

    const std::time_t offset_sec = static_cast<std::time_t>(tz_offset_min) * 60;
    const std::time_t local_now = after_utc + offset_sec;
    std::tm local_tm{};
#if defined(_WIN32)
    gmtime_s(&local_tm, &local_now);
#else
    gmtime_r(&local_now, &local_tm);
#endif
    // Start of local today (00:00:00 in local time represented as UTC epoch + offset)
    const int sec_today = local_tm.tm_hour * 3600 + local_tm.tm_min * 60 + local_tm.tm_sec;
    const std::time_t local_midnight = local_now - sec_today;
    const int target_sec = hour * 3600 + minute * 60;

    for (int day = 0; day <= 8; ++day)
    {
        const std::time_t cand_local = local_midnight + static_cast<std::time_t>(day) * 86400 + target_sec;
        if (cand_local <= local_now) continue;
        std::tm ctm{};
#if defined(_WIN32)
        gmtime_s(&ctm, &cand_local);
#else
        gmtime_r(&cand_local, &ctm);
#endif
        const int wday = ctm.tm_wday; // 0=Sun, 1=Mon..5=Fri, 6=Sat
        const bool ok = (kind == "daily") ||
                        (kind == "weekdays" && wday >= 1 && wday <= 5) ||
                        (kind == "weekends" && (wday == 0 || wday == 6));
        if (ok)
        {
            return FormatUtcTimePoint(cand_local - offset_sec);
        }
    }
    return "";
}

nlohmann::json RowToSceneJson(sqlite3_stmt* stmt)
{
    auto actions = ParseJsonOrDefault(SafeColumnText(stmt, 3), nlohmann::json::array());
    if (!actions.is_array()) actions = nlohmann::json::array();
    return {
        {"id", SafeColumnText(stmt, 0)},
        {"name", SafeColumnText(stmt, 1)},
        {"icon", SafeColumnText(stmt, 2)},
        {"actions", std::move(actions)},
        {"createdAt", SafeColumnText(stmt, 4)},
        {"updatedAt", SafeColumnText(stmt, 5)},
    };
}

nlohmann::json RowToScheduleJson(sqlite3_stmt* stmt)
{
    auto target = ParseJsonOrDefault(SafeColumnText(stmt, 7), nlohmann::json::object());
    if (!target.is_object()) target = nlohmann::json::object();
    return {
        {"id", SafeColumnText(stmt, 0)},
        {"name", SafeColumnText(stmt, 1)},
        {"enabled", sqlite3_column_int(stmt, 2) != 0},
        {"kind", SafeColumnText(stmt, 3)},
        {"timeHhmm", SafeColumnText(stmt, 4)},
        {"tzOffsetMin", sqlite3_column_int(stmt, 5)},
        {"targetType", SafeColumnText(stmt, 6)},
        {"target", std::move(target)},
        {"lastRunAt", SafeColumnText(stmt, 8)},
        {"nextRunAt", SafeColumnText(stmt, 9)},
        {"createdAt", SafeColumnText(stmt, 10)},
        {"updatedAt", SafeColumnText(stmt, 11)},
    };
}
} // namespace

nlohmann::json IrService::ListScenes() const
{
    std::lock_guard lock(mutex_);
    nlohmann::json arr = nlohmann::json::array();
    const char* sql = "SELECT id, name, icon, actions_json, created_at, updated_at FROM ir_scenes ORDER BY created_at ASC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW) arr.push_back(RowToSceneJson(stmt));
        sqlite3_finalize(stmt);
    }
    return arr;
}

nlohmann::json IrService::GetScene(const std::string& id) const
{
    std::lock_guard lock(mutex_);
    const char* sql = "SELECT id, name, icon, actions_json, created_at, updated_at FROM ir_scenes WHERE id = ?1;";
    sqlite3_stmt* stmt = nullptr;
    nlohmann::json res;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) res = RowToSceneJson(stmt);
        sqlite3_finalize(stmt);
    }
    return res;
}

nlohmann::json IrService::CreateScene(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("请求体必须是 JSON 对象");
    const auto name = Trim(payload.value("name", std::string{}));
    if (name.empty()) throw std::invalid_argument("场景名称不能为空");
    const auto icon = Trim(payload.value("icon", std::string{"⚡"}));
    const auto actions = payload.contains("actions") && payload["actions"].is_array() ? payload["actions"] : nlohmann::json::array();
    if (actions.empty()) throw std::invalid_argument("场景至少需要包含 1 个动作");

    const auto id = GenerateId("scn");
    const auto now = FormatUtcNow();
    const auto actions_str = actions.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    {
        std::lock_guard lock(mutex_);
        const char* sql = "INSERT INTO ir_scenes (id, name, icon, actions_json, created_at, updated_at) VALUES (?1, ?2, ?3, ?4, ?5, ?6);";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db_));
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, icon.empty() ? "⚡" : icon.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, actions_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, now.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }
    auto created = GetScene(id);
    EmitEvent({{"type", "scenes_changed"}, {"scenes", ListScenes()}});
    return created;
}

nlohmann::json IrService::UpdateScene(const std::string& id, const nlohmann::json& payload)
{
    auto existing = GetScene(id);
    if (existing.is_null()) throw std::invalid_argument("找不到场景: " + id);
    const auto name = payload.contains("name") ? Trim(payload.value("name", std::string{})) : existing["name"].get<std::string>();
    if (name.empty()) throw std::invalid_argument("场景名称不能为空");
    const auto icon = payload.contains("icon") ? Trim(payload.value("icon", std::string{"⚡"})) : existing["icon"].get<std::string>();
    const auto actions = payload.contains("actions") && payload["actions"].is_array() ? payload["actions"] : existing["actions"];
    const auto now = FormatUtcNow();
    const auto actions_str = actions.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    {
        std::lock_guard lock(mutex_);
        const char* sql = "UPDATE ir_scenes SET name = ?1, icon = ?2, actions_json = ?3, updated_at = ?4 WHERE id = ?5;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db_));
        sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, icon.empty() ? "⚡" : icon.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, actions_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, id.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }
    auto updated = GetScene(id);
    EmitEvent({{"type", "scenes_changed"}, {"scenes", ListScenes()}});
    return updated;
}

void IrService::DeleteScene(const std::string& id)
{
    {
        std::lock_guard lock(mutex_);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM ir_scenes WHERE id = ?1;", -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }
    EmitEvent({{"type", "scenes_changed"}, {"scenes", ListScenes()}});
}

// --- Cloud Schedules ---

nlohmann::json IrService::ListSchedules() const
{
    std::lock_guard lock(mutex_);
    nlohmann::json arr = nlohmann::json::array();
    const char* sql =
        "SELECT id, name, enabled, kind, time_hhmm, tz_offset_min, target_type, target_json, last_run_at, next_run_at, created_at, updated_at "
        "FROM ir_schedules ORDER BY enabled DESC, next_run_at ASC, created_at DESC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW) arr.push_back(RowToScheduleJson(stmt));
        sqlite3_finalize(stmt);
    }
    return arr;
}

nlohmann::json IrService::CreateSchedule(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("请求体必须是 JSON 对象");
    const auto name = Trim(payload.value("name", std::string{}));
    if (name.empty()) throw std::invalid_argument("定时任务名称不能为空");
    const auto kind = Trim(payload.value("kind", std::string{"once"}));
    if (kind != "once" && kind != "daily" && kind != "weekdays" && kind != "weekends")
    {
        throw std::invalid_argument("定时类型仅支持 once/daily/weekdays/weekends");
    }
    const auto target_type = Trim(payload.value("targetType", std::string{"ac"}));
    const auto target = payload.contains("target") && payload["target"].is_object() ? payload["target"] : nlohmann::json::object();
    const int tz_offset_min = payload.value("tzOffsetMin", 480);
    const auto time_hhmm = Trim(payload.value("timeHhmm", std::string{}));
    const bool enabled = payload.value("enabled", true);

    const std::time_t now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::string next_run_at;
    if (kind == "once")
    {
        const int delay_min = payload.value("delayMinutes", 0);
        if (delay_min > 0)
        {
            next_run_at = FormatUtcTimePoint(now_t + static_cast<std::time_t>(delay_min) * 60);
        }
        else if (!time_hhmm.empty())
        {
            next_run_at = ComputeNextRecurringRunUtc("daily", time_hhmm, tz_offset_min, now_t);
        }
        else
        {
            next_run_at = Trim(payload.value("nextRunAt", std::string{}));
        }
        if (next_run_at.empty()) throw std::invalid_argument("一次性定时需要指定倒计时分钟数或执行时间");
    }
    else
    {
        next_run_at = ComputeNextRecurringRunUtc(kind, time_hhmm, tz_offset_min, now_t);
        if (next_run_at.empty()) throw std::invalid_argument("周期定时时间格式应为 HH:MM");
    }

    const auto id = GenerateId("sch");
    const auto now = FormatUtcNow();
    const auto target_str = target.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    {
        std::lock_guard lock(mutex_);
        const char* sql = R"SQL(
            INSERT INTO ir_schedules
            (id, name, enabled, kind, time_hhmm, tz_offset_min, target_type, target_json, last_run_at, next_run_at, created_at, updated_at)
            VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, '', ?9, ?10, ?11);
        )SQL";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db_));
        sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 3, enabled ? 1 : 0);
        sqlite3_bind_text(stmt, 4, kind.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, time_hhmm.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 6, tz_offset_min);
        sqlite3_bind_text(stmt, 7, target_type.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 8, target_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 9, next_run_at.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 10, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 11, now.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    }

    auto all = ListSchedules();
    EmitEvent({{"type", "schedules_changed"}, {"schedules", all}});
    for (const auto& item : all)
    {
        if (item.value("id", "") == id) return item;
    }
    return nlohmann::json::object();
}

nlohmann::json IrService::UpdateSchedule(const std::string& id, const nlohmann::json& payload)
{
    nlohmann::json existing;
    for (const auto& item : ListSchedules())
    {
        if (item.value("id", "") == id) { existing = item; break; }
    }
    if (existing.is_null()) throw std::invalid_argument("找不到定时任务: " + id);

    const bool enabled = payload.contains("enabled") ? payload.value("enabled", true) : existing.value("enabled", true);
    const auto kind = existing.value("kind", std::string{"once"});
    const auto time_hhmm = existing.value("timeHhmm", std::string{});
    const int tz_offset_min = existing.value("tzOffsetMin", 480);
    std::string next_run_at = existing.value("nextRunAt", std::string{});

    // When re-enabling a recurring or HH:MM schedule, recompute next_run_at from now
    if (enabled && !time_hhmm.empty())
    {
        const std::time_t now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        next_run_at = ComputeNextRecurringRunUtc(kind == "once" ? "daily" : kind, time_hhmm, tz_offset_min, now_t);
    }

    const auto now = FormatUtcNow();
    {
        std::lock_guard lock(mutex_);
        const char* sql = "UPDATE ir_schedules SET enabled = ?1, next_run_at = ?2, updated_at = ?3 WHERE id = ?4;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db_));
        sqlite3_bind_int(stmt, 1, enabled ? 1 : 0);
        sqlite3_bind_text(stmt, 2, next_run_at.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    auto all = ListSchedules();
    EmitEvent({{"type", "schedules_changed"}, {"schedules", all}});
    for (const auto& item : all)
    {
        if (item.value("id", "") == id) return item;
    }
    return nlohmann::json::object();
}

void IrService::DeleteSchedule(const std::string& id)
{
    {
        std::lock_guard lock(mutex_);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM ir_schedules WHERE id = ?1;", -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }
    EmitEvent({{"type", "schedules_changed"}, {"schedules", ListSchedules()}});
}

std::vector<nlohmann::json> IrService::CollectDueSchedulesAndAdvance()
{
    const std::time_t now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    const auto now_iso = FormatUtcTimePoint(now_t);
    std::vector<nlohmann::json> due;

    {
        std::lock_guard lock(mutex_);
        const char* sql =
            "SELECT id, name, enabled, kind, time_hhmm, tz_offset_min, target_type, target_json, last_run_at, next_run_at, created_at, updated_at "
            "FROM ir_schedules WHERE enabled = 1 AND next_run_at != '' AND next_run_at <= ?1;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK)
        {
            sqlite3_bind_text(stmt, 1, now_iso.c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(stmt) == SQLITE_ROW) due.push_back(RowToScheduleJson(stmt));
            sqlite3_finalize(stmt);
        }

        for (const auto& item : due)
        {
            const auto id = item.value("id", std::string{});
            const auto kind = item.value("kind", std::string{"once"});
            const auto time_hhmm = item.value("timeHhmm", std::string{});
            const int tz = item.value("tzOffsetMin", 480);
            const bool next_enabled = (kind != "once");
            const std::string next_run =
                next_enabled ? ComputeNextRecurringRunUtc(kind, time_hhmm, tz, now_t + 2) : std::string{};

            sqlite3_stmt* ustmt = nullptr;
            const char* usql = "UPDATE ir_schedules SET enabled = ?1, last_run_at = ?2, next_run_at = ?3, updated_at = ?4 WHERE id = ?5;";
            if (sqlite3_prepare_v2(db_, usql, -1, &ustmt, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(ustmt, 1, next_enabled ? 1 : 0);
                sqlite3_bind_text(ustmt, 2, now_iso.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(ustmt, 3, next_run.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(ustmt, 4, now_iso.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(ustmt, 5, id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(ustmt);
                sqlite3_finalize(ustmt);
            }
        }
    }

    if (!due.empty())
    {
        EmitEvent({{"type", "schedules_changed"}, {"schedules", ListSchedules()}});
    }
    return due;
}
} // namespace spacestation::ir
