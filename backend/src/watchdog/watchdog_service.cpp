#include "watchdog/watchdog_service.hpp"

#include <curl/curl.h>
#include <openssl/err.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <sqlite3.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <stdexcept>
#include <string_view>

namespace spacestation::watchdog
{
namespace
{
constexpr std::size_t kMaxHttpProbeBodyBytes = 256ULL * 1024ULL;
constexpr int kMaxChecksPerMonitor = 1000;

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

std::string GenerateId()
{
    std::array<unsigned char, 8> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("生成监控 ID 失败。");
    }
    constexpr char hex[] = "0123456789abcdef";
    std::string id = "wd-";
    for (unsigned char b : bytes)
    {
        id.push_back(hex[b >> 4]);
        id.push_back(hex[b & 0x0F]);
    }
    return id;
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

void ExecSql(sqlite3* db, const char* sql)
{
    char* errmsg = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &errmsg) != SQLITE_OK)
    {
        std::string msg = errmsg ? errmsg : "unknown sqlite error";
        sqlite3_free(errmsg);
        throw std::runtime_error("监控数据库执行失败: " + msg);
    }
}

StmtGuard Prepare(sqlite3* db, const char* sql)
{
    StmtGuard guard;
    if (sqlite3_prepare_v2(db, sql, -1, &guard.stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(std::string("监控数据库语句准备失败: ") + sqlite3_errmsg(db));
    }
    return guard;
}

std::string ColText(sqlite3_stmt* stmt, int col)
{
    const auto* ptr = reinterpret_cast<const char*>(sqlite3_column_text(stmt, col));
    return ptr ? std::string(ptr) : std::string{};
}

void CloseSocketFd(int fd)
{
    if (fd < 0) return;
#ifdef _WIN32
    ::closesocket(static_cast<SOCKET>(fd));
#else
    ::close(fd);
#endif
}

bool ParseHostPort(const std::string& raw, int default_port, std::string& out_host, int& out_port)
{
    auto target = Trim(raw);
    if (target.empty()) return false;

    // Strip scheme if user pasted https://... for tls/tcp
    const auto scheme_pos = target.find("://");
    if (scheme_pos != std::string::npos)
    {
        target = target.substr(scheme_pos + 3);
    }
    const auto slash_pos = target.find('/');
    if (slash_pos != std::string::npos)
    {
        target = target.substr(0, slash_pos);
    }
    if (target.empty()) return false;

    out_port = default_port;
    if (target.front() == '[')
    {
        const auto close = target.find(']');
        if (close == std::string::npos) return false;
        out_host = target.substr(1, close - 1);
        if (close + 1 < target.size() && target[close + 1] == ':')
        {
            try
            {
                out_port = std::stoi(target.substr(close + 2));
            }
            catch (...)
            {
                return false;
            }
        }
    }
    else
    {
        const auto colon = target.rfind(':');
        if (colon != std::string::npos)
        {
            out_host = target.substr(0, colon);
            try
            {
                out_port = std::stoi(target.substr(colon + 1));
            }
            catch (...)
            {
                return false;
            }
        }
        else
        {
            out_host = target;
        }
    }
    return !out_host.empty() && out_port >= 1 && out_port <= 65535;
}

int ConnectTcpWithTimeout(const std::string& host, int port, int timeout_seconds, std::string& out_error)
{
    struct addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo* res = nullptr;
    const auto port_str = std::to_string(port);
    const int gai = ::getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
    if (gai != 0 || !res)
    {
        out_error = std::string("DNS 解析失败: ") + gai_strerror(gai);
        return -1;
    }

    int connected_fd = -1;
    std::string last_err = "连接失败";
    for (auto* p = res; p != nullptr; p = p->ai_next)
    {
        const int fd = static_cast<int>(::socket(p->ai_family, p->ai_socktype, p->ai_protocol));
        if (fd < 0) continue;

#ifdef _WIN32
        u_long nb = 1;
        ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &nb);
#else
        const int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#endif
        const int rc = ::connect(fd, p->ai_addr, static_cast<socklen_t>(p->ai_addrlen));
        bool ok = false;
        if (rc == 0)
        {
            ok = true;
        }
        else
        {
#ifdef _WIN32
            const int err = WSAGetLastError();
            const bool in_progress = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
            const bool in_progress = (errno == EINPROGRESS);
#endif
            if (in_progress)
            {
                pollfd pfd{};
                pfd.fd = fd;
                pfd.events = POLLOUT;
#ifdef _WIN32
                const int prc = ::WSAPoll(&pfd, 1, timeout_seconds * 1000);
#else
                const int prc = ::poll(&pfd, 1, timeout_seconds * 1000);
#endif
                if (prc > 0)
                {
                    int so_err = 0;
                    socklen_t len = sizeof(so_err);
                    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &len) == 0 &&
                        so_err == 0)
                    {
                        ok = true;
                    }
                    else
                    {
                        last_err = "TCP 连接被拒绝或不可达";
                    }
                }
                else if (prc == 0)
                {
                    last_err = "TCP 连接超时";
                }
            }
            else
            {
                last_err = "TCP 连接失败";
            }
        }

        if (ok)
        {
#ifdef _WIN32
            u_long nb0 = 0;
            ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &nb0);
#else
            const int flags0 = ::fcntl(fd, F_GETFL, 0);
            if (flags0 >= 0) ::fcntl(fd, F_SETFL, flags0 & ~O_NONBLOCK);
#endif
            connected_fd = fd;
            break;
        }
        CloseSocketFd(fd);
    }

    ::freeaddrinfo(res);
    if (connected_fd < 0) out_error = last_err;
    return connected_fd;
}

