#include "telnet/telnet_session.hpp"
#include "logging/logger.hpp"
#include "ssh/network_utils.hpp"

#include <openssl/crypto.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace spacestation::telnet
{
namespace
{
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using Socket = ssh::network::NativeSocket;
constexpr Socket kInvalidSocket = ssh::network::kInvalidSocket;
constexpr std::size_t kMaxPendingCommandBytes = 4ULL * 1024ULL * 1024ULL;
constexpr auto kAutoLoginWindow = 15s;
constexpr auto kSendTimeout = 10s;

constexpr unsigned char kIac = 255;
constexpr unsigned char kDont = 254;
constexpr unsigned char kDo = 253;
constexpr unsigned char kWont = 252;
constexpr unsigned char kWill = 251;
constexpr unsigned char kSb = 250;
constexpr unsigned char kSe = 240;
constexpr unsigned char kBinary = 0;
constexpr unsigned char kEcho = 1;
constexpr unsigned char kSuppressGoAhead = 3;
constexpr unsigned char kTerminalType = 24;
constexpr unsigned char kNaws = 31;
constexpr unsigned char kTerminalTypeIs = 0;
constexpr unsigned char kTerminalTypeSend = 1;

void WipeString(std::string& value) noexcept
{
    if (!value.empty())
    {
        OPENSSL_cleanse(value.data(), value.size());
        value.clear();
    }
}

class SocketHandle
{
  public:
    SocketHandle() = default;
    explicit SocketHandle(Socket fd) noexcept : value(fd) {}
    SocketHandle(const SocketHandle&) = delete;
    SocketHandle& operator=(const SocketHandle&) = delete;
    ~SocketHandle() { ssh::network::CloseSocket(value); }
    Socket value = kInvalidSocket;
};

bool WouldBlock()
{
#ifdef _WIN32
    const auto error = WSAGetLastError();
    return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAEINTR;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EINTR;
#endif
}

std::string EscapeIac(std::string_view input)
{
    std::string output;
    output.reserve(input.size());
    for (const auto value : input)
    {
        output.push_back(value);
        if (static_cast<unsigned char>(value) == kIac) output.push_back(value);
    }
    return output;
}

std::string Negotiation(unsigned char action, unsigned char option)
{
    return {static_cast<char>(kIac), static_cast<char>(action), static_cast<char>(option)};
}

std::string WindowSize(int columns, int rows)
{
    columns = std::clamp(columns, 2, 1000);
    rows = std::clamp(rows, 2, 1000);
    std::string result{static_cast<char>(kIac), static_cast<char>(kSb), static_cast<char>(kNaws)};
    const auto append = [&](unsigned char value) {
        result.push_back(static_cast<char>(value));
        if (value == kIac) result.push_back(static_cast<char>(value));
    };
    append(static_cast<unsigned char>((columns >> 8) & 0xff));
    append(static_cast<unsigned char>(columns & 0xff));
    append(static_cast<unsigned char>((rows >> 8) & 0xff));
    append(static_cast<unsigned char>(rows & 0xff));
    result.push_back(static_cast<char>(kIac));
    result.push_back(static_cast<char>(kSe));
    return result;
}

bool SendAll(Socket socket_value, std::string_view data, std::stop_token stop_token)
{
    std::size_t offset = 0;
    const auto deadline = Clock::now() + kSendTimeout;
#ifdef MSG_NOSIGNAL
    constexpr int kSendFlags = MSG_NOSIGNAL;
#else
    constexpr int kSendFlags = 0;
#endif
    while (offset < data.size() && !stop_token.stop_requested())
    {
        if (Clock::now() >= deadline) return false;
        const auto sent =
            send(socket_value, data.data() + offset, static_cast<int>(data.size() - offset), kSendFlags);
        if (sent > 0)
        {
            offset += static_cast<std::size_t>(sent);
            continue;
        }
        if (sent == 0 || !WouldBlock()) return false;
#ifdef _WIN32
        fd_set writes;
        FD_ZERO(&writes);
        FD_SET(socket_value, &writes);
        timeval wait{0, 50'000};
        select(static_cast<int>(socket_value) + 1, nullptr, &writes, nullptr, &wait);
#else
        pollfd descriptor{socket_value, POLLOUT, 0};
        poll(&descriptor, 1, 50);
#endif
    }
    return offset == data.size();
}

std::string StripAnsiAndLower(std::string_view input)
{
    std::string output;
    output.reserve(input.size());
    enum class EscState { Normal, Esc, Csi, Osc };
    EscState state = EscState::Normal;
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        const unsigned char ch = static_cast<unsigned char>(input[i]);
        if (state == EscState::Normal)
        {
            if (ch == 0x1b) state = EscState::Esc;
            else if (ch >= 0x20 || ch == '\n' || ch == '\r' || ch == '\t')
                output.push_back(static_cast<char>(std::tolower(ch)));
        }
        else if (state == EscState::Esc)
        {
            if (ch == '[') state = EscState::Csi;
            else if (ch == ']') state = EscState::Osc;
            else state = EscState::Normal;
        }
        else if (state == EscState::Csi)
        {
            if (ch >= 0x40 && ch <= 0x7e) state = EscState::Normal;
        }
        else
        {
            if (ch == 0x07) state = EscState::Normal;
            else if (ch == 0x1b && i + 1 < input.size() && input[i + 1] == '\\')
            {
                ++i;
                state = EscState::Normal;
            }
        }
    }
    return output;
}

bool EndsWithPrompt(std::string_view value, std::string_view prompt)
{
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
    return value.ends_with(prompt);
}
} // namespace

TelnetSession::TelnetSession(ConfigStore& config_store, drogon::WebSocketConnectionPtr connection)
    : config_store_(config_store), connection_(std::move(connection))
{
}

TelnetSession::~TelnetSession() { Stop(); }

void TelnetSession::Start(TelnetConnectOptions options)
{
    Stop();
    std::lock_guard lock(mutex_);
    stop_source_ = std::stop_source{};
    auto token = stop_source_.get_token();
    worker_ = std::jthread([this, token, options = std::move(options)](std::stop_token) mutable {
        Run(token, std::move(options));
    });
}

void TelnetSession::Write(std::string data)
{
    if (data.empty()) return;
    {
        std::lock_guard lock(mutex_);
        if (pending_command_bytes_ + data.size() > kMaxPendingCommandBytes) return;
        pending_command_bytes_ += data.size();
        commands_.push_back({false, std::move(data), 0, 0});
    }
    wakeup_.Notify();
}

void TelnetSession::Resize(int columns, int rows)
{
    {
        std::lock_guard lock(mutex_);
        commands_.push_back({true, {}, std::clamp(columns, 2, 1000), std::clamp(rows, 2, 1000)});
    }
    wakeup_.Notify();
}

void TelnetSession::RequestStop()
{
    {
        std::lock_guard lock(mutex_);
        stop_source_.request_stop();
    }
    wakeup_.Notify();
}

void TelnetSession::Stop()
{
    RequestStop();
    if (worker_.joinable()) worker_.join();
}

void TelnetSession::SendEvent(const nlohmann::json& event) const
{
    if (const auto connection = connection_.lock(); connection && connection->connected())
    {
        connection->send(event.dump());
    }
}

void TelnetSession::Run(std::stop_token stop_token, TelnetConnectOptions options)
{
    struct PasswordGuard
    {
        std::string& pw;
        ~PasswordGuard() noexcept { WipeString(pw); }
    } pw_guard{options.password};

    SocketHandle socket_handle;
    try
    {
        SendEvent({{"type", "status"},
                   {"status", "connecting"},
                   {"message", options.proxy && options.proxy->Enabled() ? "正在通过代理连接 Telnet…" : "正在连接 Telnet…"}});
        socket_handle.value = ssh::network::ConnectTcpViaProxy(
            options.host, options.port, options.proxy, stop_token, Clock::now() + 15s, "Telnet 连接已取消。",
            "Telnet DNS 解析超时。", "无法解析 Telnet 主机。", "Telnet TCP 连接超时。", "无法连接 Telnet 主机。");
        if (options.proxy)
        {
            WipeString(options.proxy->password);
            options.proxy.reset();
        }

        if (options.save_credential && !options.password.empty())
        {
            const auto saved_credential_id = config_store_.SaveHostSessionCredential(
                options.host_id, {{"method", "password"},
                                  {"password", options.password},
                                  {"privateKey", ""},
                                  {"passphrase", ""}});
            SendEvent({{"type", "credential-saved"},
                       {"hostId", options.host_id},
                       {"credentialId", saved_credential_id}});
        }

        // Offer capabilities; wait for peer's IAC DO NAWS before sending subnegotiation (RFC 1073).
        if (!SendAll(socket_handle.value,
                     Negotiation(kWill, kTerminalType) + Negotiation(kWill, kNaws) +
                         Negotiation(kDo, kSuppressGoAhead) + Negotiation(kWill, kSuppressGoAhead),
                     stop_token))
        {
            throw std::runtime_error("Telnet 初始化协商发送失败。");
        }
        SendEvent({{"type", "status"}, {"status", "connected"}, {"message", "Telnet 已连接"}});

        constexpr std::size_t kMaximumSubnegotiationBytes = 1024;
        std::array<bool, 256> local_enabled{};
        std::array<bool, 256> remote_enabled{};
        local_enabled[kTerminalType] = true;
        local_enabled[kSuppressGoAhead] = true;
        remote_enabled[kSuppressGoAhead] = true;

        int current_columns = std::clamp(options.columns, 2, 1000);
        int current_rows = std::clamp(options.rows, 2, 1000);

        enum class ParseState { Data, Iac, Option, Sub, SubIac };
        ParseState parse_state = ParseState::Data;
        unsigned char negotiation_action = 0;
        std::string subnegotiation;
        std::string prompt_buffer;
        const auto auto_login_deadline = Clock::now() + kAutoLoginWindow;
        bool username_sent = options.username.empty();
        bool password_sent = options.password.empty();
        std::array<char, 32768> buffer{};
        while (!stop_token.stop_requested())
        {
            if ((!username_sent || !password_sent) && Clock::now() >= auto_login_deadline)
            {
                username_sent = true;
                password_sent = true;
                WipeString(options.password);
                prompt_buffer.clear();
            }

            std::deque<Command> commands;
            {
                std::lock_guard lock(mutex_);
                commands.swap(commands_);
                pending_command_bytes_ = 0;
            }
            for (auto& command : commands)
            {
                if (command.resize)
                {
                    current_columns = command.columns;
                    current_rows = command.rows;
                    if (local_enabled[kNaws])
                    {
                        if (!SendAll(socket_handle.value, WindowSize(current_columns, current_rows), stop_token))
                            throw std::runtime_error("Telnet 窗口大小写入失败。");
                    }
                }
                else
                {
                    // Once the user starts typing manually, never auto-inject stored credentials later.
                    if (!username_sent || !password_sent)
                    {
                        username_sent = true;
                        password_sent = true;
                        WipeString(options.password);
                        prompt_buffer.clear();
                    }
                    if (!SendAll(socket_handle.value, EscapeIac(command.data), stop_token))
                        throw std::runtime_error("Telnet 写入失败。");
                }
            }

#ifdef _WIN32
            fd_set reads;
            FD_ZERO(&reads);
            FD_SET(socket_handle.value, &reads);
            timeval wait{0, 20'000};
            const auto ready = select(static_cast<int>(socket_handle.value) + 1, &reads, nullptr, nullptr, &wait);
            if (ready < 0)
            {
                if (WouldBlock()) continue;
                throw std::runtime_error("Telnet 连接读取失败。");
            }
            if (ready == 0) continue;
#else
            const int wait_ms = wakeup_.Valid() ? 500 : 20;
            if (wakeup_.Valid())
            {
                pollfd descriptors[2]{{socket_handle.value, POLLIN, 0}, {wakeup_.ReadFd(), POLLIN, 0}};
                const auto ready = poll(descriptors, 2, wait_ms);
                if (ready < 0)
                {
                    if (errno == EINTR) continue;
                    throw std::runtime_error("Telnet 连接读取失败。");
                }
                if (ready == 0) continue;
                if ((descriptors[1].revents & POLLIN) != 0) wakeup_.Drain();
                if ((descriptors[0].revents & (POLLIN | POLLERR | POLLHUP)) == 0) continue;
            }
            else
            {
                pollfd descriptor{socket_handle.value, POLLIN, 0};
                const auto ready = poll(&descriptor, 1, wait_ms);
                if (ready < 0)
                {
                    if (errno == EINTR) continue;
                    throw std::runtime_error("Telnet 连接读取失败。");
                }
                if (ready == 0) continue;
            }
#endif
            const auto count = recv(socket_handle.value, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (count == 0) break;
            if (count < 0)
            {
                if (WouldBlock()) continue;
                throw std::runtime_error("Telnet 连接读取失败。");
            }
            std::string output;
            for (int index = 0; index < count; ++index)
            {
                const auto value = static_cast<unsigned char>(buffer[static_cast<std::size_t>(index)]);
                if (parse_state == ParseState::Data)
                {
                    if (value == kIac) parse_state = ParseState::Iac;
                    else output.push_back(static_cast<char>(value));
                }
                else if (parse_state == ParseState::Iac)
                {
                    if (value == kIac) { output.push_back(static_cast<char>(value)); parse_state = ParseState::Data; }
                    else if (value == kWill || value == kWont || value == kDo || value == kDont)
                    { negotiation_action = value; parse_state = ParseState::Option; }
                    else if (value == kSb) { subnegotiation.clear(); parse_state = ParseState::Sub; }
                    else parse_state = ParseState::Data;
                }
                else if (parse_state == ParseState::Option)
                {
                    const auto accepted_remote = value == kBinary || value == kEcho || value == kSuppressGoAhead;
                    const auto accepted_local = value == kBinary || value == kSuppressGoAhead || value == kTerminalType || value == kNaws;
                    std::optional<unsigned char> response;
                    if (negotiation_action == kWill)
                    {
                        if (accepted_remote)
                        {
                            if (!remote_enabled[value]) { remote_enabled[value] = true; response = kDo; }
                        }
                        else { remote_enabled[value] = false; response = kDont; }
                    }
                    else if (negotiation_action == kWont)
                    {
                        if (remote_enabled[value]) { remote_enabled[value] = false; response = kDont; }
                    }
                    else if (negotiation_action == kDo)
                    {
                        if (accepted_local)
                        {
                            if (!local_enabled[value]) { local_enabled[value] = true; response = kWill; }
                        }
                        else { local_enabled[value] = false; response = kWont; }
                    }
                    else if (negotiation_action == kDont)
                    {
                        if (local_enabled[value]) { local_enabled[value] = false; response = kWont; }
                    }
                    if (response && !SendAll(socket_handle.value, Negotiation(*response, value), stop_token))
                        throw std::runtime_error("Telnet 协商写入失败。");
                    if (negotiation_action == kDo && value == kNaws)
                    {
                        local_enabled[kNaws] = true;
                        if (!SendAll(socket_handle.value, WindowSize(current_columns, current_rows), stop_token))
                            throw std::runtime_error("Telnet 窗口大小写入失败。");
                    }
                    parse_state = ParseState::Data;
                }
                else if (parse_state == ParseState::Sub)
                {
                    if (value == kIac) parse_state = ParseState::SubIac;
                    else if (subnegotiation.size() < kMaximumSubnegotiationBytes)
                        subnegotiation.push_back(static_cast<char>(value));
                }
                else
                {
                    if (value == kSe)
                    {
                        if (subnegotiation.size() >= 2 && static_cast<unsigned char>(subnegotiation[0]) == kTerminalType &&
                            static_cast<unsigned char>(subnegotiation[1]) == kTerminalTypeSend)
                        {
                            const std::string terminal = "xterm-256color";
                            if (!SendAll(socket_handle.value,
                                         std::string{static_cast<char>(kIac), static_cast<char>(kSb),
                                                     static_cast<char>(kTerminalType),
                                                     static_cast<char>(kTerminalTypeIs)} +
                                             terminal +
                                             std::string{static_cast<char>(kIac), static_cast<char>(kSe)},
                                         stop_token))
                                throw std::runtime_error("Telnet 终端类型写入失败。");
                        }
                        parse_state = ParseState::Data;
                    }
                    else if (value == kIac)
                    {
                        if (subnegotiation.size() < kMaximumSubnegotiationBytes)
                            subnegotiation.push_back(static_cast<char>(value));
                        parse_state = ParseState::Sub;
                    }
                    else parse_state = ParseState::Sub;
                }
            }
            if (!output.empty())
            {
                if (const auto connection = connection_.lock(); connection && connection->connected())
                {
                    connection->send(output, drogon::WebSocketMessageType::Binary);
                }
                if (!username_sent || !password_sent)
                {
                    prompt_buffer += StripAnsiAndLower(output);
                    if (prompt_buffer.size() > 2048) prompt_buffer.erase(0, prompt_buffer.size() - 2048);
                    if (!username_sent && (EndsWithPrompt(prompt_buffer, "login:") ||
                                           EndsWithPrompt(prompt_buffer, "username:") ||
                                           EndsWithPrompt(prompt_buffer, "user:")))
                    {
                        if (!SendAll(socket_handle.value, EscapeIac(options.username + "\r\n"), stop_token))
                            throw std::runtime_error("Telnet 用户名发送失败。");
                        username_sent = true;
                        prompt_buffer.clear();
                    }
                    else if (!password_sent && (EndsWithPrompt(prompt_buffer, "password:") ||
                                                EndsWithPrompt(prompt_buffer, "passcode:")))
                    {
                        if (!SendAll(socket_handle.value, EscapeIac(options.password + "\r\n"), stop_token))
                            throw std::runtime_error("Telnet 密码发送失败。");
                        password_sent = true;
                        WipeString(options.password);
                        prompt_buffer.clear();
                    }
                }
            }
        }
        if (!stop_token.stop_requested())
            SendEvent({{"type", "status"}, {"status", "closed"}, {"message", "Telnet 连接已关闭"}});
    }
    catch (const std::exception& error)
    {
        if (!stop_token.stop_requested()) SendEvent({{"type", "error"}, {"message", error.what()}});
    }
}
} // namespace spacestation::telnet
