#include "telnet/telnet_websocket.hpp"
#include "logging/logger.hpp"

#include <algorithm>
#include <memory>
#include <stdexcept>

namespace spacestation::telnet
{
namespace
{
struct ConnectionState
{
    std::shared_ptr<TelnetSession> session;
};

void SendError(const drogon::WebSocketConnectionPtr& connection, const std::string& message)
{
    connection->send(nlohmann::json({{"type", "error"}, {"message", message}}).dump());
}
} // namespace

TelnetWebSocketController::TelnetWebSocketController(ConfigStore& config_store)
    : config_store_(config_store),
      cleanup_worker_([this](std::stop_token token) { CleanupSessions(token); })
{
}

TelnetWebSocketController::~TelnetWebSocketController()
{
    StopAll();
}

void TelnetWebSocketController::QueueStop(std::shared_ptr<TelnetSession> session)
{
    if (!session) return;
    {
        std::lock_guard lock(sessions_mutex_);
        active_sessions_.erase(session);
    }
    session->RequestStop();
    {
        std::lock_guard lock(cleanup_mutex_);
        cleanup_queue_.push_back(std::move(session));
    }
    cleanup_condition_.notify_one();
}

void TelnetWebSocketController::CleanupSessions(std::stop_token token)
{
    while (true)
    {
        std::shared_ptr<TelnetSession> session;
        {
            std::unique_lock lock(cleanup_mutex_);
            cleanup_condition_.wait(lock, [&] { return token.stop_requested() || !cleanup_queue_.empty(); });
            if (cleanup_queue_.empty()) return;
            session = std::move(cleanup_queue_.front());
            cleanup_queue_.pop_front();
        }
        session->Stop();
    }
}

void TelnetWebSocketController::StopAll()
{
    if (!cleanup_worker_.joinable()) return;
    std::vector<std::shared_ptr<TelnetSession>> remaining;
    {
        std::lock_guard lock(sessions_mutex_);
        remaining.assign(active_sessions_.begin(), active_sessions_.end());
        active_sessions_.clear();
    }
    for (auto& session : remaining)
    {
        session->RequestStop();
        std::lock_guard lock(cleanup_mutex_);
        cleanup_queue_.push_back(std::move(session));
    }
    {
        std::lock_guard lock(cleanup_mutex_);
        cleanup_worker_.request_stop();
    }
    cleanup_condition_.notify_one();
    cleanup_worker_.join();
}

void TelnetWebSocketController::handleNewConnection(const drogon::HttpRequestPtr& request,
                                                     const drogon::WebSocketConnectionPtr& connection)
{
    if (!request->isOnSecureConnection() && !request->peerAddr().isLoopbackIp())
    {
        connection->shutdown(drogon::CloseCode::kViolation, "Telnet terminal requires HTTPS");
        return;
    }
    connection->setPingMessage("space-station", std::chrono::seconds(20));
    connection->setContext(std::make_shared<ConnectionState>());
    connection->send(nlohmann::json({{"type", "ready"}}).dump());
}

void TelnetWebSocketController::handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                                                  std::string&& message,
                                                  const drogon::WebSocketMessageType& type)
{
    const auto state = connection->getContext<ConnectionState>();
    if (!state) return;
    if (type == drogon::WebSocketMessageType::Binary)
    {
        if (message.size() <= 1024 * 1024 && state->session) state->session->Write(std::move(message));
        return;
    }
    if (type != drogon::WebSocketMessageType::Text || message.size() > 2 * 1024 * 1024) return;
    const auto payload = nlohmann::json::parse(message, nullptr, false);
    if (!payload.is_object()) { SendError(connection, "Telnet 消息格式无效。"); return; }
    try
    {
        const auto action = payload.value("type", "");
        if (action == "client-ping")
        {
            connection->send(nlohmann::json({{"type", "client-pong"}, {"at", payload.value("at", 0LL)}}).dump());
            return;
        }
        if (action == "terminate")
        {
            QueueStop(std::exchange(state->session, {}));
            connection->send(nlohmann::json({{"type", "terminated"}}).dump());
            return;
        }
        if (action == "resize")
        {
            if (state->session) state->session->Resize(payload.value("columns", 100), payload.value("rows", 30));
            return;
        }
        if (action != "connect") { SendError(connection, "未知的 Telnet 操作。"); return; }
        if (state->session) { SendError(connection, "当前连接已经打开 Telnet 会话。"); return; }
        const auto host_id = payload.value("hostId", "");
        nlohmann::json selected;
        for (const auto& host : config_store_.LoadSshHosts())
            if (host.is_object() && host.value("id", "") == host_id) { selected = host; break; }
        if (!selected.is_object() || selected.value("protocol", "ssh") != "telnet")
        { SendError(connection, "找不到要连接的 Telnet 主机。"); return; }
        TelnetConnectOptions options;
        options.host_id = host_id;
        options.host = selected.value("host", "");
        options.port = std::clamp(selected.value("port", 23), 1, 65535);
        options.username = selected.value("username", "");
        options.password = payload.value("password", "");
        options.save_credential = payload.value("saveCredential", false);
        options.columns = std::clamp(payload.value("columns", 100), 2, 1000);
        options.rows = std::clamp(payload.value("rows", 30), 2, 1000);
        try
        {
            std::string resolved_username;
            const auto saved = config_store_.LoadSshCredentialForHost(selected, &resolved_username);
            if (!resolved_username.empty())
            {
                options.username = resolved_username;
            }
            if (options.password.empty() && saved && saved->value("method", "") == "password")
            {
                options.password = saved->value("password", "");
            }
            if (const auto proxy_json = config_store_.LoadSshProxyForHost(selected))
            {
                ssh::network::ProxyConfig proxy;
                proxy.type = proxy_json->value("type", "");
                proxy.host = proxy_json->value("host", "");
                proxy.port = proxy_json->value("port", 0);
                proxy.username = proxy_json->value("username", "");
                proxy.password = proxy_json->value("password", "");
                if (proxy.Enabled()) options.proxy = std::move(proxy);
            }
        }
        catch (const std::exception& error) { SendError(connection, error.what()); return; }
        if (options.host.empty()) { SendError(connection, "Telnet 主机不能为空。"); return; }
        auto session = std::make_shared<TelnetSession>(config_store_, connection);
        {
            std::lock_guard lock(sessions_mutex_);
            session->Start(std::move(options));
            active_sessions_.insert(session);
        }
        state->session = session;
    }
    catch (const std::exception&)
    {
        SendError(connection, "Telnet 消息字段类型无效。");
    }
}

void TelnetWebSocketController::handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection)
{
    if (const auto state = connection->getContext<ConnectionState>(); state && state->session)
    {
        QueueStop(std::exchange(state->session, {}));
    }
    connection->clearContext();
    logI("Telnet WebSocket closed");
}
} // namespace spacestation::telnet