int InspectTlsCertDays(const std::string& host, int port, int timeout_seconds, std::string* out_subject = nullptr, std::string* out_error = nullptr)
{
    std::string tcp_err;
    const int fd = ConnectTcpWithTimeout(host, port, timeout_seconds, tcp_err);
    if (fd < 0)
    {
        if (out_error) *out_error = tcp_err;
        return -9999;
    }

#ifndef _WIN32
    struct timeval tv{};
    tv.tv_sec = timeout_seconds;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif

    SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx)
    {
        CloseSocketFd(fd);
        if (out_error) *out_error = "OpenSSL 初始化失败";
        return -9999;
    }
    SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, nullptr);

    SSL* ssl = SSL_new(ctx);
    SSL_set_fd(ssl, fd);
    SSL_set_tlsext_host_name(ssl, host.c_str());

    int days_remaining = -9999;
    if (SSL_connect(ssl) == 1)
    {
        X509* cert = SSL_get1_peer_certificate(ssl);
        if (cert)
        {
            if (out_subject)
            {
                X509_NAME* subj = X509_get_subject_name(cert);
                char cn[256]{};
                if (subj && X509_NAME_get_text_by_NID(subj, NID_commonName, cn, sizeof(cn)) > 0)
                {
                    *out_subject = std::string(cn);
                }
            }
            const ASN1_TIME* not_after = X509_get0_notAfter(cert);
            int pday = 0;
            int psec = 0;
            if (not_after && ASN1_TIME_diff(&pday, &psec, nullptr, not_after) == 1)
            {
                days_remaining = pday;
            }
            X509_free(cert);
        }
        else if (out_error)
        {
            *out_error = "远端未返回 TLS 证书";
        }
        SSL_shutdown(ssl);
    }
    else if (out_error)
    {
        *out_error = "TLS 握手失败";
    }

    SSL_free(ssl);
    SSL_CTX_free(ctx);
    CloseSocketFd(fd);
    return days_remaining;
}

std::size_t CurlWriteCap(char* ptr, std::size_t size, std::size_t nmemb, void* userdata)
{
    const auto total = size * nmemb;
    auto* buf = static_cast<std::string*>(userdata);
    if (buf && buf->size() < kMaxHttpProbeBodyBytes)
    {
        const auto room = kMaxHttpProbeBodyBytes - buf->size();
        buf->append(ptr, std::min(total, room));
    }
    return total;
}

MonitorRecord RowToMonitorRecord(sqlite3_stmt* stmt)
{
    MonitorRecord r;
    r.id = ColText(stmt, 0);
    r.name = ColText(stmt, 1);
    r.type = ColText(stmt, 2);
    r.target = ColText(stmt, 3);
    r.enabled = sqlite3_column_int(stmt, 4) != 0;
    r.interval_seconds = sqlite3_column_int(stmt, 5);
    r.timeout_seconds = sqlite3_column_int(stmt, 6);
    r.expected_status = sqlite3_column_int(stmt, 7);
    r.keyword = ColText(stmt, 8);
    r.verify_tls = sqlite3_column_int(stmt, 9) != 0;
    r.tls_warn_days = sqlite3_column_int(stmt, 10);
    r.alert_enabled = sqlite3_column_int(stmt, 11) != 0;
    r.alert_fail_threshold = sqlite3_column_int(stmt, 12);
    r.alert_webhook_url = ColText(stmt, 13);
    r.alert_channel = ColText(stmt, 14);
    r.current_status = ColText(stmt, 15);
    r.consecutive_failures = sqlite3_column_int(stmt, 16);
    r.alert_active = sqlite3_column_int(stmt, 17) != 0;
    r.last_check_ms = static_cast<std::int64_t>(sqlite3_column_int64(stmt, 18));
    r.last_latency_ms = sqlite3_column_int(stmt, 19);
    r.last_message = ColText(stmt, 20);
    r.last_cert_days = sqlite3_column_int(stmt, 21);
    r.created_at_ms = static_cast<std::int64_t>(sqlite3_column_int64(stmt, 22));
    r.updated_at_ms = static_cast<std::int64_t>(sqlite3_column_int64(stmt, 23));
    return r;
}

nlohmann::json MonitorRecordToBaseJson(const MonitorRecord& r)
{
    return {
        {"id", r.id},
        {"name", r.name},
        {"type", r.type},
        {"target", r.target},
        {"enabled", r.enabled},
        {"intervalSeconds", r.interval_seconds},
        {"timeoutSeconds", r.timeout_seconds},
        {"expectedStatus", r.expected_status},
        {"keyword", r.keyword},
        {"verifyTls", r.verify_tls},
        {"tlsWarnDays", r.tls_warn_days},
        {"alertEnabled", r.alert_enabled},
        {"alertFailThreshold", r.alert_fail_threshold},
        {"alertWebhookUrl", r.alert_webhook_url},
        {"alertChannel", r.alert_channel},
        {"currentStatus", r.current_status},
        {"consecutiveFailures", r.consecutive_failures},
        {"alertActive", r.alert_active},
        {"lastCheckMs", r.last_check_ms},
        {"lastLatencyMs", r.last_latency_ms},
        {"lastMessage", r.last_message},
        {"lastCertDays", r.last_cert_days == -9999 ? nlohmann::json(nullptr) : nlohmann::json(r.last_cert_days)},
        {"createdAtMs", r.created_at_ms},
        {"updatedAtMs", r.updated_at_ms},
    };
}
} // namespace

WatchdogService::WatchdogService(std::filesystem::path db_path, bool start_worker, ProbeFn custom_probe)
    : db_path_(std::move(db_path)),
      probe_fn_(custom_probe ? std::move(custom_probe) : ProbeFn(ExecuteProbe))
{
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();
        const auto now = NowMs();
        for (const auto& m : LoadAllMonitorsUnlocked())
        {
            if (m.enabled)
            {
                const std::int64_t due = m.last_check_ms > 0
                                             ? (m.last_check_ms + static_cast<std::int64_t>(m.interval_seconds) * std::int64_t{1000})
                                             : (now + 1500);
                next_due_ms_[m.id] = std::max<std::int64_t>(now + 1000, due);
            }
        }
    }
    if (start_worker)
    {
        scheduler_thread_ = std::jthread([this](std::stop_token token) { RunSchedulerLoop(token); });
    }
}

