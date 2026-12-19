#include "webhook/webhook_service.hpp"

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <stdexcept>
#include <string_view>

namespace spacestation::webhook
{
namespace
{
constexpr std::size_t kMaxCapturedBodyBytes = 2ULL * 1024ULL * 1024ULL;
constexpr int kMaxDelayMs = 15000;
constexpr int kDefaultMaxRequests = 200;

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

std::string CurrentIsoUtc()
{
    const auto now = std::chrono::system_clock::now();
    const auto sec = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &sec);
#else
    gmtime_r(&sec, &utc);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec);
    return std::string(buf);
}

std::string GenerateUuid()
{
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("随机数生成失败。");
    }
    bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0F) | 0x40);
    bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3F) | 0x80);
    char buf[40]{};
    std::snprintf(buf, sizeof(buf),
                  "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
                  bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
    return std::string(buf);
}

std::string GenerateShortSlug()
{
    constexpr char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
    constexpr std::size_t alpha_len = sizeof(alphabet) - 1;
    std::array<unsigned char, 8> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("生成端点短链失败。");
    }
    std::string slug;
    slug.reserve(bytes.size());
    for (unsigned char b : bytes)
    {
        slug.push_back(alphabet[b % alpha_len]);
    }
    return slug;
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

std::string ToUpperAscii(std::string_view input)
{
    std::string out(input);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

bool IsValidSlug(std::string_view slug)
{
    if (slug.size() < 3 || slug.size() > 64) return false;
    for (unsigned char ch : slug)
    {
        if (!(std::isalnum(ch) || ch == '-' || ch == '_')) return false;
    }
    return true;
}

bool IsValidUtf8Text(std::string_view data)
{
    std::size_t i = 0;
    while (i < data.size())
    {
        const unsigned char c = static_cast<unsigned char>(data[i]);
        if (c == 0) return false;
        if (c < 0x80)
        {
            ++i;
        }
        else if ((c & 0xE0) == 0xC0)
        {
            if (i + 1 >= data.size() || (static_cast<unsigned char>(data[i + 1]) & 0xC0) != 0x80) return false;
            i += 2;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            if (i + 2 >= data.size() || (static_cast<unsigned char>(data[i + 1]) & 0xC0) != 0x80 ||
                (static_cast<unsigned char>(data[i + 2]) & 0xC0) != 0x80)
                return false;
            i += 3;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            if (i + 3 >= data.size() || (static_cast<unsigned char>(data[i + 1]) & 0xC0) != 0x80 ||
                (static_cast<unsigned char>(data[i + 2]) & 0xC0) != 0x80 ||
                (static_cast<unsigned char>(data[i + 3]) & 0xC0) != 0x80)
                return false;
            i += 4;
        }
        else
        {
            return false;
        }
    }
    return true;
}

std::string Base64Encode(std::string_view input)
{
    if (input.empty()) return {};
    const std::size_t encoded_len = 4 * ((input.size() + 2) / 3);
    std::string out(encoded_len, '\0');
    const int written = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()),
                                        reinterpret_cast<const unsigned char*>(input.data()),
                                        static_cast<int>(input.size()));
    if (written < 0) return {};
    out.resize(static_cast<std::size_t>(written));
    return out;
}

void ExecSql(sqlite3* db, const char* sql)
{
    char* errmsg = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &errmsg) != SQLITE_OK)
    {
        std::string msg = errmsg ? errmsg : "unknown sqlite error";
        sqlite3_free(errmsg);
        throw std::runtime_error("Webhook 数据库执行失败: " + msg);
    }
}

