#pragma once

#include "config/config_store.hpp"
#include "telnet/telnet_session.hpp"

#include <drogon/WebSocketController.h>

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <unordered_set>

namespace spacestation::telnet
{
class TelnetWebSocketController : public drogon::WebSocketController<TelnetWebSocketController, false>
{
  public:
    explicit TelnetWebSocketController(ConfigStore& config_store);
    ~TelnetWebSocketController() override;

    void StopAll();

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/telnet/terminal");
    WS_PATH_LIST_END

  private:
    void QueueStop(std::shared_ptr<TelnetSession> session);
    void CleanupSessions(std::stop_token token);

    ConfigStore& config_store_;
    std::mutex sessions_mutex_;
    std::unordered_set<std::shared_ptr<TelnetSession>> active_sessions_;
    std::mutex cleanup_mutex_;
    std::condition_variable cleanup_condition_;
    std::deque<std::shared_ptr<TelnetSession>> cleanup_queue_;
    std::jthread cleanup_worker_;
};
} // namespace spacestation::telnet