WatchdogService::~WatchdogService()
{
    Stop();
    std::lock_guard lock(mutex_);
    CloseDatabaseUnlocked();
}

void WatchdogService::SetEventCallback(EventCallback callback)
{
    std::lock_guard lock(callback_mutex_);
    event_callback_ = std::move(callback);
}

void WatchdogService::Stop()
{
    if (scheduler_thread_.joinable())
    {
        scheduler_thread_.request_stop();
        scheduler_cv_.notify_all();
        scheduler_thread_.join();
    }
}

void WatchdogService::EmitEvent(const nlohmann::json& event) const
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

void WatchdogService::EnsureDatabaseUnlocked()
{
    if (db_) return;
    std::filesystem::create_directories(db_path_.parent_path());
    if (sqlite3_open(db_path_.string().c_str(), &db_) != SQLITE_OK)
    {
        std::string msg = db_ ? sqlite3_errmsg(db_) : "unknown sqlite error";
        if (db_) sqlite3_close(db_);
        db_ = nullptr;
        throw std::runtime_error("打开监控数据库失败: " + msg);
    }
    ExecSql(db_, "PRAGMA journal_mode=WAL;");
    ExecSql(db_, "PRAGMA synchronous=NORMAL;");
    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS watchdog_monitors ("
            "id TEXT PRIMARY KEY,"
            "name TEXT NOT NULL,"
            "type TEXT NOT NULL DEFAULT 'http',"
            "target TEXT NOT NULL,"
            "enabled INTEGER NOT NULL DEFAULT 1,"
            "interval_seconds INTEGER NOT NULL DEFAULT 60,"
            "timeout_seconds INTEGER NOT NULL DEFAULT 10,"
            "expected_status INTEGER NOT NULL DEFAULT 0,"
            "keyword TEXT NOT NULL DEFAULT '',"
            "verify_tls INTEGER NOT NULL DEFAULT 1,"
            "tls_warn_days INTEGER NOT NULL DEFAULT 14,"
            "alert_enabled INTEGER NOT NULL DEFAULT 0,"
            "alert_fail_threshold INTEGER NOT NULL DEFAULT 2,"
            "alert_webhook_url TEXT NOT NULL DEFAULT '',"
            "alert_channel TEXT NOT NULL DEFAULT 'generic',"
            "current_status TEXT NOT NULL DEFAULT 'unknown',"
            "consecutive_failures INTEGER NOT NULL DEFAULT 0,"
            "alert_active INTEGER NOT NULL DEFAULT 0,"
            "last_check_ms INTEGER NOT NULL DEFAULT 0,"
            "last_latency_ms INTEGER NOT NULL DEFAULT 0,"
            "last_message TEXT NOT NULL DEFAULT '',"
            "last_cert_days INTEGER NOT NULL DEFAULT -9999,"
            "created_at_ms INTEGER NOT NULL,"
            "updated_at_ms INTEGER NOT NULL"
            ");");
    ExecSql(db_,
            "CREATE TABLE IF NOT EXISTS watchdog_checks ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "monitor_id TEXT NOT NULL,"
            "status TEXT NOT NULL,"
            "latency_ms INTEGER NOT NULL DEFAULT 0,"
            "status_code INTEGER NOT NULL DEFAULT 0,"
            "cert_days_remaining INTEGER NOT NULL DEFAULT -9999,"
            "message TEXT NOT NULL DEFAULT '',"
            "checked_at_ms INTEGER NOT NULL"
            ");");
    ExecSql(db_, "CREATE INDEX IF NOT EXISTS idx_wd_checks_mon_time ON watchdog_checks(monitor_id, checked_at_ms DESC);");
}

