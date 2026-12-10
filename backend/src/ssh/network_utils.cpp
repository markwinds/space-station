#include "ssh/network_utils.hpp"

#include <ares.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#ifdef _WIN32
#include <mstcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace spacestation::ssh::network
{
namespace
{
struct ResolveState
{
    bool completed = false;
    int status = ARES_ECONNREFUSED;
    std::vector<ResolvedAddress> addresses;
    std::unordered_map<ares_socket_t, unsigned int> sockets;
};

void SocketStateCallback(void* argument, ares_socket_t socket_value, int readable, int writable)
{
    auto& state = *static_cast<ResolveState*>(argument);
    unsigned int events = ARES_FD_EVENT_NONE;
    if (readable) events |= ARES_FD_EVENT_READ;
    if (writable) events |= ARES_FD_EVENT_WRITE;
    if (events == ARES_FD_EVENT_NONE) state.sockets.erase(socket_value);
    else state.sockets[socket_value] = events;
}

void ResolveCallback(void* argument, int status, int, ares_addrinfo* result)
{
    auto& state = *static_cast<ResolveState*>(argument);
    state.status = status;
    if (status == ARES_SUCCESS && result)
    {
        for (auto* node = result->nodes; node; node = node->ai_next)
        {
            if (!node->ai_addr || node->ai_addrlen <= 0 ||
                static_cast<std::size_t>(node->ai_addrlen) > sizeof(sockaddr_storage))
                continue;
            ResolvedAddress address;
            std::memcpy(&address.address, node->ai_addr, static_cast<std::size_t>(node->ai_addrlen));
            address.length = static_cast<std::size_t>(node->ai_addrlen);
            address.family = node->ai_family;
            address.socket_type = node->ai_socktype;
            address.protocol = node->ai_protocol;
            state.addresses.push_back(address);
        }
    }
    if (result) ares_freeaddrinfo(result);
    state.completed = true;
}

struct ChannelDeleter
{
    void operator()(ares_channel_t* channel) const
    {
        if (channel) ares_destroy(channel);
    }
};

bool ConnectInProgress() noexcept
{
#ifdef _WIN32
    const auto error = WSAGetLastError();
    return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAEALREADY;
#else
    return errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EALREADY;
#endif
}

bool WaitForSocketConnect(NativeSocket socket_value,
                          std::stop_token stop_token,
                          std::chrono::steady_clock::time_point attempt_deadline,
                          const char* cancelled_message)
{
    while (true)
    {
        if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
        const auto now = std::chrono::steady_clock::now();
        if (now >= attempt_deadline) return false;
        const auto remaining_ms = static_cast<int>(std::clamp<long long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(attempt_deadline - now).count(), 1LL, 100LL));
#ifdef _WIN32
        fd_set writes;
        fd_set errors;
        FD_ZERO(&writes);
        FD_ZERO(&errors);
        FD_SET(socket_value, &writes);
        FD_SET(socket_value, &errors);
        timeval timeout{0, remaining_ms * 1000};
        const auto selected = select(static_cast<int>(socket_value + 1), nullptr, &writes, &errors, &timeout);
        if (selected == 0) continue;
        if (selected < 0) return false;
#else
        pollfd descriptor{socket_value, POLLOUT, 0};
        const auto polled = poll(&descriptor, 1, remaining_ms);
        if (polled == 0) continue;
        if (polled < 0)
        {
            if (errno == EINTR) continue;
            return false;
        }
#endif
        int socket_error = 0;
#ifdef _WIN32
        int error_length = sizeof(socket_error);
#else
        socklen_t error_length = sizeof(socket_error);
#endif
        if (getsockopt(socket_value, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&socket_error), &error_length) != 0)
            return false;
        return socket_error == 0;
    }
}

struct SocketGuard
{
    NativeSocket value = kInvalidSocket;
    ~SocketGuard() noexcept { CloseSocket(value); }
    NativeSocket Release() noexcept
    {
        const auto fd = value;
        value = kInvalidSocket;
        return fd;
    }
};

bool IsWouldBlock() noexcept
{
#ifdef _WIN32
    const auto error = WSAGetLastError();
    return error == WSAEWOULDBLOCK;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK;
#endif
}

