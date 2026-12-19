#include "netdebug/net_debug_websocket.hpp"

#include "logging/logger.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace spacestation::netdebug
{
namespace
{
#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#else
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;
#endif

constexpr std::size_t kMaxFrameAccumBytes = 4ULL * 1024ULL * 1024ULL; // 4 MB per WS frame

void CloseSocket(SocketHandle fd)
{
    if (fd == kInvalidSocket) return;
#ifdef _WIN32
    closesocket(fd);
#else
    ::close(fd);
#endif
}

bool SetNonBlocking(SocketHandle fd, bool non_blocking)
{
#ifdef _WIN32
    u_long mode = non_blocking ? 1UL : 0UL;
    return ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, non_blocking ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK)) == 0;
#endif
}

int PollSingle(SocketHandle fd, short events, int timeout_ms, short* revents_out = nullptr)
{
#ifdef _WIN32
    WSAPOLLFD pfd{};
    pfd.fd = fd;
    pfd.events = events;
    const int rc = WSAPoll(&pfd, 1, timeout_ms);
    if (revents_out) *revents_out = pfd.revents;
    return rc;
#else
    pollfd pfd{};
    pfd.fd = fd;
    pfd.events = events;
    const int rc = ::poll(&pfd, 1, timeout_ms);
    if (revents_out) *revents_out = pfd.revents;
    return rc;
#endif
}

int LastSocketError()
{
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

bool IsWouldBlock(int err)
{
#ifdef _WIN32
    return err == WSAEWOULDBLOCK || err == WSAEINPROGRESS;
#else
    return err == EAGAIN || err == EWOULDBLOCK || err == EINPROGRESS;
#endif
}

std::string NowIsoUtc()
{
    const auto now = std::chrono::system_clock::now();
    const auto t = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &t);
#else
    gmtime_r(&t, &utc);
#endif
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    std::ostringstream oss;
    oss << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S") << '.' << std::setw(3) << std::setfill('0') << ms << 'Z';
    return oss.str();
}

std::string Trim(std::string_view input)
{
    std::size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) ++start;
    std::size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) --end;
    return std::string(input.substr(start, end - start));
}

std::string ToLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string ToUpper(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

std::string JsonString(const nlohmann::json& j, const char* key, const std::string& fallback = {})
{
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    if (it != j.end() && it->is_string()) return it->get<std::string>();
    return fallback;
}

bool JsonBool(const nlohmann::json& j, const char* key, bool fallback)
{
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    if (it != j.end() && it->is_boolean()) return it->get<bool>();
    return fallback;
}

int JsonInt(const nlohmann::json& j, const char* key, int fallback)
{
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    if (it != j.end() && it->is_number_integer()) return it->get<int>();
    return fallback;
}

std::string Base64Encode(const std::string& input)
{
    if (input.empty()) return {};
    const std::size_t out_len = 4 * ((input.size() + 2) / 3);
    std::string out(out_len, '\0');
    const int written = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()),
                                        reinterpret_cast<const unsigned char*>(input.data()),
                                        static_cast<int>(input.size()));
    if (written < 0) return {};
    out.resize(static_cast<std::size_t>(written));
    return out;
}

std::string Base64Decode(const std::string& input)
{
    std::string clean;
    clean.reserve(input.size());
    for (unsigned char c : input)
    {
        if (!std::isspace(c)) clean.push_back(static_cast<char>(c));
    }
    if (clean.empty()) return {};
    std::string out((clean.size() * 3) / 4 + 4, '\0');
    const int len = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(out.data()),
                                    reinterpret_cast<const unsigned char*>(clean.data()),
                                    static_cast<int>(clean.size()));
    if (len < 0) throw std::invalid_argument("Base64 数据无效。");
    std::size_t actual = static_cast<std::size_t>(len);
    if (!clean.empty() && clean.back() == '=') --actual;
    if (clean.size() >= 2 && clean[clean.size() - 2] == '=') --actual;
    out.resize(actual);
    return out;
}

