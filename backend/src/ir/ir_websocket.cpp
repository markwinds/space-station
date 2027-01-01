#include "ir/ir_websocket.hpp"

#include "ir/ir_decoder.hpp"
#include "logging/logger.hpp"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <vector>

namespace spacestation::ir
{
namespace
{
constexpr auto kDeviceHeartbeatTimeout = std::chrono::seconds(45);

std::string FormatUtcNow()
{
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm{};
#if defined(_WIN32)
    gmtime_s(&utc_tm, &time);
#else
    gmtime_r(&time, &utc_tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&utc_tm, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

std::string NextRequestId()
{
    static std::atomic<std::uint64_t> counter{1};
    return "req_" + std::to_string(counter.fetch_add(1, std::memory_order_relaxed));
}

std::string DumpJsonSafe(const nlohmann::json& value)
{
    return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}
} // namespace

// --- IrClientWebSocketController ---

void IrClientWebSocketController::BroadcastEvent(const nlohmann::json& event)
{
    const auto text = DumpJsonSafe(event);
    std::vector<drogon::WebSocketConnectionPtr> targets;
    {
        std::lock_guard lock(mutex_);
        targets.assign(connections_.begin(), connections_.end());
    }
    for (const auto& conn : targets)
    {
        if (conn && conn->connected()) conn->send(text);
    }
}

void IrClientWebSocketController::StopAll()
{
    std::vector<drogon::WebSocketConnectionPtr> targets;
    {
        std::lock_guard lock(mutex_);
        targets.assign(connections_.begin(), connections_.end());
        connections_.clear();
    }
    for (const auto& conn : targets)
    {
        if (conn && conn->connected()) conn->shutdown();
    }
}

void IrClientWebSocketController::handleNewConnection(const drogon::HttpRequestPtr& /*request*/,
                                                      const drogon::WebSocketConnectionPtr& connection)
{
    std::lock_guard lock(mutex_);
    connections_.insert(connection);
}

void IrClientWebSocketController::handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                                                   std::string&& message,
                                                   const drogon::WebSocketMessageType& type)
{
    if (type == drogon::WebSocketMessageType::Ping)
    {
        connection->send(message, drogon::WebSocketMessageType::Pong);
        return;
    }
    if (type == drogon::WebSocketMessageType::Text && (message == "ping" || message == R"({"type":"ping"})"))
    {
        connection->send(R"({"type":"pong"})");
    }
}

void IrClientWebSocketController::handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection)
{
    std::lock_guard lock(mutex_);
    connections_.erase(connection);
}

// --- IrDeviceWebSocketController ---

IrDeviceWebSocketController::IrDeviceWebSocketController(IrService& ir_service,
                                                         std::shared_ptr<IrClientWebSocketController> client_ws)
    : ir_service_(ir_service), client_ws_(std::move(client_ws))
{
}

nlohmann::json IrDeviceWebSocketController::BuildDevicesJsonLocked() const
{
    const auto saved = ir_service_.ListSavedDevices();
    std::unordered_map<std::string, nlohmann::json> merged;
    if (saved.is_array())
    {
        for (const auto& item : saved)
        {
            const auto mac = item.value("deviceId", std::string{});
            if (!mac.empty()) merged[mac] = item;
        }
    }

    for (const auto& [id, session] : devices_by_id_)
    {
        const bool is_online = session.connection && session.connection->connected();
        int sort_order = 1000000;
        if (const auto it = merged.find(id); it != merged.end())
        {
            sort_order = it->second.value("sortOrder", 1000000);
        }
        merged[id] = {
            {"deviceId", session.device_id},
            {"mac", session.mac.empty() ? session.device_id : session.mac},
            {"name", session.name},
            {"firmware", session.firmware},
            {"ip", session.ip},
            {"rssi", session.rssi},
            {"irTxPin", session.ir_tx_pin},
            {"irRxPin", session.ir_rx_pin},
            {"hasRx", session.has_rx},
            {"learnMode", session.learn_mode},
            {"online", is_online},
            {"sortOrder", sort_order},
            {"connectedAt", session.connected_at},
            {"lastSeenAt", session.last_seen_at},
        };
    }

    std::vector<nlohmann::json> rows;
    rows.reserve(merged.size());
    for (auto& [_, val] : merged) rows.push_back(std::move(val));

    std::sort(rows.begin(), rows.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
        const int oa = a.value("sortOrder", 1000000);
        const int ob = b.value("sortOrder", 1000000);
        if (oa != ob) return oa < ob;
        return a.value("deviceId", std::string{}) < b.value("deviceId", std::string{});
    });

