#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>

namespace spacestation
{
struct AppConfig
{
    std::string data_path;
    std::string log_level = "info";
    int port = 443;
    bool http_enabled = false;
    int http_port = 80;
    std::string certificate_path;
    std::string private_key_path;
    std::string trusted_root_certificate_path;
};

class ConfigStore
{
  public:
    ConfigStore();
    explicit ConfigStore(std::filesystem::path config_path);

    AppConfig Load();
    void SavePartial(const nlohmann::json& patch);
    nlohmann::json ToJson(const AppConfig& config) const;
    nlohmann::json LoadTimeManagerState();
    void SaveTimeManagerState(const nlohmann::json& json);
    nlohmann::json LoadHabitState();
    void SaveHabitState(const nlohmann::json& json);
    nlohmann::json LoadCommandSnippets();
    nlohmann::json SaveCommandSnippet(const nlohmann::json& json);
    bool DeleteCommandSnippet(const std::string& id);
    nlohmann::json LoadSshHosts();
    void SaveSshHosts(const nlohmann::json& json);
    nlohmann::json LoadTcpSerialTargets();
    nlohmann::json SaveTcpSerialTargets(const nlohmann::json& json);
    bool SaveSshHostFingerprint(const std::string& id, const std::string& fingerprint);
    nlohmann::json LoadSshCredentialProfiles();
    nlohmann::json SaveSshCredentialProfile(const nlohmann::json& profile);
    bool DeleteSshCredentialProfile(const std::string& id);
    nlohmann::json LoadSshProxyProfiles();
    nlohmann::json SaveSshProxyProfile(const nlohmann::json& profile);
    bool DeleteSshProxyProfile(const std::string& id);
    std::optional<nlohmann::json> LoadSshProxyForHost(const nlohmann::json& host);
    bool HostHasSshCredential(const nlohmann::json& host);
    std::optional<nlohmann::json> LoadSshCredentialForHost(const nlohmann::json& host,
                                                           std::string* resolved_username = nullptr);
    std::string SaveHostSessionCredential(const std::string& host_id, const nlohmann::json& credential);
    std::uint64_t SshConfigRevision() const noexcept;
    nlohmann::json LoadAuthenticatorEntries();
    void SaveAuthenticatorEntry(const nlohmann::json& entry);
    void DeleteAuthenticatorEntry(const std::string& id);
    nlohmann::json LoadTransferConfig();
    void SaveTransferConfig(const nlohmann::json& json);
    nlohmann::json LoadAiProfiles();
    nlohmann::json SaveAiProfile(const nlohmann::json& profile);
    bool DeleteAiProfile(const std::string& id);
    std::optional<nlohmann::json> LoadAiProfileSecret(const std::string& id = {});
    nlohmann::json ExportBackupModules(const std::unordered_set<std::string>& modules);
    nlohmann::json ImportBackupModules(const nlohmann::json& data,
                                       const std::unordered_set<std::string>& modules,
                                       bool merge = false);

    static std::filesystem::path DefaultDataPath();
    static std::filesystem::path DefaultConfigPath();
    static std::filesystem::path DefaultCertificatePath();
    static std::filesystem::path DefaultPrivateKeyPath();
    static std::string ResolvePath(const std::string& path);

  private:
    nlohmann::json LoadJsonUnlocked();
    void SaveJsonUnlocked(const nlohmann::json& json);
    nlohmann::json BuildDefaultJson() const;
    nlohmann::json BuildDefaultTimeManagerStateJson() const;
    nlohmann::json NormalizeTimeManagerState(const nlohmann::json& input) const;
    nlohmann::json BuildDefaultHabitStateJson() const;
    std::filesystem::path DatabasePathForConfigJson(const nlohmann::json& json) const;
    nlohmann::json LoadBusinessJsonUnlocked(const std::string& key, const nlohmann::json& fallback);
    void SaveBusinessJsonUnlocked(const std::string& key, const nlohmann::json& json);

    std::filesystem::path config_path_;
    mutable std::mutex mutex_;
    std::atomic<std::uint64_t> ssh_config_revision_{1};
};
} // namespace spacestation
