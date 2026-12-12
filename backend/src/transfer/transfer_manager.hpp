#pragma once

#include "config/config_store.hpp"
#include "transfer/transfer.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace spacestation::transfer
{
class TransferManager
{
  public:
    explicit TransferManager(ConfigStore& config_store);
    ~TransferManager();

    nlohmann::json State() const;
    nlohmann::json UpdateServerConfig(const nlohmann::json& json);
    nlohmann::json StartServer();
    nlohmann::json StopServer();
    nlohmann::json StartClientJob(const nlohmann::json& json);
    nlohmann::json TestClientConnection(const nlohmann::json& json) const;
    nlohmann::json CancelClientJob(const std::string& id);
    nlohmann::json DeleteClientJob(const std::string& id);
    nlohmann::json ClearFinishedJobs();

  private:
    struct Job
    {
        std::string id;
        std::string status = "queued";
        std::string target_host;
        int target_port = 0;
        bool tls_enabled = true;
        std::string compression_mode = "stream";
        std::size_t chunk_size = kDefaultChunkSize;
        std::vector<std::string> request_files;
        std::int64_t created_at = 0;
        std::int64_t started_at = 0;
        std::int64_t finished_at = 0;
        std::vector<FileProgress> files;
        std::string error;
        bool finished = false;
        std::shared_ptr<CancelToken> cancel_token = std::make_shared<CancelToken>();
        std::thread thread;
    };

    void ReapCompletedJobs();
    void SaveStateUnlocked();
    static nlohmann::json JobJson(const Job& job);

    ConfigStore& config_store_;
    mutable std::mutex mutex_;
    ServerConfig server_config_;
    std::unique_ptr<Server> server_;
    std::unordered_map<std::string, std::unique_ptr<Job>> jobs_;
};
} // namespace spacestation::transfer
