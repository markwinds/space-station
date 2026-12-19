#include "netdebug/http_debug_service.hpp"

#include "logging/logger.hpp"

#include <curl/curl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unordered_set>

namespace spacestation::netdebug
{
namespace
{
constexpr int kMaxConcurrentWorkers = 16;
constexpr std::size_t kMaxResponseBodyBytes = 10ULL * 1024ULL * 1024ULL; // 10 MB
constexpr std::size_t kMaxHistoryBodyPreviewBytes = 128ULL * 1024ULL;  // 128 KB
constexpr int kDefaultHistoryRetention = 100;
constexpr int kDefaultTimeoutMs = 30000;
constexpr int kMinTimeoutMs = 1000;
constexpr int kMaxTimeoutMs = 300000;

void EnsureCurlInitialized()
{
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

struct SqliteStmtGuard
{
    sqlite3_stmt* stmt{nullptr};
    ~SqliteStmtGuard()
    {
        if (stmt) sqlite3_finalize(stmt);
    }
};

struct CurlEasyGuard
{
    CURL* handle{nullptr};
    ~CurlEasyGuard()
    {
        if (handle) curl_easy_cleanup(handle);
    }
};

struct CurlSlistGuard
{
    curl_slist* list{nullptr};
    ~CurlSlistGuard()
    {
        if (list) curl_slist_free_all(list);
    }
    void Append(const std::string& header) { list = curl_slist_append(list, header.c_str()); }
};

struct CurlMimeGuard
{
    curl_mime* mime{nullptr};
    ~CurlMimeGuard()
    {
        if (mime) curl_mime_free(mime);
    }
};

std::string NowIsoUtc()
{
    const auto now = std::chrono::system_clock::now();
    const auto time_t_now = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm{};
#ifdef _WIN32
    gmtime_s(&utc_tm, &time_t_now);
#else
    gmtime_r(&time_t_now, &utc_tm);
#endif
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    std::ostringstream oss;
    oss << std::put_time(&utc_tm, "%Y-%m-%dT%H:%M:%S") << '.' << std::setw(3) << std::setfill('0') << ms << 'Z';
    return oss.str();
}

std::string GenerateUuid()
{
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        std::random_device rd;
        for (auto& b : bytes) b = static_cast<unsigned char>(rd() & 0xFF);
    }
    bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0F) | 0x40);
    bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3F) | 0x80);
    char buf[37];
    std::snprintf(buf, sizeof(buf),
                  "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7], bytes[8], bytes[9],
                  bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
    return std::string(buf);
}

std::string Trim(std::string_view input)
{
    std::size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) ++start;
    std::size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) --end;
    return std::string(input.substr(start, end - start));
}

std::string ToLower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string ToUpper(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return value;
}

std::string Base64Encode(const std::string& input)
{
    if (input.empty()) return {};
    const std::size_t out_len = 4 * ((input.size() + 2) / 3);
    std::string out(out_len, '\0');
    const int written = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()),
                                        reinterpret_cast<const unsigned char*>(input.data()),
                                        static_cast<int>(input.size()));
    if (written < 0) return {};
    out.resize(static_cast<std::size_t>(written));
    return out;
}

std::string UrlEncodeComponent(const std::string& input)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 3 / 2);
    for (unsigned char c : input)
    {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
        {
            out.push_back(static_cast<char>(c));
        }
        else
        {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

bool IsValidUtf8(const std::string& data)
{
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
    const std::size_t len = data.size();
    std::size_t i = 0;
    while (i < len)
    {
        const unsigned char c = bytes[i];
        if (c == 0) return false; // NUL byte indicates binary
        if (c <= 0x7F)
        {
            ++i;
        }
        else if ((c & 0xE0) == 0xC0)
        {
            if (i + 1 >= len || (bytes[i + 1] & 0xC0) != 0x80) return false;
            const unsigned int cp = ((c & 0x1F) << 6) | (bytes[i + 1] & 0x3F);
            if (cp < 0x80) return false;
            i += 2;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            if (i + 2 >= len || (bytes[i + 1] & 0xC0) != 0x80 || (bytes[i + 2] & 0xC0) != 0x80) return false;
            const unsigned int cp = ((c & 0x0F) << 12) | ((bytes[i + 1] & 0x3F) << 6) | (bytes[i + 2] & 0x3F);
            if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
            i += 3;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            if (i + 3 >= len || (bytes[i + 1] & 0xC0) != 0x80 || (bytes[i + 2] & 0xC0) != 0x80 ||
                (bytes[i + 3] & 0xC0) != 0x80)
                return false;
            const unsigned int cp = ((c & 0x07) << 18) | ((bytes[i + 1] & 0x3F) << 12) |
                                    ((bytes[i + 2] & 0x3F) << 6) | (bytes[i + 3] & 0x3F);
            if (cp < 0x10000 || cp > 0x10FFFF) return false;
            i += 4;
        }
        else
        {
            return false;
        }
    }
    return true;
}

bool IsBinaryContentType(const std::string& content_type_lower)
{
    if (content_type_lower.empty()) return false;
    if (content_type_lower.starts_with("image/") || content_type_lower.starts_with("audio/") ||
        content_type_lower.starts_with("video/") || content_type_lower.starts_with("font/"))
    {
        return content_type_lower.find("svg") == std::string::npos;
    }
    static constexpr std::array<std::string_view, 9> kBinaryMarkers = {
        "application/octet-stream",
        "application/pdf",
        "application/zip",
        "application/gzip",
        "application/x-tar",
        "application/wasm",
        "application/protobuf",
        "application/vnd.ms-",
        "application/vnd.openxmlformats-",
    };
    for (const auto marker : kBinaryMarkers)
    {
        if (content_type_lower.find(marker) != std::string::npos) return true;
    }
    return false;
}

std::string HttpVersionName(long version)
{
    switch (version)
    {
    case CURL_HTTP_VERSION_1_0:
        return "HTTP/1.0";
    case CURL_HTTP_VERSION_1_1:
        return "HTTP/1.1";
    case CURL_HTTP_VERSION_2_0:
        return "HTTP/2";
#ifdef CURL_HTTP_VERSION_3
    case CURL_HTTP_VERSION_3:
        return "HTTP/3";
#endif
    default:
        return "HTTP";
    }
}

std::string JsonString(const nlohmann::json& j, const char* key, const std::string& fallback = {})
{
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    if (it != j.end() && it->is_string()) return it->get<std::string>();
    return fallback;
}

bool JsonBool(const nlohmann::json& j, const char* key, bool fallback)
{
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    if (it != j.end() && it->is_boolean()) return it->get<bool>();
    return fallback;
}

int JsonInt(const nlohmann::json& j, const char* key, int fallback)
{
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    if (it != j.end() && it->is_number_integer()) return it->get<int>();
    return fallback;
}

std::string TruncateUtf8(const std::string& text, std::size_t max_bytes)
{
    if (text.size() <= max_bytes) return text;
    std::size_t end = max_bytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U)
    {
        --end;
    }
    return text.substr(0, end);
}

std::string NormalizeUrlScheme(std::string url)
{
    url = Trim(url);
    if (url.empty()) return url;
    if (url.find("://") == std::string::npos)
    {
        return "http://" + url;
    }
    return url;
}

void ExecSql(sqlite3* db, const char* sql)
{
    char* errmsg = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &errmsg) != SQLITE_OK)
    {
        std::string err = errmsg ? errmsg : "unknown sqlite error";
        sqlite3_free(errmsg);
        throw std::runtime_error("SQLite 执行失败: " + err);
    }
}