std::string HexDecode(const std::string& input)
{
    std::string hex;
    hex.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(input[i]);
        if (std::isspace(c) || c == ',' || c == '-' || c == ':') continue;
        if (c == '0' && i + 1 < input.size() && (input[i + 1] == 'x' || input[i + 1] == 'X'))
        {
            ++i;
            continue;
        }
        if (!std::isxdigit(c))
        {
            throw std::invalid_argument("十六进制内容包含非法字符。");
        }
        hex.push_back(static_cast<char>(c));
    }
    if (hex.size() % 2 != 0)
    {
        throw std::invalid_argument("十六进制字节长度必须为偶数。");
    }
    std::string out;
    out.reserve(hex.size() / 2);
    auto nibble = [](char ch) -> unsigned char {
        if (ch >= '0' && ch <= '9') return static_cast<unsigned char>(ch - '0');
        if (ch >= 'a' && ch <= 'f') return static_cast<unsigned char>(ch - 'a' + 10);
        return static_cast<unsigned char>(ch - 'A' + 10);
    };
    for (std::size_t i = 0; i < hex.size(); i += 2)
    {
        out.push_back(static_cast<char>((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
    }
    return out;
}

std::string SanitizeUtf8Preview(const std::string& raw)
{
    std::string out;
    out.reserve(raw.size());
    const auto* bytes = reinterpret_cast<const unsigned char*>(raw.data());
    const std::size_t len = raw.size();
    std::size_t i = 0;
    while (i < len)
    {
        const unsigned char c = bytes[i];
        if (c == 0)
        {
            out.append("\xEF\xBF\xBD");
            ++i;
        }
        else if (c <= 0x7F)
        {
            out.push_back(static_cast<char>(c));
            ++i;
        }
        else if ((c & 0xE0) == 0xC0 && i + 1 < len && (bytes[i + 1] & 0xC0) == 0x80)
        {
            out.append(raw, i, 2);
            i += 2;
        }
        else if ((c & 0xF0) == 0xE0 && i + 2 < len && (bytes[i + 1] & 0xC0) == 0x80 && (bytes[i + 2] & 0xC0) == 0x80)
        {
            out.append(raw, i, 3);
            i += 3;
        }
        else if ((c & 0xF8) == 0xF0 && i + 3 < len && (bytes[i + 1] & 0xC0) == 0x80 && (bytes[i + 2] & 0xC0) == 0x80 &&
                 (bytes[i + 3] & 0xC0) == 0x80)
        {
            out.append(raw, i, 4);
            i += 4;
        }
        else
        {
            out.append("\xEF\xBF\xBD");
            ++i;
        }
    }
    return out;
}

std::string UrlEncodeComponent(const std::string& input)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 3 / 2);
    for (unsigned char c : input)
    {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
        {
            out.push_back(static_cast<char>(c));
        }
        else
        {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

struct CurlEasyGuard
{
    CURL* handle{nullptr};
    ~CurlEasyGuard()
    {
        if (handle) curl_easy_cleanup(handle);
    }
};

struct CurlSlistGuard
{
    curl_slist* list{nullptr};
    ~CurlSlistGuard()
    {
        if (list) curl_slist_free_all(list);
    }
    void Append(const std::string& h) { list = curl_slist_append(list, h.c_str()); }
};

struct OutboundItem
{
    std::string kind; // "send" | "ping" | "disconnect"
    std::string format; // "text" | "hex" | "base64"
    std::string data;
    std::string line_ending; // "none" | "lf" | "crlf"
};

void SendWsJson(const drogon::WebSocketConnectionPtr& conn, const nlohmann::json& payload)
{
    if (!conn || !conn->connected()) return;
    try
    {
        conn->send(payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }
    catch (...)
    {
    }
}

std::string SockAddrToString(const sockaddr* addr)
{
    if (!addr) return {};
    char ip[INET6_ADDRSTRLEN] = {};
    int port = 0;
    if (addr->sa_family == AF_INET)
    {
        const auto* s4 = reinterpret_cast<const sockaddr_in*>(addr);
        inet_ntop(AF_INET, &s4->sin_addr, ip, sizeof(ip));
        port = ntohs(s4->sin_port);
        return std::string(ip) + ":" + std::to_string(port);
    }
    if (addr->sa_family == AF_INET6)
    {
        const auto* s6 = reinterpret_cast<const sockaddr_in6*>(addr);
        inet_ntop(AF_INET6, &s6->sin6_addr, ip, sizeof(ip));
        port = ntohs(s6->sin6_port);
        return "[" + std::string(ip) + "]:" + std::to_string(port);
    }
    return {};
}

std::string BuildUrlAndHeaders(const nlohmann::json& config,
                               const std::unordered_map<std::string, std::string>& vars,
                               const std::string& default_scheme,
                               std::vector<std::pair<std::string, std::string>>& headers_out,
                               std::unordered_set<std::string>& lower_names_out)
{
    auto sub = [&](const std::string& s) { return HttpDebugService::SubstituteVariables(s, vars); };

    std::string url = Trim(sub(JsonString(config, "url")));
    if (!url.empty() && url.find("://") == std::string::npos)
    {
        url = default_scheme + "://" + url;
    }

    auto add_header = [&](const std::string& key, const std::string& value, bool only_if_absent = false) {
        const auto k = Trim(key);
        if (k.empty()) return;
        const auto kl = ToLower(k);
        if (only_if_absent && lower_names_out.count(kl) > 0) return;
        headers_out.emplace_back(k, value);
        lower_names_out.insert(kl);
    };

    if (config.contains("headers") && config["headers"].is_array())
    {
        for (const auto& item : config["headers"])
        {
            if (!item.is_object() || !JsonBool(item, "enabled", true)) continue;
            add_header(sub(JsonString(item, "key")), sub(JsonString(item, "value")));
        }
    }

    std::vector<std::pair<std::string, std::string>> query_params;
    const bool has_params_array =
        config.contains("params") && config["params"].is_array() && !config["params"].empty();
    if (has_params_array)
    {
        for (const auto& item : config["params"])
        {
            if (!item.is_object() || !JsonBool(item, "enabled", true)) continue;
            const auto k = sub(JsonString(item, "key"));
            const auto v = sub(JsonString(item, "value"));
            if (k.empty() && v.empty()) continue;
            query_params.emplace_back(k, v);
        }
    }

    // Auth injection
    if (config.contains("auth") && config["auth"].is_object())
    {
        const auto& auth = config["auth"];
        const auto auth_type = ToLower(JsonString(auth, "type", "none"));
        if (auth_type == "bearer")
        {
            const auto token = sub(JsonString(auth, "token"));
            if (!token.empty()) add_header("Authorization", "Bearer " + token, true);
        }
        else if (auth_type == "basic")
        {
            const auto user = sub(JsonString(auth, "username"));
            const auto pass = sub(JsonString(auth, "password"));
            if (!user.empty() || !pass.empty())
            {
                add_header("Authorization", "Basic " + Base64Encode(user + ":" + pass), true);
            }
        }
        else if (auth_type == "apikey")
        {
            const auto kn = Trim(sub(JsonString(auth, "apiKeyName")));
            const auto kv = sub(JsonString(auth, "apiKeyValue"));
            const auto in = ToLower(JsonString(auth, "apiKeyIn", "header"));
            if (!kn.empty())
            {
                if (in == "query") query_params.emplace_back(kn, kv);
                else add_header(kn, kv, true);
            }
        }
    }

    if (has_params_array || !query_params.empty())
    {
        std::string fragment;
        std::string no_frag = url;
        if (const auto hp = url.find('#'); hp != std::string::npos)
        {
            fragment = url.substr(hp);
            no_frag = url.substr(0, hp);
        }
        std::string base = no_frag;
        if (has_params_array)
        {
            if (const auto qp = no_frag.find('?'); qp != std::string::npos)
            {
                base = no_frag.substr(0, qp);
            }
        }
        std::string qs;
        for (std::size_t i = 0; i < query_params.size(); ++i)
        {
            if (i > 0) qs.push_back('&');
            qs.append(UrlEncodeComponent(query_params[i].first));
            qs.push_back('=');
            qs.append(UrlEncodeComponent(query_params[i].second));
        }
        if (!qs.empty())
        {
            if (has_params_array) url = base + "?" + qs + fragment;
            else url = base + (base.find('?') == std::string::npos ? "?" : "&") + qs + fragment;
        }
        else if (has_params_array)
        {
            url = base + fragment;
        }
    }

    return url;
}

SocketHandle ConnectTcpWithTimeout(const std::string& host,
                                   int port,
                                   int timeout_ms,
                                   const std::atomic<bool>& stop_flag,
                                   std::string& peer_out,
                                   std::string& error_out)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* res = nullptr;
    const auto port_str = std::to_string(port);
    const int gai = getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
    if (gai != 0 || !res)
    {
        error_out = std::string("域名解析失败: ") + gai_strerror(gai);
        return kInvalidSocket;
    }

    SocketHandle connected_fd = kInvalidSocket;
    std::string last_err = "无法连接到目标主机";

    for (addrinfo* rp = res; rp != nullptr && !stop_flag.load(); rp = rp->ai_next)
    {
        SocketHandle fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd == kInvalidSocket) continue;

        SetNonBlocking(fd, true);
        const int rc = ::connect(fd, rp->ai_addr, static_cast<socklen_t>(rp->ai_addrlen));
        if (rc == 0)
        {
            connected_fd = fd;
            peer_out = SockAddrToString(rp->ai_addr);
            break;
        }

        const int err = LastSocketError();
        if (!IsWouldBlock(err))
        {
            last_err = "连接失败 (errno=" + std::to_string(err) + ")";
            CloseSocket(fd);
            continue;
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        bool ok = false;
        while (!stop_flag.load())
        {
            const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 deadline - std::chrono::steady_clock::now())
                                 .count();
            if (rem <= 0)
            {
                last_err = "连接超时";
                break;
            }
            short revents = 0;
            const int prc = PollSingle(fd, POLLOUT, static_cast<int>(std::min<long long>(rem, 100)), &revents);
            if (prc > 0)
            {
                int so_err = 0;
                socklen_t len = sizeof(so_err);
                getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &len);
                if (so_err == 0)
                {
                    ok = true;
                    peer_out = SockAddrToString(rp->ai_addr);
                }
                else
                {
                    last_err = "连接被拒绝或失败 (errno=" + std::to_string(so_err) + ")";
                }
                break;
            }
            if (prc < 0 && LastSocketError() != EINTR)
            {
                last_err = "连接轮询失败";
                break;
            }
        }

        if (ok)
        {
            connected_fd = fd;
            break;
        }
        CloseSocket(fd);
    }

    freeaddrinfo(res);
    if (connected_fd == kInvalidSocket)
    {
        error_out = stop_flag.load() ? "连接已取消" : last_err;
    }
    return connected_fd;
}

std::string EncodeOutboundPayload(const OutboundItem& item,
                                  const std::unordered_map<std::string, std::string>& vars)
{
    if (item.format == "hex")
    {
        return HexDecode(item.data);
    }
    if (item.format == "base64")
    {
        return Base64Decode(item.data);
    }
    std::string payload = HttpDebugService::SubstituteVariables(item.data, vars);
    if (item.line_ending == "lf") payload.append("\n");
    else if (item.line_ending == "crlf") payload.append("\r\n");
    return payload;
}
} // namespace

struct DebugSession
{
    std::atomic<bool> stop_flag{false};
    std::mutex out_mutex;
    std::deque<OutboundItem> out_queue;
    std::jthread worker;

    void RequestStop()
    {
        stop_flag.store(true);
        worker.request_stop();
    }

    void Enqueue(OutboundItem item)
    {
        std::lock_guard<std::mutex> lock(out_mutex);
        if (out_queue.size() < 256)
        {
            out_queue.push_back(std::move(item));
        }
    }
};

namespace
{
struct ParsedWsUrl
{
    bool secure{false};
    std::string host;
    int port{80};
    std::string host_header;
    std::string path_and_query{"/"};
};

bool ParseWsUrl(const std::string& raw, ParsedWsUrl& out, std::string& err)
{
    std::string s = Trim(raw);
    const auto scheme_end = s.find("://");
    if (scheme_end == std::string::npos)
    {
        err = "WebSocket URL 缺少协议头 (ws:// 或 wss://)";
        return false;
    }
    const auto scheme = ToLower(s.substr(0, scheme_end));
    if (scheme == "ws" || scheme == "http")
    {
        out.secure = false;
        out.port = 80;
    }
    else if (scheme == "wss" || scheme == "https")
    {
        out.secure = true;
        out.port = 443;
    }
    else
    {
        err = "不支持的 WebSocket 协议: " + scheme;
        return false;
    }

    const std::string rest = s.substr(scheme_end + 3);
    const auto path_pos = rest.find_first_of("/?#");
    const std::string authority = (path_pos == std::string::npos) ? rest : rest.substr(0, path_pos);
    if (path_pos != std::string::npos)
    {
        std::string tail = rest.substr(path_pos);
        if (const auto hash = tail.find('#'); hash != std::string::npos) tail = tail.substr(0, hash);
        if (tail.empty()) tail = "/";
        else if (tail[0] == '?') tail = "/" + tail;
        out.path_and_query = tail;
    }
    else
    {
        out.path_and_query = "/";
    }

    if (authority.empty())
    {
        err = "WebSocket URL 缺少主机名";
        return false;
    }

    out.host_header = authority;
    if (authority.front() == '[')
    {
        const auto close = authority.find(']');
        if (close == std::string::npos)
        {
            err = "无效的 IPv6 地址";
            return false;
        }
        out.host = authority.substr(1, close - 1);
        if (close + 1 < authority.size() && authority[close + 1] == ':')
        {
            try
            {
                out.port = std::stoi(authority.substr(close + 2));
            }
            catch (...)
            {
                err = "无效的端口号";
                return false;
            }
        }
    }
    else
    {
        const auto colon = authority.rfind(':');
        if (colon != std::string::npos)
        {
            out.host = authority.substr(0, colon);
            try
            {
                out.port = std::stoi(authority.substr(colon + 1));
            }
            catch (...)
            {
                err = "无效的端口号";
                return false;
            }
        }
        else
        {
            out.host = authority;
        }
    }

    if (out.host.empty() || out.port <= 0 || out.port > 65535)
    {
        err = "无效的 WebSocket 主机或端口";
        return false;
    }
    return true;
}

std::string EncodeWsClientFrame(unsigned char opcode, const std::string& payload)
{
    std::string frame;
    frame.reserve(payload.size() + 14);
    frame.push_back(static_cast<char>(0x80 | (opcode & 0x0F))); // FIN=1

    const std::size_t len = payload.size();
    if (len <= 125)
    {
        frame.push_back(static_cast<char>(0x80 | len)); // MASK=1
    }
    else if (len <= 65535)
    {
        frame.push_back(static_cast<char>(0x80 | 126));
        frame.push_back(static_cast<char>((len >> 8) & 0xFF));
        frame.push_back(static_cast<char>(len & 0xFF));
    }
    else
    {
        frame.push_back(static_cast<char>(0x80 | 127));
        const std::uint64_t len64 = static_cast<std::uint64_t>(len);
        for (int shift = 56; shift >= 0; shift -= 8)
        {
            frame.push_back(static_cast<char>((len64 >> shift) & 0xFF));
        }
    }

    std::array<unsigned char, 4> mask{};
    RAND_bytes(mask.data(), 4);
    frame.append(reinterpret_cast<const char*>(mask.data()), 4);
    for (std::size_t i = 0; i < len; ++i)
    {
        frame.push_back(static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i & 3]));
    }
    return frame;
}