bool WaitForSocketIo(NativeSocket socket_value,
                     bool wait_write,
                     std::stop_token stop_token,
                     std::chrono::steady_clock::time_point deadline,
                     const char* cancelled_message,
                     const char* timeout_message)
{
    while (true)
    {
        if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) throw std::runtime_error(timeout_message);
        const auto remaining_ms = static_cast<int>(std::clamp<long long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count(), 1LL, 100LL));
#ifdef _WIN32
        fd_set reads;
        fd_set writes;
        fd_set errors;
        FD_ZERO(&reads);
        FD_ZERO(&writes);
        FD_ZERO(&errors);
        if (wait_write) FD_SET(socket_value, &writes);
        else FD_SET(socket_value, &reads);
        FD_SET(socket_value, &errors);
        timeval timeout{0, remaining_ms * 1000};
        const auto selected = select(static_cast<int>(socket_value + 1),
                                     wait_write ? nullptr : &reads,
                                     wait_write ? &writes : nullptr,
                                     &errors, &timeout);
        if (selected == 0) continue;
        return selected > 0;
#else
        pollfd descriptor{socket_value, static_cast<short>(wait_write ? POLLOUT : POLLIN), 0};
        const auto polled = poll(&descriptor, 1, remaining_ms);
        if (polled == 0) continue;
        if (polled < 0)
        {
            if (errno == EINTR) continue;
            return false;
        }
        return true;
#endif
    }
}

void SendAllNonBlocking(NativeSocket socket_value,
                        const void* data,
                        std::size_t size,
                        std::stop_token stop_token,
                        std::chrono::steady_clock::time_point deadline,
                        const char* cancelled_message,
                        const char* timeout_message,
                        const char* failure_message)
{
    const auto* cursor = static_cast<const char*>(data);
    std::size_t sent_total = 0;
    while (sent_total < size)
    {
        if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error(timeout_message);
#ifdef _WIN32
        const auto chunk = send(socket_value, cursor + sent_total, static_cast<int>(size - sent_total), 0);
#elif defined(MSG_NOSIGNAL)
        const auto chunk = send(socket_value, cursor + sent_total, size - sent_total, MSG_NOSIGNAL);
#else
        const auto chunk = send(socket_value, cursor + sent_total, size - sent_total, 0);
#endif
        if (chunk > 0)
        {
            sent_total += static_cast<std::size_t>(chunk);
            continue;
        }
        if (chunk < 0)
        {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            if (IsWouldBlock())
            {
                if (!WaitForSocketIo(socket_value, true, stop_token, deadline, cancelled_message, timeout_message))
                    throw std::runtime_error(failure_message);
                continue;
            }
        }
        throw std::runtime_error(failure_message);
    }
}

void RecvExactNonBlocking(NativeSocket socket_value,
                          void* buffer,
                          std::size_t size,
                          std::stop_token stop_token,
                          std::chrono::steady_clock::time_point deadline,
                          const char* cancelled_message,
                          const char* timeout_message,
                          const char* failure_message)
{
    auto* cursor = static_cast<char*>(buffer);
    std::size_t received_total = 0;
    while (received_total < size)
    {
        if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error(timeout_message);
#ifdef _WIN32
        const auto chunk = recv(socket_value, cursor + received_total, static_cast<int>(size - received_total), 0);
#else
        const auto chunk = recv(socket_value, cursor + received_total, size - received_total, 0);
#endif
        if (chunk > 0)
        {
            received_total += static_cast<std::size_t>(chunk);
            continue;
        }
        if (chunk == 0)
        {
            throw std::runtime_error(failure_message);
        }
#ifndef _WIN32
        if (errno == EINTR) continue;
#endif
        if (IsWouldBlock())
        {
            if (!WaitForSocketIo(socket_value, false, stop_token, deadline, cancelled_message, timeout_message))
                throw std::runtime_error(failure_message);
            continue;
        }
        throw std::runtime_error(failure_message);
    }
}

