#include "ssh/ssh_monitor_service.hpp"

#include "logging/logger.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace spacestation::ssh
{
namespace
{
struct StatementDeleter
{
    void operator()(sqlite3_stmt* stmt) const
    {
        if (stmt) sqlite3_finalize(stmt);
    }
};
using StatementPtr = std::unique_ptr<sqlite3_stmt, StatementDeleter>;

std::int64_t NowEpochMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string Trim(std::string value)
{
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::string ToLower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string ShellSingleQuote(const std::string& input)
{
    std::string out = "'";
    for (char ch : input)
    {
        if (ch == '\'') out += "'\\''";
        else if (ch == '\0' || ch == '\r' || ch == '\n') continue;
        else out.push_back(ch);
    }
    out.push_back('\'');
    return out;
}

std::uint64_t ParseUint64(const std::string& s, std::uint64_t fallback = 0)
{
    try
    {
        std::size_t pos = 0;
        const auto v = std::stoull(s, &pos, 10);
        return pos > 0 ? v : fallback;
    }
    catch (...)
    {
        return fallback;
    }
}

std::int64_t ParseInt64(const std::string& s, std::int64_t fallback = 0)
{
    try
    {
        std::size_t pos = 0;
        const auto v = std::stoll(s, &pos, 10);
        return pos > 0 ? v : fallback;
    }
    catch (...)
    {
        return fallback;
    }
}

double ParseDouble(const std::string& s, double fallback = 0.0)
{
    try
    {
        std::size_t pos = 0;
        const auto v = std::stod(s, &pos);
        return pos > 0 ? v : fallback;
    }
    catch (...)
    {
        return fallback;
    }
}

double Round1(double v)
{
    return std::round(v * 10.0) / 10.0;
}

std::vector<std::string> SplitWhitespace(const std::string& line)
{
    std::istringstream iss(line);
    std::vector<std::string> tokens;
    std::string token;
    while (iss >> token) tokens.push_back(std::move(token));
    return tokens;
}

std::vector<std::string> SplitPipe(const std::string& line, std::size_t max_parts)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (parts.size() + 1 < max_parts)
    {
        const auto pos = line.find('|', start);
        if (pos == std::string::npos) break;
        parts.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    parts.push_back(line.substr(start));
    return parts;
}

nlohmann::json ParseCpuStatLine(const std::string& line)
{
    const auto tokens = SplitWhitespace(line);
    if (tokens.size() < 5) return nullptr;
    const auto& id = tokens[0];
    const auto user = ParseUint64(tokens[1]);
    const auto nice = ParseUint64(tokens[2]);
    const auto system = ParseUint64(tokens[3]);
    const auto idle = ParseUint64(tokens[4]);
    const auto iowait = tokens.size() > 5 ? ParseUint64(tokens[5]) : 0;
    const auto irq = tokens.size() > 6 ? ParseUint64(tokens[6]) : 0;
    const auto softirq = tokens.size() > 7 ? ParseUint64(tokens[7]) : 0;
    const auto steal = tokens.size() > 8 ? ParseUint64(tokens[8]) : 0;
    const auto total = user + nice + system + idle + iowait + irq + softirq + steal;
    return {
        {"id", id},
        {"user", user + nice},
        {"system", system + irq + softirq},
        {"iowait", iowait},
        {"idle", idle},
        {"steal", steal},
        {"total", total},
    };
}

std::uint64_t ParseProcStatCpuTicks(const std::string& stat_line)
{
    const auto rparen = stat_line.rfind(')');
    if (rparen == std::string::npos || rparen + 2 >= stat_line.size()) return 0;
    const auto rest = SplitWhitespace(stat_line.substr(rparen + 2));
    if (rest.size() <= 12) return 0;
    return ParseUint64(rest[11]) + ParseUint64(rest[12]);
}

std::pair<std::int64_t, std::int64_t> ParseMaxOpenFilesLine(const std::string& line)
{
    const auto pos = line.find("Max open files");
    if (pos == std::string::npos) return {-1, -1};
    const auto tokens = SplitWhitespace(line.substr(pos + 14));
    if (tokens.size() < 2) return {-1, -1};
    const auto parse_limit = [](const std::string& tok) -> std::int64_t {
        if (tok == "unlimited") return -1;
        return ParseInt64(tok, -1);
    };
    return {parse_limit(tokens[0]), parse_limit(tokens[1])};
}

std::uint64_t ParseMeminfoKiB(const std::string& line)
{
    const auto colon = line.find(':');
    if (colon == std::string::npos) return 0;
    const auto tokens = SplitWhitespace(line.substr(colon + 1));
    if (tokens.empty()) return 0;
    return ParseUint64(tokens[0]);
}

std::string ColumnText(sqlite3_stmt* stmt, int col)
{
    const auto* ptr = sqlite3_column_text(stmt, col);
    return ptr ? std::string(reinterpret_cast<const char*>(ptr)) : std::string{};
}

nlohmann::json ConfigToJson(const MonitorHostConfig& cfg)
{
    return {
        {"hostId", cfg.host_id},
        {"enabled", cfg.enabled},
        {"intervalSeconds", cfg.interval_seconds},
        {"retentionHours", cfg.retention_hours},
        {"pids", cfg.pids},
        {"processPatterns", cfg.patterns},
        {"updatedAtMs", cfg.updated_at_ms},
    };
}

std::string BuildSampleScript(const std::vector<int>& pids, const std::vector<std::string>& patterns)
{
    std::ostringstream sh;
    sh << "OS=$(uname -s 2>/dev/null || echo unknown)\n"
       << "if [ \"$OS\" != \"Linux\" ] || [ ! -r /proc/stat ]; then\n"
       << "  printf '===UNSUPPORTED===\\n%s\\n' \"$OS\"\n"
       << "  exit 0\n"
       << "fi\n"
       << "printf '===HOST===\\n'\n"
       << "printf 'hostname|%s\\n' \"$(hostname 2>/dev/null || cat /proc/sys/kernel/hostname 2>/dev/null)\"\n"
       << "printf 'kernel|%s\\n' \"$(uname -r 2>/dev/null)\"\n"
       << "printf 'arch|%s\\n' \"$(uname -m 2>/dev/null)\"\n"
       << "printf 'uptime|%s\\n' \"$(cat /proc/uptime 2>/dev/null)\"\n"
       << "printf 'loadavg|%s\\n' \"$(cat /proc/loadavg 2>/dev/null)\"\n"
       << "printf '===STAT===\\n'\n"
       << "while IFS= read -r l; do case \"$l\" in cpu*) printf '%s\\n' \"$l\";; *) break;; esac; done < /proc/stat\n"
       << "printf '===MEM===\\n'\n"
       << "while IFS= read -r l; do case \"$l\" in MemTotal:*|MemFree:*|MemAvailable:*|Buffers:*|Cached:*|SReclaimable:*|SwapTotal:*|SwapFree:*) printf '%s\\n' \"$l\";; esac; done < /proc/meminfo\n"
       << "printf '===FILENR===\\n'\n"
       << "cat /proc/sys/fs/file-nr 2>/dev/null\n"
       << "printf '\\n===PROCS===\\n'\n";

    sh << "emit_pid() {\n"
       << "  p=\"$1\"; tag=\"$2\"\n"
       << "  [ -d \"/proc/$p\" ] || return\n"
       << "  comm=$(cat \"/proc/$p/comm\" 2>/dev/null | tr '\\r\\n|' '   ')\n"
       << "  cmd=$(tr '\\0\\r\\n|' '    ' < \"/proc/$p/cmdline\" 2>/dev/null | cut -c1-200)\n"
       << "  st=$(cat \"/proc/$p/stat\" 2>/dev/null | tr '\\r\\n' '  ')\n"
       << "  rss=0; vms=0; thr=0\n"
       << "  while IFS= read -r sl; do\n"
       << "    case \"$sl\" in\n"
       << "      VmRSS:*) rss=\"$sl\";;\n"
       << "      VmSize:*) vms=\"$sl\";;\n"
       << "      Threads:*) thr=\"$sl\";;\n"
       << "    esac\n"
       << "  done < \"/proc/$p/status\" 2>/dev/null\n"
       << "  lim=''\n"
       << "  while IFS= read -r ll; do\n"
       << "    case \"$ll\" in 'Max open files'*) lim=\"$ll\"; break;; esac\n"
       << "  done < \"/proc/$p/limits\" 2>/dev/null\n"
       << "  if [ -r \"/proc/$p/fd\" ] && [ -x \"/proc/$p/fd\" ]; then\n"
       << "    fd_ok=1\n"
       << "    set -- /proc/\"$p\"/fd/*\n"
       << "    if [ -e \"$1\" ] || [ -L \"$1\" ]; then fd_cnt=$#; else fd_cnt=0; fi\n"
       << "  else\n"
       << "    fd_ok=0; fd_cnt=-1\n"
       << "  fi\n"
       << "  printf 'P|%s|%s|%s|%s\\n' \"$p\" \"$tag\" \"$comm\" \"$cmd\"\n"
       << "  printf 'STAT|%s\\n' \"$st\"\n"
       << "  printf 'MEM|%s|%s|%s\\n' \"$rss\" \"$vms\" \"$thr\"\n"
       << "  printf 'FD|%s|%s|%s\\n' \"$fd_ok\" \"$fd_cnt\" \"$lim\"\n"
       << "}\n";

    sh << "seen=' '\n";
    for (int pid : pids)
    {
        if (pid <= 0) continue;
        sh << "case \"$seen\" in *\" " << pid << " \"*) ;; *) seen=\"$seen" << pid
           << " \"; emit_pid " << pid << " 'pid:" << pid << "' ;; esac\n";
    }

    if (!patterns.empty())
    {
        sh << "matched=0\n"
           << "for d in /proc/[0-9]*; do\n"
           << "  p=${d#/proc/}\n"
           << "  [ -r \"$d/comm\" ] || continue\n"
           << "  comm=$(cat \"$d/comm\" 2>/dev/null | tr 'A-Z' 'a-z')\n"
           << "  cmd=$(tr '\\0' ' ' < \"$d/cmdline\" 2>/dev/null | tr 'A-Z' 'a-z' | cut -c1-200)\n";
        for (std::size_t idx = 0; idx < patterns.size(); ++idx)
        {
            const auto lower = ToLower(Trim(patterns[idx]));
            if (lower.empty()) continue;
            const auto quoted = ShellSingleQuote(lower);
            sh << "  case \"$comm $cmd\" in *" << quoted << "*)\n"
               << "    case \"$seen\" in *\" $p \"*) ;; *)\n"
               << "      seen=\"$seen$p \"\n"
               << "      emit_pid \"$p\" 'pat:" << idx << "'\n"
               << "      matched=$((matched+1))\n"
               << "      [ \"$matched\" -ge 24 ] && break 2\n"
               << "    ;; esac\n"
               << "  ;; esac\n";
        }
        sh << "done\n";
    }
    return sh.str();
}

std::string BuildProcessesScript()
{
    return
        "OS=$(uname -s 2>/dev/null || echo unknown)\n"
        "if [ \"$OS\" != \"Linux\" ] || [ ! -d /proc ]; then\n"
        "  printf '===UNSUPPORTED===\\n%s\\n' \"$OS\"\n"
        "  exit 0\n"
        "fi\n"
        "printf '===LIST===\\n'\n"
        "for d in /proc/[0-9]*; do\n"
        "  p=${d#/proc/}\n"
        "  [ -r \"$d/status\" ] || continue\n"
        "  comm=$(cat \"$d/comm\" 2>/dev/null | tr '\\r\\n|' '   ')\n"
        "  cmd=$(tr '\\0\\r\\n|' '    ' < \"$d/cmdline\" 2>/dev/null | cut -c1-160)\n"
        "  rss=0; thr=0\n"
        "  while IFS= read -r sl; do\n"
        "    case \"$sl\" in\n"
        "      VmRSS:*) rss=${sl#VmRSS:};;\n"
        "      Threads:*) thr=${sl#Threads:};;\n"
        "    esac\n"
        "  done < \"$d/status\" 2>/dev/null\n"
        "  if [ -r \"$d/fd\" ] && [ -x \"$d/fd\" ]; then\n"
        "    fd_ok=1\n"
        "    set -- \"$d\"/fd/*\n"
        "    if [ -e \"$1\" ] || [ -L \"$1\" ]; then fd_cnt=$#; else fd_cnt=0; fi\n"
        "  else\n"
        "    fd_ok=0; fd_cnt=-1\n"
        "  fi\n"
        "  printf '%s|%s|%s|%s|%s|%s|%s\\n' \"$p\" \"$comm\" \"$rss\" \"$thr\" \"$fd_ok\" \"$fd_cnt\" \"$cmd\"\n"
        "done\n";
}

std::string BuildFdDetailScript(int pid)
{
    std::ostringstream sh;
    sh << "p=" << pid << "\n"
       << "if [ ! -d \"/proc/$p\" ]; then printf '===NOTFOUND===\\n'; exit 0; fi\n"
       << "printf '===META===\\n'\n"
       << "printf 'comm|%s\\n' \"$(cat \"/proc/$p/comm\" 2>/dev/null | tr '\\r\\n|' '   ')\"\n"
       << "lim=''\n"
       << "while IFS= read -r ll; do case \"$ll\" in 'Max open files'*) lim=\"$ll\"; break;; esac; done < \"/proc/$p/limits\" 2>/dev/null\n"
       << "printf 'limit|%s\\n' \"$lim\"\n"
       << "if [ ! -r \"/proc/$p/fd\" ] || [ ! -x \"/proc/$p/fd\" ]; then\n"
       << "  printf '===DENIED===\\n'\n"
       << "  exit 0\n"
       << "fi\n"
       << "set -- /proc/\"$p\"/fd/*\n"
       << "if [ -e \"$1\" ] || [ -L \"$1\" ]; then total=$#; else total=0; fi\n"
       << "printf 'total|%s\\n' \"$total\"\n"
       << "printf '===FDS===\\n'\n"
       << "if [ \"$total\" -eq 0 ]; then exit 0; fi\n"
       << "n=0\n"
       << "for f in /proc/\"$p\"/fd/*; do\n"
       << "  [ -L \"$f\" ] || [ -e \"$f\" ] || continue\n"
       << "  t=$(readlink \"$f\" 2>/dev/null)\n"
       << "  if [ -z \"$t\" ]; then t=$(ls -l \"$f\" 2>/dev/null | sed 's/.* -> //'); fi\n"
       << "  printf '%s\\n' \"$t\"\n"
       << "  n=$((n+1))\n"
       << "  [ \"$n\" -ge 500 ] && break\n"
       << "done\n";
    return sh.str();
}
} // namespace

SshMonitorService::SshMonitorService(ExecCommandFn exec_fn, std::filesystem::path db_path, bool start_worker)
    : exec_fn_(std::move(exec_fn)), db_path_(std::move(db_path))
{
    InitDatabase();
    LoadConfigsFromDatabase();
    if (start_worker && exec_fn_)
    {
        worker_ = std::jthread([this](std::stop_token token) { RunCollectorLoop(token); });
    }
}

SshMonitorService::~SshMonitorService()
{
    {
        std::lock_guard lock(state_mutex_);
        stopping_ = true;
    }
    state_cv_.notify_all();
    worker_.request_stop();
    if (worker_.joinable()) worker_.join();

    std::lock_guard lock(db_mutex_);
    if (db_)
    {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

void SshMonitorService::InitDatabase()
{
    std::lock_guard lock(db_mutex_);
    if (db_path_.has_parent_path())
    {
        std::filesystem::create_directories(db_path_.parent_path());
    }
    if (sqlite3_open_v2(db_path_.string().c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) !=
        SQLITE_OK)
    {
        const std::string err = db_ ? sqlite3_errmsg(db_) : "unknown";
        if (db_)
        {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        throw std::runtime_error("打开设备监测数据库失败：" + err);
    }

    const char* schema =
        "PRAGMA journal_mode=WAL;"
        "PRAGMA synchronous=NORMAL;"
        "PRAGMA busy_timeout=5000;"
        "CREATE TABLE IF NOT EXISTS monitor_configs ("
        "  host_id TEXT PRIMARY KEY,"
        "  enabled INTEGER NOT NULL DEFAULT 0,"
        "  interval_seconds INTEGER NOT NULL DEFAULT 5,"
        "  retention_hours INTEGER NOT NULL DEFAULT 24,"
        "  pids_json TEXT NOT NULL DEFAULT '[]',"
        "  patterns_json TEXT NOT NULL DEFAULT '[]',"
        "  updated_at_ms INTEGER NOT NULL DEFAULT 0"
        ");"
        "CREATE TABLE IF NOT EXISTS monitor_samples ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  host_id TEXT NOT NULL,"
        "  ts_ms INTEGER NOT NULL,"
        "  cpu_total REAL,"
        "  cpu_user REAL,"
        "  cpu_sys REAL,"
        "  cpu_iowait REAL,"
        "  cores_json TEXT NOT NULL DEFAULT '{}',"
        "  mem_total_kib INTEGER NOT NULL DEFAULT 0,"
        "  mem_used_kib INTEGER NOT NULL DEFAULT 0,"
        "  mem_avail_kib INTEGER NOT NULL DEFAULT 0,"
        "  mem_cached_kib INTEGER NOT NULL DEFAULT 0,"
        "  swap_total_kib INTEGER NOT NULL DEFAULT 0,"
        "  swap_used_kib INTEGER NOT NULL DEFAULT 0,"
        "  sys_fd_alloc INTEGER NOT NULL DEFAULT 0,"
        "  sys_fd_max INTEGER NOT NULL DEFAULT 0,"
        "  load1 REAL NOT NULL DEFAULT 0,"
        "  load5 REAL NOT NULL DEFAULT 0,"
        "  load15 REAL NOT NULL DEFAULT 0,"
        "  uptime_sec REAL NOT NULL DEFAULT 0,"
        "  procs_json TEXT NOT NULL DEFAULT '[]'"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_monitor_samples_host_ts ON monitor_samples(host_id, ts_ms);";

    char* err_msg = nullptr;
    if (sqlite3_exec(db_, schema, nullptr, nullptr, &err_msg) != SQLITE_OK)
    {
        const std::string detail = err_msg ? err_msg : "unknown";
        if (err_msg) sqlite3_free(err_msg);
        throw std::runtime_error("初始化设备监测数据库表失败：" + detail);
    }
}

void SshMonitorService::LoadConfigsFromDatabase()
{
    std::unordered_map<std::string, MonitorHostConfig> loaded;
    {
        std::lock_guard lock(db_mutex_);
        if (!db_) return;
        sqlite3_stmt* raw = nullptr;
        if (sqlite3_prepare_v2(
                db_,
                "SELECT host_id, enabled, interval_seconds, retention_hours, pids_json, patterns_json, updated_at_ms "
                "FROM monitor_configs;",
                -1, &raw, nullptr) != SQLITE_OK)
        {
            return;
        }
        StatementPtr stmt(raw);
        while (sqlite3_step(stmt.get()) == SQLITE_ROW)
        {
            MonitorHostConfig cfg;
            cfg.host_id = ColumnText(stmt.get(), 0);
            if (cfg.host_id.empty()) continue;
            cfg.enabled = sqlite3_column_int(stmt.get(), 1) != 0;
            cfg.interval_seconds = std::clamp(sqlite3_column_int(stmt.get(), 2), 1, 3600);
            cfg.retention_hours = std::clamp(sqlite3_column_int(stmt.get(), 3), 1, 720);
            const auto pids_j = nlohmann::json::parse(ColumnText(stmt.get(), 4), nullptr, false);
            if (pids_j.is_array())
            {
                for (const auto& item : pids_j)
                {
                    if (item.is_number_integer() && item.get<int>() > 0) cfg.pids.push_back(item.get<int>());
                }
            }
            const auto pats_j = nlohmann::json::parse(ColumnText(stmt.get(), 5), nullptr, false);
            if (pats_j.is_array())
            {
                for (const auto& item : pats_j)
                {
                    if (item.is_string() && !Trim(item.get<std::string>()).empty())
                    {
                        cfg.patterns.push_back(Trim(item.get<std::string>()));
                    }
                }
            }
            cfg.updated_at_ms = sqlite3_column_int64(stmt.get(), 6);
            loaded[cfg.host_id] = std::move(cfg);
        }
    }

    std::lock_guard lock(state_mutex_);
    configs_ = std::move(loaded);
}

nlohmann::json SshMonitorService::BuildStorageStatsLocked(const std::string& host_id) const
{
    std::int64_t count = 0;
    std::int64_t oldest_ms = 0;
    std::int64_t newest_ms = 0;
    if (db_)
    {
        sqlite3_stmt* raw = nullptr;
        if (sqlite3_prepare_v2(
                db_, "SELECT COUNT(*), COALESCE(MIN(ts_ms), 0), COALESCE(MAX(ts_ms), 0) FROM monitor_samples WHERE host_id = ?;",
                -1, &raw, nullptr) == SQLITE_OK)
        {
            StatementPtr stmt(raw);
            sqlite3_bind_text(stmt.get(), 1, host_id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt.get()) == SQLITE_ROW)
            {
                count = sqlite3_column_int64(stmt.get(), 0);
                oldest_ms = sqlite3_column_int64(stmt.get(), 1);
                newest_ms = sqlite3_column_int64(stmt.get(), 2);
            }
        }
    }
    return {
        {"sampleCount", count},
        {"oldestSampleMs", oldest_ms},
        {"newestSampleMs", newest_ms},
    };
}

nlohmann::json SshMonitorService::GetHostConfigAndStatus(const std::string& host_id) const
{
    if (host_id.empty()) throw std::invalid_argument("缺少 SSH 主机 ID。");

    MonitorHostConfig cfg;
    cfg.host_id = host_id;
    nlohmann::json status = {
        {"running", false},
        {"lastSampleMs", 0},
        {"lastError", ""},
        {"consecutiveErrors", 0},
        {"hostMeta", nlohmann::json::object()},
    };
    {
        std::lock_guard lock(state_mutex_);
        if (const auto it = configs_.find(host_id); it != configs_.end()) cfg = it->second;
        if (const auto rit = runtime_states_.find(host_id); rit != runtime_states_.end())
        {
            status["lastSampleMs"] = rit->second.last_sample_ms;
            status["lastError"] = rit->second.last_error;
            status["consecutiveErrors"] = rit->second.consecutive_errors;
            status["hostMeta"] = rit->second.last_host_meta;
        }
        status["running"] = cfg.enabled;
    }

    nlohmann::json stats;
    {
        std::lock_guard lock(db_mutex_);
        stats = BuildStorageStatsLocked(host_id);
    }

    return {
        {"config", ConfigToJson(cfg)},
        {"status", status},
        {"storage", stats},
    };
}

nlohmann::json SshMonitorService::SaveHostConfig(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("监测配置参数无效。");
    const auto host_id = Trim(payload.value("hostId", ""));
    if (host_id.empty()) throw std::invalid_argument("缺少 SSH 主机 ID。");

    MonitorHostConfig cfg;
    {
        std::lock_guard lock(state_mutex_);
        if (const auto it = configs_.find(host_id); it != configs_.end()) cfg = it->second;
        else cfg.host_id = host_id;
    }

    if (payload.contains("enabled") && payload["enabled"].is_boolean()) cfg.enabled = payload["enabled"].get<bool>();
    if (payload.contains("intervalSeconds") && payload["intervalSeconds"].is_number_integer())
    {
        cfg.interval_seconds = std::clamp(payload["intervalSeconds"].get<int>(), 1, 3600);
    }
    if (payload.contains("retentionHours") && payload["retentionHours"].is_number_integer())
    {
        cfg.retention_hours = std::clamp(payload["retentionHours"].get<int>(), 1, 720);
    }
    if (payload.contains("pids") && payload["pids"].is_array())
    {
        cfg.pids.clear();
        for (const auto& item : payload["pids"])
        {
            if (item.is_number_integer() && item.get<int>() > 0 && cfg.pids.size() < 16)
            {
                cfg.pids.push_back(item.get<int>());
            }
        }
    }
    if (payload.contains("processPatterns") && payload["processPatterns"].is_array())
    {
        cfg.patterns.clear();
        for (const auto& item : payload["processPatterns"])
        {
            if (item.is_string())
            {
                const auto cleaned = Trim(item.get<std::string>());
                if (!cleaned.empty() && cleaned.size() <= 80 && cfg.patterns.size() < 12)
                {
                    cfg.patterns.push_back(cleaned);
                }
            }
        }
    }
    cfg.updated_at_ms = NowEpochMs();

    {
        std::lock_guard lock(db_mutex_);
        if (!db_) throw std::runtime_error("设备监测数据库未初始化。");
        sqlite3_stmt* raw = nullptr;
        if (sqlite3_prepare_v2(
                db_,
                "INSERT INTO monitor_configs (host_id, enabled, interval_seconds, retention_hours, pids_json, "
                "patterns_json, updated_at_ms) VALUES (?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(host_id) DO UPDATE SET enabled=excluded.enabled, "
                "interval_seconds=excluded.interval_seconds, retention_hours=excluded.retention_hours, "
                "pids_json=excluded.pids_json, patterns_json=excluded.patterns_json, "
                "updated_at_ms=excluded.updated_at_ms;",
                -1, &raw, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(std::string("保存监测配置失败：") + sqlite3_errmsg(db_));
        }
        StatementPtr stmt(raw);
        const auto pids_str = nlohmann::json(cfg.pids).dump();
        const auto pats_str = nlohmann::json(cfg.patterns).dump();
        sqlite3_bind_text(stmt.get(), 1, cfg.host_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt.get(), 2, cfg.enabled ? 1 : 0);
        sqlite3_bind_int(stmt.get(), 3, cfg.interval_seconds);
        sqlite3_bind_int(stmt.get(), 4, cfg.retention_hours);
        sqlite3_bind_text(stmt.get(), 5, pids_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.get(), 6, pats_str.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt.get(), 7, cfg.updated_at_ms);
        if (sqlite3_step(stmt.get()) != SQLITE_DONE)
        {
            throw std::runtime_error(std::string("写入监测配置失败：") + sqlite3_errmsg(db_));
        }
    }

    {
        std::lock_guard lock(state_mutex_);
        configs_[host_id] = cfg;
        auto& rt = runtime_states_[host_id];
        rt.next_due = std::chrono::steady_clock::now();
        rt.consecutive_errors = 0;
        if (!cfg.enabled)
        {
            rt.last_error.clear();
        }
    }
    state_cv_.notify_all();
    return GetHostConfigAndStatus(host_id);
}

void SshMonitorService::StorePoint(const std::string& host_id, const nlohmann::json& point)
{
    std::lock_guard lock(db_mutex_);
    if (!db_) return;
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(
            db_,
            "INSERT INTO monitor_samples (host_id, ts_ms, cpu_total, cpu_user, cpu_sys, cpu_iowait, cores_json, "
            "mem_total_kib, mem_used_kib, mem_avail_kib, mem_cached_kib, swap_total_kib, swap_used_kib, "
            "sys_fd_alloc, sys_fd_max, load1, load5, load15, uptime_sec, procs_json) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);",
            -1, &raw, nullptr) != SQLITE_OK)
    {
        return;
    }
    StatementPtr stmt(raw);
    const auto bind_nullable_double = [&](int idx, const char* key) {
        if (point.contains(key) && point[key].is_number())
        {
            sqlite3_bind_double(stmt.get(), idx, point[key].get<double>());
        }
        else
        {
            sqlite3_bind_null(stmt.get(), idx);
        }
    };

    const auto cores_str = point.contains("cores") ? point["cores"].dump() : "{}";
    const auto procs_str = point.contains("processes") ? point["processes"].dump() : "[]";

    sqlite3_bind_text(stmt.get(), 1, host_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.get(), 2, point.value("tsMs", NowEpochMs()));
    bind_nullable_double(3, "cpuTotal");
    bind_nullable_double(4, "cpuUser");
    bind_nullable_double(5, "cpuSys");
    bind_nullable_double(6, "cpuIowait");
    sqlite3_bind_text(stmt.get(), 7, cores_str.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.get(), 8, point.value("memTotalKiB", std::int64_t{0}));
    sqlite3_bind_int64(stmt.get(), 9, point.value("memUsedKiB", std::int64_t{0}));
    sqlite3_bind_int64(stmt.get(), 10, point.value("memAvailKiB", std::int64_t{0}));
    sqlite3_bind_int64(stmt.get(), 11, point.value("memCachedKiB", std::int64_t{0}));
    sqlite3_bind_int64(stmt.get(), 12, point.value("swapTotalKiB", std::int64_t{0}));
    sqlite3_bind_int64(stmt.get(), 13, point.value("swapUsedKiB", std::int64_t{0}));
    sqlite3_bind_int64(stmt.get(), 14, point.value("sysFdAlloc", std::int64_t{0}));
    sqlite3_bind_int64(stmt.get(), 15, point.value("sysFdMax", std::int64_t{0}));
    sqlite3_bind_double(stmt.get(), 16, point.value("load1", 0.0));
    sqlite3_bind_double(stmt.get(), 17, point.value("load5", 0.0));
    sqlite3_bind_double(stmt.get(), 18, point.value("load15", 0.0));
    sqlite3_bind_double(stmt.get(), 19, point.value("uptimeSec", 0.0));
    sqlite3_bind_text(stmt.get(), 20, procs_str.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt.get());
}

int SshMonitorService::PruneExpiredForHost(const std::string& host_id, int retention_hours, std::int64_t now_ms)
{
    const auto cutoff = now_ms - static_cast<std::int64_t>(std::clamp(retention_hours, 1, 720)) * 3600LL * 1000LL;
    std::lock_guard lock(db_mutex_);
    if (!db_) return 0;
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(db_, "DELETE FROM monitor_samples WHERE host_id = ? AND ts_ms < ?;", -1, &raw, nullptr) !=
        SQLITE_OK)
    {
        return 0;
    }
    StatementPtr stmt(raw);
    sqlite3_bind_text(stmt.get(), 1, host_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.get(), 2, cutoff);
    if (sqlite3_step(stmt.get()) != SQLITE_DONE) return 0;
    return sqlite3_changes(db_);
}

nlohmann::json SshMonitorService::QueryHistory(const std::string& host_id,
                                               std::int64_t from_ms,
                                               std::int64_t to_ms,
                                               int max_points) const
{
    if (host_id.empty()) throw std::invalid_argument("缺少 SSH 主机 ID。");
    const int capped_points = std::clamp(max_points, 10, 1000);

    std::vector<nlohmann::json> all_points;
    {
        std::lock_guard lock(db_mutex_);
        if (!db_) throw std::runtime_error("设备监测数据库未初始化。");
        std::string sql =
            "SELECT ts_ms, cpu_total, cpu_user, cpu_sys, cpu_iowait, cores_json, "
            "mem_total_kib, mem_used_kib, mem_avail_kib, mem_cached_kib, swap_total_kib, swap_used_kib, "
            "sys_fd_alloc, sys_fd_max, load1, load5, load15, uptime_sec, procs_json "
            "FROM monitor_samples WHERE host_id = ? AND ts_ms >= ?";
        if (to_ms > 0) sql += " AND ts_ms <= ?";
        sql += " ORDER BY ts_ms ASC;";

        sqlite3_stmt* raw = nullptr;
        if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &raw, nullptr) != SQLITE_OK)
        {
            throw std::runtime_error(std::string("查询监测历史失败：") + sqlite3_errmsg(db_));
        }
        StatementPtr stmt(raw);
        sqlite3_bind_text(stmt.get(), 1, host_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt.get(), 2, from_ms);
        if (to_ms > 0) sqlite3_bind_int64(stmt.get(), 3, to_ms);

        const auto read_nullable = [&](int col) -> nlohmann::json {
            if (sqlite3_column_type(stmt.get(), col) == SQLITE_NULL) return nullptr;
            return sqlite3_column_double(stmt.get(), col);
        };

        while (sqlite3_step(stmt.get()) == SQLITE_ROW)
        {
            auto cores = nlohmann::json::parse(ColumnText(stmt.get(), 5), nullptr, false);
            if (!cores.is_object()) cores = nlohmann::json::object();
            auto procs = nlohmann::json::parse(ColumnText(stmt.get(), 18), nullptr, false);
            if (!procs.is_array()) procs = nlohmann::json::array();

            all_points.push_back({
                {"tsMs", sqlite3_column_int64(stmt.get(), 0)},
                {"cpuTotal", read_nullable(1)},
                {"cpuUser", read_nullable(2)},
                {"cpuSys", read_nullable(3)},
                {"cpuIowait", read_nullable(4)},
                {"cores", std::move(cores)},
                {"memTotalKiB", sqlite3_column_int64(stmt.get(), 6)},
                {"memUsedKiB", sqlite3_column_int64(stmt.get(), 7)},
                {"memAvailKiB", sqlite3_column_int64(stmt.get(), 8)},
                {"memCachedKiB", sqlite3_column_int64(stmt.get(), 9)},
                {"swapTotalKiB", sqlite3_column_int64(stmt.get(), 10)},
                {"swapUsedKiB", sqlite3_column_int64(stmt.get(), 11)},
                {"sysFdAlloc", sqlite3_column_int64(stmt.get(), 12)},
                {"sysFdMax", sqlite3_column_int64(stmt.get(), 13)},
                {"load1", sqlite3_column_double(stmt.get(), 14)},
                {"load5", sqlite3_column_double(stmt.get(), 15)},
                {"load15", sqlite3_column_double(stmt.get(), 16)},
                {"uptimeSec", sqlite3_column_double(stmt.get(), 17)},
                {"processes", std::move(procs)},
            });
        }
    }

    const auto total_in_range = all_points.size();
    auto points = nlohmann::json::array();
    if (static_cast<int>(all_points.size()) <= capped_points)
    {
        for (auto& pt : all_points) points.push_back(std::move(pt));
    }
    else
    {
        const double step = static_cast<double>(all_points.size() - 1) / static_cast<double>(capped_points - 1);
        std::size_t last_idx = static_cast<std::size_t>(-1);
        for (int i = 0; i < capped_points; ++i)
        {
            const auto idx = std::min(all_points.size() - 1, static_cast<std::size_t>(std::llround(i * step)));
            if (idx != last_idx)
            {
                points.push_back(std::move(all_points[idx]));
                last_idx = idx;
            }
        }
    }

    auto meta = GetHostConfigAndStatus(host_id);
    meta["totalInRange"] = total_in_range;
    meta["points"] = std::move(points);
    return meta;
}

int SshMonitorService::ClearHistory(const std::string& host_id)
{
    if (host_id.empty()) throw std::invalid_argument("缺少 SSH 主机 ID。");
    std::lock_guard lock(db_mutex_);
    if (!db_) return 0;
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(db_, "DELETE FROM monitor_samples WHERE host_id = ?;", -1, &raw, nullptr) != SQLITE_OK)
    {
        return 0;
    }
    StatementPtr stmt(raw);
    sqlite3_bind_text(stmt.get(), 1, host_id.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt.get()) != SQLITE_DONE) return 0;
    return sqlite3_changes(db_);
}