SqliteStmtGuard Prepare(sqlite3* db, const char* sql)
{
    SqliteStmtGuard guard;
    if (sqlite3_prepare_v2(db, sql, -1, &guard.stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(std::string("SQLite 语句准备失败: ") + sqlite3_errmsg(db));
    }
    return guard;
}

std::string ColumnText(sqlite3_stmt* stmt, int col)
{
    const auto* ptr = reinterpret_cast<const char*>(sqlite3_column_text(stmt, col));
    return ptr ? std::string(ptr) : std::string{};
}

struct HeaderBlock
{
    int status_code{0};
    std::string status_text;
    std::string http_version;
    std::vector<std::pair<std::string, std::string>> headers;
};

struct TransferState
{
    std::vector<HeaderBlock> header_blocks;
    std::string body;
    std::size_t total_received_bytes{0};
    bool truncated{false};
    std::shared_ptr<std::atomic<bool>> cancel_flag;
    bool cancelled{false};
};

std::size_t HeaderCallback(char* buffer, std::size_t size, std::size_t nitems, void* userdata)
{
    const std::size_t total = size * nitems;
    auto* state = static_cast<TransferState*>(userdata);
    if (!state || total == 0) return total;

    std::string line(buffer, total);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
    {
        line.pop_back();
    }
    if (line.empty()) return total;

    if (line.starts_with("HTTP/"))
    {
        HeaderBlock block;
        const auto sp1 = line.find(' ');
        if (sp1 != std::string::npos)
        {
            block.http_version = line.substr(0, sp1);
            const auto rest = Trim(std::string_view(line).substr(sp1 + 1));
            const auto sp2 = rest.find(' ');
            const auto code_str = (sp2 == std::string::npos) ? rest : rest.substr(0, sp2);
            try
            {
                block.status_code = std::stoi(code_str);
            }
            catch (...)
            {
                block.status_code = 0;
            }
            if (sp2 != std::string::npos)
            {
                block.status_text = Trim(std::string_view(rest).substr(sp2 + 1));
            }
        }
        state->header_blocks.push_back(std::move(block));
        return total;
    }

    if (state->header_blocks.empty())
    {
        state->header_blocks.emplace_back();
    }
    const auto colon = line.find(':');
    if (colon != std::string::npos)
    {
        auto key = Trim(std::string_view(line).substr(0, colon));
        auto value = Trim(std::string_view(line).substr(colon + 1));
        if (!key.empty())
        {
            state->header_blocks.back().headers.emplace_back(std::move(key), std::move(value));
        }
    }
    return total;
}

std::size_t WriteCallback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata)
{
    const std::size_t total = size * nmemb;
    auto* state = static_cast<TransferState*>(userdata);
    if (!state) return 0;
    if (state->cancel_flag && state->cancel_flag->load())
    {
        state->cancelled = true;
        return 0;
    }
    state->total_received_bytes += total;
    if (state->body.size() >= kMaxResponseBodyBytes)
    {
        state->truncated = true;
        return 0; // Abort download cleanly to avoid OOM on giant files
    }
    const std::size_t remaining = kMaxResponseBodyBytes - state->body.size();
    if (total > remaining)
    {
        state->body.append(ptr, remaining);
        state->truncated = true;
        return 0;
    }
    state->body.append(ptr, total);
    return total;
}

int ProgressCallback(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    auto* state = static_cast<TransferState*>(clientp);
    if (state && state->cancel_flag && state->cancel_flag->load())
    {
        state->cancelled = true;
        return 1; // Non-zero aborts curl transfer
    }
    return 0;
}

double MicrosecondsToMs(curl_off_t us)
{
    if (us <= 0) return 0.0;
    return std::round(static_cast<double>(us) / 10.0) / 100.0; // 2 decimal places
}
} // namespace

HttpDebugService::HttpDebugService(std::filesystem::path db_path) : db_path_(std::move(db_path))
{
    EnsureCurlInitialized();
}

HttpDebugService::~HttpDebugService()
{
    shutting_down_.store(true);
    {
        std::lock_guard<std::mutex> lock(inflight_mutex_);
        for (auto& [id, flag] : inflight_cancels_)
        {
            if (flag) flag->store(true);
        }
    }
    {
        std::unique_lock<std::mutex> lock(workers_mutex_);
        workers_cv_.wait(lock, [this] { return active_workers_ == 0; });
    }
    std::lock_guard<std::mutex> lock(db_mutex_);
    CloseDatabaseUnlocked();
}

bool HttpDebugService::RunAsync(std::function<void()> work)
{
    {
        std::lock_guard<std::mutex> lock(workers_mutex_);
        if (shutting_down_.load() || active_workers_ >= kMaxConcurrentWorkers)
        {
            return false;
        }
        ++active_workers_;
    }

    try
    {
        std::thread([this, task = std::move(work)]() {
            struct Guard
            {
                HttpDebugService* self;
                ~Guard()
                {
                    std::lock_guard<std::mutex> lock(self->workers_mutex_);
                    --self->active_workers_;
                    self->workers_cv_.notify_all();
                }
            } guard{this};

            try
            {
                task();
            }
            catch (const std::exception& err)
            {
                const std::string msg = std::string("HttpDebugService worker error: ") + err.what();
                logE(msg.c_str());
            }
            catch (...)
            {
                logE("HttpDebugService worker unknown error");
            }
        }).detach();
    }
    catch (...)
    {
        std::lock_guard<std::mutex> lock(workers_mutex_);
        --active_workers_;
        workers_cv_.notify_all();
        return false;
    }
    return true;
}

