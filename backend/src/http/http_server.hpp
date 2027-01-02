#pragma once

#include "ai/ai_service.hpp"
#include "authenticator/authenticator_service.hpp"
#include "backup/backup_service.hpp"
#include "clipboard/clipboard_service.hpp"
#include "clipboard/clipboard_websocket.hpp"
#include "config/config_store.hpp"
#include "docs/docs_service.hpp"
#include "files/file_manager_service.hpp"
#include "ir/ir_service.hpp"
#include "ir/ir_websocket.hpp"
#include "netdebug/http_debug_service.hpp"
#include "netdebug/net_debug_websocket.hpp"
#include "network/network_scan_websocket.hpp"
#include "plugins/terminal_plugin_service.hpp"
#include "serial/serial_service.hpp"
#include "serial/browser_serial_share_service.hpp"
#include "ssh/sftp_service.hpp"
#include "ssh/ssh_monitor_service.hpp"
#include "telnet/telnet_websocket.hpp"
#include "transfer/transfer_manager.hpp"
#include "webhook/webhook_service.hpp"
#include "webhook/webhook_websocket.hpp"
#include "watchdog/watchdog_service.hpp"
#include "watchdog/watchdog_websocket.hpp"

#include <memory>

#include <drogon/drogon.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

namespace spacestation
{
namespace ssh
{
class SshWebSocketController;
}
namespace serial
{
class SerialWebSocketController;
class BrowserSerialShareWebSocketController;
}
inline constexpr std::uint16_t kDefaultPort = 443;

class HttpServer
{
  public:
    explicit HttpServer(ConfigStore& config_store, AppConfig config);
    ~HttpServer();

    void Start();
    void Stop();
    std::string UiUrl() const;

  private:
    void RegisterRoutes();
    nlohmann::json ExecuteIrAction(const nlohmann::json& action);
    nlohmann::json ExecuteIrScene(const std::string& scene_id);
    nlohmann::json BuildRuntimeStatusJson(const AppConfig& saved_config) const;
    void HandleStaticAsset(const drogon::HttpRequestPtr& req,
                           const std::string& request_path,
                           std::function<void(const drogon::HttpResponsePtr&)>&& callback) const;

    std::string data_path_;
    std::uint16_t port_;
    bool http_enabled_;
    std::uint16_t http_port_;
    std::string certificate_path_;
    std::string private_key_path_;
    std::string trusted_root_certificate_path_;
    std::chrono::steady_clock::time_point started_at_;
    std::string started_at_iso_;
    ConfigStore& config_store_;
    ai::AiService ai_service_;
    docs::DocsService docs_service_;
    authenticator::AuthenticatorService authenticator_service_;
    transfer::TransferManager transfer_manager_;
    plugins::TerminalPluginService terminal_plugin_service_;
    serial::SerialService serial_service_;
    serial::BrowserSerialShareService browser_serial_share_service_;
    files::FileManagerService file_manager_service_;
    ssh::SftpService sftp_service_;
    ssh::SshMonitorService ssh_monitor_service_;
    netdebug::HttpDebugService http_debug_service_;
    backup::BackupService backup_service_;
    clipboard::ClipboardService clipboard_service_;
    webhook::WebhookService webhook_service_;
    watchdog::WatchdogService watchdog_service_;
    ir::IrService ir_service_;
    std::shared_ptr<serial::SerialWebSocketController> serial_websocket_controller_;
    std::shared_ptr<serial::BrowserSerialShareWebSocketController> browser_serial_share_websocket_controller_;
    std::shared_ptr<ssh::SshWebSocketController> ssh_websocket_controller_;
    std::shared_ptr<telnet::TelnetWebSocketController> telnet_websocket_controller_;
    std::shared_ptr<network::NetworkScanWebSocketController> network_scan_websocket_controller_;
    std::shared_ptr<netdebug::NetDebugWebSocketController> net_debug_websocket_controller_;
    std::shared_ptr<clipboard::ClipboardWebSocketController> clipboard_websocket_controller_;
    std::shared_ptr<webhook::WebhookWebSocketController> webhook_websocket_controller_;
    std::shared_ptr<watchdog::WatchdogWebSocketController> watchdog_websocket_controller_;
    std::shared_ptr<ir::IrClientWebSocketController> ir_client_websocket_controller_;
    std::shared_ptr<ir::IrDeviceWebSocketController> ir_device_websocket_controller_;
    std::thread server_thread_;
    std::atomic<bool> started_{false};
};
} // namespace spacestation
