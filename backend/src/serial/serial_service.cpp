#include "serial/serial_service.hpp"

#include "logging/logger.hpp"
#include "plugins/terminal_plugin_service.hpp"
#include "ssh/network_utils.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>
#ifdef __APPLE__
#include <IOKit/serial/ioss.h>
#elif defined(__linux__)
#include <asm/termbits.h>
#endif
#endif

namespace spacestation::serial
{
namespace
{
using namespace std::chrono_literals;
constexpr std::size_t kMaximumBacklogBytes = 512 * 1024;
constexpr std::size_t kMaximumQueuedWriteBytes = 1024 * 1024;

std::string NextId()
{
    static std::atomic<std::uint64_t> counter{0};
    return std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
           std::to_string(++counter);
}

class NativeSerialPort
{
  public:
    NativeSerialPort() = default;
    NativeSerialPort(const NativeSerialPort&) = delete;
    NativeSerialPort& operator=(const NativeSerialPort&) = delete;
    ~NativeSerialPort() { Close(); }

    static nlohmann::json List()
    {
        auto ports = nlohmann::json::array();
#ifdef _WIN32
        char target[4096]{};
        for (int index = 1; index <= 256; ++index)
        {
            const auto name = "COM" + std::to_string(index);
            if (QueryDosDeviceA(name.c_str(), target, sizeof(target)) != 0)
                ports.push_back({{"id", name}, {"name", name}, {"path", name}});
        }
#else
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator("/dev", error))
        {
            const auto name = entry.path().filename().string();
#ifdef __APPLE__
            const auto supported = name.starts_with("cu.");
#else
            const auto supported = name.starts_with("ttyUSB") || name.starts_with("ttyACM") ||
                                   name.starts_with("ttyAMA") || name.starts_with("ttyTHS") ||
                                   name.starts_with("ttyGS") || name.starts_with("ttyPS") ||
                                   name.starts_with("ttyS") || name.starts_with("rfcomm");
#endif
            if (!supported) continue;
            const auto path = entry.path().string();
            ports.push_back({{"id", path}, {"name", name}, {"path", path}});
        }
#endif
        std::sort(ports.begin(), ports.end(), [](const auto& left, const auto& right) {
            return left.value("name", "") < right.value("name", "");
        });
        return ports;
    }

    void Open(const std::string& path, const SerialOptions& options)
    {
#ifdef _WIN32
        const auto device = path.starts_with("\\\\.\\") ? path : "\\\\.\\" + path;
        handle_ = CreateFileA(device.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE)
        {
            const auto code = GetLastError();
            if (code == ERROR_ACCESS_DENIED || code == ERROR_SHARING_VIOLATION)
                throw std::runtime_error("串口已被其他程序占用或当前用户无权访问。");
            throw std::runtime_error("无法打开串口，Windows 错误码 " + std::to_string(code) + "。");
        }
        DCB state{};
        state.DCBlength = sizeof(state);
        if (!GetCommState(handle_, &state)) throw std::runtime_error("无法读取串口参数。");
        state.BaudRate = static_cast<DWORD>(options.baud_rate);
        state.ByteSize = static_cast<BYTE>(options.data_bits);
        state.StopBits = options.stop_bits == 2 ? TWOSTOPBITS : ONESTOPBIT;
        state.Parity = options.parity == "even" ? EVENPARITY : options.parity == "odd" ? ODDPARITY : NOPARITY;
        state.fParity = options.parity != "none";
        state.fOutxCtsFlow = options.flow_control == "hardware";
        state.fRtsControl = options.flow_control == "hardware" ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
        state.fInX = state.fOutX = options.flow_control == "software";
        if (!SetCommState(handle_, &state)) throw std::runtime_error("串口参数不受设备支持。");
        COMMTIMEOUTS timeouts{};
        timeouts.ReadIntervalTimeout = MAXDWORD;
        timeouts.ReadTotalTimeoutMultiplier = MAXDWORD;
        timeouts.ReadTotalTimeoutConstant = 20;
        timeouts.WriteTotalTimeoutConstant = 1000;
        SetCommTimeouts(handle_, &timeouts);
#else
        fd_ = open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (fd_ < 0)
        {
            if (errno == EACCES) throw std::runtime_error("没有访问该串口的权限。");
            if (errno == EBUSY) throw std::runtime_error("串口已被其他程序占用。");
            throw std::runtime_error("无法打开串口：" + std::string(std::strerror(errno)));
        }
        if (flock(fd_, LOCK_EX | LOCK_NB) != 0) throw std::runtime_error("串口已被其他程序占用。");
#ifdef TIOCEXCL
        if (ioctl(fd_, TIOCEXCL) != 0) throw std::runtime_error("无法将串口设置为独占模式。");
#endif
        termios state{};
        if (tcgetattr(fd_, &state) != 0) throw std::runtime_error("无法读取串口参数。");
        cfmakeraw(&state);
        state.c_cflag |= CLOCAL | CREAD;
        state.c_cflag &= ~CSIZE;
        state.c_cflag |= options.data_bits == 5 ? CS5 : options.data_bits == 6 ? CS6 : options.data_bits == 7 ? CS7 : CS8;
        if (options.stop_bits == 2) state.c_cflag |= CSTOPB; else state.c_cflag &= ~CSTOPB;
        if (options.parity == "none") state.c_cflag &= ~(PARENB | PARODD);
        else
        {
            state.c_cflag |= PARENB;
            if (options.parity == "odd") state.c_cflag |= PARODD; else state.c_cflag &= ~PARODD;
        }
#ifdef CRTSCTS
        if (options.flow_control == "hardware") state.c_cflag |= CRTSCTS; else state.c_cflag &= ~CRTSCTS;
#endif
        if (options.flow_control == "software") state.c_iflag |= IXON | IXOFF;
        else state.c_iflag &= ~(IXON | IXOFF | IXANY);

        const auto standard_speed = StandardBaudConstant(options.baud_rate);
        if (standard_speed.has_value())
        {
            cfsetispeed(&state, *standard_speed);
            cfsetospeed(&state, *standard_speed);
            if (tcsetattr(fd_, TCSANOW, &state) != 0) throw std::runtime_error("串口参数不受设备支持。");
        }
        else
        {
            // Apply framing with a baseline speed first, then configure custom/high baud rate.
            cfsetispeed(&state, B115200);
            cfsetospeed(&state, B115200);
            if (tcsetattr(fd_, TCSANOW, &state) != 0) throw std::runtime_error("串口参数不受设备支持。");
            SetCustomBaudRate(options.baud_rate);
        }
#endif
    }

#ifndef _WIN32
    int Fd() const noexcept { return fd_; }
#endif