std::string Base64Encode(const std::string& input)
{
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    output.reserve(((input.size() + 2) / 3) * 4);
    std::size_t index = 0;
    while (index + 3 <= input.size())
    {
        const std::uint32_t triple =
            (static_cast<std::uint32_t>(static_cast<unsigned char>(input[index])) << 16) |
            (static_cast<std::uint32_t>(static_cast<unsigned char>(input[index + 1])) << 8) |
            static_cast<std::uint32_t>(static_cast<unsigned char>(input[index + 2]));
        output.push_back(kAlphabet[(triple >> 18) & 0x3F]);
        output.push_back(kAlphabet[(triple >> 12) & 0x3F]);
        output.push_back(kAlphabet[(triple >> 6) & 0x3F]);
        output.push_back(kAlphabet[triple & 0x3F]);
        index += 3;
    }
    const auto remaining = input.size() - index;
    if (remaining == 1)
    {
        const std::uint32_t value = static_cast<std::uint32_t>(static_cast<unsigned char>(input[index])) << 16;
        output.push_back(kAlphabet[(value >> 18) & 0x3F]);
        output.push_back(kAlphabet[(value >> 12) & 0x3F]);
        output.push_back('=');
        output.push_back('=');
    }
    else if (remaining == 2)
    {
        const std::uint32_t value =
            (static_cast<std::uint32_t>(static_cast<unsigned char>(input[index])) << 16) |
            (static_cast<std::uint32_t>(static_cast<unsigned char>(input[index + 1])) << 8);
        output.push_back(kAlphabet[(value >> 18) & 0x3F]);
        output.push_back(kAlphabet[(value >> 12) & 0x3F]);
        output.push_back(kAlphabet[(value >> 6) & 0x3F]);
        output.push_back('=');
    }
    return output;
}

bool ContainsControlChars(const std::string& value) noexcept
{
    return std::any_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch == '\r' || ch == '\n' || ch == '\0';
    });
}

std::string Socks5ErrorDescription(unsigned char code)
{
    switch (code)
    {
        case 0x01: return "代理服务器内部错误";
        case 0x02: return "代理规则禁止连接目标主机";
        case 0x03: return "目标网络不可达";
        case 0x04: return "目标主机不可达";
        case 0x05: return "目标主机拒绝连接";
        case 0x06: return "连接 TTL 超时";
        case 0x07: return "代理不支持 CONNECT 命令";
        case 0x08: return "代理不支持目标地址类型";
        default: return "错误码 " + std::to_string(static_cast<int>(code));
    }
}

