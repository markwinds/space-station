#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>

namespace spacestation::ai
{
struct AiProfileConfig
{
    std::string id;
    std::string name;
    std::string provider = "openai-compatible";
    std::string base_url;
    std::string model;
    std::string api_key;
    std::string proxy;
    bool verify_tls = true;
    double temperature = 0.2;
    int max_tokens = 2048;
    int timeout_seconds = 90;
};

struct AiStreamCallbacks
{
    // Return false to abort the upstream request (e.g. client disconnected).
    std::function<bool(const std::string& event_name, const nlohmann::json& payload)> emit;
};

class AiService
{
  public:
    AiService() = default;
    ~AiService();

    AiService(const AiService&) = delete;
    AiService& operator=(const AiService&) = delete;

    static AiProfileConfig ProfileFromJson(const nlohmann::json& json);
    static std::string BuildChatCompletionsUrl(const std::string& base_url);
    static std::string BuildModelsUrl(const std::string& base_url);

    nlohmann::json TestProfile(const AiProfileConfig& profile) const;

    // Runs synchronously on caller thread; use RunStreamAsync for non-blocking HTTP handlers.
    void StreamChat(const AiProfileConfig& profile,
                    const nlohmann::json& request_body,
                    const AiStreamCallbacks& callbacks) const;

    // Launches a managed worker thread (bounded concurrency) that invokes work() safely.
    // Returns false if shutting down or concurrency limit reached.
    bool RunAsync(std::function<void()> work);

  private:
    std::atomic<bool> shutting_down_{false};
    mutable std::mutex workers_mutex_;
    std::condition_variable workers_cv_;
    int active_workers_{0};
};
} // namespace spacestation::ai
