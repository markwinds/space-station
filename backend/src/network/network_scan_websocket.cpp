#include "network/network_scan_websocket.hpp"

#include "logging/logger.hpp"
#include "network/network_scan_utils.hpp"

#include <nlohmann/json.hpp>
#include <openssl/ssl.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <optional>
#include <regex>
#include <sstream>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <icmpapi.h>
#include <iphlpapi.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace spacestation::network
{
struct ScanTask
{
    std::jthread worker;
};

namespace
{
using Clock = std::chrono::steady_clock;

#ifdef _WIN32
using SocketFd = SOCKET;
constexpr SocketFd kInvalidFd = INVALID_SOCKET;
#else
using SocketFd = int;
constexpr SocketFd kInvalidFd = -1;
#endif

void CloseFd(SocketFd fd)
{
    if (fd == kInvalidFd) return;
#ifdef _WIN32
    closesocket(fd);
#else
    ::close(fd);
#endif
}

bool SetNonBlocking(SocketFd fd)
{
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK) == 0;
#endif
}

struct ScanRequest
{
    std::string target;
    std::vector<int> ports;
    int timeout_ms = 600;
    int concurrency = 48;
    bool resolve_names = true;
    bool grab_banners = true;
};

struct DeepPortScanRequest
{
    std::string ip;
    std::vector<int> ports;
    int timeout_ms = 500;
    bool grab_banners = true;
};

struct ScanState
{
    std::shared_ptr<ScanTask> task;
};

struct PingResult
{
    bool reachable = false;
    std::optional<double> latency_ms;
};

struct PortResult
{
    int port = 0;
    bool open = false;
    double latency_ms = 0;
    std::string banner;
    std::string http_title;
    std::string http_server;
};

struct BatchProbeResult
{
    std::vector<PortResult> open_ports;
    bool rst_detected = false;
    std::optional<double> min_latency_ms;
};

struct LocalInterfaceInfo
{
    std::string name;
    std::string ip;
    std::string cidr;
    std::string scope;
    int prefix = 24;
};

int CountMaskBits(std::uint32_t mask)
{
    int bits = 0;
    while (mask)
    {
        bits += static_cast<int>(mask & 1u);
        mask >>= 1u;
    }
    return bits;
}

std::vector<LocalInterfaceInfo> ListLocalInterfaces()
{
    std::vector<LocalInterfaceInfo> list;
    std::unordered_set<std::string> seen_cidr;

#ifdef _WIN32
    ULONG buf_len = 16 * 1024;
    std::vector<unsigned char> buf(buf_len);
    auto* adapters = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                             nullptr, adapters, &buf_len) == ERROR_BUFFER_OVERFLOW)
    {
        buf.resize(buf_len);
        adapters = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
    }
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                             nullptr, adapters, &buf_len) == NO_ERROR)
    {
        for (auto* ad = adapters; ad != nullptr; ad = ad->Next)
        {
            if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (auto* ua = ad->FirstUnicastAddress; ua != nullptr; ua = ua->Next)
            {
                if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
                const auto* sin = reinterpret_cast<const sockaddr_in*>(ua->Address.lpSockaddr);
                const std::uint32_t ip = ntohl(sin->sin_addr.s_addr);
                const auto scope = AddressScope(ip);
                if (scope == "loopback" || scope == "link-local") continue;
                const int prefix = std::clamp<int>(ua->OnLinkPrefixLength, 16, 32);
                const int scan_prefix = std::max(prefix, 22); // Cap suggested subnet at /22 (1022 hosts)
                const std::uint32_t mask = scan_prefix == 0 ? 0u : (0xffffffffu << (32 - scan_prefix));
                const std::string cidr = FormatIpv4(ip & mask) + "/" + std::to_string(scan_prefix);
                if (!seen_cidr.insert(cidr).second) continue;
                std::string ifname = ad->AdapterName ? std::string(ad->AdapterName) : "eth";
                list.push_back({ifname, FormatIpv4(ip), cidr, scope, scan_prefix});
            }
        }
    }
#else
    ifaddrs* ifa = nullptr;
    if (getifaddrs(&ifa) == 0 && ifa)
    {
        for (ifaddrs* cur = ifa; cur != nullptr; cur = cur->ifa_next)
        {
            if (!cur->ifa_addr || cur->ifa_addr->sa_family != AF_INET) continue;
            if (!(cur->ifa_flags & IFF_UP) || (cur->ifa_flags & IFF_LOOPBACK)) continue;
            const auto* sin = reinterpret_cast<const sockaddr_in*>(cur->ifa_addr);
            const std::uint32_t ip = ntohl(sin->sin_addr.s_addr);
            const auto scope = AddressScope(ip);
            if (scope == "loopback" || scope == "link-local") continue;

            int prefix = 24;
            if (cur->ifa_netmask && cur->ifa_netmask->sa_family == AF_INET)
            {
                const auto* nsin = reinterpret_cast<const sockaddr_in*>(cur->ifa_netmask);
                prefix = CountMaskBits(ntohl(nsin->sin_addr.s_addr));
            }
            // If interface has a giant mask like /8 or /16, suggest a practical /24 around local IP
            const int scan_prefix = (prefix >= 20 && prefix <= 30) ? prefix : 24;
            const std::uint32_t mask = scan_prefix == 0 ? 0u : (0xffffffffu << (32 - scan_prefix));
            const std::string cidr = FormatIpv4(ip & mask) + "/" + std::to_string(scan_prefix);
            if (!seen_cidr.insert(cidr).second) continue;
            list.push_back({cur->ifa_name ? std::string(cur->ifa_name) : "net", FormatIpv4(ip), cidr, scope, scan_prefix});
        }
        freeifaddrs(ifa);
    }
