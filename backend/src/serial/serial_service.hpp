#pragma once

#include <drogon/WebSocketConnection.h>
#include <nlohmann/json.hpp>

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>

namespace spacestation::plugins
{
class TerminalPluginService;
}

namespace spacestation::serial
{
struct SerialOptions
{
    int baud_rate = 115200;
    int data_bits = 8;
    int stop_bits = 1;
    std::string parity = "none";
    std::string flow_control = "none";

    bool operator==(const SerialOptions&) const = default;
    nlohmann::json ToJson() const;
    static SerialOptions FromJson(const nlohmann::json& value);
};

class SerialService
{
  public:
    explicit SerialService(plugins::TerminalPluginService* plugin_service = nullptr);
    ~SerialService();

    void StopAll();
    nlohmann::json ListPorts() const;
    std::string Attach(const std::string& port,
                       const SerialOptions& options,
                       const drogon::WebSocketConnectionPtr& connection);
    std::string AttachTcp(const std::string& host,
                          int port,
                          const drogon::WebSocketConnectionPtr& connection);
    void Detach(const std::string& subscription_id);
    bool IsSubscriptionActive(const std::string& subscription_id) const;
    void Write(const std::string& subscription_id, std::string data);
    void SetSignals(const std::string& subscription_id, std::optional<bool> dtr, std::optional<bool> rts);
    void SendBreak(const std::string& subscription_id, int duration_ms);

  private:
    class Session;
    struct Subscription
    {
        std::weak_ptr<Session> session;
        std::string port;
    };

    void QueueStop(std::shared_ptr<Session> session);
    void CleanupSessions(std::stop_token token);

    mutable std::mutex mutex_;
    plugins::TerminalPluginService* plugin_service_ = nullptr;
    std::unordered_map<std::string, std::shared_ptr<Session>> sessions_;
    std::unordered_map<std::string, Subscription> subscriptions_;
    std::mutex cleanup_mutex_;
    std::condition_variable cleanup_condition_;
    std::deque<std::shared_ptr<Session>> cleanup_queue_;
    std::jthread cleanup_worker_;
};
} // namespace spacestation::serial