StmtGuard Prepare(sqlite3* db, const char* sql)
{
    StmtGuard guard;
    if (sqlite3_prepare_v2(db, sql, -1, &guard.stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(std::string("Webhook 数据库语句准备失败: ") + sqlite3_errmsg(db));
    }
    return guard;
}

std::string ColText(sqlite3_stmt* stmt, int col)
{
    const auto* ptr = reinterpret_cast<const char*>(sqlite3_column_text(stmt, col));
    return ptr ? std::string(ptr) : std::string{};
}

nlohmann::json NormalizeHeaders(const nlohmann::json& raw)
{
    nlohmann::json result = nlohmann::json::array();
    if (!raw.is_array()) return result;
    for (const auto& item : raw)
    {
        if (!item.is_object()) continue;
        const auto key = Trim(item.value("key", std::string{}));
        const auto value = item.value("value", std::string{});
        if (key.empty() || key.find('\r') != std::string::npos || key.find('\n') != std::string::npos) continue;
        if (value.find('\r') != std::string::npos || value.find('\n') != std::string::npos) continue;
        result.push_back({{"key", key}, {"value", value}});
    }
    return result;
}

nlohmann::json NormalizeRules(const nlohmann::json& raw)
{
    nlohmann::json result = nlohmann::json::array();
    if (!raw.is_array()) return result;
    for (const auto& item : raw)
    {
        if (!item.is_object()) continue;
        auto id = Trim(item.value("id", std::string{}));
        if (id.empty()) id = "rule-" + GenerateShortSlug();
        auto name = Trim(item.value("name", std::string{}));
        if (name.empty()) name = "未命名规则";
        auto method = ToUpperAscii(Trim(item.value("method", std::string("ANY"))));
        if (method.empty()) method = "ANY";
        auto path_pattern = Trim(item.value("pathPattern", std::string("*")));
        if (path_pattern.empty()) path_pattern = "/";
        int status = item.value("statusCode", 200);
        status = std::clamp(status, 100, 599);
        int delay = item.value("delayMs", 0);
        delay = std::clamp(delay, 0, kMaxDelayMs);
        auto content_type = Trim(item.value("contentType", std::string("application/json; charset=utf-8")));
        if (content_type.empty()) content_type = "application/json; charset=utf-8";

        result.push_back({
            {"id", id},
            {"name", name},
            {"enabled", item.value("enabled", true)},
            {"method", method},
            {"pathPattern", path_pattern},
            {"statusCode", status},
            {"delayMs", delay},
            {"contentType", content_type},
            {"headers", item.contains("headers") ? NormalizeHeaders(item["headers"]) : nlohmann::json::array()},
            {"body", item.value("body", std::string{})},
        });
    }
    return result;
}

std::vector<std::string> SplitPathSegments(std::string_view path)
{
    std::vector<std::string> parts;
    std::size_t i = 0;
    while (i < path.size())
    {
        while (i < path.size() && path[i] == '/') ++i;
        if (i >= path.size()) break;
        const auto next = path.find('/', i);
        if (next == std::string_view::npos)
        {
            parts.emplace_back(path.substr(i));
            break;
        }
        parts.emplace_back(path.substr(i, next - i));
        i = next + 1;
    }
    return parts;
}

nlohmann::json EndpointRowToJson(sqlite3_stmt* stmt, int request_count)
{
    auto def_headers = nlohmann::json::parse(ColText(stmt, 7), nullptr, false);
    if (def_headers.is_discarded() || !def_headers.is_array()) def_headers = nlohmann::json::array();
    auto rules = nlohmann::json::parse(ColText(stmt, 10), nullptr, false);
    if (rules.is_discarded() || !rules.is_array()) rules = nlohmann::json::array();

    return {
        {"id", ColText(stmt, 0)},
        {"name", ColText(stmt, 1)},
        {"slug", ColText(stmt, 2)},
        {"enabled", sqlite3_column_int(stmt, 3) != 0},
        {"corsEnabled", sqlite3_column_int(stmt, 4) != 0},
        {"defaultStatus", sqlite3_column_int(stmt, 5)},
        {"defaultContentType", ColText(stmt, 6)},
        {"defaultHeaders", std::move(def_headers)},
        {"defaultBody", ColText(stmt, 8)},
        {"defaultDelayMs", sqlite3_column_int(stmt, 9)},
        {"rules", std::move(rules)},
        {"maxRequests", sqlite3_column_int(stmt, 11)},
        {"createdAtMs", static_cast<std::int64_t>(sqlite3_column_int64(stmt, 12))},
        {"updatedAtMs", static_cast<std::int64_t>(sqlite3_column_int64(stmt, 13))},
        {"requestCount", request_count},
    };
}

nlohmann::json RequestRowToJson(sqlite3_stmt* stmt)
{
    auto query_params = nlohmann::json::parse(ColText(stmt, 6), nullptr, false);
    if (query_params.is_discarded() || !query_params.is_array()) query_params = nlohmann::json::array();
    auto headers = nlohmann::json::parse(ColText(stmt, 7), nullptr, false);
    if (headers.is_discarded() || !headers.is_array()) headers = nlohmann::json::array();
    auto resp_headers = nlohmann::json::parse(ColText(stmt, 17), nullptr, false);
    if (resp_headers.is_discarded() || !resp_headers.is_array()) resp_headers = nlohmann::json::array();

    return {
        {"id", ColText(stmt, 0)},
        {"endpointId", ColText(stmt, 1)},
        {"method", ColText(stmt, 2)},
        {"path", ColText(stmt, 3)},
        {"subpath", ColText(stmt, 4)},
        {"queryString", ColText(stmt, 5)},
        {"queryParams", std::move(query_params)},
        {"headers", std::move(headers)},
        {"contentType", ColText(stmt, 8)},
        {"body", ColText(stmt, 9)},
        {"bodyIsBase64", sqlite3_column_int(stmt, 10) != 0},
        {"bodySize", static_cast<std::int64_t>(sqlite3_column_int64(stmt, 11))},
        {"clientIp", ColText(stmt, 12)},
        {"matchedRuleId", ColText(stmt, 13)},
        {"matchedRuleName", ColText(stmt, 14)},
        {"responseStatus", sqlite3_column_int(stmt, 15)},
        {"responseDelayMs", sqlite3_column_int(stmt, 16)},
        {"responseHeaders", std::move(resp_headers)},
        {"responseBody", ColText(stmt, 18)},
        {"createdAtMs", static_cast<std::int64_t>(sqlite3_column_int64(stmt, 19))},
    };
}
} // namespace

WebhookService::WebhookService(std::filesystem::path db_path) : db_path_(std::move(db_path))
{
    std::lock_guard lock(mutex_);
    EnsureDatabaseUnlocked();
}

WebhookService::~WebhookService()
{
    std::lock_guard lock(mutex_);
    CloseDatabaseUnlocked();
}

