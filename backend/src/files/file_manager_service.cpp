#include "files/file_manager_service.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace spacestation::files
{
namespace
{
using Json = nlohmann::json;

std::int64_t ModifiedAtMilliseconds(const std::filesystem::path& path)
{
    std::error_code error;
    const auto file_time = std::filesystem::last_write_time(path, error);
    if (error)
    {
        return 0;
    }
    const auto system_time = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        file_time - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::milliseconds>(system_time.time_since_epoch()).count();
}

std::string ItemType(const std::filesystem::file_status& status)
{
    if (std::filesystem::is_symlink(status)) return "symlink";
    if (std::filesystem::is_directory(status)) return "directory";
    if (std::filesystem::is_regular_file(status)) return "file";
    return "other";
}

Json Breadcrumbs(const std::filesystem::path& path)
{
    Json result = Json::array();
    auto current = path.root_path();
    if (!current.empty())
    {
        auto label = current.string();
        result.push_back({{"label", label.empty() ? "/" : label}, {"path", current.string()}});
    }
    for (const auto& component : path.relative_path())
    {
        current /= component;
        result.push_back({{"label", component.string()}, {"path", current.string()}});
    }
    return result;
}

bool IsFileSystemRoot(const std::filesystem::path& path)
{
    return path == path.root_path();
}

bool IsWithin(const std::filesystem::path& candidate, const std::filesystem::path& parent)
{
    auto candidate_part = candidate.begin();
    for (auto parent_part = parent.begin(); parent_part != parent.end(); ++parent_part, ++candidate_part)
    {
        if (candidate_part == candidate.end() || *candidate_part != *parent_part) return false;
    }
    return true;
}

std::runtime_error FileSystemError(const std::string& action,
                                   const std::filesystem::path& path,
                                   const std::error_code& error)
{
    return std::runtime_error(action + "失败：" + path.string() + "（" + error.message() + "）");
}

bool EntryExists(const std::filesystem::path& path, const std::string& action, std::filesystem::file_status* out_status = nullptr)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error && error != std::errc::no_such_file_or_directory)
    {
        throw FileSystemError(action, path, error);
    }
    if (out_status) *out_status = status;
    return status.type() != std::filesystem::file_type::not_found;
}

std::filesystem::path KeepBothPath(const std::filesystem::path& destination, bool directory)
{
    const auto parent = destination.parent_path();
    const auto stem = directory ? destination.filename().string() : destination.stem().string();
    const auto extension = directory ? std::string() : destination.extension().string();
    for (std::size_t index = 1; index < 10000; ++index)
    {
        const auto suffix = index == 1 ? " copy" : " copy " + std::to_string(index);
        const auto candidate = parent / (stem + suffix + extension);
        if (!EntryExists(candidate, "检查目标路径"))
        {
            return candidate;
        }
    }
    throw std::runtime_error("无法为副本生成可用名称。");
}

std::filesystem::path UniqueTempSibling(const std::filesystem::path& target, const std::string& tag)
{
    const auto parent = target.parent_path();
    const auto base = ".space-station-" + tag + "-" + target.filename().string();
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    for (std::size_t attempt = 0; attempt < 1000; ++attempt)
    {
        const auto candidate = parent / (base + "." + std::to_string(now) + "." + std::to_string(attempt));
        if (!EntryExists(candidate, "检查临时路径"))
        {
            return candidate;
        }
    }
    throw std::runtime_error("无法生成临时文件路径。");
}

std::filesystem::path StripTrailingSeparators(const std::filesystem::path& input)
{
    const auto root = input.root_path();
    if (input == root) return input;
    auto text = input.string();
    const auto root_size = root.string().size();
    while (text.size() > root_size && (text.back() == '/' || text.back() == '\\'))
    {
        text.pop_back();
    }
    return std::filesystem::path(text);
}

void ReplaceFileAtomic(const std::filesystem::path& source,
                       const std::filesystem::path& destination,
                       std::error_code& error)
{
#ifdef _WIN32
    if (!MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        return;
    }
    error.clear();
#else
    std::filesystem::rename(source, destination, error);
#endif
}