    // Returns >0 bytes read, 0 on would-block, -1 on error, -2 on clean EOF (e.g. USB unplug).
    std::ptrdiff_t Read(char* buffer, std::size_t size)
    {
#ifdef _WIN32
        DWORD read_count = 0;
        if (!ReadFile(handle_, buffer, static_cast<DWORD>(size), &read_count, nullptr)) return -1;
        return static_cast<std::ptrdiff_t>(read_count);
#else
        const auto result = read(fd_, buffer, size);
        if (result == 0) return -2;
        if (result < 0)
        {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
            return -1;
        }
        return result;
#endif
    }

    std::ptrdiff_t Write(const char* data, std::size_t size)
    {
#ifdef _WIN32
        DWORD written = 0;
        if (!WriteFile(handle_, data, static_cast<DWORD>(size), &written, nullptr)) return -1;
        return static_cast<std::ptrdiff_t>(written);
#else
        const auto result = write(fd_, data, size);
        if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
        return result;
#endif
    }

    void SetSignals(std::optional<bool> dtr, std::optional<bool> rts)
    {
#ifdef _WIN32
        if (handle_ == INVALID_HANDLE_VALUE) throw std::runtime_error("串口未打开。");
        if (dtr.has_value() && !EscapeCommFunction(handle_, *dtr ? SETDTR : CLRDTR))
            throw std::runtime_error("设置 DTR 信号失败。");
        if (rts.has_value() && !EscapeCommFunction(handle_, *rts ? SETRTS : CLRRTS))
            throw std::runtime_error("设置 RTS 信号失败。");
#else
        if (fd_ < 0) throw std::runtime_error("串口未打开。");
        int status = 0;
        if (ioctl(fd_, TIOCMGET, &status) != 0) throw std::runtime_error("读取串口控制线状态失败。");
        if (dtr.has_value())
        {
            if (*dtr) status |= TIOCM_DTR;
            else status &= ~TIOCM_DTR;
        }
        if (rts.has_value())
        {
            if (*rts) status |= TIOCM_RTS;
            else status &= ~TIOCM_RTS;
        }
        if (ioctl(fd_, TIOCMSET, &status) != 0) throw std::runtime_error("设置串口 DTR/RTS 信号失败。");
#endif
    }

    void SendBreak(int duration_ms)
    {
        const auto clamped = std::clamp(duration_ms, 10, 2000);
#ifdef _WIN32
        if (handle_ == INVALID_HANDLE_VALUE) throw std::runtime_error("串口未打开。");
        SetCommBreak(handle_);
        std::this_thread::sleep_for(std::chrono::milliseconds(clamped));
        ClearCommBreak(handle_);
#else
        if (fd_ < 0) throw std::runtime_error("串口未打开。");
        if (ioctl(fd_, TIOCSBRK) == 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(clamped));
            ioctl(fd_, TIOCCBRK);
        }
        else
        {
            tcsendbreak(fd_, 0);
        }
#endif
    }

    void Close()
    {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(std::exchange(handle_, INVALID_HANDLE_VALUE));
#else
        if (fd_ >= 0) close(std::exchange(fd_, -1));
#endif
    }