void WatchdogService::CloseDatabaseUnlocked()
{
    if (db_)
    {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

std::optional<MonitorRecord> WatchdogService::LoadMonitorUnlocked(const std::string& id)
{
    EnsureDatabaseUnlocked();
    const auto stmt = Prepare(
        db_,
        "SELECT id, name, type, target, enabled, interval_seconds, timeout_seconds, expected_status, keyword, "
        "verify_tls, tls_warn_days, alert_enabled, alert_fail_threshold, alert_webhook_url, alert_channel, "
        "current_status, consecutive_failures, alert_active, last_check_ms, last_latency_ms, last_message, "
        "last_cert_days, created_at_ms, updated_at_ms FROM watchdog_monitors WHERE id = ?");
    sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
    return RowToMonitorRecord(stmt.stmt);
}

std::vector<MonitorRecord> WatchdogService::LoadAllMonitorsUnlocked()
{
    EnsureDatabaseUnlocked();
    std::vector<MonitorRecord> out;
    const auto stmt = Prepare(
        db_,
        "SELECT id, name, type, target, enabled, interval_seconds, timeout_seconds, expected_status, keyword, "
        "verify_tls, tls_warn_days, alert_enabled, alert_fail_threshold, alert_webhook_url, alert_channel, "
        "current_status, consecutive_failures, alert_active, last_check_ms, last_latency_ms, last_message, "
        "last_cert_days, created_at_ms, updated_at_ms FROM watchdog_monitors ORDER BY created_at_ms DESC");
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
    {
        out.push_back(RowToMonitorRecord(stmt.stmt));
    }
    return out;
}

nlohmann::json WatchdogService::BuildMonitorSummaryUnlocked(const MonitorRecord& rec)
{
    auto item = MonitorRecordToBaseJson(rec);
    const auto now = NowMs();
    const auto cutoff_24h = now - 86400LL * 1000LL;
    const auto cutoff_7d = now - 7LL * 86400LL * 1000LL;

    int total_24h = 0;
    int ok_24h = 0;
    int total_7d = 0;
    int ok_7d = 0;
    std::int64_t sum_latency_24h = 0;

    {
        const auto s = Prepare(
            db_, "SELECT status, latency_ms, checked_at_ms FROM watchdog_checks WHERE monitor_id = ? AND checked_at_ms >= ?");
        sqlite3_bind_text(s.stmt, 1, rec.id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(s.stmt, 2, cutoff_7d);
        while (sqlite3_step(s.stmt) == SQLITE_ROW)
        {
            const auto st = ColText(s.stmt, 0);
            const int lat = sqlite3_column_int(s.stmt, 1);
            const auto ts = static_cast<std::int64_t>(sqlite3_column_int64(s.stmt, 2));
            const bool is_ok = (st == "up" || st == "degraded");
            ++total_7d;
            if (is_ok) ++ok_7d;
            if (ts >= cutoff_24h)
            {
                ++total_24h;
                if (is_ok)
                {
                    ++ok_24h;
                    sum_latency_24h += lat;
                }
            }
        }
    }

    nlohmann::json heartbeats = nlohmann::json::array();
    {
        const auto hb = Prepare(
            db_,
            "SELECT status, latency_ms, status_code, message, checked_at_ms "
            "FROM watchdog_checks WHERE monitor_id = ? ORDER BY checked_at_ms DESC LIMIT 30");
        sqlite3_bind_text(hb.stmt, 1, rec.id.c_str(), -1, SQLITE_TRANSIENT);
        std::vector<nlohmann::json> rev;
        while (sqlite3_step(hb.stmt) == SQLITE_ROW)
        {
            rev.push_back({
                {"status", ColText(hb.stmt, 0)},
                {"latencyMs", sqlite3_column_int(hb.stmt, 1)},
                {"statusCode", sqlite3_column_int(hb.stmt, 2)},
                {"message", ColText(hb.stmt, 3)},
                {"checkedAtMs", static_cast<std::int64_t>(sqlite3_column_int64(hb.stmt, 4))},
            });
        }
        std::reverse(rev.begin(), rev.end());
        for (auto& h : rev) heartbeats.push_back(std::move(h));
    }

    item["uptime24h"] = total_24h > 0 ? nlohmann::json(std::round((ok_24h * 10000.0) / total_24h) / 100.0) : nlohmann::json(nullptr);
    item["uptime7d"] = total_7d > 0 ? nlohmann::json(std::round((ok_7d * 10000.0) / total_7d) / 100.0) : nlohmann::json(nullptr);
    item["avgLatency24h"] = ok_24h > 0 ? nlohmann::json(static_cast<int>(sum_latency_24h / ok_24h)) : nlohmann::json(nullptr);
    item["heartbeats"] = std::move(heartbeats);
    return item;
}

nlohmann::json WatchdogService::ListMonitors()
{
    std::lock_guard lock(mutex_);
    EnsureDatabaseUnlocked();
    nlohmann::json list = nlohmann::json::array();
    for (const auto& rec : LoadAllMonitorsUnlocked())
    {
        list.push_back(BuildMonitorSummaryUnlocked(rec));
    }
    return {{"ok", true}, {"monitors", std::move(list)}};
}

std::optional<nlohmann::json> WatchdogService::GetMonitorDetail(const std::string& id, int history_limit)
{
    if (id.empty()) return std::nullopt;
    history_limit = std::clamp(history_limit, 10, 300);

    std::lock_guard lock(mutex_);
    const auto rec = LoadMonitorUnlocked(id);
    if (!rec.has_value()) return std::nullopt;

    auto summary = BuildMonitorSummaryUnlocked(*rec);
    nlohmann::json checks = nlohmann::json::array();
    {
        const auto stmt = Prepare(
            db_,
            "SELECT id, status, latency_ms, status_code, cert_days_remaining, message, checked_at_ms "
            "FROM watchdog_checks WHERE monitor_id = ? ORDER BY checked_at_ms DESC LIMIT ?");
        sqlite3_bind_text(stmt.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 2, history_limit);
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW)
        {
            const int cert_days = sqlite3_column_int(stmt.stmt, 4);
            checks.push_back({
                {"id", static_cast<std::int64_t>(sqlite3_column_int64(stmt.stmt, 0))},
                {"status", ColText(stmt.stmt, 1)},
                {"latencyMs", sqlite3_column_int(stmt.stmt, 2)},
                {"statusCode", sqlite3_column_int(stmt.stmt, 3)},
                {"certDaysRemaining", cert_days == -9999 ? nlohmann::json(nullptr) : nlohmann::json(cert_days)},
                {"message", ColText(stmt.stmt, 5)},
                {"checkedAtMs", static_cast<std::int64_t>(sqlite3_column_int64(stmt.stmt, 6))},
            });
        }
    }

    return nlohmann::json{
        {"ok", true},
        {"monitor", std::move(summary)},
        {"checks", std::move(checks)},
    };
}

nlohmann::json WatchdogService::CreateMonitor(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("参数格式无效。");

    MonitorRecord rec;
    rec.id = GenerateId();
    rec.name = Trim(payload.value("name", std::string{}));
    rec.type = ToLowerAscii(Trim(payload.value("type", std::string("http"))));
    if (rec.type != "http" && rec.type != "tcp" && rec.type != "tls")
    {
        throw std::invalid_argument("探测类型仅支持 http、tcp 或 tls。");
    }
    rec.target = Trim(payload.value("target", std::string{}));
    if (rec.target.empty()) throw std::invalid_argument("探测目标地址不能为空。");
    if (rec.type == "http" && !rec.target.starts_with("http://") && !rec.target.starts_with("https://"))
    {
        rec.target = "https://" + rec.target;
    }
    if (rec.name.empty()) rec.name = rec.target;

    rec.enabled = payload.value("enabled", true);
    rec.interval_seconds = std::clamp(payload.value("intervalSeconds", 60), 10, 86400);
    rec.timeout_seconds = std::clamp(payload.value("timeoutSeconds", 10), 2, 30);
    rec.expected_status = std::clamp(payload.value("expectedStatus", 0), 0, 599);
    rec.keyword = Trim(payload.value("keyword", std::string{}));
    rec.verify_tls = payload.value("verifyTls", true);
    rec.tls_warn_days = std::clamp(payload.value("tlsWarnDays", 14), 1, 180);
    rec.alert_enabled = payload.value("alertEnabled", false);
    rec.alert_fail_threshold = std::clamp(payload.value("alertFailThreshold", 2), 1, 20);
    rec.alert_webhook_url = Trim(payload.value("alertWebhookUrl", std::string{}));
    rec.alert_channel = ToLowerAscii(Trim(payload.value("alertChannel", std::string("generic"))));
    if (rec.alert_channel != "generic" && rec.alert_channel != "feishu" && rec.alert_channel != "dingtalk" &&
        rec.alert_channel != "slack" && rec.alert_channel != "bark")
    {
        rec.alert_channel = "generic";
    }

    const auto now = NowMs();
    rec.created_at_ms = now;
    rec.updated_at_ms = now;

    nlohmann::json summary;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto stmt = Prepare(
            db_,
            "INSERT INTO watchdog_monitors "
            "(id, name, type, target, enabled, interval_seconds, timeout_seconds, expected_status, keyword, "
            "verify_tls, tls_warn_days, alert_enabled, alert_fail_threshold, alert_webhook_url, alert_channel, "
            "current_status, consecutive_failures, alert_active, last_check_ms, last_latency_ms, last_message, "
            "last_cert_days, created_at_ms, updated_at_ms) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 'unknown', 0, 0, 0, 0, '', -9999, ?, ?)");
        sqlite3_bind_text(stmt.stmt, 1, rec.id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, rec.name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, rec.type.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 4, rec.target.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 5, rec.enabled ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 6, rec.interval_seconds);
        sqlite3_bind_int(stmt.stmt, 7, rec.timeout_seconds);
        sqlite3_bind_int(stmt.stmt, 8, rec.expected_status);
        sqlite3_bind_text(stmt.stmt, 9, rec.keyword.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 10, rec.verify_tls ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 11, rec.tls_warn_days);
        sqlite3_bind_int(stmt.stmt, 12, rec.alert_enabled ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 13, rec.alert_fail_threshold);
        sqlite3_bind_text(stmt.stmt, 14, rec.alert_webhook_url.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 15, rec.alert_channel.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt.stmt, 16, now);
        sqlite3_bind_int64(stmt.stmt, 17, now);
        if (sqlite3_step(stmt.stmt) != SQLITE_DONE)
        {
            throw std::runtime_error(std::string("创建监控项失败: ") + sqlite3_errmsg(db_));
        }

        if (rec.enabled)
        {
            next_due_ms_[rec.id] = now; // probe immediately on next scheduler wake
        }
        summary = BuildMonitorSummaryUnlocked(rec);
    }

    scheduler_cv_.notify_all();
    EmitEvent({{"type", "monitor_saved"}, {"monitor", summary}});
    return {{"ok", true}, {"monitor", std::move(summary)}};
}

std::optional<nlohmann::json> WatchdogService::UpdateMonitor(const std::string& id, const nlohmann::json& payload)
{
    if (id.empty() || !payload.is_object()) return std::nullopt;
    nlohmann::json summary;
    {
        std::lock_guard lock(mutex_);
        auto opt = LoadMonitorUnlocked(id);
        if (!opt.has_value()) return std::nullopt;
        MonitorRecord rec = *opt;

        if (payload.contains("name")) rec.name = Trim(payload.value("name", rec.name));
        if (payload.contains("type"))
        {
            const auto t = ToLowerAscii(Trim(payload.value("type", rec.type)));
            if (t != "http" && t != "tcp" && t != "tls") throw std::invalid_argument("不支持的探测类型。");
            rec.type = t;
        }
        if (payload.contains("target"))
        {
            rec.target = Trim(payload.value("target", rec.target));
            if (rec.target.empty()) throw std::invalid_argument("探测目标地址不能为空。");
            if (rec.type == "http" && !rec.target.starts_with("http://") && !rec.target.starts_with("https://"))
            {
                rec.target = "https://" + rec.target;
            }
        }
        if (rec.name.empty()) rec.name = rec.target;
        if (payload.contains("enabled")) rec.enabled = payload.value("enabled", rec.enabled);
        if (payload.contains("intervalSeconds"))
            rec.interval_seconds = std::clamp(payload.value("intervalSeconds", rec.interval_seconds), 10, 86400);
        if (payload.contains("timeoutSeconds"))
            rec.timeout_seconds = std::clamp(payload.value("timeoutSeconds", rec.timeout_seconds), 2, 30);
        if (payload.contains("expectedStatus"))
            rec.expected_status = std::clamp(payload.value("expectedStatus", rec.expected_status), 0, 599);
        if (payload.contains("keyword")) rec.keyword = Trim(payload.value("keyword", rec.keyword));
        if (payload.contains("verifyTls")) rec.verify_tls = payload.value("verifyTls", rec.verify_tls);
        if (payload.contains("tlsWarnDays"))
            rec.tls_warn_days = std::clamp(payload.value("tlsWarnDays", rec.tls_warn_days), 1, 180);
        if (payload.contains("alertEnabled")) rec.alert_enabled = payload.value("alertEnabled", rec.alert_enabled);
        if (payload.contains("alertFailThreshold"))
            rec.alert_fail_threshold = std::clamp(payload.value("alertFailThreshold", rec.alert_fail_threshold), 1, 20);
        if (payload.contains("alertWebhookUrl"))
            rec.alert_webhook_url = Trim(payload.value("alertWebhookUrl", rec.alert_webhook_url));
        if (payload.contains("alertChannel"))
            rec.alert_channel = ToLowerAscii(Trim(payload.value("alertChannel", rec.alert_channel)));

        rec.updated_at_ms = NowMs();

        const auto stmt = Prepare(
            db_,
            "UPDATE watchdog_monitors SET name = ?, type = ?, target = ?, enabled = ?, interval_seconds = ?, "
            "timeout_seconds = ?, expected_status = ?, keyword = ?, verify_tls = ?, tls_warn_days = ?, "
            "alert_enabled = ?, alert_fail_threshold = ?, alert_webhook_url = ?, alert_channel = ?, updated_at_ms = ? "
            "WHERE id = ?");
        sqlite3_bind_text(stmt.stmt, 1, rec.name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, rec.type.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, rec.target.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 4, rec.enabled ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 5, rec.interval_seconds);
        sqlite3_bind_int(stmt.stmt, 6, rec.timeout_seconds);
        sqlite3_bind_int(stmt.stmt, 7, rec.expected_status);
        sqlite3_bind_text(stmt.stmt, 8, rec.keyword.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.stmt, 9, rec.verify_tls ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 10, rec.tls_warn_days);
        sqlite3_bind_int(stmt.stmt, 11, rec.alert_enabled ? 1 : 0);
        sqlite3_bind_int(stmt.stmt, 12, rec.alert_fail_threshold);
        sqlite3_bind_text(stmt.stmt, 13, rec.alert_webhook_url.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 14, rec.alert_channel.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt.stmt, 15, rec.updated_at_ms);
        sqlite3_bind_text(stmt.stmt, 16, rec.id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt.stmt);

        if (rec.enabled)
        {
            next_due_ms_[rec.id] = NowMs() + 500;
        }
        else
        {
            next_due_ms_.erase(rec.id);
        }
        summary = BuildMonitorSummaryUnlocked(rec);
    }

    scheduler_cv_.notify_all();
    EmitEvent({{"type", "monitor_saved"}, {"monitor", summary}});
    return summary;
}

bool WatchdogService::DeleteMonitor(const std::string& id)
{
    if (id.empty()) return false;
    bool deleted = false;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto del_chk = Prepare(db_, "DELETE FROM watchdog_checks WHERE monitor_id = ?");
        sqlite3_bind_text(del_chk.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del_chk.stmt);

        const auto del_mon = Prepare(db_, "DELETE FROM watchdog_monitors WHERE id = ?");
        sqlite3_bind_text(del_mon.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del_mon.stmt);
        deleted = sqlite3_changes(db_) > 0;
        next_due_ms_.erase(id);
    }

    if (deleted)
    {
        EmitEvent({{"type", "monitor_deleted"}, {"id", id}});
    }
    return deleted;
}