int SshMonitorService::PruneDeletedHosts(const std::unordered_set<std::string>& valid_host_ids)
{
    std::vector<std::string> orphan_hosts;
    {
        std::lock_guard lock(db_mutex_);
        if (db_)
        {
            const auto collect_from = [&](const char* sql) {
                sqlite3_stmt* raw = nullptr;
                if (sqlite3_prepare_v2(db_, sql, -1, &raw, nullptr) != SQLITE_OK) return;
                StatementPtr stmt(raw);
                while (sqlite3_step(stmt.get()) == SQLITE_ROW)
                {
                    const auto id = ColumnText(stmt.get(), 0);
                    if (!id.empty() && !valid_host_ids.contains(id))
                    {
                        orphan_hosts.push_back(id);
                    }
                }
            };
            collect_from("SELECT DISTINCT host_id FROM monitor_configs;");
            collect_from("SELECT DISTINCT host_id FROM monitor_samples;");
        }
    }

    {
        std::lock_guard lock(state_mutex_);
        for (const auto& [id, _] : configs_)
        {
            if (!valid_host_ids.contains(id)) orphan_hosts.push_back(id);
        }
    }

    std::sort(orphan_hosts.begin(), orphan_hosts.end());
    orphan_hosts.erase(std::unique(orphan_hosts.begin(), orphan_hosts.end()), orphan_hosts.end());
    if (orphan_hosts.empty()) return 0;

    {
        std::lock_guard lock(state_mutex_);
        for (const auto& id : orphan_hosts)
        {
            configs_.erase(id);
            runtime_states_.erase(id);
        }
    }

    int deleted_hosts = 0;
    {
        std::lock_guard lock(db_mutex_);
        if (db_)
        {
            for (const auto& id : orphan_hosts)
            {
                const auto exec_delete = [&](const char* sql) {
                    sqlite3_stmt* raw = nullptr;
                    if (sqlite3_prepare_v2(db_, sql, -1, &raw, nullptr) != SQLITE_OK) return;
                    StatementPtr stmt(raw);
                    sqlite3_bind_text(stmt.get(), 1, id.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_step(stmt.get());
                };
                exec_delete("DELETE FROM monitor_configs WHERE host_id = ?;");
                exec_delete("DELETE FROM monitor_samples WHERE host_id = ?;");
                ++deleted_hosts;
            }
        }
    }

    state_cv_.notify_all();
    return deleted_hosts;
}

nlohmann::json SshMonitorService::ComputeAndStoreSample(const std::string& host_id,
                                                        const nlohmann::json& raw_sample,
                                                        HostRuntimeState& state)
{
    const auto ts_ms = raw_sample.value("timestampMs", NowEpochMs());
    const auto compute_pct = [](const CpuRawTicks& prev, const CpuRawTicks& curr) -> std::tuple<double, double, double, double> {
        const auto d_total = curr.total > prev.total ? curr.total - prev.total : 0;
        if (d_total == 0) return {0.0, 0.0, 0.0, 0.0};
        const auto d_idle = curr.idle > prev.idle ? curr.idle - prev.idle : 0;
        const auto d_iowait = curr.iowait > prev.iowait ? curr.iowait - prev.iowait : 0;
        const auto d_user = curr.user > prev.user ? curr.user - prev.user : 0;
        const auto d_sys = curr.system > prev.system ? curr.system - prev.system : 0;
        const auto busy = d_total > (d_idle + d_iowait) ? (d_total - d_idle - d_iowait) : 0;
        const double denom = static_cast<double>(d_total);
        return {
            Round1(std::clamp(static_cast<double>(busy) * 100.0 / denom, 0.0, 100.0)),
            Round1(std::clamp(static_cast<double>(d_user) * 100.0 / denom, 0.0, 100.0)),
            Round1(std::clamp(static_cast<double>(d_sys) * 100.0 / denom, 0.0, 100.0)),
            Round1(std::clamp(static_cast<double>(d_iowait) * 100.0 / denom, 0.0, 100.0)),
        };
    };

    const auto extract_raw = [](const nlohmann::json& j) -> CpuRawTicks {
        return {
            j.value("user", 0ULL),
            j.value("system", 0ULL),
            j.value("iowait", 0ULL),
            j.value("idle", 0ULL),
            j.value("total", 0ULL),
        };
    };

    nlohmann::json point = {
        {"tsMs", ts_ms},
        {"cpuTotal", nullptr},
        {"cpuUser", nullptr},
        {"cpuSys", nullptr},
        {"cpuIowait", nullptr},
        {"cores", nlohmann::json::object()},
    };

    std::uint64_t d_system_ticks = 0;
    int num_cores = 1;
    if (raw_sample.contains("cpu") && raw_sample["cpu"].is_object())
    {
        const auto& cpu = raw_sample["cpu"];
        if (cpu.contains("total") && cpu["total"].is_object())
        {
            const auto curr = extract_raw(cpu["total"]);
            if (state.has_prev_total && curr.total > state.prev_total.total)
            {
                d_system_ticks = curr.total - state.prev_total.total;
                const auto [tot, usr, sys, io] = compute_pct(state.prev_total, curr);
                point["cpuTotal"] = tot;
                point["cpuUser"] = usr;
                point["cpuSys"] = sys;
                point["cpuIowait"] = io;
            }
            state.prev_total = curr;
            state.has_prev_total = true;
        }
        if (cpu.contains("cores") && cpu["cores"].is_array())
        {
            num_cores = std::max(1, static_cast<int>(cpu["cores"].size()));
            for (const auto& core : cpu["cores"])
            {
                if (!core.is_object()) continue;
                const auto id = core.value("id", "");
                if (id.empty()) continue;
                const auto curr = extract_raw(core);
                if (const auto it = state.prev_cores.find(id); it != state.prev_cores.end() && curr.total > it->second.total)
                {
                    const auto [tot, u, s, io] = compute_pct(it->second, curr);
                    (void)u; (void)s; (void)io;
                    point["cores"][id] = tot;
                }
                state.prev_cores[id] = curr;
            }
        }
    }

    if (raw_sample.contains("memory") && raw_sample["memory"].is_object())
    {
        const auto& m = raw_sample["memory"];
        point["memTotalKiB"] = m.value("totalKiB", std::int64_t{0});
        point["memUsedKiB"] = m.value("usedKiB", std::int64_t{0});
        point["memAvailKiB"] = m.value("availableKiB", std::int64_t{0});
        point["memCachedKiB"] = m.value("cachedKiB", std::int64_t{0}) + m.value("buffersKiB", std::int64_t{0});
        point["swapTotalKiB"] = m.value("swapTotalKiB", std::int64_t{0});
        point["swapUsedKiB"] = m.value("swapUsedKiB", std::int64_t{0});
    }
    if (raw_sample.contains("systemFd") && raw_sample["systemFd"].is_object())
    {
        point["sysFdAlloc"] = raw_sample["systemFd"].value("allocated", std::int64_t{0});
        point["sysFdMax"] = raw_sample["systemFd"].value("max", std::int64_t{0});
    }
    if (raw_sample.contains("host") && raw_sample["host"].is_object())
    {
        const auto& h = raw_sample["host"];
        point["load1"] = h.value("load1", 0.0);
        point["load5"] = h.value("load5", 0.0);
        point["load15"] = h.value("load15", 0.0);
        point["uptimeSec"] = h.value("uptimeSeconds", 0.0);
        state.last_host_meta = h;
    }

    auto procs_out = nlohmann::json::array();
    if (raw_sample.contains("processes") && raw_sample["processes"].is_array())
    {
        for (const auto& p : raw_sample["processes"])
        {
            if (!p.is_object()) continue;
            const int pid = p.value("pid", 0);
            const auto ticks = p.value("cpuTicks", 0ULL);
            nlohmann::json cpu_pct = nullptr;
            if (d_system_ticks > 0 && state.prev_system_total_ticks > 0)
            {
                if (const auto pit = state.prev_proc_ticks.find(pid); pit != state.prev_proc_ticks.end() && ticks >= pit->second)
                {
                    const double pct = static_cast<double>(ticks - pit->second) * 100.0 * static_cast<double>(num_cores) /
                                       static_cast<double>(d_system_ticks);
                    cpu_pct = Round1(std::clamp(pct, 0.0, static_cast<double>(num_cores) * 100.0));
                }
            }
            state.prev_proc_ticks[pid] = ticks;
            procs_out.push_back({
                {"pid", pid},
                {"comm", p.value("comm", "")},
                {"cmdline", p.value("cmdline", "")},
                {"matchedPattern", p.value("matchedPattern", "")},
                {"fdReadable", p.value("fdReadable", false)},
                {"fdCount", p.value("fdCount", -1)},
                {"fdSoftLimit", p.value("fdSoftLimit", -1)},
                {"fdHardLimit", p.value("fdHardLimit", -1)},
                {"rssKiB", p.value("rssKiB", std::int64_t{0})},
                {"threads", p.value("threads", std::int64_t{0})},
                {"cpuPct", cpu_pct},
            });
        }
    }
    point["processes"] = std::move(procs_out);
    if (state.has_prev_total) state.prev_system_total_ticks = state.prev_total.total;

    StorePoint(host_id, point);
    return point;
}

void SshMonitorService::RunCollectorLoop(std::stop_token stop_token)
{
    using Clock = std::chrono::steady_clock;
    while (!stop_token.stop_requested())
    {
        std::vector<MonitorHostConfig> due_hosts;
        auto next_wake = Clock::now() + std::chrono::seconds(5);
        {
            std::unique_lock lock(state_mutex_);
            if (stopping_) break;

            const auto now = Clock::now();
            for (const auto& [host_id, cfg] : configs_)
            {
                if (!cfg.enabled) continue;
                auto& rt = runtime_states_[host_id];
                if (rt.next_due <= now)
                {
                    due_hosts.push_back(cfg);
                }
                else if (rt.next_due < next_wake)
                {
                    next_wake = rt.next_due;
                }
            }

            if (due_hosts.empty())
            {
                state_cv_.wait_until(lock, next_wake, [&] { return stopping_ || stop_token.stop_requested(); });
                continue;
            }
        }

        for (const auto& cfg : due_hosts)
        {
            if (stop_token.stop_requested()) break;
            try
            {
                const auto raw = Sample(cfg.host_id, cfg.pids, cfg.patterns);
                const auto now_steady = Clock::now();
                const auto now_ms = NowEpochMs();
                bool should_prune = false;

                if (!raw.value("supported", false))
                {
                    std::lock_guard lock(state_mutex_);
                    auto& rt = runtime_states_[cfg.host_id];
                    rt.last_error = raw.value("message", "当前主机不支持 Linux /proc 监测。");
                    rt.consecutive_errors += 1;
                    rt.next_due = now_steady + std::chrono::seconds(60);
                    continue;
                }

                HostRuntimeState local_state;
                {
                    std::lock_guard lock(state_mutex_);
                    local_state = runtime_states_[cfg.host_id];
                }
                ComputeAndStoreSample(cfg.host_id, raw, local_state);
                {
                    std::lock_guard lock(state_mutex_);
                    auto& rt = runtime_states_[cfg.host_id];
                    rt.has_prev_total = local_state.has_prev_total;
                    rt.prev_total = local_state.prev_total;
                    rt.prev_cores = std::move(local_state.prev_cores);
                    rt.prev_proc_ticks = std::move(local_state.prev_proc_ticks);
                    rt.prev_system_total_ticks = local_state.prev_system_total_ticks;
                    rt.last_host_meta = std::move(local_state.last_host_meta);
                    rt.last_sample_ms = now_ms;
                    rt.last_error.clear();
                    rt.consecutive_errors = 0;
                    rt.next_due = now_steady + std::chrono::seconds(std::clamp(cfg.interval_seconds, 1, 3600));
                    if (now_steady - rt.last_prune >= std::chrono::minutes(5))
                    {
                        rt.last_prune = now_steady;
                        should_prune = true;
                    }
                }
                if (should_prune)
                {
                    PruneExpiredForHost(cfg.host_id, cfg.retention_hours, now_ms);
                }
            }
            catch (const std::exception& error)
            {
                const auto msg = "SSH monitor collector failed: host=" + cfg.host_id + " error=" + error.what();
                logD(msg.c_str());
                std::lock_guard lock(state_mutex_);
                auto& rt = runtime_states_[cfg.host_id];
                rt.last_error = error.what();
                rt.consecutive_errors += 1;
                const int backoff = std::min(60, cfg.interval_seconds * (1 << std::min(rt.consecutive_errors, 4)));
                rt.next_due = Clock::now() + std::chrono::seconds(backoff);
            }
        }
    }
}

nlohmann::json SshMonitorService::Sample(const std::string& host_id,
                                         const std::vector<int>& pids,
                                         const std::vector<std::string>& process_patterns) const
{
    if (host_id.empty())
    {
        throw std::invalid_argument("缺少 SSH 主机 ID。");
    }
    if (!exec_fn_)
    {
        throw std::runtime_error("SSH 执行服务未初始化。");
    }

    std::vector<int> safe_pids;
    for (int pid : pids)
    {
        if (pid > 0 && safe_pids.size() < 16) safe_pids.push_back(pid);
    }

    std::vector<std::string> safe_patterns;
    for (const auto& pat : process_patterns)
    {
        const auto cleaned = Trim(pat);
        if (!cleaned.empty() && cleaned.size() <= 80 && safe_patterns.size() < 12)
        {
            safe_patterns.push_back(cleaned);
        }
    }

    const auto script = BuildSampleScript(safe_pids, safe_patterns);
    const auto exec = exec_fn_(host_id, script, 12);
    return ParseSampleOutput(exec.stdout_text, safe_pids, safe_patterns);
}

nlohmann::json SshMonitorService::ListProcesses(const std::string& host_id, const std::string& query) const
{
    if (host_id.empty()) throw std::invalid_argument("缺少 SSH 主机 ID。");
    if (!exec_fn_) throw std::runtime_error("SSH 执行服务未初始化。");
    const auto exec = exec_fn_(host_id, BuildProcessesScript(), 15);
    return ParseProcessesOutput(exec.stdout_text, query);
}

nlohmann::json SshMonitorService::InspectProcessFds(const std::string& host_id, int pid) const
{
    if (host_id.empty()) throw std::invalid_argument("缺少 SSH 主机 ID。");
    if (pid <= 0) throw std::invalid_argument("无效的进程 PID。");
    if (!exec_fn_) throw std::runtime_error("SSH 执行服务未初始化。");
    const auto exec = exec_fn_(host_id, BuildFdDetailScript(pid), 12);
    return ParseFdDetailOutput(exec.stdout_text, pid);
}

nlohmann::json SshMonitorService::ParseSampleOutput(const std::string& output,
                                                    const std::vector<int>& requested_pids,
                                                    const std::vector<std::string>& requested_patterns)
{
    (void)requested_pids;
    const auto now_ms = NowEpochMs();

    std::istringstream iss(output);
    std::string line;
    std::string section;

    nlohmann::json host_info = {
        {"hostname", ""},
        {"kernel", ""},
        {"arch", ""},
        {"uptimeSeconds", 0.0},
        {"load1", 0.0},
        {"load5", 0.0},
        {"load15", 0.0},
    };
    nlohmann::json total_cpu = nullptr;
    auto cores = nlohmann::json::array();
    std::uint64_t mem_total = 0;
    std::uint64_t mem_free = 0;
    std::uint64_t mem_available = 0;
    bool has_mem_available = false;
    std::uint64_t mem_buffers = 0;
    std::uint64_t mem_cached = 0;
    std::uint64_t mem_sreclaimable = 0;
    std::uint64_t swap_total = 0;
    std::uint64_t swap_free = 0;
    nlohmann::json system_fd = {{"allocated", 0}, {"free", 0}, {"max", 0}};
    auto processes = nlohmann::json::array();
    nlohmann::json current_proc = nullptr;

    const auto flush_proc = [&]() {
        if (current_proc.is_object())
        {
            processes.push_back(std::move(current_proc));
            current_proc = nullptr;
        }
    };

    while (std::getline(iss, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "===UNSUPPORTED===")
        {
            std::string os_name;
            std::getline(iss, os_name);
            os_name = Trim(os_name);
            return {
                {"supported", false},
                {"os", os_name.empty() ? "unknown" : os_name},
                {"message", "当前主机为 " + (os_name.empty() ? std::string("未知系统") : os_name) +
                                "，实时设备监测目前仅支持带 /proc 的 Linux 主机。"},
                {"timestampMs", now_ms},
            };
        }
        if (line == "===HOST===" || line == "===STAT===" || line == "===MEM===" || line == "===FILENR===" ||
            line == "===PROCS===")
        {
            flush_proc();
            section = line;
            continue;
        }
        if (line.empty()) continue;

        if (section == "===HOST===")
        {
            const auto parts = SplitPipe(line, 2);
            if (parts.size() < 2) continue;
            if (parts[0] == "hostname") host_info["hostname"] = Trim(parts[1]);
            else if (parts[0] == "kernel") host_info["kernel"] = Trim(parts[1]);
            else if (parts[0] == "arch") host_info["arch"] = Trim(parts[1]);
            else if (parts[0] == "uptime")
            {
                const auto toks = SplitWhitespace(parts[1]);
                if (!toks.empty()) host_info["uptimeSeconds"] = ParseDouble(toks[0]);
            }
            else if (parts[0] == "loadavg")
            {
                const auto toks = SplitWhitespace(parts[1]);
                if (toks.size() >= 3)
                {
                    host_info["load1"] = ParseDouble(toks[0]);
                    host_info["load5"] = ParseDouble(toks[1]);
                    host_info["load15"] = ParseDouble(toks[2]);
                }
            }
        }
        else if (section == "===STAT===")
        {
            auto parsed = ParseCpuStatLine(line);
            if (parsed.is_object())
            {
                if (parsed["id"] == "cpu") total_cpu = std::move(parsed);
                else cores.push_back(std::move(parsed));
            }
        }
        else if (section == "===MEM===")
        {
            if (line.starts_with("MemTotal:")) mem_total = ParseMeminfoKiB(line);
            else if (line.starts_with("MemFree:")) mem_free = ParseMeminfoKiB(line);
            else if (line.starts_with("MemAvailable:"))
            {
                mem_available = ParseMeminfoKiB(line);
                has_mem_available = true;
            }
            else if (line.starts_with("Buffers:")) mem_buffers = ParseMeminfoKiB(line);
            else if (line.starts_with("Cached:")) mem_cached = ParseMeminfoKiB(line);
            else if (line.starts_with("SReclaimable:")) mem_sreclaimable = ParseMeminfoKiB(line);
            else if (line.starts_with("SwapTotal:")) swap_total = ParseMeminfoKiB(line);
            else if (line.starts_with("SwapFree:")) swap_free = ParseMeminfoKiB(line);
        }
        else if (section == "===FILENR===")
        {
            const auto toks = SplitWhitespace(line);
            if (toks.size() >= 3)
            {
                system_fd = {
                    {"allocated", ParseUint64(toks[0])},
                    {"free", ParseUint64(toks[1])},
                    {"max", ParseUint64(toks[2])},
                };
            }
        }
        else if (section == "===PROCS===")
        {
            if (line.starts_with("P|"))
            {
                flush_proc();
                const auto parts = SplitPipe(line, 5);
                if (parts.size() >= 5)
                {
                    const auto pid = static_cast<int>(ParseInt64(parts[1], 0));
                    std::string match_tag = parts[2];
                    std::string matched_pattern;
                    if (match_tag.starts_with("pat:"))
                    {
                        const auto idx = ParseUint64(match_tag.substr(4), 999999);
                        if (idx < requested_patterns.size()) matched_pattern = requested_patterns[idx];
                    }
                    current_proc = {
                        {"pid", pid},
                        {"matchTag", match_tag},
                        {"matchedPattern", matched_pattern},
                        {"comm", Trim(parts[3])},
                        {"cmdline", Trim(parts[4])},
                        {"cpuTicks", 0},
                        {"rssKiB", 0},
                        {"vmSizeKiB", 0},
                        {"threads", 0},
                        {"fdReadable", false},
                        {"fdCount", -1},
                        {"fdSoftLimit", -1},
                        {"fdHardLimit", -1},
                    };
                }
            }
            else if (line.starts_with("STAT|") && current_proc.is_object())
            {
                current_proc["cpuTicks"] = ParseProcStatCpuTicks(line.substr(5));
            }
            else if (line.starts_with("MEM|") && current_proc.is_object())
            {
                const auto parts = SplitPipe(line, 4);
                if (parts.size() >= 4)
                {
                    current_proc["rssKiB"] = ParseMeminfoKiB(parts[1]);
                    current_proc["vmSizeKiB"] = ParseMeminfoKiB(parts[2]);
                    current_proc["threads"] = ParseMeminfoKiB(parts[3]);
                }
            }
            else if (line.starts_with("FD|") && current_proc.is_object())
            {
                const auto parts = SplitPipe(line, 4);
                if (parts.size() >= 4)
                {
                    current_proc["fdReadable"] = parts[1] == "1";
                    current_proc["fdCount"] = ParseInt64(parts[2], -1);
                    const auto [soft_limit, hard_limit] = ParseMaxOpenFilesLine(parts[3]);
                    current_proc["fdSoftLimit"] = soft_limit;
                    current_proc["fdHardLimit"] = hard_limit;
                }
            }
        }
    }
    flush_proc();

    if (!total_cpu.is_object() && mem_total == 0)
    {
        return {
            {"supported", false},
            {"os", "unknown"},
            {"message", "未能读取到有效的 Linux /proc 采样数据，请检查目标主机是否为 Linux 且具备标准 /bin/sh 环境。"},
            {"timestampMs", now_ms},
        };
    }

    const auto effective_available =
        has_mem_available ? mem_available : std::min(mem_total, mem_free + mem_buffers + mem_cached + mem_sreclaimable);
    const auto mem_used = mem_total > effective_available ? mem_total - effective_available : 0;
    const auto swap_used = swap_total > swap_free ? swap_total - swap_free : 0;

    return {
        {"supported", true},
        {"timestampMs", now_ms},
        {"host", host_info},
        {"cpu", {{"total", total_cpu}, {"cores", cores}}},
        {"memory",
         {
             {"totalKiB", mem_total},
             {"availableKiB", effective_available},
             {"usedKiB", mem_used},
             {"freeKiB", mem_free},
             {"buffersKiB", mem_buffers},
             {"cachedKiB", mem_cached + mem_sreclaimable},
             {"swapTotalKiB", swap_total},
             {"swapUsedKiB", swap_used},
         }},
        {"systemFd", system_fd},
        {"processes", processes},
    };
}

nlohmann::json SshMonitorService::ParseProcessesOutput(const std::string& output, const std::string& query)
{
    std::istringstream iss(output);
    std::string line;
    bool in_list = false;
    const auto lower_query = ToLower(Trim(query));

    std::vector<nlohmann::json> items;
    while (std::getline(iss, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "===UNSUPPORTED===")
        {
            std::string os_name;
            std::getline(iss, os_name);
            return {{"supported", false}, {"os", Trim(os_name)}, {"processes", nlohmann::json::array()}};
        }
        if (line == "===LIST===")
        {
            in_list = true;
            continue;
        }
        if (!in_list || line.empty()) continue;

        const auto parts = SplitPipe(line, 7);
        if (parts.size() < 7) continue;
        const auto pid = static_cast<int>(ParseInt64(parts[0], 0));
        if (pid <= 0) continue;
        const auto comm = Trim(parts[1]);
        const auto rss_toks = SplitWhitespace(parts[2]);
        const auto rss_kib = rss_toks.empty() ? 0ULL : ParseUint64(rss_toks[0]);
        const auto thr_toks = SplitWhitespace(parts[3]);
        const auto threads = thr_toks.empty() ? 0ULL : ParseUint64(thr_toks[0]);
        const bool fd_readable = parts[4] == "1";
        const auto fd_count = ParseInt64(parts[5], -1);
        const auto cmdline = Trim(parts[6]);

        if (!lower_query.empty())
        {
            const auto haystack = ToLower(std::to_string(pid) + " " + comm + " " + cmdline);
            if (haystack.find(lower_query) == std::string::npos) continue;
        }

        items.push_back({
            {"pid", pid},
            {"comm", comm},
            {"cmdline", cmdline},
            {"rssKiB", rss_kib},
            {"threads", threads},
            {"fdReadable", fd_readable},
            {"fdCount", fd_count},
        });
    }

    std::sort(items.begin(), items.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
        const auto ra = a.value("rssKiB", 0ULL);
        const auto rb = b.value("rssKiB", 0ULL);
        if (ra != rb) return ra > rb;
        return a.value("pid", 0) < b.value("pid", 0);
    });
    if (items.size() > 150) items.resize(150);

    auto result = nlohmann::json::array();
    for (auto& item : items) result.push_back(std::move(item));
    return {{"supported", true}, {"processes", result}};
}

