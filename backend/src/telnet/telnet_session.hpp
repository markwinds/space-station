#pragma once

#include "config/config_store.hpp"
#include "ssh/network_utils.hpp"

#include <drogon/WebSocketConnection.h>

#include <cstddef>
#include <deque>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>

namespace spacestation::telnet
{
struct TelnetConnectOptions
{
    std::string host_id;
    std::string host;
    std::string username;
    std::string password;
    std::optional<ssh::network::ProxyConfig> proxy;
    bool save_credential = false;
    int port = 23;
    int columns = 100;
    int rows = 30;
};

class TelnetSession
{
  public:
    TelnetSession(ConfigStore& config_store, drogon::WebSocketConnectionPtr connection);
    ~TelnetSession();

    TelnetSession(const TelnetSession&) = delete;
    TelnetSession& operator=(const TelnetSession&) = delete;

    void Start(TelnetConnectOptions options);
    void Write(std::string data);
    void Resize(int columns, int rows);
    void RequestStop();
    void Stop();

  private:
    struct Command
    {
        bool resize = false;
        std::string data;
        int columns = 0;
        int rows = 0;
    };

    void Run(std::stop_token stop_token, TelnetConnectOptions options);
    void SendEvent(const nlohmann::json& event) const;

    ConfigStore& config_store_;
    std::weak_ptr<drogon::WebSocketConnection> connection_;
    ssh::network::WakeupPipe wakeup_;
    std::jthread worker_;
    std::stop_source stop_source_;
    std::mutex mutex_;
    std::deque<Command> commands_;
    std::size_t pending_command_bytes_ = 0;
};
} // namespace spacestation::telnet