#endif

    // Prioritize private LAN interfaces (192.168.*, 10.*, 172.16-31.*) and physical names (en0/eth0/wlan0)
    auto score = [](const LocalInterfaceInfo& info) -> int {
        int s = 0;
        if (info.scope == "private") s += 100;
        if (info.ip.starts_with("192.168.")) s += 30;
        else if (info.ip.starts_with("10.")) s += 20;
        if (info.name == "en0" || info.name == "eth0" || info.name == "wlan0") s += 25;
        if (info.name.starts_with("utun") || info.name.starts_with("docker") || info.name.starts_with("br-") ||
            info.name.starts_with("bridge") || info.name.starts_with("veth"))
        {
            s -= 40;
        }
        return s;
    };
    std::sort(list.begin(), list.end(), [&](const auto& a, const auto& b) { return score(a) > score(b); });
    return list;
}

nlohmann::json InterfacesToJson(const std::vector<LocalInterfaceInfo>& list)
{
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& item : list)
    {
        arr.push_back({
            {"name", item.name},
            {"ip", item.ip},
            {"cidr", item.cidr},
            {"scope", item.scope},
        });
    }
    return arr;
}

std::unordered_map<std::string, std::string> ReadArpTable()
{
    std::unordered_map<std::string, std::string> table;
#ifdef _WIN32
    ULONG size = 0;
    GetIpNetTable(nullptr, &size, FALSE);
    if (size > 0)
    {
        std::vector<unsigned char> buf(size);
        auto* net_table = reinterpret_cast<PMIB_IPNETTABLE>(buf.data());
        if (GetIpNetTable(net_table, &size, FALSE) == NO_ERROR)
        {
            for (DWORD i = 0; i < net_table->dwNumEntries; ++i)
            {
                const auto& row = net_table->table[i];
                if (row.dwPhysAddrLen != 6) continue;
                char mac_buf[24];
                std::snprintf(mac_buf, sizeof(mac_buf), "%02X:%02X:%02X:%02X:%02X:%02X", row.bPhysAddr[0],
                              row.bPhysAddr[1], row.bPhysAddr[2], row.bPhysAddr[3], row.bPhysAddr[4], row.bPhysAddr[5]);
                const auto norm = NormalizeMac(mac_buf);
                if (norm.empty()) continue;
                in_addr addr{};
                addr.s_addr = row.dwAddr;
                char ip_buf[INET_ADDRSTRLEN]{};
                if (inet_ntop(AF_INET, &addr, ip_buf, sizeof(ip_buf)))
                {
                    table[ip_buf] = norm;
                }
            }
        }
    }
#elif defined(__linux__)
    std::ifstream file("/proc/net/arp");
    std::string line;
    std::getline(file, line); // Skip header
    while (std::getline(file, line))
    {
        std::istringstream iss(line);
        std::string ip, hw_type, flags, mac;
        if (iss >> ip >> hw_type >> flags >> mac)
        {
            const auto norm = NormalizeMac(mac);
            if (!norm.empty()) table[ip] = norm;
        }
    }
#else
    // macOS / BSD: run `arp -an` once (< 5ms)
    int pipefd[2]{};
    if (pipe(pipefd) == 0)
    {
        fcntl(pipefd[0], F_SETFD, FD_CLOEXEC);
        fcntl(pipefd[1], F_SETFD, FD_CLOEXEC);
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDOUT_FILENO);
        posix_spawn_file_actions_addclose(&actions, pipefd[0]);
        if (pipefd[1] > STDERR_FILENO) posix_spawn_file_actions_addclose(&actions, pipefd[1]);

        std::string cmd = "arp";
        std::string arg = "-an";
        char* argv[] = {cmd.data(), arg.data(), nullptr};
        pid_t pid = 0;
        const int rc = posix_spawnp(&pid, "arp", &actions, nullptr, argv, environ);
        posix_spawn_file_actions_destroy(&actions);
        close(pipefd[1]);

        if (rc == 0)
        {
            std::string out;
            std::array<char, 4096> buf{};
            for (;;)
            {
                const auto n = read(pipefd[0], buf.data(), buf.size());
                if (n <= 0) break;
                out.append(buf.data(), static_cast<std::size_t>(n));
            }
            int status = 0;
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}

            // Parse lines like: ? (192.168.1.1) at aa:bb:cc:dd:ee:ff on en0 ...
            std::istringstream iss(out);
            std::string line;
            while (std::getline(iss, line))
            {
                const auto lp = line.find('(');
                const auto rp = line.find(')', lp == std::string::npos ? 0 : lp);
                const auto at = line.find(" at ", rp == std::string::npos ? 0 : rp);
                if (lp == std::string::npos || rp == std::string::npos || at == std::string::npos) continue;
                const std::string ip = line.substr(lp + 1, rp - lp - 1);
                const auto mac_start = at + 4;
                const auto mac_end = line.find(' ', mac_start);
                const std::string raw_mac =
                    mac_end == std::string::npos ? line.substr(mac_start) : line.substr(mac_start, mac_end - mac_start);
                const auto norm = NormalizeMac(raw_mac);
                if (!norm.empty()) table[ip] = norm;
            }
        }
        close(pipefd[0]);
    }
#endif
    return table;
}

std::string ReverseName(const std::string& ip)
{
    sockaddr_in address{};
    address.sin_family = AF_INET;
    if (inet_pton(AF_INET, ip.c_str(), &address.sin_addr) != 1) return {};
    std::array<char, NI_MAXHOST> host{};
    if (getnameinfo(reinterpret_cast<const sockaddr*>(&address), sizeof(address), host.data(), host.size(), nullptr, 0,
                    NI_NAMEREQD) != 0)
    {
        return {};
    }
    return host.data();
}

#ifndef _WIN32
std::uint16_t IcmpChecksum(const void* data, std::size_t len)
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint32_t sum = 0;
    std::size_t i = 0;
    while (i + 1 < len)
    {
        sum += (static_cast<std::uint32_t>(bytes[i]) << 8) | bytes[i + 1];
        i += 2;
    }
    if (i < len) sum += static_cast<std::uint32_t>(bytes[i]) << 8;
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return static_cast<std::uint16_t>(~sum & 0xFFFFu);
}