nlohmann::json SshMonitorService::ParseFdDetailOutput(const std::string& output, int pid)
{
    std::istringstream iss(output);
    std::string line;
    std::string section;
    std::string comm;
    std::int64_t soft_limit = -1;
    std::int64_t hard_limit = -1;
    int total = 0;
    int sampled = 0;

    std::unordered_map<std::string, int> by_category = {
        {"socket", 0},
        {"pipe", 0},
        {"anon_inode", 0},
        {"device", 0},
        {"file", 0},
        {"deleted", 0},
    };
    std::unordered_map<std::string, int> target_counts;

    while (std::getline(iss, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "===NOTFOUND===")
        {
            return {{"found", false}, {"pid", pid}, {"message", "进程已退出或不存在。"}};
        }
        if (line == "===DENIED===")
        {
            return {
                {"found", true},
                {"permissionDenied", true},
                {"pid", pid},
                {"comm", comm},
                {"softLimit", soft_limit},
                {"hardLimit", hard_limit},
                {"message", "无权限读取 /proc/" + std::to_string(pid) + "/fd（需要同用户或 root 权限）。"},
            };
        }
        if (line == "===META===" || line == "===FDS===")
        {
            section = line;
            continue;
        }
        if (line.empty()) continue;

        if (section == "===META===")
        {
            const auto parts = SplitPipe(line, 2);
            if (parts.size() < 2) continue;
            if (parts[0] == "comm") comm = Trim(parts[1]);
            else if (parts[0] == "limit")
            {
                const auto [s, h] = ParseMaxOpenFilesLine(parts[1]);
                soft_limit = s;
                hard_limit = h;
            }
            else if (parts[0] == "total")
            {
                total = static_cast<int>(ParseInt64(parts[1], 0));
            }
        }
        else if (section == "===FDS===")
        {
            const auto target = Trim(line);
            if (target.empty()) continue;
            sampled += 1;

            std::string group_key = target;
            if (target.starts_with("socket:["))
            {
                by_category["socket"] += 1;
                group_key = "socket:[*]";
            }
            else if (target.starts_with("pipe:["))
            {
                by_category["pipe"] += 1;
                group_key = "pipe:[*]";
            }
            else if (target.starts_with("anon_inode:"))
            {
                by_category["anon_inode"] += 1;
                group_key = target;
            }
            else if (target.starts_with("/dev/"))
            {
                by_category["device"] += 1;
                group_key = target;
            }
            else
            {
                by_category["file"] += 1;
                if (target.find("(deleted)") != std::string::npos)
                {
                    by_category["deleted"] += 1;
                }
                group_key = target;
            }
            target_counts[group_key] += 1;
        }
    }

    std::vector<std::pair<std::string, int>> sorted_targets(target_counts.begin(), target_counts.end());
    std::sort(sorted_targets.begin(), sorted_targets.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    if (sorted_targets.size() > 30) sorted_targets.resize(30);

    auto top_targets = nlohmann::json::array();
    for (const auto& [name, count] : sorted_targets)
    {
        top_targets.push_back({{"target", name}, {"count", count}});
    }

    return {
        {"found", true},
        {"permissionDenied", false},
        {"pid", pid},
        {"comm", comm},
        {"total", total},
        {"sampled", sampled},
        {"truncated", total > sampled},
        {"softLimit", soft_limit},
        {"hardLimit", hard_limit},
        {"categories", by_category},
        {"topTargets", top_targets},
    };
}
} // namespace spacestation::ssh