  private:
#ifndef _WIN32
    static std::optional<speed_t> StandardBaudConstant(int value)
    {
        switch (value)
        {
            case 50: return B50;
            case 75: return B75;
            case 110: return B110;
            case 300: return B300;
            case 600: return B600;
            case 1200: return B1200;
            case 2400: return B2400;
            case 4800: return B4800;
            case 9600: return B9600;
            case 19200: return B19200;
            case 38400: return B38400;
            case 57600: return B57600;
            case 115200: return B115200;
#ifdef B230400
            case 230400: return B230400;
#endif
#ifdef B460800
            case 460800: return B460800;
#endif
#ifdef B500000
            case 500000: return B500000;
#endif
#ifdef B576000
            case 576000: return B576000;
#endif
#ifdef B921600
            case 921600: return B921600;
#endif
#ifdef B1000000
            case 1000000: return B1000000;
#endif
#ifdef B1152000
            case 1152000: return B1152000;
#endif
#ifdef B1500000
            case 1500000: return B1500000;
#endif
#ifdef B2000000
            case 2000000: return B2000000;
#endif
#ifdef B2500000
            case 2500000: return B2500000;
#endif
#ifdef B3000000
            case 3000000: return B3000000;
#endif
#ifdef B3500000
            case 3500000: return B3500000;
#endif
#ifdef B4000000
            case 4000000: return B4000000;
#endif
            default: return std::nullopt;
        }
    }

    void SetCustomBaudRate(int value)
    {
#ifdef __APPLE__
        speed_t speed = static_cast<speed_t>(value);
        if (ioctl(fd_, IOSSIOSPEED, &speed) != 0)
        {
            throw std::runtime_error("当前串口驱动不支持该波特率：" + std::to_string(value));
        }
#elif defined(__linux__) && defined(TCGETS2) && defined(TCSETS2) && defined(BOTHER)
        struct termios2 tio{};
        if (ioctl(fd_, TCGETS2, &tio) != 0) throw std::runtime_error("读取自定义波特率配置失败。");
        tio.c_cflag &= ~CBAUD;
        tio.c_cflag |= BOTHER;
        tio.c_ispeed = static_cast<unsigned int>(value);
        tio.c_ospeed = static_cast<unsigned int>(value);
        if (ioctl(fd_, TCSETS2, &tio) != 0)
            throw std::runtime_error("当前串口驱动不支持该波特率：" + std::to_string(value));
#else
        throw std::runtime_error("当前系统不支持该波特率：" + std::to_string(value));
#endif
    }

    int fd_ = -1;
#else
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#endif
};

class TcpSerialPort
{
  public:
    using Socket = ssh::network::NativeSocket;
    static constexpr Socket kInvalidSocket = ssh::network::kInvalidSocket;

    TcpSerialPort() = default;
    TcpSerialPort(const TcpSerialPort&) = delete;
    TcpSerialPort& operator=(const TcpSerialPort&) = delete;
    ~TcpSerialPort() { Close(); }

    void Connect(const std::string& host, int port, std::stop_token stop_token)
    {
        Close();
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        socket_ = ssh::network::ConnectTcp(
            host, port, stop_token, deadline, "TCP 串口连接已取消。", "TCP 串口地址解析超时。",
            "无法解析 TCP 串口地址。", "TCP 串口连接超时，请检查模块 IP、端口和局域网连通性。",
            "无法连接 TCP 串口模块，请检查模块 IP、端口和局域网连通性。");
    }

    Socket Fd() const noexcept { return socket_; }

    // Returns >0 bytes read, 0 on would-block, -1 on error, -2 on clean EOF.
    std::ptrdiff_t Read(char* buffer, std::size_t size)
    {
        if (socket_ == kInvalidSocket) return -1;
#ifdef _WIN32
        const auto result = recv(socket_, buffer, static_cast<int>(size), 0);
#else
        const auto result = recv(socket_, buffer, size, 0);
#endif
        if (result == 0) return -2;
        if (result < 0) return WouldBlock() ? 0 : -1;
        return static_cast<std::ptrdiff_t>(result);
    }

    std::ptrdiff_t Write(const char* data, std::size_t size)
    {
        if (socket_ == kInvalidSocket) return -1;
#ifdef _WIN32
        const auto result = send(socket_, data, static_cast<int>(size), 0);
#elif defined(MSG_NOSIGNAL)
        const auto result = send(socket_, data, size, MSG_NOSIGNAL);
#else
        const auto result = send(socket_, data, size, 0);
#endif
        if (result < 0) return WouldBlock() ? 0 : -1;
        return static_cast<std::ptrdiff_t>(result);
    }

    void Close()
    {
        if (socket_ != kInvalidSocket) ssh::network::CloseSocket(std::exchange(socket_, kInvalidSocket));
    }

  private:
    static bool WouldBlock()
    {
#ifdef _WIN32
        const auto error = WSAGetLastError();
        return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAEINTR;
#else
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EINTR;
#endif
    }