ProbeOutcome WatchdogService::ExecuteProbe(const MonitorRecord& monitor)
{
    ProbeOutcome out;
    const auto start = std::chrono::steady_clock::now();

    if (monitor.type == "tcp")
    {
        std::string host;
        int port = 80;
        if (!ParseHostPort(monitor.target, 80, host, port))
        {
            out.status = "down";
            out.message = "TCP 目标格式无效（示例：192.168.1.1:22）";
            return out;
        }
        std::string err;
        const int fd = ConnectTcpWithTimeout(host, port, monitor.timeout_seconds, err);
        out.latency_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
        if (fd >= 0)
        {
            CloseSocketFd(fd);
            out.status = "up";
            out.message = "TCP " + host + ":" + std::to_string(port) + " 连通正常";
        }
        else
        {
            out.status = "down";
            out.message = err;
        }
        return out;
    }

    if (monitor.type == "tls")
    {
        std::string host;
        int port = 443;
        if (!ParseHostPort(monitor.target, 443, host, port))
        {
            out.status = "down";
            out.message = "TLS 目标格式无效（示例：example.com:443）";
            return out;
        }
        std::string subject;
        std::string err;
        const int days = InspectTlsCertDays(host, port, monitor.timeout_seconds, &subject, &err);
        out.latency_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
        out.cert_days_remaining = days;
        if (days == -9999)
        {
            out.status = "down";
            out.message = err.empty() ? "无法获取证书信息" : err;
        }
        else if (days <= 0)
        {
            out.status = "down";
            out.message = "证书已过期（" + std::to_string(days) + " 天）" + (subject.empty() ? "" : " · CN=" + subject);
        }
        else if (days <= monitor.tls_warn_days)
        {
            out.status = "degraded";
            out.message = "证书即将过期：剩余 " + std::to_string(days) + " 天" + (subject.empty() ? "" : " · CN=" + subject);
        }
        else
        {
            out.status = "up";
            out.message = "证书有效：剩余 " + std::to_string(days) + " 天" + (subject.empty() ? "" : " · CN=" + subject);
        }
        return out;
    }

    // HTTP / HTTPS probe via libcurl
    CURL* curl = curl_easy_init();
    if (!curl)
    {
        out.status = "down";
        out.message = "libcurl 初始化失败";
        return out;
    }

    std::string response_body;
    char errbuf[CURL_ERROR_SIZE]{};
    curl_easy_setopt(curl, CURLOPT_URL, monitor.target.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(monitor.timeout_seconds));
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, static_cast<long>(monitor.timeout_seconds));
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "SpaceStation-Watchdog/1.0");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteCap);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    if (!monitor.verify_tls)
    {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }

    const CURLcode rc = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);

    out.latency_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    out.status_code = static_cast<int>(http_code);

    if (rc != CURLE_OK)
    {
        out.status = "down";
        out.message = errbuf[0] ? std::string(errbuf) : std::string(curl_easy_strerror(rc));
        return out;
    }

    const bool status_ok = monitor.expected_status > 0 ? (out.status_code == monitor.expected_status)
                                                       : (out.status_code >= 200 && out.status_code < 400);
    if (!status_ok)
    {
        out.status = "down";
        out.message = "HTTP 状态码不符：返回 " + std::to_string(out.status_code) +
                      (monitor.expected_status > 0 ? "（期望 " + std::to_string(monitor.expected_status) + "）" : "");
        return out;
    }

    if (!monitor.keyword.empty() && response_body.find(monitor.keyword) == std::string::npos)
    {
        out.status = "down";
        out.message = "HTTP " + std::to_string(out.status_code) + " 但响应体未包含关键词：" + monitor.keyword;
        return out;
    }

    // For HTTPS targets, also inspect certificate expiry days
    if (ToLowerAscii(monitor.target).starts_with("https://"))
    {
        std::string host;
        int port = 443;
        if (ParseHostPort(monitor.target, 443, host, port))
        {
            const int cert_days = InspectTlsCertDays(host, port, std::min(monitor.timeout_seconds, 5));
            if (cert_days != -9999)
            {
                out.cert_days_remaining = cert_days;
                if (cert_days <= monitor.tls_warn_days)
                {
                    out.status = "degraded";
                    out.message = "HTTP " + std::to_string(out.status_code) + " · 证书仅剩 " + std::to_string(cert_days) + " 天";
                    return out;
                }
            }
        }
    }

    out.status = "up";
    out.message = "HTTP " + std::to_string(out.status_code) + " 正常";
    return out;
}