void HandshakeSocks5(NativeSocket socket_value,
                     const std::string& target_host,
                     int target_port,
                     const ProxyConfig& proxy,
                     std::stop_token stop_token,
                     std::chrono::steady_clock::time_point deadline,
                     const char* cancelled_message)
{
    const auto* const timeout_msg = "SOCKS5 代理握手超时。";
    const auto* const fail_msg = "SOCKS5 代理握手失败或连接被关闭。";

    const bool has_auth = !proxy.username.empty() || !proxy.password.empty();
    if (has_auth && (proxy.username.size() > 255 || proxy.password.size() > 255))
    {
        throw std::runtime_error("SOCKS5 代理用户名或密码超过 255 字节上限。");
    }

    std::vector<unsigned char> greeting;
    if (has_auth)
    {
        greeting = {0x05, 0x02, 0x00, 0x02};
    }
    else
    {
        greeting = {0x05, 0x01, 0x00};
    }
    SendAllNonBlocking(socket_value, greeting.data(), greeting.size(), stop_token, deadline,
                       cancelled_message, timeout_msg, fail_msg);

    std::array<unsigned char, 2> choice{};
    RecvExactNonBlocking(socket_value, choice.data(), choice.size(), stop_token, deadline,
                         cancelled_message, timeout_msg, fail_msg);
    if (choice[0] != 0x05)
    {
        throw std::runtime_error("代理服务器返回的不是有效的 SOCKS5 协议。");
    }
    if (choice[1] == 0xFF)
    {
        throw std::runtime_error("SOCKS5 代理拒绝了认证方式（可能需要配置用户名和密码）。");
    }
    if (choice[1] == 0x02)
    {
        if (!has_auth)
        {
            throw std::runtime_error("SOCKS5 代理要求用户名和密码认证。");
        }
        std::vector<unsigned char> auth_packet;
        auth_packet.reserve(3 + proxy.username.size() + proxy.password.size());
        auth_packet.push_back(0x01);
        auth_packet.push_back(static_cast<unsigned char>(proxy.username.size()));
        auth_packet.insert(auth_packet.end(), proxy.username.begin(), proxy.username.end());
        auth_packet.push_back(static_cast<unsigned char>(proxy.password.size()));
        auth_packet.insert(auth_packet.end(), proxy.password.begin(), proxy.password.end());
        SendAllNonBlocking(socket_value, auth_packet.data(), auth_packet.size(), stop_token, deadline,
                           cancelled_message, timeout_msg, fail_msg);
        std::array<unsigned char, 2> auth_reply{};
        RecvExactNonBlocking(socket_value, auth_reply.data(), auth_reply.size(), stop_token, deadline,
                             cancelled_message, timeout_msg, fail_msg);
        if (auth_reply[1] != 0x00)
        {
            throw std::runtime_error("SOCKS5 代理用户名或密码认证失败。");
        }
    }
    else if (choice[1] != 0x00)
    {
        throw std::runtime_error("SOCKS5 代理返回了不支持的认证方式。");
    }

    std::vector<unsigned char> request = {0x05, 0x01, 0x00};
    std::string normalized_host = target_host;
    if (normalized_host.size() >= 2 && normalized_host.front() == '[' && normalized_host.back() == ']')
    {
        normalized_host = normalized_host.substr(1, normalized_host.size() - 2);
    }
    in_addr ipv4{};
    in6_addr ipv6{};
    if (inet_pton(AF_INET, normalized_host.c_str(), &ipv4) == 1)
    {
        request.push_back(0x01);
        const auto* bytes = reinterpret_cast<const unsigned char*>(&ipv4);
        request.insert(request.end(), bytes, bytes + 4);
    }
    else if (inet_pton(AF_INET6, normalized_host.c_str(), &ipv6) == 1)
    {
        request.push_back(0x04);
        const auto* bytes = reinterpret_cast<const unsigned char*>(&ipv6);
        request.insert(request.end(), bytes, bytes + 16);
    }
    else
    {
        if (normalized_host.empty() || normalized_host.size() > 255)
        {
            throw std::runtime_error("目标主机地址无效，无法通过 SOCKS5 代理连接。");
        }
        request.push_back(0x03);
        request.push_back(static_cast<unsigned char>(normalized_host.size()));
        request.insert(request.end(), normalized_host.begin(), normalized_host.end());
    }
    const auto port16 = static_cast<std::uint16_t>(std::clamp(target_port, 1, 65535));
    request.push_back(static_cast<unsigned char>((port16 >> 8) & 0xFF));
    request.push_back(static_cast<unsigned char>(port16 & 0xFF));
    SendAllNonBlocking(socket_value, request.data(), request.size(), stop_token, deadline,
                       cancelled_message, timeout_msg, fail_msg);

    std::array<unsigned char, 4> reply_header{};
    RecvExactNonBlocking(socket_value, reply_header.data(), reply_header.size(), stop_token, deadline,
                         cancelled_message, timeout_msg, fail_msg);
    if (reply_header[0] != 0x05)
    {
        throw std::runtime_error("SOCKS5 代理响应格式无效。");
    }
    if (reply_header[1] != 0x00)
    {
        throw std::runtime_error("SOCKS5 代理连接目标失败：" + Socks5ErrorDescription(reply_header[1]) + "。");
    }

    std::size_t trailing_bytes = 2; // BND.PORT
    if (reply_header[3] == 0x01)
    {
        trailing_bytes += 4;
    }
    else if (reply_header[3] == 0x04)
    {
        trailing_bytes += 16;
    }
    else if (reply_header[3] == 0x03)
    {
        unsigned char domain_len = 0;
        RecvExactNonBlocking(socket_value, &domain_len, 1, stop_token, deadline,
                             cancelled_message, timeout_msg, fail_msg);
        trailing_bytes += domain_len;
    }
    else
    {
        throw std::runtime_error("SOCKS5 代理返回了未知的绑定地址类型。");
    }
    std::vector<unsigned char> discard(trailing_bytes);
    RecvExactNonBlocking(socket_value, discard.data(), discard.size(), stop_token, deadline,
                         cancelled_message, timeout_msg, fail_msg);
}

