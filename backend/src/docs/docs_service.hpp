#pragma once

#include "config/config_store.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>

namespace spacestation::docs
{
struct LoadedAsset
{
    std::string filename;
    std::string content_type;
    std::string data;
};

class DocsService
{
  public:
    explicit DocsService(ConfigStore& config_store);

    nlohmann::json GetTree();
    nlohmann::json CreateFolder(const nlohmann::json& payload);
    nlohmann::json UpdateFolder(const nlohmann::json& payload);
    bool DeleteFolder(const std::string& id);

    nlohmann::json GetDocument(const std::string& id);
    nlohmann::json CreateDocument(const nlohmann::json& payload);
    nlohmann::json UpdateDocument(const nlohmann::json& payload);
    bool DeleteDocument(const std::string& id);
    nlohmann::json SearchDocuments(const std::string& query);

    nlohmann::json CreateAsset(const std::string& extension, const std::string& binary_data);
    nlohmann::json UpdateAsset(const std::string& filename, const std::string& binary_data);
    std::optional<LoadedAsset> ReadAsset(const std::string& filename);

  private:
    std::filesystem::path DocsRootUnlocked() const;
    nlohmann::json LoadMetaUnlocked(const std::filesystem::path& root) const;
    void SaveMetaUnlocked(const std::filesystem::path& root, const nlohmann::json& meta) const;
    static std::string ReadTextFile(const std::filesystem::path& path);
    static void WriteFileAtomic(const std::filesystem::path& path, const std::string& content);

    ConfigStore& config_store_;
    mutable std::mutex mutex_;
};
} // namespace spacestation::docs