std::string ToLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool EndsWith(const std::string& text, const std::string& suffix)
{
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string StripArchiveExtension(const std::string& filename)
{
    const auto lower = ToLowerAscii(filename);
    for (const char* suffix : {".tar.gz", ".tar.bz2", ".tar.xz", ".tgz", ".zip", ".tar"})
    {
        const std::string s(suffix);
        if (EndsWith(lower, s) && filename.size() > s.size())
        {
            return filename.substr(0, filename.size() - s.size());
        }
    }
    return filename + "-extracted";
}

bool IsSupportedArchiveName(const std::string& filename)
{
    const auto lower = ToLowerAscii(filename);
    return EndsWith(lower, ".zip") || EndsWith(lower, ".tar") || EndsWith(lower, ".tar.gz") ||
           EndsWith(lower, ".tgz") || EndsWith(lower, ".tar.bz2") || EndsWith(lower, ".tar.xz");
}

#ifndef _WIN32
int RunProcessSync(const std::vector<std::string>& args, const std::string& work_dir = {})
{
    if (args.empty()) throw std::invalid_argument("空命令。");
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);

    if (work_dir.empty())
    {
        pid_t pid = 0;
        const int rc = posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ);
        if (rc != 0) throw std::runtime_error("启动外部命令失败：" + args[0]);
        int status = 0;
        while (waitpid(pid, &status, 0) < 0)
        {
            if (errno != EINTR) throw std::runtime_error("等待命令执行失败：" + args[0]);
        }
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }

    const pid_t pid = fork();
    if (pid < 0) throw std::runtime_error("创建子进程失败。");
    if (pid == 0)
    {
        if (chdir(work_dir.c_str()) != 0) _exit(127);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
    {
        if (errno != EINTR) throw std::runtime_error("等待命令执行失败：" + args[0]);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void SpawnDetached(const std::vector<std::string>& args)
{
    if (args.empty()) return;
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ);
    if (rc != 0) throw std::runtime_error("无法启动系统命令：" + args[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
}
#endif
} // namespace

std::shared_ptr<std::mutex> FileManagerService::UploadLock(const std::string& upload_id) const
{
    std::lock_guard<std::mutex> lock(upload_locks_mutex_);
    if (upload_locks_.size() > 64)
    {
        for (auto it = upload_locks_.begin(); it != upload_locks_.end();)
        {
            if (it->second.expired()) it = upload_locks_.erase(it);
            else ++it;
        }
    }
    auto& weak = upload_locks_[upload_id];
    auto shared = weak.lock();
    if (!shared)
    {
        shared = std::make_shared<std::mutex>();
        weak = shared;
    }
    return shared;
}

void FileManagerService::ReleaseUploadLock(const std::string& upload_id) const
{
    std::lock_guard<std::mutex> lock(upload_locks_mutex_);
    const auto found = upload_locks_.find(upload_id);
    if (found != upload_locks_.end() && found->second.expired())
    {
        upload_locks_.erase(found);
    }
}

std::filesystem::path FileManagerService::HomePath()
{
#ifdef _WIN32
    if (const char* profile = std::getenv("USERPROFILE"); profile && *profile)
    {
        return std::filesystem::path(profile);
    }
#else
    if (const char* home = std::getenv("HOME"); home && *home)
    {
        return std::filesystem::path(home);
    }
#endif
    return std::filesystem::current_path();
}

std::filesystem::path FileManagerService::ResolveExisting(const std::string& path)
{
    const auto requested = path.empty() ? HomePath() : std::filesystem::path(path);
    if (!requested.is_absolute())
    {
        throw std::invalid_argument("文件路径必须是绝对路径。");
    }
    std::error_code error;
    const auto resolved = std::filesystem::canonical(requested, error);
    if (error)
    {
        throw FileSystemError("读取路径", requested, error);
    }
    return resolved;
}

std::filesystem::path FileManagerService::ResolveDirectory(const std::string& path)
{
    const auto resolved = ResolveExisting(path);
    if (!std::filesystem::is_directory(resolved))
    {
        throw std::invalid_argument("目标不是文件夹：" + resolved.string());
    }
    return resolved;
}

std::filesystem::path FileManagerService::ResolveEntry(const std::string& path)
{
    const auto raw = std::filesystem::path(path);
    if (!raw.is_absolute())
    {
        throw std::invalid_argument("文件路径必须是绝对路径。");
    }
    const auto requested = StripTrailingSeparators(raw);
    const auto name = requested.filename().string();
    if (requested == requested.root_path() || name.empty() || name == "." || name == "..")
    {
        return ResolveExisting(requested.string());
    }
    std::error_code error;
    const auto parent = std::filesystem::canonical(requested.parent_path(), error);
    if (error) throw FileSystemError("读取路径", requested, error);
    const auto entry = parent / requested.filename();
    const auto status = std::filesystem::symlink_status(entry, error);
    if (error || status.type() == std::filesystem::file_type::not_found)
    {
        if (!error) error = std::make_error_code(std::errc::no_such_file_or_directory);
        throw FileSystemError("读取路径", requested, error);
    }
    return entry;
}

std::string FileManagerService::ValidateName(const std::string& name)
{
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos ||
        name.find('\\') != std::string::npos || name.find('\0') != std::string::npos)
    {
        throw std::invalid_argument("请输入不包含路径分隔符的有效名称。");
    }
    return name;
}

void FileManagerService::ValidateUploadId(const std::string& upload_id)
{
    if (upload_id.empty() || upload_id.size() > 80 ||
        !std::all_of(upload_id.begin(), upload_id.end(), [](const unsigned char value) {
            return std::isalnum(value) || value == '-' || value == '_';
        }))
    {
        throw std::invalid_argument("上传任务标识无效。");
    }
}

Json FileManagerService::List(const std::string& path) const
{
    const auto directory = ResolveDirectory(path);
    const auto home = ResolveDirectory(HomePath().string());
    const auto parent = IsFileSystemRoot(directory) ? directory : directory.parent_path();
    std::error_code space_error;
    const auto space = std::filesystem::space(directory, space_error);
    Json items = Json::array();
    std::error_code iterator_error;
    for (std::filesystem::directory_iterator iterator(
             directory, std::filesystem::directory_options::skip_permission_denied, iterator_error), end;
         iterator != end; iterator.increment(iterator_error))
    {
        if (iterator_error)
        {
            iterator_error.clear();
            continue;
        }
        const auto& entry = *iterator;
        std::error_code status_error;
        const auto status = entry.symlink_status(status_error);
        if (status_error) continue;
        const auto type = ItemType(status);
        std::uintmax_t size = 0;
        if (type == "file")
        {
            std::error_code size_error;
            size = entry.file_size(size_error);
            if (size_error) size = 0;
        }
        const auto name = entry.path().filename().string();
        items.push_back({
            {"name", name},
            {"path", entry.path().string()},
            {"type", type},
            {"size", size},
            {"modifiedAt", ModifiedAtMilliseconds(entry.path())},
            {"hidden", !name.empty() && name.front() == '.'},
        });
    }
    if (iterator_error)
    {
        throw FileSystemError("读取文件夹", directory, iterator_error);
    }
    std::sort(items.begin(), items.end(), [](const Json& left, const Json& right) {
        const bool left_directory = left.value("type", "") == "directory";
        const bool right_directory = right.value("type", "") == "directory";
        if (left_directory != right_directory) return left_directory;
        auto left_name = left.value("name", "");
        auto right_name = right.value("name", "");
        std::transform(left_name.begin(), left_name.end(), left_name.begin(), [](const unsigned char value) {
            return static_cast<char>(std::tolower(value));
        });
        std::transform(right_name.begin(), right_name.end(), right_name.begin(), [](const unsigned char value) {
            return static_cast<char>(std::tolower(value));
        });
        return left_name < right_name;
    });
    return {
        {"ok", true},
        {"path", directory.string()},
        {"parentPath", parent.string()},
        {"homePath", home.string()},
        {"rootPath", directory.root_path().string()},
        {"availableBytes", space_error ? 0 : space.available},
        {"trashSupported", TrashSupported()},
        {"breadcrumbs", Breadcrumbs(directory)},
        {"volumes", Volumes()},
        {"items", std::move(items)},
    };
}

Json FileManagerService::Volumes() const
{
    Json volumes = Json::array();
#ifdef __APPLE__
    const std::filesystem::path root_dir("/Volumes");
    std::error_code err;
    for (std::filesystem::directory_iterator it(root_dir, std::filesystem::directory_options::skip_permission_denied, err), end;
         it != end; it.increment(err))
    {
        if (err)
        {
            err.clear();
            continue;
        }
        const auto& entry = *it;
        const auto name = entry.path().filename().string();
        if (name.empty() || name.front() == '.') continue;
        std::error_code canon_err;
        const auto canonical = std::filesystem::canonical(entry.path(), canon_err);
        if (canon_err || !std::filesystem::is_directory(canonical, canon_err)) continue;
        if (canonical == std::filesystem::path("/")) continue;
        std::error_code sp_err;
        const auto sp = std::filesystem::space(canonical, sp_err);
        volumes.push_back({
            {"label", name},
            {"path", canonical.string()},
            {"availableBytes", sp_err ? 0 : sp.available},
            {"totalBytes", sp_err ? 0 : sp.capacity},
        });
    }
#elif defined(_WIN32)
    wchar_t buffer[512] = {};
    const DWORD len = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(buffer) - 1), buffer);
    for (const wchar_t* p = buffer; p < buffer + len && *p; p += wcslen(p) + 1)
    {
        const std::filesystem::path drive(p);
        std::error_code sp_err;
        const auto sp = std::filesystem::space(drive, sp_err);
        auto label = drive.string();
        if (!label.empty() && label.back() == '\\') label.pop_back();
        volumes.push_back({
            {"label", label},
            {"path", drive.string()},
            {"availableBytes", sp_err ? 0 : sp.available},
            {"totalBytes", sp_err ? 0 : sp.capacity},
        });
    }