void HandshakeHttpConnect(NativeSocket socket_value,
                          const std::string& target_host,
                          int target_port,
                          const ProxyConfig& proxy,
                          std::stop_token stop_token,
                          std::chrono::steady_clock::time_point deadline,
                          const char* cancelled_message)
{
    const auto* const timeout_msg = "HTTP 代理握手超时。";
    const auto* const fail_msg = "HTTP 代理握手失败或连接被关闭。";

    if (target_host.empty() || ContainsControlChars(target_host) ||
        ContainsControlChars(proxy.username) || ContainsControlChars(proxy.password))
    {
        throw std::runtime_error("HTTP 代理连接参数包含非法字符。");
    }

    std::string formatted_host = target_host;
    if (formatted_host.find(':') != std::string::npos &&
        !(formatted_host.front() == '[' && formatted_host.back() == ']'))
    {
        formatted_host = "[" + formatted_host + "]";
    }
    const auto authority = formatted_host + ":" + std::to_string(std::clamp(target_port, 1, 65535));

    std::string request = "CONNECT " + authority + " HTTP/1.1\r\n"
                          "Host: " + authority + "\r\n"
                          "Proxy-Connection: keep-alive\r\n";
    if (!proxy.username.empty() || !proxy.password.empty())
    {
        request += "Proxy-Authorization: Basic " + Base64Encode(proxy.username + ":" + proxy.password) + "\r\n";
    }
    request += "\r\n";

    SendAllNonBlocking(socket_value, request.data(), request.size(), stop_token, deadline,
                       cancelled_message, timeout_msg, fail_msg);

    // Read 1 byte at a time until "\r\n\r\n" so we never consume bytes from the remote SSH/Telnet banner.
    constexpr std::size_t kMaxHeaderBytes = 16 * 1024;
    std::string response;
    response.reserve(256);
    while (response.size() < 4 || response.compare(response.size() - 4, 4, "\r\n\r\n") != 0)
    {
        if (response.size() >= kMaxHeaderBytes)
        {
            throw std::runtime_error("HTTP 代理响应头过大。");
        }
        char byte = 0;
        RecvExactNonBlocking(socket_value, &byte, 1, stop_token, deadline,
                             cancelled_message, timeout_msg, fail_msg);
        response.push_back(byte);
    }

    const auto line_end = response.find("\r\n");
    const auto status_line = line_end == std::string::npos ? response : response.substr(0, line_end);
    if (status_line.rfind("HTTP/", 0) != 0)
    {
        throw std::runtime_error("HTTP 代理返回了无效的响应状态行。");
    }
    const auto first_space = status_line.find(' ');
    if (first_space == std::string::npos)
    {
        throw std::runtime_error("HTTP 代理响应缺少状态码。");
    }
    std::size_t code_pos = first_space;
    while (code_pos < status_line.size() && status_line[code_pos] == ' ') ++code_pos;
    if (code_pos + 3 > status_line.size() ||
        !std::isdigit(static_cast<unsigned char>(status_line[code_pos])) ||
        !std::isdigit(static_cast<unsigned char>(status_line[code_pos + 1])) ||
        !std::isdigit(static_cast<unsigned char>(status_line[code_pos + 2])))
    {
        throw std::runtime_error("HTTP 代理返回了无效的状态码。");
    }
    const int status_code = std::stoi(status_line.substr(code_pos, 3));
    if (status_code == 200)
    {
        return;
    }
    if (status_code == 407)
    {
        throw std::runtime_error("HTTP 代理需要认证或用户名密码错误（407）。");
    }
    throw std::runtime_error("HTTP 代理建立隧道失败（HTTP " + std::to_string(status_code) + "）。");
}
} // namespace

