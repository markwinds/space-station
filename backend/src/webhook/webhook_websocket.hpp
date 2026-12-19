#pragma once

#include <drogon/WebSocketController.h>
#include <nlohmann/json.hpp>

#include <mutex>
#include <unordered_set>

namespace spacestation::webhook
{
class WebhookWebSocketController
    : public drogon::WebSocketController<WebhookWebSocketController, false>
{
  public:
    WebhookWebSocketController() = default;
    ~WebhookWebSocketController() override = default;

    void BroadcastEvent(const nlohmann::json& event);
    void StopAll();

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/webhook/ws");
    WS_PATH_LIST_END

  private:
    mutable std::mutex mutex_;
    std::unordered_set<drogon::WebSocketConnectionPtr> connections_;
};
} // namespace spacestation::webhook