void WebhookService::SetEventCallback(EventCallback callback)
{
    std::lock_guard lock(callback_mutex_);
    event_callback_ = std::move(callback);
}

void WebhookService::EmitEvent(const nlohmann::json& event) const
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

void WebhookService::EnsureDatabaseUnlocked()
{
    if (db_) return;
    std::filesystem::create_directories(db_path_.parent_path());
    if (sqlite3_open(db_path_.string().c_str(), &db_) != SQLITE_OK)
    {
        std::string msg = db_ ? sqlite3_errmsg(db_) : "unknown sqlite error";
        if (db_) sqlite3_close(db_);
        db_ = nullptr;
        throw std::runtime_error("打开 Webhook 数据库失败: " + msg);
    }
    ExecSql(db_, "PRAGMA journal_mode=WAL;");
    ExecSql(db_, "PRAGMA synchronous=NORMAL;");
    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS webhook_endpoints ("
            "id TEXT PRIMARY KEY,"
            "name TEXT NOT NULL,"
            "slug TEXT NOT NULL UNIQUE,"
            "enabled INTEGER NOT NULL DEFAULT 1,"
            "cors_enabled INTEGER NOT NULL DEFAULT 1,"
            "default_status INTEGER NOT NULL DEFAULT 200,"
            "default_content_type TEXT NOT NULL DEFAULT 'application/json; charset=utf-8',"
            "default_headers_json TEXT NOT NULL DEFAULT '[]',"
            "default_body TEXT NOT NULL DEFAULT '{\"ok\":true,\"received\":true}',"
            "default_delay_ms INTEGER NOT NULL DEFAULT 0,"
            "rules_json TEXT NOT NULL DEFAULT '[]',"
            "max_requests INTEGER NOT NULL DEFAULT 200,"
            "created_at_ms INTEGER NOT NULL,"
            "updated_at_ms INTEGER NOT NULL"
            ");");
    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS webhook_requests ("
            "id TEXT PRIMARY KEY,"
            "endpoint_id TEXT NOT NULL,"
            "method TEXT NOT NULL,"
            "path TEXT NOT NULL,"
            "subpath TEXT NOT NULL,"
            "query_string TEXT NOT NULL DEFAULT '',"
            "query_params_json TEXT NOT NULL DEFAULT '[]',"
            "headers_json TEXT NOT NULL DEFAULT '[]',"
            "content_type TEXT NOT NULL DEFAULT '',"
            "body TEXT NOT NULL DEFAULT '',"
            "body_is_base64 INTEGER NOT NULL DEFAULT 0,"
            "body_size INTEGER NOT NULL DEFAULT 0,"
            "client_ip TEXT NOT NULL DEFAULT '',"
            "matched_rule_id TEXT NOT NULL DEFAULT '',"
            "matched_rule_name TEXT NOT NULL DEFAULT '',"
            "response_status INTEGER NOT NULL DEFAULT 200,"
            "response_delay_ms INTEGER NOT NULL DEFAULT 0,"
            "response_headers_json TEXT NOT NULL DEFAULT '[]',"
            "response_body TEXT NOT NULL DEFAULT '',"
            "created_at_ms INTEGER NOT NULL"
            ");");
    ExecSql(db_,
            "CREATE INDEX IF NOT EXISTS idx_webhook_req_ep_time ON webhook_requests(endpoint_id, created_at_ms DESC);");
}