PingResult PingViaDgramSocket(const std::string& ip, int timeout_ms, std::stop_token stop_token, bool& supported_out)
{
    supported_out = false;
    if (stop_token.stop_requested()) return {};

    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
    if (fd < 0) return {};
    supported_out = true;
    SetNonBlocking(fd);

    static std::atomic<std::uint16_t> seq_counter{1};
    const std::uint16_t seq = seq_counter.fetch_add(1);
    const std::uint16_t id = static_cast<std::uint16_t>((getpid() & 0xFFFF) ^ (seq & 0x00FF));

    std::array<std::uint8_t, 24> packet{};
    packet[0] = 8; // ICMP Echo Request
    packet[1] = 0;
    packet[4] = static_cast<std::uint8_t>((id >> 8) & 0xFF);
    packet[5] = static_cast<std::uint8_t>(id & 0xFF);
    packet[6] = static_cast<std::uint8_t>((seq >> 8) & 0xFF);
    packet[7] = static_cast<std::uint8_t>(seq & 0xFF);
    const char magic[16] = {'S', 'p', 'a', 'c', 'e', 'S', 't', 'a', 't', 'i', 'o', 'n', 'P', 'i', 'n', 'g'};
    std::memcpy(packet.data() + 8, magic, sizeof(magic));
    const std::uint16_t csum = IcmpChecksum(packet.data(), packet.size());
    packet[2] = static_cast<std::uint8_t>((csum >> 8) & 0xFF);
    packet[3] = static_cast<std::uint8_t>(csum & 0xFF);

    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    if (inet_pton(AF_INET, ip.c_str(), &dst.sin_addr) != 1)
    {
        close(fd);
        return {};
    }

    const auto started = Clock::now();
    const auto sent = sendto(fd, packet.data(), packet.size(), 0, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
    if (sent < 0)
    {
        close(fd);
        return {};
    }

    const auto deadline = started + std::chrono::milliseconds(timeout_ms);
    std::array<std::uint8_t, 256> rx{};
    PingResult result;

    while (!stop_token.stop_requested())
    {
        const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (rem <= 0) break;

        pollfd pfd{fd, POLLIN, 0};
        const int prc = poll(&pfd, 1, static_cast<int>(std::min<long long>(rem, 50)));
        if (prc == 0) continue;
        if (prc < 0)
        {
            if (errno == EINTR) continue;
            break;
        }
        if (!(pfd.revents & POLLIN)) break;

        sockaddr_in from{};
        socklen_t from_len = sizeof(from);
        const auto n = recvfrom(fd, rx.data(), rx.size(), 0, reinterpret_cast<sockaddr*>(&from), &from_len);
        if (n <= 0) continue;
        if (from.sin_addr.s_addr != dst.sin_addr.s_addr) continue;

        // macOS may include IPv4 header on DGRAM ICMP reply; Linux strips it
        std::size_t offset = 0;
        if (n >= 28 && (rx[0] >> 4) == 4)
        {
            const std::size_t ihl = static_cast<std::size_t>(rx[0] & 0x0F) * 4;
            if (ihl >= 20 && static_cast<std::size_t>(n) >= ihl + 8) offset = ihl;
        }
        if (static_cast<std::size_t>(n) >= offset + 8 && rx[offset] == 0) // Echo Reply
        {
            const std::uint16_t rx_seq =
                static_cast<std::uint16_t>((static_cast<std::uint16_t>(rx[offset + 6]) << 8) | rx[offset + 7]);
            if (rx_seq == seq)
            {
                result.reachable = true;
                result.latency_ms = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
                break;
            }
        }
    }

    close(fd);
    return result;
}

PingResult PingViaProcess(const std::string& ip, int timeout_ms, std::stop_token stop_token)
{
    if (stop_token.stop_requested()) return {};
    std::string timeout =
#ifdef __APPLE__
        std::to_string(timeout_ms);
#else
        std::to_string(std::max(1, static_cast<int>(std::ceil(timeout_ms / 1000.0))));
#endif
    std::vector<char*> arguments;
    std::string command = "ping";
    std::string numeric = "-n";
    std::string count = "-c";
    std::string one = "1";
    std::string wait = "-W";
    std::string target = ip;
    for (auto* value : {&command, &numeric, &count, &one, &wait, &timeout, &target}) arguments.push_back(value->data());
    arguments.push_back(nullptr);
    int descriptors[2]{};
    if (pipe(descriptors) != 0) return {};
    fcntl(descriptors[0], F_SETFD, FD_CLOEXEC);
    fcntl(descriptors[1], F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, descriptors[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, descriptors[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, descriptors[0]);
    if (descriptors[1] > STDERR_FILENO) posix_spawn_file_actions_addclose(&actions, descriptors[1]);
    pid_t process = 0;
    const auto spawned = posix_spawnp(&process, "ping", &actions, nullptr, arguments.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(descriptors[1]);
    if (spawned != 0)
    {
        close(descriptors[0]);
        return {};
    }
    fcntl(descriptors[0], F_SETFL, fcntl(descriptors[0], F_GETFL, 0) | O_NONBLOCK);
    std::string output;
    std::array<char, 512> buffer{};
    int status = -1;
    bool timed_out = false;
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms + 300);
    while (!stop_token.stop_requested())
    {
        const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (rem <= 0) break;
        pollfd pfd{descriptors[0], POLLIN, 0};
        poll(&pfd, 1, static_cast<int>(std::min<long long>(rem, 40)));
        for (;;)
        {
            const auto bytes = read(descriptors[0], buffer.data(), buffer.size());
            if (bytes <= 0) break;
            output.append(buffer.data(), static_cast<std::size_t>(bytes));
        }
        const auto waited = waitpid(process, &status, WNOHANG);
        if (waited == process)
        {
            process = 0;
            break;
        }
    }
    if (process)
    {
        timed_out = true;
        kill(process, SIGKILL);
        while (waitpid(process, &status, 0) < 0 && errno == EINTR) {}
    }
    for (;;)
    {
        const auto bytes = read(descriptors[0], buffer.data(), buffer.size());
        if (bytes <= 0) break;
        output.append(buffer.data(), static_cast<std::size_t>(bytes));
    }
    close(descriptors[0]);
    if (timed_out || stop_token.stop_requested() || !WIFEXITED(status) || WEXITSTATUS(status) != 0) return {};
    PingResult result{true, std::nullopt};
    static const std::regex kTimeRegex(R"(time[=<]([0-9]+(?:\.[0-9]+)?)\s*ms)", std::regex::icase);
    std::smatch match;
    if (std::regex_search(output, match, kTimeRegex))
    {
        result.latency_ms = std::stod(match[1].str());
    }
    return result;
}
#endif

PingResult PingFast(const std::string& ip, int timeout_ms, std::stop_token stop_token)
{
#ifdef _WIN32
    if (stop_token.stop_requested()) return {};
    const auto handle = IcmpCreateFile();
    if (handle == INVALID_HANDLE_VALUE) return {};
    in_addr address{};
    inet_pton(AF_INET, ip.c_str(), &address);
    std::array<char, sizeof(ICMP_ECHO_REPLY) + 64> reply{};
    const char payload[] = "space-station";
    const auto count = IcmpSendEcho(handle, address.s_addr, const_cast<char*>(payload), sizeof(payload), nullptr,
                                    reply.data(), static_cast<DWORD>(reply.size()), timeout_ms);
    PingResult result;
    if (count)
    {
        const auto* echo = reinterpret_cast<const ICMP_ECHO_REPLY*>(reply.data());
        result.reachable = echo->Status == IP_SUCCESS;
        if (result.reachable) result.latency_ms = static_cast<double>(echo->RoundTripTime);
    }
    IcmpCloseHandle(handle);
    return result;
#else
    static std::atomic<int> dgram_mode{0}; // 0 = untested, 1 = supported, -1 = fallback to ping
    const int mode = dgram_mode.load();
    if (mode >= 0)
    {
        bool supported = false;
        auto res = PingViaDgramSocket(ip, timeout_ms, stop_token, supported);
        if (supported)
        {
            if (mode == 0) dgram_mode.store(1);
            return res;
        }
        dgram_mode.store(-1);
    }
    return PingViaProcess(ip, timeout_ms, stop_token);
#endif
}

// Probes up to 64 TCP ports on a single host concurrently using ONE poll()/WSAPoll() loop!
BatchProbeResult ProbePortsBatch(const std::string& ip,
                                 const std::vector<int>& ports,
                                 int timeout_ms,
                                 std::stop_token stop_token)
{
    BatchProbeResult out;
    if (ports.empty() || stop_token.stop_requested()) return out;

    in_addr dst_addr{};
    if (inet_pton(AF_INET, ip.c_str(), &dst_addr) != 1) return out;

    struct PendingSocket
    {
        int port = 0;
        SocketFd fd = kInvalidFd;
        Clock::time_point started;
        bool done = false;
    };

    constexpr std::size_t kBatchSize = 64;
    for (std::size_t offset = 0; offset < ports.size() && !stop_token.stop_requested(); offset += kBatchSize)
    {
        const std::size_t count = std::min(kBatchSize, ports.size() - offset);
        std::vector<PendingSocket> batch;
        batch.reserve(count);

        for (std::size_t i = 0; i < count; ++i)
        {
            const int port = ports[offset + i];
            SocketFd fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (fd == kInvalidFd) continue;
            SetNonBlocking(fd);

            sockaddr_in sin{};
            sin.sin_family = AF_INET;
            sin.sin_port = htons(static_cast<std::uint16_t>(port));
            sin.sin_addr = dst_addr;

            const auto now = Clock::now();
            const int rc = ::connect(fd, reinterpret_cast<const sockaddr*>(&sin), sizeof(sin));
            if (rc == 0)
            {
                const double ms = std::chrono::duration<double, std::milli>(Clock::now() - now).count();
                out.open_ports.push_back(PortResult{port, true, ms, {}, {}, {}});
                if (!out.min_latency_ms || ms < *out.min_latency_ms) out.min_latency_ms = ms;
                CloseFd(fd);
                continue;
            }
#ifdef _WIN32
            const int err = WSAGetLastError();
            const bool in_prog = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS || err == WSAEALREADY);
            if (err == WSAECONNREFUSED) out.rst_detected = true;
#else
            const int err = errno;
            const bool in_prog = (err == EINPROGRESS || err == EWOULDBLOCK || err == EALREADY);
            if (err == ECONNREFUSED) out.rst_detected = true;
#endif
            if (!in_prog)
            {
                CloseFd(fd);
                continue;
            }
            batch.push_back(PendingSocket{port, fd, now, false});
        }

        if (batch.empty()) continue;

        const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
        std::size_t remaining = batch.size();

        while (remaining > 0 && !stop_token.stop_requested())
        {
            const auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            if (rem_ms <= 0) break;

#ifdef _WIN32
            std::vector<WSAPOLLFD> pfds;
#else
            std::vector<pollfd> pfds;
#endif
            std::vector<std::size_t> map_idx;
            pfds.reserve(remaining);
            map_idx.reserve(remaining);
            for (std::size_t i = 0; i < batch.size(); ++i)
            {
                if (batch[i].done) continue;
                pfds.push_back({batch[i].fd, POLLOUT, 0});
                map_idx.push_back(i);
            }
            if (pfds.empty()) break;

            const int wait_ms = static_cast<int>(std::min<long long>(rem_ms, 50));
#ifdef _WIN32
            const int ready = WSAPoll(pfds.data(), static_cast<ULONG>(pfds.size()), wait_ms);
#else
            const int ready = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), wait_ms);
#endif
            if (ready == 0) continue;
            if (ready < 0)
            {
#ifndef _WIN32
                if (errno == EINTR) continue;
#endif
                break;
            }

            const auto now = Clock::now();
            for (std::size_t k = 0; k < pfds.size(); ++k)
            {
                if (pfds[k].revents == 0) continue;
                auto& item = batch[map_idx[k]];
                int so_err = 0;
#ifdef _WIN32
                int len = sizeof(so_err);
#else
                socklen_t len = sizeof(so_err);
#endif
                const bool ok =
                    getsockopt(item.fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &len) == 0 && so_err == 0;
                if (ok)
                {
                    const double ms = std::chrono::duration<double, std::milli>(now - item.started).count();
                    out.open_ports.push_back(PortResult{item.port, true, ms, {}, {}, {}});
                    if (!out.min_latency_ms || ms < *out.min_latency_ms) out.min_latency_ms = ms;
                }
                else
                {
#ifdef _WIN32
                    if (so_err == WSAECONNREFUSED) out.rst_detected = true;
#else
                    if (so_err == ECONNREFUSED) out.rst_detected = true;
#endif
                }
                CloseFd(item.fd);
                item.fd = kInvalidFd;
                item.done = true;
                --remaining;
            }
        }

        for (auto& item : batch)
        {
            if (item.fd != kInvalidFd) CloseFd(item.fd);
        }
    }

    std::sort(out.open_ports.begin(), out.open_ports.end(), [](const auto& a, const auto& b) { return a.port < b.port; });
    return out;
}

