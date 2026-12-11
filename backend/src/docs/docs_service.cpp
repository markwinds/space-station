#include "docs/docs_service.hpp"

#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <unordered_set>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace spacestation::docs
{
namespace
{
constexpr std::size_t kMaxAssetBytes = 20ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaxDocumentBytes = 8ULL * 1024ULL * 1024ULL;

std::string Trim(std::string value)
{
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::string HexEncode(const unsigned char* data, std::size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string out(size * 2, '\0');
    for (std::size_t i = 0; i < size; ++i)
    {
        out[i * 2] = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 0x0f];
    }
    return out;
}

std::string RandomId(const char* prefix)
{
    std::array<unsigned char, 12> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("文档 ID 生成失败。");
    }
    return std::string(prefix) + "-" + HexEncode(bytes.data(), bytes.size());
}

std::string CurrentIsoUtc()
{
    const auto now = std::chrono::system_clock::now();
    const auto seconds = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec);
    return std::string(buffer);
}

std::string ToLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool IsSafeId(const std::string& id)
{
    if (id.empty() || id.size() > 80) return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '-' || ch == '_';
    });
}

std::string NormalizeAssetExtension(std::string ext)
{
    ext = ToLowerAscii(Trim(std::move(ext)));
    while (!ext.empty() && ext.front() == '.') ext.erase(ext.begin());
    if (ext == "jpeg") return "jpg";
    if (ext == "png" || ext == "jpg" || ext == "webp" || ext == "gif" || ext == "svg" || ext == "drawio.svg")
    {
        return ext;
    }
    throw std::invalid_argument("不支持的图片格式，仅支持 png / jpg / webp / gif / svg / drawio.svg。");
}

bool IsSafeAssetFilename(const std::string& filename)
{
    if (filename.empty() || filename.size() > 120) return false;
    if (filename.find("..") != std::string::npos || filename.find('/') != std::string::npos ||
        filename.find('\\') != std::string::npos)
    {
        return false;
    }
    return std::all_of(filename.begin(), filename.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.';
    });
}

std::string AssetContentType(const std::string& filename)
{
    const auto lower = ToLowerAscii(filename);
    if (lower.ends_with(".svg")) return "image/svg+xml";
    if (lower.ends_with(".png")) return "image/png";
    if (lower.ends_with(".jpg") || lower.ends_with(".jpeg")) return "image/jpeg";
    if (lower.ends_with(".webp")) return "image/webp";
    if (lower.ends_with(".gif")) return "image/gif";
    return "application/octet-stream";
}

std::string JsonString(const nlohmann::json& obj, const char* key, const std::string& fallback = {})
{
    if (!obj.is_object()) return fallback;
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) return fallback;
    return it->get<std::string>();
}

bool JsonBool(const nlohmann::json& obj, const char* key, bool fallback = false)
{
    if (!obj.is_object()) return fallback;
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) return fallback;
    return it->get<bool>();
}

std::string MakeSearchSnippet(const std::string& content, std::size_t match_pos, std::size_t query_len)
{
    const std::size_t radius = 48;
    std::size_t start = match_pos > radius ? match_pos - radius : 0;
    while (start > 0 && (static_cast<unsigned char>(content[start]) & 0xC0U) == 0x80U) --start;
    std::size_t end = std::min(content.size(), match_pos + query_len + radius);
    while (end < content.size() && (static_cast<unsigned char>(content[end]) & 0xC0U) == 0x80U) ++end;
    std::string snippet = content.substr(start, end - start);
    for (char& ch : snippet)
    {
        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
    }
    if (start > 0) snippet = "…" + snippet;
    if (end < content.size()) snippet += "…";
    return snippet;
}
} // namespace

DocsService::DocsService(ConfigStore& config_store)
    : config_store_(config_store)
{
}

std::filesystem::path DocsService::DocsRootUnlocked() const
{
    const auto app_config = config_store_.Load();
    std::filesystem::path base = app_config.data_path.empty() ? ConfigStore::DefaultDataPath() : std::filesystem::path(app_config.data_path);
    return base / "docs";
}

nlohmann::json DocsService::LoadMetaUnlocked(const std::filesystem::path& root) const
{
    const auto meta_path = root / "meta.json";
    nlohmann::json meta = {{"folders", nlohmann::json::array()}, {"docs", nlohmann::json::array()}};
    std::error_code ec;
    if (!std::filesystem::is_regular_file(meta_path, ec) || ec)
    {
        return meta;
    }
    std::ifstream input(meta_path, std::ios::binary);
    if (!input) return meta;
    const auto parsed = nlohmann::json::parse(input, nullptr, false);
    if (parsed.is_object())
    {
        if (parsed.contains("folders") && parsed["folders"].is_array()) meta["folders"] = parsed["folders"];
        if (parsed.contains("docs") && parsed["docs"].is_array()) meta["docs"] = parsed["docs"];
    }
    return meta;
}

