#pragma once

#include "config/config_store.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>

namespace spacestation::ssh
{
class SftpService
{
  public:
    explicit SftpService(ConfigStore& config_store);
    ~SftpService();

    void RunAsync(std::function<void()> task);
    void Prewarm(const std::string& host_id);

    nlohmann::json List(const std::string& host_id, const std::string& path) const;
    void CreateDirectory(const std::string& host_id, const std::string& path) const;
    void Remove(const std::string& host_id, const std::string& path, bool directory) const;
    void Rename(const std::string& host_id, const std::string& from, const std::string& to) const;

    nlohmann::json StartUploadChunk(const std::string& upload_id,
                                    const std::string& host_id,
                                    const std::string& path,
                                    std::uint64_t offset,
                                    std::uint64_t total_size,
                                    std::string content);
    nlohmann::json UploadState(const std::string& upload_id) const;
    void RemoveUpload(const std::string& upload_id, bool cancel = false);

    void StartDownload(const std::string& download_id,
                       const std::string& host_id,
                       const std::string& path,
                       std::function<bool(std::string_view)> on_chunk,
                       std::function<void(const std::string&)> on_complete);
    nlohmann::json DownloadState(const std::string& download_id) const;
    void RemoveDownload(const std::string& download_id, bool cancel = false);

    nlohmann::json StartForward(const std::string& host_id, int local_port,
                                const std::string& remote_host, int remote_port);
    void StopForward(const std::string& id);
    nlohmann::json ForwardState() const;

    struct ExecResult
    {
        std::string stdout_text;
        std::string stderr_text;
        int exit_code = 0;
    };
    ExecResult ExecCommand(const std::string& host_id, const std::string& command, int timeout_seconds = 15) const;

  private:
    struct ConnectionPool;
    struct AsyncExecutor;
    struct ForwardStateData;
    struct DownloadStateData;
    struct UploadStateData;

    struct ForwardTask
    {
        std::shared_ptr<ForwardStateData> state;
        std::jthread thread;
    };

    struct DownloadTask
    {
        std::shared_ptr<DownloadStateData> state;
        std::jthread thread;
    };

    struct UploadTask
    {
        std::shared_ptr<UploadStateData> state;
        std::jthread thread;
    };

    ConfigStore& config_store_;
    std::unique_ptr<ConnectionPool> connection_pool_;
    std::unique_ptr<ConnectionPool> exec_pool_;
    std::unique_ptr<AsyncExecutor> async_executor_;
    mutable std::mutex forwards_mutex_;
    std::unordered_map<std::string, ForwardTask> forwards_;
    mutable std::mutex downloads_mutex_;
    std::unordered_map<std::string, DownloadTask> downloads_;
    mutable std::mutex uploads_mutex_;
    std::unordered_map<std::string, UploadTask> uploads_;
};
} // namespace spacestation::ssh