void RunWebSocketBridge(const drogon::WebSocketConnectionPtr& conn,
                        const std::shared_ptr<DebugSession>& session,
                        const nlohmann::json& config,
                        const std::unordered_map<std::string, std::string>& vars)
{
    auto sub = [&](const std::string& s) { return HttpDebugService::SubstituteVariables(s, vars); };

    std::vector<std::pair<std::string, std::string>> headers;
    std::unordered_set<std::string> lower_names;
    const std::string final_url = BuildUrlAndHeaders(config, vars, "ws", headers, lower_names);
    if (final_url.empty())
    {
        SendWsJson(conn, {{"type", "error"}, {"message", "WebSocket 地址不能为空。"}, {"timestamp", NowIsoUtc()}});
        return;
    }

    ParsedWsUrl parsed;
    std::string parse_err;
    if (!ParseWsUrl(final_url, parsed, parse_err))
    {
        SendWsJson(conn, {{"type", "error"}, {"message", parse_err}, {"timestamp", NowIsoUtc()}});
        return;
    }

    const auto subprotocols = Trim(sub(JsonString(config, "subprotocols")));
    if (!subprotocols.empty() && lower_names.count("sec-websocket-protocol") == 0)
    {
        headers.emplace_back("Sec-WebSocket-Protocol", subprotocols);
        lower_names.insert("sec-websocket-protocol");
    }

    const auto settings = config.contains("settings") && config["settings"].is_object()
                              ? config["settings"]
                              : nlohmann::json::object();
    const int timeout_ms = std::clamp(JsonInt(settings, "timeoutMs", 15000), 1000, 120000);
    const bool verify_tls = JsonBool(settings, "verifyTls", true);
    const auto proxy_url = Trim(sub(JsonString(settings, "proxy")));

    // 1. TCP connect (direct or via HTTP CONNECT proxy)
    std::string peer;
    std::string connect_err;
    SocketHandle fd = kInvalidSocket;

    if (!proxy_url.empty())
    {
        ParsedWsUrl proxy_parsed;
        std::string proxy_err;
        if (!ParseWsUrl(proxy_url, proxy_parsed, proxy_err))
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "代理地址无效: " + proxy_err}, {"timestamp", NowIsoUtc()}});
            return;
        }
        fd = ConnectTcpWithTimeout(proxy_parsed.host, proxy_parsed.port, timeout_ms, session->stop_flag, peer, connect_err);
        if (fd == kInvalidSocket)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "连接代理失败: " + connect_err}, {"timestamp", NowIsoUtc()}});
            return;
        }
        const std::string connect_req = "CONNECT " + parsed.host + ":" + std::to_string(parsed.port) +
                                        " HTTP/1.1\r\nHost: " + parsed.host + ":" + std::to_string(parsed.port) +
                                        "\r\n\r\n";
        std::size_t off = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (off < connect_req.size() && !session->stop_flag.load())
        {
            const auto n = ::send(fd, connect_req.data() + off, connect_req.size() - off, 0);
            if (n > 0) off += static_cast<std::size_t>(n);
            else if (IsWouldBlock(LastSocketError())) PollSingle(fd, POLLOUT, 25);
            else { CloseSocket(fd); SendWsJson(conn, {{"type", "error"}, {"message", "代理 CONNECT 发送失败"}, {"timestamp", NowIsoUtc()}}); return; }
            if (std::chrono::steady_clock::now() > deadline) { CloseSocket(fd); SendWsJson(conn, {{"type", "error"}, {"message", "代理 CONNECT 超时"}, {"timestamp", NowIsoUtc()}}); return; }
        }
        std::string proxy_resp;
        std::array<char, 1024> pbuf{};
        while (proxy_resp.find("\r\n\r\n") == std::string::npos && !session->stop_flag.load())
        {
            if (std::chrono::steady_clock::now() > deadline) { CloseSocket(fd); SendWsJson(conn, {{"type", "error"}, {"message", "代理 CONNECT 响应超时"}, {"timestamp", NowIsoUtc()}}); return; }
            if (PollSingle(fd, POLLIN, 25) <= 0) continue;
            const auto n = ::recv(fd, pbuf.data(), pbuf.size(), 0);
            if (n > 0) proxy_resp.append(pbuf.data(), static_cast<std::size_t>(n));
            else if (n == 0 || !IsWouldBlock(LastSocketError())) { CloseSocket(fd); SendWsJson(conn, {{"type", "error"}, {"message", "代理提前关闭连接"}, {"timestamp", NowIsoUtc()}}); return; }
        }
        if (proxy_resp.find(" 200") == std::string::npos)
        {
            CloseSocket(fd);
            SendWsJson(conn, {{"type", "error"}, {"message", "代理 CONNECT 拒绝: " + proxy_resp.substr(0, proxy_resp.find("\r\n"))}, {"timestamp", NowIsoUtc()}});
            return;
        }
    }
    else
    {
        fd = ConnectTcpWithTimeout(parsed.host, parsed.port, timeout_ms, session->stop_flag, peer, connect_err);
        if (fd == kInvalidSocket)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", connect_err}, {"timestamp", NowIsoUtc()}});
            return;
        }
    }

    SSL_CTX* ssl_ctx = nullptr;
    SSL* ssl = nullptr;
    struct WsCleanup
    {
        SocketHandle fd;
        SSL* ssl{nullptr};
        SSL_CTX* ctx{nullptr};
        ~WsCleanup()
        {
            if (ssl)
            {
                SSL_shutdown(ssl);
                SSL_free(ssl);
            }
            if (ctx) SSL_CTX_free(ctx);
            CloseSocket(fd);
        }
    } cleanup{fd};

    // 2. Optional TLS handshake for wss://
    if (parsed.secure)
    {
        ssl_ctx = SSL_CTX_new(TLS_client_method());
        cleanup.ctx = ssl_ctx;
        if (!ssl_ctx)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "初始化 TLS 上下文失败。"}, {"timestamp", NowIsoUtc()}});
            return;
        }
        if (verify_tls)
        {
            SSL_CTX_set_default_verify_paths(ssl_ctx);
            SSL_CTX_set_verify(ssl_ctx, SSL_VERIFY_PEER, nullptr);
        }
        else
        {
            SSL_CTX_set_verify(ssl_ctx, SSL_VERIFY_NONE, nullptr);
        }

        ssl = SSL_new(ssl_ctx);
        cleanup.ssl = ssl;
        if (!ssl)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "创建 TLS 对象失败。"}, {"timestamp", NowIsoUtc()}});
            return;
        }
        SSL_set_fd(ssl, static_cast<int>(fd));
        SSL_set_tlsext_host_name(ssl, parsed.host.c_str());
        if (verify_tls) SSL_set1_host(ssl, parsed.host.c_str());

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!session->stop_flag.load())
        {
            const int rc = SSL_connect(ssl);
            if (rc == 1) break;
            const int ssl_err = SSL_get_error(ssl, rc);
            if (ssl_err == SSL_ERROR_WANT_READ || ssl_err == SSL_ERROR_WANT_WRITE)
            {
                const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     deadline - std::chrono::steady_clock::now())
                                     .count();
                if (rem <= 0)
                {
                    SendWsJson(conn, {{"type", "error"}, {"message", "WSS TLS 握手超时。"}, {"timestamp", NowIsoUtc()}});
                    return;
                }
                PollSingle(fd, ssl_err == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT,
                           static_cast<int>(std::min<long long>(rem, 100)));
                continue;
            }
            unsigned long ecode = ERR_get_error();
            char ebuf[256] = {};
            if (ecode) ERR_error_string_n(ecode, ebuf, sizeof(ebuf));
            SendWsJson(conn, {{"type", "error"},
                              {"message", ebuf[0] ? std::string("WSS TLS 握手失败: ") + ebuf : "WSS TLS 握手失败"},
                              {"timestamp", NowIsoUtc()}});
            return;
        }
        if (session->stop_flag.load()) return;
    }

    auto raw_send_all = [&](const std::string& bytes) -> bool {
        std::size_t off = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (off < bytes.size())
        {
            if (ssl)
            {
                const int n = SSL_write(ssl, bytes.data() + off, static_cast<int>(bytes.size() - off));
                if (n > 0) off += static_cast<std::size_t>(n);
                else
                {
                    const int err = SSL_get_error(ssl, n);
                    if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE)
                    {
                        if (session->stop_flag.load() || std::chrono::steady_clock::now() > deadline) return false;
                        PollSingle(fd, err == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, 25);
                        continue;
                    }
                    return false;
                }
            }
            else
            {
                const auto n = ::send(fd, bytes.data() + off, bytes.size() - off, 0);
                if (n > 0) off += static_cast<std::size_t>(n);
                else if (IsWouldBlock(LastSocketError()))
                {
                    if (session->stop_flag.load() || std::chrono::steady_clock::now() > deadline) return false;
                    PollSingle(fd, POLLOUT, 25);
                }
                else return false;
            }
        }
        return true;
    };

    auto raw_read_some = [&](char* buf, std::size_t cap, int& status_out) -> std::size_t {
        // status_out: 1 = data, 0 = would block, -1 = closed/error
        if (ssl)
        {
            const int n = SSL_read(ssl, buf, static_cast<int>(cap));
            if (n > 0) { status_out = 1; return static_cast<std::size_t>(n); }
            const int err = SSL_get_error(ssl, n);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) { status_out = 0; return 0; }
            status_out = -1;
            return 0;
        }
        const auto n = ::recv(fd, buf, cap, 0);
        if (n > 0) { status_out = 1; return static_cast<std::size_t>(n); }
        if (n == 0) { status_out = -1; return 0; }
        if (IsWouldBlock(LastSocketError())) { status_out = 0; return 0; }
        status_out = -1;
        return 0;
    };

    // 3. RFC 6455 HTTP/1.1 Upgrade Handshake
    std::array<unsigned char, 16> nonce{};
    RAND_bytes(nonce.data(), 16);
    const std::string ws_key = Base64Encode(std::string(reinterpret_cast<const char*>(nonce.data()), 16));

    std::ostringstream req;
    req << "GET " << parsed.path_and_query << " HTTP/1.1\r\n";
    if (lower_names.count("host") == 0) req << "Host: " << parsed.host_header << "\r\n";
    if (lower_names.count("upgrade") == 0) req << "Upgrade: websocket\r\n";
    if (lower_names.count("connection") == 0) req << "Connection: Upgrade\r\n";
    req << "Sec-WebSocket-Key: " << ws_key << "\r\n";
    req << "Sec-WebSocket-Version: 13\r\n";
    if (lower_names.count("user-agent") == 0) req << "User-Agent: SpaceStation-NetDebug/1.0\r\n";
    for (const auto& [k, v] : headers)
    {
        req << k << ": " << v << "\r\n";
    }
    req << "\r\n";

    if (!raw_send_all(req.str()))
    {
        SendWsJson(conn, {{"type", "error"}, {"message", "发送 WebSocket 握手请求失败。"}, {"timestamp", NowIsoUtc()}});
        return;
    }

    // Read handshake response headers
    std::string rx_stream;
    std::array<char, 16384> rx_buf{};
    std::size_t header_end = std::string::npos;
    const auto hs_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (!session->stop_flag.load())
    {
        int st = 0;
        const std::size_t got = raw_read_some(rx_buf.data(), rx_buf.size(), st);
        if (st == 1 && got > 0)
        {
            rx_stream.append(rx_buf.data(), got);
            header_end = rx_stream.find("\r\n\r\n");
            if (header_end != std::string::npos) break;
            if (rx_stream.size() > 65536)
            {
                SendWsJson(conn, {{"type", "error"}, {"message", "WebSocket 握手响应头过大。"}, {"timestamp", NowIsoUtc()}});
                return;
            }
            continue;
        }
        if (st == -1)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "服务端在握手完成前关闭了连接。"}, {"timestamp", NowIsoUtc()}});
            return;
        }
        if (std::chrono::steady_clock::now() > hs_deadline)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "WebSocket 握手响应超时。"}, {"timestamp", NowIsoUtc()}});
            return;
        }
        PollSingle(fd, POLLIN, 25);
    }
    if (session->stop_flag.load() || header_end == std::string::npos) return;

    const std::string header_block = rx_stream.substr(0, header_end);
    rx_stream.erase(0, header_end + 4); // Preserve any initial WS frames that arrived in the same packet!

    int status_code = 0;
    std::string status_text;
    nlohmann::json hs_headers = nlohmann::json::array();
    {
        std::istringstream iss(header_block);
        std::string line;
        if (std::getline(iss, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto sp1 = line.find(' ');
            if (sp1 != std::string::npos)
            {
                const auto rest = Trim(std::string_view(line).substr(sp1 + 1));
                const auto sp2 = rest.find(' ');
                try
                {
                    status_code = std::stoi(sp2 == std::string::npos ? rest : rest.substr(0, sp2));
                }
                catch (...)
                {
                }
                if (sp2 != std::string::npos) status_text = Trim(std::string_view(rest).substr(sp2 + 1));
            }
        }
        while (std::getline(iss, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto colon = line.find(':');
            if (colon != std::string::npos)
            {
                hs_headers.push_back({{"key", Trim(std::string_view(line).substr(0, colon))},
                                      {"value", Trim(std::string_view(line).substr(colon + 1))}});
            }
        }
    }

    if (status_code != 101)
    {
        SendWsJson(conn, {{"type", "error"},
                          {"message", "WebSocket 握手失败：HTTP " + std::to_string(status_code) + " " + status_text},
                          {"statusCode", status_code},
                          {"headers", hs_headers},
                          {"timestamp", NowIsoUtc()}});
        return;
    }

    // Parse host:port from peer string for display
    std::string remote_ip = peer;
    int remote_port = parsed.port;
    if (const auto colon = peer.rfind(':'); colon != std::string::npos)
    {
        remote_ip = peer.substr(0, colon);
        try { remote_port = std::stoi(peer.substr(colon + 1)); } catch (...) {}
    }

    SendWsJson(conn, {{"type", "connected"},
                      {"mode", "websocket"},
                      {"url", final_url},
                      {"statusCode", status_code},
                      {"statusText", status_text.empty() ? "Switching Protocols" : status_text},
                      {"headers", hs_headers},
                      {"remoteIp", remote_ip},
                      {"remotePort", remote_port},
                      {"timestamp", NowIsoUtc()}});

    // 4. Bidirectional RFC 6455 Frame Loop
    std::string frag_buf;
    unsigned char frag_opcode = 0;

    auto process_rx_frames = [&]() -> bool {
        // Returns false if Close frame received
        while (rx_stream.size() >= 2)
        {
            const unsigned char b0 = static_cast<unsigned char>(rx_stream[0]);
            const unsigned char b1 = static_cast<unsigned char>(rx_stream[1]);
            const bool fin = (b0 & 0x80) != 0;
            const unsigned char opcode = b0 & 0x0F;
            const bool masked = (b1 & 0x80) != 0;
            std::uint64_t payload_len = b1 & 0x7F;
            std::size_t pos = 2;

            if (payload_len == 126)
            {
                if (rx_stream.size() < pos + 2) break;
                payload_len = (static_cast<std::uint64_t>(static_cast<unsigned char>(rx_stream[pos])) << 8) |
                              static_cast<std::uint64_t>(static_cast<unsigned char>(rx_stream[pos + 1]));
                pos += 2;
            }
            else if (payload_len == 127)
            {
                if (rx_stream.size() < pos + 8) break;
                payload_len = 0;
                for (int i = 0; i < 8; ++i)
                {
                    payload_len = (payload_len << 8) | static_cast<unsigned char>(rx_stream[pos + i]);
                }
                pos += 8;
            }

            if (payload_len > kMaxFrameAccumBytes)
            {
                SendWsJson(conn, {{"type", "closed"}, {"reason", "收到超大 WebSocket 帧，已断开"}, {"timestamp", NowIsoUtc()}});
                return false;
            }

            std::array<unsigned char, 4> mask{};
            if (masked)
            {
                if (rx_stream.size() < pos + 4) break;
                for (int i = 0; i < 4; ++i) mask[i] = static_cast<unsigned char>(rx_stream[pos + i]);
                pos += 4;
            }

            if (rx_stream.size() < pos + payload_len) break;

            std::string payload = rx_stream.substr(pos, static_cast<std::size_t>(payload_len));
            rx_stream.erase(0, pos + static_cast<std::size_t>(payload_len));
            if (masked)
            {
                for (std::size_t i = 0; i < payload.size(); ++i)
                {
                    payload[i] = static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i & 3]);
                }
            }

            if (opcode == 0x8) // Close
            {
                int close_code = 1000;
                std::string close_reason;
                if (payload.size() >= 2)
                {
                    close_code = (static_cast<unsigned char>(payload[0]) << 8) | static_cast<unsigned char>(payload[1]);
                    if (payload.size() > 2) close_reason = SanitizeUtf8Preview(payload.substr(2));
                }
                raw_send_all(EncodeWsClientFrame(0x8, ""));
                SendWsJson(conn, {{"type", "closed"},
                                  {"code", close_code},
                                  {"reason", close_reason.empty() ? "服务端关闭连接" : close_reason},
                                  {"timestamp", NowIsoUtc()}});
                return false;
            }
            if (opcode == 0x9) // Ping -> auto Pong
            {
                raw_send_all(EncodeWsClientFrame(0xA, payload));
                SendWsJson(conn, {{"type", "message"},
                                  {"direction", "in"},
                                  {"frameType", "ping"},
                                  {"text", SanitizeUtf8Preview(payload)},
                                  {"base64", Base64Encode(payload)},
                                  {"size", payload.size()},
                                  {"timestamp", NowIsoUtc()}});
                continue;
            }
            if (opcode == 0xA) // Pong
            {
                SendWsJson(conn, {{"type", "message"},
                                  {"direction", "in"},
                                  {"frameType", "pong"},
                                  {"text", SanitizeUtf8Preview(payload)},
                                  {"base64", Base64Encode(payload)},
                                  {"size", payload.size()},
                                  {"timestamp", NowIsoUtc()}});
                continue;
            }

            // Data frame (0x1 text, 0x2 binary, 0x0 continuation)
            if (opcode != 0x0)
            {
                frag_opcode = opcode;
                frag_buf.clear();
            }
            if (frag_buf.size() + payload.size() <= kMaxFrameAccumBytes)
            {
                frag_buf.append(payload);
            }
            if (fin)
            {
                const bool is_bin = (frag_opcode == 0x2);
                SendWsJson(conn, {{"type", "message"},
                                  {"direction", "in"},
                                  {"frameType", is_bin ? "binary" : "text"},
                                  {"text", SanitizeUtf8Preview(frag_buf)},
                                  {"base64", Base64Encode(frag_buf)},
                                  {"size", frag_buf.size()},
                                  {"timestamp", NowIsoUtc()}});
                frag_buf.clear();
                frag_opcode = 0;
            }
        }
        return true;
    };

    if (!process_rx_frames()) return;

    while (!session->stop_flag.load() && conn && conn->connected())
    {
        // Drain outbound queue
        std::deque<OutboundItem> pending;
        {
            std::lock_guard<std::mutex> lock(session->out_mutex);
            pending.swap(session->out_queue);
        }
        bool user_closed = false;
        for (const auto& item : pending)
        {
            if (item.kind == "disconnect")
            {
                raw_send_all(EncodeWsClientFrame(0x8, ""));
                user_closed = true;
                break;
            }
            if (item.kind == "ping")
            {
                const std::string pdata = HttpDebugService::SubstituteVariables(item.data, vars);
                if (raw_send_all(EncodeWsClientFrame(0x9, pdata)))
                {
                    SendWsJson(conn, {{"type", "message"},
                                      {"direction", "out"},
                                      {"frameType", "ping"},
                                      {"text", pdata},
                                      {"base64", Base64Encode(pdata)},
                                      {"size", pdata.size()},
                                      {"timestamp", NowIsoUtc()}});
                }
                continue;
            }
            try
            {
                const std::string bytes = EncodeOutboundPayload(item, vars);
                const bool is_bin = (item.format == "hex" || item.format == "base64");
                if (raw_send_all(EncodeWsClientFrame(is_bin ? 0x2 : 0x1, bytes)))
                {
                    SendWsJson(conn, {{"type", "message"},
                                      {"direction", "out"},
                                      {"frameType", is_bin ? "binary" : "text"},
                                      {"text", is_bin ? SanitizeUtf8Preview(bytes) : bytes},
                                      {"base64", Base64Encode(bytes)},
                                      {"size", bytes.size()},
                                      {"timestamp", NowIsoUtc()}});
                }
                else
                {
                    SendWsJson(conn, {{"type", "closed"}, {"reason", "发送失败，连接已断开"}, {"timestamp", NowIsoUtc()}});
                    return;
                }
            }
            catch (const std::exception& err)
            {
                SendWsJson(conn, {{"type", "error"}, {"message", err.what()}, {"timestamp", NowIsoUtc()}});
            }
        }
        if (user_closed)
        {
            SendWsJson(conn, {{"type", "closed"}, {"reason", "客户端主动断开"}, {"timestamp", NowIsoUtc()}});
            return;
        }

        // Read available inbound data
        bool has_buffered = ssl && SSL_pending(ssl) > 0;
        if (!has_buffered)
        {
            short revents = 0;
            const int prc = PollSingle(fd, POLLIN, 25, &revents);
            if (prc == 0) continue;
            if (prc < 0)
            {
                if (LastSocketError() == EINTR) continue;
                SendWsJson(conn, {{"type", "closed"}, {"reason", "连接轮询异常"}, {"timestamp", NowIsoUtc()}});
                return;
            }
        }

        while (!session->stop_flag.load())
        {
            int st = 0;
            const std::size_t got = raw_read_some(rx_buf.data(), rx_buf.size(), st);
            if (st == 1 && got > 0)
            {
                rx_stream.append(rx_buf.data(), got);
                if (!process_rx_frames()) return;
                continue;
            }
            if (st == 0) break;
            SendWsJson(conn, {{"type", "closed"}, {"reason", "服务端已关闭连接"}, {"timestamp", NowIsoUtc()}});
            return;
        }
    }

    SendWsJson(conn, {{"type", "closed"}, {"reason", "会话已结束"}, {"timestamp", NowIsoUtc()}});
}