void DocsService::SaveMetaUnlocked(const std::filesystem::path& root, const nlohmann::json& meta) const
{
    WriteFileAtomic(root / "meta.json", meta.dump(2));
}

std::string DocsService::ReadTextFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

void DocsService::WriteFileAtomic(const std::filesystem::path& path, const std::string& content)
{
    std::filesystem::create_directories(path.parent_path());
    const auto tmp = path.parent_path() / (path.filename().string() + ".tmp");
    {
        std::ofstream output(tmp, std::ios::binary | std::ios::trunc);
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        output.flush();
        if (!output)
        {
            std::error_code ignored;
            std::filesystem::remove(tmp, ignored);
            throw std::runtime_error("写入文档文件失败。");
        }
    }
    std::error_code rename_error;
#ifdef _WIN32
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        rename_error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
    }
#else
    std::filesystem::rename(tmp, path, rename_error);
#endif
    if (rename_error)
    {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        throw std::runtime_error("保存文档文件失败。");
    }
}

nlohmann::json DocsService::GetTree()
{
    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    return LoadMetaUnlocked(root);
}

nlohmann::json DocsService::CreateFolder(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("目录参数无效。");
    const auto name = Trim(JsonString(payload, "name"));
    if (name.empty() || name.size() > 120) throw std::invalid_argument("目录名称不能为空且不能超过 120 字节。");
    const auto parent_id = Trim(JsonString(payload, "parentId"));

    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    auto meta = LoadMetaUnlocked(root);
    auto& folders = meta["folders"];
    if (!parent_id.empty())
    {
        const bool exists = std::any_of(folders.begin(), folders.end(), [&](const auto& item) {
            return item.is_object() && JsonString(item, "id") == parent_id;
        });
        if (!exists) throw std::invalid_argument("上级目录不存在。");
    }
    const auto now = CurrentIsoUtc();
    nlohmann::json folder = {
        {"id", RandomId("dir")},
        {"name", name},
        {"parentId", parent_id},
        {"createdAt", now},
        {"updatedAt", now},
    };
    folders.push_back(folder);
    SaveMetaUnlocked(root, meta);
    return folder;
}

nlohmann::json DocsService::UpdateFolder(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("目录参数无效。");
    const auto id = Trim(JsonString(payload, "id"));
    if (!IsSafeId(id)) throw std::invalid_argument("目录 ID 无效。");

    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    auto meta = LoadMetaUnlocked(root);
    auto& folders = meta["folders"];
    auto found = std::find_if(folders.begin(), folders.end(), [&](const auto& item) {
        return item.is_object() && JsonString(item, "id") == id;
    });
    if (found == folders.end()) throw std::runtime_error("目录不存在。");

    if (payload.contains("name") && payload["name"].is_string())
    {
        const auto name = Trim(payload["name"].get<std::string>());
        if (name.empty() || name.size() > 120) throw std::invalid_argument("目录名称不能为空且不能超过 120 字节。");
        (*found)["name"] = name;
    }
    if (payload.contains("parentId") && payload["parentId"].is_string())
    {
        const auto parent_id = Trim(payload["parentId"].get<std::string>());
        if (parent_id == id) throw std::invalid_argument("不能将目录移动到自身下面。");
        if (!parent_id.empty())
        {
            // Check existence and prevent cycles
            std::string cursor = parent_id;
            std::unordered_set<std::string> visited;
            bool found_parent = false;
            while (!cursor.empty())
            {
                if (cursor == id) throw std::invalid_argument("不能将目录移动到其子目录下面。");
                if (!visited.insert(cursor).second) break;
                const auto it = std::find_if(folders.begin(), folders.end(), [&](const auto& item) {
                    return item.is_object() && JsonString(item, "id") == cursor;
                });
                if (it == folders.end())
                {
                    if (!found_parent) throw std::invalid_argument("目标上级目录不存在。");
                    break;
                }
                found_parent = true;
                cursor = Trim(JsonString(*it, "parentId"));
            }
        }
        (*found)["parentId"] = parent_id;
    }
    (*found)["updatedAt"] = CurrentIsoUtc();
    const auto updated = *found;
    SaveMetaUnlocked(root, meta);
    return updated;
}