void ProbePortBanner(const std::string& ip, PortResult& port_res, int timeout_ms, std::stop_token stop_token)
{
    if (stop_token.stop_requested()) return;
    const bool is_https = IsHttpsPort(port_res.port);
    const bool is_http = IsHttpPort(port_res.port);
    const bool is_banner = IsBannerFirstPort(port_res.port);
    if (!is_https && !is_http && !is_banner) return;

    SocketFd fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == kInvalidFd) return;
    SetNonBlocking(fd);

    sockaddr_in sin{};
    sin.sin_family = AF_INET;
    sin.sin_port = htons(static_cast<std::uint16_t>(port_res.port));
    if (inet_pton(AF_INET, ip.c_str(), &sin.sin_addr) != 1)
    {
        CloseFd(fd);
        return;
    }

    const auto deadline = Clock::now() + std::chrono::milliseconds(std::clamp(timeout_ms, 250, 900));
    auto poll_one = [&](short events) -> bool {
        while (!stop_token.stop_requested())
        {
            const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            if (rem <= 0) return false;
#ifdef _WIN32
            WSAPOLLFD pfd{fd, events, 0};
            const int rc = WSAPoll(&pfd, 1, static_cast<int>(std::min<long long>(rem, 50)));
#else
            pollfd pfd{fd, events, 0};
            const int rc = ::poll(&pfd, 1, static_cast<int>(std::min<long long>(rem, 50)));
#endif
            if (rc > 0) return (pfd.revents & events) != 0;
            if (rc < 0) return false;
        }
        return false;
    };

    if (::connect(fd, reinterpret_cast<const sockaddr*>(&sin), sizeof(sin)) != 0)
    {
        if (!poll_one(POLLOUT))
        {
            CloseFd(fd);
            return;
        }
        int so_err = 0;
#ifdef _WIN32
        int len = sizeof(so_err);
#else
        socklen_t len = sizeof(so_err);
#endif
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &len) != 0 || so_err != 0)
        {
            CloseFd(fd);
            return;
        }
    }

    if (is_https)
    {
        SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
        if (!ctx)
        {
            CloseFd(fd);
            return;
        }
        SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, nullptr);
        SSL* ssl = SSL_new(ctx);
        if (!ssl)
        {
            SSL_CTX_free(ctx);
            CloseFd(fd);
            return;
        }
        SSL_set_fd(ssl, static_cast<int>(fd));
        SSL_set_tlsext_host_name(ssl, ip.c_str());

        bool tls_ok = false;
        while (!stop_token.stop_requested() && Clock::now() < deadline)
        {
            const int rc = SSL_connect(ssl);
            if (rc == 1)
            {
                tls_ok = true;
                break;
            }
            const int err = SSL_get_error(ssl, rc);
            if (err == SSL_ERROR_WANT_READ) { if (!poll_one(POLLIN)) break; }
            else if (err == SSL_ERROR_WANT_WRITE) { if (!poll_one(POLLOUT)) break; }
            else break;
        }

        if (tls_ok)
        {
            const std::string req = "GET / HTTP/1.1\r\nHost: " + ip + "\r\nUser-Agent: SpaceStation/1.0\r\nConnection: close\r\n\r\n";
            SSL_write(ssl, req.data(), static_cast<int>(req.size()));
            std::string resp;
            std::array<char, 2048> buf{};
            while (resp.size() < 8192 && !stop_token.stop_requested() && Clock::now() < deadline)
            {
                const int n = SSL_read(ssl, buf.data(), static_cast<int>(buf.size()));
                if (n > 0)
                {
                    resp.append(buf.data(), static_cast<std::size_t>(n));
                    if (resp.find("</title>") != std::string::npos || resp.find("</TITLE>") != std::string::npos) break;
                    continue;
                }
                const int err = SSL_get_error(ssl, n);
                if (err == SSL_ERROR_WANT_READ) { if (!poll_one(POLLIN)) break; }
                else if (err == SSL_ERROR_WANT_WRITE) { if (!poll_one(POLLOUT)) break; }
                else break;
            }
            ExtractHttpSummary(resp, port_res.http_server, port_res.http_title);
        }

        SSL_shutdown(ssl);
        SSL_free(ssl);
        SSL_CTX_free(ctx);
        CloseFd(fd);
        return;
    }

    if (is_http)
    {
        const std::string req = "GET / HTTP/1.1\r\nHost: " + ip + "\r\nUser-Agent: SpaceStation/1.0\r\nConnection: close\r\n\r\n";
        ::send(fd, req.data(), req.size(), 0);
        std::string resp;
        std::array<char, 2048> buf{};
        while (resp.size() < 8192 && !stop_token.stop_requested() && Clock::now() < deadline)
        {
            if (!poll_one(POLLIN)) break;
            const auto n = ::recv(fd, buf.data(), buf.size(), 0);
            if (n <= 0) break;
            resp.append(buf.data(), static_cast<std::size_t>(n));
            if (resp.find("</title>") != std::string::npos || resp.find("</TITLE>") != std::string::npos) break;
        }
        ExtractHttpSummary(resp, port_res.http_server, port_res.http_title);
        CloseFd(fd);
        return;
    }

    // Banner-first service (SSH, FTP, SMTP, VNC, etc.)
    if (poll_one(POLLIN))
    {
        std::array<char, 256> buf{};
        const auto n = ::recv(fd, buf.data(), buf.size(), 0);
        if (n > 0)
        {
            port_res.banner = SanitizeSingleLineBanner(std::string(buf.data(), static_cast<std::size_t>(n)), 80);
        }
    }
    CloseFd(fd);
}

