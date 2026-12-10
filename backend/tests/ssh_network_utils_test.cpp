#include "ssh/network_utils.hpp"

#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace std::chrono_literals;

namespace
{
void Expect(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void ExpectFailure(std::stop_token token,
                   std::chrono::steady_clock::time_point deadline,
                   const std::string& expected)
{
    try
    {
        spacestation::ssh::network::Resolve("127.0.0.1", 22, token, deadline,
                                            "cancelled", "timeout", "failure");
        throw std::runtime_error("resolution should have failed");
    }
    catch (const std::runtime_error& error)
    {
        Expect(error.what() == expected, "unexpected resolve error message");
    }
}

#ifndef _WIN32
struct LoopbackListener
{
    int fd = -1;
    int port = 0;

    LoopbackListener()
    {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        Expect(fd >= 0, "failed to create loopback socket");
        int reuse = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        Expect(bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "failed to bind loopback socket");
        Expect(listen(fd, 4) == 0, "failed to listen on loopback socket");
        socklen_t len = sizeof(addr);
        Expect(getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0, "failed to get loopback port");
        port = ntohs(addr.sin_port);
        Expect(port > 0, "loopback port was 0");
    }

    ~LoopbackListener()
    {
        if (fd >= 0) close(fd);
    }
};

void RecvAllBlocking(int fd, void* dst, std::size_t len)
{
    auto* ptr = static_cast<char*>(dst);
    std::size_t got = 0;
    while (got < len)
    {
        const auto n = recv(fd, ptr + got, len - got, 0);
        Expect(n > 0, "loopback recv failed");
        got += static_cast<std::size_t>(n);
    }
}

void SendAllBlocking(int fd, const void* src, std::size_t len)
{
    const auto* ptr = static_cast<const char*>(src);
    std::size_t sent = 0;
    while (sent < len)
    {
        const auto n = send(fd, ptr + sent, len - sent, 0);
        Expect(n > 0, "loopback send failed");
        sent += static_cast<std::size_t>(n);
    }
}

void TestSocks5ProxyHandshake()
{
    LoopbackListener listener;
    std::string server_error;
    std::thread server([&] {
        int client = -1;
        try
        {
            client = accept(listener.fd, nullptr, nullptr);
            Expect(client >= 0, "socks5 accept failed");

            std::array<unsigned char, 4> greeting{};
            RecvAllBlocking(client, greeting.data(), greeting.size());
            Expect(greeting[0] == 0x05 && greeting[1] == 0x02 && greeting[2] == 0x00 && greeting[3] == 0x02,
                   "unexpected socks5 greeting");
            const std::array<unsigned char, 2> choose_auth{0x05, 0x02};
            SendAllBlocking(client, choose_auth.data(), choose_auth.size());

            std::array<unsigned char, 2> auth_head{};
            RecvAllBlocking(client, auth_head.data(), auth_head.size());
            Expect(auth_head[0] == 0x01 && auth_head[1] == 4, "unexpected socks5 auth header");
            std::string user(4, '\0');
            RecvAllBlocking(client, user.data(), user.size());
            Expect(user == "user", "unexpected socks5 username");
            unsigned char plen = 0;
            RecvAllBlocking(client, &plen, 1);
            Expect(plen == 4, "unexpected socks5 password length");
            std::string pass(4, '\0');
            RecvAllBlocking(client, pass.data(), pass.size());
            Expect(pass == "pass", "unexpected socks5 password");
            const std::array<unsigned char, 2> auth_ok{0x01, 0x00};
            SendAllBlocking(client, auth_ok.data(), auth_ok.size());

            std::array<unsigned char, 5> req_head{};
            RecvAllBlocking(client, req_head.data(), req_head.size());
            Expect(req_head[0] == 0x05 && req_head[1] == 0x01 && req_head[2] == 0x00 && req_head[3] == 0x03,
                   "unexpected socks5 connect header");
            std::string host(req_head[4], '\0');
            RecvAllBlocking(client, host.data(), host.size());
            Expect(host == "example.internal", "unexpected socks5 target host");
            std::array<unsigned char, 2> port_bytes{};
            RecvAllBlocking(client, port_bytes.data(), port_bytes.size());
            Expect(((static_cast<int>(port_bytes[0]) << 8) | port_bytes[1]) == 2222, "unexpected socks5 target port");

            const std::array<unsigned char, 10> reply{0x05, 0x00, 0x00, 0x01, 127, 0, 0, 1, 0x08, 0xAE};
            SendAllBlocking(client, reply.data(), reply.size());
            const std::string banner = "SSH-2.0-Test\r\n";
            SendAllBlocking(client, banner.data(), banner.size());
        }
        catch (const std::exception& error)
        {
            server_error = error.what();
        }
        if (client >= 0) close(client);
    });

    spacestation::ssh::network::ProxyConfig proxy;
    proxy.type = "socks5";
    proxy.host = "127.0.0.1";
    proxy.port = listener.port;
    proxy.username = "user";
    proxy.password = "pass";

    const auto fd = spacestation::ssh::network::ConnectTcpViaProxy(
        "example.internal", 2222, proxy, {}, std::chrono::steady_clock::now() + 3s,
        "cancelled", "dns-timeout", "dns-fail", "connect-timeout", "connect-fail");
    Expect(fd != spacestation::ssh::network::kInvalidSocket, "socks5 returned invalid socket");
    spacestation::ssh::network::SetSocketBlocking(fd, true);
    std::string received(14, '\0');
    RecvAllBlocking(fd, received.data(), received.size());
    Expect(received == "SSH-2.0-Test\r\n", "socks5 banner mismatch");
    spacestation::ssh::network::CloseSocket(fd);
    server.join();
    Expect(server_error.empty(), server_error.c_str());
}

void TestHttpConnectProxyHandshake()
{
    LoopbackListener listener;
    std::string server_error;
    std::thread server([&] {
        int client = -1;
        try
        {
            client = accept(listener.fd, nullptr, nullptr);
            Expect(client >= 0, "http accept failed");

            std::string request;
            char ch = 0;
            while (request.size() < 4 || request.compare(request.size() - 4, 4, "\r\n\r\n") != 0)
            {
                RecvAllBlocking(client, &ch, 1);
                request.push_back(ch);
            }
            Expect(request.find("CONNECT example.internal:2222 HTTP/1.1\r\n") == 0, "unexpected CONNECT request line");
            Expect(request.find("Proxy-Authorization: Basic dXNlcjpwYXNz\r\n") != std::string::npos,
                   "missing or wrong Proxy-Authorization header");

            const std::string combined = "HTTP/1.1 200 Connection Established\r\nProxy-Agent: Test\r\n\r\nSSH-2.0-Http\r\n";
            SendAllBlocking(client, combined.data(), combined.size());
        }
        catch (const std::exception& error)
        {
            server_error = error.what();
        }
        if (client >= 0) close(client);
    });

    spacestation::ssh::network::ProxyConfig proxy;
    proxy.type = "http";
    proxy.host = "127.0.0.1";
    proxy.port = listener.port;
    proxy.username = "user";
    proxy.password = "pass";

    const auto fd = spacestation::ssh::network::ConnectTcpViaProxy(
        "example.internal", 2222, proxy, {}, std::chrono::steady_clock::now() + 3s,
        "cancelled", "dns-timeout", "dns-fail", "connect-timeout", "connect-fail");
    Expect(fd != spacestation::ssh::network::kInvalidSocket, "http proxy returned invalid socket");
    spacestation::ssh::network::SetSocketBlocking(fd, true);
    std::string received(14, '\0');
    RecvAllBlocking(fd, received.data(), received.size());
    Expect(received == "SSH-2.0-Http\r\n", "http proxy banner mismatch");
    spacestation::ssh::network::CloseSocket(fd);
    server.join();
    Expect(server_error.empty(), server_error.c_str());
}
#endif
} // namespace

int main()
{
    try
    {
        const auto addresses = spacestation::ssh::network::Resolve(
            "127.0.0.1", 22, {}, std::chrono::steady_clock::now() + 2s,
            "cancelled", "timeout", "failure");
        Expect(!addresses.empty(), "loopback resolve returned empty");

        std::stop_source cancelled;
        cancelled.request_stop();
        ExpectFailure(cancelled.get_token(), std::chrono::steady_clock::now() + 2s, "cancelled");
        ExpectFailure({}, std::chrono::steady_clock::now() - 1ms, "timeout");
#ifndef _WIN32
        TestSocks5ProxyHandshake();
        TestHttpConnectProxyHandshake();
#endif
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