    Socket socket_ = kInvalidSocket;
};

std::string TrimHost(std::string value)
{
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::string FormatTcpPortKey(const std::string& host, int port)
{
    const bool bracket = host.find(':') != std::string::npos && !host.starts_with('[');
    return std::string("tcp://") + (bracket ? "[" + host + "]" : host) + ":" + std::to_string(port);
}
} // namespace

nlohmann::json SerialOptions::ToJson() const
{
    return {{"baudRate", baud_rate}, {"dataBits", data_bits}, {"stopBits", stop_bits},
            {"parity", parity}, {"flowControl", flow_control}};
}

SerialOptions SerialOptions::FromJson(const nlohmann::json& value)
{
    SerialOptions options;
    options.baud_rate = std::clamp(value.value("baudRate", 115200), 50, 4000000);
    options.data_bits = std::clamp(value.value("dataBits", 8), 5, 8);
    options.stop_bits = value.value("stopBits", 1) == 2 ? 2 : 1;
    options.parity = value.value("parity", "none");
    if (options.parity != "none" && options.parity != "even" && options.parity != "odd") options.parity = "none";
    options.flow_control = value.value("flowControl", "none");
    if (options.flow_control != "none" && options.flow_control != "hardware" && options.flow_control != "software")
        options.flow_control = "none";
    return options;
}

class SerialService::Session : public std::enable_shared_from_this<Session>
{
  public:
    Session(std::string port, SerialOptions options)
        : kind_(TransportKind::Native), port_(std::move(port)), options_(std::move(options)), connected_(true)
    {
        device_.Open(port_, options_);
    }

    Session(std::string port_key, std::string tcp_host, int tcp_port)
        : kind_(TransportKind::Tcp),
          port_(std::move(port_key)),
          tcp_host_(std::move(tcp_host)),
          tcp_port_(tcp_port),
          connected_(false)
    {
    }

    void Start(plugins::TerminalPluginService* plugin_service)
    {
        plugin_service_ = plugin_service;
        running_ = true;
        if (kind_ == TransportKind::Native) RegisterPluginSession();
        stop_source_ = std::stop_source{};
        auto token = stop_source_.get_token();
        worker_ = std::jthread([this, token](std::stop_token) { Run(token); });
    }

    void RequestStop()
    {
        {
            std::lock_guard lock(mutex_);
            stop_source_.request_stop();
        }
        condition_.notify_all();
        wakeup_.Notify();
    }

    void Stop()
    {
        RequestStop();
        if (worker_.joinable()) worker_.join();
        UnregisterPluginSession();
    }

    ~Session()
    {
        Stop();
    }

    const SerialOptions& Options() const { return options_; }
    bool Running() const { return running_.load(); }
    bool IsNative() const { return kind_ == TransportKind::Native; }

    void Add(const std::string& id, const drogon::WebSocketConnectionPtr& connection)
    {
        std::string backlog;
        std::string failure;
        std::size_t viewers = 0;
        bool is_connected = false;
        std::lock_guard send_lock(send_mutex_);
        {
            std::lock_guard lock(mutex_);
            if (!failure_message_.empty())
            {
                failure = failure_message_;
            }
            else
            {
                subscribers_[id] = connection;
                is_connected = connected_;
                if (is_connected)
                {
                    backlog = FlattenBacklogUnlocked();
                    viewers = subscribers_.size();
                }
            }
        }
        if (!failure.empty()) throw std::runtime_error(failure);
        if (!is_connected) return;
        SendOpened(connection, id, viewers);
        if (!backlog.empty() && connection->connected())
        {
            connection->send(backlog, drogon::WebSocketMessageType::Binary);
        }
        BroadcastStateUnlockedSend();
    }

    std::size_t Remove(const std::string& id)
    {
        std::size_t remaining = 0;
        bool is_connected = false;
        {
            std::lock_guard lock(mutex_);
            subscribers_.erase(id);
            remaining = subscribers_.size();
            is_connected = connected_;
        }
        if (remaining && is_connected) BroadcastState();
        return remaining;
    }

    void QueueWrite(std::string data)
    {
        {
            std::lock_guard lock(mutex_);
            if (!running_)
                throw std::runtime_error(kind_ == TransportKind::Tcp ? "TCP 串口连接已经断开。" : "串口连接已经断开。");
            if (!connected_) throw std::runtime_error("TCP 串口尚未连接完成。");
            if (queued_write_bytes_ + data.size() > kMaximumQueuedWriteBytes)
                throw std::runtime_error("串口发送队列已满，请稍后重试。");
            queued_write_bytes_ += data.size();
            writes_.push_back(std::move(data));
        }
        condition_.notify_all();
        wakeup_.Notify();
    }

    void SetSignals(std::optional<bool> dtr, std::optional<bool> rts)
    {
        if (kind_ != TransportKind::Native) throw std::runtime_error("TCP 串口暂不支持设置 DTR/RTS 控制线。");
        if (!running_) throw std::runtime_error("串口连接已经断开。");
        std::lock_guard lock(control_mutex_);
        device_.SetSignals(dtr, rts);
    }

