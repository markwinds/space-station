#pragma once

#include <drogon/WebSocketController.h>
#include <nlohmann/json.hpp>

#include <mutex>
#include <unordered_set>

namespace spacestation::watchdog
{
class WatchdogWebSocketController
    : public drogon::WebSocketController<WatchdogWebSocketController, false>
{
  public:
    WatchdogWebSocketController() = default;
    ~WatchdogWebSocketController() override = default;

    void BroadcastEvent(const nlohmann::json& event);
    void StopAll();

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/watchdog/ws");
    WS_PATH_LIST_END

  private:
    mutable std::mutex mutex_;
    std::unordered_set<drogon::WebSocketConnectionPtr> connections_;
};
} // namespace spacestation::watchdog