void CloseSocket(NativeSocket socket_value) noexcept
{
    if (socket_value == kInvalidSocket) return;
#ifdef _WIN32
    closesocket(socket_value);
#else
    close(socket_value);
#endif
}

void SetSocketBlocking(NativeSocket socket_value, bool blocking) noexcept
{
    if (socket_value == kInvalidSocket) return;
#ifdef _WIN32
    u_long enabled = blocking ? 0 : 1;
    ioctlsocket(socket_value, FIONBIO, &enabled);
#else
    const auto flags = fcntl(socket_value, F_GETFL, 0);
    if (flags >= 0)
    {
        const auto updated = blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK);
        fcntl(socket_value, F_SETFL, updated);
    }
#endif
}

void TuneTcpSocket(NativeSocket socket_value) noexcept
{
    if (socket_value == kInvalidSocket) return;
    int enabled = 1;
    setsockopt(socket_value, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&enabled), sizeof(enabled));
    setsockopt(socket_value, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&enabled), sizeof(enabled));
#if defined(SO_NOSIGPIPE)
    setsockopt(socket_value, SOL_SOCKET, SO_NOSIGPIPE, reinterpret_cast<const char*>(&enabled), sizeof(enabled));
#endif
#if defined(_WIN32)
    tcp_keepalive keepalive{};
    keepalive.onoff = 1;
    keepalive.keepalivetime = 30000;
    keepalive.keepaliveinterval = 10000;
    DWORD bytes_returned = 0;
    WSAIoctl(socket_value, SIO_KEEPALIVE_VALS, &keepalive, sizeof(keepalive), nullptr, 0, &bytes_returned, nullptr,
             nullptr);
#else
    int keep_idle = 30;
    int keep_intvl = 10;
    int keep_cnt = 3;
#if defined(__APPLE__) && defined(TCP_KEEPALIVE)
    setsockopt(socket_value, IPPROTO_TCP, TCP_KEEPALIVE, &keep_idle, sizeof(keep_idle));
#elif defined(TCP_KEEPIDLE)
    setsockopt(socket_value, IPPROTO_TCP, TCP_KEEPIDLE, &keep_idle, sizeof(keep_idle));
#endif
#if defined(TCP_KEEPINTVL)
    setsockopt(socket_value, IPPROTO_TCP, TCP_KEEPINTVL, &keep_intvl, sizeof(keep_intvl));
#endif
#if defined(TCP_KEEPCNT)
    setsockopt(socket_value, IPPROTO_TCP, TCP_KEEPCNT, &keep_cnt, sizeof(keep_cnt));
#endif
#endif
}