bool DocsService::DeleteFolder(const std::string& id)
{
    if (!IsSafeId(id)) return false;
    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    auto meta = LoadMetaUnlocked(root);
    auto& folders = meta["folders"];
    auto& docs = meta["docs"];

    std::unordered_set<std::string> removed_folders;
    const bool exists = std::any_of(folders.begin(), folders.end(), [&](const auto& item) {
        return item.is_object() && JsonString(item, "id") == id;
    });
    if (!exists) return false;
    removed_folders.insert(id);

    bool added = true;
    while (added)
    {
        added = false;
        for (const auto& folder : folders)
        {
            if (!folder.is_object()) continue;
            const auto fid = JsonString(folder, "id");
            const auto pid = JsonString(folder, "parentId");
            if (!fid.empty() && removed_folders.contains(pid) && removed_folders.insert(fid).second)
            {
                added = true;
            }
        }
    }

    folders.erase(std::remove_if(folders.begin(), folders.end(), [&](const auto& item) {
        return item.is_object() && removed_folders.contains(JsonString(item, "id"));
    }), folders.end());

    std::vector<std::string> removed_doc_ids;
    docs.erase(std::remove_if(docs.begin(), docs.end(), [&](const auto& item) {
        if (!item.is_object()) return false;
        if (removed_folders.contains(JsonString(item, "folderId")))
        {
            const auto doc_id = JsonString(item, "id");
            if (!doc_id.empty()) removed_doc_ids.push_back(doc_id);
            return true;
        }
        return false;
    }), docs.end());

    SaveMetaUnlocked(root, meta);
    for (const auto& doc_id : removed_doc_ids)
    {
        std::error_code ignored;
        std::filesystem::remove(root / "pages" / (doc_id + ".md"), ignored);
    }
    return true;
}

nlohmann::json DocsService::GetDocument(const std::string& id)
{
    if (!IsSafeId(id)) throw std::invalid_argument("文档 ID 无效。");
    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    const auto meta = LoadMetaUnlocked(root);
    const auto& docs = meta["docs"];
    const auto found = std::find_if(docs.begin(), docs.end(), [&](const auto& item) {
        return item.is_object() && JsonString(item, "id") == id;
    });
    if (found == docs.end()) throw std::runtime_error("文档不存在。");
    auto doc = *found;
    doc["content"] = ReadTextFile(root / "pages" / (id + ".md"));
    return doc;
}

nlohmann::json DocsService::CreateDocument(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("文档参数无效。");
    auto title = Trim(JsonString(payload, "title"));
    if (title.empty()) title = "未命名文档";
    if (title.size() > 180) title.resize(180);
    const auto folder_id = Trim(JsonString(payload, "folderId"));
    const auto content = JsonString(payload, "content");
    if (content.size() > kMaxDocumentBytes) throw std::invalid_argument("文档内容过大。");

    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    auto meta = LoadMetaUnlocked(root);
    if (!folder_id.empty())
    {
        const auto& folders = meta["folders"];
        const bool exists = std::any_of(folders.begin(), folders.end(), [&](const auto& item) {
            return item.is_object() && JsonString(item, "id") == folder_id;
        });
        if (!exists) throw std::invalid_argument("所属目录不存在。");
    }

    const auto id = RandomId("doc");
    const auto now = CurrentIsoUtc();
    nlohmann::json doc_meta = {
        {"id", id},
        {"title", title},
        {"folderId", folder_id},
        {"pinned", false},
        {"createdAt", now},
        {"updatedAt", now},
    };
    WriteFileAtomic(root / "pages" / (id + ".md"), content);
    meta["docs"].push_back(doc_meta);
    SaveMetaUnlocked(root, meta);

    doc_meta["content"] = content;
    return doc_meta;
}

nlohmann::json DocsService::UpdateDocument(const nlohmann::json& payload)
{
    if (!payload.is_object()) throw std::invalid_argument("文档参数无效。");
    const auto id = Trim(JsonString(payload, "id"));
    if (!IsSafeId(id)) throw std::invalid_argument("文档 ID 无效。");

    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    auto meta = LoadMetaUnlocked(root);
    auto& docs = meta["docs"];
    auto found = std::find_if(docs.begin(), docs.end(), [&](const auto& item) {
        return item.is_object() && JsonString(item, "id") == id;
    });
    if (found == docs.end()) throw std::runtime_error("文档不存在。");

    if (payload.contains("title") && payload["title"].is_string())
    {
        auto title = Trim(payload["title"].get<std::string>());
        if (title.empty()) title = "未命名文档";
        if (title.size() > 180) title.resize(180);
        (*found)["title"] = title;
    }
    if (payload.contains("folderId") && payload["folderId"].is_string())
    {
        const auto folder_id = Trim(payload["folderId"].get<std::string>());
        if (!folder_id.empty())
        {
            const auto& folders = meta["folders"];
            const bool exists = std::any_of(folders.begin(), folders.end(), [&](const auto& item) {
                return item.is_object() && JsonString(item, "id") == folder_id;
            });
            if (!exists) throw std::invalid_argument("目标目录不存在。");
        }
        (*found)["folderId"] = folder_id;
    }
    if (payload.contains("pinned") && payload["pinned"].is_boolean())
    {
        (*found)["pinned"] = JsonBool(payload, "pinned", false);
    }
    std::string content;
    const bool has_content = payload.contains("content") && payload["content"].is_string();
    if (has_content)
    {
        content = payload["content"].get<std::string>();
        if (content.size() > kMaxDocumentBytes) throw std::invalid_argument("文档内容过大。");
        WriteFileAtomic(root / "pages" / (id + ".md"), content);
    }
    else
    {
        content = ReadTextFile(root / "pages" / (id + ".md"));
    }

    (*found)["updatedAt"] = CurrentIsoUtc();
    auto result = *found;
    SaveMetaUnlocked(root, meta);
    result["content"] = std::move(content);
    return result;
}

