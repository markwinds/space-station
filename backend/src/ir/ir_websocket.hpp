#pragma once

#include "ir/ir_service.hpp"

#include <drogon/WebSocketController.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace spacestation::ir
{
class IrClientWebSocketController
    : public drogon::WebSocketController<IrClientWebSocketController, false>
{
  public:
    IrClientWebSocketController() = default;
    ~IrClientWebSocketController() override = default;

    void BroadcastEvent(const nlohmann::json& event);
    void StopAll();

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/ir/ws");
    WS_PATH_LIST_END

  private:
    mutable std::mutex mutex_;
    std::unordered_set<drogon::WebSocketConnectionPtr> connections_;
};

class IrDeviceWebSocketController
    : public drogon::WebSocketController<IrDeviceWebSocketController, false>
{
  public:
    IrDeviceWebSocketController(IrService& ir_service,
                                std::shared_ptr<IrClientWebSocketController> client_ws);
    ~IrDeviceWebSocketController() override = default;

    nlohmann::json ListDevices();
    nlohmann::json SendCommand(const std::string& requested_device_id, const nlohmann::json& command);
    nlohmann::json SendCliCommand(const std::string& requested_device_id, const std::string& command);
    nlohmann::json TriggerOta(const std::string& requested_device_id, bool only_if_newer = false);
    nlohmann::json SetLearnMode(const std::string& requested_device_id, bool enabled);
    nlohmann::json RenameDevice(const std::string& device_id, const std::string& alias);
    nlohmann::json ReorderDevices(const std::vector<std::string>& ordered_macs);
    void DeleteDevice(const std::string& device_id);
    void EvictStaleDevices();
    void StopAll();

    void handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                          std::string&& message,
                          const drogon::WebSocketMessageType& type) override;
    void handleNewConnection(const drogon::HttpRequestPtr& request,
                             const drogon::WebSocketConnectionPtr& connection) override;
    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection) override;

    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/api/tools/ir/device/ws");
    WS_PATH_LIST_END

  private:
    struct DeviceSession
    {
        drogon::WebSocketConnectionPtr connection;
        std::string device_id;
        std::string mac;
        std::string name;
        std::string firmware;
        std::string ip;
        int rssi{0};
        int ir_tx_pin{4};
        int ir_rx_pin{5};
        bool has_rx{true};
        bool learn_mode{false};
        std::string connected_at;
        std::string last_seen_at;
        std::chrono::steady_clock::time_point last_seen_steady;
    };

    nlohmann::json BuildDevicesJsonLocked() const;

    IrService& ir_service_;
    std::shared_ptr<IrClientWebSocketController> client_ws_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, DeviceSession> devices_by_id_;
    std::unordered_map<drogon::WebSocketConnectionPtr, std::string> conn_to_device_id_;
};
} // namespace spacestation::ir