void RunSseBridge(const drogon::WebSocketConnectionPtr& conn,
                  const std::shared_ptr<DebugSession>& session,
                  const nlohmann::json& config,
                  const std::unordered_map<std::string, std::string>& vars)
{
    auto sub = [&](const std::string& s) { return HttpDebugService::SubstituteVariables(s, vars); };

    const auto method = ToUpper(Trim(JsonString(config, "method", "GET")));
    std::vector<std::pair<std::string, std::string>> headers;
    std::unordered_set<std::string> lower_names;
    const std::string final_url = BuildUrlAndHeaders(config, vars, "http", headers, lower_names);
    if (final_url.empty())
    {
        SendWsJson(conn, {{"type", "error"}, {"message", "SSE 请求地址不能为空。"}, {"timestamp", NowIsoUtc()}});
        return;
    }

    auto add_header_if_absent = [&](const std::string& k, const std::string& v) {
        if (lower_names.count(ToLower(k)) == 0)
        {
            headers.emplace_back(k, v);
            lower_names.insert(ToLower(k));
        }
    };
    add_header_if_absent("Accept", "text/event-stream");
    add_header_if_absent("Cache-Control", "no-cache");
    add_header_if_absent("User-Agent", "SpaceStation-NetDebug/1.0");

    // Optional request body (for POST SSE like LLM streaming APIs)
    std::string raw_body;
    const auto body_obj = config.contains("body") && config["body"].is_object()
                              ? config["body"]
                              : nlohmann::json::object();
    const auto body_mode = ToLower(JsonString(body_obj, "mode", "none"));
    if (body_mode == "raw")
    {
        raw_body = sub(JsonString(body_obj, "raw"));
        const auto raw_lang = ToLower(JsonString(body_obj, "rawType", "json"));
        if (!raw_body.empty())
        {
            add_header_if_absent("Content-Type",
                                 raw_lang == "json" ? "application/json; charset=utf-8" : "text/plain; charset=utf-8");
        }
    }
    else if (body_mode == "urlencoded" && body_obj.contains("urlencoded") && body_obj["urlencoded"].is_array())
    {
        std::ostringstream oss;
        bool first = true;
        for (const auto& item : body_obj["urlencoded"])
        {
            if (!item.is_object() || !JsonBool(item, "enabled", true)) continue;
            const auto k = sub(JsonString(item, "key"));
            const auto v = sub(JsonString(item, "value"));
            if (k.empty() && v.empty()) continue;
            if (!first) oss << '&';
            first = false;
            oss << UrlEncodeComponent(k) << '=' << UrlEncodeComponent(v);
        }
        raw_body = oss.str();
        add_header_if_absent("Content-Type", "application/x-www-form-urlencoded");
    }

    const auto settings = config.contains("settings") && config["settings"].is_object()
                              ? config["settings"]
                              : nlohmann::json::object();
    const bool verify_tls = JsonBool(settings, "verifyTls", true);
    const bool follow_redirects = JsonBool(settings, "followRedirects", true);
    const auto proxy_url = Trim(sub(JsonString(settings, "proxy")));

    CurlEasyGuard curl;
    curl.handle = curl_easy_init();
    if (!curl.handle)
    {
        SendWsJson(conn, {{"type", "error"}, {"message", "初始化 libcurl 失败。"}, {"timestamp", NowIsoUtc()}});
        return;
    }

    CurlSlistGuard header_list;
    for (const auto& [k, v] : headers) header_list.Append(v.empty() ? (k + ";") : (k + ": " + v));
    if (lower_names.count("expect") == 0) header_list.Append("Expect:");

    struct SseState
    {
        drogon::WebSocketConnectionPtr conn;
        std::shared_ptr<DebugSession> session;
        std::string url;
        int status_code{0};
        std::string status_text;
        std::string content_type;
        nlohmann::json headers = nlohmann::json::array();
        bool connected_emitted{false};
        std::string line_buf;
        std::string current_event;
        std::string current_id;
        std::vector<std::string> data_lines;
        std::string raw_event_buf;

        void EmitConnectedIfNeeded()
        {
            if (connected_emitted) return;
            connected_emitted = true;
            SendWsJson(conn, {{"type", "connected"},
                              {"mode", "sse"},
                              {"url", url},
                              {"statusCode", status_code},
                              {"statusText", status_text},
                              {"contentType", content_type},
                              {"headers", headers},
                              {"timestamp", NowIsoUtc()}});
        }

        void DispatchSseEvent()
        {
            if (data_lines.empty() && current_event.empty() && current_id.empty()) return;
            std::string joined;
            for (std::size_t i = 0; i < data_lines.size(); ++i)
            {
                if (i > 0) joined.push_back('\n');
                joined.append(data_lines[i]);
            }
            SendWsJson(conn, {{"type", "sse_event"},
                              {"event", current_event.empty() ? "message" : current_event},
                              {"id", current_id},
                              {"data", joined},
                              {"raw", raw_event_buf},
                              {"size", joined.size()},
                              {"timestamp", NowIsoUtc()}});
            current_event.clear();
            data_lines.clear();
            raw_event_buf.clear();
        }
    };

    SseState st{conn, session, final_url};

    auto header_cb = +[](char* buf, std::size_t size, std::size_t nitems, void* ud) -> std::size_t {
        const std::size_t total = size * nitems;
        auto* s = static_cast<SseState*>(ud);
        if (s->session->stop_flag.load()) return 0;
        std::string line(buf, total);
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.empty())
        {
            // End of a header block; if non-redirect status, emit connected right away!
            if (s->status_code > 0 && (s->status_code < 300 || s->status_code >= 400))
            {
                s->EmitConnectedIfNeeded();
            }
            return total;
        }
        if (line.starts_with("HTTP/"))
        {
            s->headers = nlohmann::json::array();
            s->content_type.clear();
            const auto sp1 = line.find(' ');
            if (sp1 != std::string::npos)
            {
                const auto rest = Trim(std::string_view(line).substr(sp1 + 1));
                const auto sp2 = rest.find(' ');
                try
                {
                    s->status_code = std::stoi(sp2 == std::string::npos ? rest : rest.substr(0, sp2));
                }
                catch (...)
                {
                }
                if (sp2 != std::string::npos) s->status_text = Trim(std::string_view(rest).substr(sp2 + 1));
            }
            return total;
        }
        const auto colon = line.find(':');
        if (colon != std::string::npos)
        {
            const auto k = Trim(std::string_view(line).substr(0, colon));
            const auto v = Trim(std::string_view(line).substr(colon + 1));
            s->headers.push_back({{"key", k}, {"value", v}});
            if (ToLower(k) == "content-type") s->content_type = v;
        }
        return total;
    };

    auto write_cb = +[](char* ptr, std::size_t size, std::size_t nmemb, void* ud) -> std::size_t {
        const std::size_t total = size * nmemb;
        auto* s = static_cast<SseState*>(ud);
        if (s->session->stop_flag.load() || !s->conn || !s->conn->connected()) return 0;
        s->EmitConnectedIfNeeded();

        const bool is_sse_mime = ToLower(s->content_type).find("event-stream") != std::string::npos;
        s->line_buf.append(ptr, total);

        // If non-SSE error response or chunked stream, parse lines cleanly
        if (!is_sse_mime && s->status_code >= 400)
        {
            SendWsJson(s->conn, {{"type", "sse_event"},
                                 {"event", "error_body"},
                                 {"id", ""},
                                 {"data", SanitizeUtf8Preview(s->line_buf)},
                                 {"raw", SanitizeUtf8Preview(s->line_buf)},
                                 {"size", s->line_buf.size()},
                                 {"timestamp", NowIsoUtc()}});
            s->line_buf.clear();
            return total;
        }

        std::size_t nl = 0;
        while ((nl = s->line_buf.find('\n')) != std::string::npos)
        {
            std::string line = s->line_buf.substr(0, nl);
            s->line_buf.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();

            if (line.empty())
            {
                s->DispatchSseEvent();
                continue;
            }
            if (line[0] == ':')
            {
                // SSE comment / heartbeat
                SendWsJson(s->conn, {{"type", "sse_event"},
                                     {"event", "comment"},
                                     {"id", ""},
                                     {"data", Trim(std::string_view(line).substr(1))},
                                     {"raw", line},
                                     {"size", line.size()},
                                     {"timestamp", NowIsoUtc()}});
                continue;
            }

            if (!is_sse_mime && line.find(':') == std::string::npos)
            {
                // Fallback for NDJSON / plain streaming lines
                SendWsJson(s->conn, {{"type", "sse_event"},
                                     {"event", "chunk"},
                                     {"id", ""},
                                     {"data", line},
                                     {"raw", line},
                                     {"size", line.size()},
                                     {"timestamp", NowIsoUtc()}});
                continue;
            }

            if (!s->raw_event_buf.empty()) s->raw_event_buf.push_back('\n');
            s->raw_event_buf.append(line);

            const auto colon = line.find(':');
            const std::string field = (colon == std::string::npos) ? line : line.substr(0, colon);
            std::string val = (colon == std::string::npos) ? std::string{} : line.substr(colon + 1);
            if (!val.empty() && val[0] == ' ') val.erase(0, 1);

            if (field == "event") s->current_event = val;
            else if (field == "data") s->data_lines.push_back(val);
            else if (field == "id") s->current_id = val;
            else if (!is_sse_mime)
            {
                // Plain JSON object line containing colons (e.g. NDJSON)
                SendWsJson(s->conn, {{"type", "sse_event"},
                                     {"event", "chunk"},
                                     {"id", ""},
                                     {"data", line},
                                     {"raw", line},
                                     {"size", line.size()},
                                     {"timestamp", NowIsoUtc()}});
                s->raw_event_buf.clear();
            }
        }
        return total;
    };

    auto progress_cb = +[](void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
        auto* flag = static_cast<std::atomic<bool>*>(clientp);
        return (flag && flag->load()) ? 1 : 0;
    };

    std::array<char, CURL_ERROR_SIZE> errbuf{};
    curl_easy_setopt(curl.handle, CURLOPT_URL, final_url.c_str());
    curl_easy_setopt(curl.handle, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(curl.handle, CURLOPT_ERRORBUFFER, errbuf.data());
    curl_easy_setopt(curl.handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl.handle, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
    curl_easy_setopt(curl.handle, CURLOPT_FOLLOWLOCATION, follow_redirects ? 1L : 0L);
    curl_easy_setopt(curl.handle, CURLOPT_SSL_VERIFYPEER, verify_tls ? 1L : 0L);
    curl_easy_setopt(curl.handle, CURLOPT_SSL_VERIFYHOST, verify_tls ? 2L : 0L);
    curl_easy_setopt(curl.handle, CURLOPT_HTTPHEADER, header_list.list);
    curl_easy_setopt(curl.handle, CURLOPT_HEADERFUNCTION, header_cb);
    curl_easy_setopt(curl.handle, CURLOPT_HEADERDATA, &st);
    curl_easy_setopt(curl.handle, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl.handle, CURLOPT_WRITEDATA, &st);
    curl_easy_setopt(curl.handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl.handle, CURLOPT_XFERINFOFUNCTION, progress_cb);
    curl_easy_setopt(curl.handle, CURLOPT_XFERINFODATA, &session->stop_flag);
    if (!proxy_url.empty()) curl_easy_setopt(curl.handle, CURLOPT_PROXY, proxy_url.c_str());

    if (!raw_body.empty() || method == "POST" || method == "PUT" || method == "PATCH")
    {
        curl_easy_setopt(curl.handle, CURLOPT_POSTFIELDS, raw_body.data());
        curl_easy_setopt(curl.handle, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(raw_body.size()));
    }

    const CURLcode res = curl_easy_perform(curl.handle);
    st.DispatchSseEvent();
    if (!st.line_buf.empty())
    {
        SendWsJson(conn, {{"type", "sse_event"},
                          {"event", "chunk"},
                          {"id", ""},
                          {"data", SanitizeUtf8Preview(st.line_buf)},
                          {"raw", SanitizeUtf8Preview(st.line_buf)},
                          {"size", st.line_buf.size()},
                          {"timestamp", NowIsoUtc()}});
    }

    if (session->stop_flag.load())
    {
        SendWsJson(conn, {{"type", "closed"}, {"reason", "客户端主动断开流"}, {"timestamp", NowIsoUtc()}});
    }
    else if (res != CURLE_OK)
    {
        std::string msg = errbuf[0] != '\0' ? std::string(errbuf.data()) : std::string(curl_easy_strerror(res));
        SendWsJson(conn, {{"type", "error"}, {"message", msg}, {"timestamp", NowIsoUtc()}});
    }
    else
    {
        SendWsJson(conn, {{"type", "closed"}, {"reason", "服务端已结束事件流"}, {"timestamp", NowIsoUtc()}});
    }
}

void RunSocketBridge(const drogon::WebSocketConnectionPtr& conn,
                     const std::shared_ptr<DebugSession>& session,
                     const std::string& proto, // "tcp" | "tls" | "udp"
                     const nlohmann::json& config,
                     const std::unordered_map<std::string, std::string>& vars)
{
    auto sub = [&](const std::string& s) { return HttpDebugService::SubstituteVariables(s, vars); };

    const std::string host = Trim(sub(JsonString(config, "host")));
    int port = JsonInt(config, "port", 0);
    if (port <= 0)
    {
        const auto port_str = Trim(sub(JsonString(config, "port")));
        if (!port_str.empty())
        {
            try
            {
                port = std::stoi(port_str);
            }
            catch (...)
            {
            }
        }
    }
    if (host.empty() || port <= 0 || port > 65535)
    {
        SendWsJson(conn, {{"type", "error"}, {"message", "请输入有效的主机地址和端口 (1-65535)。"}, {"timestamp", NowIsoUtc()}});
        return;
    }

    const auto settings = config.contains("settings") && config["settings"].is_object()
                              ? config["settings"]
                              : nlohmann::json::object();
    const int timeout_ms = std::clamp(JsonInt(settings, "timeoutMs", 10000), 1000, 120000);
    const bool verify_tls = JsonBool(settings, "verifyTls", true);

    if (proto == "udp")
    {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_DGRAM;
        hints.ai_protocol = IPPROTO_UDP;
        addrinfo* res = nullptr;
        const auto port_str = std::to_string(port);
        const int gai = getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
        if (gai != 0 || !res)
        {
            SendWsJson(conn, {{"type", "error"},
                              {"message", std::string("UDP 目标解析失败: ") + gai_strerror(gai)},
                              {"timestamp", NowIsoUtc()}});
            return;
        }

        SocketHandle fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        sockaddr_storage target_addr{};
        socklen_t target_len = static_cast<socklen_t>(res->ai_addrlen);
        std::memcpy(&target_addr, res->ai_addr, res->ai_addrlen);
        const std::string peer = SockAddrToString(res->ai_addr);
        freeaddrinfo(res);

        if (fd == kInvalidSocket)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "创建 UDP Socket 失败。"}, {"timestamp", NowIsoUtc()}});
            return;
        }
        SetNonBlocking(fd, true);

        SendWsJson(conn, {{"type", "connected"},
                          {"mode", "udp"},
                          {"peer", peer},
                          {"timestamp", NowIsoUtc()}});

        std::array<char, 65536> rx_buf{};
        while (!session->stop_flag.load() && conn && conn->connected())
        {
            std::deque<OutboundItem> pending;
            {
                std::lock_guard<std::mutex> lock(session->out_mutex);
                pending.swap(session->out_queue);
            }
            bool user_closed = false;
            for (const auto& item : pending)
            {
                if (item.kind == "disconnect")
                {
                    user_closed = true;
                    break;
                }
                try
                {
                    const std::string bytes = EncodeOutboundPayload(item, vars);
                    const auto sent = ::sendto(fd, bytes.data(), bytes.size(), 0,
                                               reinterpret_cast<const sockaddr*>(&target_addr), target_len);
                    if (sent < 0)
                    {
                        SendWsJson(conn, {{"type", "error"},
                                          {"message", "UDP 发送失败 (errno=" + std::to_string(LastSocketError()) + ")"},
                                          {"timestamp", NowIsoUtc()}});
                    }
                    else
                    {
                        SendWsJson(conn, {{"type", "message"},
                                          {"direction", "out"},
                                          {"frameType", item.format == "hex" ? "binary" : "text"},
                                          {"text", SanitizeUtf8Preview(bytes)},
                                          {"base64", Base64Encode(bytes)},
                                          {"size", static_cast<std::size_t>(sent)},
                                          {"peer", peer},
                                          {"timestamp", NowIsoUtc()}});
                    }
                }
                catch (const std::exception& err)
                {
                    SendWsJson(conn, {{"type", "error"}, {"message", err.what()}, {"timestamp", NowIsoUtc()}});
                }
            }
            if (user_closed) break;

            short revents = 0;
            const int prc = PollSingle(fd, POLLIN, 25, &revents);
            if (prc > 0 && (revents & POLLIN))
            {
                sockaddr_storage from{};
                socklen_t from_len = sizeof(from);
                const auto n = ::recvfrom(fd, rx_buf.data(), rx_buf.size(), 0,
                                          reinterpret_cast<sockaddr*>(&from), &from_len);
                if (n > 0)
                {
                    std::string chunk(rx_buf.data(), static_cast<std::size_t>(n));
                    SendWsJson(conn, {{"type", "message"},
                                      {"direction", "in"},
                                      {"frameType", "data"},
                                      {"text", SanitizeUtf8Preview(chunk)},
                                      {"base64", Base64Encode(chunk)},
                                      {"size", chunk.size()},
                                      {"peer", SockAddrToString(reinterpret_cast<const sockaddr*>(&from))},
                                      {"timestamp", NowIsoUtc()}});
                }
            }
        }

        CloseSocket(fd);
        SendWsJson(conn, {{"type", "closed"}, {"reason", "UDP 会话已关闭"}, {"timestamp", NowIsoUtc()}});
        return;
    }

    // TCP or TLS
    std::string peer;
    std::string connect_err;
    SocketHandle fd = ConnectTcpWithTimeout(host, port, timeout_ms, session->stop_flag, peer, connect_err);
    if (fd == kInvalidSocket)
    {
        SendWsJson(conn, {{"type", "error"}, {"message", connect_err}, {"timestamp", NowIsoUtc()}});
        return;
    }

    SSL_CTX* ssl_ctx = nullptr;
    SSL* ssl = nullptr;
    struct SocketCleanup
    {
        SocketHandle fd;
        SSL* ssl{nullptr};
        SSL_CTX* ctx{nullptr};
        ~SocketCleanup()
        {
            if (ssl)
            {
                SSL_shutdown(ssl);
                SSL_free(ssl);
            }
            if (ctx) SSL_CTX_free(ctx);
            CloseSocket(fd);
        }
    } cleanup{fd};

    nlohmann::json tls_info = nlohmann::json::object();

    if (proto == "tls")
    {
        ssl_ctx = SSL_CTX_new(TLS_client_method());
        cleanup.ctx = ssl_ctx;
        if (!ssl_ctx)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "初始化 TLS 上下文失败。"}, {"timestamp", NowIsoUtc()}});
            return;
        }
        if (verify_tls)
        {
            SSL_CTX_set_default_verify_paths(ssl_ctx);
            SSL_CTX_set_verify(ssl_ctx, SSL_VERIFY_PEER, nullptr);
        }
        else
        {
            SSL_CTX_set_verify(ssl_ctx, SSL_VERIFY_NONE, nullptr);
        }

        ssl = SSL_new(ssl_ctx);
        cleanup.ssl = ssl;
        if (!ssl)
        {
            SendWsJson(conn, {{"type", "error"}, {"message", "创建 TLS 对象失败。"}, {"timestamp", NowIsoUtc()}});
            return;
        }

        SSL_set_fd(ssl, static_cast<int>(fd));
        SSL_set_tlsext_host_name(ssl, host.c_str());
        if (verify_tls)
        {
            SSL_set1_host(ssl, host.c_str());
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!session->stop_flag.load())
        {
            const int rc = SSL_connect(ssl);
            if (rc == 1) break;
            const int ssl_err = SSL_get_error(ssl, rc);
            if (ssl_err == SSL_ERROR_WANT_READ || ssl_err == SSL_ERROR_WANT_WRITE)
            {
                const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     deadline - std::chrono::steady_clock::now())
                                     .count();
                if (rem <= 0)
                {
                    SendWsJson(conn, {{"type", "error"}, {"message", "TLS 握手超时。"}, {"timestamp", NowIsoUtc()}});
                    return;
                }
                PollSingle(fd, ssl_err == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT,
                           static_cast<int>(std::min<long long>(rem, 100)));
                continue;
            }
            unsigned long ecode = ERR_get_error();
            char ebuf[256] = {};
            if (ecode) ERR_error_string_n(ecode, ebuf, sizeof(ebuf));
            std::string msg = ebuf[0] ? std::string("TLS 握手失败: ") + ebuf : "TLS 握手失败";
            SendWsJson(conn, {{"type", "error"}, {"message", msg}, {"timestamp", NowIsoUtc()}});
            return;
        }

        if (session->stop_flag.load())
        {
            SendWsJson(conn, {{"type", "closed"}, {"reason", "连接已取消"}, {"timestamp", NowIsoUtc()}});
            return;
        }

        tls_info["version"] = SSL_get_version(ssl);
        tls_info["cipher"] = SSL_get_cipher_name(ssl);
        if (X509* cert = SSL_get1_peer_certificate(ssl))
        {
            char subj[512] = {};
            X509_NAME_oneline(X509_get_subject_name(cert), subj, sizeof(subj));
            tls_info["subject"] = std::string(subj);
            X509_free(cert);
        }
    }

    SendWsJson(conn, {{"type", "connected"},
                      {"mode", proto},
                      {"peer", peer},
                      {"tls", tls_info},
                      {"timestamp", NowIsoUtc()}});

    auto send_all_stream = [&](const std::string& bytes) -> bool {
        std::size_t offset = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (offset < bytes.size())
        {
            if (ssl)
            {
                const int n = SSL_write(ssl, bytes.data() + offset, static_cast<int>(bytes.size() - offset));
                if (n > 0)
                {
                    offset += static_cast<std::size_t>(n);
                }
                else
                {
                    const int err = SSL_get_error(ssl, n);
                    if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE)
                    {
                        if (session->stop_flag.load() || std::chrono::steady_clock::now() > deadline) return false;
                        PollSingle(fd, err == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, 25);
                        continue;
                    }
                    return false;
                }
            }
            else
            {
                const auto n = ::send(fd, bytes.data() + offset, bytes.size() - offset, 0);
                if (n > 0)
                {
                    offset += static_cast<std::size_t>(n);
                }
                else
                {
                    const int err = LastSocketError();
                    if (IsWouldBlock(err))
                    {
                        if (session->stop_flag.load() || std::chrono::steady_clock::now() > deadline) return false;
                        PollSingle(fd, POLLOUT, 25);
                        continue;
                    }
                    return false;
                }
            }
        }
        return true;
    };

    std::array<char, 65536> rx_buf{};
    while (!session->stop_flag.load() && conn && conn->connected())
    {
        // 1. Drain outbound queue
        std::deque<OutboundItem> pending;
        {
            std::lock_guard<std::mutex> lock(session->out_mutex);
            pending.swap(session->out_queue);
        }
        bool user_closed = false;
        for (const auto& item : pending)
        {
            if (item.kind == "disconnect")
            {
                user_closed = true;
                break;
            }
            try
            {
                const std::string bytes = EncodeOutboundPayload(item, vars);
                if (!bytes.empty())
                {
                    if (!send_all_stream(bytes))
                    {
                        SendWsJson(conn, {{"type", "closed"}, {"reason", "发送失败，连接已断开"}, {"timestamp", NowIsoUtc()}});
                        return;
                    }
                    SendWsJson(conn, {{"type", "message"},
                                      {"direction", "out"},
                                      {"frameType", item.format == "hex" ? "binary" : "text"},
                                      {"text", SanitizeUtf8Preview(bytes)},
                                      {"base64", Base64Encode(bytes)},
                                      {"size", bytes.size()},
                                      {"peer", peer},
                                      {"timestamp", NowIsoUtc()}});
                }
            }
            catch (const std::exception& err)
            {
                SendWsJson(conn, {{"type", "error"}, {"message", err.what()}, {"timestamp", NowIsoUtc()}});
            }
        }
        if (user_closed)
        {
            SendWsJson(conn, {{"type", "closed"}, {"reason", "客户端主动断开"}, {"timestamp", NowIsoUtc()}});
            return;
        }

        // 2. Read inbound bytes
        bool has_pending_ssl = ssl && SSL_pending(ssl) > 0;
        if (!has_pending_ssl)
        {
            short revents = 0;
            const int prc = PollSingle(fd, POLLIN, 25, &revents);
            if (prc == 0) continue;
            if (prc < 0)
            {
                if (LastSocketError() == EINTR) continue;
                SendWsJson(conn, {{"type", "closed"}, {"reason", "连接轮询异常"}, {"timestamp", NowIsoUtc()}});
                return;
            }
            if (!(revents & (POLLIN | POLLHUP | POLLERR))) continue;
        }

        if (ssl)
        {
            const int n = SSL_read(ssl, rx_buf.data(), static_cast<int>(rx_buf.size()));
            if (n > 0)
            {
                std::string chunk(rx_buf.data(), static_cast<std::size_t>(n));
                SendWsJson(conn, {{"type", "message"},
                                  {"direction", "in"},
                                  {"frameType", "data"},
                                  {"text", SanitizeUtf8Preview(chunk)},
                                  {"base64", Base64Encode(chunk)},
                                  {"size", chunk.size()},
                                  {"peer", peer},
                                  {"timestamp", NowIsoUtc()}});
            }
            else
            {
                const int err = SSL_get_error(ssl, n);
                if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) continue;
                SendWsJson(conn, {{"type", "closed"}, {"reason", "远端已关闭 TLS 连接"}, {"timestamp", NowIsoUtc()}});
                return;
            }
        }
        else
        {
            const auto n = ::recv(fd, rx_buf.data(), rx_buf.size(), 0);
            if (n > 0)
            {
                std::string chunk(rx_buf.data(), static_cast<std::size_t>(n));
                SendWsJson(conn, {{"type", "message"},
                                  {"direction", "in"},
                                  {"frameType", "data"},
                                  {"text", SanitizeUtf8Preview(chunk)},
                                  {"base64", Base64Encode(chunk)},
                                  {"size", chunk.size()},
                                  {"peer", peer},
                                  {"timestamp", NowIsoUtc()}});
            }
            else if (n == 0)
            {
                SendWsJson(conn, {{"type", "closed"}, {"reason", "远端已关闭 TCP 连接"}, {"timestamp", NowIsoUtc()}});
                return;
            }
            else
            {
                if (IsWouldBlock(LastSocketError())) continue;
                SendWsJson(conn, {{"type", "closed"}, {"reason", "TCP 连接中断"}, {"timestamp", NowIsoUtc()}});
                return;
            }
        }
    }

    SendWsJson(conn, {{"type", "closed"}, {"reason", "会话已结束"}, {"timestamp", NowIsoUtc()}});
}
} // namespace

