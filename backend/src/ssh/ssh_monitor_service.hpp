#pragma once

#include "ssh/sftp_service.hpp"

#include <nlohmann/json.hpp>

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct sqlite3;

namespace spacestation::ssh
{
struct MonitorHostConfig
{
    std::string host_id;
    bool enabled = false;
    int interval_seconds = 5;
    int retention_hours = 24;
    std::vector<int> pids;
    std::vector<std::string> patterns;
    std::int64_t updated_at_ms = 0;
};

class SshMonitorService
{
  public:
    using ExecCommandFn = std::function<SftpService::ExecResult(const std::string&, const std::string&, int)>;

    SshMonitorService(ExecCommandFn exec_fn, std::filesystem::path db_path, bool start_worker = true);
    ~SshMonitorService();

    SshMonitorService(const SshMonitorService&) = delete;
    SshMonitorService& operator=(const SshMonitorService&) = delete;

    nlohmann::json Sample(const std::string& host_id,
                          const std::vector<int>& pids,
                          const std::vector<std::string>& process_patterns) const;

    nlohmann::json ListProcesses(const std::string& host_id, const std::string& query = {}) const;

    nlohmann::json InspectProcessFds(const std::string& host_id, int pid) const;

    nlohmann::json GetHostConfigAndStatus(const std::string& host_id) const;
    nlohmann::json SaveHostConfig(const nlohmann::json& payload);
    nlohmann::json QueryHistory(const std::string& host_id,
                                std::int64_t from_ms,
                                std::int64_t to_ms,
                                int max_points = 240) const;
    int ClearHistory(const std::string& host_id);
    int PruneDeletedHosts(const std::unordered_set<std::string>& valid_host_ids);

    // Persists a precomputed sample point (used by background worker and unit tests).
    void StorePoint(const std::string& host_id, const nlohmann::json& point);
    int PruneExpiredForHost(const std::string& host_id, int retention_hours, std::int64_t now_ms);

    // Exposed for unit testing.
    static nlohmann::json ParseSampleOutput(const std::string& output,
                                            const std::vector<int>& requested_pids,
                                            const std::vector<std::string>& requested_patterns);
    static nlohmann::json ParseProcessesOutput(const std::string& output, const std::string& query);
    static nlohmann::json ParseFdDetailOutput(const std::string& output, int pid);

  private:
    struct CpuRawTicks
    {
        std::uint64_t user = 0;
        std::uint64_t system = 0;
        std::uint64_t iowait = 0;
        std::uint64_t idle = 0;
        std::uint64_t total = 0;
    };

    struct HostRuntimeState
    {
        bool has_prev_total = false;
        CpuRawTicks prev_total{};
        std::unordered_map<std::string, CpuRawTicks> prev_cores;
        std::unordered_map<int, std::uint64_t> prev_proc_ticks;
        std::uint64_t prev_system_total_ticks = 0;
        std::chrono::steady_clock::time_point next_due{};
        std::chrono::steady_clock::time_point last_prune{};
        std::int64_t last_sample_ms = 0;
        std::string last_error;
        int consecutive_errors = 0;
        nlohmann::json last_host_meta = nlohmann::json::object();
    };

    void InitDatabase();
    void LoadConfigsFromDatabase();
    void RunCollectorLoop(std::stop_token stop_token);
    nlohmann::json ComputeAndStoreSample(const std::string& host_id,
                                         const nlohmann::json& raw_sample,
                                         HostRuntimeState& state);
    nlohmann::json BuildStorageStatsLocked(const std::string& host_id) const;

    ExecCommandFn exec_fn_;
    std::filesystem::path db_path_;
    mutable std::mutex db_mutex_;
    sqlite3* db_ = nullptr;

    mutable std::mutex state_mutex_;
    std::condition_variable state_cv_;
    bool stopping_ = false;
    std::unordered_map<std::string, MonitorHostConfig> configs_;
    std::unordered_map<std::string, HostRuntimeState> runtime_states_;
    std::jthread worker_;
};
} // namespace spacestation::ssh