    void SendBreak(int duration_ms)
    {
        if (kind_ != TransportKind::Native) throw std::runtime_error("TCP 串口暂不支持发送 BREAK 信号。");
        if (!running_) throw std::runtime_error("串口连接已经断开。");
        std::lock_guard lock(control_mutex_);
        device_.SendBreak(duration_ms);
    }

  private:
    enum class TransportKind
    {
        Native,
        Tcp,
    };

    void RegisterPluginSession()
    {
        if (!plugin_service_) return;
        std::string session_id;
        {
            std::lock_guard lock(mutex_);
            if (!plugin_session_id_.empty()) return;
            plugin_session_id_ = "serial:" + port_ + ":" + NextId();
            session_id = plugin_session_id_;
        }
        plugin_service_->RegisterSession(
            session_id, "serial", port_,
            [weak = weak_from_this()](std::string data) {
                const auto session = weak.lock();
                if (!session) throw std::runtime_error("串口会话已经关闭。");
                session->QueueWrite(std::move(data));
            });
    }

    void UnregisterPluginSession()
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

    std::string FlattenBacklogUnlocked() const
    {
        std::string result;
        result.reserve(backlog_bytes_);
        for (const auto& chunk : backlog_chunks_) result.append(chunk);
        return result;
    }

    void AppendBacklogUnlocked(const std::string& data)
    {
        if (data.empty()) return;
        if (data.size() >= kMaximumBacklogBytes)
        {
            backlog_chunks_.clear();
            backlog_chunks_.push_back(data.substr(data.size() - kMaximumBacklogBytes));
            backlog_bytes_ = kMaximumBacklogBytes;
            return;
        }
        backlog_chunks_.push_back(data);
        backlog_bytes_ += data.size();
        while (backlog_bytes_ > kMaximumBacklogBytes && !backlog_chunks_.empty())
        {
            const auto excess = backlog_bytes_ - kMaximumBacklogBytes;
            if (backlog_chunks_.front().size() <= excess)
            {
                backlog_bytes_ -= backlog_chunks_.front().size();
                backlog_chunks_.pop_front();
            }
            else
            {
                backlog_chunks_.front().erase(0, excess);
                backlog_bytes_ -= excess;
            }
        }
    }

    void SendOpened(const drogon::WebSocketConnectionPtr& connection, const std::string& id, std::size_t viewers) const
    {
        if (!connection || !connection->connected()) return;
        nlohmann::json payload{
            {"type", "opened"},
            {"subscriptionId", id},
            {"port", port_},
            {"viewers", viewers},
        };
        if (kind_ == TransportKind::Native) payload["options"] = options_.ToJson();
        connection->send(payload.dump());
    }

    void WaitForIoOrWakeup(std::stop_token token, bool want_write)
    {
#ifdef _WIN32
        (void)want_write;
        std::unique_lock lock(mutex_);
        condition_.wait_for(lock, 10ms, [&] { return !writes_.empty() || token.stop_requested(); });
#else
        const int io_fd = kind_ == TransportKind::Tcp ? tcp_device_.Fd() : device_.Fd();
        if (io_fd < 0)
        {
            std::unique_lock lock(mutex_);
            condition_.wait_for(lock, 10ms, [&] { return !writes_.empty() || token.stop_requested(); });
            return;
        }
        const short io_events = static_cast<short>(POLLIN | (want_write ? POLLOUT : 0));
        if (wakeup_.Valid())
        {
            pollfd fds[2]{{io_fd, io_events, 0}, {wakeup_.ReadFd(), POLLIN, 0}};
            const auto ready = poll(fds, 2, 250);
            if (ready > 0 && (fds[1].revents & POLLIN) != 0) wakeup_.Drain();
        }
        else
        {
            pollfd fd{io_fd, io_events, 0};
            poll(&fd, 1, 20);
        }
#endif
    }