#else
    std::vector<std::filesystem::path> roots = {"/mnt", "/media"};
    if (const char* user = std::getenv("USER"); user && *user)
    {
        roots.emplace_back(std::filesystem::path("/media") / user);
        roots.emplace_back(std::filesystem::path("/run/media") / user);
    }
    std::vector<std::string> seen;
    for (const auto& base : roots)
    {
        std::error_code err;
        if (!std::filesystem::is_directory(base, err)) continue;
        for (std::filesystem::directory_iterator it(base, std::filesystem::directory_options::skip_permission_denied, err), end;
             it != end; it.increment(err))
        {
            if (err)
            {
                err.clear();
                continue;
            }
            const auto& entry = *it;
            const auto name = entry.path().filename().string();
            if (name.empty() || name.front() == '.') continue;
            std::error_code canon_err;
            const auto canonical = std::filesystem::canonical(entry.path(), canon_err);
            if (canon_err || !std::filesystem::is_directory(canonical, canon_err)) continue;
            const auto path_str = canonical.string();
            if (std::find(seen.begin(), seen.end(), path_str) != seen.end()) continue;
            seen.push_back(path_str);
            std::error_code sp_err;
            const auto sp = std::filesystem::space(canonical, sp_err);
            volumes.push_back({
                {"label", name},
                {"path", path_str},
                {"availableBytes", sp_err ? 0 : sp.available},
                {"totalBytes", sp_err ? 0 : sp.capacity},
            });
        }
    }