void HttpDebugService::EnsureDatabaseUnlocked()
{
    if (db_) return;
    if (db_path_.has_parent_path())
    {
        std::filesystem::create_directories(db_path_.parent_path());
    }
    if (sqlite3_open_v2(db_path_.string().c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) !=
        SQLITE_OK)
    {
        std::string msg = db_ ? sqlite3_errmsg(db_) : "unknown error";
        if (db_)
        {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        throw std::runtime_error("打开网络调试数据库失败: " + msg);
    }

    ExecSql(db_, "PRAGMA journal_mode=WAL;");
    ExecSql(db_, "PRAGMA synchronous=NORMAL;");
    ExecSql(db_, "PRAGMA busy_timeout=5000;");

    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS collections ("
            "id TEXT PRIMARY KEY,"
            "name TEXT NOT NULL,"
            "parent_id TEXT NOT NULL DEFAULT '',"
            "sort_order INTEGER NOT NULL DEFAULT 0,"
            "created_at TEXT NOT NULL,"
            "updated_at TEXT NOT NULL"
            ");");

    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS requests ("
            "id TEXT PRIMARY KEY,"
            "collection_id TEXT NOT NULL DEFAULT '',"
            "name TEXT NOT NULL,"
            "method TEXT NOT NULL DEFAULT 'GET',"
            "url TEXT NOT NULL DEFAULT '',"
            "payload_json TEXT NOT NULL,"
            "sort_order INTEGER NOT NULL DEFAULT 0,"
            "created_at TEXT NOT NULL,"
            "updated_at TEXT NOT NULL"
            ");");

    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS environments ("
            "id TEXT PRIMARY KEY,"
            "name TEXT NOT NULL,"
            "is_global INTEGER NOT NULL DEFAULT 0,"
            "variables_json TEXT NOT NULL,"
            "created_at TEXT NOT NULL,"
            "updated_at TEXT NOT NULL"
            ");");

    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS history ("
            "id TEXT PRIMARY KEY,"
            "method TEXT NOT NULL,"
            "url TEXT NOT NULL,"
            "status_code INTEGER NOT NULL DEFAULT 0,"
            "duration_ms REAL NOT NULL DEFAULT 0,"
            "response_size INTEGER NOT NULL DEFAULT 0,"
            "error TEXT NOT NULL DEFAULT '',"
            "request_json TEXT NOT NULL,"
            "response_summary_json TEXT NOT NULL,"
            "created_at TEXT NOT NULL"
            ");");

    ExecSql(db_, "CREATE INDEX IF NOT EXISTS idx_history_created ON history(created_at DESC);");
    ExecSql(db_, "CREATE INDEX IF NOT EXISTS idx_requests_collection ON requests(collection_id);");

    // Ensure a default Global environment exists
    const auto check = Prepare(db_, "SELECT COUNT(*) FROM environments WHERE is_global = 1");
    int count = 0;
    if (sqlite3_step(check.stmt) == SQLITE_ROW)
    {
        count = sqlite3_column_int(check.stmt, 0);
    }
    if (count == 0)
    {
        const auto now = NowIsoUtc();
        const auto insert = Prepare(db_,
                                    "INSERT INTO environments (id, name, is_global, variables_json, created_at, updated_at) "
                                    "VALUES ('global', '全局变量', 1, '[]', ?, ?)");
        sqlite3_bind_text(insert.stmt, 1, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert.stmt, 2, now.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(insert.stmt);
    }
}

void HttpDebugService::CloseDatabaseUnlocked()
{
    if (db_)
    {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

std::string HttpDebugService::SubstituteVariables(const std::string& input,
                                                  const std::unordered_map<std::string, std::string>& vars)
{
    if (input.find("{{") == std::string::npos) return input;

    std::string out;
    out.reserve(input.size());
    std::size_t pos = 0;
    while (pos < input.size())
    {
        const auto open = input.find("{{", pos);
        if (open == std::string::npos)
        {
            out.append(input, pos, std::string::npos);
            break;
        }
        out.append(input, pos, open - pos);
        const auto close = input.find("}}", open + 2);
        if (close == std::string::npos)
        {
            out.append(input, open, std::string::npos);
            break;
        }
        const auto raw_key = Trim(std::string_view(input).substr(open + 2, close - (open + 2)));
        if (raw_key == "$timestamp")
        {
            const auto sec = std::chrono::duration_cast<std::chrono::seconds>(
                                 std::chrono::system_clock::now().time_since_epoch())
                                 .count();
            out.append(std::to_string(sec));
        }
        else if (raw_key == "$isoTimestamp")
        {
            out.append(NowIsoUtc());
        }
        else if (raw_key == "$uuid")
        {
            out.append(GenerateUuid());
        }
        else if (raw_key == "$randomInt")
        {
            static thread_local std::mt19937 rng(std::random_device{}());
            std::uniform_int_distribution<int> dist(0, 1000);
            out.append(std::to_string(dist(rng)));
        }
        else if (const auto it = vars.find(raw_key); it != vars.end())
        {
            out.append(it->second);
        }
        else
        {
            // Keep unresolved placeholder intact so user can spot typos
            out.append(input, open, close + 2 - open);
        }
        pos = close + 2;
    }
    return out;
}

nlohmann::json HttpDebugService::ParseSetCookieHeader(const std::string& header_value)
{
    nlohmann::json cookie = {
        {"name", ""},
        {"value", ""},
        {"domain", ""},
        {"path", ""},
        {"expires", ""},
        {"maxAge", ""},
        {"sameSite", ""},
        {"httpOnly", false},
        {"secure", false},
        {"raw", header_value},
    };

    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= header_value.size())
    {
        const auto semi = header_value.find(';', start);
        if (semi == std::string::npos)
        {
            parts.push_back(Trim(std::string_view(header_value).substr(start)));
            break;
        }
        parts.push_back(Trim(std::string_view(header_value).substr(start, semi - start)));
        start = semi + 1;
    }

    if (parts.empty()) return cookie;

    const auto eq0 = parts[0].find('=');
    if (eq0 != std::string::npos)
    {
        cookie["name"] = Trim(std::string_view(parts[0]).substr(0, eq0));
        cookie["value"] = Trim(std::string_view(parts[0]).substr(eq0 + 1));
    }
    else
    {
        cookie["name"] = parts[0];
    }

    for (std::size_t i = 1; i < parts.size(); ++i)
    {
        const auto& part = parts[i];
        if (part.empty()) continue;
        const auto eq = part.find('=');
        const auto attr_name = ToLower(Trim(eq == std::string::npos ? std::string_view(part) : std::string_view(part).substr(0, eq)));
        const auto attr_val = eq == std::string::npos ? std::string{} : Trim(std::string_view(part).substr(eq + 1));

        if (attr_name == "domain") cookie["domain"] = attr_val;
        else if (attr_name == "path") cookie["path"] = attr_val;
        else if (attr_name == "expires") cookie["expires"] = attr_val;
        else if (attr_name == "max-age") cookie["maxAge"] = attr_val;
        else if (attr_name == "samesite") cookie["sameSite"] = attr_val;
        else if (attr_name == "httponly") cookie["httpOnly"] = true;
        else if (attr_name == "secure") cookie["secure"] = true;
    }
    return cookie;
}

std::unordered_map<std::string, std::string> HttpDebugService::ResolveVariablesMap(
    const std::string& environment_id,
    const nlohmann::json& inline_overrides)
{
    std::unordered_map<std::string, std::string> vars;
    auto load_env_vars = [&](const std::string& json_str) {
        const auto parsed = nlohmann::json::parse(json_str, nullptr, false);
        if (!parsed.is_array()) return;
        for (const auto& item : parsed)
        {
            if (!item.is_object()) continue;
            if (!JsonBool(item, "enabled", true)) continue;
            const auto key = Trim(JsonString(item, "key"));
            if (key.empty()) continue;
            vars[key] = JsonString(item, "value");
        }
    };

    {
        std::lock_guard<std::mutex> lock(db_mutex_);
        EnsureDatabaseUnlocked();

        // 1. Load Global variables first
        const auto global_stmt = Prepare(db_, "SELECT variables_json FROM environments WHERE is_global = 1");
        while (sqlite3_step(global_stmt.stmt) == SQLITE_ROW)
        {
            load_env_vars(ColumnText(global_stmt.stmt, 0));
        }

        // 2. Overlay selected environment variables
        if (!environment_id.empty() && environment_id != "global")
        {
            const auto env_stmt = Prepare(db_, "SELECT variables_json FROM environments WHERE id = ?");
            sqlite3_bind_text(env_stmt.stmt, 1, environment_id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(env_stmt.stmt) == SQLITE_ROW)
            {
                load_env_vars(ColumnText(env_stmt.stmt, 0));
            }
        }
    }

    // 3. Overlay inline overrides if passed
    if (inline_overrides.is_object())
    {
        for (const auto& [k, v] : inline_overrides.items())
        {
            if (v.is_string()) vars[k] = v.get<std::string>();
        }
    }
    return vars;
}

bool HttpDebugService::CancelRequest(const std::string& request_id)
{
    if (request_id.empty()) return false;
    std::lock_guard<std::mutex> lock(inflight_mutex_);
    const auto it = inflight_cancels_.find(request_id);
    if (it == inflight_cancels_.end()) return false;
    if (it->second) it->second->store(true);
    return true;
}

nlohmann::json HttpDebugService::ExecuteRequest(const nlohmann::json& request_payload,
                                                const std::vector<UploadedFilePart>& files)
{
    const auto request_id = JsonString(request_payload, "requestId", GenerateUuid());
    const auto env_id = JsonString(request_payload, "environmentId");
    const bool save_history = JsonBool(request_payload, "saveHistory", true);
    const auto inline_vars = request_payload.contains("variables") ? request_payload["variables"] : nlohmann::json::object();

    const auto vars = ResolveVariablesMap(env_id, inline_vars);
    auto sub = [&](const std::string& s) { return SubstituteVariables(s, vars); };

    const auto method = ToUpper(Trim(JsonString(request_payload, "method", "GET")));
    if (method.empty())
    {
        return {{"ok", false}, {"error", "请求方法不能为空。"}, {"requestId", request_id}};
    }

    std::string raw_url = sub(JsonString(request_payload, "url"));
    raw_url = NormalizeUrlScheme(raw_url);
    if (raw_url.empty())
    {
        return {{"ok", false}, {"error", "请求 URL 不能为空。"}, {"requestId", request_id}};
    }

    // Collect query params if explicitly provided
    std::vector<std::pair<std::string, std::string>> query_params;
    const bool has_params_array = request_payload.contains("params") && request_payload["params"].is_array() &&
                                  !request_payload["params"].empty();
    if (has_params_array)
    {
        for (const auto& item : request_payload["params"])
        {
            if (!item.is_object() || !JsonBool(item, "enabled", true)) continue;
            const auto k = sub(JsonString(item, "key"));
            const auto v = sub(JsonString(item, "value"));
            if (k.empty() && v.empty()) continue;
            query_params.emplace_back(k, v);
        }
    }

    // Headers
    std::vector<std::pair<std::string, std::string>> req_headers;
    std::unordered_set<std::string> lower_header_names;
    auto add_header = [&](const std::string& key, const std::string& value, bool only_if_absent = false) {
        const auto trimmed_key = Trim(key);
        if (trimmed_key.empty()) return;
        const auto lower = ToLower(trimmed_key);
        if (only_if_absent && lower_header_names.count(lower) > 0) return;
        req_headers.emplace_back(trimmed_key, value);
        lower_header_names.insert(lower);
    };

    if (request_payload.contains("headers") && request_payload["headers"].is_array())
    {
        for (const auto& item : request_payload["headers"])
        {
            if (!item.is_object() || !JsonBool(item, "enabled", true)) continue;
            add_header(sub(JsonString(item, "key")), sub(JsonString(item, "value")));
        }
    }

    // Auth injection
    if (request_payload.contains("auth") && request_payload["auth"].is_object())
    {
        const auto& auth = request_payload["auth"];
        const auto auth_type = ToLower(JsonString(auth, "type", "none"));
        if (auth_type == "bearer")
        {
            const auto token = sub(JsonString(auth, "token"));
            if (!token.empty()) add_header("Authorization", "Bearer " + token, true);
        }
        else if (auth_type == "basic")
        {
            const auto username = sub(JsonString(auth, "username"));
            const auto password = sub(JsonString(auth, "password"));
            if (!username.empty() || !password.empty())
            {
                add_header("Authorization", "Basic " + Base64Encode(username + ":" + password), true);
            }
        }
        else if (auth_type == "apikey")
        {
            const auto key_name = Trim(sub(JsonString(auth, "apiKeyName")));
            const auto key_val = sub(JsonString(auth, "apiKeyValue"));
            const auto add_to = ToLower(JsonString(auth, "apiKeyIn", "header"));
            if (!key_name.empty())
            {
                if (add_to == "query")
                {
                    query_params.emplace_back(key_name, key_val);
                }
                else
                {
                    add_header(key_name, key_val, true);
                }
            }
        }
    }

    // Rebuild URL with params if params array was used or apikey was added to query
    std::string final_url = raw_url;
    if (has_params_array || !query_params.empty())
    {
        std::string fragment;
        std::string without_fragment = raw_url;
        if (const auto hash_pos = raw_url.find('#'); hash_pos != std::string::npos)
        {
            fragment = raw_url.substr(hash_pos);
            without_fragment = raw_url.substr(0, hash_pos);
        }

        std::string base = without_fragment;
        if (has_params_array)
        {
            if (const auto qpos = without_fragment.find('?'); qpos != std::string::npos)
            {
                base = without_fragment.substr(0, qpos);
            }
        }

        std::string qs;
        for (std::size_t i = 0; i < query_params.size(); ++i)
        {
            if (i > 0) qs.push_back('&');
            qs.append(UrlEncodeComponent(query_params[i].first));
            qs.push_back('=');
            qs.append(UrlEncodeComponent(query_params[i].second));
        }

        if (!qs.empty())
        {
            if (has_params_array)
            {
                final_url = base + "?" + qs + fragment;
            }
            else
            {
                const char sep = (base.find('?') == std::string::npos) ? '?' : '&';
                final_url = base + sep + qs + fragment;
            }
        }
        else if (has_params_array)
        {
            final_url = base + fragment;
        }
    }

    // Settings
    const auto settings = request_payload.contains("settings") && request_payload["settings"].is_object()
                              ? request_payload["settings"]
                              : nlohmann::json::object();
    const int timeout_ms = std::clamp(JsonInt(settings, "timeoutMs", kDefaultTimeoutMs), kMinTimeoutMs, kMaxTimeoutMs);
    const bool follow_redirects = JsonBool(settings, "followRedirects", true);
    const int max_redirects = std::clamp(JsonInt(settings, "maxRedirects", 10), 0, 50);
    const bool verify_tls = JsonBool(settings, "verifyTls", true);
    const auto proxy_url = Trim(sub(JsonString(settings, "proxy")));

    // Register cancellation flag
    auto cancel_flag = std::make_shared<std::atomic<bool>>(false);
    {
        std::lock_guard<std::mutex> lock(inflight_mutex_);
        inflight_cancels_[request_id] = cancel_flag;
    }
    struct InflightGuard
    {
        HttpDebugService* self;
        std::string id;
        ~InflightGuard()
        {
            std::lock_guard<std::mutex> lock(self->inflight_mutex_);
            self->inflight_cancels_.erase(id);
        }
    } inflight_guard{this, request_id};

    CurlEasyGuard curl;
    curl.handle = curl_easy_init();
    if (!curl.handle)
    {
        return {{"ok", false}, {"error", "初始化 libcurl 失败。"}, {"requestId", request_id}};
    }

    // Body preparation
    const auto body_obj = request_payload.contains("body") && request_payload["body"].is_object()
                              ? request_payload["body"]
                              : nlohmann::json::object();
    const auto body_mode = ToLower(JsonString(body_obj, "mode", "none"));

    std::string raw_body_buffer;
    std::string body_preview_for_actual;
    CurlMimeGuard mime_guard;

    if (body_mode == "raw")
    {
        raw_body_buffer = sub(JsonString(body_obj, "raw"));
        const auto raw_lang = ToLower(JsonString(body_obj, "rawType", "json"));
        std::string default_ct = "text/plain; charset=utf-8";
        if (raw_lang == "json") default_ct = "application/json; charset=utf-8";
        else if (raw_lang == "xml") default_ct = "application/xml; charset=utf-8";
        else if (raw_lang == "html") default_ct = "text/html; charset=utf-8";
        else if (raw_lang == "javascript") default_ct = "application/javascript; charset=utf-8";
        if (!raw_body_buffer.empty())
        {
            add_header("Content-Type", default_ct, true);
        }
        body_preview_for_actual = TruncateUtf8(raw_body_buffer, 8192);
    }
    else if (body_mode == "urlencoded")
    {
        std::ostringstream oss;
        bool first = true;
        if (body_obj.contains("urlencoded") && body_obj["urlencoded"].is_array())
        {
            for (const auto& item : body_obj["urlencoded"])
            {
                if (!item.is_object() || !JsonBool(item, "enabled", true)) continue;
                const auto k = sub(JsonString(item, "key"));
                const auto v = sub(JsonString(item, "value"));
                if (k.empty() && v.empty()) continue;
                if (!first) oss << '&';
                first = false;
                oss << UrlEncodeComponent(k) << '=' << UrlEncodeComponent(v);
            }
        }
        raw_body_buffer = oss.str();
        add_header("Content-Type", "application/x-www-form-urlencoded", true);
        body_preview_for_actual = TruncateUtf8(raw_body_buffer, 8192);
    }
    else if (body_mode == "formdata")
    {
        mime_guard.mime = curl_mime_init(curl.handle);
        std::ostringstream preview;
        std::unordered_map<std::string, const UploadedFilePart*> files_by_field;
        for (const auto& f : files)
        {
            files_by_field[f.field_name] = &f;
        }
        if (body_obj.contains("formdata") && body_obj["formdata"].is_array())
        {
            for (const auto& item : body_obj["formdata"])
            {
                if (!item.is_object() || !JsonBool(item, "enabled", true)) continue;
                const auto field_key = sub(JsonString(item, "key"));
                if (field_key.empty()) continue;
                const auto field_type = ToLower(JsonString(item, "type", "text"));
                if (field_type == "file")
                {
                    const auto file_ref = JsonString(item, "fileField");
                    const auto it = files_by_field.find(file_ref.empty() ? field_key : file_ref);
                    if (it != files_by_field.end() && it->second)
                    {
                        curl_mimepart* part = curl_mime_addpart(mime_guard.mime);
                        curl_mime_name(part, field_key.c_str());
                        curl_mime_data(part, it->second->data.data(), it->second->data.size());
                        if (!it->second->filename.empty())
                        {
                            curl_mime_filename(part, it->second->filename.c_str());
                        }
                        const auto part_ct = !it->second->content_type.empty()
                                                 ? it->second->content_type
                                                 : JsonString(item, "contentType");
                        if (!part_ct.empty())
                        {
                            curl_mime_type(part, part_ct.c_str());
                        }
                        preview << field_key << "=[file: " << it->second->filename << " (" << it->second->data.size()
                                << " B)]\n";
                    }
                }
                else
                {
                    const auto val = sub(JsonString(item, "value"));
                    curl_mimepart* part = curl_mime_addpart(mime_guard.mime);
                    curl_mime_name(part, field_key.c_str());
                    curl_mime_data(part, val.data(), val.size());
                    preview << field_key << "=" << TruncateUtf8(val, 256) << "\n";
                }
            }
        }
        body_preview_for_actual = preview.str();
    }
    else if (body_mode == "binary")
    {
        if (!files.empty())
        {
            raw_body_buffer = files.front().data;
            const auto fallback_ct = JsonString(body_obj, "binaryContentType", "application/octet-stream");
            const auto ct = files.front().content_type.empty()
                                ? (fallback_ct.empty() ? "application/octet-stream" : fallback_ct)
                                : files.front().content_type;
            add_header("Content-Type", ct, true);
            body_preview_for_actual = "[binary: " + files.front().filename + " (" +
                                      std::to_string(files.front().data.size()) + " B)]";
        }
    }

    // Default User-Agent if not specified
    add_header("User-Agent", "SpaceStation-NetDebug/1.0", true);

    // Build curl header list
    CurlSlistGuard header_list;
    for (const auto& [k, v] : req_headers)
    {
        if (body_mode == "formdata" && ToLower(k) == "content-type")
        {
            // Let libcurl generate multipart boundary header automatically
            continue;
        }
        if (v.empty())
        {
            header_list.Append(k + ";");
        }
        else
        {
            header_list.Append(k + ": " + v);
        }
    }
    // Disable "Expect: 100-continue" delay on POST/PUT
    if (lower_header_names.count("expect") == 0)
    {
        header_list.Append("Expect:");
    }

    TransferState state;
    state.cancel_flag = cancel_flag;

    std::array<char, CURL_ERROR_SIZE> errbuf{};
    curl_easy_setopt(curl.handle, CURLOPT_URL, final_url.c_str());
    curl_easy_setopt(curl.handle, CURLOPT_ERRORBUFFER, errbuf.data());
    curl_easy_setopt(curl.handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl.handle, CURLOPT_TIMEOUT_MS, static_cast<long>(timeout_ms));
    curl_easy_setopt(curl.handle, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(std::min(timeout_ms, 15000)));
    curl_easy_setopt(curl.handle, CURLOPT_FOLLOWLOCATION, follow_redirects ? 1L : 0L);
    curl_easy_setopt(curl.handle, CURLOPT_MAXREDIRS, static_cast<long>(max_redirects));
    curl_easy_setopt(curl.handle, CURLOPT_SSL_VERIFYPEER, verify_tls ? 1L : 0L);
    curl_easy_setopt(curl.handle, CURLOPT_SSL_VERIFYHOST, verify_tls ? 2L : 0L);
    curl_easy_setopt(curl.handle, CURLOPT_HTTPHEADER, header_list.list);
    curl_easy_setopt(curl.handle, CURLOPT_HEADERFUNCTION, HeaderCallback);
    curl_easy_setopt(curl.handle, CURLOPT_HEADERDATA, &state);
    curl_easy_setopt(curl.handle, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl.handle, CURLOPT_WRITEDATA, &state);
    curl_easy_setopt(curl.handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl.handle, CURLOPT_XFERINFOFUNCTION, ProgressCallback);
    curl_easy_setopt(curl.handle, CURLOPT_XFERINFODATA, &state);

    // Auto-decompress gzip/deflate unless user explicitly set Accept-Encoding
    if (lower_header_names.count("accept-encoding") == 0)
    {
        curl_easy_setopt(curl.handle, CURLOPT_ACCEPT_ENCODING, "");
    }

    if (!proxy_url.empty())
    {
        curl_easy_setopt(curl.handle, CURLOPT_PROXY, proxy_url.c_str());
    }

    // Method & Body binding
    if (method == "HEAD")
    {
        curl_easy_setopt(curl.handle, CURLOPT_NOBODY, 1L);
    }
    else
    {
        curl_easy_setopt(curl.handle, CURLOPT_CUSTOMREQUEST, method.c_str());
        if (mime_guard.mime)
        {
            curl_easy_setopt(curl.handle, CURLOPT_MIMEPOST, mime_guard.mime);
        }
        else if (body_mode != "none" && (!raw_body_buffer.empty() || method == "POST" || method == "PUT" || method == "PATCH"))
        {
            curl_easy_setopt(curl.handle, CURLOPT_POSTFIELDS, raw_body_buffer.data());
            curl_easy_setopt(curl.handle, CURLOPT_POSTFIELDSIZE_LARGE,
                             static_cast<curl_off_t>(raw_body_buffer.size()));
        }
    }

    const auto wall_start = std::chrono::steady_clock::now();
    const CURLcode res = curl_easy_perform(curl.handle);
    const auto wall_end = std::chrono::steady_clock::now();
    const double wall_ms = std::round(std::chrono::duration<double, std::milli>(wall_end - wall_start).count() * 100.0) / 100.0;

    // Collect libcurl metrics
    long http_status = 0;
    long http_ver = 0;
    long redirect_count = 0;
    long header_size = 0;
    long remote_port = 0;
    char* effective_url_ptr = nullptr;
    char* primary_ip_ptr = nullptr;
    char* local_ip_ptr = nullptr;
    curl_off_t dns_us = 0, connect_us = 0, appconnect_us = 0, pretransfer_us = 0, starttransfer_us = 0, total_us = 0;
    curl_off_t size_download = 0, size_upload = 0;

    curl_easy_getinfo(curl.handle, CURLINFO_RESPONSE_CODE, &http_status);
    curl_easy_getinfo(curl.handle, CURLINFO_HTTP_VERSION, &http_ver);
    curl_easy_getinfo(curl.handle, CURLINFO_REDIRECT_COUNT, &redirect_count);
    curl_easy_getinfo(curl.handle, CURLINFO_HEADER_SIZE, &header_size);
    curl_easy_getinfo(curl.handle, CURLINFO_PRIMARY_PORT, &remote_port);
    curl_easy_getinfo(curl.handle, CURLINFO_EFFECTIVE_URL, &effective_url_ptr);
    curl_easy_getinfo(curl.handle, CURLINFO_PRIMARY_IP, &primary_ip_ptr);
    curl_easy_getinfo(curl.handle, CURLINFO_LOCAL_IP, &local_ip_ptr);
    curl_easy_getinfo(curl.handle, CURLINFO_NAMELOOKUP_TIME_T, &dns_us);
    curl_easy_getinfo(curl.handle, CURLINFO_CONNECT_TIME_T, &connect_us);
    curl_easy_getinfo(curl.handle, CURLINFO_APPCONNECT_TIME_T, &appconnect_us);
    curl_easy_getinfo(curl.handle, CURLINFO_PRETRANSFER_TIME_T, &pretransfer_us);
    curl_easy_getinfo(curl.handle, CURLINFO_STARTTRANSFER_TIME_T, &starttransfer_us);
    curl_easy_getinfo(curl.handle, CURLINFO_TOTAL_TIME_T, &total_us);
    curl_easy_getinfo(curl.handle, CURLINFO_SIZE_DOWNLOAD_T, &size_download);
    curl_easy_getinfo(curl.handle, CURLINFO_SIZE_UPLOAD_T, &size_upload);

    const double dns_ms = MicrosecondsToMs(dns_us);
    const double tcp_ms = MicrosecondsToMs(connect_us > dns_us ? connect_us - dns_us : 0);
    const double tls_ms = MicrosecondsToMs(appconnect_us > connect_us ? appconnect_us - connect_us : 0);
    const curl_off_t wait_base = std::max({pretransfer_us, appconnect_us, connect_us});
    const double wait_ms = MicrosecondsToMs(starttransfer_us > wait_base ? starttransfer_us - wait_base : 0);
    const double download_ms = MicrosecondsToMs(total_us > starttransfer_us ? total_us - starttransfer_us : 0);
    const double total_ms = total_us > 0 ? MicrosecondsToMs(total_us) : wall_ms;

    // Build actual request snapshot
    nlohmann::json actual_headers_json = nlohmann::json::array();
    for (const auto& [k, v] : req_headers)
    {
        actual_headers_json.push_back({{"key", k}, {"value", v}});
    }
    const nlohmann::json actual_request = {
        {"method", method},
        {"url", final_url},
        {"headers", actual_headers_json},
        {"bodyPreview", body_preview_for_actual},
    };

    const bool ok = (res == CURLE_OK) || (res == CURLE_WRITE_ERROR && state.truncated && !state.cancelled);
    std::string error_message;
    if (!ok)
    {
        if (state.cancelled)
        {
            error_message = "请求已取消";
        }
        else if (errbuf[0] != '\0')
        {
            error_message = std::string(errbuf.data());
        }
        else
        {
            error_message = curl_easy_strerror(res);
        }
    }

    // Parse final headers, redirect chain, and Set-Cookie entries
    nlohmann::json final_headers_json = nlohmann::json::array();
    nlohmann::json redirects_json = nlohmann::json::array();
    nlohmann::json cookies_json = nlohmann::json::array();
    std::string status_text;
    std::string http_version_str = HttpVersionName(http_ver);
    std::string content_type;

    if (!state.header_blocks.empty())
    {
        for (std::size_t i = 0; i + 1 < state.header_blocks.size(); ++i)
        {
            const auto& blk = state.header_blocks[i];
            std::string location;
            nlohmann::json hop_headers = nlohmann::json::array();
            for (const auto& [k, v] : blk.headers)
            {
                hop_headers.push_back({{"key", k}, {"value", v}});
                if (ToLower(k) == "location") location = v;
                if (ToLower(k) == "set-cookie") cookies_json.push_back(ParseSetCookieHeader(v));
            }
            redirects_json.push_back({
                {"statusCode", blk.status_code},
                {"statusText", blk.status_text},
                {"location", location},
                {"headers", hop_headers},
            });
        }

        const auto& last = state.header_blocks.back();
        if (http_status == 0 && last.status_code > 0) http_status = last.status_code;
        status_text = last.status_text;
        if (!last.http_version.empty()) http_version_str = last.http_version;
        for (const auto& [k, v] : last.headers)
        {
            final_headers_json.push_back({{"key", k}, {"value", v}});
            const auto kl = ToLower(k);
            if (kl == "content-type" && content_type.empty()) content_type = v;
            if (kl == "set-cookie") cookies_json.push_back(ParseSetCookieHeader(v));
        }
    }

    const auto content_type_lower = ToLower(content_type);
    const bool is_binary = !state.body.empty() && (IsBinaryContentType(content_type_lower) || !IsValidUtf8(state.body));
    std::string body_encoded = is_binary ? Base64Encode(state.body) : state.body;
    const std::string body_encoding = is_binary ? "base64" : "utf8";

    nlohmann::json result = {
        {"ok", ok},
        {"cancelled", state.cancelled},
        {"requestId", request_id},
        {"error", error_message},
        {"statusCode", http_status},
        {"statusText", status_text},
        {"httpVersion", http_version_str},
        {"contentType", content_type},
        {"headers", final_headers_json},
        {"cookies", cookies_json},
        {"redirects", redirects_json},
        {"body", std::move(body_encoded)},
        {"bodyEncoding", body_encoding},
        {"isBinary", is_binary},
        {"truncated", state.truncated},
        {"bodyBytes", state.body.size()},
        {"totalReceivedBytes", state.total_received_bytes},
        {"sizeDownload", static_cast<std::int64_t>(size_download)},
        {"sizeUpload", static_cast<std::int64_t>(size_upload)},
        {"headerSize", header_size},
        {"effectiveUrl", effective_url_ptr ? std::string(effective_url_ptr) : final_url},
        {"remoteIp", primary_ip_ptr ? std::string(primary_ip_ptr) : std::string{}},
        {"remotePort", remote_port},
        {"localIp", local_ip_ptr ? std::string(local_ip_ptr) : std::string{}},
        {"redirectCount", redirect_count},
        {"timing",
         {
             {"dnsMs", dns_ms},
             {"tcpMs", tcp_ms},
             {"tlsMs", tls_ms},
             {"waitMs", wait_ms},
             {"downloadMs", download_ms},
             {"totalMs", total_ms},
         }},
        {"actualRequest", actual_request},
        {"timestamp", NowIsoUtc()},
    };

    if (save_history && !state.cancelled)
    {
        try
        {
            std::lock_guard<std::mutex> lock(db_mutex_);
            EnsureDatabaseUnlocked();
            RecordHistoryUnlocked(request_payload, result);
        }
        catch (const std::exception& err)
        {
            const std::string msg = std::string("保存网络调试历史失败: ") + err.what();
            logW(msg.c_str());
        }
    }

    return result;
}

void HttpDebugService::RecordHistoryUnlocked(const nlohmann::json& request_payload, const nlohmann::json& response_json)
{
    const auto id = GenerateUuid();
    const auto created_at = NowIsoUtc();
    const auto method = ToUpper(Trim(JsonString(request_payload, "method", "GET")));
    const auto url = JsonString(request_payload, "url");
    const int status_code = response_json.value("statusCode", 0);
    const double duration_ms = response_json.contains("timing") ? response_json["timing"].value("totalMs", 0.0) : 0.0;
    const std::int64_t response_size = static_cast<std::int64_t>(response_json.value("bodyBytes", std::size_t{0}));
    const auto error = response_json.value("error", std::string{});

    // Store clean copy of request definition
    nlohmann::json saved_req = request_payload;
    saved_req.erase("requestId");
    saved_req.erase("saveHistory");
    saved_req.erase("variables");

    // Store response summary with bounded body preview so SQLite stays fast & compact
    nlohmann::json summary = response_json;
    if (summary.contains("body") && summary["body"].is_string())
    {
        const auto& body_str = summary["body"].get_ref<const std::string&>();
        if (body_str.size() > kMaxHistoryBodyPreviewBytes)
        {
            if (summary.value("isBinary", false))
            {
                summary["body"] = "";
                summary["truncated"] = true;
            }
            else
            {
                summary["body"] = TruncateUtf8(body_str, kMaxHistoryBodyPreviewBytes);
                summary["truncated"] = true;
            }
        }
    }

    const auto req_str = saved_req.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    const auto resp_str = summary.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

    const auto stmt = Prepare(db_,
                              "INSERT INTO history (id, method, url, status_code, duration_ms, response_size, error, "
                              "request_json, response_summary_json, created_at) "
                              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, method.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, url.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.stmt, 4, status_code);
    sqlite3_bind_double(stmt.stmt, 5, duration_ms);
    sqlite3_bind_int64(stmt.stmt, 6, response_size);
    sqlite3_bind_text(stmt.stmt, 7, error.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 8, req_str.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 9, resp_str.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 10, created_at.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
    {
        throw std::runtime_error(std::string("写入历史记录失败: ") + sqlite3_errmsg(db_));
    }

    // Trim old entries beyond retention limit
    const auto prune = Prepare(
        db_,
        "DELETE FROM history WHERE id NOT IN (SELECT id FROM history ORDER BY created_at DESC LIMIT ?)");
    sqlite3_bind_int(prune.stmt, 1, kDefaultHistoryRetention);
    sqlite3_step(prune.stmt);
}

nlohmann::json HttpDebugService::GetWorkspace()
{
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    nlohmann::json collections = nlohmann::json::array();
    {
        const auto stmt = Prepare(db_,
                                  "SELECT id, name, parent_id, sort_order, created_at, updated_at "
                                  "FROM collections ORDER BY sort_order ASC, created_at ASC");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            collections.push_back({
                {"id", ColumnText(stmt.stmt, 0)},
                {"name", ColumnText(stmt.stmt, 1)},
                {"parentId", ColumnText(stmt.stmt, 2)},
                {"sortOrder", sqlite3_column_int(stmt.stmt, 3)},
                {"createdAt", ColumnText(stmt.stmt, 4)},
                {"updatedAt", ColumnText(stmt.stmt, 5)},
            });
        }
    }

    nlohmann::json requests = nlohmann::json::array();
    {
        const auto stmt = Prepare(db_,
                                  "SELECT id, collection_id, name, method, url, payload_json, sort_order, created_at, updated_at "
                                  "FROM requests ORDER BY sort_order ASC, created_at ASC");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            auto payload = nlohmann::json::parse(ColumnText(stmt.stmt, 5), nullptr, false);
            if (!payload.is_object()) payload = nlohmann::json::object();
            payload["id"] = ColumnText(stmt.stmt, 0);
            payload["collectionId"] = ColumnText(stmt.stmt, 1);
            payload["name"] = ColumnText(stmt.stmt, 2);
            payload["method"] = ColumnText(stmt.stmt, 3);
            payload["url"] = ColumnText(stmt.stmt, 4);
            payload["sortOrder"] = sqlite3_column_int(stmt.stmt, 6);
            payload["createdAt"] = ColumnText(stmt.stmt, 7);
            payload["updatedAt"] = ColumnText(stmt.stmt, 8);
            requests.push_back(std::move(payload));
        }
    }

    nlohmann::json environments = nlohmann::json::array();
    {
        const auto stmt = Prepare(db_,
                                  "SELECT id, name, is_global, variables_json, created_at, updated_at "
                                  "FROM environments ORDER BY is_global DESC, created_at ASC");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            auto vars = nlohmann::json::parse(ColumnText(stmt.stmt, 3), nullptr, false);
            if (!vars.is_array()) vars = nlohmann::json::array();
            environments.push_back({
                {"id", ColumnText(stmt.stmt, 0)},
                {"name", ColumnText(stmt.stmt, 1)},
                {"isGlobal", sqlite3_column_int(stmt.stmt, 2) != 0},
                {"variables", std::move(vars)},
                {"createdAt", ColumnText(stmt.stmt, 4)},
                {"updatedAt", ColumnText(stmt.stmt, 5)},
            });
        }
    }

    return {
        {"ok", true},
        {"collections", std::move(collections)},
        {"requests", std::move(requests)},
        {"environments", std::move(environments)},
    };
}

nlohmann::json HttpDebugService::SaveCollection(const nlohmann::json& payload)
{
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    const auto name = Trim(JsonString(payload, "name"));
    if (name.empty()) throw std::invalid_argument("目录名称不能为空。");

    std::string id = Trim(JsonString(payload, "id"));
    if (id.empty()) id = GenerateUuid();
    const auto parent_id = Trim(JsonString(payload, "parentId"));
    if (parent_id == id) throw std::invalid_argument("目录不能作为自己的父目录。");

    const int sort_order = JsonInt(payload, "sortOrder", 0);
    const auto now = NowIsoUtc();

    // Check existing created_at
    std::string created_at = now;
    {
        const auto check = Prepare(db_, "SELECT created_at FROM collections WHERE id = ?");
        sqlite3_bind_text(check.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(check.stmt) == SQLITE_ROW)
        {
            created_at = ColumnText(check.stmt, 0);
        }
    }

    const auto stmt = Prepare(db_,
                              "INSERT INTO collections (id, name, parent_id, sort_order, created_at, updated_at) "
                              "VALUES (?, ?, ?, ?, ?, ?) "
                              "ON CONFLICT(id) DO UPDATE SET name = excluded.name, parent_id = excluded.parent_id, "
                              "sort_order = excluded.sort_order, updated_at = excluded.updated_at");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, parent_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.stmt, 4, sort_order);
    sqlite3_bind_text(stmt.stmt, 5, created_at.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 6, now.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
    {
        throw std::runtime_error(std::string("保存目录失败: ") + sqlite3_errmsg(db_));
    }

    return {
        {"id", id},
        {"name", name},
        {"parentId", parent_id},
        {"sortOrder", sort_order},
        {"createdAt", created_at},
        {"updatedAt", now},
    };
}

bool HttpDebugService::DeleteCollection(const std::string& id)
{
    if (id.empty()) return false;
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    // Collect id and all descendant collection ids
    std::vector<std::string> to_delete{id};
    std::unordered_set<std::string> visited{id};
    for (std::size_t idx = 0; idx < to_delete.size(); ++idx)
    {
        const auto stmt = Prepare(db_, "SELECT id FROM collections WHERE parent_id = ?");
        sqlite3_bind_text(stmt.stmt, 1, to_delete[idx].c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            const auto child = ColumnText(stmt.stmt, 0);
            if (visited.insert(child).second)
            {
                to_delete.push_back(child);
            }
        }
    }

    ExecSql(db_, "BEGIN IMMEDIATE;");
    try
    {
        int deleted_rows = 0;
        for (const auto& cid : to_delete)
        {
            const auto del_reqs = Prepare(db_, "DELETE FROM requests WHERE collection_id = ?");
            sqlite3_bind_text(del_reqs.stmt, 1, cid.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(del_reqs.stmt);

            const auto del_col = Prepare(db_, "DELETE FROM collections WHERE id = ?");
            sqlite3_bind_text(del_col.stmt, 1, cid.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(del_col.stmt);
            deleted_rows += sqlite3_changes(db_);
        }
        ExecSql(db_, "COMMIT;");
        return deleted_rows > 0;
    }
    catch (...)
    {
        ExecSql(db_, "ROLLBACK;");
        throw;
    }
}

nlohmann::json HttpDebugService::SaveRequest(const nlohmann::json& payload)
{
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    std::string id = Trim(JsonString(payload, "id"));
    if (id.empty()) id = GenerateUuid();

    const auto name = Trim(JsonString(payload, "name", "未命名请求"));
    const auto collection_id = Trim(JsonString(payload, "collectionId"));
    const auto method = ToUpper(Trim(JsonString(payload, "method", "GET")));
    const auto url = JsonString(payload, "url");
    const int sort_order = JsonInt(payload, "sortOrder", 0);
    const auto now = NowIsoUtc();

    std::string created_at = now;
    {
        const auto check = Prepare(db_, "SELECT created_at FROM requests WHERE id = ?");
        sqlite3_bind_text(check.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(check.stmt) == SQLITE_ROW)
        {
            created_at = ColumnText(check.stmt, 0);
        }
    }

    nlohmann::json stored = payload;
    stored["id"] = id;
    stored["collectionId"] = collection_id;
    stored["name"] = name.empty() ? "未命名请求" : name;
    stored["method"] = method.empty() ? "GET" : method;
    stored["url"] = url;
    stored["sortOrder"] = sort_order;
    stored["createdAt"] = created_at;
    stored["updatedAt"] = now;

    const auto payload_str = stored.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    const auto stmt = Prepare(db_,
                              "INSERT INTO requests (id, collection_id, name, method, url, payload_json, sort_order, "
                              "created_at, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
                              "ON CONFLICT(id) DO UPDATE SET collection_id = excluded.collection_id, "
                              "name = excluded.name, method = excluded.method, url = excluded.url, "
                              "payload_json = excluded.payload_json, sort_order = excluded.sort_order, "
                              "updated_at = excluded.updated_at");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, collection_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, stored["name"].get_ref<const std::string&>().c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 4, stored["method"].get_ref<const std::string&>().c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 5, url.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 6, payload_str.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.stmt, 7, sort_order);
    sqlite3_bind_text(stmt.stmt, 8, created_at.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 9, now.c_str(), -1, SQLITE_TRANSIENT);

    if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
    {
        throw std::runtime_error(std::string("保存请求失败: ") + sqlite3_errmsg(db_));
    }
    return stored;
}

bool HttpDebugService::DeleteRequest(const std::string& id)
{
    if (id.empty()) return false;
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    const auto stmt = Prepare(db_, "DELETE FROM requests WHERE id = ?");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt.stmt);
    return sqlite3_changes(db_) > 0;
}

nlohmann::json HttpDebugService::SaveEnvironment(const nlohmann::json& payload)
{
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    const bool is_global = JsonBool(payload, "isGlobal", false) || JsonString(payload, "id") == "global";
    std::string id = is_global ? "global" : Trim(JsonString(payload, "id"));
    if (id.empty()) id = GenerateUuid();

    auto name = Trim(JsonString(payload, "name"));
    if (name.empty())
    {
        name = is_global ? "全局变量" : "未命名环境";
    }

    nlohmann::json variables = payload.contains("variables") && payload["variables"].is_array()
                                   ? payload["variables"]
                                   : nlohmann::json::array();
    const auto now = NowIsoUtc();
    std::string created_at = now;
    {
        const auto check = Prepare(db_, "SELECT created_at FROM environments WHERE id = ?");
        sqlite3_bind_text(check.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(check.stmt) == SQLITE_ROW)
        {
            created_at = ColumnText(check.stmt, 0);
        }
    }

    const auto vars_str = variables.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    const auto stmt = Prepare(db_,
                              "INSERT INTO environments (id, name, is_global, variables_json, created_at, updated_at) "
                              "VALUES (?, ?, ?, ?, ?, ?) "
                              "ON CONFLICT(id) DO UPDATE SET name = excluded.name, variables_json = excluded.variables_json, "
                              "updated_at = excluded.updated_at");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.stmt, 3, is_global ? 1 : 0);
    sqlite3_bind_text(stmt.stmt, 4, vars_str.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 5, created_at.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 6, now.c_str(), -1, SQLITE_TRANSIENT);

    if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
    {
        throw std::runtime_error(std::string("保存环境变量失败: ") + sqlite3_errmsg(db_));
    }

    return {
        {"id", id},
        {"name", name},
        {"isGlobal", is_global},
        {"variables", std::move(variables)},
        {"createdAt", created_at},
        {"updatedAt", now},
    };
}

