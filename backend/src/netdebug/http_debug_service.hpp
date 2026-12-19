#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct sqlite3;

namespace spacestation::netdebug
{
struct UploadedFilePart
{
    std::string field_name;
    std::string filename;
    std::string content_type;
    std::string data;
};

class HttpDebugService
{
  public:
    explicit HttpDebugService(std::filesystem::path db_path);
    ~HttpDebugService();

    HttpDebugService(const HttpDebugService&) = delete;
    HttpDebugService& operator=(const HttpDebugService&) = delete;

    // Async bounded worker pool for non-blocking HTTP execution on Drogon handlers.
    bool RunAsync(std::function<void()> work);

    // Execute an HTTP/HTTPS request via libcurl and optionally save to history.
    nlohmann::json ExecuteRequest(const nlohmann::json& request_payload,
                                  const std::vector<UploadedFilePart>& files = {});

    // Cancel an in-flight request by its requestId.
    bool CancelRequest(const std::string& request_id);

    // Workspace CRUD
    nlohmann::json GetWorkspace();

    nlohmann::json SaveCollection(const nlohmann::json& payload);
    bool DeleteCollection(const std::string& id);

    nlohmann::json SaveRequest(const nlohmann::json& payload);
    bool DeleteRequest(const std::string& id);

    nlohmann::json SaveEnvironment(const nlohmann::json& payload);
    bool DeleteEnvironment(const std::string& id);

    nlohmann::json ImportWorkspace(const nlohmann::json& payload);
    nlohmann::json ReplaceWorkspace(const nlohmann::json& payload);

    // History
    nlohmann::json ListHistory(int limit = 100);
    bool DeleteHistoryItem(const std::string& id);
    void ClearHistory();

    // Pure helpers exposed for unit testing and companion WebSocket controller
    std::unordered_map<std::string, std::string> ResolveVariablesMap(
        const std::string& environment_id,
        const nlohmann::json& inline_overrides = nlohmann::json::object());
    static std::string SubstituteVariables(const std::string& input,
                                           const std::unordered_map<std::string, std::string>& vars);
    static nlohmann::json ParseSetCookieHeader(const std::string& header_value);

  private:
    void EnsureDatabaseUnlocked();
    void CloseDatabaseUnlocked();
    void RecordHistoryUnlocked(const nlohmann::json& request_payload, const nlohmann::json& response_json);

    std::filesystem::path db_path_;
    sqlite3* db_{nullptr};
    mutable std::mutex db_mutex_;

    std::atomic<bool> shutting_down_{false};
    mutable std::mutex workers_mutex_;
    std::condition_variable workers_cv_;
    int active_workers_{0};

    mutable std::mutex inflight_mutex_;
    std::unordered_map<std::string, std::shared_ptr<std::atomic<bool>>> inflight_cancels_;
};
} // namespace spacestation::netdebug
