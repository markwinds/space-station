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

    // --- Remote Templates (Shared Remote Pool) ---
    nlohmann::json ListTemplates() const;
    nlohmann::json GetTemplate(const std::string& id) const;
    nlohmann::json CreateTemplate(const nlohmann::json& payload);
    nlohmann::json UpdateTemplate(const std::string& id, const nlohmann::json& payload);
    void DeleteTemplate(const std::string& id);
    nlohmann::json AddTemplateButton(const std::string& template_id, const nlohmann::json& button);
    nlohmann::json DeleteTemplateButton(const std::string& template_id, const std::string& button_id);

    // --- Smart Preset Matching & Quick Build ---
    nlohmann::json MatchPresets(const nlohmann::json& signals) const;
    nlohmann::json QuickBuildFromPreset(const std::string& preset_id,
                                        const std::string& device_mac,
                                        const std::string& custom_name = {},
                                        const nlohmann::json& initial_ac_state = nullptr);

    // --- Device <-> Template Many-to-Many Bindings (Per-Device State) ---
    nlohmann::json ListBindings(const std::string& device_mac = {}) const;
    nlohmann::json GetBinding(const std::string& binding_id) const;
    nlohmann::json BindTemplateToDevice(const std::string& device_mac,
                                        const std::string& template_id,
                                        const std::string& custom_name = {});
    nlohmann::json UpdateBinding(const std::string& binding_id, const nlohmann::json& payload);
    nlohmann::json UpdateBindingAcState(const std::string& binding_id, const nlohmann::json& state);
    nlohmann::json CopyBindingState(const std::string& source_binding_id, const std::string& target_binding_id);
    void DeleteBinding(const std::string& binding_id);
    void EnsureDeviceHasDefaultBinding(const std::string& mac);

    // --- Devices (MAC Primary Key) ---
    nlohmann::json ListSavedDevices() const;
    void UpsertDeviceMetadata(const std::string& mac,
                              const std::string& default_name,
                              const std::string& ip,
                              const std::string& firmware);
    std::string GetDeviceAlias(const std::string& mac) const;
    nlohmann::json SetDeviceAlias(const std::string& mac, const std::string& alias);
    void DeleteDevice(const std::string& mac);
    std::unordered_map<std::string, int> GetDeviceSortOrders() const;
    nlohmann::json ReorderDevices(const std::vector<std::string>& ordered_macs);

    // --- Logs ---
    nlohmann::json ListLogs(int limit = 80) const;
    nlohmann::json RecordLog(const std::string& device_id,
                             const std::string& direction,
                             const std::string& summary,
                             const nlohmann::json& payload);
    void ClearLogs();

    // --- Signed OTA Firmware Hosting ---
    nlohmann::json GetFirmwareInfo() const;
    nlohmann::json SaveSignedFirmwarePackage(const std::string& raw_ssfw);
    nlohmann::json SetFirmwareAutoUpgrade(bool enabled);
    std::filesystem::path GetFirmwareBinaryPath() const;
    static int CompareVersions(const std::string& a, const std::string& b);

    // --- One-Tap Scenes ---
    nlohmann::json ListScenes() const;
    nlohmann::json GetScene(const std::string& id) const;
    nlohmann::json CreateScene(const nlohmann::json& payload);
    nlohmann::json UpdateScene(const std::string& id, const nlohmann::json& payload);
    void DeleteScene(const std::string& id);

    // --- Cloud Schedules (Countdown / Recurring) ---
    nlohmann::json ListSchedules() const;
    nlohmann::json CreateSchedule(const nlohmann::json& payload);
    nlohmann::json UpdateSchedule(const std::string& id, const nlohmann::json& payload);
    void DeleteSchedule(const std::string& id);
    std::vector<nlohmann::json> CollectDueSchedulesAndAdvance();

  private:
    void OpenAndMigrateLocked();
    void SeedBuiltinTemplatesLocked();
    void EmitEvent(const nlohmann::json& event) const;
    nlohmann::json RowToTemplateJson(sqlite3_stmt* stmt) const;
    nlohmann::json RowToBindingJson(sqlite3_stmt* stmt) const;

    std::filesystem::path db_path_;
    mutable std::mutex mutex_;
    sqlite3* db_{nullptr};
    EventCallback event_callback_;
};
} // namespace spacestation::ir