NetDebugWebSocketController::NetDebugWebSocketController(HttpDebugService& debug_service)
    : debug_service_(debug_service),
      cleanup_worker_([this](std::stop_token token) { CleanupLoop(token); })
{
}

NetDebugWebSocketController::~NetDebugWebSocketController()
{
    StopAll();
    cleanup_worker_.request_stop();
    cleanup_cv_.notify_all();
}

void NetDebugWebSocketController::StopAll()
{
    std::vector<std::shared_ptr<DebugSession>> copy;
    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        copy.assign(active_sessions_.begin(), active_sessions_.end());
        active_sessions_.clear();
    }
    for (auto& s : copy)
    {
        if (s)
        {
            s->RequestStop();
            if (s->worker.joinable()) s->worker.join();
        }
    }
}

void NetDebugWebSocketController::QueueCleanup(std::shared_ptr<DebugSession> session)
{
    if (!session) return;
    session->RequestStop();
    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        active_sessions_.erase(session);
    }
    {
        std::lock_guard<std::mutex> lock(cleanup_mutex_);
        cleanup_queue_.push_back(std::move(session));
    }
    cleanup_cv_.notify_one();
}

void NetDebugWebSocketController::CleanupLoop(std::stop_token token)
{
    while (true)
    {
        std::shared_ptr<DebugSession> session;
        {
            std::unique_lock<std::mutex> lock(cleanup_mutex_);
            cleanup_cv_.wait(lock, [&] { return token.stop_requested() || !cleanup_queue_.empty(); });
            if (cleanup_queue_.empty())
            {
                if (token.stop_requested()) break;
                continue;
            }
            session = std::move(cleanup_queue_.front());
            cleanup_queue_.pop_front();
        }
        if (session && session->worker.joinable())
        {
            session->worker.join();
        }
    }
}

