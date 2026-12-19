#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct sqlite3;

namespace spacestation::webhook
{
struct IncomingHttpRequest
{
    std::string slug;
    std::string method;
    std::string full_path;
    std::string subpath;
    std::string query_string;
    std::vector<std::pair<std::string, std::string>> query_params;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string content_type;
    std::string body;
    std::string client_ip;
};

struct MockDispatchResult
{
    bool endpoint_found = false;
    bool endpoint_enabled = true;
    bool cors_enabled = true;
    int status_code = 200;
    int delay_ms = 0;
    std::string content_type = "application/json; charset=utf-8";
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    std::string request_id;
};

class WebhookService
{
  public:
    using EventCallback = std::function<void(const nlohmann::json&)>;

    explicit WebhookService(std::filesystem::path db_path);
    ~WebhookService();

    WebhookService(const WebhookService&) = delete;
    WebhookService& operator=(const WebhookService&) = delete;

    void SetEventCallback(EventCallback callback);

    nlohmann::json ListEndpoints();
    std::optional<nlohmann::json> GetEndpoint(const std::string& id);
    nlohmann::json CreateEndpoint(const nlohmann::json& payload);
    std::optional<nlohmann::json> UpdateEndpoint(const std::string& id, const nlohmann::json& payload);
    bool DeleteEndpoint(const std::string& id);

    nlohmann::json ListRequests(const std::string& endpoint_id,
                                const std::string& method_filter = {},
                                const std::string& query = {},
                                int limit = 200);
    std::optional<nlohmann::json> GetRequest(const std::string& id);
    bool DeleteRequest(const std::string& id);
    int ClearRequests(const std::string& endpoint_id);

    MockDispatchResult HandleIncomingRequest(const IncomingHttpRequest& req);

    // Pure helpers exposed for unit testing
    static bool MatchPathPattern(const std::string& pattern,
                                 const std::string& subpath,
                                 std::unordered_map<std::string, std::string>* out_params = nullptr);
    static std::string RenderTemplate(const std::string& tpl,
                                      const IncomingHttpRequest& req,
                                      const std::unordered_map<std::string, std::string>& path_params);

  private:
    void EnsureDatabaseUnlocked();
    void CloseDatabaseUnlocked();
    void EmitEvent(const nlohmann::json& event) const;
    void PruneRequestsUnlocked(const std::string& endpoint_id, int max_requests);

    std::filesystem::path db_path_;
    sqlite3* db_{nullptr};
    mutable std::mutex mutex_;
    mutable std::mutex callback_mutex_;
    EventCallback event_callback_;
};
} // namespace spacestation::webhook