bool HttpDebugService::DeleteEnvironment(const std::string& id)
{
    if (id.empty() || id == "global") return false;
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    const auto stmt = Prepare(db_, "DELETE FROM environments WHERE id = ? AND is_global = 0");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt.stmt);
    return sqlite3_changes(db_) > 0;
}

nlohmann::json HttpDebugService::ImportWorkspace(const nlohmann::json& payload)
{
    int imported_collections = 0;
    int imported_requests = 0;
    int imported_environments = 0;

    // Remap IDs on import to avoid colliding with existing items
    std::unordered_map<std::string, std::string> collection_id_map;

    if (payload.contains("collections") && payload["collections"].is_array())
    {
        // First pass: assign fresh IDs
        for (const auto& col : payload["collections"])
        {
            if (!col.is_object()) continue;
            const auto old_id = JsonString(col, "id");
            if (!old_id.empty())
            {
                collection_id_map[old_id] = GenerateUuid();
            }
        }
        // Second pass: insert with mapped parentId
        for (const auto& col : payload["collections"])
        {
            if (!col.is_object()) continue;
            nlohmann::json item = col;
            const auto old_id = JsonString(col, "id");
            const auto old_parent = JsonString(col, "parentId");
            item["id"] = !old_id.empty() ? collection_id_map[old_id] : GenerateUuid();
            item["parentId"] = collection_id_map.count(old_parent) ? collection_id_map[old_parent] : std::string{};
            SaveCollection(item);
            ++imported_collections;
        }
    }

    if (payload.contains("requests") && payload["requests"].is_array())
    {
        for (const auto& req : payload["requests"])
        {
            if (!req.is_object()) continue;
            nlohmann::json item = req;
            item["id"] = GenerateUuid();
            const auto old_col = JsonString(req, "collectionId");
            item["collectionId"] = collection_id_map.count(old_col) ? collection_id_map[old_col] : std::string{};
            SaveRequest(item);
            ++imported_requests;
        }
    }

    if (payload.contains("environments") && payload["environments"].is_array())
    {
        for (const auto& env : payload["environments"])
        {
            if (!env.is_object()) continue;
            if (JsonBool(env, "isGlobal", false)) continue;
            nlohmann::json item = env;
            item["id"] = GenerateUuid();
            item["isGlobal"] = false;
            SaveEnvironment(item);
            ++imported_environments;
        }
    }

    auto ws = GetWorkspace();
    ws["imported"] = {
        {"collections", imported_collections},
        {"requests", imported_requests},
        {"environments", imported_environments},
    };
    return ws;
}