#endif
    std::sort(volumes.begin(), volumes.end(), [](const Json& left, const Json& right) {
        return ToLowerAscii(left.value("label", "")) < ToLowerAscii(right.value("label", ""));
    });
    return volumes;
}

void FileManagerService::CreateDirectory(const std::string& parent, const std::string& name) const
{
    const auto destination = ResolveDirectory(parent) / ValidateName(name);
    std::error_code error;
    if (!std::filesystem::create_directory(destination, error))
    {
        if (!error) throw std::runtime_error("同名文件或文件夹已存在。");
        throw FileSystemError("新建文件夹", destination, error);
    }
}

void FileManagerService::CreateFile(const std::string& parent, const std::string& name) const
{
    const auto destination = ResolveDirectory(parent) / ValidateName(name);
    if (EntryExists(destination, "检查目标文件"))
    {
        throw std::runtime_error("同名文件或文件夹已存在。");
    }
    std::ofstream output(destination, std::ios::binary | std::ios::trunc);
    if (!output)
    {
        throw std::runtime_error("新建文件失败：" + destination.string());
    }
}

void FileManagerService::Rename(const std::string& path, const std::string& name) const
{
    const auto source = ResolveEntry(path);
    if (IsFileSystemRoot(source)) throw std::invalid_argument("不能重命名文件系统根目录。");
    const auto destination = source.parent_path() / ValidateName(name);
    if (source == destination) return;
    std::filesystem::file_status destination_status{};
    if (EntryExists(destination, "检查目标路径", &destination_status))
    {
        std::error_code source_status_error;
        const auto source_status = std::filesystem::symlink_status(source, source_status_error);
        std::error_code eq_error;
        const bool same_entry = !source_status_error && !std::filesystem::is_symlink(source_status) &&
                                !std::filesystem::is_symlink(destination_status) &&
                                std::filesystem::equivalent(source, destination, eq_error) && !eq_error;
        if (!same_entry)
        {
            throw std::runtime_error("同名文件或文件夹已存在。");
        }
    }
    std::error_code error;
    std::filesystem::rename(source, destination, error);
    if (error) throw FileSystemError("重命名", source, error);
}