nlohmann::json OpenPortsToJson(const std::vector<PortResult>& open_ports)
{
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& item : open_ports)
    {
        nlohmann::json obj{
            {"port", item.port},
            {"service", ServiceName(item.port)},
            {"latencyMs", std::round(item.latency_ms * 10.0) / 10.0},
        };
        if (!item.banner.empty()) obj["banner"] = item.banner;
        if (!item.http_title.empty()) obj["httpTitle"] = item.http_title;
        if (!item.http_server.empty()) obj["httpServer"] = item.http_server;
        arr.push_back(std::move(obj));
    }
    return arr;
}

ScanRequest ParseRequest(const nlohmann::json& value)
{
    ScanRequest request;
    request.target = value.value("cidr", "");
    request.timeout_ms = std::clamp(value.value("timeoutMs", 600), 150, 5000);
    request.concurrency = std::clamp(value.value("concurrency", 48), 1, 128);
    request.resolve_names = value.value("resolveNames", true);
    request.grab_banners = value.value("grabBanners", true);
    if (const auto ports = value.find("ports"); ports != value.end() && ports->is_array())
    {
        for (const auto& item : *ports)
        {
            if (!item.is_number_integer()) continue;
            const auto port = item.get<int>();
            if (port >= 1 && port <= 65535 &&
                std::find(request.ports.begin(), request.ports.end(), port) == request.ports.end())
            {
                request.ports.push_back(port);
            }
            if (request.ports.size() >= kMaximumQuickPorts) break;
        }
    }
    return request;
}