std::vector<ResolvedAddress> Resolve(const std::string& host,
                                     int port,
                                     std::stop_token stop_token,
                                     std::chrono::steady_clock::time_point deadline,
                                     const char* cancelled_message,
                                     const char* timeout_message,
                                     const char* failure_message)
{
    if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
    if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error(timeout_message);
    static const int initialized = ares_library_init(ARES_LIB_INIT_ALL);
    if (initialized != ARES_SUCCESS) throw std::runtime_error("DNS 解析器初始化失败。");

    ares_channel_t* raw_channel = nullptr;
    ares_options options{};
    options.timeout = 1000;
    options.tries = 2;
    ResolveState state;
    options.sock_state_cb = SocketStateCallback;
    options.sock_state_cb_data = &state;
    if (ares_init_options(&raw_channel, &options,
                          ARES_OPT_TIMEOUTMS | ARES_OPT_TRIES | ARES_OPT_SOCK_STATE_CB) != ARES_SUCCESS)
        throw std::runtime_error("DNS 解析器初始化失败。");
    std::unique_ptr<ares_channel_t, ChannelDeleter> channel(raw_channel);

    ares_addrinfo_hints hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    const auto service = std::to_string(port);
    ares_getaddrinfo(channel.get(), host.c_str(), service.c_str(), &hints, ResolveCallback, &state);

    while (!state.completed)
    {
        if (stop_token.stop_requested())
        {
            ares_cancel(channel.get());
            throw std::runtime_error(cancelled_message);
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            ares_cancel(channel.get());
            throw std::runtime_error(timeout_message);
        }
        timeval maximum_wait{0, 100000};
        timeval wait{};
        const auto* selected_wait = ares_timeout(channel.get(), &maximum_wait, &wait);
        std::vector<ares_fd_events_t> ready;
        if (state.sockets.empty())
        {
            const auto duration = std::chrono::microseconds(selected_wait->tv_sec * 1000000LL + selected_wait->tv_usec);
            std::this_thread::sleep_for(duration);
        }
        else
        {
#ifdef _WIN32
            fd_set reads;
            fd_set writes;
            FD_ZERO(&reads);
            FD_ZERO(&writes);
            int maximum = 0;
            for (const auto& [socket_value, events] : state.sockets)
            {
                if ((events & ARES_FD_EVENT_READ) != 0) FD_SET(socket_value, &reads);
                if ((events & ARES_FD_EVENT_WRITE) != 0) FD_SET(socket_value, &writes);
                maximum = std::max(maximum, static_cast<int>(socket_value));
            }
            const auto selected = select(maximum + 1, &reads, &writes, nullptr, const_cast<timeval*>(selected_wait));
            if (selected > 0)
            {
                for (const auto& [socket_value, events] : state.sockets)
                {
                    unsigned int occurred = ARES_FD_EVENT_NONE;
                    if ((events & ARES_FD_EVENT_READ) != 0 && FD_ISSET(socket_value, &reads)) occurred |= ARES_FD_EVENT_READ;
                    if ((events & ARES_FD_EVENT_WRITE) != 0 && FD_ISSET(socket_value, &writes)) occurred |= ARES_FD_EVENT_WRITE;
                    if (occurred != ARES_FD_EVENT_NONE) ready.push_back({socket_value, occurred});
                }
            }
#else
            std::vector<pollfd> poll_fds;
            poll_fds.reserve(state.sockets.size());
            for (const auto& [socket_value, events] : state.sockets)
            {
                short mask = 0;
                if ((events & ARES_FD_EVENT_READ) != 0) mask |= POLLIN;
                if ((events & ARES_FD_EVENT_WRITE) != 0) mask |= POLLOUT;
                poll_fds.push_back({socket_value, mask, 0});
            }
            const auto timeout_ms = static_cast<int>(
                std::clamp<long long>(selected_wait->tv_sec * 1000LL + (selected_wait->tv_usec + 999LL) / 1000LL, 0LL, 1000LL));
            const auto polled = poll(poll_fds.data(), static_cast<nfds_t>(poll_fds.size()), timeout_ms);
            if (polled > 0)
            {
                for (const auto& entry : poll_fds)
                {
                    unsigned int occurred = ARES_FD_EVENT_NONE;
                    if ((entry.revents & (POLLIN | POLLERR | POLLHUP)) != 0) occurred |= ARES_FD_EVENT_READ;
                    if ((entry.revents & (POLLOUT | POLLERR | POLLHUP)) != 0) occurred |= ARES_FD_EVENT_WRITE;
                    if (occurred != ARES_FD_EVENT_NONE) ready.push_back({entry.fd, occurred});
                }
            }
#endif
        }
        ares_process_fds(channel.get(), ready.data(), ready.size(), ARES_PROCESS_FLAG_NONE);
    }

    if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
    if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error(timeout_message);
    if (state.status != ARES_SUCCESS || state.addresses.empty())
        throw std::runtime_error(std::string(failure_message) + "（" + ares_strerror(state.status) + "）");
    return state.addresses;
}

