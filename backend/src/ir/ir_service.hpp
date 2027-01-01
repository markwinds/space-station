#pragma once

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace spacestation::ir
{
class IrService
{
  public:
    using EventCallback = std::function<void(const nlohmann::json&)>;

    explicit IrService(std::filesystem::path db_path);
    ~IrService();

    IrService(const IrService&) = delete;
    IrService& operator=(const IrService&) = delete;

    void SetEventCallback(EventCallback callback);

    nlohmann::json ListRemotes() const;
    nlohmann::json GetRemote(const std::string& id) const;
    nlohmann::json CreateRemote(const nlohmann::json& payload);
    nlohmann::json UpdateRemote(const std::string& id, const nlohmann::json& payload);
    void DeleteRemote(const std::string& id);

    void UpsertDeviceMetadata(const std::string& mac,
                              const std::string& default_name,
                              const std::string& ip,
                              const std::string& firmware);
    void EnsureDeviceHasRemote(const std::string& mac);
    std::string GetDeviceAlias(const std::string& mac) const;
    nlohmann::json SetDeviceAlias(const std::string& mac, const std::string& alias);
    std::unordered_map<std::string, int> GetDeviceSortOrders() const;
    nlohmann::json ReorderDevices(const std::vector<std::string>& ordered_macs);

    nlohmann::json UpdateAcState(const std::string& id, const nlohmann::json& state);
    nlohmann::json AddCustomButton(const std::string& remote_id, const nlohmann::json& button);
    nlohmann::json DeleteCustomButton(const std::string& remote_id, const std::string& button_id);

    nlohmann::json ListLogs(int limit = 80) const;
    nlohmann::json RecordLog(const std::string& device_id,
                             const std::string& direction,
                             const std::string& summary,
                             const nlohmann::json& payload);
    void ClearLogs();

  private:
    void OpenAndMigrateLocked();
    void SeedDefaultRemoteLocked();
    void EmitEvent(const nlohmann::json& event) const;
    nlohmann::json RowToRemoteJson(sqlite3_stmt* stmt) const;

    std::filesystem::path db_path_;
    mutable std::mutex mutex_;
    sqlite3* db_{nullptr};
    EventCallback event_callback_;
};
} // namespace spacestation::ir