void WebhookService::CloseDatabaseUnlocked()
{
    if (db_)
    {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool WebhookService::MatchPathPattern(const std::string& pattern,
                                      const std::string& subpath,
                                      std::unordered_map<std::string, std::string>* out_params)
{
    if (out_params) out_params->clear();
    const auto trimmed_pat = Trim(pattern);
    if (trimmed_pat.empty() || trimmed_pat == "*" || trimmed_pat == "/*" || trimmed_pat == "/**")
    {
        return true;
    }

    const auto pat_segs = SplitPathSegments(trimmed_pat);
    const auto path_segs = SplitPathSegments(subpath);

    std::unordered_map<std::string, std::string> captured;
    std::size_t pi = 0;
    std::size_t si = 0;

    while (pi < pat_segs.size())
    {
        const auto& p = pat_segs[pi];
        if (p == "**" || (p == "*" && pi + 1 == pat_segs.size()))
        {
            if (out_params) *out_params = std::move(captured);
            return true;
        }
        if (si >= path_segs.size()) return false;

        if (p == "*")
        {
            ++pi;
            ++si;
        }
        else if (p.size() > 1 && p.front() == ':')
        {
            captured[p.substr(1)] = path_segs[si];
            ++pi;
            ++si;
        }
        else if (p == path_segs[si])
        {
            ++pi;
            ++si;
        }
        else
        {
            return false;
        }
    }

    if (si != path_segs.size()) return false;
    if (out_params) *out_params = std::move(captured);
    return true;
}

std::string WebhookService::RenderTemplate(const std::string& tpl,
                                           const IncomingHttpRequest& req,
                                           const std::unordered_map<std::string, std::string>& path_params)
{
    if (tpl.find("{{") == std::string::npos) return tpl;

    std::string out;
    out.reserve(tpl.size() + 64);
    std::size_t pos = 0;
    while (pos < tpl.size())
    {
        const auto open = tpl.find("{{", pos);
        if (open == std::string::npos)
        {
            out.append(tpl, pos, std::string::npos);
            break;
        }
        out.append(tpl, pos, open - pos);
        const auto close = tpl.find("}}", open + 2);
        if (close == std::string::npos)
        {
            out.append(tpl, open, std::string::npos);
            break;
        }
        const auto token = Trim(std::string_view(tpl).substr(open + 2, close - (open + 2)));
        std::string replacement;
        bool matched = true;

        if (token == "method") replacement = req.method;
        else if (token == "path") replacement = req.full_path;
        else if (token == "subpath") replacement = req.subpath.empty() ? "/" : req.subpath;
        else if (token == "clientIp") replacement = req.client_ip;
        else if (token == "timestamp") replacement = std::to_string(NowMs());
        else if (token == "isoTime") replacement = CurrentIsoUtc();
        else if (token == "uuid") replacement = GenerateUuid();
        else if (token.starts_with("param."))
        {
            const auto key = token.substr(6);
            const auto it = path_params.find(key);
            replacement = (it != path_params.end()) ? it->second : "";
        }
        else if (token.starts_with("query."))
        {
            const auto key = token.substr(6);
            for (const auto& [k, v] : req.query_params)
            {
                if (k == key)
                {
                    replacement = v;
                    break;
                }
            }
        }
        else if (token.starts_with("header."))
        {
            const auto key = ToLowerAscii(token.substr(7));
            for (const auto& [k, v] : req.headers)
            {
                if (ToLowerAscii(k) == key)
                {
                    replacement = v;
                    break;
                }
            }
        }
        else
        {
            matched = false;
        }

        if (matched)
        {
            out.append(replacement);
        }
        else
        {
            out.append(tpl, open, (close + 2) - open);
        }
        pos = close + 2;
    }
    return out;
}

nlohmann::json WebhookService::ListEndpoints()
{
    std::lock_guard lock(mutex_);
    EnsureDatabaseUnlocked();

    std::unordered_map<std::string, int> counts;
    {
        const auto cstmt = Prepare(db_, "SELECT endpoint_id, COUNT(*) FROM webhook_requests GROUP BY endpoint_id");
        while (sqlite3_step(cstmt.stmt) == SQLITE_ROW)
        {
            counts[ColText(cstmt.stmt, 0)] = sqlite3_column_int(cstmt.stmt, 1);
        }
    }

    nlohmann::json list = nlohmann::json::array();
    const auto stmt = Prepare(
        db_,
        "SELECT id, name, slug, enabled, cors_enabled, default_status, default_content_type, "
        "default_headers_json, default_body, default_delay_ms, rules_json, max_requests, created_at_ms, updated_at_ms "
        "FROM webhook_endpoints ORDER BY created_at_ms DESC");
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
    {
        const auto id = ColText(stmt.stmt, 0);
        const int cnt = counts.contains(id) ? counts[id] : 0;
        list.push_back(EndpointRowToJson(stmt.stmt, cnt));
    }
    return {{"ok", true}, {"endpoints", std::move(list)}};
}

std::optional<nlohmann::json> WebhookService::GetEndpoint(const std::string& id)
{
    if (id.empty()) return std::nullopt;
    std::lock_guard lock(mutex_);
    EnsureDatabaseUnlocked();

    int cnt = 0;
    {
        const auto cstmt = Prepare(db_, "SELECT COUNT(*) FROM webhook_requests WHERE endpoint_id = ?");
        sqlite3_bind_text(cstmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(cstmt.stmt) == SQLITE_ROW) cnt = sqlite3_column_int(cstmt.stmt, 0);
    }

    const auto stmt = Prepare(
        db_,
        "SELECT id, name, slug, enabled, cors_enabled, default_status, default_content_type, "
        "default_headers_json, default_body, default_delay_ms, rules_json, max_requests, created_at_ms, updated_at_ms "
        "FROM webhook_endpoints WHERE id = ?");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
    return EndpointRowToJson(stmt.stmt, cnt);
}

nlohmann::json WebhookService::CreateEndpoint(const nlohmann::json& payload)
{
    const auto input = payload.is_object() ? payload : nlohmann::json::object();
    std::string name = Trim(input.value("name", std::string{}));
    std::string slug = ToLowerAscii(Trim(input.value("slug", std::string{})));
    if (slug.empty())
    {
        slug = GenerateShortSlug();
    }
    else if (!IsValidSlug(slug))
    {
        throw std::invalid_argument("端点路径 slug 仅支持 3~64 位字母、数字、连字符和下划线。");
    }
    if (name.empty()) name = "Webhook " + slug;

    const bool enabled = input.value("enabled", true);
    const bool cors_enabled = input.value("corsEnabled", true);
    const int default_status = std::clamp(input.value("defaultStatus", 200), 100, 599);
    auto default_ct = Trim(input.value("defaultContentType", std::string("application/json; charset=utf-8")));
    if (default_ct.empty()) default_ct = "application/json; charset=utf-8";
    const auto default_headers =
        input.contains("defaultHeaders") ? NormalizeHeaders(input["defaultHeaders"]) : nlohmann::json::array();
    const auto default_body = input.value(
        "defaultBody",
        std::string("{\n  \"ok\": true,\n  \"method\": \"{{method}}\",\n  \"path\": \"{{subpath}}\",\n  \"time\": \"{{isoTime}}\"\n}"));
    const int default_delay = std::clamp(input.value("defaultDelayMs", 0), 0, kMaxDelayMs);
    const auto rules = input.contains("rules") ? NormalizeRules(input["rules"]) : nlohmann::json::array();
    const int max_requests = std::clamp(input.value("maxRequests", kDefaultMaxRequests), 10, 1000);

    const auto id = "wh-" + GenerateShortSlug();
    const auto now = NowMs();

    nlohmann::json created;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        // Check slug uniqueness
        {
            const auto check = Prepare(db_, "SELECT 1 FROM webhook_endpoints WHERE slug = ?");
            sqlite3_bind_text(check.stmt, 1, slug.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(check.stmt) == SQLITE_ROW)
            {
                throw std::invalid_argument("端点路径 /hook/" + slug + " 已被占用，请更换其他名称。");
            }
        }

        const auto def_headers_str = default_headers.dump();
        const auto rules_str = rules.dump();
        const auto stmt = Prepare(
            db_,
            "INSERT INTO webhook_endpoints "
            "(id, name, slug, enabled, cors_enabled, default_status, default_content_type, default_headers_json, "
            "default_body, default_delay_ms, rules_json, max_requests, created_at_ms, updated_at_ms) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
        sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, slug.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 4, enabled ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 5, cors_enabled ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 6, default_status);
        sqlite3_bind_text(stmt.stmt, 7, default_ct.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 8, def_headers_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 9, default_body.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 10, default_delay);
        sqlite3_bind_text(stmt.stmt, 11, rules_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 12, max_requests);
        sqlite3_bind_int64(stmt.stmt, 13, now);
        sqlite3_bind_int64(stmt.stmt, 14, now);
        if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
        {
            throw std::runtime_error(std::string("创建 Webhook 端点失败: ") + sqlite3_errmsg(db_));
        }

        created = {
            {"id", id},
            {"name", name},
            {"slug", slug},
            {"enabled", enabled},
            {"corsEnabled", cors_enabled},
            {"defaultStatus", default_status},
            {"defaultContentType", default_ct},
            {"defaultHeaders", default_headers},
            {"defaultBody", default_body},
            {"defaultDelayMs", default_delay},
            {"rules", rules},
            {"maxRequests", max_requests},
            {"createdAtMs", now},
            {"updatedAtMs", now},
            {"requestCount", 0},
        };
    }

    EmitEvent({{"type", "endpoint_saved"}, {"endpoint", created}});
    return {{"ok", true}, {"endpoint", std::move(created)}};
}

std::optional<nlohmann::json> WebhookService::UpdateEndpoint(const std::string& id, const nlohmann::json& payload)
{
    if (id.empty() || !payload.is_object()) return std::nullopt;

    nlohmann::json updated;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        int req_count = 0;
        {
            const auto cstmt = Prepare(db_, "SELECT COUNT(*) FROM webhook_requests WHERE endpoint_id = ?");
            sqlite3_bind_text(cstmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(cstmt.stmt) == SQLITE_ROW) req_count = sqlite3_column_int(cstmt.stmt, 0);
        }

        nlohmann::json cur;
        {
            const auto sel = Prepare(
                db_,
                "SELECT id, name, slug, enabled, cors_enabled, default_status, default_content_type, "
                "default_headers_json, default_body, default_delay_ms, rules_json, max_requests, created_at_ms, updated_at_ms "
                "FROM webhook_endpoints WHERE id = ?");
            sqlite3_bind_text(sel.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(sel.stmt) != SQLITE_ROW) return std::nullopt;
            cur = EndpointRowToJson(sel.stmt, req_count);
        }

        std::string name = payload.contains("name") ? Trim(payload.value("name", std::string{})) : cur.value("name", "");
        if (name.empty()) name = cur.value("name", "Webhook");

        std::string slug =
            payload.contains("slug") ? ToLowerAscii(Trim(payload.value("slug", std::string{}))) : cur.value("slug", "");
        if (!IsValidSlug(slug))
        {
            throw std::invalid_argument("端点路径 slug 仅支持 3~64 位字母、数字、连字符和下划线。");
        }
        if (slug != cur.value("slug", ""))
        {
            const auto check = Prepare(db_, "SELECT 1 FROM webhook_endpoints WHERE slug = ? AND id != ?");
            sqlite3_bind_text(check.stmt, 1, slug.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(check.stmt, 2, id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(check.stmt) == SQLITE_ROW)
            {
                throw std::invalid_argument("端点路径 /hook/" + slug + " 已被占用。");
            }
        }

        const bool enabled = payload.contains("enabled") ? payload.value("enabled", true) : cur.value("enabled", true);
        const bool cors =
            payload.contains("corsEnabled") ? payload.value("corsEnabled", true) : cur.value("corsEnabled", true);
        const int def_status = std::clamp(
            payload.contains("defaultStatus") ? payload.value("defaultStatus", 200) : cur.value("defaultStatus", 200),
            100, 599);
        auto def_ct = payload.contains("defaultContentType")
                          ? Trim(payload.value("defaultContentType", std::string{}))
                          : cur.value("defaultContentType", std::string("application/json; charset=utf-8"));
        if (def_ct.empty()) def_ct = "application/json; charset=utf-8";
        const auto def_headers = payload.contains("defaultHeaders") ? NormalizeHeaders(payload["defaultHeaders"])
                                                                    : cur["defaultHeaders"];
        const auto def_body =
            payload.contains("defaultBody") ? payload.value("defaultBody", std::string{}) : cur.value("defaultBody", "");
        const int def_delay = std::clamp(
            payload.contains("defaultDelayMs") ? payload.value("defaultDelayMs", 0) : cur.value("defaultDelayMs", 0),
            0, kMaxDelayMs);
        const auto rules = payload.contains("rules") ? NormalizeRules(payload["rules"]) : cur["rules"];
        const int max_requests = std::clamp(payload.contains("maxRequests") ? payload.value("maxRequests", 200)
                                                                            : cur.value("maxRequests", 200),
                                            10, 1000);
        const auto now = NowMs();

        const auto def_headers_str = def_headers.dump();
        const auto rules_str = rules.dump();

        const auto upd = Prepare(
            db_,
            "UPDATE webhook_endpoints SET name = ?, slug = ?, enabled = ?, cors_enabled = ?, default_status = ?, "
            "default_content_type = ?, default_headers_json = ?, default_body = ?, default_delay_ms = ?, "
            "rules_json = ?, max_requests = ?, updated_at_ms = ? WHERE id = ?");
        sqlite3_bind_text(upd.stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(upd.stmt, 2, slug.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(upd.stmt, 3, enabled ? 1 : 0);
        sqlite3_bind_int(upd.stmt, 4, cors ? 1 : 0);
        sqlite3_bind_int(upd.stmt, 5, def_status);
        sqlite3_bind_text(upd.stmt, 6, def_ct.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(upd.stmt, 7, def_headers_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(upd.stmt, 8, def_body.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(upd.stmt, 9, def_delay);
        sqlite3_bind_text(upd.stmt, 10, rules_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(upd.stmt, 11, max_requests);
        sqlite3_bind_int64(upd.stmt, 12, now);
        sqlite3_bind_text(upd.stmt, 13, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(upd.stmt) != SQLITE_DONE)
        {
            throw std::runtime_error(std::string("更新 Webhook 端点失败: ") + sqlite3_errmsg(db_));
        }

        PruneRequestsUnlocked(id, max_requests);

        updated = {
            {"id", id},
            {"name", name},
            {"slug", slug},
            {"enabled", enabled},
            {"corsEnabled", cors},
            {"defaultStatus", def_status},
            {"defaultContentType", def_ct},
            {"defaultHeaders", def_headers},
            {"defaultBody", def_body},
            {"defaultDelayMs", def_delay},
            {"rules", rules},
            {"maxRequests", max_requests},
            {"createdAtMs", cur["createdAtMs"]},
            {"updatedAtMs", now},
            {"requestCount", std::min(req_count, max_requests)},
        };
    }

    EmitEvent({{"type", "endpoint_saved"}, {"endpoint", updated}});
    return updated;
}

bool WebhookService::DeleteEndpoint(const std::string& id)
{
    if (id.empty()) return false;
    bool deleted = false;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto del_req = Prepare(db_, "DELETE FROM webhook_requests WHERE endpoint_id = ?");
        sqlite3_bind_text(del_req.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del_req.stmt);

        const auto del_ep = Prepare(db_, "DELETE FROM webhook_endpoints WHERE id = ?");
        sqlite3_bind_text(del_ep.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del_ep.stmt);
        deleted = sqlite3_changes(db_) > 0;
    }

    if (deleted)
    {
        EmitEvent({{"type", "endpoint_deleted"}, {"id", id}});
    }
    return deleted;
}

void WebhookService::PruneRequestsUnlocked(const std::string& endpoint_id, int max_requests)
{
    const auto stmt = Prepare(
        db_,
        "DELETE FROM webhook_requests WHERE id IN ("
        "SELECT id FROM webhook_requests WHERE endpoint_id = ? ORDER BY created_at_ms DESC LIMIT -1 OFFSET ?)");
    sqlite3_bind_text(stmt.stmt, 1, endpoint_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.stmt, 2, std::max(10, max_requests));
    sqlite3_step(stmt.stmt);
}

nlohmann::json WebhookService::ListRequests(const std::string& endpoint_id,
                                            const std::string& method_filter,
                                            const std::string& query,
                                            int limit)
{
    limit = std::clamp(limit, 1, 500);
    const auto upper_method = ToUpperAscii(Trim(method_filter));
    const auto lower_q = ToLowerAscii(Trim(query));

    std::lock_guard lock(mutex_);
    EnsureDatabaseUnlocked();

    nlohmann::json items = nlohmann::json::array();
    const auto stmt = Prepare(
        db_,
        "SELECT id, endpoint_id, method, path, subpath, query_string, query_params_json, headers_json, "
        "content_type, body, body_is_base64, body_size, client_ip, matched_rule_id, matched_rule_name, "
        "response_status, response_delay_ms, response_headers_json, response_body, created_at_ms "
        "FROM webhook_requests WHERE endpoint_id = ? ORDER BY created_at_ms DESC LIMIT ?");
    sqlite3_bind_text(stmt.stmt, 1, endpoint_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.stmt, 2, limit);

    while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
    {
        auto item = RequestRowToJson(stmt.stmt);
        if (!upper_method.empty() && upper_method != "ALL" && item.value("method", "") != upper_method)
        {
            continue;
        }
        if (!lower_q.empty())
        {
            const auto hay = ToLowerAscii(item.value("path", "") + " " + item.value("queryString", "") + " " +
                                          item.value("body", "") + " " + item.value("clientIp", "") + " " +
                                          item.value("matchedRuleName", ""));
            if (hay.find(lower_q) == std::string::npos) continue;
        }
        items.push_back(std::move(item));
    }

    return {{"ok", true}, {"requests", std::move(items)}};
}

std::optional<nlohmann::json> WebhookService::GetRequest(const std::string& id)
{
    if (id.empty()) return std::nullopt;
    std::lock_guard lock(mutex_);
    EnsureDatabaseUnlocked();

    const auto stmt = Prepare(
        db_,
        "SELECT id, endpoint_id, method, path, subpath, query_string, query_params_json, headers_json, "
        "content_type, body, body_is_base64, body_size, client_ip, matched_rule_id, matched_rule_name, "
        "response_status, response_delay_ms, response_headers_json, response_body, created_at_ms "
        "FROM webhook_requests WHERE id = ?");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
    return RequestRowToJson(stmt.stmt);
}

bool WebhookService::DeleteRequest(const std::string& id)
{
    if (id.empty()) return false;
    std::string endpoint_id;
    bool deleted = false;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        {
            const auto sel = Prepare(db_, "SELECT endpoint_id FROM webhook_requests WHERE id = ?");
            sqlite3_bind_text(sel.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(sel.stmt) != SQLITE_ROW) return false;
            endpoint_id = ColText(sel.stmt, 0);
        }

        const auto del = Prepare(db_, "DELETE FROM webhook_requests WHERE id = ?");
        sqlite3_bind_text(del.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del.stmt);
        deleted = sqlite3_changes(db_) > 0;
    }

    if (deleted)
    {
        EmitEvent({{"type", "request_deleted"}, {"id", id}, {"endpointId", endpoint_id}});
    }
    return deleted;
}

int WebhookService::ClearRequests(const std::string& endpoint_id)
{
    if (endpoint_id.empty()) return 0;
    int removed = 0;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto del = Prepare(db_, "DELETE FROM webhook_requests WHERE endpoint_id = ?");
        sqlite3_bind_text(del.stmt, 1, endpoint_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del.stmt);
        removed = sqlite3_changes(db_);
    }

    if (removed > 0)
    {
        EmitEvent({{"type", "requests_cleared"}, {"endpointId", endpoint_id}, {"removed", removed}});
    }
    return removed;
}

MockDispatchResult WebhookService::HandleIncomingRequest(const IncomingHttpRequest& req)
{
    MockDispatchResult dispatch;
    const auto slug = ToLowerAscii(Trim(req.slug));
    nlohmann::json captured_json;
    std::string endpoint_id;

    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        nlohmann::json ep;
        {
            const auto sel = Prepare(
                db_,
                "SELECT id, name, slug, enabled, cors_enabled, default_status, default_content_type, "
                "default_headers_json, default_body, default_delay_ms, rules_json, max_requests, created_at_ms, updated_at_ms "
                "FROM webhook_endpoints WHERE slug = ?");
            sqlite3_bind_text(sel.stmt, 1, slug.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(sel.stmt) != SQLITE_ROW)
            {
                dispatch.endpoint_found = false;
                dispatch.status_code = 404;
                dispatch.body = R"({"ok":false,"message":"Webhook endpoint not found"})";
                return dispatch;
            }
            ep = EndpointRowToJson(sel.stmt, 0);
        }

        dispatch.endpoint_found = true;
        dispatch.endpoint_enabled = ep.value("enabled", true);
        dispatch.cors_enabled = ep.value("corsEnabled", true);
        endpoint_id = ep.value("id", "");

        if (!dispatch.endpoint_enabled)
        {
            dispatch.status_code = 503;
            dispatch.body = R"({"ok":false,"message":"Webhook endpoint is paused"})";
            return dispatch;
        }

        const auto upper_method = ToUpperAscii(req.method);
        std::string matched_rule_id;
        std::string matched_rule_name;
        std::unordered_map<std::string, std::string> path_params;

        int status_code = ep.value("defaultStatus", 200);
        int delay_ms = ep.value("defaultDelayMs", 0);
        std::string content_type = ep.value("defaultContentType", std::string("application/json; charset=utf-8"));
        nlohmann::json resp_headers_json = ep["defaultHeaders"];
        std::string raw_resp_body = ep.value("defaultBody", std::string{});

        bool rule_matched = false;
        if (ep.contains("rules") && ep["rules"].is_array())
        {
            for (const auto& rule : ep["rules"])
            {
                if (!rule.is_object() || !rule.value("enabled", true)) continue;
                const auto rule_method = ToUpperAscii(rule.value("method", std::string("ANY")));
                if (rule_method != "ANY" && rule_method != upper_method) continue;
                std::unordered_map<std::string, std::string> candidate_params;
                if (MatchPathPattern(rule.value("pathPattern", std::string("*")), req.subpath, &candidate_params))
                {
                    rule_matched = true;
                    matched_rule_id = rule.value("id", "");
                    matched_rule_name = rule.value("name", "");
                    path_params = std::move(candidate_params);
                    status_code = rule.value("statusCode", 200);
                    delay_ms = rule.value("delayMs", 0);
                    content_type = rule.value("contentType", std::string("application/json; charset=utf-8"));
                    resp_headers_json = rule.contains("headers") ? rule["headers"] : nlohmann::json::array();
                    raw_resp_body = rule.value("body", std::string{});
                    break;
                }
            }
        }

        // Handle CORS preflight automatically if CORS is enabled and no explicit OPTIONS rule matched
        if (!rule_matched && dispatch.cors_enabled && upper_method == "OPTIONS")
        {
            status_code = 204;
            delay_ms = 0;
            raw_resp_body.clear();
            matched_rule_name = "CORS Preflight";
        }

        const auto rendered_body = RenderTemplate(raw_resp_body, req, path_params);

        dispatch.status_code = status_code;
        dispatch.delay_ms = delay_ms;
        dispatch.content_type = content_type;
        dispatch.body = rendered_body;

        nlohmann::json effective_resp_headers = nlohmann::json::array();
        if (resp_headers_json.is_array())
        {
            for (const auto& h : resp_headers_json)
            {
                if (!h.is_object()) continue;
                const auto k = h.value("key", "");
                const auto v = RenderTemplate(h.value("value", ""), req, path_params);
                if (!k.empty())
                {
                    dispatch.headers.emplace_back(k, v);
                    effective_resp_headers.push_back({{"key", k}, {"value", v}});
                }
            }
        }

        // Persist captured request
        const auto req_id = "req-" + GenerateShortSlug();
        dispatch.request_id = req_id;
        const auto now = NowMs();

        const auto body_size = static_cast<std::int64_t>(req.body.size());
        std::string stored_body = req.body.size() > kMaxCapturedBodyBytes ? req.body.substr(0, kMaxCapturedBodyBytes) : req.body;
        bool is_base64 = false;
        if (!stored_body.empty() && !IsValidUtf8Text(stored_body))
        {
            stored_body = Base64Encode(stored_body);
            is_base64 = true;
        }

        nlohmann::json query_json = nlohmann::json::array();
        for (const auto& [k, v] : req.query_params)
        {
            query_json.push_back({{"key", k}, {"value", v}});
        }
        nlohmann::json headers_json = nlohmann::json::array();
        for (const auto& [k, v] : req.headers)
        {
            headers_json.push_back({{"key", k}, {"value", v}});
        }

        const auto query_str = query_json.dump();
        const auto headers_str = headers_json.dump();
        const auto resp_headers_str = effective_resp_headers.dump();

        const auto ins = Prepare(
            db_,
            "INSERT INTO webhook_requests "
            "(id, endpoint_id, method, path, subpath, query_string, query_params_json, headers_json, content_type, "
            "body, body_is_base64, body_size, client_ip, matched_rule_id, matched_rule_name, response_status, "
            "response_delay_ms, response_headers_json, response_body, created_at_ms) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
        sqlite3_bind_text(ins.stmt, 1, req_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 2, endpoint_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 3, upper_method.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 4, req.full_path.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 5, req.subpath.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 6, req.query_string.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 7, query_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 8, headers_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 9, req.content_type.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 10, stored_body.c_str(), static_cast<int>(stored_body.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int(ins.stmt, 11, is_base64 ? 1 : 0);
        sqlite3_bind_int64(ins.stmt, 12, body_size);
        sqlite3_bind_text(ins.stmt, 13, req.client_ip.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 14, matched_rule_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 15, matched_rule_name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(ins.stmt, 16, status_code);
        sqlite3_bind_int(ins.stmt, 17, delay_ms);
        sqlite3_bind_text(ins.stmt, 18, resp_headers_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 19, rendered_body.c_str(), static_cast<int>(rendered_body.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(ins.stmt, 20, now);
        sqlite3_step(ins.stmt);

        PruneRequestsUnlocked(endpoint_id, ep.value("maxRequests", kDefaultMaxRequests));

        captured_json = {
            {"id", req_id},
            {"endpointId", endpoint_id},
            {"method", upper_method},
            {"path", req.full_path},
            {"subpath", req.subpath},
            {"queryString", req.query_string},
            {"queryParams", std::move(query_json)},
            {"headers", std::move(headers_json)},
            {"contentType", req.content_type},
            {"body", std::move(stored_body)},
            {"bodyIsBase64", is_base64},
            {"bodySize", body_size},
            {"clientIp", req.client_ip},
            {"matchedRuleId", matched_rule_id},
            {"matchedRuleName", matched_rule_name},
            {"responseStatus", status_code},
            {"responseDelayMs", delay_ms},
            {"responseHeaders", std::move(effective_resp_headers)},
            {"responseBody", rendered_body},
            {"createdAtMs", now},
        };
    }

    EmitEvent({{"type", "captured"}, {"endpointId", endpoint_id}, {"request", std::move(captured_json)}});
    return dispatch;
}
} // namespace spacestation::webhook
