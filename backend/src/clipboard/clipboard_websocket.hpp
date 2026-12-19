#pragma once

#include <drogon/WebSocketController.h>
#include <nlohmann/json.hpp>

#include <mutex>
#include <unordered_set>

namespace spacestation::clipboard
{
class ClipboardWebSocketController
    : public drogon::WebSocketController<ClipboardWebSocketController, false>
{
  public:
    ClipboardWebSocketController() = default;
    ~ClipboardWebSocketController() override = default;

    void BroadcastEvent(const nlohmann::json& event);
    void StopAll();
    std::size_t OnlineCount() const;

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/clipboard/ws");
    WS_PATH_LIST_END

  private:
    void BroadcastPresence();

    mutable std::mutex mutex_;
    std::unordered_set<drogon::WebSocketConnectionPtr> connections_;
};
} // namespace spacestation::clipboard
