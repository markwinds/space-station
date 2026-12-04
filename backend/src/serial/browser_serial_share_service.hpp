#pragma once

#include <drogon/WebSocketConnection.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>

namespace spacestation::plugins
{
class TerminalPluginService;
}

namespace spacestation::serial
{
class BrowserSerialShareService
{
  public:
    explicit BrowserSerialShareService(plugins::TerminalPluginService* plugin_service = nullptr);
    ~BrowserSerialShareService();

    void StopAll();
    nlohmann::json ListShares();
    void Publish(const std::string& share_id,
                 const std::string& name,
                 const std::string& port_label,
                 bool write_enabled,
                 bool discoverable,
                 const std::string& plugin_target,
                 const drogon::WebSocketConnectionPtr& owner);
    void Update(const std::string& share_id,
                const std::string& name,
                bool write_enabled,
                bool discoverable,
                const drogon::WebSocketConnectionPtr& owner);
    std::string Subscribe(const std::string& share_id, const drogon::WebSocketConnectionPtr& connection);
    bool IsSubscriptionActive(const std::string& subscription_id);
    void OwnerData(const std::string& share_id,
                   const drogon::WebSocketConnectionPtr& owner,
                   std::string data);
    void SubscriberWrite(const std::string& subscription_id, std::string data);
    void Unpublish(const std::string& share_id, const drogon::WebSocketConnectionPtr& owner);
    void Detach(const std::string& subscription_id);

  private:
    struct Share
    {
        std::string id;
        std::string name;
        std::string port_label;
        std::string plugin_session_id;
        std::string plugin_target;
        bool write_enabled = false;
        bool discoverable = false;
        std::weak_ptr<drogon::WebSocketConnection> owner;
        std::unordered_map<std::string, std::weak_ptr<drogon::WebSocketConnection>> subscribers;
        std::deque<std::string> backlog_chunks;
        std::size_t backlog_bytes = 0;
    };

    void BroadcastState(const std::string& share_id);
    void BroadcastStateUnlockedSend(const std::string& share_id);
    void PluginWrite(const std::string& share_id, std::string data);

    plugins::TerminalPluginService* plugin_service_ = nullptr;
    std::mutex mutex_;
    std::mutex send_mutex_;
    std::unordered_map<std::string, Share> shares_;
    std::unordered_map<std::string, std::string> subscriptions_;
};
} // namespace spacestation::serial