NativeSocket ConnectTcp(const std::string& host,
                        int port,
                        std::stop_token stop_token,
                        std::chrono::steady_clock::time_point deadline,
                        const char* cancelled_message,
                        const char* dns_timeout_message,
                        const char* dns_failure_message,
                        const char* connect_timeout_message,
                        const char* connect_failure_message)
{
    const auto addresses = Resolve(host, port, stop_token, deadline, cancelled_message, dns_timeout_message, dns_failure_message);
    bool any_timeout = false;
    for (std::size_t index = 0; index < addresses.size(); ++index)
    {
        if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) throw std::runtime_error(connect_timeout_message);

        const auto remaining = deadline - now;
        const auto left = addresses.size() - index;
        auto attempt_deadline = deadline;
        if (left > 1)
        {
            const auto share = std::max(
                std::chrono::steady_clock::duration(std::chrono::seconds(3)),
                remaining / static_cast<std::chrono::steady_clock::rep>(left));
            attempt_deadline = std::min(deadline, now + share);
        }

        const auto& address = addresses[index];
        const auto fd = socket(address.family, address.socket_type, address.protocol);
        if (fd == kInvalidSocket) continue;
        TuneTcpSocket(fd);
        SetSocketBlocking(fd, false);
        if (connect(fd, reinterpret_cast<const sockaddr*>(&address.address), static_cast<int>(address.length)) == 0)
        {
            return fd;
        }
        if (ConnectInProgress())
        {
            if (WaitForSocketConnect(fd, stop_token, attempt_deadline, cancelled_message))
            {
                return fd;
            }
            if (std::chrono::steady_clock::now() >= attempt_deadline)
            {
                any_timeout = true;
            }
        }
        CloseSocket(fd);
    }
    if (stop_token.stop_requested()) throw std::runtime_error(cancelled_message);
    if (any_timeout && std::chrono::steady_clock::now() >= deadline)
    {
        throw std::runtime_error(connect_timeout_message);
    }
    throw std::runtime_error(any_timeout ? connect_timeout_message : connect_failure_message);
}

NativeSocket ConnectTcpViaProxy(const std::string& host,
                                int port,
                                const std::optional<ProxyConfig>& proxy,
                                std::stop_token stop_token,
                                std::chrono::steady_clock::time_point deadline,
                                const char* cancelled_message,
                                const char* dns_timeout_message,
                                const char* dns_failure_message,
                                const char* connect_timeout_message,
                                const char* connect_failure_message)
{
    if (!proxy || !proxy->Enabled())
    {
        return ConnectTcp(host, port, stop_token, deadline, cancelled_message,
                          dns_timeout_message, dns_failure_message,
                          connect_timeout_message, connect_failure_message);
    }

    SocketGuard proxy_socket{ConnectTcp(proxy->host, proxy->port, stop_token, deadline,
                                        cancelled_message,
                                        "代理服务器 DNS 解析超时。",
                                        "无法解析代理服务器地址。",
                                        "代理服务器 TCP 连接超时。",
                                        "无法连接代理服务器。")};

    if (proxy->type == "socks5")
    {
        HandshakeSocks5(proxy_socket.value, host, port, *proxy, stop_token, deadline, cancelled_message);
    }
    else if (proxy->type == "http")
    {
        HandshakeHttpConnect(proxy_socket.value, host, port, *proxy, stop_token, deadline, cancelled_message);
    }
    else
    {
        throw std::runtime_error("不支持的代理协议类型：" + proxy->type);
    }
    return proxy_socket.Release();
}

WakeupPipe::WakeupPipe() noexcept
{
#ifndef _WIN32
    int fds[2]{-1, -1};
    if (pipe(fds) == 0)
    {
        read_fd_ = fds[0];
        write_fd_ = fds[1];
        for (const int fd : fds)
        {
            const int flags = fcntl(fd, F_GETFL, 0);
            if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
            const int fd_flags = fcntl(fd, F_GETFD, 0);
            if (fd_flags >= 0) fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);
        }
    }
#endif
}

WakeupPipe::~WakeupPipe() noexcept
{
#ifndef _WIN32
    if (read_fd_ >= 0) close(read_fd_);
    if (write_fd_ >= 0) close(write_fd_);
    read_fd_ = -1;
    write_fd_ = -1;
#endif
}

void WakeupPipe::Notify() noexcept
{
#ifndef _WIN32
    if (write_fd_ < 0) return;
    const char byte = 1;
    while (write(write_fd_, &byte, 1) < 0 && errno == EINTR) {}
#endif
}

void WakeupPipe::Drain() noexcept
{
#ifndef _WIN32
    if (read_fd_ < 0) return;
    std::array<char, 64> scratch{};
    while (read(read_fd_, scratch.data(), scratch.size()) > 0) {}
#endif
}
} // namespace spacestation::ssh::network