    void Run(std::stop_token token)
    {
        if (kind_ == TransportKind::Tcp)
        {
            try
            {
                tcp_device_.Connect(tcp_host_, tcp_port_, token);
            }
            catch (const std::exception& error)
            {
                if (!token.stop_requested()) Fail(error.what());
                else running_ = false;
                return;
            }
            if (token.stop_requested())
            {
                tcp_device_.Close();
                running_ = false;
                return;
            }
            RegisterPluginSession();
            std::lock_guard send_lock(send_mutex_);
            std::vector<std::pair<std::string, drogon::WebSocketConnectionPtr>> waiting;
            {
                std::lock_guard lock(mutex_);
                connected_ = true;
                for (auto iterator = subscribers_.begin(); iterator != subscribers_.end();)
                {
                    if (const auto connection = iterator->second.lock(); connection && connection->connected())
                    {
                        waiting.emplace_back(iterator->first, connection);
                        ++iterator;
                    }
                    else iterator = subscribers_.erase(iterator);
                }
            }
            for (const auto& [sub_id, connection] : waiting) SendOpened(connection, sub_id, waiting.size());
            if (!waiting.empty()) BroadcastStateUnlockedSend();
        }

        std::array<char, 16384> buffer{};
        std::string active_write;
        std::size_t write_offset = 0;

        while (!token.stop_requested())
        {
            bool did_work = false;
            const auto count = kind_ == TransportKind::Tcp
                                   ? tcp_device_.Read(buffer.data(), buffer.size())
                                   : device_.Read(buffer.data(), buffer.size());
            if (count == -2)
            {
                if (kind_ == TransportKind::Tcp) tcp_device_.Close();
                Fail(kind_ == TransportKind::Tcp ? "TCP 串口模块已断开连接。" : "串口设备已断开连接。");
                return;
            }
            if (count < 0)
            {
                if (kind_ == TransportKind::Tcp) tcp_device_.Close();
                Fail(kind_ == TransportKind::Tcp ? "TCP 串口读取失败，连接可能已经断开。"
                                                 : "串口读取失败，设备可能已经断开。");
                return;
            }
            if (count > 0)
            {
                did_work = true;
                std::string data(buffer.data(), static_cast<std::size_t>(count));
                std::string plugin_id;
                {
                    std::lock_guard lock(mutex_);
                    plugin_id = plugin_session_id_;
                }
                if (plugin_service_ && !plugin_id.empty()) plugin_service_->OnOutput(plugin_id, data);

                std::lock_guard send_lock(send_mutex_);
                std::vector<drogon::WebSocketConnectionPtr> connections;
                {
                    std::lock_guard lock(mutex_);
                    AppendBacklogUnlocked(data);
                    CollectConnections(connections);
                }
                for (const auto& connection : connections)
                {
                    if (connection->connected()) connection->send(data, drogon::WebSocketMessageType::Binary);
                }
            }

            if (write_offset >= active_write.size())
            {
                active_write.clear();
                write_offset = 0;
                std::lock_guard lock(mutex_);
                if (!writes_.empty())
                {
                    active_write = std::move(writes_.front());
                    queued_write_bytes_ -= active_write.size();
                    writes_.pop_front();
                }
            }

            bool write_blocked = false;
            if (write_offset < active_write.size())
            {
                const auto written = kind_ == TransportKind::Tcp
                                         ? tcp_device_.Write(active_write.data() + write_offset,
                                                             active_write.size() - write_offset)
                                         : device_.Write(active_write.data() + write_offset,
                                                         active_write.size() - write_offset);
                if (written < 0)
                {
                    if (kind_ == TransportKind::Tcp) tcp_device_.Close();
                    Fail(kind_ == TransportKind::Tcp ? "TCP 串口写入失败，连接可能已经断开。"
                                                     : "串口写入失败，设备可能已经断开。");
                    return;
                }
                if (written > 0)
                {
                    write_offset += static_cast<std::size_t>(written);
                    did_work = true;
                    if (write_offset >= active_write.size())
                    {
                        active_write.clear();
                        write_offset = 0;
                    }
                }
                else
                {
                    write_blocked = true;
                }
            }

            if (!did_work)
            {
                bool has_queued_writes = write_offset < active_write.size();
                if (!has_queued_writes)
                {
                    std::lock_guard lock(mutex_);
                    has_queued_writes = !writes_.empty();
                }
                if (!has_queued_writes || write_blocked)
                {
                    WaitForIoOrWakeup(token, write_blocked);
                }
            }
        }
        if (kind_ == TransportKind::Tcp) tcp_device_.Close();
        running_ = false;
        UnregisterPluginSession();
    }

    void CollectConnections(std::vector<drogon::WebSocketConnectionPtr>& result)
    {
        for (auto iterator = subscribers_.begin(); iterator != subscribers_.end();)
        {
            if (const auto connection = iterator->second.lock(); connection && connection->connected())
            {
                result.push_back(connection);
                ++iterator;
            }
            else iterator = subscribers_.erase(iterator);
        }
    }

    void BroadcastState()
    {
        std::lock_guard send_lock(send_mutex_);
        BroadcastStateUnlockedSend();
    }

    void BroadcastStateUnlockedSend()
    {
        std::vector<drogon::WebSocketConnectionPtr> connections;
        {
            std::lock_guard lock(mutex_);
            CollectConnections(connections);
        }
        const auto message = nlohmann::json({{"type", "state"},
                                             {"status", "open"},
                                             {"viewers", connections.size()},
                                             {"port", port_}})
                                 .dump();
        for (const auto& connection : connections)
        {
            if (connection->connected()) connection->send(message);
        }
    }

