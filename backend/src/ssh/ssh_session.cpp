#include "ssh/ssh_session.hpp"
#include "ssh/network_utils.hpp"

#include "logging/logger.hpp"
#include "plugins/terminal_plugin_service.hpp"

#include <libssh2.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace spacestation::ssh
{
namespace
{
using namespace std::chrono_literals;
using Deadline = std::chrono::steady_clock::time_point;
constexpr auto kConnectionTimeout = 15s;
constexpr std::size_t kDetachedOutputBufferBytes = 4ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaxPendingCommandBytes = 8ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaxJumpPendingInputBytes = 4ULL * 1024ULL * 1024ULL;
constexpr std::array<char, 4> kOutputFrameMagic{'S', 'S', 'O', '1'};

void WipeString(std::string& value) noexcept
{
    if (!value.empty())
    {
        OPENSSL_cleanse(value.data(), value.size());
        value.clear();
    }
}

struct SecretGuard
{
    SshConnectOptions& options;
    ~SecretGuard() noexcept
    {
        WipeString(options.password);
        WipeString(options.private_key);
        WipeString(options.passphrase);
    }
};

std::string NextPluginSessionId(const std::string& host_id)
{
    static std::atomic<std::uint64_t> counter{0};
    return "ssh:" + host_id + ":" +
           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
           std::to_string(++counter);
}

Deadline NewDeadline()
{
    return std::chrono::steady_clock::now() + kConnectionTimeout;
}

void CheckConnectionDeadline(std::stop_token stop_token, Deadline deadline, const char* timeout_message)
{
    if (stop_token.stop_requested()) throw std::runtime_error("SSH 连接已取消。");
    if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error(timeout_message);
}

struct SocketHandle
{
    libssh2_socket_t value = LIBSSH2_INVALID_SOCKET;

    SocketHandle() = default;
    explicit SocketHandle(libssh2_socket_t fd) noexcept : value(fd) {}
    SocketHandle(const SocketHandle&) = delete;
    SocketHandle& operator=(const SocketHandle&) = delete;
    SocketHandle(SocketHandle&& other) noexcept : value(std::exchange(other.value, LIBSSH2_INVALID_SOCKET)) {}
    SocketHandle& operator=(SocketHandle&& other) noexcept
    {
        if (this != &other)
        {
            network::CloseSocket(value);
            value = std::exchange(other.value, LIBSSH2_INVALID_SOCKET);
        }
        return *this;
    }
    ~SocketHandle()
    {
        network::CloseSocket(value);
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

struct JumpTransport
{
    LIBSSH2_CHANNEL* channel = nullptr;
    std::vector<char> pending_input;
    std::size_t pending_offset = 0;

    bool HasPendingInput() const noexcept
    {
        return pending_offset < pending_input.size();
    }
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
    if (transport->HasPendingInput())
    {
        const auto available = transport->pending_input.size() - transport->pending_offset;
        const auto count = std::min(length, available);
        std::memcpy(buffer, transport->pending_input.data() + transport->pending_offset, count);
        transport->pending_offset += count;
        if (transport->pending_offset == transport->pending_input.size())
        {
            transport->pending_input.clear();
            transport->pending_offset = 0;
        }
        return static_cast<ssize_t>(count);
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
    if (transport->pending_input.size() - transport->pending_offset < kMaxJumpPendingInputBytes)
    {
        std::array<char, 32768> incoming{};
        const auto received = libssh2_channel_read(transport->channel, incoming.data(), incoming.size());
        if (received > 0)
        {
            if (transport->pending_offset > 0 && transport->pending_offset == transport->pending_input.size())
            {
                transport->pending_input.clear();
                transport->pending_offset = 0;
            }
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

void WaitSocket(libssh2_socket_t socket,
                LIBSSH2_SESSION* session,
                const JumpTransport* jump_transport = nullptr,
                network::WakeupPipe* wakeup = nullptr,
                int timeout_ms = 100,
                bool force_wait_outbound = false)
{
    if (jump_transport && jump_transport->HasPendingInput()) return;
    const auto directions = libssh2_session_block_directions(session);
#ifdef _WIN32
    (void)wakeup;
    timeval timeout{};
    timeout.tv_sec = timeout_ms / 1000;
    timeout.tv_usec = (timeout_ms % 1000) * 1000;
    fd_set read_set;
    fd_set write_set;
    FD_ZERO(&read_set);
    FD_ZERO(&write_set);
    FD_SET(socket, &read_set);
    if (force_wait_outbound || (directions & LIBSSH2_SESSION_BLOCK_OUTBOUND) != 0)
    {
        FD_SET(socket, &write_set);
    }
    select(static_cast<int>(socket + 1), &read_set, &write_set, nullptr, &timeout);
#else
    short socket_events = POLLIN;
    if (force_wait_outbound || (directions & LIBSSH2_SESSION_BLOCK_OUTBOUND) != 0)
    {
        socket_events |= POLLOUT;
    }
    if (wakeup && wakeup->Valid())
    {
        pollfd descriptors[2]{{socket, socket_events, 0}, {wakeup->ReadFd(), POLLIN, 0}};
        const auto polled = poll(descriptors, 2, timeout_ms);
        if (polled > 0 && (descriptors[1].revents & POLLIN) != 0)
        {
            wakeup->Drain();
        }
    }
    else
    {
        pollfd descriptor{socket, socket_events, 0};
        poll(&descriptor, 1, timeout_ms);
    }
#endif
}

template <typename Operation>
int Retry(libssh2_socket_t socket, LIBSSH2_SESSION* wait_session, const JumpTransport* jump_transport,
          std::stop_token stop_token, Deadline deadline, const char* timeout_message, Operation&& operation)
{
    int result = LIBSSH2_ERROR_EAGAIN;
    while (!stop_token.stop_requested() && result == LIBSSH2_ERROR_EAGAIN)
    {
        CheckConnectionDeadline(stop_token, deadline, timeout_message);
        result = operation();
        if (result == LIBSSH2_ERROR_EAGAIN)
        {
            WaitSocket(socket, wait_session, jump_transport, nullptr, 100);
        }
    }
    CheckConnectionDeadline(stop_token, deadline, timeout_message);
    return result;
}

std::string LastSessionError(LIBSSH2_SESSION* session, std::string fallback)
{
    char* message = nullptr;
    int length = 0;
    libssh2_session_last_error(session, &message, &length, 0);
    if (message && length > 0) return std::string(message, static_cast<std::size_t>(length));
    return fallback;
}

std::string HostFingerprint(LIBSSH2_SESSION* session)
{
    std::size_t key_length = 0;
    int key_type = 0;
    const auto* key = libssh2_session_hostkey(session, &key_length, &key_type);
    if (!key || key_length == 0) throw std::runtime_error("无法读取 SSH 主机公钥。");
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    SHA256(reinterpret_cast<const unsigned char*>(key), key_length, digest.data());
    std::array<unsigned char, 4 * ((SHA256_DIGEST_LENGTH + 2) / 3) + 1> encoded{};
    const auto encoded_length = EVP_EncodeBlock(encoded.data(), digest.data(), digest.size());
    auto value = std::string(reinterpret_cast<const char*>(encoded.data()), static_cast<std::size_t>(encoded_length));
    while (!value.empty() && value.back() == '=') value.pop_back();
    return "SHA256:" + value;
}

int ClampTerminalSize(int value, int fallback)
{
    return std::clamp(value > 0 ? value : fallback, 2, 1000);
}

thread_local const std::string* g_kbdint_password = nullptr;
thread_local bool g_kbdint_attempted = false;

void KeyboardInteractiveCallback(const char* /*name*/,
                                 int /*name_len*/,
                                 const char* /*instruction*/,
                                 int /*instruction_len*/,
                                 int num_prompts,
                                 const LIBSSH2_USERAUTH_KBDINT_PROMPT* /*prompts*/,
                                 LIBSSH2_USERAUTH_KBDINT_RESPONSE* responses,
                                 void** /*abstract*/)
{
    if (!g_kbdint_password || num_prompts <= 0 || !responses) return;
    if (g_kbdint_attempted) return;
    g_kbdint_attempted = true;
    for (int index = 0; index < num_prompts; ++index)
    {
        const auto size = g_kbdint_password->size();
        auto* copy = static_cast<char*>(std::malloc(size + 1));
        if (!copy) continue;
        std::memcpy(copy, g_kbdint_password->data(), size);
        copy[size] = '\0';
        responses[index].text = copy;
        responses[index].length = static_cast<unsigned int>(size);
    }
}

int Authenticate(LIBSSH2_SESSION* session,
                 LIBSSH2_SESSION* wait_session,
                 const JumpTransport* jump_transport,
                 libssh2_socket_t socket,
                 std::stop_token stop_token,
                 const std::string& username,
                 const std::string& password,
                 const std::string& private_key,
                 const std::string& passphrase,
                 bool use_agent,
                 Deadline deadline)
{
    if (use_agent)
    {
        AgentPtr agent(libssh2_agent_init(session));
        if (!agent ||
            Retry(socket, wait_session, jump_transport, stop_token, deadline, "SSH Agent 连接超时。",
                  [&] { return libssh2_agent_connect(agent.get()); }) != 0 ||
            Retry(socket, wait_session, jump_transport, stop_token, deadline, "SSH Agent 身份读取超时。",
                  [&] { return libssh2_agent_list_identities(agent.get()); }) != 0)
            throw std::runtime_error("无法连接 SSH Agent，请检查 SSH_AUTH_SOCK。");
        libssh2_agent_publickey* identity = nullptr;
        libssh2_agent_publickey* previous = nullptr;
        int result = LIBSSH2_ERROR_AUTHENTICATION_FAILED;
        while (libssh2_agent_get_identity(agent.get(), &identity, previous) == 0)
        {
            CheckConnectionDeadline(stop_token, deadline, "SSH Agent 认证超时。");
            result = Retry(socket, wait_session, jump_transport, stop_token, deadline, "SSH Agent 认证超时。",
                           [&] { return libssh2_agent_userauth(agent.get(), username.c_str(), identity); });
            if (result == 0) break;
            previous = identity;
        }
        return result;
    }
    if (!private_key.empty())
    {
        return Retry(socket, wait_session, jump_transport, stop_token, deadline, "SSH 私钥认证超时。", [&] {
            return libssh2_userauth_publickey_frommemory(
                session, username.c_str(), username.size(), nullptr, 0, private_key.data(), private_key.size(),
                passphrase.empty() ? nullptr : passphrase.c_str());
        });
    }

    const auto password_rc = Retry(socket, wait_session, jump_transport, stop_token, deadline, "SSH 密码认证超时。", [&] {
        return libssh2_userauth_password_ex(session, username.c_str(), static_cast<unsigned int>(username.size()),
                                            password.c_str(), static_cast<unsigned int>(password.size()), nullptr);
    });
    if (password_rc == 0 || password.empty() || stop_token.stop_requested()) return password_rc;

    // Fallback to keyboard-interactive (commonly required by PAM/macOS/BSD SSH servers).
    struct KbdIntScope
    {
        explicit KbdIntScope(const std::string& pw)
        {
            g_kbdint_password = &pw;
            g_kbdint_attempted = false;
        }
        ~KbdIntScope()
        {
            g_kbdint_password = nullptr;
            g_kbdint_attempted = false;
        }
    } kbdint_scope(password);

    return Retry(socket, wait_session, jump_transport, stop_token, deadline, "SSH 交互式认证超时。", [&] {
        return libssh2_userauth_keyboard_interactive_ex(session, username.c_str(),
                                                        static_cast<unsigned int>(username.size()),
                                                        KeyboardInteractiveCallback);
    });
}
} // namespace

SshSession::SshSession(ConfigStore& config_store,
                       drogon::WebSocketConnectionPtr connection,
                       std::string connection_id,
                       plugins::TerminalPluginService* plugin_service)
    : config_store_(config_store),
      plugin_service_(plugin_service),
      connection_(std::move(connection)),
      connection_id_(std::move(connection_id))
{
}

SshSession::~SshSession()
{
    Stop();
}

void SshSession::Start(SshConnectOptions options)
{
    std::string registered_plugin_id;
    {
        std::lock_guard lock(mutex_);
        if (worker_.joinable())
        {
            // Already started.
            return;
        }
        if (plugin_service_)
        {
            plugin_session_id_ = NextPluginSessionId(options.host_id);
            registered_plugin_id = plugin_session_id_;
        }
        stop_source_ = std::stop_source{};
        auto token = stop_source_.get_token();
        worker_ = std::jthread([this, token, options = std::move(options)](std::stop_token) mutable {
            Run(token, std::move(options));
        });
    }
    if (plugin_service_ && !registered_plugin_id.empty())
    {
        plugin_service_->RegisterSession(
            registered_plugin_id, "ssh", options.host_id,
            [weak = weak_from_this()](std::string data) {
                const auto session = weak.lock();
                if (!session) throw std::runtime_error("SSH 会话已经关闭。");
                session->Write(std::move(data));
            });
    }
}

void SshSession::Write(std::string data)
{
    if (data.empty()) return;
    {
        std::lock_guard lock(mutex_);
        if (pending_command_bytes_ + data.size() > kMaxPendingCommandBytes)
        {
            logW("SSH input queue limit reached; dropping excess input");
            return;
        }
        pending_command_bytes_ += data.size();
        commands_.push_back({CommandType::Input, std::move(data)});
    }
    condition_.notify_all();
    wakeup_.Notify();
}

void SshSession::Resize(int columns, int rows)
{
    {
        std::lock_guard lock(mutex_);
        commands_.push_back({CommandType::Resize, {}, ClampTerminalSize(columns, 100), ClampTerminalSize(rows, 30)});
    }
    condition_.notify_all();
    wakeup_.Notify();
}

void SshSession::ConfirmHostKey(bool trusted)
{
    {
        std::lock_guard lock(mutex_);
        trust_answered_ = true;
        host_trusted_ = trusted;
    }
    condition_.notify_all();
    wakeup_.Notify();
}

SshSession::ResumeResult SshSession::Attach(drogon::WebSocketConnectionPtr connection,
                                            std::string connection_id,
                                            std::uint64_t last_sequence,
                                            const nlohmann::json& resumed_event)
{
    drogon::WebSocketConnectionPtr previous;
    ResumeResult result;
    std::vector<BufferedMessage> replay;
    std::lock_guard send_lock(send_mutex_);
    {
        std::lock_guard lock(mutex_);
        previous = connection_.lock();
        const auto latest_sequence = next_output_sequence_ - 1;
        const auto earliest_sequence = output_buffer_.empty() ? next_output_sequence_ : output_buffer_.front().sequence;
        result.latest_sequence = latest_sequence;
        result.earliest_sequence = earliest_sequence;
        result.gap = last_sequence < latest_sequence && last_sequence + 1 < earliest_sequence;

        while (!output_buffer_.empty() && output_buffer_.front().sequence <= last_sequence)
        {
            output_buffer_bytes_ -= output_buffer_.front().data.size();
            output_buffer_.pop_front();
        }

        connection_ = connection;
        connection_id_ = std::move(connection_id);
        detached_at_.reset();
        replay.assign(output_buffer_.begin(), output_buffer_.end());
    }

    if (connection && connection->connected())
    {
        connection->send(resumed_event.dump());
        if (result.gap)
        {
            connection->send(nlohmann::json({{"type", "resume-gap"},
                                             {"earliestSequence", result.earliest_sequence},
                                             {"latestSequence", result.latest_sequence}})
                                 .dump());
        }
        for (const auto& buffered : replay)
        {
            if (!connection->connected()) break;
            connection->send(buffered.data, buffered.type);
            ++result.replayed_messages;
        }
    }

    if (previous && previous != connection && previous->connected())
    {
        previous->shutdown(drogon::CloseCode::kEndpointGone, "SSH session resumed elsewhere");
    }
    return result;
}

bool SshSession::Detach(const std::string& connection_id)
{
    std::lock_guard lock(mutex_);
    if (connection_id_ != connection_id) return false;
    connection_.reset();
    connection_id_.clear();
    detached_at_ = std::chrono::steady_clock::now();
    return true;
}

bool SshSession::IsAttachedTo(const std::string& connection_id) const
{
    std::lock_guard lock(mutex_);
    return !connection_id.empty() && connection_id_ == connection_id && !connection_.expired();
}

bool SshSession::DetachedFor(std::chrono::steady_clock::duration duration) const
{
    std::lock_guard lock(mutex_);
    return detached_at_.has_value() && std::chrono::steady_clock::now() - *detached_at_ >= duration;
}

void SshSession::RequestStop()
{
    {
        std::lock_guard lock(mutex_);
        stop_source_.request_stop();
    }
    condition_.notify_all();
    wakeup_.Notify();
}

void SshSession::UnregisterPluginSession()
{
    std::string session_id;
    {
        std::lock_guard lock(mutex_);
        session_id = std::exchange(plugin_session_id_, {});
    }
    if (plugin_service_ && !session_id.empty())
    {
        plugin_service_->UnregisterSession(session_id);
    }
}

void SshSession::Stop()
{
    RequestStop();
    if (worker_.joinable()) worker_.join();
    UnregisterPluginSession();
}

void SshSession::Run(std::stop_token stop_token, SshConnectOptions options)
{
    SecretGuard secret_guard{options};
    const auto started = std::chrono::steady_clock::now();
    std::string stage = "transport";
    const auto log_stage = [&](const char* next) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - started)
                                 .count();
        const auto message = "SSH connection progress: host=" + options.host_id + " stage=" + next +
                             " elapsedMs=" + std::to_string(elapsed);
        logI(message.c_str());
        stage = next;
    };
    try
    {
        EnsureLibssh2Initialized();
        SendEvent({{"type", "status"}, {"status", "connecting"}, {"message", "正在连接…"}});
        SocketHandle socket;
        SessionPtr jump_session;
        ChannelPtr jump_channel;
        std::string jump_host_name;
        if (!options.jump_host_id.empty())
        {
            nlohmann::json jump_host;
            for (const auto& candidate : config_store_.LoadSshHosts())
                if (candidate.value("id", "") == options.jump_host_id)
                {
                    jump_host = candidate;
                    break;
                }
            if (!jump_host.is_object()) throw std::runtime_error("找不到配置的跳板机。");
            jump_host_name = jump_host.value("name", jump_host.value("host", options.jump_host_id));
            SendEvent({{"type", "status"}, {"status", "connecting"},
                       {"message", "正在连接跳板机 " + jump_host_name + "…"}});
            const auto route_message = "SSH route: target=" + options.host_id + " via=" + options.jump_host_id;
            logI(route_message.c_str());
            const auto jump_fingerprint = jump_host.value("hostKeySha256", "");
            const auto jump_skip_host_key_check = jump_host.value("skipHostKeyCheck", false);
            if (!jump_skip_host_key_check && jump_fingerprint.empty())
                throw std::runtime_error("请先直接连接并信任跳板机主机指纹。");
            std::string jump_username;
            const auto jump_credential = config_store_.LoadSshCredentialForHost(jump_host, &jump_username);
            const auto jump_use_agent = jump_host.value("useAgent", false);
            if (!jump_credential && !jump_use_agent) throw std::runtime_error("请先保存跳板机凭据或启用 SSH Agent。");
            if (jump_username.empty()) throw std::runtime_error("跳板机缺少用户名配置。");
            std::optional<network::ProxyConfig> jump_proxy;
            if (const auto proxy_json = config_store_.LoadSshProxyForHost(jump_host))
            {
                network::ProxyConfig proxy;
                proxy.type = proxy_json->value("type", "");
                proxy.host = proxy_json->value("host", "");
                proxy.port = proxy_json->value("port", 0);
                proxy.username = proxy_json->value("username", "");
                proxy.password = proxy_json->value("password", "");
                if (proxy.Enabled()) jump_proxy = std::move(proxy);
            }
            socket = SocketHandle(network::ConnectTcpViaProxy(jump_host.value("host", ""),
                                                              std::clamp(jump_host.value("port", 22), 1, 65535),
                                                              jump_proxy, stop_token, NewDeadline(), "SSH 连接已取消。",
                                                              "跳板机 DNS 解析超时。", "无法解析跳板机地址。",
                                                              "跳板机 TCP 连接超时。", "无法连接跳板机。"));
            jump_session.reset(libssh2_session_init());
            if (!jump_session) throw std::runtime_error("无法创建跳板机 SSH 会话。");
            libssh2_session_set_blocking(jump_session.get(), 0);
            libssh2_session_set_timeout(jump_session.get(), 0);
            libssh2_keepalive_config(jump_session.get(), 1, 20);
            if (Retry(socket.value, jump_session.get(), nullptr, stop_token, NewDeadline(), "跳板机 SSH 握手超时。",
                      [&] { return libssh2_session_handshake(jump_session.get(), socket.value); }) != 0)
                throw std::runtime_error(LastSessionError(jump_session.get(), "跳板机 SSH 握手失败。"));
            if (!jump_skip_host_key_check && HostFingerprint(jump_session.get()) != jump_fingerprint)
                throw std::runtime_error("跳板机主机指纹已经变化，连接已中止。");

            std::string jump_pw = jump_credential ? jump_credential->value("password", "") : "";
            std::string jump_key = jump_credential ? jump_credential->value("privateKey", "") : "";
            std::string jump_pass = jump_credential ? jump_credential->value("passphrase", "") : "";
            const auto jump_auth_rc =
                Authenticate(jump_session.get(), jump_session.get(), nullptr, socket.value, stop_token,
                             jump_username, jump_pw, jump_key, jump_pass, jump_use_agent,
                             NewDeadline());
            WipeString(jump_pw);
            WipeString(jump_key);
            WipeString(jump_pass);
            if (jump_auth_rc != 0) throw std::runtime_error(LastSessionError(jump_session.get(), "跳板机认证失败。"));

            LIBSSH2_CHANNEL* raw_jump_channel = nullptr;
            const auto jump_channel_deadline = NewDeadline();
            while (!stop_token.stop_requested() && !raw_jump_channel)
            {
                CheckConnectionDeadline(stop_token, jump_channel_deadline, "跳板机打开目标连接超时。");
                raw_jump_channel = libssh2_channel_direct_tcpip(jump_session.get(), options.host.c_str(), options.port);
                if (!raw_jump_channel && libssh2_session_last_errno(jump_session.get()) == LIBSSH2_ERROR_EAGAIN)
                {
                    WaitSocket(socket.value, jump_session.get());
                    continue;
                }
                break;
            }
            jump_channel.reset(raw_jump_channel);
            if (!jump_channel)
                throw std::runtime_error(LastSessionError(jump_session.get(), "跳板机无法打开目标连接。"));
            SendEvent({{"type", "status"}, {"status", "connecting"},
                       {"message", "正在通过 " + jump_host_name + " 连接目标主机…"}});
        }
        else
        {
            const auto route_message = options.proxy && options.proxy->Enabled()
                                           ? ("SSH route: target=" + options.host_id + " via proxy=" +
                                              options.proxy->type + "://" + options.proxy->host + ":" +
                                              std::to_string(options.proxy->port))
                                           : ("SSH route: target=" + options.host_id + " direct");
            logI(route_message.c_str());
            if (options.proxy && options.proxy->Enabled())
            {
                SendEvent({{"type", "status"}, {"status", "connecting"}, {"message", "正在通过代理连接 SSH…"}});
            }
            socket = SocketHandle(network::ConnectTcpViaProxy(options.host, options.port, options.proxy, stop_token,
                                                              NewDeadline(), "SSH 连接已取消。", "SSH DNS 解析超时。",
                                                              "无法解析 SSH 主机地址。", "SSH TCP 连接超时。",
                                                              "无法连接 SSH 主机。"));
            if (options.proxy)
            {
                WipeString(options.proxy->password);
                options.proxy.reset();
            }
        }

        log_stage("handshake");
        std::unique_ptr<JumpTransport> jump_transport;
        if (jump_channel)
        {
            jump_transport = std::make_unique<JumpTransport>();
            jump_transport->channel = jump_channel.get();
        }
        SessionPtr session(options.jump_host_id.empty()
                               ? libssh2_session_init()
                               : libssh2_session_init_ex(nullptr, nullptr, nullptr, jump_transport.get()));
        if (!session) throw std::runtime_error("无法创建 SSH 会话。");
        auto* const wait_session = jump_session ? jump_session.get() : session.get();
        libssh2_session_set_blocking(session.get(), 0);
        libssh2_session_set_timeout(session.get(), 0);
        if (jump_channel)
        {
            libssh2_session_callback_set2(session.get(), LIBSSH2_CALLBACK_RECV,
                                          reinterpret_cast<libssh2_cb_generic*>(ChannelReceive));
            libssh2_session_callback_set2(session.get(), LIBSSH2_CALLBACK_SEND,
                                          reinterpret_cast<libssh2_cb_generic*>(ChannelSend));
        }
        if (Retry(socket.value, wait_session, jump_transport.get(), stop_token, NewDeadline(), "SSH 握手超时。", [&] {
                return libssh2_session_handshake(session.get(), socket.value);
            }) != 0)
        {
            throw std::runtime_error(LastSessionError(session.get(), "SSH 握手失败。"));
        }

        if (!options.skip_host_key_check)
        {
            const auto fingerprint = HostFingerprint(session.get());
            if (!options.expected_fingerprint.empty() && options.expected_fingerprint != fingerprint)
            {
                SendEvent({
                    {"type", "host-key-mismatch"},
                    {"expected", options.expected_fingerprint},
                    {"actual", fingerprint},
                    {"message", "主机密钥已变化，连接已中止。"},
                });
                return;
            }
            if (options.expected_fingerprint.empty())
            {
                log_stage("host-key-confirmation");
                SendEvent({
                    {"type", "host-key"},
                    {"fingerprint", fingerprint},
                    {"host", options.host},
                    {"port", options.port},
                });
                std::unique_lock lock(mutex_);
                condition_.wait(lock, [&] { return trust_answered_ || stop_token.stop_requested(); });
                const bool trusted = host_trusted_;
                lock.unlock();
                if (stop_token.stop_requested() || !trusted)
                {
                    SendEvent({{"type", "status"}, {"status", "closed"}, {"message", "未信任主机密钥。"}});
                    return;
                }
                config_store_.SaveSshHostFingerprint(options.host_id, fingerprint);
            }
        }

        log_stage("authentication");
        SendEvent({{"type", "status"}, {"status", "authenticating"}, {"message", "正在认证…"}});
        const auto auth_result =
            Authenticate(session.get(), wait_session, jump_transport.get(), socket.value, stop_token, options.username,
                         options.password, options.private_key, options.passphrase, options.use_agent, NewDeadline());
        if (auth_result != 0)
        {
            throw std::runtime_error(LastSessionError(session.get(), "SSH 认证失败。"));
        }
        if (options.save_credential)
        {
            try
            {
                const auto saved_credential_id = config_store_.SaveHostSessionCredential(options.host_id, {
                    {"method", options.private_key.empty() ? "password" : "privateKey"},
                    {"password", options.password},
                    {"privateKey", options.private_key},
                    {"passphrase", options.passphrase},
                });
                SendEvent({{"type", "credential-saved"},
                           {"hostId", options.host_id},
                           {"credentialId", saved_credential_id}});
            }
            catch (const std::exception& error)
            {
                const auto log_message = std::string("SSH credential save failed: ") + error.what();
                logE(log_message.c_str());
                SendEvent({{"type", "warning"}, {"message", "SSH 已连接，但凭据保存失败。"}});
            }
        }
        WipeString(options.password);
        WipeString(options.private_key);
        WipeString(options.passphrase);

        LIBSSH2_CHANNEL* raw_channel = nullptr;
        const auto channel_deadline = NewDeadline();
        while (!stop_token.stop_requested() && !raw_channel)
        {
            CheckConnectionDeadline(stop_token, channel_deadline, "打开 SSH Channel 超时。");
            raw_channel = libssh2_channel_open_session(session.get());
            if (!raw_channel && libssh2_session_last_errno(session.get()) == LIBSSH2_ERROR_EAGAIN)
            {
                WaitSocket(socket.value, wait_session, jump_transport.get());
                continue;
            }
            break;
        }
        ChannelPtr channel(raw_channel);
        if (!channel) throw std::runtime_error(LastSessionError(session.get(), "无法创建 SSH Channel。"));

        if (Retry(socket.value, wait_session, jump_transport.get(), stop_token, NewDeadline(), "配置 SSH 终端输出超时。",
                  [&] {
                      return libssh2_channel_handle_extended_data2(channel.get(), LIBSSH2_CHANNEL_EXTENDED_DATA_MERGE);
                  }) != 0)
        {
            throw std::runtime_error(LastSessionError(session.get(), "无法配置 SSH 终端输出。"));
        }
        options.columns = ClampTerminalSize(options.columns, 100);
        options.rows = ClampTerminalSize(options.rows, 30);
        if (Retry(socket.value, wait_session, jump_transport.get(), stop_token, NewDeadline(), "请求 SSH PTY 超时。",
                  [&] {
                      return libssh2_channel_request_pty_ex(channel.get(), "xterm-256color", 14, nullptr, 0,
                                                            options.columns, options.rows, 0, 0);
                  }) != 0 ||
            Retry(socket.value, wait_session, jump_transport.get(), stop_token, NewDeadline(), "启动远程 Shell 超时。",
                  [&] { return libssh2_channel_shell(channel.get()); }) != 0)
        {
            throw std::runtime_error(LastSessionError(session.get(), "无法启动远程 Shell。"));
        }

        libssh2_keepalive_config(session.get(), 1, 20);
        log_stage("connected");
        SendEvent({{"type", "status"}, {"status", "connected"},
                   {"message", jump_host_name.empty() ? "已连接" : "已通过 " + jump_host_name + " 连接"}});

        std::string pending_input;
        std::size_t pending_offset = 0;
        bool retrying_input_write = false;
        std::optional<std::pair<int, int>> pending_resize;
        std::array<char, 32768> output{};
        auto last_keepalive = std::chrono::steady_clock::now();
        while (!stop_token.stop_requested() && !libssh2_channel_eof(channel.get()))
        {
            if (!retrying_input_write)
            {
                std::deque<Command> commands;
                {
                    std::lock_guard lock(mutex_);
                    commands.swap(commands_);
                    pending_command_bytes_ = 0;
                }
                for (auto& command : commands)
                {
                    if (command.type == CommandType::Resize)
                    {
                        pending_resize = std::pair(command.columns, command.rows);
                    }
                    else
                    {
                        pending_input.append(command.data);
                    }
                }
            }

            if (pending_resize && !retrying_input_write)
            {
                const auto resize_result =
                    libssh2_channel_request_pty_size(channel.get(), pending_resize->first, pending_resize->second);
                if (resize_result == 0)
                {
                    pending_resize.reset();
                }
                else if (resize_result == LIBSSH2_ERROR_EAGAIN)
                {
                    WaitSocket(socket.value, wait_session, jump_transport.get(), &wakeup_, 50, true);
                    continue;
                }
                else
                {
                    const auto resize_message = LastSessionError(session.get(), "调整 SSH 终端大小失败。");
                    logW(resize_message.c_str());
                    pending_resize.reset();
                }
            }

            bool input_write_blocked = false;
            while (pending_offset < pending_input.size())
            {
                const auto written = libssh2_channel_write(channel.get(), pending_input.data() + pending_offset,
                                                           pending_input.size() - pending_offset);
                if (written == 0 || written == LIBSSH2_ERROR_EAGAIN)
                {
                    input_write_blocked = true;
                    break;
                }
                if (written < 0)
                {
                    throw std::runtime_error(LastSessionError(session.get(), "终端输入发送失败。"));
                }
                pending_offset += static_cast<std::size_t>(written);
            }
            if (input_write_blocked)
            {
                retrying_input_write = true;
            }
            else
            {
                retrying_input_write = false;
                if (pending_offset == pending_input.size())
                {
                    pending_input.clear();
                    pending_offset = 0;
                }
            }

            bool received = false;
            while (true)
            {
                const auto count = libssh2_channel_read(channel.get(), output.data(), output.size());
                if (count > 0)
                {
                    received = true;
                    SendOutput(output.data(), static_cast<std::size_t>(count));
                    continue;
                }
                if (count != 0 && count != LIBSSH2_ERROR_EAGAIN)
                {
                    throw std::runtime_error(LastSessionError(session.get(), "终端输出读取失败。"));
                }
                break;
            }

            const auto now = std::chrono::steady_clock::now();
            if (!retrying_input_write && now - last_keepalive >= 20s)
            {
                int seconds_to_next = 0;
                if (jump_session)
                {
                    const auto jump_ka = libssh2_keepalive_send(jump_session.get(), &seconds_to_next);
                    if (jump_ka < 0 && jump_ka != LIBSSH2_ERROR_EAGAIN)
                        throw std::runtime_error(LastSessionError(jump_session.get(), "跳板机保活失败，连接已断开。"));
                }
                const auto keepalive_result = libssh2_keepalive_send(session.get(), &seconds_to_next);
                if (keepalive_result < 0 && keepalive_result != LIBSSH2_ERROR_EAGAIN)
                    throw std::runtime_error(LastSessionError(session.get(), "SSH 保活失败，连接已断开。"));
                if (keepalive_result != LIBSSH2_ERROR_EAGAIN) last_keepalive = now;
            }

            if (!received)
            {
                bool has_new_commands = false;
                if (!retrying_input_write)
                {
                    std::lock_guard lock(mutex_);
                    has_new_commands = !commands_.empty();
                }
                if (!has_new_commands)
                {
                    const int wait_ms = wakeup_.Valid() ? (input_write_blocked ? 50 : 500) : 20;
                    WaitSocket(socket.value, wait_session, jump_transport.get(), &wakeup_, wait_ms, input_write_blocked);
                }
            }
        }

        if (stop_token.stop_requested())
        {
            const auto message = "SSH terminal stopped after WebSocket close: host=" + options.host_id;
            logI(message.c_str());
        }
        else
        {
            const auto message = "SSH remote channel reached EOF: host=" + options.host_id;
            logW(message.c_str());
        }

        const auto close_deadline = std::chrono::steady_clock::now() + 500ms;
        while (std::chrono::steady_clock::now() < close_deadline)
        {
            if (libssh2_channel_send_eof(channel.get()) != LIBSSH2_ERROR_EAGAIN) break;
            WaitSocket(socket.value, wait_session, jump_transport.get(), nullptr, 50, true);
        }
        while (std::chrono::steady_clock::now() < close_deadline)
        {
            if (libssh2_session_disconnect(session.get(), "Space Station terminal closed") != LIBSSH2_ERROR_EAGAIN)
                break;
            WaitSocket(socket.value, wait_session, jump_transport.get(), nullptr, 50, true);
        }
        SendEvent({{"type", "status"}, {"status", "closed"}, {"message", "连接已关闭"}});
    }
    catch (const std::exception& error)
    {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - started)
                                 .count();
        const auto log_message = "SSH session failed: host=" + options.host_id + " stage=" + stage +
                                 " elapsedMs=" + std::to_string(elapsed) + " error=" + error.what();
        logE(log_message.c_str());
        SendEvent({{"type", "error"}, {"message", error.what()}});
    }
    finished_ = true;
    UnregisterPluginSession();
}

void SshSession::SendEvent(const nlohmann::json& event)
{
    drogon::WebSocketConnectionPtr connection;
    BufferedMessage buffered;
    std::lock_guard send_lock(send_mutex_);
    {
        std::lock_guard lock(mutex_);
        auto payload = event;
        const auto sequence = next_output_sequence_++;
        payload["seq"] = sequence;
        buffered = {sequence, drogon::WebSocketMessageType::Text, payload.dump()};
        StoreBufferedMessage(buffered);
        connection = connection_.lock();
    }
    if (connection && connection->connected())
    {
        connection->send(buffered.data, buffered.type);
    }
}

void SshSession::SendOutput(const char* data, std::size_t size)
{
    std::string plugin_id;
    {
        std::lock_guard lock(mutex_);
        plugin_id = plugin_session_id_;
    }
    if (plugin_service_ && !plugin_id.empty())
    {
        plugin_service_->OnOutput(plugin_id, std::string(data, size));
    }

    drogon::WebSocketConnectionPtr connection;
    BufferedMessage buffered;
    std::lock_guard send_lock(send_mutex_);
    {
        std::lock_guard lock(mutex_);
        const auto sequence = next_output_sequence_++;
        std::string frame(kOutputFrameMagic.begin(), kOutputFrameMagic.end());
        frame.resize(kOutputFrameMagic.size() + sizeof(sequence) + size);
        for (std::size_t index = 0; index < sizeof(sequence); ++index)
        {
            frame[kOutputFrameMagic.size() + index] =
                static_cast<char>((sequence >> ((sizeof(sequence) - index - 1) * 8)) & 0xff);
        }
        std::memcpy(frame.data() + kOutputFrameMagic.size() + sizeof(sequence), data, size);
        buffered = {sequence, drogon::WebSocketMessageType::Binary, std::move(frame)};
        StoreBufferedMessage(buffered);
        connection = connection_.lock();
    }
    if (connection && connection->connected())
    {
        connection->send(buffered.data, buffered.type);
    }
}

void SshSession::StoreBufferedMessage(BufferedMessage message)
{
    output_buffer_bytes_ += message.data.size();
    output_buffer_.push_back(std::move(message));
    while (output_buffer_bytes_ > kDetachedOutputBufferBytes && output_buffer_.size() > 1)
    {
        output_buffer_bytes_ -= output_buffer_.front().data.size();
        output_buffer_.pop_front();
    }
}
} // namespace spacestation::ssh
