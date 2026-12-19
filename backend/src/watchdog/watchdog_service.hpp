#pragma once

#include <nlohmann/json.hpp>

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

struct sqlite3;

namespace spacestation::watchdog
{
struct ProbeOutcome
{
    std::string status = "down"; // "up" | "degraded" | "down"
    int latency_ms = 0;
    int status_code = 0;
    int cert_days_remaining = -9999; // -9999 means N/A
    std::string message;
};

struct MonitorRecord
{
    std::string id;
    std::string name;
    std::string type = "http"; // "http" | "tcp" | "tls"
    std::string target;
    bool enabled = true;
    int interval_seconds = 60;
    int timeout_seconds = 10;
    int expected_status = 0; // 0 = any 2xx/3xx
    std::string keyword;
    bool verify_tls = true;
    int tls_warn_days = 14;
    bool alert_enabled = false;
    int alert_fail_threshold = 2;
    std::string alert_webhook_url;
    std::string alert_channel = "generic"; // generic | feishu | dingtalk | slack | bark
    std::string current_status = "unknown";
    int consecutive_failures = 0;
    bool alert_active = false;
    std::int64_t last_check_ms = 0;
    int last_latency_ms = 0;
    std::string last_message;
    int last_cert_days = -9999;
    std::int64_t created_at_ms = 0;
    std::int64_t updated_at_ms = 0;
};

class WatchdogService
{
  public:
    using EventCallback = std::function<void(const nlohmann::json&)>;
    using ProbeFn = std::function<ProbeOutcome(const MonitorRecord&)>;

    explicit WatchdogService(std::filesystem::path db_path, bool start_worker = true, ProbeFn custom_probe = {});
    ~WatchdogService();

    WatchdogService(const WatchdogService&) = delete;
    WatchdogService& operator=(const WatchdogService&) = delete;

    void SetEventCallback(EventCallback callback);
    void Stop();

    nlohmann::json ListMonitors();
    std::optional<nlohmann::json> GetMonitorDetail(const std::string& id, int history_limit = 80);
    nlohmann::json CreateMonitor(const nlohmann::json& payload);
    std::optional<nlohmann::json> UpdateMonitor(const std::string& id, const nlohmann::json& payload);
    bool DeleteMonitor(const std::string& id);
    std::optional<nlohmann::json> CheckMonitorNow(const std::string& id);
    nlohmann::json SendTestAlert(const std::string& channel, const std::string& webhook_url);

    // Pure helpers exposed for testing
    static ProbeOutcome ExecuteProbe(const MonitorRecord& monitor);
    static nlohmann::json BuildAlertPayload(const std::string& channel,
                                            const MonitorRecord& monitor,
                                            const ProbeOutcome& outcome,
                                            bool recovered);

  private:
    void EnsureDatabaseUnlocked();
    void CloseDatabaseUnlocked();
    std::optional<MonitorRecord> LoadMonitorUnlocked(const std::string& id);
    std::vector<MonitorRecord> LoadAllMonitorsUnlocked();
    nlohmann::json BuildMonitorSummaryUnlocked(const MonitorRecord& rec);
    nlohmann::json RecordProbeResult(const MonitorRecord& before, const ProbeOutcome& outcome);
    void DispatchAlertWebhook(const MonitorRecord& monitor, const ProbeOutcome& outcome, bool recovered);
    void EmitEvent(const nlohmann::json& event) const;
    void RunSchedulerLoop(std::stop_token token);

    std::filesystem::path db_path_;
    sqlite3* db_{nullptr};
    ProbeFn probe_fn_;
    mutable std::mutex mutex_;
    mutable std::mutex callback_mutex_;
    EventCallback event_callback_;
    std::unordered_map<std::string, std::int64_t> next_due_ms_;
    std::condition_variable_any scheduler_cv_;
    std::jthread scheduler_thread_;
};
} // namespace spacestation::watchdog