    void Fail(const std::string& message)
    {
        running_ = false;
        UnregisterPluginSession();
        std::lock_guard send_lock(send_mutex_);
        std::vector<drogon::WebSocketConnectionPtr> connections;
        {
            std::lock_guard lock(mutex_);
            failure_message_ = message;
            CollectConnections(connections);
        }
        const auto event = nlohmann::json({{"type", "error"}, {"message", message}}).dump();
        for (const auto& connection : connections)
        {
            if (connection->connected()) connection->send(event);
        }
    }

    TransportKind kind_ = TransportKind::Native;
    std::string port_;
    std::string tcp_host_;
    int tcp_port_ = 0;
    std::string plugin_session_id_;
    SerialOptions options_;
    plugins::TerminalPluginService* plugin_service_ = nullptr;
    NativeSerialPort device_;
    TcpSerialPort tcp_device_;
    ssh::network::WakeupPipe wakeup_;
    std::jthread worker_;
    std::stop_source stop_source_;
    std::atomic<bool> running_{false};
    bool connected_ = false;
    std::string failure_message_;
    mutable std::mutex mutex_;
    std::mutex send_mutex_;
    std::mutex control_mutex_;
    std::condition_variable condition_;
    std::unordered_map<std::string, std::weak_ptr<drogon::WebSocketConnection>> subscribers_;
    std::deque<std::string> writes_;
    std::size_t queued_write_bytes_ = 0;
    std::deque<std::string> backlog_chunks_;
    std::size_t backlog_bytes_ = 0;
};

SerialService::SerialService(plugins::TerminalPluginService* plugin_service)
    : plugin_service_(plugin_service),
      cleanup_worker_([this](std::stop_token token) { CleanupSessions(token); })
{
}

SerialService::~SerialService()
{
    StopAll();
}

void SerialService::QueueStop(std::shared_ptr<Session> session)
{
    if (!session) return;
    session->RequestStop();
    {
        std::lock_guard lock(cleanup_mutex_);
        cleanup_queue_.push_back(std::move(session));
    }
    cleanup_condition_.notify_one();
}

void SerialService::CleanupSessions(std::stop_token token)
{
    while (true)
    {
        std::shared_ptr<Session> session;
        {
            std::unique_lock lock(cleanup_mutex_);
            cleanup_condition_.wait(lock, [&] { return token.stop_requested() || !cleanup_queue_.empty(); });
            if (cleanup_queue_.empty()) return;
            session = std::move(cleanup_queue_.front());
            cleanup_queue_.pop_front();
        }
        session->Stop();
    }
}

void SerialService::StopAll()
{
    if (!cleanup_worker_.joinable()) return;
    std::vector<std::shared_ptr<Session>> remaining;
    {
        std::lock_guard lock(mutex_);
        remaining.reserve(sessions_.size());
        for (auto& [_, session] : sessions_) remaining.push_back(std::move(session));
        sessions_.clear();
        subscriptions_.clear();
    }
    for (auto& session : remaining) QueueStop(std::move(session));
    {
        std::lock_guard lock(cleanup_mutex_);
        cleanup_worker_.request_stop();
    }
    cleanup_condition_.notify_one();
    cleanup_worker_.join();
}

nlohmann::json SerialService::ListPorts() const
{
    return {{"ports", NativeSerialPort::List()}};
}

std::string SerialService::Attach(const std::string& port,
                                  const SerialOptions& options,
                                  const drogon::WebSocketConnectionPtr& connection)
{
    if (port.empty() || port.size() > 512) throw std::runtime_error("串口名称无效。");
    const auto available_ports = NativeSerialPort::List();
    const auto known_port = std::any_of(available_ports.begin(), available_ports.end(), [&](const auto& item) {
        return item.value("id", "") == port;
    });
    if (!known_port) throw std::runtime_error("串口不存在或已经移除，请刷新设备列表后重试。");

    std::shared_ptr<Session> session;
    std::shared_ptr<Session> replaced;
    const auto id = NextId();
    {
        std::lock_guard lock(mutex_);
        const auto found = sessions_.find(port);
        if (found != sessions_.end() && found->second->Running())
        {
            if (!(found->second->Options() == options))
                throw std::runtime_error("该串口已由本程序使用其他参数打开，请使用当前会话参数或先关闭原会话。");
            session = found->second;
            subscriptions_[id] = {session, port};
            try
            {
                session->Add(id, connection);
            }
            catch (...)
            {
                subscriptions_.erase(id);
                throw;
            }
        }
        else
        {
            if (found != sessions_.end())
            {
                replaced = std::move(found->second);
                sessions_.erase(found);
            }
            session = std::make_shared<Session>(port, options);
            session->Start(plugin_service_);
            sessions_[port] = session;
            subscriptions_[id] = {session, port};
            try
            {
                session->Add(id, connection);
            }
            catch (...)
            {
                subscriptions_.erase(id);
                sessions_.erase(port);
                QueueStop(std::move(session));
                if (replaced) QueueStop(std::move(replaced));
                throw;
            }
            const auto log_message = "Serial port opened: " + port;
            logI(log_message.c_str());
        }
    }
    if (replaced) QueueStop(std::move(replaced));
    return id;
}