std::uintmax_t FileManagerService::Remove(const std::string& path) const
{
    const auto target = ResolveEntry(path);
    if (IsFileSystemRoot(target)) throw std::invalid_argument("不能删除文件系统根目录。");
    std::error_code error;
    const auto removed = std::filesystem::remove_all(target, error);
    if (error) throw FileSystemError("删除", target, error);
    return removed;
}

Json FileManagerService::Transfer(const std::vector<std::string>& sources,
                                  const std::string& destination,
                                  const bool move,
                                  const std::string& conflict_policy) const
{
    if (sources.empty()) throw std::invalid_argument("请选择要传送的文件或文件夹。");
    if (conflict_policy != "error" && conflict_policy != "replace" &&
        conflict_policy != "keepBoth" && conflict_policy != "skip")
    {
        throw std::invalid_argument("文件冲突处理方式无效。");
    }
    const auto target_directory = ResolveDirectory(destination);
    Json results = Json::array();
    std::size_t completed = 0;
    std::size_t skipped = 0;
    for (const auto& source_text : sources)
    {
        const auto source = ResolveEntry(source_text);
        if (IsFileSystemRoot(source)) throw std::invalid_argument("不能复制或移动文件系统根目录。");
        const auto status = std::filesystem::symlink_status(source);
        const bool directory = std::filesystem::is_directory(status);
        if (directory && IsWithin(target_directory, source))
        {
            throw std::invalid_argument("不能将文件夹复制或移动到它自身内部。");
        }
        auto target = target_directory / source.filename();
        const bool same_location = source == target;
        if (same_location && !move && conflict_policy == "keepBoth")
        {
            target = KeepBothPath(target, directory);
        }
        else if (same_location)
        {
            throw std::invalid_argument("来源和目标位置相同。");
        }

        std::filesystem::file_status target_status{};
        const bool target_exists = EntryExists(target, "检查目标路径", &target_status);
        std::filesystem::path backup_target;
        if (target_exists)
        {
            if (conflict_policy == "error")
            {
                throw std::runtime_error("目标位置已存在同名项目：" + target.filename().string());
            }
            if (conflict_policy == "skip")
            {
                ++skipped;
                results.push_back({{"source", source.string()}, {"target", target.string()}, {"status", "skipped"}});
                continue;
            }
            if (conflict_policy == "keepBoth")
            {
                target = KeepBothPath(target, directory);
            }
            else
            {
                backup_target = UniqueTempSibling(target, "replace");
                std::error_code backup_error;
                std::filesystem::rename(target, backup_target, backup_error);
                if (backup_error) throw FileSystemError("替换同名项目", target, backup_error);
            }
        }

        std::error_code error;
        auto restore_backup = [&]() {
            if (!backup_target.empty())
            {
                std::error_code cleanup_error;
                std::filesystem::remove_all(target, cleanup_error);
                std::error_code restore_error;
                std::filesystem::rename(backup_target, target, restore_error);
            }
        };
        if (move)
        {
            std::filesystem::rename(source, target, error);
            if (error == std::errc::cross_device_link)
            {
                error.clear();
                std::filesystem::copy(source, target,
                                      std::filesystem::copy_options::recursive |
                                          std::filesystem::copy_options::copy_symlinks,
                                      error);
                if (!error) std::filesystem::remove_all(source, error);
            }
            if (error)
            {
                restore_backup();
                throw FileSystemError("移动", source, error);
            }
        }
        else
        {
            std::filesystem::copy(source, target,
                                  std::filesystem::copy_options::recursive |
                                      std::filesystem::copy_options::copy_symlinks,
                                  error);
            if (error)
            {
                restore_backup();
                throw FileSystemError("复制", source, error);
            }
        }
        if (!backup_target.empty())
        {
            std::error_code remove_backup_error;
            std::filesystem::remove_all(backup_target, remove_backup_error);
        }
        ++completed;
        results.push_back({{"source", source.string()}, {"target", target.string()}, {"status", "completed"}});
    }
    return {{"ok", true}, {"completed", completed}, {"skipped", skipped}, {"items", std::move(results)}};
}

bool FileManagerService::TrashSupported() const
{
#ifdef __APPLE__
    return true;
#else
    return false;
#endif
}