nlohmann::json WatchdogService::BuildAlertPayload(const std::string& channel,
                                                  const MonitorRecord& monitor,
                                                  const ProbeOutcome& outcome,
                                                  bool recovered)
{
    const std::string title = recovered
                                  ? "[恢复] " + monitor.name + " 已恢复正常"
                                  : "[告警] " + monitor.name + " 探测异常";
    const std::string detail =
        title + "\n目标: " + monitor.target + "\n状态: " + outcome.status + " (" + outcome.message + ")" +
        "\n延时: " + std::to_string(outcome.latency_ms) + " ms\n时间: " + CurrentIsoUtc();

    if (channel == "feishu")
    {
        return {{"msg_type", "text"}, {"content", {{"text", detail}}}};
    }
    if (channel == "dingtalk")
    {
        return {{"msgtype", "text"}, {"text", {{"content", detail}}}};
    }
    if (channel == "slack")
    {
        return {{"text", detail}};
    }
    if (channel == "bark")
    {
        return {
            {"title", title},
            {"body", monitor.target + " · " + outcome.message},
            {"group", "SpaceStation"},
        };
    }
    return {
        {"event", recovered ? "recovered" : "alert"},
        {"monitorId", monitor.id},
        {"name", monitor.name},
        {"type", monitor.type},
        {"target", monitor.target},
        {"status", outcome.status},
        {"statusCode", outcome.status_code},
        {"latencyMs", outcome.latency_ms},
        {"message", outcome.message},
        {"timestamp", CurrentIsoUtc()},
    };
}

