#pragma once

#include "netdebug/http_debug_service.hpp"

#include <drogon/WebSocketController.h>

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <unordered_set>

namespace spacestation::netdebug
{
struct DebugSession;

class NetDebugWebSocketController
    : public drogon::WebSocketController<NetDebugWebSocketController, false>
{
  public:
    explicit NetDebugWebSocketController(HttpDebugService& debug_service);
    ~NetDebugWebSocketController() override;

    void StopAll();

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/net-debug/ws");
    WS_PATH_LIST_END

  private:
    void QueueCleanup(std::shared_ptr<DebugSession> session);
    void CleanupLoop(std::stop_token token);

    HttpDebugService& debug_service_;
    std::mutex sessions_mutex_;
    std::unordered_set<std::shared_ptr<DebugSession>> active_sessions_;
    std::mutex cleanup_mutex_;
    std::condition_variable cleanup_cv_;
    std::deque<std::shared_ptr<DebugSession>> cleanup_queue_;
    std::jthread cleanup_worker_;
};
} // namespace spacestation::netdebug