Json FileManagerService::MoveToTrash(const std::vector<std::string>& sources) const
{
    if (!TrashSupported()) throw std::runtime_error("当前系统暂不支持移到废纸篓。");
    if (sources.empty()) throw std::invalid_argument("请选择要移到废纸篓的项目。");
    const auto trash_raw = HomePath() / ".Trash";
    std::error_code error;
    std::filesystem::create_directories(trash_raw, error);
    if (error) throw FileSystemError("打开废纸篓", trash_raw, error);
    const auto trash = std::filesystem::canonical(trash_raw, error);
    if (error) throw FileSystemError("打开废纸篓", trash_raw, error);
    std::size_t completed = 0;
    for (const auto& source_text : sources)
    {
        const auto source = ResolveEntry(source_text);
        if (IsFileSystemRoot(source)) throw std::invalid_argument("不能将文件系统根目录移到废纸篓。");
        const auto status = std::filesystem::symlink_status(source);
        if (std::filesystem::is_directory(status) && IsWithin(trash, source))
        {
            throw std::invalid_argument("不能将废纸篓或其父文件夹移到废纸篓。");
        }
        auto target = trash / source.filename();
        if (EntryExists(target, "检查废纸篓目标"))
        {
            target = KeepBothPath(target, std::filesystem::is_directory(status));
        }
        error.clear();
        std::filesystem::rename(source, target, error);
        if (error == std::errc::cross_device_link)
        {
            error.clear();
            std::filesystem::copy(source, target,
                                  std::filesystem::copy_options::recursive |
                                      std::filesystem::copy_options::copy_symlinks,
                                  error);
            if (!error) std::filesystem::remove_all(source, error);
        }
        if (error) throw FileSystemError("移到废纸篓", source, error);
        ++completed;
    }
    return {{"ok", true}, {"completed", completed}};
}

Json FileManagerService::WriteUploadChunk(const std::string& upload_id,
                                          const std::string& directory,
                                          const std::string& file_name,
                                          const std::uint64_t offset,
                                          const std::uint64_t total_size,
                                          const std::string_view content) const
{
    ValidateUploadId(upload_id);
    const auto upload_lock = UploadLock(upload_id);
    std::lock_guard<std::mutex> guard(*upload_lock);
    const auto parent = ResolveDirectory(directory);
    const auto destination = parent / ValidateName(file_name);
    const auto temporary = parent / (".space-station-upload-" + upload_id + ".part");
    if (offset > total_size || content.size() > total_size - offset)
    {
        throw std::invalid_argument("上传分块范围无效。");
    }
    if (offset == 0)
    {
        std::filesystem::file_status destination_status{};
        if (EntryExists(destination, "检查目标文件", &destination_status) &&
            std::filesystem::is_directory(destination_status))
        {
            throw std::runtime_error("同名文件夹已存在。");
        }
        std::ofstream reset(temporary, std::ios::binary | std::ios::trunc);
        if (!reset) throw std::runtime_error("无法创建上传临时文件。");
    }
    std::error_code size_error;
    const auto current_size = std::filesystem::file_size(temporary, size_error);
    if (size_error || current_size != offset)
    {
        throw std::runtime_error("上传分块偏移不连续，请重新上传。");
    }
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::app);
        if (!output) throw std::runtime_error("无法写入上传临时文件。");
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!output) throw std::runtime_error("写入上传文件失败。");
    }
    const auto uploaded = offset + content.size();
    if (uploaded == total_size)
    {
        std::filesystem::file_status destination_status{};
        if (EntryExists(destination, "检查目标文件", &destination_status) &&
            std::filesystem::is_directory(destination_status))
        {
            std::error_code cleanup_error;
            std::filesystem::remove(temporary, cleanup_error);
            throw std::runtime_error("同名文件夹已存在。");
        }
        std::error_code error;
        ReplaceFileAtomic(temporary, destination, error);
        if (error)
        {
            std::error_code cleanup_error;
            std::filesystem::remove(temporary, cleanup_error);
            throw FileSystemError("完成上传", destination, error);
        }
    }
    return {{"ok", true}, {"uploadedBytes", uploaded}, {"totalBytes", total_size}, {"complete", uploaded == total_size}};
}

std::filesystem::path FileManagerService::DownloadPath(const std::string& path) const
{
    const auto resolved = ResolveEntry(path);
    if (!std::filesystem::is_regular_file(resolved))
    {
        throw std::invalid_argument("只能下载普通文件。");
    }
    return resolved;
}