void NetDebugWebSocketController::handleNewConnection(const drogon::HttpRequestPtr& request,
                                                      const drogon::WebSocketConnectionPtr& connection)
{
    if (!request->isOnSecureConnection() && !request->peerAddr().isLoopbackIp())
    {
        SendWsJson(connection, {{"type", "error"}, {"message", "网络调试接口只允许通过 HTTPS 或本机访问。"}});
        connection->shutdown();
        return;
    }
    connection->setContext(std::make_shared<std::shared_ptr<DebugSession>>(nullptr));
}

void NetDebugWebSocketController::handleNewMessage(const drogon::WebSocketConnectionPtr& connection,
                                                   std::string&& message,
                                                   const drogon::WebSocketMessageType& type)
{
    if (type != drogon::WebSocketMessageType::Text) return;

    const auto payload = nlohmann::json::parse(message, nullptr, false);
    if (payload.is_discarded() || !payload.is_object())
    {
        SendWsJson(connection, {{"type", "error"}, {"message", "无效的 JSON 控制指令。"}, {"timestamp", NowIsoUtc()}});
        return;
    }

    auto ctx = connection->getContext<std::shared_ptr<DebugSession>>();
    if (!ctx) return;

    const auto action = ToLower(JsonString(payload, "type"));

    if (action == "connect")
    {
        if (*ctx)
        {
            QueueCleanup(std::move(*ctx));
            *ctx = nullptr;
        }

        const auto mode = ToLower(JsonString(payload, "mode", "websocket"));
        const auto config = payload.contains("config") && payload["config"].is_object()
                                ? payload["config"]
                                : nlohmann::json::object();
        const auto env_id = JsonString(payload, "environmentId");
        const auto vars = debug_service_.ResolveVariablesMap(env_id);

        auto session = std::make_shared<DebugSession>();
        {
            std::lock_guard<std::mutex> lock(sessions_mutex_);
            active_sessions_.insert(session);
        }
        *ctx = session;

        session->worker = std::jthread([connection, session, mode, config, vars](std::stop_token) {
            try
            {
                if (mode == "websocket")
                {
                    RunWebSocketBridge(connection, session, config, vars);
                }
                else if (mode == "sse")
                {
                    RunSseBridge(connection, session, config, vars);
                }
                else if (mode == "tcp" || mode == "tls" || mode == "udp")
                {
                    RunSocketBridge(connection, session, mode, config, vars);
                }
                else
                {
                    SendWsJson(connection, {{"type", "error"}, {"message", "不支持的调试协议: " + mode}});
                }
            }
            catch (const std::exception& err)
            {
                SendWsJson(connection, {{"type", "error"}, {"message", err.what()}, {"timestamp", NowIsoUtc()}});
            }
            catch (...)
            {
                SendWsJson(connection, {{"type", "error"}, {"message", "调试会话发生未知异常"}, {"timestamp", NowIsoUtc()}});
            }
        });
        return;
    }

    if (action == "disconnect")
    {
        if (*ctx)
        {
            (*ctx)->Enqueue(OutboundItem{"disconnect", "", "", ""});
            // For SSE (which doesn't read out_queue), set stop_flag immediately
            if (JsonBool(payload, "immediate", false))
            {
                (*ctx)->RequestStop();
            }
            else
            {
                // Also stop SSE promptly via a short grace or immediate stop if mode is sse
                const auto mode = ToLower(JsonString(payload, "mode"));
                if (mode == "sse") (*ctx)->RequestStop();
            }
        }
        return;
    }

    if (action == "send" || action == "ping")
    {
        if (!*ctx)
        {
            SendWsJson(connection, {{"type", "error"}, {"message", "当前未建立连接。"}, {"timestamp", NowIsoUtc()}});
            return;
        }
        OutboundItem item;
        item.kind = action;
        item.format = ToLower(JsonString(payload, "format", "text"));
        item.data = JsonString(payload, "data");
        item.line_ending = ToLower(JsonString(payload, "lineEnding", "none"));
        (*ctx)->Enqueue(std::move(item));
    }
}

void NetDebugWebSocketController::handleConnectionClosed(const drogon::WebSocketConnectionPtr& connection)
{
    auto ctx = connection->getContext<std::shared_ptr<DebugSession>>();
    if (ctx && *ctx)
    {
        QueueCleanup(std::move(*ctx));
        *ctx = nullptr;
    }
}
} // namespace spacestation::netdebug
