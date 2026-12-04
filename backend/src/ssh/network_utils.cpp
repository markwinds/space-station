#include "ssh/network_utils.hpp"

#include <ares.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#ifdef _WIN32
#include <mstcpip.h>
#else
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
