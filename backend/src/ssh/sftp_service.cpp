#include "ssh/sftp_service.hpp"
#include "logging/logger.hpp"
#include "ssh/network_utils.hpp"

#include <libssh2.h>
#include <libssh2_sftp.h>
#include <openssl/evp.h>
#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace spacestation::ssh
{
namespace
{
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

constexpr std::uint64_t kMaximumSftpDownloadSize = 2ULL * 1024ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaximumSftpUploadSize = 2ULL * 1024ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaximumSftpUploadChunkSize = 8ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaximumConcurrentUploadsPerHost = 2;
constexpr std::size_t kMaxQueuedUploadChunks = 3;
// 16 * MAX_SFTP_OUTGOING_SIZE (30,000 B): keeps high-RTT links saturated while staying well below 2 MiB SSH window.
constexpr std::size_t kSftpWriteWindowSize = 16ULL * 30000ULL;
constexpr std::size_t kSftpDownloadBufferSize = 256ULL * 1024ULL;
constexpr int kMaxUploadReconnectAttempts = 3;

constexpr auto kConnectionTimeout = 15s;
constexpr auto kMetadataOperationTimeout = 30s;
constexpr auto kTransferStallTimeout = 45s;
constexpr auto kUploadInactivityTimeout = 5min;
constexpr auto kHandleCloseTimeout = 5s;
constexpr auto kKeepaliveInterval = 15s;
constexpr auto kPoolIdleTimeout = 12min;
constexpr auto kFinishedTaskRetention = 5min;

struct TransportFailure : public std::runtime_error
{
    long libssh2_code = 0;
    bool retryable = false;

    TransportFailure(const std::string& message, long code, bool can_retry)
        : std::runtime_error(message), libssh2_code(code), retryable(can_retry)
    {
    }
};

TimePoint NewDeadline(std::chrono::seconds timeout = kConnectionTimeout)
{
    return Clock::now() + timeout;
}

void CheckDeadline(std::stop_token stop_token, TimePoint deadline, const char* timeout_message,
                   const char* cancel_message = "SSH 连接已取消。")
{
    if (stop_token.stop_requested()) throw std::runtime_error(cancel_message);
    if (Clock::now() >= deadline)
        throw TransportFailure(timeout_message, LIBSSH2_ERROR_TIMEOUT, true);
}

struct SocketHandle
{
    libssh2_socket_t value = LIBSSH2_INVALID_SOCKET;
    SocketHandle() = default;
    SocketHandle(const SocketHandle&) = delete;
    SocketHandle& operator=(const SocketHandle&) = delete;
    SocketHandle(SocketHandle&& other) noexcept : value(std::exchange(other.value, LIBSSH2_INVALID_SOCKET))
    {
    }
    SocketHandle& operator=(SocketHandle&& other) noexcept
    {
        if (this == &other) return *this;
        Close();
        value = std::exchange(other.value, LIBSSH2_INVALID_SOCKET);
        return *this;
    }
    ~SocketHandle()
    {
        Close();
    }

  private:
    void Close()
    {
        if (value == LIBSSH2_INVALID_SOCKET) return;
#ifdef _WIN32
        closesocket(value);
#else
        close(value);
#endif
        value = LIBSSH2_INVALID_SOCKET;
    }
};

struct SessionDeleter
{
    void operator()(LIBSSH2_SESSION* session) const
    {
        if (session) libssh2_session_free(session);
    }
};

struct ChannelDeleter
{
    void operator()(LIBSSH2_CHANNEL* channel) const
    {
        if (channel) libssh2_channel_free(channel);
    }
};

struct AgentDeleter
{
    void operator()(LIBSSH2_AGENT* agent) const
    {
        if (!agent) return;
        libssh2_agent_disconnect(agent);
        libssh2_agent_free(agent);
    }
};

using SessionPtr = std::unique_ptr<LIBSSH2_SESSION, SessionDeleter>;
using ChannelPtr = std::unique_ptr<LIBSSH2_CHANNEL, ChannelDeleter>;
using AgentPtr = std::unique_ptr<LIBSSH2_AGENT, AgentDeleter>;

struct JumpTransport
{
    LIBSSH2_CHANNEL* channel = nullptr;
    std::vector<char> pending_input;
    std::size_t pending_offset = 0;
};

void WaitRawSocket(libssh2_socket_t socket_value, LIBSSH2_SESSION* session, int timeout_ms = 100);

struct Connection
{
    SocketHandle socket;
    SessionPtr jump_session;
    ChannelPtr jump_channel;
    std::unique_ptr<JumpTransport> jump_transport;
    SessionPtr session;
    LIBSSH2_SFTP* sftp = nullptr;
    TimePoint last_keepalive = Clock::now();

    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&& other) noexcept
        : socket(std::move(other.socket)),
          jump_session(std::move(other.jump_session)),
          jump_channel(std::move(other.jump_channel)),
          jump_transport(std::move(other.jump_transport)),
          session(std::move(other.session)),
          sftp(std::exchange(other.sftp, nullptr)),
          last_keepalive(other.last_keepalive)
    {
    }
    Connection& operator=(Connection&& other) noexcept
    {
        if (this == &other) return *this;
        ShutdownSftp();
        socket = std::move(other.socket);
        jump_session = std::move(other.jump_session);
        jump_channel = std::move(other.jump_channel);
        jump_transport = std::move(other.jump_transport);
        session = std::move(other.session);
        sftp = std::exchange(other.sftp, nullptr);
        last_keepalive = other.last_keepalive;
        return *this;
    }
    ~Connection()
    {
        ShutdownSftp();
    }

    LIBSSH2_SESSION* WaitSession() const noexcept
    {
        return jump_session ? jump_session.get() : session.get();
    }

    bool HasPendingJumpInput() const noexcept
    {
        return jump_transport && jump_transport->pending_offset < jump_transport->pending_input.size();
    }

    void ShutdownSftp() noexcept
    {
        if (!sftp) return;
        const auto deadline = Clock::now() + 1500ms;
        while (Clock::now() < deadline)
        {
            const auto rc = libssh2_sftp_shutdown(sftp);
            if (rc != LIBSSH2_ERROR_EAGAIN)
            {
                sftp = nullptr;
                return;
            }
            if (!HasPendingJumpInput() && socket.value != LIBSSH2_INVALID_SOCKET && WaitSession())
            {
                WaitRawSocket(socket.value, WaitSession(), 50);
            }
        }
        // Force final cleanup with a short blocking timeout so libssh2 releases the struct cleanly.
        if (session)
        {
            libssh2_session_set_timeout(session.get(), 300);
            libssh2_session_set_blocking(session.get(), 1);
        }
        libssh2_sftp_shutdown(sftp);
        sftp = nullptr;
    }
};

void WaitConnection(Connection& connection, int timeout_ms = 100)
{
    if (connection.HasPendingJumpInput()) return;
    auto* const wait_session = connection.WaitSession();
    if (!wait_session || connection.socket.value == LIBSSH2_INVALID_SOCKET) return;
    WaitRawSocket(connection.socket.value, wait_session, timeout_ms);
}

bool MaybeSendKeepalive(Connection& connection)
{
    const auto now = Clock::now();
    if (now - connection.last_keepalive < kKeepaliveInterval) return true;
    connection.last_keepalive = now;
    int seconds_to_next = 0;
    if (connection.jump_session)
    {
        const auto rc = libssh2_keepalive_send(connection.jump_session.get(), &seconds_to_next);
        if (rc < 0 && rc != LIBSSH2_ERROR_EAGAIN) return false;
    }
    if (connection.session)
    {
        const auto rc = libssh2_keepalive_send(connection.session.get(), &seconds_to_next);
        if (rc < 0 && rc != LIBSSH2_ERROR_EAGAIN) return false;
    }
    return true;
}

void CloseSftpHandle(Connection& connection, LIBSSH2_SFTP_HANDLE*& handle,
                     std::chrono::seconds timeout = kHandleCloseTimeout) noexcept
{
    if (!handle) return;
    const auto deadline = Clock::now() + timeout;
    while (Clock::now() < deadline)
    {
        const auto rc = libssh2_sftp_close_handle(handle);
        if (rc != LIBSSH2_ERROR_EAGAIN)
        {
            handle = nullptr;
            return;
        }
        WaitConnection(connection, 50);
    }
    if (connection.session)
    {
        libssh2_session_set_timeout(connection.session.get(), 300);
        libssh2_session_set_blocking(connection.session.get(), 1);
    }
    libssh2_sftp_close_handle(handle);
    handle = nullptr;
    if (connection.session)
    {
        libssh2_session_set_timeout(connection.session.get(), 0);
        libssh2_session_set_blocking(connection.session.get(), 0);
    }
}

class ScopedSftpHandle
{
  public:
    ScopedSftpHandle(Connection& connection, LIBSSH2_SFTP_HANDLE* handle) noexcept
        : connection_(&connection), handle_(handle)
    {
    }
    ScopedSftpHandle(const ScopedSftpHandle&) = delete;
    ScopedSftpHandle& operator=(const ScopedSftpHandle&) = delete;
    ScopedSftpHandle(ScopedSftpHandle&& other) noexcept
        : connection_(other.connection_), handle_(std::exchange(other.handle_, nullptr))
    {
    }
    ScopedSftpHandle& operator=(ScopedSftpHandle&& other) noexcept
    {
        if (this == &other) return *this;
        Close(1s);
        connection_ = other.connection_;
        handle_ = std::exchange(other.handle_, nullptr);
        return *this;
    }
    ~ScopedSftpHandle()
    {
        Close(1s);
    }

    LIBSSH2_SFTP_HANDLE* get() const noexcept
    {
        return handle_;
    }

    explicit operator bool() const noexcept
    {
        return handle_ != nullptr;
    }

    void Close(std::chrono::seconds timeout = kHandleCloseTimeout) noexcept
    {
        if (handle_ && connection_)
        {
            CloseSftpHandle(*connection_, handle_, timeout);
        }
    }

  private:
    Connection* connection_ = nullptr;
    LIBSSH2_SFTP_HANDLE* handle_ = nullptr;
};

ssize_t MapChannelTransportError(ssize_t result) noexcept
{
    if (result == LIBSSH2_ERROR_EAGAIN || result == LIBSSH2_ERROR_TIMEOUT) return -EAGAIN;
    if (result == LIBSSH2_ERROR_SOCKET_DISCONNECT || result == LIBSSH2_ERROR_CHANNEL_CLOSED) return -ECONNRESET;
    return -EIO;
}

LIBSSH2_RECV_FUNC(ChannelReceive)
{
    const auto transport = static_cast<JumpTransport*>(*abstract);
    if (transport->pending_offset < transport->pending_input.size())
    {
        const auto available = transport->pending_input.size() - transport->pending_offset;
        const auto copied = std::min(length, available);
        std::memcpy(buffer, transport->pending_input.data() + transport->pending_offset, copied);
        transport->pending_offset += copied;
        if (transport->pending_offset == transport->pending_input.size())
        {
            transport->pending_input.clear();
            transport->pending_offset = 0;
        }
        return static_cast<ssize_t>(copied);
    }
    const auto result = libssh2_channel_read(transport->channel, static_cast<char*>(buffer), length);
    if (result < 0) return MapChannelTransportError(result);
    return result;
}

LIBSSH2_SEND_FUNC(ChannelSend)
{
    const auto transport = static_cast<JumpTransport*>(*abstract);
    auto result = libssh2_channel_write(transport->channel, static_cast<const char*>(buffer), length);
    if (result >= 0) return result;
    if (result != LIBSSH2_ERROR_EAGAIN && result != LIBSSH2_ERROR_TIMEOUT)
    {
        return MapChannelTransportError(result);
    }

    // A direct-tcpip channel can be write-blocked until the outer SSH session
    // receives a window-adjust/control packet. Pump it here and retain any
    // tunneled target payload for the inner receive callback.
    if (transport->pending_input.size() - transport->pending_offset < 4ULL * 1024ULL * 1024ULL)
    {
        std::array<char, 32768> incoming{};
        const auto received = libssh2_channel_read(transport->channel, incoming.data(), incoming.size());
        if (received > 0)
        {
            transport->pending_input.insert(transport->pending_input.end(), incoming.data(), incoming.data() + received);
            result = libssh2_channel_write(transport->channel, static_cast<const char*>(buffer), length);
            if (result >= 0) return result;
            if (result != LIBSSH2_ERROR_EAGAIN && result != LIBSSH2_ERROR_TIMEOUT)
            {
                return MapChannelTransportError(result);
            }
        }
    }
    return -EAGAIN;
}

void EnsureLibssh2Initialized()
{
    static const int initialized = [] {
#ifdef _WIN32
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return -1;
#endif
        return libssh2_init(0);
    }();
    if (initialized != 0) throw std::runtime_error("SSH 库初始化失败。");
}

void SetSocketBlocking(libssh2_socket_t socket_value, bool blocking)
{
    network::SetSocketBlocking(socket_value, blocking);
}

void TuneSocketOptions(libssh2_socket_t socket_value)
{
    network::TuneTcpSocket(socket_value);
}

std::optional<network::ProxyConfig> LoadProxyConfig(ConfigStore& store, const nlohmann::json& host)
{
    const auto proxy_json = store.LoadSshProxyForHost(host);
    if (!proxy_json) return std::nullopt;
    network::ProxyConfig proxy;
    proxy.type = proxy_json->value("type", "");
    proxy.host = proxy_json->value("host", "");
    proxy.port = proxy_json->value("port", 0);
    proxy.username = proxy_json->value("username", "");
    proxy.password = proxy_json->value("password", "");
    if (!proxy.Enabled()) return std::nullopt;
    return proxy;
}

SocketHandle ConnectSocket(const std::string& host,
                           int port,
                           const std::optional<network::ProxyConfig>& proxy,
                           std::stop_token stop_token,
                           TimePoint deadline)
{
    try
    {
        SocketHandle handle;
        handle.value = network::ConnectTcpViaProxy(host, port, proxy, stop_token, deadline, "SSH 连接已取消。",
                                                   "SSH DNS 解析超时。", "无法解析 SFTP 主机地址。",
                                                   "SSH TCP 连接超时。", "无法连接 SFTP 主机。");
        return handle;
    }
    catch (const std::exception& error)
    {
        if (stop_token.stop_requested()) throw;
        throw TransportFailure(error.what(), LIBSSH2_ERROR_SOCKET_NONE, true);
    }
}

void WaitRawSocket(libssh2_socket_t socket_value, LIBSSH2_SESSION* session, int timeout_ms)
{
    const auto directions = libssh2_session_block_directions(session);
#ifdef _WIN32
    fd_set reads;
    fd_set writes;
    FD_ZERO(&reads);
    FD_ZERO(&writes);
    if ((directions & LIBSSH2_SESSION_BLOCK_INBOUND) != 0) FD_SET(socket_value, &reads);
    if ((directions & LIBSSH2_SESSION_BLOCK_OUTBOUND) != 0) FD_SET(socket_value, &writes);
    if (directions == 0) FD_SET(socket_value, &reads);
    timeval timeout{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    select(static_cast<int>(socket_value + 1), &reads, &writes, nullptr, &timeout);
#else
    pollfd descriptor{socket_value, 0, 0};
    if ((directions & LIBSSH2_SESSION_BLOCK_INBOUND) != 0) descriptor.events |= POLLIN;
    if ((directions & LIBSSH2_SESSION_BLOCK_OUTBOUND) != 0) descriptor.events |= POLLOUT;
    if (descriptor.events == 0) descriptor.events = POLLIN;
    poll(&descriptor, 1, timeout_ms);
#endif
}

std::string SessionError(LIBSSH2_SESSION* session, const char* fallback)
{
    if (!session) return fallback ? std::string(fallback) : std::string();
    char* message = nullptr;
    int length = 0;
    libssh2_session_last_error(session, &message, &length, 0);
    return message && length > 0 ? std::string(message, static_cast<std::size_t>(length))
                                 : (fallback ? std::string(fallback) : std::string());
}

const char* SftpStatusLabel(unsigned long status)
{
    switch (status)
    {
        case LIBSSH2_FX_OK: return "成功";
        case LIBSSH2_FX_EOF: return "已到达文件末尾";
        case LIBSSH2_FX_NO_SUCH_FILE: return "文件或目录不存在";
        case LIBSSH2_FX_PERMISSION_DENIED: return "权限不足";
        case LIBSSH2_FX_FAILURE: return "远端操作失败";
        case LIBSSH2_FX_BAD_MESSAGE: return "SFTP 报文格式错误";
        case LIBSSH2_FX_NO_CONNECTION: return "未建立连接";
        case LIBSSH2_FX_CONNECTION_LOST: return "SFTP 连接已断开";
        case LIBSSH2_FX_OP_UNSUPPORTED: return "远端不支持该操作";
        case LIBSSH2_FX_INVALID_HANDLE: return "无效的远端句柄";
        case LIBSSH2_FX_NO_SUCH_PATH: return "远端路径不存在";
        case LIBSSH2_FX_FILE_ALREADY_EXISTS: return "目标文件已存在";
        case LIBSSH2_FX_WRITE_PROTECT: return "目标处于只读/写保护状态";
        case LIBSSH2_FX_NO_MEDIA: return "远端存储介质不可用";
        case LIBSSH2_FX_NO_SPACE_ON_FILESYSTEM: return "远端磁盘空间不足";
        case LIBSSH2_FX_QUOTA_EXCEEDED: return "超出远端磁盘配额";
        case LIBSSH2_FX_LOCK_CONFLICT: return "远端文件被锁定";
        case LIBSSH2_FX_DIR_NOT_EMPTY: return "目录非空";
        case LIBSSH2_FX_NOT_A_DIRECTORY: return "目标不是目录";
        case LIBSSH2_FX_INVALID_FILENAME: return "文件名无效";
        case LIBSSH2_FX_LINK_LOOP: return "符号链接循环";
        default: return "未知 SFTP 错误";
    }
}

const char* Libssh2ErrorLabel(long code)
{
    switch (code)
    {
        case LIBSSH2_ERROR_TIMEOUT:
        case LIBSSH2_ERROR_SOCKET_TIMEOUT: return "网络传输超时";
        case LIBSSH2_ERROR_SOCKET_SEND: return "网络发送失败";
        case LIBSSH2_ERROR_SOCKET_RECV: return "网络接收失败";
        case LIBSSH2_ERROR_SOCKET_DISCONNECT: return "远端已断开连接";
        case LIBSSH2_ERROR_CHANNEL_CLOSED:
        case LIBSSH2_ERROR_CHANNEL_EOF_SENT: return "SSH 通道已关闭";
        case LIBSSH2_ERROR_CHANNEL_WINDOW_FULL:
        case LIBSSH2_ERROR_CHANNEL_WINDOW_EXCEEDED: return "SSH 通道窗口阻塞";
        case LIBSSH2_ERROR_CHANNEL_FAILURE: return "SSH 通道异常";
        case LIBSSH2_ERROR_PROTO: return "SSH 协议错误";
        case LIBSSH2_ERROR_SFTP_PROTOCOL: return "SFTP 协议错误";
        default: return "SSH 传输错误";
    }
}

bool IsRetryableLibssh2Code(long code)
{
    switch (code)
    {
        case LIBSSH2_ERROR_TIMEOUT:
        case LIBSSH2_ERROR_SOCKET_TIMEOUT:
        case LIBSSH2_ERROR_SOCKET_SEND:
        case LIBSSH2_ERROR_SOCKET_RECV:
        case LIBSSH2_ERROR_SOCKET_DISCONNECT:
        case LIBSSH2_ERROR_CHANNEL_CLOSED:
        case LIBSSH2_ERROR_CHANNEL_EOF_SENT:
        case LIBSSH2_ERROR_CHANNEL_WINDOW_FULL:
        case LIBSSH2_ERROR_CHANNEL_FAILURE:
            return true;
        default:
            return false;
    }
}

TransportFailure MakeSftpFailure(const Connection& connection, long rc, const char* action)
{
    const auto session_errno = connection.session ? libssh2_session_last_errno(connection.session.get()) : 0;
    if (rc == LIBSSH2_ERROR_SFTP_PROTOCOL || session_errno == LIBSSH2_ERROR_SFTP_PROTOCOL)
    {
        const auto fx = connection.sftp ? libssh2_sftp_last_error(connection.sftp) : 0UL;
        const bool retryable = fx == LIBSSH2_FX_CONNECTION_LOST || fx == LIBSSH2_FX_NO_CONNECTION;
        return TransportFailure(std::string(action) + "：" + SftpStatusLabel(fx) + "（SFTP 错误码 " +
                                    std::to_string(fx) + "）。",
                                LIBSSH2_ERROR_SFTP_PROTOCOL, retryable);
    }

    const long effective_code = rc < 0 ? rc : (session_errno < 0 ? session_errno : rc);
    const auto detail = SessionError(connection.session.get(), "");
    std::string message = std::string(action) + "：" + Libssh2ErrorLabel(effective_code) + "（libssh2 " +
                          std::to_string(effective_code);
    if (!detail.empty()) message += "，" + detail;
    message += "）。";
    return TransportFailure(message, effective_code, IsRetryableLibssh2Code(effective_code));
}

template <typename Fn>
auto RunNonBlockingInt(Connection& connection, std::stop_token stop_token, std::chrono::seconds timeout,
                       const char* timeout_message, const char* cancel_message, Fn&& fn)
{
    const auto deadline = NewDeadline(timeout);
    while (true)
    {
        CheckDeadline(stop_token, deadline, timeout_message, cancel_message);
        const auto result = fn();
        if (result != LIBSSH2_ERROR_EAGAIN) return result;
        MaybeSendKeepalive(connection);
        WaitConnection(connection, 100);
    }
}

template <typename Ptr, typename Fn>
Ptr RunNonBlockingPtr(Connection& connection, std::stop_token stop_token, std::chrono::seconds timeout,
                      const char* timeout_message, const char* cancel_message, Fn&& fn)
{
    const auto deadline = NewDeadline(timeout);
    while (true)
    {
        CheckDeadline(stop_token, deadline, timeout_message, cancel_message);
        auto* result = fn();
        if (result != nullptr) return result;
        const auto err = connection.session ? libssh2_session_last_errno(connection.session.get()) : 0;
        if (err != LIBSSH2_ERROR_EAGAIN) return nullptr;
        MaybeSendKeepalive(connection);
        WaitConnection(connection, 100);
    }
}

std::string Fingerprint(LIBSSH2_SESSION* session)
{
    std::size_t length = 0;
    int type = 0;
    const auto* key = libssh2_session_hostkey(session, &length, &type);
    if (!key || length == 0) throw std::runtime_error("无法读取 SFTP 主机公钥。");
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    SHA256(reinterpret_cast<const unsigned char*>(key), length, digest.data());
    std::array<unsigned char, 64> encoded{};
    const auto encoded_length = EVP_EncodeBlock(encoded.data(), digest.data(), digest.size());
    auto value = std::string(reinterpret_cast<const char*>(encoded.data()), encoded_length);
    while (!value.empty() && value.back() == '=') value.pop_back();
    return "SHA256:" + value;
}

std::string NormalizePath(const std::string& value)
{
    std::string rooted = value.empty() ? "/" : value;
    if (rooted.front() != '/') rooted.insert(rooted.begin(), '/');
    auto path = std::filesystem::path(rooted).lexically_normal().generic_string();
    if (path.empty() || path.front() != '/') path.insert(path.begin(), '/');
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    return path;
}

std::string BuildTemporaryUploadPath(const std::string& destination, const std::string& upload_id)
{
    const auto normalized = NormalizePath(destination);
    const std::filesystem::path parsed(normalized);
    const auto parent = parsed.parent_path().generic_string();
    const auto filename = parsed.filename().string();
    std::string tag;
    tag.reserve(8);
    for (unsigned char ch : upload_id)
    {
        if (std::isalnum(ch)) tag.push_back(static_cast<char>(ch));
        if (tag.size() == 8) break;
    }
    if (tag.empty()) tag = "tmp";
    const auto temp_name = "." + filename + ".ss-part-" + tag;
    return parent.empty() || parent == "/" ? "/" + temp_name : parent + "/" + temp_name;
}

nlohmann::json FindHost(ConfigStore& store, const std::string& host_id)
{
    for (const auto& host : store.LoadSshHosts())
    {
        if (host.is_object() && host.value("id", "") == host_id) return host;
    }
    throw std::runtime_error("找不到 SFTP 主机。");
}

thread_local const std::string* g_sftp_kbdint_password = nullptr;
thread_local bool g_sftp_kbdint_attempted = false;

void SftpKeyboardInteractiveCallback(const char* /*name*/,
                                     int /*name_len*/,
                                     const char* /*instruction*/,
                                     int /*instruction_len*/,
                                     int num_prompts,
                                     const LIBSSH2_USERAUTH_KBDINT_PROMPT* /*prompts*/,
                                     LIBSSH2_USERAUTH_KBDINT_RESPONSE* responses,
                                     void** /*abstract*/)
{
    if (!g_sftp_kbdint_password || num_prompts <= 0 || !responses || g_sftp_kbdint_attempted) return;
    g_sftp_kbdint_attempted = true;
    for (int index = 0; index < num_prompts; ++index)
    {
        const auto size = g_sftp_kbdint_password->size();
        auto* copy = static_cast<char*>(std::malloc(size + 1));
        if (!copy) continue;
        std::memcpy(copy, g_sftp_kbdint_password->data(), size);
        copy[size] = '\0';
        responses[index].text = copy;
        responses[index].length = static_cast<unsigned int>(size);
    }
}

void AuthenticateNonBlocking(Connection& connection,
                             LIBSSH2_SESSION* target_session,
                             const std::string& username,
                             const std::optional<nlohmann::json>& credential,
                             bool use_agent,
                             std::stop_token stop_token,
                             TimePoint deadline,
                             const char* fallback)
{
    int result = LIBSSH2_ERROR_AUTHENTICATION_FAILED;
    auto run_auth_step = [&](auto&& fn) -> int {
        while (true)
        {
            CheckDeadline(stop_token, deadline, "SSH 认证超时。");
            const auto rc = fn();
            if (rc != LIBSSH2_ERROR_EAGAIN) return rc;
            WaitConnection(connection, 100);
        }
    };

    if (use_agent)
    {
        AgentPtr agent(libssh2_agent_init(target_session));
        if (!agent ||
            run_auth_step([&] { return libssh2_agent_connect(agent.get()); }) != 0 ||
            run_auth_step([&] { return libssh2_agent_list_identities(agent.get()); }) != 0)
            throw std::runtime_error("无法连接 SSH Agent，请检查 SSH_AUTH_SOCK。");
        libssh2_agent_publickey* identity = nullptr;
        libssh2_agent_publickey* previous = nullptr;
        while (libssh2_agent_get_identity(agent.get(), &identity, previous) == 0)
        {
            result = run_auth_step([&] {
                return libssh2_agent_userauth(agent.get(), username.c_str(), identity);
            });
            if (result == 0) break;
            previous = identity;
        }
    }
    else if (credential && credential->value("method", "") == "privateKey")
    {
        const auto private_key = credential->value("privateKey", "");
        const auto passphrase = credential->value("passphrase", "");
        result = run_auth_step([&] {
            return libssh2_userauth_publickey_frommemory(target_session, username.c_str(), username.size(), nullptr, 0,
                                                         private_key.data(), private_key.size(),
                                                         passphrase.empty() ? nullptr : passphrase.c_str());
        });
    }
    else if (credential)
    {
        const auto password = credential->value("password", "");
        result = run_auth_step([&] {
            return libssh2_userauth_password_ex(target_session, username.c_str(), username.size(), password.c_str(),
                                                password.size(), nullptr);
        });
        if (result != 0 && !password.empty() && !stop_token.stop_requested())
        {
            struct Scope
            {
                explicit Scope(const std::string& pw)
                {
                    g_sftp_kbdint_password = &pw;
                    g_sftp_kbdint_attempted = false;
                }
                ~Scope()
                {
                    g_sftp_kbdint_password = nullptr;
                    g_sftp_kbdint_attempted = false;
                }
            } scope(password);
            result = run_auth_step([&] {
                return libssh2_userauth_keyboard_interactive_ex(target_session, username.c_str(),
                                                                static_cast<unsigned int>(username.size()),
                                                                SftpKeyboardInteractiveCallback);
            });
        }
    }
    if (result != 0) throw std::runtime_error(SessionError(target_session, fallback));
}

Connection OpenConnection(ConfigStore& store, const std::string& host_id, bool initialize_sftp = true,
                          std::stop_token stop_token = {})
{
    EnsureLibssh2Initialized();
    const auto deadline = NewDeadline(kConnectionTimeout);
    const auto host = FindHost(store, host_id);
    std::string target_username;
    const auto credential = store.LoadSshCredentialForHost(host, &target_username);
    const auto use_agent = host.value("useAgent", false);
    if (!credential && !use_agent) throw std::runtime_error("使用 SFTP 前请先为该主机绑定凭据或启用 SSH Agent。");
    if (target_username.empty()) throw std::runtime_error("该主机缺少用户名配置。");

    Connection connection;
    const auto jump_host_id = host.value("jumpHostId", "");
    if (!jump_host_id.empty())
    {
        const auto jump_host = FindHost(store, jump_host_id);
        const auto route_message = "SFTP route: target=" + host_id + " via=" + jump_host_id;
        logI(route_message.c_str());
        const auto jump_fingerprint = jump_host.value("hostKeySha256", "");
        const auto jump_skip_host_key_check = jump_host.value("skipHostKeyCheck", false);
        if (!jump_skip_host_key_check && jump_fingerprint.empty())
            throw std::runtime_error("请先直接连接并信任跳板机主机指纹。");
        std::string jump_username;
        const auto jump_credential = store.LoadSshCredentialForHost(jump_host, &jump_username);
        const auto jump_use_agent = jump_host.value("useAgent", false);
        if (!jump_credential && !jump_use_agent) throw std::runtime_error("请先保存跳板机凭据或启用 SSH Agent。");
        if (jump_username.empty()) throw std::runtime_error("跳板机缺少用户名配置。");

        const auto jump_proxy = LoadProxyConfig(store, jump_host);
        connection.socket = ConnectSocket(jump_host.value("host", ""), std::clamp(jump_host.value("port", 22), 1, 65535),
                                          jump_proxy, stop_token, deadline);
        connection.jump_session.reset(libssh2_session_init());
        if (!connection.jump_session) throw std::runtime_error("无法创建跳板机 SSH 会话。");
        libssh2_session_set_blocking(connection.jump_session.get(), 0);
        libssh2_session_set_timeout(connection.jump_session.get(), 0);
        libssh2_keepalive_config(connection.jump_session.get(), 1, 20);

        while (true)
        {
            CheckDeadline(stop_token, deadline, "跳板机 SSH 握手超时。");
            const auto rc = libssh2_session_handshake(connection.jump_session.get(), connection.socket.value);
            if (rc == 0) break;
            if (rc == LIBSSH2_ERROR_EAGAIN)
            {
                WaitRawSocket(connection.socket.value, connection.jump_session.get(), 100);
                continue;
            }
            throw TransportFailure(SessionError(connection.jump_session.get(), "跳板机 SSH 握手失败。"), rc,
                                   IsRetryableLibssh2Code(rc));
        }

        if (!jump_skip_host_key_check && Fingerprint(connection.jump_session.get()) != jump_fingerprint)
            throw std::runtime_error("跳板机主机指纹已经变化，连接已中止。");

        AuthenticateNonBlocking(connection, connection.jump_session.get(), jump_username,
                                jump_credential, jump_use_agent, stop_token, deadline, "跳板机认证失败。");

        LIBSSH2_CHANNEL* raw_jump_channel = nullptr;
        while (!raw_jump_channel)
        {
            CheckDeadline(stop_token, deadline, "跳板机打开目标隧道超时。");
            raw_jump_channel = libssh2_channel_direct_tcpip(connection.jump_session.get(),
                                                            host.value("host", "").c_str(),
                                                            std::clamp(host.value("port", 22), 1, 65535));
            if (!raw_jump_channel &&
                libssh2_session_last_errno(connection.jump_session.get()) == LIBSSH2_ERROR_EAGAIN)
            {
                WaitRawSocket(connection.socket.value, connection.jump_session.get(), 100);
                continue;
            }
            break;
        }
        connection.jump_channel.reset(raw_jump_channel);
        if (!connection.jump_channel)
            throw TransportFailure(SessionError(connection.jump_session.get(), "跳板机无法打开目标连接。"),
                                   libssh2_session_last_errno(connection.jump_session.get()), true);
        connection.jump_transport = std::make_unique<JumpTransport>();
        connection.jump_transport->channel = connection.jump_channel.get();
    }
    else
    {
        const auto host_proxy = LoadProxyConfig(store, host);
        const auto route_message = host_proxy
                                       ? ("SFTP route: target=" + host_id + " via proxy=" + host_proxy->type + "://" +
                                          host_proxy->host + ":" + std::to_string(host_proxy->port))
                                       : ("SFTP route: target=" + host_id + " direct");
        logI(route_message.c_str());
        connection.socket = ConnectSocket(host.value("host", ""), std::clamp(host.value("port", 22), 1, 65535),
                                          host_proxy, stop_token, deadline);
    }

    connection.session.reset(jump_host_id.empty()
                                 ? libssh2_session_init()
                                 : libssh2_session_init_ex(nullptr, nullptr, nullptr, connection.jump_transport.get()));
    if (!connection.session) throw std::runtime_error("无法创建 SFTP SSH 会话。");
    libssh2_session_set_blocking(connection.session.get(), 0);
    libssh2_session_set_timeout(connection.session.get(), 0);
    libssh2_keepalive_config(connection.session.get(), 1, 20);

    if (connection.jump_channel)
    {
        libssh2_session_callback_set2(connection.session.get(), LIBSSH2_CALLBACK_RECV,
                                      reinterpret_cast<libssh2_cb_generic*>(ChannelReceive));
        libssh2_session_callback_set2(connection.session.get(), LIBSSH2_CALLBACK_SEND,
                                      reinterpret_cast<libssh2_cb_generic*>(ChannelSend));
    }

    while (true)
    {
        CheckDeadline(stop_token, deadline, "SFTP SSH 握手超时。");
        const auto rc = libssh2_session_handshake(connection.session.get(), connection.socket.value);
        if (rc == 0) break;
        if (rc == LIBSSH2_ERROR_EAGAIN)
        {
            WaitConnection(connection, 100);
            continue;
        }
        throw TransportFailure(SessionError(connection.session.get(), "SFTP SSH 握手失败。"), rc,
                               IsRetryableLibssh2Code(rc));
    }

    const auto expected = host.value("hostKeySha256", "");
    const auto skip_host_key_check = host.value("skipHostKeyCheck", false);
    if (!skip_host_key_check && (expected.empty() || expected != Fingerprint(connection.session.get())))
    {
        throw std::runtime_error("SFTP 主机指纹未确认或已经变化。");
    }

    AuthenticateNonBlocking(connection, connection.session.get(), target_username, credential, use_agent,
                            stop_token, deadline, "SFTP SSH 认证失败。");

    if (initialize_sftp)
    {
        while (!connection.sftp)
        {
            CheckDeadline(stop_token, deadline, "SFTP 子系统启动超时。");
            connection.sftp = libssh2_sftp_init(connection.session.get());
            if (!connection.sftp && libssh2_session_last_errno(connection.session.get()) == LIBSSH2_ERROR_EAGAIN)
            {
                WaitConnection(connection, 100);
                continue;
            }
            break;
        }
        if (!connection.sftp)
            throw TransportFailure(SessionError(connection.session.get(), "SFTP 子系统启动失败。"),
                                   libssh2_session_last_errno(connection.session.get()), true);
    }

    connection.last_keepalive = Clock::now();
    return connection;
}

void SetNonBlocking(libssh2_socket_t socket_value)
{
    SetSocketBlocking(socket_value, false);
}

int RenameRemoteNonBlocking(Connection& connection, const std::string& source, const std::string& destination,
                            long flags, std::stop_token stop_token, std::chrono::seconds timeout)
{
    return RunNonBlockingInt(connection, stop_token, timeout, "远程项目重命名超时。", "操作已取消。", [&] {
        return libssh2_sftp_rename_ex(connection.sftp, source.c_str(), static_cast<unsigned int>(source.size()),
                                       destination.c_str(), static_cast<unsigned int>(destination.size()), flags);
    });
}

void UnlinkBestEffort(Connection& connection, const std::string& path) noexcept
{
    try
    {
        const auto deadline = Clock::now() + 3s;
        while (Clock::now() < deadline)
        {
            const auto rc = libssh2_sftp_unlink(connection.sftp, path.c_str());
            if (rc != LIBSSH2_ERROR_EAGAIN) break;
            WaitConnection(connection, 50);
        }
    }
    catch (...)
    {
    }
}

void ReplaceRemoteFileAtomically(Connection& connection, const std::string& temp_path, const std::string& destination,
                                 std::stop_token stop_token)
{
    auto rc = RenameRemoteNonBlocking(connection, temp_path, destination,
                                      LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC, stop_token,
                                      kMetadataOperationTimeout);
    if (rc == 0) return;

    rc = RenameRemoteNonBlocking(connection, temp_path, destination, LIBSSH2_SFTP_RENAME_OVERWRITE, stop_token,
                                 kMetadataOperationTimeout);
    if (rc == 0) return;

    // OpenSSH SFTP v3 servers reject rename onto an existing file when POSIX rename extension is unavailable.
    const auto session_errno = libssh2_session_last_errno(connection.session.get());
    if (rc == LIBSSH2_ERROR_SFTP_PROTOCOL || session_errno == LIBSSH2_ERROR_SFTP_PROTOCOL)
    {
        const auto unlink_rc = RunNonBlockingInt(
            connection, stop_token, kMetadataOperationTimeout, "替换远端目标文件超时。", "上传已取消。",
            [&] { return libssh2_sftp_unlink(connection.sftp, destination.c_str()); });
        if (unlink_rc == 0 ||
            (libssh2_session_last_errno(connection.session.get()) == LIBSSH2_ERROR_SFTP_PROTOCOL &&
             libssh2_sftp_last_error(connection.sftp) == LIBSSH2_FX_NO_SUCH_FILE))
        {
            rc = RenameRemoteNonBlocking(connection, temp_path, destination, 0, stop_token, kMetadataOperationTimeout);
            if (rc == 0) return;
        }
    }
    throw MakeSftpFailure(connection, rc, "远端临时文件提交失败");
}

void SleepInterruptible(std::stop_token stop_token, std::chrono::milliseconds duration)
{
    const auto end = Clock::now() + duration;
    while (!stop_token.stop_requested() && Clock::now() < end)
    {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now());
        std::this_thread::sleep_for(std::min<std::chrono::milliseconds>(remaining, 100ms));
    }
}

struct SpeedMeter
{
    TimePoint window_start = Clock::now();
    std::uint64_t window_bytes = 0;
    double smoothed_bps = 0.0;

    std::uint64_t Record(std::uint64_t delta_bytes)
    {
        const auto now = Clock::now();
        window_bytes += delta_bytes;
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - window_start).count();
        if (elapsed_ms >= 400)
        {
            const double instant_bps = static_cast<double>(window_bytes) * 1000.0 / static_cast<double>(elapsed_ms);
            smoothed_bps = smoothed_bps <= 0.0 ? instant_bps : smoothed_bps * 0.45 + instant_bps * 0.55;
            window_start = now;
            window_bytes = 0;
        }
        return static_cast<std::uint64_t>(smoothed_bps > 0.0 ? smoothed_bps : 0.0);
    }

    std::uint64_t SampleIdle()
    {
        const auto now = Clock::now();
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - window_start).count();
        if (elapsed_ms >= 2000 && window_bytes == 0)
        {
            smoothed_bps *= 0.5;
            if (smoothed_bps < 1024.0) smoothed_bps = 0.0;
            window_start = now;
        }
        return static_cast<std::uint64_t>(smoothed_bps > 0.0 ? smoothed_bps : 0.0);
    }
};