    nlohmann::json list = nlohmann::json::array();
    for (auto& item : rows) list.push_back(std::move(item));
    return list;
}

void IrDeviceWebSocketController::EvictStaleDevices()
{
    const auto now = std::chrono::steady_clock::now();
    std::vector<drogon::WebSocketConnectionPtr> stale_conns;
    std::vector<std::string> evicted_ids;
    nlohmann::json devices_snapshot;

    {
        std::lock_guard lock(mutex_);
        for (auto it = devices_by_id_.begin(); it != devices_by_id_.end();)
        {
            const bool disconnected = !it->second.connection || !it->second.connection->connected();
            const bool timed_out = (now - it->second.last_seen_steady) > kDeviceHeartbeatTimeout;
            if (disconnected || timed_out)
            {
                if (it->second.connection)
                {
                    conn_to_device_id_.erase(it->second.connection);
                    if (it->second.connection->connected()) stale_conns.push_back(it->second.connection);
                }
                evicted_ids.push_back(it->first);
                it = devices_by_id_.erase(it);
            }
            else
            {
                ++it;
            }
        }
        if (!evicted_ids.empty()) devices_snapshot = BuildDevicesJsonLocked();
    }

    for (const auto& conn : stale_conns) conn->shutdown();
    if (!evicted_ids.empty())
    {
        for (const auto& id : evicted_ids)
        {
            ir_service_.RecordLog(id, "sys", "设备心跳超时离线", {{"deviceId", id}});
        }
        if (client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
    }
}

nlohmann::json IrDeviceWebSocketController::ListDevices()
{
    EvictStaleDevices();
    std::lock_guard lock(mutex_);
    return BuildDevicesJsonLocked();
}

nlohmann::json IrDeviceWebSocketController::SendCommand(const std::string& requested_device_id,
                                                        const nlohmann::json& command)
{
    EvictStaleDevices();
    drogon::WebSocketConnectionPtr target_conn;
    std::string resolved_device_id;

    {
        std::lock_guard lock(mutex_);
        if (!requested_device_id.empty())
        {
            const auto it = devices_by_id_.find(requested_device_id);
            if (it != devices_by_id_.end() && it->second.connection && it->second.connection->connected())
            {
                target_conn = it->second.connection;
                resolved_device_id = it->first;
            }
        }
        else
        {
            for (const auto& [id, session] : devices_by_id_)
            {
                if (session.connection && session.connection->connected())
                {
                    target_conn = session.connection;
                    resolved_device_id = id;
                    break;
                }
            }
        }
    }

    if (!target_conn)
    {
        return {
            {"ok", false},
            {"message", requested_device_id.empty() ? "当前没有在线的 ESP32 红外设备"
                                                    : "指定设备不在线: " + requested_device_id},
        };
    }

    const auto request_id = NextRequestId();
    nlohmann::json wire = command;
    wire["requestId"] = request_id;
    if (!wire.contains("cmd")) wire["cmd"] = "send";

    target_conn->send(DumpJsonSafe(wire));

    const auto cmd_type = command.value("type", std::string{"unknown"});
    const auto protocol = command.value("protocol", std::string{});
    std::string summary = "下发红外指令: " + cmd_type;
    if (!protocol.empty()) summary += " (" + protocol + ")";
    ir_service_.RecordLog(resolved_device_id, "tx", summary, wire);

    return {{"ok", true}, {"deviceId", resolved_device_id}, {"requestId", request_id}, {"message", "指令已发送至设备"}};
}

nlohmann::json IrDeviceWebSocketController::SetLearnMode(const std::string& requested_device_id, bool enabled)
{
    EvictStaleDevices();
    drogon::WebSocketConnectionPtr target_conn;
    std::string resolved_device_id;
    nlohmann::json devices_snapshot;

    {
        std::lock_guard lock(mutex_);
        auto it = requested_device_id.empty() ? devices_by_id_.begin() : devices_by_id_.find(requested_device_id);
        if (it != devices_by_id_.end() && it->second.connection && it->second.connection->connected())
        {
            it->second.learn_mode = enabled;
            target_conn = it->second.connection;
            resolved_device_id = it->first;
            devices_snapshot = BuildDevicesJsonLocked();
        }
    }

    if (!target_conn) return {{"ok", false}, {"message", "没有在线的 ESP32 红外设备"}};

    const nlohmann::json msg = {{"cmd", "set_learn_mode"}, {"enabled", enabled}, {"requestId", NextRequestId()}};
    target_conn->send(DumpJsonSafe(msg));
    ir_service_.RecordLog(resolved_device_id, "sys", enabled ? "开启红外学习/抓包模式" : "关闭红外学习/抓包模式", msg);
    if (client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
    return {{"ok", true}, {"deviceId", resolved_device_id}, {"learnMode", enabled}};
}

nlohmann::json IrDeviceWebSocketController::RenameDevice(const std::string& device_id, const std::string& alias)
{
    auto res = ir_service_.SetDeviceAlias(device_id, alias);
    nlohmann::json devices_snapshot;
    {
        std::lock_guard lock(mutex_);
        auto it = devices_by_id_.find(device_id);
        if (it != devices_by_id_.end()) it->second.name = res["alias"].get<std::string>();
        devices_snapshot = BuildDevicesJsonLocked();
    }
    if (client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
    res["devices"] = devices_snapshot;
    return res;
}

nlohmann::json IrDeviceWebSocketController::ReorderDevices(const std::vector<std::string>& ordered_macs)
{
    auto res = ir_service_.ReorderDevices(ordered_macs);
    nlohmann::json devices_snapshot;
    {
        std::lock_guard lock(mutex_);
        devices_snapshot = BuildDevicesJsonLocked();
    }
    if (client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
    res["devices"] = devices_snapshot;
    return res;
}

void IrDeviceWebSocketController::DeleteDevice(const std::string& device_id)
{
    drogon::WebSocketConnectionPtr conn_to_close;
    nlohmann::json devices_snapshot;
    ir_service_.DeleteDevice(device_id);
    {
        std::lock_guard lock(mutex_);
        auto it = devices_by_id_.find(device_id);
        if (it != devices_by_id_.end())
        {
            conn_to_close = it->second.connection;
            if (conn_to_close) conn_to_device_id_.erase(conn_to_close);
            devices_by_id_.erase(it);
        }
        devices_snapshot = BuildDevicesJsonLocked();
    }
    if (conn_to_close && conn_to_close->connected()) conn_to_close->shutdown();
    if (client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
}

void IrDeviceWebSocketController::StopAll()
{
    std::vector<drogon::WebSocketConnectionPtr> targets;
    {
        std::lock_guard lock(mutex_);
        for (const auto& [id, session] : devices_by_id_)
        {
            if (session.connection) targets.push_back(session.connection);
        }
        devices_by_id_.clear();
        conn_to_device_id_.clear();
    }
    for (const auto& conn : targets)
    {
        if (conn && conn->connected()) conn->shutdown();
    }
}

void IrDeviceWebSocketController::handleNewConnection(const drogon::HttpRequestPtr& request,
                                                      const drogon::WebSocketConnectionPtr& /*connection*/)
{
    const auto peer = request ? request->peerAddr().toIp() : std::string{};
    const auto msg = "IR device WebSocket connected from " + peer;
    logI(msg.c_str());
}

void IrDeviceWebSocketController::handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                                                   std::string&& message,
                                                   const drogon::WebSocketMessageType& type)
{
    if (type == drogon::WebSocketMessageType::Ping)
    {
        connection->send(message, drogon::WebSocketMessageType::Pong);
        std::lock_guard lock(mutex_);
        const auto id_it = conn_to_device_id_.find(connection);
        if (id_it != conn_to_device_id_.end())
        {
            auto dev_it = devices_by_id_.find(id_it->second);
            if (dev_it != devices_by_id_.end())
            {
                dev_it->second.last_seen_steady = std::chrono::steady_clock::now();
                dev_it->second.last_seen_at = FormatUtcNow();
            }
        }
        return;
    }

    if (type != drogon::WebSocketMessageType::Text) return;

    nlohmann::json payload;
    try
    {
        payload = nlohmann::json::parse(message);
    }
    catch (...)
    {
        return;
    }
    if (!payload.is_object()) return;

    const auto msg_type = payload.value("type", std::string{});
    const auto now_iso = FormatUtcNow();
    const auto now_steady = std::chrono::steady_clock::now();

    if (msg_type == "hello")
    {
        std::string mac = payload.value("mac", std::string{});
        std::string device_id = !mac.empty() ? mac : payload.value("deviceId", std::string{"esp32-ir-1"});
        if (device_id.empty()) device_id = "esp32-ir-1";

        const auto reported_name = payload.value("name", std::string{"新设备"});
        const auto ip = payload.value("ip", std::string{});
        const auto firmware = payload.value("firmware", std::string{"1.0.0"});
        ir_service_.UpsertDeviceMetadata(device_id, reported_name, ip, firmware);
        ir_service_.EnsureDeviceHasDefaultBinding(device_id);
        const auto saved_alias = ir_service_.GetDeviceAlias(device_id);
        const auto display_name = !saved_alias.empty() ? saved_alias : reported_name;

        drogon::WebSocketConnectionPtr old_conn;
        nlohmann::json devices_snapshot;
        bool learn_mode = false;
        {
            std::lock_guard lock(mutex_);
            const auto existing = devices_by_id_.find(device_id);
            if (existing != devices_by_id_.end() && existing->second.connection != connection)
            {
                old_conn = existing->second.connection;
                conn_to_device_id_.erase(old_conn);
                learn_mode = existing->second.learn_mode;
            }
            DeviceSession session;
            session.connection = connection;
            session.device_id = device_id;
            session.mac = !mac.empty() ? mac : device_id;
            session.name = display_name;
            session.firmware = firmware;
            session.ip = ip;
            session.rssi = payload.value("rssi", 0);
            session.ir_tx_pin = payload.value("irTxPin", 4);
            session.ir_rx_pin = payload.value("irRxPin", 5);
            session.has_rx = payload.value("hasRx", true);
            session.learn_mode = learn_mode;
            session.connected_at = now_iso;
            session.last_seen_at = now_iso;
            session.last_seen_steady = now_steady;
            devices_by_id_[device_id] = std::move(session);
            conn_to_device_id_[connection] = device_id;
            devices_snapshot = BuildDevicesJsonLocked();
        }
        if (old_conn && old_conn->connected()) old_conn->shutdown();

        const nlohmann::json welcome = {
            {"type", "welcome"},
            {"deviceId", device_id},
            {"name", display_name},
            {"learnMode", learn_mode},
            {"serverTime", now_iso},
        };
        connection->send(DumpJsonSafe(welcome));
        ir_service_.RecordLog(device_id, "sys", "设备已上线 (" + display_name + ")", payload);
        if (client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
        return;
    }

    if (msg_type == "ping")
    {
        nlohmann::json devices_snapshot;
        bool updated = false;
        {
            std::lock_guard lock(mutex_);
            const auto id_it = conn_to_device_id_.find(connection);
            if (id_it != conn_to_device_id_.end())
            {
                auto dev_it = devices_by_id_.find(id_it->second);
                if (dev_it != devices_by_id_.end())
                {
                    dev_it->second.last_seen_steady = now_steady;
                    dev_it->second.last_seen_at = now_iso;
                    if (payload.contains("rssi") && payload["rssi"].is_number_integer())
                    {
                        dev_it->second.rssi = payload["rssi"].get<int>();
                    }
                    devices_snapshot = BuildDevicesJsonLocked();
                    updated = true;
                }
            }
        }
        connection->send(DumpJsonSafe({{"type", "pong"}, {"serverTime", now_iso}}));
        if (updated && client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
        return;
    }

    std::string device_id = payload.value("deviceId", std::string{});
    {
        std::lock_guard lock(mutex_);
        const auto id_it = conn_to_device_id_.find(connection);
        if (id_it != conn_to_device_id_.end())
        {
            device_id = id_it->second;
            auto dev_it = devices_by_id_.find(device_id);
            if (dev_it != devices_by_id_.end())
            {
                dev_it->second.last_seen_steady = now_steady;
                dev_it->second.last_seen_at = now_iso;
            }
        }
    }

    if (msg_type == "tx_ack")
    {
        const bool ok = payload.value("ok", true);
        const auto msg = payload.value("message", ok ? std::string{"红外发射成功"} : std::string{"红外发射失败"});
        ir_service_.RecordLog(device_id, "sys", msg, payload);
        if (client_ws_) client_ws_->BroadcastEvent({{"type", "tx_ack"}, {"deviceId", device_id}, {"payload", payload}});
        return;
    }

    if (msg_type == "rx_raw" || msg_type == "rx_capture")
    {
        std::vector<uint16_t> timings;
        if (payload.contains("timings") && payload["timings"].is_array())
        {
            timings.reserve(payload["timings"].size());
            for (const auto& item : payload["timings"])
            {
                if (item.is_number_integer())
                {
                    const int v = item.get<int>();
                    if (v > 0 && v <= 65535) timings.push_back(static_cast<uint16_t>(v));
                }
            }
        }

        const int freq_khz = payload.value("freqKhz", 38);
        nlohmann::json capture = !timings.empty() ? IrDecoder::Decode(timings, freq_khz).ToJson() : payload;
        capture["capturedAt"] = now_iso;
        capture["deviceId"] = device_id;
        const auto protocol = capture.value("protocol", std::string{"UNKNOWN"});
        const auto summary = "云端识别红外信号: " + protocol + " (" + std::to_string(timings.size()) + "段)";
        ir_service_.RecordLog(device_id, "rx", summary, capture);
        if (client_ws_)
        {
            client_ws_->BroadcastEvent({{"type", "rx_capture"}, {"deviceId", device_id}, {"capture", capture}});
        }
        return;
    }
}

void IrDeviceWebSocketController::handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection)
{
    std::string disconnected_id;
    nlohmann::json devices_snapshot;
    {
        std::lock_guard lock(mutex_);
        const auto id_it = conn_to_device_id_.find(connection);
        if (id_it != conn_to_device_id_.end())
        {
            disconnected_id = id_it->second;
            conn_to_device_id_.erase(id_it);
            const auto dev_it = devices_by_id_.find(disconnected_id);
            if (dev_it != devices_by_id_.end() && dev_it->second.connection == connection)
            {
                devices_by_id_.erase(dev_it);
            }
            devices_snapshot = BuildDevicesJsonLocked();
        }
    }

    if (!disconnected_id.empty())
    {
        ir_service_.RecordLog(disconnected_id, "sys", "设备已断开连接", {{"deviceId", disconnected_id}});
        if (client_ws_) client_ws_->BroadcastEvent({{"type", "devices"}, {"devices", devices_snapshot}});
    }
}
} // namespace spacestation::ir