Json FileManagerService::ReadTextContent(const std::string& path, const std::size_t max_bytes) const
{
    const auto resolved = ResolveEntry(path);
    if (!std::filesystem::is_regular_file(resolved))
    {
        throw std::invalid_argument("只能预览普通文件。");
    }
    std::error_code size_err;
    const auto file_size = std::filesystem::file_size(resolved, size_err);
    if (size_err) throw FileSystemError("读取文件", resolved, size_err);

    const std::size_t read_limit = std::min<std::size_t>(static_cast<std::size_t>(file_size), max_bytes);
    std::ifstream input(resolved, std::ios::binary);
    if (!input) throw std::runtime_error("无法打开文件：" + resolved.string());

    std::string buffer(read_limit, '\0');
    if (read_limit > 0)
    {
        input.read(buffer.data(), static_cast<std::streamsize>(read_limit));
        buffer.resize(static_cast<std::size_t>(input.gcount()));
    }

    const std::size_t sample_len = std::min<std::size_t>(buffer.size(), 8192);
    std::size_t control_chars = 0;
    bool binary = false;
    for (std::size_t i = 0; i < sample_len; ++i)
    {
        const auto byte = static_cast<unsigned char>(buffer[i]);
        if (byte == 0)
        {
            binary = true;
            break;
        }
        if (byte < 7 || (byte > 13 && byte < 32) || byte == 127) ++control_chars;
    }
    if (!binary && sample_len > 0 && static_cast<double>(control_chars) / static_cast<double>(sample_len) > 0.1)
    {
        binary = true;
    }

    return {
        {"ok", true},
        {"path", resolved.string()},
        {"name", resolved.filename().string()},
        {"size", file_size},
        {"modifiedAt", ModifiedAtMilliseconds(resolved)},
        {"binary", binary},
        {"truncated", file_size > max_bytes},
        {"content", binary ? std::string() : buffer},
    };
}

Json FileManagerService::WriteTextContent(const std::string& path, const std::string_view content) const
{
    const auto resolved = ResolveEntry(path);
    if (!std::filesystem::is_regular_file(resolved))
    {
        throw std::invalid_argument("只能编辑普通文件。");
    }
    const auto temporary = UniqueTempSibling(resolved, "edit");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("无法创建临时文件。");
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!output)
        {
            std::error_code cleanup_err;
            std::filesystem::remove(temporary, cleanup_err);
            throw std::runtime_error("保存文件失败。");
        }
    }
    std::error_code replace_err;
    ReplaceFileAtomic(temporary, resolved, replace_err);
    if (replace_err)
    {
        std::error_code cleanup_err;
        std::filesystem::remove(temporary, cleanup_err);
        throw FileSystemError("保存文件", resolved, replace_err);
    }
    std::error_code size_err;
    const auto file_size = std::filesystem::file_size(resolved, size_err);
    return {
        {"ok", true},
        {"size", size_err ? content.size() : file_size},
        {"modifiedAt", ModifiedAtMilliseconds(resolved)},
    };
}

void FileManagerService::RevealInSystem(const std::string& path) const
{
    const auto resolved = ResolveEntry(path);
#ifdef __APPLE__
    SpawnDetached({"/usr/bin/open", "-R", resolved.string()});
#elif defined(_WIN32)
    const std::wstring arg = L"/select,\"" + resolved.wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
#else
    const auto folder = std::filesystem::is_directory(resolved) ? resolved : resolved.parent_path();
    SpawnDetached({"xdg-open", folder.string()});
#endif
}

