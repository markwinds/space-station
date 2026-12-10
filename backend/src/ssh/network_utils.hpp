#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#endif

namespace spacestation::ssh::network
{
#ifdef _WIN32
using NativeSocket = SOCKET;
inline constexpr NativeSocket kInvalidSocket = INVALID_SOCKET;
#else
using NativeSocket = int;
inline constexpr NativeSocket kInvalidSocket = -1;
#endif

struct ResolvedAddress
{
    sockaddr_storage address{};
    std::size_t length = 0;
    int family = 0;
    int socket_type = 0;
    int protocol = 0;
};

void CloseSocket(NativeSocket socket_value) noexcept;
void SetSocketBlocking(NativeSocket socket_value, bool blocking) noexcept;
void TuneTcpSocket(NativeSocket socket_value) noexcept;

std::vector<ResolvedAddress> Resolve(const std::string& host,
                                     int port,
                                     std::stop_token stop_token,
                                     std::chrono::steady_clock::time_point deadline,
                                     const char* cancelled_message,
                                     const char* timeout_message,
                                     const char* failure_message);

struct ProxyConfig
{
    std::string type; // "", "socks5", "http"
    std::string host;
    int port = 0;
    std::string username;
    std::string password;

    bool Enabled() const noexcept { return (type == "socks5" || type == "http") && !host.empty() && port >= 1 && port <= 65535; }
};

NativeSocket ConnectTcp(const std::string& host,
                        int port,
                        std::stop_token stop_token,
                        std::chrono::steady_clock::time_point deadline,
                        const char* cancelled_message,
                        const char* dns_timeout_message,
                        const char* dns_failure_message,
                        const char* connect_timeout_message,
                        const char* connect_failure_message);

NativeSocket ConnectTcpViaProxy(const std::string& host,
                                int port,
                                const std::optional<ProxyConfig>& proxy,
                                std::stop_token stop_token,
                                std::chrono::steady_clock::time_point deadline,
                                const char* cancelled_message,
                                const char* dns_timeout_message,
                                const char* dns_failure_message,
                                const char* connect_timeout_message,
                                const char* connect_failure_message);

class WakeupPipe
{
  public:
    WakeupPipe() noexcept;
    ~WakeupPipe() noexcept;
    WakeupPipe(const WakeupPipe&) = delete;
    WakeupPipe& operator=(const WakeupPipe&) = delete;

    int ReadFd() const noexcept { return read_fd_; }
    bool Valid() const noexcept { return read_fd_ >= 0; }
    void Notify() noexcept;
    void Drain() noexcept;

  private:
    int read_fd_ = -1;
    int write_fd_ = -1;
};
} // namespace spacestation::ssh::network