void WatchdogService::DispatchAlertWebhook(const MonitorRecord& monitor, const ProbeOutcome& outcome, bool recovered)
{
    if (!monitor.alert_enabled || monitor.alert_webhook_url.empty()) return;
    const auto payload = BuildAlertPayload(monitor.alert_channel, monitor, outcome, recovered).dump();

    CURL* curl = curl_easy_init();
    if (!curl) return;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");
    std::string resp;
    curl_easy_setopt(curl, CURLOPT_URL, monitor.alert_webhook_url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(payload.size()));
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteCap);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
    (void)curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
}

nlohmann::json WatchdogService::SendTestAlert(const std::string& channel, const std::string& webhook_url)
{
    const auto url = Trim(webhook_url);
    if (url.empty() || (!url.starts_with("http://") && !url.starts_with("https://")))
    {
        throw std::invalid_argument("请输入有效的 HTTP/HTTPS Webhook 告警地址。");
    }

    MonitorRecord dummy;
    dummy.id = "test";
    dummy.name = "Space Station 探活哨兵测试";
    dummy.type = "http";
    dummy.target = "https://example.com";
    dummy.alert_channel = ToLowerAscii(Trim(channel));
    dummy.alert_webhook_url = url;

    ProbeOutcome outcome;
    outcome.status = "up";
    outcome.status_code = 200;
    outcome.latency_ms = 28;
    outcome.message = "这是一条来自 Space Station 探活哨兵的测试告警消息";

    const auto payload = BuildAlertPayload(dummy.alert_channel, dummy, outcome, false).dump();
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("libcurl 初始化失败。");

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");
    std::string resp;
    char errbuf[CURL_ERROR_SIZE]{};
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(payload.size()));
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteCap);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);

    const CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (rc != CURLE_OK)
    {
        throw std::runtime_error(std::string("发送测试告警失败: ") + (errbuf[0] ? errbuf : curl_easy_strerror(rc)));
    }
    return {
        {"ok", code >= 200 && code < 400},
        {"statusCode", static_cast<int>(code)},
        {"responsePreview", resp.substr(0, 300)},
    };
}

