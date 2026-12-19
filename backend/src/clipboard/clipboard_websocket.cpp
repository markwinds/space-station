#include "clipboard/clipboard_websocket.hpp"

#include <vector>

namespace spacestation::clipboard
{
void ClipboardWebSocketController::BroadcastEvent(const nlohmann::json& event)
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

void ClipboardWebSocketController::BroadcastPresence()
{
    const auto count = OnlineCount();
    BroadcastEvent({{"type", "presence"}, {"onlineCount", count}});
}

std::size_t ClipboardWebSocketController::OnlineCount() const
{
    std::lock_guard lock(mutex_);
    return connections_.size();
}

void ClipboardWebSocketController::StopAll()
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

void ClipboardWebSocketController::handleNewConnection(const drogon::HttpRequestPtr& /*request*/,
                                                       const drogon::WebSocketConnectionPtr& connection)
{
    {
        std::lock_guard lock(mutex_);
        connections_.insert(connection);
    }
    BroadcastPresence();
}

void ClipboardWebSocketController::handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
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
        connection->send(nlohmann::json({{"type", "pong"}, {"onlineCount", OnlineCount()}}).dump());
    }
}

void ClipboardWebSocketController::handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection)
{
    {
        std::lock_guard lock(mutex_);
        connections_.erase(connection);
    }
    BroadcastPresence();
}
} // namespace spacestation::clipboard
