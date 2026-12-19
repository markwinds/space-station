#include "webhook/webhook_websocket.hpp"

#include <vector>

namespace spacestation::webhook
{
void WebhookWebSocketController::BroadcastEvent(const nlohmann::json& event)
{
    const auto text = event.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    std::vector<drogon::WebSocketConnectionPtr> targets;
    {
        std::lock_guard lock(mutex_);
        targets.assign(connections_.begin(), connections_.end());
    }
    for (const auto& conn : targets)
    {
        if (conn && conn->connected())
        {
            conn->send(text);
        }
    }
}

void WebhookWebSocketController::StopAll()
{
    std::vector<drogon::WebSocketConnectionPtr> targets;
    {
        std::lock_guard lock(mutex_);
        targets.assign(connections_.begin(), connections_.end());
        connections_.clear();
    }
    for (const auto& conn : targets)
    {
        if (conn && conn->connected())
        {
            conn->shutdown();
        }
    }
}

void WebhookWebSocketController::handleNewConnection(const drogon::HttpRequestPtr& /*request*/,
                                                     const drogon::WebSocketConnectionPtr& connection)
{
    std::lock_guard lock(mutex_);
    connections_.insert(connection);
}

void WebhookWebSocketController::handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                                                  std::string&& message,
                                                  const drogon::WebSocketMessageType& type)
{
    if (type == drogon::WebSocketMessageType::Ping)
    {
        connection->send(message, drogon::WebSocketMessageType::Pong);
        return;
    }
    if (type == drogon::WebSocketMessageType::Text && message == "ping")
    {
        connection->send(R"({"type":"pong"})");
    }
}

void WebhookWebSocketController::handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection)
{
    std::lock_guard lock(mutex_);
    connections_.erase(connection);
}
} // namespace spacestation::webhook