nlohmann::json HttpDebugService::ReplaceWorkspace(const nlohmann::json& payload)
{
    {
        std::lock_guard<std::mutex> lock(db_mutex_);
        EnsureDatabaseUnlocked();
        ExecSql(db_, "DELETE FROM requests;");
        ExecSql(db_, "DELETE FROM collections;");
        ExecSql(db_, "DELETE FROM environments;");
    }

    int restored_collections = 0;
    int restored_requests = 0;
    int restored_environments = 0;

    if (payload.contains("collections") && payload["collections"].is_array())
    {
        for (const auto& col : payload["collections"])
        {
            if (!col.is_object()) continue;
            SaveCollection(col);
            ++restored_collections;
        }
    }

    if (payload.contains("requests") && payload["requests"].is_array())
    {
        for (const auto& req : payload["requests"])
        {
            if (!req.is_object()) continue;
            SaveRequest(req);
            ++restored_requests;
        }
    }

    bool has_global = false;
    if (payload.contains("environments") && payload["environments"].is_array())
    {
        for (const auto& env : payload["environments"])
        {
            if (!env.is_object()) continue;
            if (JsonBool(env, "isGlobal", false) || JsonString(env, "id") == "global")
            {
                has_global = true;
            }
            SaveEnvironment(env);
            ++restored_environments;
        }
    }
    if (!has_global)
    {
        SaveEnvironment({{"id", "global"}, {"name", "全局变量"}, {"isGlobal", true}, {"variables", nlohmann::json::array()}});
    }

    auto ws = GetWorkspace();
    ws["restored"] = {
        {"collections", restored_collections},
        {"requests", restored_requests},
        {"environments", restored_environments},
    };
    return ws;
}