void RelayForward(ConfigStore& store, const std::string& host_id, const std::string& remote_host,
                  int remote_port, libssh2_socket_t client, std::stop_token token)
{
    auto connection = OpenConnection(store, host_id, false, token);
    LIBSSH2_CHANNEL* raw_channel = nullptr;
    const auto channel_deadline = NewDeadline(kConnectionTimeout);
    while (!raw_channel)
    {
        CheckDeadline(token, channel_deadline, "端口转发通道创建超时。");
        raw_channel = libssh2_channel_direct_tcpip(connection.session.get(), remote_host.c_str(), remote_port);
        if (!raw_channel && libssh2_session_last_errno(connection.session.get()) == LIBSSH2_ERROR_EAGAIN)
            WaitConnection(connection, 100);
        else
            break;
    }
    ChannelPtr channel(raw_channel);
    if (!channel) throw std::runtime_error(SessionError(connection.session.get(), "端口转发通道创建失败。"));
    TuneSocketOptions(client);
    SetNonBlocking(client);
    std::array<char, 32768> local_buffer{};
    std::array<char, 32768> remote_buffer{};
    std::string to_remote;
    std::size_t remote_offset = 0;
    std::string to_local;
    std::size_t local_offset = 0;
    bool client_eof = false;
    auto* const wait_session = connection.WaitSession();
    const auto socket_would_block = []() {
#ifdef _WIN32
        const auto err = WSAGetLastError();
        return err == WSAEWOULDBLOCK || err == WSAEINTR;
#else
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
    };
    while (!token.stop_requested() && !libssh2_channel_eof(channel.get()))
    {
        MaybeSendKeepalive(connection);
        bool client_readable = false;
        bool client_writable = false;
        const bool want_client_read = !client_eof && remote_offset == to_remote.size();
        const bool want_client_write = local_offset < to_local.size();
        const auto directions = libssh2_session_block_directions(wait_session);
        const bool want_ssh_write =
            remote_offset < to_remote.size() || (directions & LIBSSH2_SESSION_BLOCK_OUTBOUND) != 0;
#ifdef _WIN32
        fd_set reads;
        fd_set writes;
        FD_ZERO(&reads);
        FD_ZERO(&writes);
        if (want_client_read) FD_SET(client, &reads);
        FD_SET(connection.socket.value, &reads);
        if (want_client_write) FD_SET(client, &writes);
        if (want_ssh_write) FD_SET(connection.socket.value, &writes);
        timeval timeout{0, 100000};
        const auto maximum = static_cast<int>(std::max(client, connection.socket.value) + 1);
        const auto selected = select(maximum, &reads, &writes, nullptr, &timeout);
        if (selected > 0)
        {
            client_readable = want_client_read && FD_ISSET(client, &reads);
            client_writable = want_client_write && FD_ISSET(client, &writes);
        }
#else
        pollfd descriptors[2]{
            {client, static_cast<short>((want_client_read ? POLLIN : 0) | (want_client_write ? POLLOUT : 0)), 0},
            {connection.socket.value, static_cast<short>(POLLIN | (want_ssh_write ? POLLOUT : 0)), 0},
        };
        const auto polled = poll(descriptors, 2, 100);
        if (polled > 0)
        {
            client_readable = want_client_read && (descriptors[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0;
            client_writable = want_client_write && (descriptors[0].revents & (POLLOUT | POLLERR)) != 0;
        }
#endif
        if (client_readable)
        {
#ifdef _WIN32
            const auto count = recv(client, local_buffer.data(), static_cast<int>(local_buffer.size()), 0);
#else
            const auto count = recv(client, local_buffer.data(), local_buffer.size(), 0);
#endif
            if (count == 0)
            {
                client_eof = true;
                libssh2_channel_send_eof(channel.get());
            }
            else if (count < 0)
            {
                if (!socket_would_block()) break;
            }
            else
            {
                to_remote.assign(local_buffer.data(), static_cast<std::size_t>(count));
                remote_offset = 0;
            }
        }
        while (remote_offset < to_remote.size() && !token.stop_requested())
        {
            const auto count = libssh2_channel_write(channel.get(), to_remote.data() + remote_offset,
                                                     to_remote.size() - remote_offset);
            if (count == LIBSSH2_ERROR_EAGAIN) break;
            if (count == 0) return;
            if (count < 0) throw std::runtime_error("端口转发写入远端失败。");
            remote_offset += static_cast<std::size_t>(count);
        }
        if (remote_offset == to_remote.size()) { to_remote.clear(); remote_offset = 0; }
        if (local_offset == to_local.size())
        {
            const auto count = libssh2_channel_read(channel.get(), remote_buffer.data(), remote_buffer.size());
            if (count > 0) { to_local.assign(remote_buffer.data(), static_cast<std::size_t>(count)); local_offset = 0; }
            else if (count < 0 && count != LIBSSH2_ERROR_EAGAIN) throw std::runtime_error("端口转发读取远端失败。");
        }
        if (local_offset < to_local.size() && client_writable)
        {
#ifdef _WIN32
            const auto count = send(client, to_local.data() + local_offset, static_cast<int>(to_local.size() - local_offset), 0);
#else
            const auto count = send(client, to_local.data() + local_offset, to_local.size() - local_offset, 0);
#endif
            if (count > 0) local_offset += static_cast<std::size_t>(count);
            else if (count == 0 || !socket_would_block()) break;
        }
        if (local_offset == to_local.size()) { to_local.clear(); local_offset = 0; }
    }
}
} // namespace

struct SftpService::ForwardStateData
{
    std::string id;
    std::string host_id;
    std::string remote_host;
    int local_port = 0;
    int remote_port = 0;
    std::atomic<bool> running{false};
    std::mutex message_mutex;
    std::string message = "正在启动";
};

struct SftpService::DownloadStateData
{
    std::string id;
    std::string host_id;
    std::string path;
    std::atomic<std::uint64_t> downloaded{0};
    std::atomic<std::uint64_t> total{0};
    std::atomic<std::uint64_t> speed_bps{0};
    std::atomic<bool> finished{false};
    mutable std::mutex state_mutex;
    std::string status = "queued";
    std::string error;
    TimePoint finished_at{};
};

struct SftpService::UploadStateData
{
    struct Chunk
    {
        std::uint64_t offset = 0;
        std::string content;
    };

    std::string id;
    std::string host_id;
    std::string path;
    std::uint64_t total_size = 0;
    std::uint64_t next_offset = 0;
    std::atomic<std::uint64_t> written_bytes{0};
    std::atomic<std::uint64_t> accepted_bytes{0};
    std::atomic<std::uint64_t> speed_bps{0};
    std::atomic<int> retry_count{0};
    std::atomic<bool> finished{false};
    std::atomic<bool> cancelled{false};
    mutable std::mutex mutex;
    std::condition_variable condition;
    std::deque<Chunk> chunks;
    std::string status = "queued";
    std::string error;
    TimePoint finished_at{};
};

struct SftpService::AsyncExecutor
{
    explicit AsyncExecutor(std::size_t thread_count)
    {
        workers_.reserve(thread_count);
        for (std::size_t i = 0; i < thread_count; ++i)
        {
            workers_.emplace_back([this](std::stop_token stop_token) { RunWorker(stop_token); });
        }
    }

    ~AsyncExecutor()
    {
        Shutdown();
    }

    void Submit(std::function<void()> task)
    {
        {
            std::lock_guard lock(mutex_);
            if (stopping_) return;
            queue_.push_back(std::move(task));
        }
        cv_.notify_one();
    }

    void Shutdown()
    {
        {
            std::lock_guard lock(mutex_);
            if (stopping_) return;
            stopping_ = true;
            queue_.clear();
        }
        cv_.notify_all();
        for (auto& worker : workers_) worker.request_stop();
        for (auto& worker : workers_)
            if (worker.joinable()) worker.join();
        workers_.clear();
    }

  private:
    void RunWorker(std::stop_token stop_token)
    {
        while (!stop_token.stop_requested())
        {
            std::function<void()> task;
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock, [&] { return stopping_ || stop_token.stop_requested() || !queue_.empty(); });
                if (stopping_ || stop_token.stop_requested()) return;
                task = std::move(queue_.front());
                queue_.pop_front();
            }
            try
            {
                if (task) task();
            }
            catch (const std::exception& error)
            {
                const auto msg = std::string("SFTP async worker error: ") + error.what();
                logW(msg.c_str());
            }
            catch (...)
            {
                logW("SFTP async worker unknown error");
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> queue_;
    bool stopping_ = false;
    std::vector<std::jthread> workers_;
};

struct SftpService::ConnectionPool
{
    struct Entry
    {
        std::mutex mutex;
        std::unique_ptr<Connection> connection;
        std::uint64_t configuration_revision = 0;
        TimePoint last_used{};
    };

    explicit ConnectionPool(ConfigStore& store, bool initialize_sftp = true)
        : store_(store), initialize_sftp_(initialize_sftp)
    {
        reaper_ = std::jthread([this](std::stop_token stop_token) { RunMaintenance(stop_token); });
    }

    ~ConnectionPool()
    {
        {
            std::lock_guard lock(reaper_mutex_);
            stopping_ = true;
        }
        reaper_cv_.notify_all();
        reaper_.request_stop();
        if (reaper_.joinable()) reaper_.join();
    }

    void Prewarm(const std::string& host_id)
    {
        if (host_id.empty()) return;
        {
            std::lock_guard lock(prewarm_mutex_);
            if (!prewarming_.insert(host_id).second) return;
        }
        struct PrewarmGuard
        {
            ConnectionPool* pool;
            std::string host;
            ~PrewarmGuard()
            {
                std::lock_guard lock(pool->prewarm_mutex_);
                pool->prewarming_.erase(host);
            }
        } guard{this, host_id};

        try
        {
            auto entry = EntryFor(host_id);
            std::unique_lock entry_lock(entry->mutex, std::try_to_lock);
            if (!entry_lock.owns_lock()) return;
            const auto revision = store_.SshConfigRevision();
            const auto now = Clock::now();
            if (entry->connection && entry->configuration_revision == revision &&
                now - entry->last_used < kPoolIdleTimeout)
            {
                return;
            }
            entry->connection = std::make_unique<Connection>(OpenConnection(store_, host_id, initialize_sftp_));
            entry->configuration_revision = revision;
            entry->last_used = Clock::now();
            const auto msg = "SFTP pooled connection prewarmed: host=" + host_id;
            logI(msg.c_str());
        }
        catch (const std::exception& error)
        {
            const auto msg = "SFTP prewarm skipped: host=" + host_id + " reason=" + error.what();
            logD(msg.c_str());
        }
    }

    template <typename Operation>
    auto Use(const std::string& host_id, bool retry_reused_connection, Operation&& operation)
        -> std::invoke_result_t<Operation, Connection&>
    {
        using Result = std::invoke_result_t<Operation, Connection&>;
        auto entry = EntryFor(host_id);
        std::unique_lock entry_lock(entry->mutex);
        const auto revision = store_.SshConfigRevision();
        const auto now = Clock::now();
        if (entry->connection &&
            (entry->configuration_revision != revision || now - entry->last_used >= kPoolIdleTimeout))
        {
            entry->connection.reset();
            entry->configuration_revision = 0;
        }

        for (int attempt = 0; attempt < 2; ++attempt)
        {
            const auto reused = static_cast<bool>(entry->connection);
            if (!entry->connection)
            {
                entry->connection = std::make_unique<Connection>(OpenConnection(store_, host_id, initialize_sftp_));
                entry->configuration_revision = revision;
                const auto opened_message = "SFTP pooled connection opened: host=" + host_id;
                logI(opened_message.c_str());
            }
            try
            {
                if constexpr (std::is_void_v<Result>)
                {
                    std::invoke(std::forward<Operation>(operation), *entry->connection);
                    entry->last_used = Clock::now();
                    return;
                }
                else
                {
                    auto result = std::invoke(std::forward<Operation>(operation), *entry->connection);
                    entry->last_used = Clock::now();
                    return result;
                }
            }
            catch (const TransportFailure& error)
            {
                const bool should_retry = retry_reused_connection && reused && attempt == 0 && error.retryable;
                if (error.retryable || error.libssh2_code != LIBSSH2_ERROR_SFTP_PROTOCOL)
                {
                    entry->connection.reset();
                    entry->configuration_revision = 0;
                }
                entry->last_used = Clock::now();
                if (!should_retry) throw;
                const auto retry_message = "SFTP pooled connection expired, reconnecting: host=" + host_id;
                logI(retry_message.c_str());
            }
            catch (...)
            {
                entry->connection.reset();
                entry->configuration_revision = 0;
                entry->last_used = Clock::now();
                if (!(retry_reused_connection && reused && attempt == 0)) throw;
                const auto retry_message = "SFTP pooled connection expired, reconnecting: host=" + host_id;
                logI(retry_message.c_str());
            }
        }
        throw std::runtime_error("SFTP 连接重试失败。");
    }

  private:
    std::shared_ptr<Entry> EntryFor(const std::string& host_id)
    {
        std::lock_guard lock(entries_mutex_);
        auto& entry = entries_[host_id];
        if (!entry) entry = std::make_shared<Entry>();
        return entry;
    }

    void RunMaintenance(std::stop_token stop_token)
    {
        while (!stop_token.stop_requested())
        {
            {
                std::unique_lock lock(reaper_mutex_);
                reaper_cv_.wait_for(lock, kKeepaliveInterval, [&] { return stopping_ || stop_token.stop_requested(); });
                if (stopping_ || stop_token.stop_requested()) return;
            }

            std::vector<std::pair<std::string, std::shared_ptr<Entry>>> snapshot;
            {
                std::lock_guard lock(entries_mutex_);
                snapshot.reserve(entries_.size());
                for (const auto& [host_id, entry] : entries_) snapshot.emplace_back(host_id, entry);
            }

            const auto revision = store_.SshConfigRevision();
            const auto now = Clock::now();
            for (const auto& [host_id, entry] : snapshot)
            {
                if (stop_token.stop_requested()) return;
                std::unique_lock entry_lock(entry->mutex, std::try_to_lock);
                if (!entry_lock.owns_lock() || !entry->connection) continue;
                if (entry->configuration_revision != revision || now - entry->last_used >= kPoolIdleTimeout)
                {
                    entry->connection.reset();
                    entry->configuration_revision = 0;
                    const auto msg = "SFTP pooled connection closed (idle/config changed): host=" + host_id;
                    logI(msg.c_str());
                    continue;
                }
                if (!MaybeSendKeepalive(*entry->connection))
                {
                    entry->connection.reset();
                    entry->configuration_revision = 0;
                    const auto msg = "SFTP pooled connection keepalive failed, evicted: host=" + host_id;
                    logW(msg.c_str());
                }
            }
        }
    }

    ConfigStore& store_;
    bool initialize_sftp_ = true;
    std::mutex entries_mutex_;
    std::unordered_map<std::string, std::shared_ptr<Entry>> entries_;
    std::mutex prewarm_mutex_;
    std::unordered_set<std::string> prewarming_;
    std::mutex reaper_mutex_;
    std::condition_variable reaper_cv_;
    bool stopping_ = false;
    std::jthread reaper_;
};

SftpService::SftpService(ConfigStore& config_store)
    : config_store_(config_store),
      connection_pool_(std::make_unique<ConnectionPool>(config_store, true)),
      exec_pool_(std::make_unique<ConnectionPool>(config_store, false)),
      async_executor_(std::make_unique<AsyncExecutor>(6))
{
}

SftpService::~SftpService()
{
    if (async_executor_) async_executor_->Shutdown();

    std::unordered_map<std::string, ForwardTask> forwards;
    {
        std::lock_guard lock(forwards_mutex_);
        forwards.swap(forwards_);
    }
    for (auto& [_, task] : forwards) task.thread.request_stop();
    for (auto& [_, task] : forwards)
        if (task.thread.joinable()) task.thread.join();

    std::unordered_map<std::string, DownloadTask> downloads;
    {
        std::lock_guard lock(downloads_mutex_);
        downloads.swap(downloads_);
    }
    for (auto& [_, task] : downloads) task.thread.request_stop();
    for (auto& [_, task] : downloads)
        if (task.thread.joinable()) task.thread.join();

    std::unordered_map<std::string, UploadTask> uploads;
    {
        std::lock_guard lock(uploads_mutex_);
        uploads.swap(uploads_);
    }
    for (auto& [_, task] : uploads)
    {
        task.state->cancelled = true;
        task.thread.request_stop();
        task.state->condition.notify_all();
    }
    for (auto& [_, task] : uploads)
        if (task.thread.joinable()) task.thread.join();

    exec_pool_.reset();
    connection_pool_.reset();
}

void SftpService::RunAsync(std::function<void()> task)
{
    if (async_executor_) async_executor_->Submit(std::move(task));
}

void SftpService::Prewarm(const std::string& host_id)
{
    if (host_id.empty()) return;
    RunAsync([this, host_id] { connection_pool_->Prewarm(host_id); });
}

nlohmann::json SftpService::List(const std::string& host_id, const std::string& path) const
{
    const auto normalized = NormalizePath(path);
    return connection_pool_->Use(host_id, true, [&](Connection& connection) {
        std::stop_token no_stop{};
        auto* raw_dir = RunNonBlockingPtr<LIBSSH2_SFTP_HANDLE*>(
            connection, no_stop, kMetadataOperationTimeout, "远程目录打开超时。", "操作已取消。",
            [&] { return libssh2_sftp_opendir(connection.sftp, normalized.c_str()); });
        ScopedSftpHandle directory(connection, raw_dir);
        if (!directory) throw MakeSftpFailure(connection, libssh2_session_last_errno(connection.session.get()), "远程目录打开失败");

        auto items = nlohmann::json::array();
        std::array<char, 4096> name{};
        LIBSSH2_SFTP_ATTRIBUTES attributes{};
        const auto list_deadline = NewDeadline(kMetadataOperationTimeout);
        while (true)
        {
            CheckDeadline(no_stop, list_deadline, "远程目录读取超时。");
            const auto length = libssh2_sftp_readdir_ex(directory.get(), name.data(), name.size(),
                                                         nullptr, 0, &attributes);
            if (length == LIBSSH2_ERROR_EAGAIN)
            {
                MaybeSendKeepalive(connection);
                WaitConnection(connection, 100);
                continue;
            }
            if (length == 0) break;
            if (length < 0) throw MakeSftpFailure(connection, length, "远程目录读取失败");
            const auto filename = std::string(name.data(), static_cast<std::size_t>(length));
            if (filename == "." || filename == "..") continue;
            const auto permissions = (attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) != 0 ? attributes.permissions : 0;
            const auto type = LIBSSH2_SFTP_S_ISDIR(permissions) ? "directory" :
                              LIBSSH2_SFTP_S_ISLNK(permissions) ? "symlink" : "file";
            items.push_back({
                {"name", filename},
                {"path", normalized == "/" ? "/" + filename : normalized + "/" + filename},
                {"type", type},
                {"size", (attributes.flags & LIBSSH2_SFTP_ATTR_SIZE) != 0 ? attributes.filesize : 0},
                {"modifiedAt", (attributes.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) != 0 ? attributes.mtime : 0},
            });
        }
        directory.Close(kHandleCloseTimeout);

        std::sort(items.begin(), items.end(), [](const auto& left, const auto& right) {
            const auto left_directory = left.value("type", "") == "directory";
            const auto right_directory = right.value("type", "") == "directory";
            return left_directory != right_directory ? left_directory : left.value("name", "") < right.value("name", "");
        });
        const auto parent = normalized == "/" ? "/" : std::filesystem::path(normalized).parent_path().generic_string();
        return nlohmann::json{{"path", normalized}, {"parentPath", parent.empty() ? "/" : parent}, {"items", items}};
    });
}

void SftpService::CreateDirectory(const std::string& host_id, const std::string& path) const
{
    const auto normalized = NormalizePath(path);
    connection_pool_->Use(host_id, true, [&](Connection& connection) {
        const auto rc = RunNonBlockingInt(connection, {}, kMetadataOperationTimeout, "远程目录创建超时。", "操作已取消。",
                                          [&] { return libssh2_sftp_mkdir(connection.sftp, normalized.c_str(), 0755); });
        if (rc != 0) throw MakeSftpFailure(connection, rc, "远程目录创建失败");
    });
}

void SftpService::Remove(const std::string& host_id, const std::string& path, bool directory) const
{
    const auto normalized = NormalizePath(path);
    if (normalized == "/") throw std::runtime_error("不能删除远程根目录。");
    connection_pool_->Use(host_id, true, [&](Connection& connection) {
        const auto rc = RunNonBlockingInt(
            connection, {}, kMetadataOperationTimeout, "远程项目删除超时。", "操作已取消。", [&] {
                return directory ? libssh2_sftp_rmdir(connection.sftp, normalized.c_str())
                                 : libssh2_sftp_unlink(connection.sftp, normalized.c_str());
            });
        if (rc != 0) throw MakeSftpFailure(connection, rc, "远程项目删除失败");
    });
}

void SftpService::Rename(const std::string& host_id, const std::string& from, const std::string& to) const
{
    const auto source = NormalizePath(from);
    const auto destination = NormalizePath(to);
    if (source == "/" || destination == "/") throw std::runtime_error("不能重命名远程根目录。");
    connection_pool_->Use(host_id, true, [&](Connection& connection) {
        auto rc = RenameRemoteNonBlocking(connection, source, destination,
                                          LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC, {},
                                          kMetadataOperationTimeout);
        if (rc != 0)
        {
            rc = RenameRemoteNonBlocking(connection, source, destination, LIBSSH2_SFTP_RENAME_OVERWRITE, {},
                                         kMetadataOperationTimeout);
        }
        if (rc != 0) throw MakeSftpFailure(connection, rc, "远程项目重命名失败");
    });
}

nlohmann::json SftpService::StartUploadChunk(const std::string& upload_id,
                                             const std::string& host_id,
                                             const std::string& path,
                                             std::uint64_t offset,
                                             std::uint64_t total_size,
                                             std::string content)
{
    if (upload_id.empty() || upload_id.size() > 128) throw std::runtime_error("SFTP 上传会话标识无效。");
    if (total_size > kMaximumSftpUploadSize) throw std::runtime_error("SFTP 上传文件不能超过 2 GiB。");
    if (content.size() > kMaximumSftpUploadChunkSize) throw std::runtime_error("SFTP 上传分片不能超过 8 MiB。");
    if (offset > total_size || content.size() > total_size - offset)
        throw std::runtime_error("SFTP 上传分片范围无效。");

    std::vector<UploadTask> expired_uploads;
    std::shared_ptr<UploadStateData> state;
    bool start_worker = false;
    {
        std::lock_guard lock(uploads_mutex_);
        const auto now = Clock::now();
        for (auto it = uploads_.begin(); it != uploads_.end();)
        {
            if (it->second.state->finished.load())
            {
                std::lock_guard state_lock(it->second.state->mutex);
                if (now - it->second.state->finished_at >= kFinishedTaskRetention)
                {
                    expired_uploads.push_back(std::move(it->second));
                    it = uploads_.erase(it);
                    continue;
                }
            }
            ++it;
        }

        const auto existing = uploads_.find(upload_id);
        if (existing != uploads_.end())
        {
            state = existing->second.state;
        }
        else
        {
            if (offset != 0) throw std::runtime_error("SFTP 上传会话已失效，请重新上传文件。");
            const auto active_for_host = std::count_if(uploads_.begin(), uploads_.end(), [&](const auto& item) {
                return item.second.state->host_id == host_id && !item.second.state->finished.load();
            });
            if (active_for_host >= kMaximumConcurrentUploadsPerHost)
                throw std::runtime_error("同一主机最多同时上传 2 个文件，请稍后重试。");

            state = std::make_shared<UploadStateData>();
            state->id = upload_id;
            state->host_id = host_id;
            state->path = NormalizePath(path);
            state->total_size = total_size;
            start_worker = true;
        }
    }

    for (auto& expired : expired_uploads)
    {
        if (expired.thread.joinable()) expired.thread.join();
    }

    const auto normalized_path = NormalizePath(path);
    std::uint64_t accepted_bytes = 0;
    {
        std::lock_guard lock(state->mutex);
        if (state->finished.load())
        {
            throw std::runtime_error(state->error.empty() ? "SFTP 上传会话已结束，请重新上传文件。" : state->error);
        }
        if (state->host_id != host_id || state->path != normalized_path || state->total_size != total_size)
            throw std::runtime_error("SFTP 上传会话参数不一致。");
        if (offset != state->next_offset) throw std::runtime_error("SFTP 上传分片顺序无效。");

        // Never hold the HTTP request open waiting for slow remote SFTP writes;
        // instead signal immediate backpressure so the client retries after a short pause.
        if (!start_worker && state->chunks.size() >= kMaxQueuedUploadChunks)
        {
            return {{"ok", true},
                    {"accepted", false},
                    {"retryAfterMs", 400},
                    {"acceptedBytes", state->accepted_bytes.load()},
                    {"writtenBytes", state->written_bytes.load()},
                    {"totalBytes", total_size}};
        }

        state->next_offset += content.size();
        state->accepted_bytes.store(state->next_offset);
        accepted_bytes = state->next_offset;

        UploadStateData::Chunk chunk;
        chunk.offset = offset;
        chunk.content = std::move(content);
        state->chunks.push_back(std::move(chunk));
    }

    if (start_worker)
    {
        UploadTask task;
        task.state = state;
        task.thread = std::jthread([this, state](std::stop_token stop_token) {
            std::string failure;
            std::string temp_path;
            std::unique_ptr<Connection> connection;
            std::unique_ptr<ScopedSftpHandle> file;
            bool opened_temp_file = false;
            SpeedMeter speed_meter;

            auto set_status = [&](const std::string& status) {
                std::lock_guard lock(state->mutex);
                state->status = status;
            };

            auto open_remote_for_offset = [&](std::uint64_t seek_offset, bool truncate_initial) {
                file.reset();
                connection.reset();
                connection = std::make_unique<Connection>(OpenConnection(config_store_, state->host_id, true, stop_token));
                const unsigned long flags = truncate_initial
                                                ? (LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC)
                                                : (LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT);
                auto* raw_file = RunNonBlockingPtr<LIBSSH2_SFTP_HANDLE*>(
                    *connection, stop_token, kMetadataOperationTimeout, "远程临时文件打开超时。", "上传已取消。",
                    [&] { return libssh2_sftp_open(connection->sftp, temp_path.c_str(), flags, 0600); });
                if (!raw_file)
                {
                    throw MakeSftpFailure(*connection, libssh2_session_last_errno(connection->session.get()),
                                          "远程文件创建失败");
                }
                file = std::make_unique<ScopedSftpHandle>(*connection, raw_file);
                opened_temp_file = true;
                if (!truncate_initial && seek_offset > 0)
                {
                    libssh2_sftp_seek64(file->get(), seek_offset);
                }
            };

            try
            {
                const auto started_message = "SFTP upload session started: host=" + state->host_id +
                                             " upload=" + state->id + " path=" + state->path +
                                             " totalBytes=" + std::to_string(state->total_size);
                logI(started_message.c_str());

                temp_path = BuildTemporaryUploadPath(state->path, state->id);
                set_status("connecting");

                int connect_attempts = 0;
                while (true)
                {
                    try
                    {
                        open_remote_for_offset(0, true);
                        break;
                    }
                    catch (const TransportFailure& error)
                    {
                        if (!error.retryable || stop_token.stop_requested() ||
                            connect_attempts >= kMaxUploadReconnectAttempts)
                            throw;
                        ++connect_attempts;
                        state->retry_count.store(connect_attempts);
                        set_status("retrying");
                        const auto warn_msg = "SFTP upload connect retry " + std::to_string(connect_attempts) +
                                              " host=" + state->host_id + " upload=" + state->id +
                                              " reason=" + error.what();
                        logW(warn_msg.c_str());
                        SleepInterruptible(stop_token, std::chrono::milliseconds(1000 * (1 << (connect_attempts - 1))));
                    }
                }

                set_status("uploading");

                while (!stop_token.stop_requested())
                {
                    UploadStateData::Chunk chunk;
                    {
                        std::unique_lock lock(state->mutex);
                        if (!state->condition.wait_for(lock, kUploadInactivityTimeout, [&] {
                                return !state->chunks.empty() || stop_token.stop_requested();
                            }))
                        {
                            throw std::runtime_error("SFTP 上传会话等待分片超时。");
                        }
                        if (stop_token.stop_requested()) throw std::runtime_error("上传已取消。");
                        chunk = std::move(state->chunks.front());
                        state->chunks.pop_front();
                    }

                    int chunk_retries = 0;
                    while (true)
                    {
                        try
                        {
                            std::size_t chunk_offset = 0;
                            auto last_progress = Clock::now();
                            while (chunk_offset < chunk.content.size() && !stop_token.stop_requested())
                            {
                                const auto remaining = chunk.content.size() - chunk_offset;
                                const auto step = std::min<std::size_t>(remaining, kSftpWriteWindowSize);
                                const auto written = libssh2_sftp_write(file->get(),
                                                                        chunk.content.data() + chunk_offset, step);
                                if (written == LIBSSH2_ERROR_EAGAIN)
                                {
                                    if (Clock::now() - last_progress >= kTransferStallTimeout)
                                    {
                                        throw TransportFailure("远程文件写入长时间无进展（超过 45 秒）。",
                                                               LIBSSH2_ERROR_TIMEOUT, true);
                                    }
                                    state->speed_bps.store(speed_meter.SampleIdle());
                                    MaybeSendKeepalive(*connection);
                                    WaitConnection(*connection, 100);
                                    continue;
                                }
                                if (written <= 0)
                                {
                                    throw MakeSftpFailure(*connection, written, "远程文件写入失败");
                                }
                                chunk_offset += static_cast<std::size_t>(written);
                                last_progress = Clock::now();
                                state->written_bytes.store(chunk.offset + chunk_offset);
                                state->speed_bps.store(speed_meter.Record(static_cast<std::uint64_t>(written)));
                            }
                            if (stop_token.stop_requested()) throw std::runtime_error("上传已取消。");
                            break;
                        }
                        catch (const TransportFailure& error)
                        {
                            if (!error.retryable || stop_token.stop_requested() ||
                                chunk_retries >= kMaxUploadReconnectAttempts)
                                throw;
                            ++chunk_retries;
                            state->retry_count.fetch_add(1);
                            state->speed_bps.store(0);
                            set_status("retrying");
                            const auto warn_msg = "SFTP upload transport retry " + std::to_string(chunk_retries) +
                                                  " host=" + state->host_id + " upload=" + state->id +
                                                  " offset=" + std::to_string(chunk.offset) +
                                                  " reason=" + error.what();
                            logW(warn_msg.c_str());
                            SleepInterruptible(stop_token,
                                               std::chrono::milliseconds(1000 * (1 << (chunk_retries - 1))));
                            if (stop_token.stop_requested()) throw std::runtime_error("上传已取消。");
                            state->written_bytes.store(chunk.offset);
                            open_remote_for_offset(chunk.offset, false);
                            set_status("uploading");
                        }
                    }

                    const auto completed = chunk.offset + chunk.content.size() == state->total_size;
                    if (completed)
                    {
                        set_status("finalizing");
                        LIBSSH2_SFTP_ATTRIBUTES attributes{};
                        const auto stat_rc = RunNonBlockingInt(
                            *connection, stop_token, kMetadataOperationTimeout, "上传完成后远端文件校验超时。",
                            "上传已取消。", [&] { return libssh2_sftp_fstat(file->get(), &attributes); });
                        if (stat_rc != 0)
                        {
                            throw MakeSftpFailure(*connection, stat_rc, "上传完成后远端文件校验失败");
                        }
                        if ((attributes.flags & LIBSSH2_SFTP_ATTR_SIZE) == 0 ||
                            attributes.filesize != state->total_size)
                        {
                            throw std::runtime_error("上传完成后远端文件大小校验失败。");
                        }
                        file->Close(kHandleCloseTimeout);
                        file.reset();
                        ReplaceRemoteFileAtomically(*connection, temp_path, state->path, stop_token);
                        opened_temp_file = false;
                        state->written_bytes.store(state->total_size);
                        break;
                    }
                }
            }
            catch (const std::exception& error)
            {
                failure = error.what();
            }

            // Best-effort cleanup of remote temporary file on failure/cancel.
            if (opened_temp_file)
            {
                if (file)
                {
                    file->Close(2s);
                    file.reset();
                }
                if (connection && connection->sftp)
                {
                    UnlinkBestEffort(*connection, temp_path);
                }
            }
            file.reset();
            connection.reset();

            {
                std::lock_guard lock(state->mutex);
                state->speed_bps.store(0);
                state->error = failure;
                if (state->cancelled.load())
                {
                    state->status = "cancelled";
                    if (state->error.empty()) state->error = "上传已取消。";
                }
                else
                {
                    state->status = failure.empty() ? "success" : "error";
                }
                state->finished_at = Clock::now();
                state->finished = true;
                state->chunks.clear();
            }

            const auto finished_message = "SFTP upload session finished: host=" + state->host_id +
                                          " upload=" + state->id +
                                          " written=" + std::to_string(state->written_bytes.load()) + "/" +
                                          std::to_string(state->total_size) +
                                          (failure.empty() ? " status=ok" : " error=" + failure);
            if (failure.empty()) logI(finished_message.c_str());
            else if (state->cancelled.load()) logW(finished_message.c_str());
            else logE(finished_message.c_str());
        });

        std::lock_guard lock(uploads_mutex_);
        uploads_.emplace(upload_id, std::move(task));
    }

    state->condition.notify_one();
    return {{"ok", true},
            {"accepted", true},
            {"acceptedBytes", accepted_bytes},
            {"uploadedBytes", accepted_bytes},
            {"writtenBytes", state->written_bytes.load()},
            {"totalBytes", total_size}};
}

nlohmann::json SftpService::UploadState(const std::string& upload_id) const
{
    std::shared_ptr<UploadStateData> state;
    {
        std::lock_guard lock(uploads_mutex_);
        const auto found = uploads_.find(upload_id);
        if (found == uploads_.end()) return {{"found", false}};
        state = found->second.state;
    }
    std::lock_guard lock(state->mutex);
    return {{"found", true},
            {"id", state->id},
            {"status", state->status},
            {"writtenBytes", state->written_bytes.load()},
            {"acceptedBytes", state->accepted_bytes.load()},
            {"totalBytes", state->total_size},
            {"queuedChunks", state->chunks.size()},
            {"maxQueuedChunks", kMaxQueuedUploadChunks},
            {"speedBytesPerSec", state->speed_bps.load()},
            {"retryCount", state->retry_count.load()},
            {"message", state->error}};
}

void SftpService::RemoveUpload(const std::string& upload_id, bool cancel)
{
    UploadTask task;
    bool found_task = false;
    {
        std::lock_guard lock(uploads_mutex_);
        const auto found = uploads_.find(upload_id);
        if (found == uploads_.end()) return;
        if (!cancel && !found->second.state->finished.load())
            throw std::runtime_error("上传任务仍在进行中。");
        task = std::move(found->second);
        uploads_.erase(found);
        found_task = true;
    }
    if (!found_task) return;
    if (cancel)
    {
        task.state->cancelled = true;
        task.thread.request_stop();
        task.state->condition.notify_all();
    }
    if (task.thread.joinable()) task.thread.join();
}

void SftpService::StartDownload(const std::string& download_id,
                                const std::string& host_id,
                                const std::string& path,
                                std::function<bool(std::string_view)> on_chunk,
                                std::function<void(const std::string&)> on_complete)
{
    if (download_id.empty() || download_id.size() > 128) throw std::runtime_error("SFTP 下载任务标识无效。");
    std::vector<DownloadTask> expired_downloads;
    auto state = std::make_shared<DownloadStateData>();
    state->id = download_id;
    state->host_id = host_id;
    state->path = NormalizePath(path);

    {
        std::lock_guard lock(downloads_mutex_);
        const auto now = Clock::now();
        for (auto it = downloads_.begin(); it != downloads_.end();)
        {
            if (it->second.state->finished.load())
            {
                std::lock_guard state_lock(it->second.state->state_mutex);
                if (now - it->second.state->finished_at >= kFinishedTaskRetention)
                {
                    expired_downloads.push_back(std::move(it->second));
                    it = downloads_.erase(it);
                    continue;
                }
            }
            ++it;
        }
        if (downloads_.contains(download_id)) throw std::runtime_error("SFTP 下载任务已经存在。");

        DownloadTask task;
        task.state = state;
        task.thread = std::jthread(
            [this, state, host_id, normalized = state->path, on_chunk = std::move(on_chunk),
             on_complete = std::move(on_complete)](std::stop_token stop_token) mutable {
                std::string error_message;
                SpeedMeter speed_meter;
                try
                {
                    {
                        std::lock_guard lock(state->state_mutex);
                        state->status = "downloading";
                    }
                    auto connection = OpenConnection(config_store_, host_id, true, stop_token);
                    auto* raw_file = RunNonBlockingPtr<LIBSSH2_SFTP_HANDLE*>(
                        connection, stop_token, kMetadataOperationTimeout, "远程文件打开超时。", "下载已取消。",
                        [&] { return libssh2_sftp_open(connection.sftp, normalized.c_str(), LIBSSH2_FXF_READ, 0); });
                    ScopedSftpHandle file(connection, raw_file);
                    if (!file)
                    {
                        throw MakeSftpFailure(connection, libssh2_session_last_errno(connection.session.get()),
                                              "远程文件打开失败");
                    }

                    LIBSSH2_SFTP_ATTRIBUTES attributes{};
                    const auto stat_rc = RunNonBlockingInt(
                        connection, stop_token, kMetadataOperationTimeout, "读取远程文件信息超时。", "下载已取消。",
                        [&] { return libssh2_sftp_fstat(file.get(), &attributes); });
                    if (stat_rc != 0 || (attributes.flags & LIBSSH2_SFTP_ATTR_SIZE) == 0)
                        throw std::runtime_error("无法读取远程文件大小。");

                    state->total = attributes.filesize;
                    if (attributes.filesize > kMaximumSftpDownloadSize)
                        throw std::runtime_error("SFTP 下载文件不能超过 2 GiB。");

                    std::uint64_t downloaded = 0;
                    std::vector<char> buffer(kSftpDownloadBufferSize);
                    auto last_progress = Clock::now();
                    while (!stop_token.stop_requested())
                    {
                        const auto count = libssh2_sftp_read(file.get(), buffer.data(), buffer.size());
                        if (count == LIBSSH2_ERROR_EAGAIN)
                        {
                            if (Clock::now() - last_progress >= kTransferStallTimeout)
                            {
                                throw TransportFailure("远程文件读取长时间无进展（超过 45 秒）。",
                                                       LIBSSH2_ERROR_TIMEOUT, true);
                            }
                            state->speed_bps.store(speed_meter.SampleIdle());
                            MaybeSendKeepalive(connection);
                            WaitConnection(connection, 100);
                            continue;
                        }
                        if (count == 0) break;
                        if (count < 0) throw MakeSftpFailure(connection, count, "远程文件读取失败");
                        last_progress = Clock::now();
                        downloaded += static_cast<std::uint64_t>(count);
                        if (!on_chunk({buffer.data(), static_cast<std::size_t>(count)}))
                            throw std::runtime_error("浏览器已关闭下载连接。");
                        state->downloaded = downloaded;
                        state->speed_bps.store(speed_meter.Record(static_cast<std::uint64_t>(count)));
                    }
                    file.Close(kHandleCloseTimeout);
                    if (!stop_token.stop_requested() && downloaded != attributes.filesize)
                        throw std::runtime_error("下载不完整：远端文件大小与已发送字节数不一致。");
                    if (stop_token.stop_requested()) error_message = "下载已取消。";
                }
                catch (const std::exception& error)
                {
                    error_message = error.what();
                }

                on_complete(error_message);
                {
                    std::lock_guard lock(state->state_mutex);
                    state->speed_bps.store(0);
                    state->error = error_message;
                    state->status = error_message.empty() ? "success" : "error";
                    state->finished_at = Clock::now();
                    state->finished = true;
                }
            });
        downloads_.emplace(download_id, std::move(task));
    }

    for (auto& expired : expired_downloads)
    {
        if (expired.thread.joinable()) expired.thread.join();
    }
}

nlohmann::json SftpService::DownloadState(const std::string& download_id) const
{
    std::shared_ptr<DownloadStateData> state;
    {
        std::lock_guard lock(downloads_mutex_);
        const auto found = downloads_.find(download_id);
        if (found == downloads_.end()) return {{"found", false}};
        state = found->second.state;
    }
    std::lock_guard lock(state->state_mutex);
    return {{"found", true},
            {"id", state->id},
            {"status", state->status},
            {"downloadedBytes", state->downloaded.load()},
            {"totalBytes", state->total.load()},
            {"speedBytesPerSec", state->speed_bps.load()},
            {"message", state->error}};
}

void SftpService::RemoveDownload(const std::string& download_id, bool cancel)
{
    DownloadTask task;
    bool found_task = false;
    {
        std::lock_guard lock(downloads_mutex_);
        const auto found = downloads_.find(download_id);
        if (found == downloads_.end()) return;
        if (!cancel)
        {
            std::lock_guard state_lock(found->second.state->state_mutex);
            if (found->second.state->status != "success" && found->second.state->status != "error")
                throw std::runtime_error("下载任务仍在进行中。");
        }
        task = std::move(found->second);
        downloads_.erase(found);
        found_task = true;
    }
    if (!found_task) return;
    if (cancel) task.thread.request_stop();
    if (task.thread.joinable()) task.thread.join();
}

nlohmann::json SftpService::StartForward(const std::string& host_id, int local_port,
                                         const std::string& remote_host, int remote_port)
{
    if (local_port < 1 || local_port > 65535 || remote_port < 1 || remote_port > 65535 || remote_host.empty())
        throw std::runtime_error("端口转发参数无效。");
    FindHost(config_store_, host_id);
    auto state = std::make_shared<ForwardStateData>();
    state->id = host_id + "-" + std::to_string(local_port) + "-" +
                std::to_string(Clock::now().time_since_epoch().count());
    state->host_id = host_id;
    state->local_port = local_port;
    state->remote_host = remote_host;
    state->remote_port = remote_port;

    ForwardTask task;
    task.state = state;
    task.thread = std::jthread([this, state](std::stop_token token) {
        try
        {
            SocketHandle listener;
            listener.value = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (listener.value == LIBSSH2_INVALID_SOCKET) throw std::runtime_error("无法创建本地监听端口。");
            int reuse = 1;
            setsockopt(listener.value, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(static_cast<std::uint16_t>(state->local_port));
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || listen(listener.value, 8) != 0)
                throw std::runtime_error("本地端口无法监听，可能已被占用。");
            SetNonBlocking(listener.value);
            state->running = true;
            {
                std::lock_guard lock(state->message_mutex);
                state->message = "运行中";
            }
            while (!token.stop_requested())
            {
#ifdef _WIN32
                fd_set reads;
                FD_ZERO(&reads);
                FD_SET(listener.value, &reads);
                timeval timeout{0, 200000};
                if (select(static_cast<int>(listener.value + 1), &reads, nullptr, nullptr, &timeout) <= 0) continue;
#else
                pollfd descriptor{listener.value, POLLIN, 0};
                if (poll(&descriptor, 1, 200) <= 0) continue;
#endif
                SocketHandle client;
                client.value = accept(listener.value, nullptr, nullptr);
                if (client.value == LIBSSH2_INVALID_SOCKET) continue;
                try
                {
                    RelayForward(config_store_, state->host_id, state->remote_host, state->remote_port,
                                 client.value, token);
                }
                catch (const std::exception& relay_error)
                {
                    const auto log_message = "SSH port-forward relay error (" + state->id + "): " + relay_error.what();
                    logW(log_message.c_str());
                }
            }
        }
        catch (const std::exception& error)
        {
            std::lock_guard lock(state->message_mutex);
            state->message = error.what();
        }
        state->running = false;
    });

    const auto id = state->id;
    {
        std::lock_guard lock(forwards_mutex_);
        forwards_.emplace(id, std::move(task));
    }
    return {{"id", id}};
}

void SftpService::StopForward(const std::string& id)
{
    ForwardTask task;
    bool found_task = false;
    {
        std::lock_guard lock(forwards_mutex_);
        const auto found = forwards_.find(id);
        if (found == forwards_.end()) return;
        task = std::move(found->second);
        forwards_.erase(found);
        found_task = true;
    }
    if (!found_task) return;
    task.thread.request_stop();
    if (task.thread.joinable()) task.thread.join();
}

nlohmann::json SftpService::ForwardState() const
{
    auto items = nlohmann::json::array();
    std::lock_guard lock(forwards_mutex_);
    for (const auto& [id, task] : forwards_)
    {
        const auto& state = task.state;
        std::string status;
        {
            std::lock_guard message_lock(state->message_mutex);
            status = state->message;
        }
        items.push_back({{"id", id},
                         {"hostId", state->host_id},
                         {"localPort", state->local_port},
                         {"remoteHost", state->remote_host},
                         {"remotePort", state->remote_port},
                         {"running", state->running.load()},
                         {"message", status}});
    }
    return {{"forwards", items}};
}

SftpService::ExecResult SftpService::ExecCommand(const std::string& host_id,
                                                 const std::string& command,
                                                 int timeout_seconds) const
{
    constexpr std::size_t kMaxOutputBytes = 2ULL * 1024ULL * 1024ULL;
    const auto timeout = std::chrono::seconds(std::clamp(timeout_seconds, 3, 60));

    return exec_pool_->Use(host_id, true, [&](Connection& connection) {
        std::stop_token no_stop{};
        auto* raw_channel = RunNonBlockingPtr<LIBSSH2_CHANNEL*>(
            connection, no_stop, timeout, "打开 SSH 执行通道超时。", "操作已取消。",
            [&] { return libssh2_channel_open_session(connection.session.get()); });
        ChannelPtr channel(raw_channel);
        if (!channel)
        {
            throw MakeSftpFailure(connection, libssh2_session_last_errno(connection.session.get()), "打开 SSH 执行通道失败");
        }

        const auto exec_rc = RunNonBlockingInt(
            connection, no_stop, timeout, "执行远程命令超时。", "操作已取消。",
            [&] { return libssh2_channel_exec(channel.get(), command.c_str()); });
        if (exec_rc != 0)
        {
            throw MakeSftpFailure(connection, exec_rc, "执行远程命令失败");
        }

        ExecResult result;
        std::array<char, 8192> buffer{};
        const auto deadline = NewDeadline(timeout);
        while (true)
        {
            CheckDeadline(no_stop, deadline, "读取远程命令输出超时。");
            bool progressed = false;

            const auto out_rc = libssh2_channel_read_ex(channel.get(), 0, buffer.data(), buffer.size());
            if (out_rc > 0)
            {
                progressed = true;
                if (result.stdout_text.size() < kMaxOutputBytes)
                {
                    const auto take = std::min<std::size_t>(static_cast<std::size_t>(out_rc),
                                                            kMaxOutputBytes - result.stdout_text.size());
                    result.stdout_text.append(buffer.data(), take);
                }
            }
            else if (out_rc < 0 && out_rc != LIBSSH2_ERROR_EAGAIN)
            {
                throw MakeSftpFailure(connection, out_rc, "读取远程命令输出失败");
            }

            const auto err_rc = libssh2_channel_read_ex(channel.get(), SSH_EXTENDED_DATA_STDERR, buffer.data(), buffer.size());
            if (err_rc > 0)
            {
                progressed = true;
                if (result.stderr_text.size() < kMaxOutputBytes)
                {
                    const auto take = std::min<std::size_t>(static_cast<std::size_t>(err_rc),
                                                            kMaxOutputBytes - result.stderr_text.size());
                    result.stderr_text.append(buffer.data(), take);
                }
            }
            else if (err_rc < 0 && err_rc != LIBSSH2_ERROR_EAGAIN)
            {
                throw MakeSftpFailure(connection, err_rc, "读取远程错误输出失败");
            }

            if (libssh2_channel_eof(channel.get()) == 1 && out_rc <= 0 && err_rc <= 0)
            {
                break;
            }
            if (!progressed)
            {
                MaybeSendKeepalive(connection);
                WaitConnection(connection, 50);
            }
        }

        const auto close_deadline = NewDeadline(kHandleCloseTimeout);
        while (Clock::now() < close_deadline)
        {
            const auto close_rc = libssh2_channel_close(channel.get());
            if (close_rc == 0) break;
            if (close_rc != LIBSSH2_ERROR_EAGAIN) break;
            WaitConnection(connection, 30);
        }
        result.exit_code = libssh2_channel_get_exit_status(channel.get());
        return result;
    });
}
} // namespace spacestation::ssh