void RunScan(std::stop_token stop_token,
             std::weak_ptr<drogon::WebSocketConnection> weak_connection,
             ScanRequest request)
{
    try
    {
        const auto scan_started = Clock::now();
        const auto addresses = ExpandTargets(request.target);
        const auto local_ifs = ListLocalInterfaces();
        std::unordered_set<std::string> local_ips;
        for (const auto& iface : local_ifs) local_ips.insert(iface.ip);
        const auto initial_arp = ReadArpTable();

        if (const auto connection = weak_connection.lock())
        {
            connection->send(nlohmann::json({{"type", "started"}, {"total", addresses.size()}}).dump());
        }

        std::atomic<std::size_t> cursor{0};
        std::atomic<std::size_t> scanned{0};
        std::atomic<std::size_t> reachable{0};
        std::mutex send_mutex;
        std::mutex online_mutex;
        std::vector<std::string> online_ips;

        const auto worker_count = std::min<std::size_t>(request.concurrency, addresses.size());
        {
            std::vector<std::jthread> workers;
            workers.reserve(worker_count);
            for (std::size_t worker = 0; worker < worker_count; ++worker)
            {
                workers.emplace_back([&, stop_token](std::stop_token) {
                    while (!stop_token.stop_requested())
                    {
                        const auto index = cursor.fetch_add(1);
                        if (index >= addresses.size()) break;
                        const auto& ip = addresses[index];

                        const auto ping = PingFast(ip, request.timeout_ms, stop_token);
                        auto probe = ProbePortsBatch(ip, request.ports, std::min(request.timeout_ms, 1000), stop_token);
                        if (stop_token.stop_requested()) break;

                        const bool online = ping.reachable || !probe.open_ports.empty() || probe.rst_detected;
                        if (online && request.grab_banners && !probe.open_ports.empty())
                        {
                            for (auto& port_item : probe.open_ports)
                            {
                                if (stop_token.stop_requested()) break;
                                ProbePortBanner(ip, port_item, 550, stop_token);
                            }
                        }
                        if (stop_token.stop_requested()) break;

                        std::string detect_by;
                        if (ping.reachable && !probe.open_ports.empty()) detect_by = "icmp+tcp";
                        else if (ping.reachable) detect_by = "icmp";
                        else if (!probe.open_ports.empty()) detect_by = "tcp";
                        else if (probe.rst_detected) detect_by = "tcp-rst";

                        std::string mac;
                        std::string vendor;
                        if (const auto it = initial_arp.find(ip); it != initial_arp.end())
                        {
                            mac = it->second;
                            vendor = LookupOuiVendor(mac);
                        }

                        if (online)
                        {
                            reachable.fetch_add(1);
                            std::lock_guard lock(online_mutex);
                            online_ips.push_back(ip);
                        }

                        const auto latency = ping.latency_ms ? ping.latency_ms : probe.min_latency_ms;
                        nlohmann::json result{
                            {"type", "result"},
                            {"ip", ip},
                            {"reachable", online},
                            {"isLocal", local_ips.count(ip) > 0},
                            {"detectedBy", detect_by},
                            {"hostname", ""},
                            {"mac", mac},
                            {"vendor", vendor},
                            {"scope", AddressScope(ParseIpv4(ip))},
                            {"openPorts", OpenPortsToJson(probe.open_ports)},
                        };
                        if (latency) result["latencyMs"] = std::round(*latency * 10.0) / 10.0;
                        else result["latencyMs"] = nullptr;

                        const auto done = scanned.fetch_add(1) + 1;
                        result["scanned"] = done;
                        result["total"] = addresses.size();

                        if (const auto connection = weak_connection.lock())
                        {
                            std::lock_guard lock(send_mutex);
                            connection->send(result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
                        }
                    }
                });
            }
        }

        // Refresh ARP cache after scan so newly pinged LAN hosts immediately get MAC & Vendor!
        if (!stop_token.stop_requested() && !online_ips.empty())
        {
            const auto fresh_arp = ReadArpTable();
            nlohmann::json arp_entries = nlohmann::json::array();
            for (const auto& ip : online_ips)
            {
                if (const auto it = fresh_arp.find(ip); it != fresh_arp.end())
                {
                    arp_entries.push_back({{"ip", ip}, {"mac", it->second}, {"vendor", LookupOuiVendor(it->second)}});
                }
            }
            if (!arp_entries.empty())
            {
                if (const auto connection = weak_connection.lock())
                {
                    std::lock_guard lock(send_mutex);
                    connection->send(nlohmann::json({{"type", "arp_update"}, {"entries", std::move(arp_entries)}}).dump());
                }
            }
        }

        // Non-blocking parallel Reverse DNS pass on online hosts only (doesn't slow down IP discovery!)
        if (!stop_token.stop_requested() && request.resolve_names && !online_ips.empty())
        {
            std::atomic<std::size_t> dns_cursor{0};
            const std::size_t dns_workers = std::min<std::size_t>(16, online_ips.size());
            std::vector<std::jthread> resolvers;
            resolvers.reserve(dns_workers);
            for (std::size_t w = 0; w < dns_workers; ++w)
            {
                resolvers.emplace_back([&, stop_token](std::stop_token) {
                    while (!stop_token.stop_requested())
                    {
                        const auto idx = dns_cursor.fetch_add(1);
                        if (idx >= online_ips.size()) break;
                        const auto& ip = online_ips[idx];
                        const auto name = ReverseName(ip);
                        if (!name.empty() && !stop_token.stop_requested())
                        {
                            if (const auto connection = weak_connection.lock())
                            {
                                std::lock_guard lock(send_mutex);
                                connection->send(
                                    nlohmann::json({{"type", "host_update"}, {"ip", ip}, {"hostname", name}}).dump());
                            }
                        }
                    }
                });
            }
        }

        const auto elapsed_ms = std::chrono::duration<double, std::milli>(Clock::now() - scan_started).count();
        if (const auto connection = weak_connection.lock())
        {
            connection->send(nlohmann::json({
                                                {"type", stop_token.stop_requested() ? "cancelled" : "complete"},
                                                {"scanned", scanned.load()},
                                                {"total", addresses.size()},
                                                {"reachable", reachable.load()},
                                                {"elapsedMs", std::round(elapsed_ms)},
                                            })
                                 .dump());
        }
    }
    catch (const std::exception& error)
    {
        if (const auto connection = weak_connection.lock())
        {
            connection->send(nlohmann::json({{"type", "error"}, {"message", error.what()}}).dump());
        }
    }
}

void RunDeepPortScan(std::stop_token stop_token,
                     std::weak_ptr<drogon::WebSocketConnection> weak_connection,
                     DeepPortScanRequest request)
{
    try
    {
        const auto started = Clock::now();
        ParseIpv4(request.ip); // Validate IPv4
        if (request.ports.empty())
        {
            throw std::runtime_error("请指定至少一个要扫描的端口。");
        }

        std::vector<PortResult> all_open;
        constexpr std::size_t kChunk = 64;
        std::size_t scanned = 0;

        for (std::size_t offset = 0; offset < request.ports.size() && !stop_token.stop_requested(); offset += kChunk)
        {
            const std::size_t end = std::min(offset + kChunk, request.ports.size());
            std::vector<int> slice(request.ports.begin() + static_cast<std::ptrdiff_t>(offset),
                                   request.ports.begin() + static_cast<std::ptrdiff_t>(end));
            auto batch = ProbePortsBatch(request.ip, slice, request.timeout_ms, stop_token);
            if (request.grab_banners)
            {
                for (auto& p : batch.open_ports)
                {
                    if (stop_token.stop_requested()) break;
                    ProbePortBanner(request.ip, p, 550, stop_token);
                }
            }
            for (auto& p : batch.open_ports) all_open.push_back(std::move(p));
            scanned = end;

            if (const auto connection = weak_connection.lock())
            {
                connection->send(nlohmann::json({
                                                    {"type", "port_scan_progress"},
                                                    {"ip", request.ip},
                                                    {"scanned", scanned},
                                                    {"total", request.ports.size()},
                                                    {"openPorts", OpenPortsToJson(all_open)},
                                                })
                                     .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
            }
        }

        const auto elapsed_ms = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
        if (const auto connection = weak_connection.lock())
        {
            connection->send(nlohmann::json({
                                                {"type", stop_token.stop_requested() ? "port_scan_cancelled" : "port_scan_complete"},
                                                {"ip", request.ip},
                                                {"scanned", scanned},
                                                {"total", request.ports.size()},
                                                {"openPorts", OpenPortsToJson(all_open)},
                                                {"elapsedMs", std::round(elapsed_ms)},
                                            })
                                 .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        }
    }
    catch (const std::exception& error)
    {
        if (const auto connection = weak_connection.lock())
        {
            connection->send(nlohmann::json({{"type", "error"}, {"message", error.what()}}).dump());
        }
    }
}
} // namespace

NetworkScanWebSocketController::NetworkScanWebSocketController()
    : cleanup_worker_([this](std::stop_token token) { CleanupTasks(token); })
{
}

NetworkScanWebSocketController::~NetworkScanWebSocketController()
{
    StopAll();
}

void NetworkScanWebSocketController::QueueStop(std::shared_ptr<ScanTask> task)
{
    if (!task) return;
    {
        std::lock_guard lock(tasks_mutex_);
        active_tasks_.erase(task);
    }
    if (task->worker.joinable()) task->worker.request_stop();
    {
        std::lock_guard lock(cleanup_mutex_);
        cleanup_queue_.push_back(std::move(task));
    }
    cleanup_condition_.notify_one();
}

void NetworkScanWebSocketController::CleanupTasks(std::stop_token token)
{
    while (true)
    {
        std::shared_ptr<ScanTask> task;
        {
            std::unique_lock lock(cleanup_mutex_);
            cleanup_condition_.wait(lock, [&] { return token.stop_requested() || !cleanup_queue_.empty(); });
            if (cleanup_queue_.empty()) return;
            task = std::move(cleanup_queue_.front());
            cleanup_queue_.pop_front();
        }
        if (task->worker.joinable())
        {
            task->worker.request_stop();
            task->worker.join();
        }
    }
}

void NetworkScanWebSocketController::StopAll()
{
    if (!cleanup_worker_.joinable()) return;
    std::vector<std::shared_ptr<ScanTask>> remaining;
    {
        std::lock_guard lock(tasks_mutex_);
        remaining.assign(active_tasks_.begin(), active_tasks_.end());
        active_tasks_.clear();
    }
    for (auto& task : remaining)
    {
        if (task->worker.joinable()) task->worker.request_stop();
        std::lock_guard lock(cleanup_mutex_);
        cleanup_queue_.push_back(std::move(task));
    }
    {
        std::lock_guard lock(cleanup_mutex_);
        cleanup_worker_.request_stop();
    }
    cleanup_condition_.notify_one();
    cleanup_worker_.join();
}

void NetworkScanWebSocketController::handleNewConnection(const drogon::HttpRequestPtr& request,
                                                         const drogon::WebSocketConnectionPtr& connection)
{
    if (!request->isOnSecureConnection() && !request->peerAddr().isLoopbackIp())
    {
        connection->shutdown(drogon::CloseCode::kViolation, "Network scan requires HTTPS");
        return;
    }
    connection->setContext(std::make_shared<ScanState>());
    const auto interfaces = InterfacesToJson(ListLocalInterfaces());
    connection->send(nlohmann::json({{"type", "ready"}, {"interfaces", interfaces}}).dump());
}

void NetworkScanWebSocketController::handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                                                      std::string&& message,
                                                      const drogon::WebSocketMessageType& type)
{
    const auto state = connection->getContext<ScanState>();
    if (!state || type != drogon::WebSocketMessageType::Text || message.size() > 64 * 1024) return;
    const auto payload = nlohmann::json::parse(message, nullptr, false);
    if (!payload.is_object())
    {
        connection->send(nlohmann::json({{"type", "error"}, {"message", "扫描请求格式无效。"}}).dump());
        return;
    }
    try
    {
        const auto action = payload.value("type", "");
        if (action == "interfaces")
        {
            connection->send(
                nlohmann::json({{"type", "interfaces"}, {"interfaces", InterfacesToJson(ListLocalInterfaces())}}).dump());
            return;
        }
        if (action == "cancel")
        {
            QueueStop(std::exchange(state->task, {}));
            return;
        }
        if (action == "port_scan")
        {
            QueueStop(std::exchange(state->task, {}));
            DeepPortScanRequest req;
            req.ip = payload.value("ip", "");
            req.timeout_ms = std::clamp(payload.value("timeoutMs", 500), 150, 3000);
            req.grab_banners = payload.value("grabBanners", true);
            const auto port_spec = payload.value("portSpec", "");
            if (!port_spec.empty())
            {
                req.ports = ParsePortSpec(port_spec, kMaximumDeepPorts);
            }
            else if (payload.contains("ports") && payload["ports"].is_array())
            {
                for (const auto& item : payload["ports"])
                {
                    if (item.is_number_integer())
                    {
                        const int p = item.get<int>();
                        if (p >= 1 && p <= 65535) req.ports.push_back(p);
                    }
                    if (req.ports.size() >= kMaximumDeepPorts) break;
                }
            }
            ParseIpv4(req.ip);
            auto task = std::make_shared<ScanTask>();
            task->worker = std::jthread(
                [weak = std::weak_ptr<drogon::WebSocketConnection>(connection), req = std::move(req)](std::stop_token token) mutable {
                    RunDeepPortScan(token, std::move(weak), std::move(req));
                });
            {
                std::lock_guard lock(tasks_mutex_);
                active_tasks_.insert(task);
            }
            state->task = std::move(task);
            return;
        }
        if (action != "scan") return;
        QueueStop(std::exchange(state->task, {}));
        auto request = ParseRequest(payload);
        ExpandTargets(request.target);
        auto task = std::make_shared<ScanTask>();
        task->worker = std::jthread([weak = std::weak_ptr<drogon::WebSocketConnection>(connection),
                                     request = std::move(request)](std::stop_token token) mutable {
            RunScan(token, std::move(weak), std::move(request));
        });
        {
            std::lock_guard lock(tasks_mutex_);
            active_tasks_.insert(task);
        }
        state->task = std::move(task);
    }
    catch (const std::exception& error)
    {
        connection->send(nlohmann::json({{"type", "error"}, {"message", error.what()}}).dump());
    }
}

void NetworkScanWebSocketController::handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection)
{
    if (const auto state = connection->getContext<ScanState>(); state && state->task)
    {
        QueueStop(std::exchange(state->task, {}));
    }
    connection->clearContext();
    logI("Network scan WebSocket closed");
}
} // namespace spacestation::network