void FileManagerService::OpenWithSystem(const std::string& path) const
{
    const auto resolved = ResolveEntry(path);
#ifdef __APPLE__
    SpawnDetached({"/usr/bin/open", resolved.string()});
#elif defined(_WIN32)
    ShellExecuteW(nullptr, L"open", resolved.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    SpawnDetached({"xdg-open", resolved.string()});
#endif
}

Json FileManagerService::Compress(const std::vector<std::string>& sources, const std::string& archive_name) const
{
    if (sources.empty()) throw std::invalid_argument("请选择要压缩的文件或文件夹。");
    std::vector<std::filesystem::path> resolved_sources;
    resolved_sources.reserve(sources.size());
    std::filesystem::path parent;
    for (const auto& src_text : sources)
    {
        const auto resolved = ResolveEntry(src_text);
        if (IsFileSystemRoot(resolved)) throw std::invalid_argument("不能压缩文件系统根目录。");
        if (parent.empty()) parent = resolved.parent_path();
        else if (resolved.parent_path() != parent) throw std::invalid_argument("压缩项目必须位于同一目录。");
        resolved_sources.push_back(resolved);
    }

    std::string final_name = archive_name;
    if (final_name.empty())
    {
        final_name = resolved_sources.size() == 1
                         ? (resolved_sources.front().filename().string() + ".zip")
                         : "archive.zip";
    }
    ValidateName(final_name);
    const auto lower_name = ToLowerAscii(final_name);
    if (!EndsWith(lower_name, ".zip") && !EndsWith(lower_name, ".tar.gz") && !EndsWith(lower_name, ".tgz"))
    {
        final_name += ".zip";
    }
    auto destination = parent / final_name;
    if (EntryExists(destination, "检查压缩包路径"))
    {
        destination = KeepBothPath(destination, false);
    }

#ifdef _WIN32
    throw std::runtime_error("当前系统暂不支持压缩操作。");
#else
    const bool is_zip = EndsWith(ToLowerAscii(destination.filename().string()), ".zip");
    int exit_code = -1;
#ifdef __APPLE__
    std::vector<std::string> cmd = {"/usr/bin/tar", "-a", "-c", "-f", destination.string(), "-C", parent.string(), "--"};
    for (const auto& item : resolved_sources) cmd.push_back(item.filename().string());
    exit_code = RunProcessSync(cmd);
#else
    if (is_zip)
    {
        std::vector<std::string> cmd = {"zip", "-r", "-q", destination.string(), "--"};
        for (const auto& item : resolved_sources) cmd.push_back(item.filename().string());
        exit_code = RunProcessSync(cmd, parent.string());
    }
    else
    {
        std::vector<std::string> cmd = {"tar", "-c", "-z", "-f", destination.string(), "-C", parent.string(), "--"};
        for (const auto& item : resolved_sources) cmd.push_back(item.filename().string());
        exit_code = RunProcessSync(cmd);
    }
#endif
    (void)is_zip;
    if (exit_code != 0)
    {
        std::error_code cleanup_err;
        std::filesystem::remove(destination, cleanup_err);
        throw std::runtime_error("压缩失败，请确认目标目录可写。");
    }
#endif
    return {
        {"ok", true},
        {"path", destination.string()},
        {"name", destination.filename().string()},
    };
}

Json FileManagerService::Extract(const std::string& archive_path, const bool to_subfolder) const
{
    const auto resolved = ResolveEntry(archive_path);
    if (!std::filesystem::is_regular_file(resolved))
    {
        throw std::invalid_argument("只能解压压缩包文件。");
    }
    const auto filename = resolved.filename().string();
    if (!IsSupportedArchiveName(filename))
    {
        throw std::invalid_argument("暂仅支持解压 .zip、.tar、.tar.gz、.tgz、.tar.bz2、.tar.xz 格式。");
    }
    auto target_dir = resolved.parent_path();
    bool created_dir = false;
    if (to_subfolder)
    {
        target_dir = resolved.parent_path() / ValidateName(StripArchiveExtension(filename));
        if (EntryExists(target_dir, "检查解压目录"))
        {
            target_dir = KeepBothPath(target_dir, true);
        }
        std::error_code mkdir_err;
        if (!std::filesystem::create_directory(target_dir, mkdir_err))
        {
            throw FileSystemError("创建解压目录", target_dir, mkdir_err);
        }
        created_dir = true;
    }

#ifdef _WIN32
    throw std::runtime_error("当前系统暂不支持解压操作。");
#else
    int exit_code = -1;
#ifdef __APPLE__
    exit_code = RunProcessSync({"/usr/bin/tar", "-x", "-f", resolved.string(), "-C", target_dir.string()});
#else
    const bool is_zip = EndsWith(ToLowerAscii(filename), ".zip");
    if (is_zip)
    {
        exit_code = RunProcessSync({"unzip", "-q", "-o", resolved.string(), "-d", target_dir.string()});
    }
    else
    {
        exit_code = RunProcessSync({"tar", "-x", "-f", resolved.string(), "-C", target_dir.string()});
    }
#endif
    if (exit_code != 0)
    {
        if (created_dir)
        {
            std::error_code cleanup_err;
            std::filesystem::remove_all(target_dir, cleanup_err);
        }
        throw std::runtime_error("解压失败，文件可能已损坏或受密码保护。");
    }
#endif
    return {
        {"ok", true},
        {"targetDir", target_dir.string()},
        {"name", target_dir.filename().string()},
    };
}
} // namespace spacestation::files
