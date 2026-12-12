#include "transfer/transfer_manager.hpp"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace spacestation::transfer
{
namespace
{
std::string DisplayPath(const std::filesystem::path& path)
{
    if (path.empty())
    {
        return {};
    }
    const auto executable_root = ConfigStore::DefaultDataPath().parent_path().lexically_normal();
    const auto normalized = path.lexically_normal();
    auto root = executable_root.begin();
    auto current = normalized.begin();
    while (root != executable_root.end() && current != normalized.end() && *root == *current)
    {
        ++root;
        ++current;
    }
    if (root == executable_root.end())
    {
        std::error_code error;
        const auto relative = std::filesystem::relative(normalized, executable_root, error);
        if (!error && !relative.empty())
        {
            return relative.generic_string();
        }
    }
    return normalized.string();
}

nlohmann::json DisplayServerConfig(const ServerConfig& config)
{
    auto result = ToJson(config);
    result["certificatePath"] = DisplayPath(config.certificate_path);
    result["privateKeyPath"] = DisplayPath(config.private_key_path);
    result["clientCaPath"] = DisplayPath(config.client_ca_path);
    result["destinationRoot"] = DisplayPath(config.destination_root);
    auto roots = nlohmann::json::array();
    for (const auto& root : config.basis_roots)
    {
        roots.push_back(DisplayPath(root));
    }
    result["basisRoots"] = roots;
    return result;
}

std::int64_t NowMilliseconds()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string JobId()
{
    static std::atomic<std::uint64_t> sequence{0};
    return std::to_string(NowMilliseconds()) + "-" + std::to_string(++sequence);
}

nlohmann::json ProgressJson(const FileProgress& progress)
{
    return {{"fileId", progress.file_id},
            {"path", progress.path},
            {"stage", progress.stage},
            {"fileSize", progress.file_size},
            {"matchedBytes", progress.matched_bytes},
            {"uploadedBytes", progress.uploaded_bytes},
            {"wireBytes", progress.wire_bytes},
            {"compressedChunks", progress.compressed_chunks},
            {"bytesPerSec", progress.bytes_per_sec},
            {"durationMs", progress.duration_ms},
            {"compressionMode", progress.compression_mode},
            {"error", progress.error}};
}
} // namespace

TransferManager::TransferManager(ConfigStore& config_store) : config_store_(config_store)
{
    const auto saved = config_store_.LoadTransferConfig();
    if (!saved.empty())
    {
        server_config_ = ServerConfigFromJson(saved, ConfigStore::DefaultDataPath().parent_path());
    }
    else
    {
        const auto app = config_store_.Load();
        server_config_.certificate_path = app.certificate_path;
        server_config_.private_key_path = app.private_key_path;
        server_config_.client_ca_path = app.trusted_root_certificate_path;
        server_config_.destination_root = std::filesystem::path(app.data_path) / "transfer" / "incoming";
        server_config_.basis_roots = {std::filesystem::path(app.data_path) / "shared"};
    }
}

TransferManager::~TransferManager()
{
    if (server_)
    {
        server_->Stop();
    }
    for (auto& [id, job] : jobs_)
    {
        if (job->cancel_token)
        {
            job->cancel_token->Cancel();
        }
    }
    for (auto& [id, job] : jobs_)
    {
        if (job->thread.joinable())
        {
            job->thread.join();
        }
    }
}

nlohmann::json TransferManager::JobJson(const Job& job)
{
    auto files = nlohmann::json::array();
    for (const auto& file : job.files)
    {
        files.push_back(ProgressJson(file));
    }
    const auto end_time = job.finished_at > 0 ? job.finished_at : (job.started_at > 0 ? NowMilliseconds() : 0);
    const auto duration_ms = (job.started_at > 0 && end_time >= job.started_at) ? (end_time - job.started_at) : 0;
    return {{"id", job.id},
            {"status", job.status},
            {"targetHost", job.target_host},
            {"targetPort", job.target_port},
            {"tlsEnabled", job.tls_enabled},
            {"compressionMode", job.compression_mode},
            {"chunkSize", job.chunk_size},
            {"requestFiles", job.request_files},
            {"createdAt", job.created_at},
            {"startedAt", job.started_at},
            {"finishedAt", job.finished_at},
            {"durationMs", duration_ms},
            {"error", job.error},
            {"files", files}};
}

nlohmann::json TransferManager::State() const
{
    const auto app = config_store_.Load();
    std::lock_guard lock(mutex_);
    auto jobs = nlohmann::json::array();
    for (const auto& [id, job] : jobs_)
    {
        jobs.push_back(JobJson(*job));
    }
    std::sort(jobs.begin(), jobs.end(), [](const auto& left, const auto& right) {
        return left.value("id", "") > right.value("id", "");
    });
    return {{"server", DisplayServerConfig(server_config_)},
            {"serverRunning", server_ && server_->Running()},
            {"defaultTls",
             {{"certificatePath", DisplayPath(app.certificate_path)},
              {"privateKeyPath", DisplayPath(app.private_key_path)},
              {"trustedRootCertificatePath", DisplayPath(app.trusted_root_certificate_path)}}},
            {"jobs", jobs}};
}

void TransferManager::SaveStateUnlocked()
{
    config_store_.SaveTransferConfig(DisplayServerConfig(server_config_));
}

nlohmann::json TransferManager::UpdateServerConfig(const nlohmann::json& json)
{
    std::lock_guard lock(mutex_);
    if (server_ && server_->Running())
    {
        throw std::runtime_error("请先停止传输服务端再修改配置");
    }
    server_config_ = ServerConfigFromJson(json, ConfigStore::DefaultDataPath().parent_path());
    SaveStateUnlocked();
    return DisplayServerConfig(server_config_);
}

nlohmann::json TransferManager::StartServer()
{
    std::lock_guard lock(mutex_);
    if (server_ && server_->Running())
    {
        return {{"ok", true}, {"running", true}};
    }
    server_ = std::make_unique<Server>(server_config_);
    server_->Start();
    return {{"ok", true}, {"running", true}};
}

nlohmann::json TransferManager::StopServer()
{
    std::unique_ptr<Server> server;
    {
        std::lock_guard lock(mutex_);
        server = std::move(server_);
    }
    if (server)
    {
        server->Stop();
    }
    return {{"ok", true}, {"running", false}};
}

void TransferManager::ReapCompletedJobs()
{
    constexpr std::size_t kMaxRetainedFinishedJobs = 64;
    std::vector<std::thread> to_join;
    {
        std::lock_guard lock(mutex_);
        std::vector<std::string> finished_ids;
        for (auto& [id, job] : jobs_)
        {
            if (job->finished)
            {
                if (job->thread.joinable())
                {
                    to_join.push_back(std::move(job->thread));
                }
                finished_ids.push_back(id);
            }
        }
        if (finished_ids.size() > kMaxRetainedFinishedJobs)
        {
            std::sort(finished_ids.begin(), finished_ids.end());
            const auto excess = finished_ids.size() - kMaxRetainedFinishedJobs;
            for (std::size_t index = 0; index < excess; ++index)
            {
                jobs_.erase(finished_ids[index]);
            }
        }
    }
    for (auto& thread : to_join)
    {
        if (thread.joinable())
        {
            thread.join();
        }
    }
}

nlohmann::json TransferManager::StartClientJob(const nlohmann::json& json)
{
    ReapCompletedJobs();
    auto config = ClientConfigFromJson(json, ConfigStore::DefaultDataPath().parent_path());
    auto job = std::make_unique<Job>();
    job->id = JobId();
    job->target_host = config.host;
    job->target_port = config.port;
    job->tls_enabled = config.tls_enabled;
    job->compression_mode = config.compression_mode;
    job->chunk_size = config.chunk_size;
    job->created_at = NowMilliseconds();
    for (const auto& file : config.files)
    {
        job->request_files.push_back(file.string());
    }
    const auto id = job->id;
    auto* job_ptr = job.get();
    auto cancel_token = job->cancel_token;
    {
        std::lock_guard lock(mutex_);
        jobs_[id] = std::move(job);
    }
    try
    {
        job_ptr->thread = std::thread([this, job_ptr, cancel_token, config = std::move(config)]() mutable {
            {
                std::lock_guard lock(mutex_);
                job_ptr->status = "running";
                job_ptr->started_at = NowMilliseconds();
            }
            try
            {
                Client client(std::move(config));
                const auto results = client.Send(
                    [this, job_ptr](const FileProgress& progress) {
                        std::lock_guard lock(mutex_);
                        const auto found = std::find_if(job_ptr->files.begin(), job_ptr->files.end(), [&](const auto& item) {
                            return item.file_id == progress.file_id;
                        });
                        if (found == job_ptr->files.end())
                        {
                            job_ptr->files.push_back(progress);
                        }
                        else
                        {
                            *found = progress;
                        }
                    },
                    cancel_token);
                std::lock_guard lock(mutex_);
                job_ptr->files = results;
                job_ptr->finished_at = NowMilliseconds();
                if (cancel_token && cancel_token->IsCancelled())
                {
                    job_ptr->status = "cancelled";
                    job_ptr->error = "传输任务已取消";
                }
                else
                {
                    const auto failed = std::find_if(results.begin(), results.end(), [](const auto& item) {
                        return !item.error.empty();
                    });
                    job_ptr->status = failed == results.end() ? "completed" : "failed";
                    if (failed != results.end())
                    {
                        job_ptr->error = failed->error;
                    }
                }
                job_ptr->finished = true;
            }
            catch (const std::exception& error)
            {
                std::lock_guard lock(mutex_);
                job_ptr->finished_at = NowMilliseconds();
                job_ptr->status = (cancel_token && cancel_token->IsCancelled()) ? "cancelled" : "failed";
                job_ptr->error = error.what();
                job_ptr->finished = true;
            }
        });
    }
    catch (const std::exception& error)
    {
        std::lock_guard lock(mutex_);
        job_ptr->finished_at = NowMilliseconds();
        job_ptr->status = "failed";
        job_ptr->error = error.what();
        job_ptr->finished = true;
        throw;
    }
    return {{"ok", true}, {"jobId", id}};
}

nlohmann::json TransferManager::TestClientConnection(const nlohmann::json& json) const
{
    auto config = ClientConfigFromJson(json, ConfigStore::DefaultDataPath().parent_path());
    return Client::TestConnection(config);
}

nlohmann::json TransferManager::CancelClientJob(const std::string& id)
{
    std::shared_ptr<CancelToken> token;
    {
        std::lock_guard lock(mutex_);
        const auto found = jobs_.find(id);
        if (found == jobs_.end())
        {
            throw std::runtime_error("未找到指定的传输任务");
        }
        if (found->second->finished)
        {
            return {{"ok", true}, {"status", found->second->status}};
        }
        token = found->second->cancel_token;
    }
    if (token)
    {
        token->Cancel();
    }
    return {{"ok", true}, {"cancelling", true}};
}

nlohmann::json TransferManager::DeleteClientJob(const std::string& id)
{
    std::thread to_join;
    {
        std::lock_guard lock(mutex_);
        const auto found = jobs_.find(id);
        if (found == jobs_.end())
        {
            return {{"ok", true}};
        }
        if (!found->second->finished)
        {
            throw std::runtime_error("运行中的任务请先取消再删除");
        }
        if (found->second->thread.joinable())
        {
            to_join = std::move(found->second->thread);
        }
        jobs_.erase(found);
    }
    if (to_join.joinable())
    {
        to_join.join();
    }
    return {{"ok", true}};
}

nlohmann::json TransferManager::ClearFinishedJobs()
{
    std::vector<std::thread> to_join;
    std::size_t removed = 0;
    {
        std::lock_guard lock(mutex_);
        for (auto it = jobs_.begin(); it != jobs_.end();)
        {
            if (it->second->finished)
            {
                if (it->second->thread.joinable())
                {
                    to_join.push_back(std::move(it->second->thread));
                }
                it = jobs_.erase(it);
                ++removed;
            }
            else
            {
                ++it;
            }
        }
    }
    for (auto& thread : to_join)
    {
        if (thread.joinable())
        {
            thread.join();
        }
    }
    return {{"ok", true}, {"removed", removed}};
}
} // namespace spacestation::transfer
