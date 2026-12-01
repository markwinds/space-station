#pragma once

#include <drogon/WebSocketController.h>

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <unordered_set>

namespace spacestation::network
{
struct ScanTask;

class NetworkScanWebSocketController
    : public drogon::WebSocketController<NetworkScanWebSocketController, false>
{
  public:
    NetworkScanWebSocketController();
    ~NetworkScanWebSocketController() override;

    void StopAll();

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/network/scan");
    WS_PATH_LIST_END

  private:
    void QueueStop(std::shared_ptr<ScanTask> task);
    void CleanupTasks(std::stop_token token);

    std::mutex tasks_mutex_;
    std::unordered_set<std::shared_ptr<ScanTask>> active_tasks_;
    std::mutex cleanup_mutex_;
    std::condition_variable cleanup_condition_;
    std::deque<std::shared_ptr<ScanTask>> cleanup_queue_;
    std::jthread cleanup_worker_;
};
} // namespace spacestation::network
