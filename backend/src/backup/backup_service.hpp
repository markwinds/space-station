#pragma once

#include "config/config_store.hpp"
#include "netdebug/http_debug_service.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace spacestation::backup
{
struct BackupServiceCallbacks
{
    std::function<void()> on_plugins_restored;
};

class BackupService
{
  public:
    BackupService(ConfigStore& config_store,
                  netdebug::HttpDebugService& http_debug_service,
                  std::filesystem::path data_root,
                  BackupServiceCallbacks callbacks = {},
                  std::string app_version = "dev",
                  std::string platform = "unknown");

    nlohmann::json GetSummary();

    std::string CreateEncryptedBackup(const std::string& passphrase,
                                      const std::vector<std::string>& requested_modules = {},
                                      nlohmann::json* out_manifest = nullptr);

    nlohmann::json InspectEncryptedBackup(const std::string& archive_bytes,
                                          const std::string& passphrase) const;

    nlohmann::json RestoreEncryptedBackup(const std::string& archive_bytes,
                                          const std::string& passphrase,
                                          const std::vector<std::string>& requested_modules = {},
                                          const std::string& mode = "replace");

    nlohmann::json ListLocalSnapshots() const;
    nlohmann::json SaveLocalSnapshot(const std::string& passphrase,
                                     const std::vector<std::string>& requested_modules = {},
                                     const std::string& label = {});
    std::optional<std::pair<std::string, std::string>> ReadLocalSnapshot(const std::string& filename) const;
    bool DeleteLocalSnapshot(const std::string& filename);

    static const std::vector<std::string>& AllModules();

  private:
    std::filesystem::path BackupsDirectory() const;
    std::filesystem::path DocsDirectory() const;
    std::filesystem::path PluginsDirectory() const;

    ConfigStore& config_store_;
    netdebug::HttpDebugService& http_debug_service_;
    std::filesystem::path data_root_;
    BackupServiceCallbacks callbacks_;
    std::string app_version_;
    std::string platform_;
    mutable std::mutex mutex_;
};
} // namespace spacestation::backup