std::string SerialService::AttachTcp(const std::string& host,
                                     int port,
                                     const drogon::WebSocketConnectionPtr& connection)
{
    auto trimmed_host = TrimHost(host);
    if (trimmed_host.starts_with('[') || trimmed_host.ends_with(']'))
    {
        if (trimmed_host.size() < 3 || !trimmed_host.starts_with('[') || !trimmed_host.ends_with(']'))
            throw std::runtime_error("TCP 串口主机或 IP 格式无效。");
        trimmed_host = trimmed_host.substr(1, trimmed_host.size() - 2);
    }
    if (trimmed_host.empty() || trimmed_host.size() > 255) throw std::runtime_error("TCP 串口主机或 IP 无效。");
    if (port < 1 || port > 65535) throw std::runtime_error("TCP 串口端口必须在 1 到 65535 之间。");
    const auto key = FormatTcpPortKey(trimmed_host, port);

    std::shared_ptr<Session> session;
    std::shared_ptr<Session> replaced;
    const auto id = NextId();
    {
        std::lock_guard lock(mutex_);
        const auto found = sessions_.find(key);
        if (found != sessions_.end() && found->second->Running())
        {
            session = found->second;
            subscriptions_[id] = {session, key};
            try
            {
                session->Add(id, connection);
            }
            catch (...)
            {
                subscriptions_.erase(id);
                throw;
            }
        }
        else
        {
            if (found != sessions_.end())
            {
                replaced = std::move(found->second);
                sessions_.erase(found);
            }
            session = std::make_shared<Session>(key, trimmed_host, port);
            sessions_[key] = session;
            subscriptions_[id] = {session, key};
            try
            {
                session->Add(id, connection);
                session->Start(plugin_service_);
            }
            catch (...)
            {
                subscriptions_.erase(id);
                sessions_.erase(key);
                QueueStop(std::move(session));
                if (replaced) QueueStop(std::move(replaced));
                throw;
            }
            const auto log_message = "TCP serial connecting: " + key;
            logI(log_message.c_str());
        }
    }
    if (replaced) QueueStop(std::move(replaced));
    return id;
}

void SerialService::Detach(const std::string& subscription_id)
{
    if (subscription_id.empty()) return;
    std::shared_ptr<Session> released;
    std::string port;
    {
        std::lock_guard lock(mutex_);
        const auto found = subscriptions_.find(subscription_id);
        if (found == subscriptions_.end()) return;
        const auto session = found->second.session.lock();
        port = found->second.port;
        subscriptions_.erase(found);
        if (!session || session->Remove(subscription_id) != 0) return;

        const auto session_found = sessions_.find(port);
        if (session_found != sessions_.end() && session_found->second == session)
        {
            released = std::move(session_found->second);
            sessions_.erase(session_found);
        }
    }
    if (released)
    {
        QueueStop(std::move(released));
        const auto log_message = "Serial port closed after last subscriber: " + port;
        logI(log_message.c_str());
    }
}

bool SerialService::IsSubscriptionActive(const std::string& subscription_id) const
{
    if (subscription_id.empty()) return false;
    std::lock_guard lock(mutex_);
    const auto found = subscriptions_.find(subscription_id);
    if (found == subscriptions_.end()) return false;
    const auto session = found->second.session.lock();
    return session && session->Running();
}

void SerialService::Write(const std::string& subscription_id, std::string data)
{
    if (data.empty()) return;
    if (data.size() > 1024 * 1024) throw std::runtime_error("单次串口发送不能超过 1 MiB。");
    std::shared_ptr<Session> session;
    {
        std::lock_guard lock(mutex_);
        const auto found = subscriptions_.find(subscription_id);
        if (found == subscriptions_.end()) throw std::runtime_error("串口会话尚未打开。");
        session = found->second.session.lock();
    }
    if (!session) throw std::runtime_error("串口会话已经关闭。");
    session->QueueWrite(std::move(data));
}

void SerialService::SetSignals(const std::string& subscription_id, std::optional<bool> dtr, std::optional<bool> rts)
{
    std::shared_ptr<Session> session;
    {
        std::lock_guard lock(mutex_);
        const auto found = subscriptions_.find(subscription_id);
        if (found == subscriptions_.end()) throw std::runtime_error("串口会话尚未打开。");
        session = found->second.session.lock();
    }
    if (!session) throw std::runtime_error("串口会话已经关闭。");
    session->SetSignals(dtr, rts);
}

void SerialService::SendBreak(const std::string& subscription_id, int duration_ms)
{
    std::shared_ptr<Session> session;
    {
        std::lock_guard lock(mutex_);
        const auto found = subscriptions_.find(subscription_id);
        if (found == subscriptions_.end()) throw std::runtime_error("串口会话尚未打开。");
        session = found->second.session.lock();
    }
    if (!session) throw std::runtime_error("串口会话已经关闭。");
    session->SendBreak(duration_ms);
}
} // namespace spacestation::serial