nlohmann::json WatchdogService::RecordProbeResult(const MonitorRecord& before, const ProbeOutcome& outcome)
{
    const auto now = NowMs();
    MonitorRecord updated = before;
    updated.current_status = outcome.status;
    updated.last_check_ms = now;
    updated.last_latency_ms = outcome.latency_ms;
    updated.last_message = outcome.message;
    updated.last_cert_days = outcome.cert_days_remaining;

    bool should_fire_down_alert = false;
    bool should_fire_recovery_alert = false;

    if (outcome.status == "down")
    {
        updated.consecutive_failures += 1;
        if (updated.alert_enabled && !updated.alert_active &&
            updated.consecutive_failures >= std::max(1, updated.alert_fail_threshold))
        {
            updated.alert_active = true;
            should_fire_down_alert = true;
        }
    }
    else
    {
        if (updated.alert_enabled && updated.alert_active)
        {
            updated.alert_active = false;
            should_fire_recovery_alert = true;
        }
        updated.consecutive_failures = 0;
    }

    nlohmann::json summary;
    nlohmann::json check_entry;
    {
        std::lock_guard lock(mutex_);
        EnsureDatabaseUnlocked();

        const auto ins = Prepare(
            db_,
            "INSERT INTO watchdog_checks (monitor_id, status, latency_ms, status_code, cert_days_remaining, message, checked_at_ms) "
            "VALUES (?, ?, ?, ?, ?, ?, ?)");
        sqlite3_bind_text(ins.stmt, 1, updated.id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins.stmt, 2, outcome.status.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(ins.stmt, 3, outcome.latency_ms);
        sqlite3_bind_int(ins.stmt, 4, outcome.status_code);
        sqlite3_bind_int(ins.stmt, 5, outcome.cert_days_remaining);
        sqlite3_bind_text(ins.stmt, 6, outcome.message.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(ins.stmt, 7, now);
        sqlite3_step(ins.stmt);
        const auto check_id = static_cast<std::int64_t>(sqlite3_last_insert_rowid(db_));

        const auto upd = Prepare(
            db_,
            "UPDATE watchdog_monitors SET current_status = ?, consecutive_failures = ?, alert_active = ?, "
            "last_check_ms = ?, last_latency_ms = ?, last_message = ?, last_cert_days = ? WHERE id = ?");
        sqlite3_bind_text(upd.stmt, 1, updated.current_status.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(upd.stmt, 2, updated.consecutive_failures);
        sqlite3_bind_int(upd.stmt, 3, updated.alert_active ? 1 : 0);
        sqlite3_bind_int64(upd.stmt, 4, updated.last_check_ms);
        sqlite3_bind_int(upd.stmt, 5, updated.last_latency_ms);
        sqlite3_bind_text(upd.stmt, 6, updated.last_message.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(upd.stmt, 7, updated.last_cert_days);
        sqlite3_bind_text(upd.stmt, 8, updated.id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(upd.stmt);

        const auto prune = Prepare(
            db_,
            "DELETE FROM watchdog_checks WHERE id IN ("
            "SELECT id FROM watchdog_checks WHERE monitor_id = ? ORDER BY checked_at_ms DESC LIMIT -1 OFFSET ?)");
        sqlite3_bind_text(prune.stmt, 1, updated.id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(prune.stmt, 2, kMaxChecksPerMonitor);
        sqlite3_step(prune.stmt);

        if (updated.enabled)
        {
            next_due_ms_[updated.id] = now + static_cast<std::int64_t>(updated.interval_seconds) * 1000LL;
        }

        summary = BuildMonitorSummaryUnlocked(updated);
        check_entry = {
            {"id", check_id},
            {"status", outcome.status},
            {"latencyMs", outcome.latency_ms},
            {"statusCode", outcome.status_code},
            {"certDaysRemaining",
             outcome.cert_days_remaining == -9999 ? nlohmann::json(nullptr) : nlohmann::json(outcome.cert_days_remaining)},
            {"message", outcome.message},
            {"checkedAtMs", now},
        };
    }

    if (should_fire_down_alert)
    {
        DispatchAlertWebhook(updated, outcome, false);
    }
    else if (should_fire_recovery_alert)
    {
        DispatchAlertWebhook(updated, outcome, true);
    }

    EmitEvent({{"type", "checked"}, {"monitor", summary}, {"check", check_entry}});
    return {{"ok", true}, {"monitor", std::move(summary)}, {"check", std::move(check_entry)}};
}

std::optional<nlohmann::json> WatchdogService::CheckMonitorNow(const std::string& id)
{
    std::optional<MonitorRecord> rec;
    {
        std::lock_guard lock(mutex_);
        rec = LoadMonitorUnlocked(id);
    }
    if (!rec.has_value()) return std::nullopt;
    const auto outcome = probe_fn_(*rec);
    return RecordProbeResult(*rec, outcome);
}

void WatchdogService::RunSchedulerLoop(std::stop_token token)
{
    while (!token.stop_requested())
    {
        std::vector<MonitorRecord> due_monitors;
        {
            std::unique_lock lock(mutex_);
            const auto now = NowMs();
            for (const auto& m : LoadAllMonitorsUnlocked())
            {
                if (!m.enabled) continue;
                const auto it = next_due_ms_.find(m.id);
                if (it == next_due_ms_.end() || it->second <= now)
                {
                    due_monitors.push_back(m);
                    next_due_ms_[m.id] = now + static_cast<std::int64_t>(m.interval_seconds) * 1000LL;
                }
            }
            if (due_monitors.empty())
            {
                scheduler_cv_.wait_for(lock, token, std::chrono::seconds(1), [&] { return token.stop_requested(); });
                continue;
            }
        }

        for (const auto& mon : due_monitors)
        {
            if (token.stop_requested()) break;
            try
            {
                const auto outcome = probe_fn_(mon);
                RecordProbeResult(mon, outcome);
            }
            catch (...)
            {
            }
        }
    }
}
} // namespace spacestation::watchdog
