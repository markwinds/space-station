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
#include <vector>

struct sqlite3;

namespace spacestation::clipboard
{
struct BlobDownload
{
    std::string id;
    std::string filename;
    std::string mime_type;
    std::string data;
    bool burned = false;
};

class ClipboardService
{
  public:
    using EventCallback = std::function<void(const nlohmann::json&)>;

    explicit ClipboardService(std::filesystem::path storage_dir, bool start_worker = true);
    ~ClipboardService();

    ClipboardService(const ClipboardService&) = delete;
    ClipboardService& operator=(const ClipboardService&) = delete;

    void SetEventCallback(EventCallback callback);
    void Stop();

    nlohmann::json ListItems(const std::string& kind_filter = {}, const std::string& query = {});
    nlohmann::json CreateTextItem(const nlohmann::json& payload);
    nlohmann::json CreateFileItem(const std::string& filename,
                                  const std::string& mime_type,
                                  const std::string& data,
                                  const std::string& device_label,
                                  int ttl_seconds,
                                  bool burn_after_read,
                                  bool pinned);

    std::optional<nlohmann::json> UpdateItem(const std::string& id, const nlohmann::json& patch);
    std::optional<nlohmann::json> ConsumeTextItem(const std::string& id);
    std::optional<BlobDownload> ReadItemBlob(const std::string& id, bool consume_if_burn = false);
    bool DeleteItem(const std::string& id);
    int ClearItems(bool keep_pinned = true);
    int PurgeExpired();

  private:
    void EnsureDatabaseUnlocked();
    void CloseDatabaseUnlocked();
    int PurgeExpiredUnlocked(std::vector<std::string>* out_removed_ids = nullptr);
    void PruneOverflowUnlocked(std::vector<std::string>* out_removed_ids = nullptr);
    void RemoveBlobFile(const std::string& blob_name) const;
    void EmitEvent(const nlohmann::json& event) const;
    void RunSweeperLoop(std::stop_token token);

    std::filesystem::path storage_dir_;
    std::filesystem::path db_path_;
    std::filesystem::path blobs_dir_;
    sqlite3* db_{nullptr};
    mutable std::mutex mutex_;
    mutable std::mutex callback_mutex_;
    EventCallback event_callback_;
    std::condition_variable_any sweeper_cv_;
    std::jthread sweeper_thread_;
};
} // namespace spacestation::clipboard