nlohmann::json HttpDebugService::ListHistory(int limit)
{
    limit = std::clamp(limit, 1, 200);
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    nlohmann::json items = nlohmann::json::array();
    const auto stmt = Prepare(db_,
                              "SELECT id, method, url, status_code, duration_ms, response_size, error, "
                              "request_json, response_summary_json, created_at "
                              "FROM history ORDER BY created_at DESC LIMIT ?");
    sqlite3_bind_int(stmt.stmt, 1, limit);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
    {
        auto req_json = nlohmann::json::parse(ColumnText(stmt.stmt, 7), nullptr, false);
        auto resp_json = nlohmann::json::parse(ColumnText(stmt.stmt, 8), nullptr, false);
        items.push_back({
            {"id", ColumnText(stmt.stmt, 0)},
            {"method", ColumnText(stmt.stmt, 1)},
            {"url", ColumnText(stmt.stmt, 2)},
            {"statusCode", sqlite3_column_int(stmt.stmt, 3)},
            {"durationMs", sqlite3_column_double(stmt.stmt, 4)},
            {"responseSize", static_cast<std::int64_t>(sqlite3_column_int64(stmt.stmt, 5))},
            {"error", ColumnText(stmt.stmt, 6)},
            {"request", req_json.is_object() ? std::move(req_json) : nlohmann::json::object()},
            {"response", resp_json.is_object() ? std::move(resp_json) : nlohmann::json::object()},
            {"createdAt", ColumnText(stmt.stmt, 9)},
        });
    }
    return {{"ok", true}, {"items", std::move(items)}};
}

bool HttpDebugService::DeleteHistoryItem(const std::string& id)
{
    if (id.empty()) return false;
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();

    const auto stmt = Prepare(db_, "DELETE FROM history WHERE id = ?");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt.stmt);
    return sqlite3_changes(db_) > 0;
}

void HttpDebugService::ClearHistory()
{
    std::lock_guard<std::mutex> lock(db_mutex_);
    EnsureDatabaseUnlocked();
    ExecSql(db_, "DELETE FROM history;");
}
} // namespace spacestation::netdebug