bool DocsService::DeleteDocument(const std::string& id)
{
    if (!IsSafeId(id)) return false;
    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    auto meta = LoadMetaUnlocked(root);
    auto& docs = meta["docs"];
    const auto original_size = docs.size();
    docs.erase(std::remove_if(docs.begin(), docs.end(), [&](const auto& item) {
        return item.is_object() && JsonString(item, "id") == id;
    }), docs.end());
    if (docs.size() == original_size) return false;
    SaveMetaUnlocked(root, meta);
    std::error_code ignored;
    std::filesystem::remove(root / "pages" / (id + ".md"), ignored);
    return true;
}

nlohmann::json DocsService::SearchDocuments(const std::string& query)
{
    const auto trimmed = Trim(query);
    auto results = nlohmann::json::array();
    if (trimmed.empty()) return results;
    const auto needle = ToLowerAscii(trimmed);

    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    const auto meta = LoadMetaUnlocked(root);
    for (const auto& doc : meta["docs"])
    {
        if (!doc.is_object()) continue;
        const auto id = JsonString(doc, "id");
        const auto title = JsonString(doc, "title");
        const auto title_lower = ToLowerAscii(title);
        const bool title_match = title_lower.find(needle) != std::string::npos;
        const auto content = ReadTextFile(root / "pages" / (id + ".md"));
        const auto content_lower = ToLowerAscii(content);
        const auto content_pos = content_lower.find(needle);
        if (!title_match && content_pos == std::string::npos) continue;

        results.push_back({
            {"id", id},
            {"title", title},
            {"folderId", JsonString(doc, "folderId")},
            {"updatedAt", JsonString(doc, "updatedAt")},
            {"snippet", content_pos != std::string::npos ? MakeSearchSnippet(content, content_pos, needle.size()) : ""},
        });
    }
    return results;
}

nlohmann::json DocsService::CreateAsset(const std::string& extension, const std::string& binary_data)
{
    if (binary_data.empty()) throw std::invalid_argument("上传文件不能为空。");
    if (binary_data.size() > kMaxAssetBytes) throw std::invalid_argument("上传文件不能超过 20 MiB。");
    const auto ext = NormalizeAssetExtension(extension);
    const auto id = RandomId(ext == "drawio.svg" ? "diagram" : "img");
    const auto filename = id + "." + ext;

    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    WriteFileAtomic(root / "assets" / filename, binary_data);
    return {
        {"ok", true},
        {"id", id},
        {"filename", filename},
        {"kind", ext == "drawio.svg" ? "drawio" : "image"},
        {"url", "/api/tools/docs/assets/" + filename},
        {"updatedAt", CurrentIsoUtc()},
    };
}

nlohmann::json DocsService::UpdateAsset(const std::string& filename, const std::string& binary_data)
{
    const auto safe = Trim(filename);
    if (!IsSafeAssetFilename(safe)) throw std::invalid_argument("附件文件名无效。");
    if (binary_data.empty()) throw std::invalid_argument("附件内容不能为空。");
    if (binary_data.size() > kMaxAssetBytes) throw std::invalid_argument("附件大小不能超过 20 MiB。");

    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    const auto target = root / "assets" / safe;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(target, ec) || ec)
    {
        throw std::runtime_error("要更新的附件不存在。");
    }
    WriteFileAtomic(target, binary_data);
    return {
        {"ok", true},
        {"filename", safe},
        {"url", "/api/tools/docs/assets/" + safe},
        {"updatedAt", CurrentIsoUtc()},
    };
}

std::optional<LoadedAsset> DocsService::ReadAsset(const std::string& filename)
{
    const auto safe = Trim(filename);
    if (!IsSafeAssetFilename(safe)) return std::nullopt;
    std::lock_guard lock(mutex_);
    const auto root = DocsRootUnlocked();
    const auto target = root / "assets" / safe;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(target, ec) || ec)
    {
        return std::nullopt;
    }
    LoadedAsset loaded;
    loaded.filename = safe;
    loaded.content_type = AssetContentType(safe);
    loaded.data = ReadTextFile(target);
    return loaded;
}
} // namespace spacestation::docs
