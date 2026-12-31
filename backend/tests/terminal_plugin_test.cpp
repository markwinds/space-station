#include "plugins/terminal_plugin_service.hpp"

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

using namespace std::chrono_literals;

int main()
{
    const auto root = std::filesystem::temp_directory_path() /
                      ("space-station-plugin-test-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto plugin = root / "split-marker";
    std::filesystem::create_directories(plugin);
    {
        std::ofstream manifest(plugin / "manifest.json");
        manifest << R"({
          "id": "split-marker",
          "name": "Split marker test",
          "enabled": true,
          "transports": ["serial"],
          "targets": ["/dev/test"],
          "allowedHosts": []
        })";
        std::ofstream script(plugin / "index.js");
        script << R"(
          const sessions = new Map();
          const prefix = "@@PING";
          const suffix = "@@";
          function onTerminalData(event) {
            if (event.data.includes("@@CRYPTO@@")) {
              const encrypted = space.crypto.rsaEncryptPkcs1v15({
                publicKey: `-----BEGIN PUBLIC KEY-----
MIGfMA0GCSqGSIb3DQEBAQUAA4GNADCBiQKBgQC9Ld9heac0L6TcpX6iM7okfjk7
MsWg5Cygu5aLXpZLuT5sUXRPCr8VBwBoWi7/rBdttyIAkbcKBc70DeW8SYayqzbc
t/T1cmVnRgNwPyUKDq7BR4l7nmR6/X8MVuXpJZ7f4Fm8qBg/n7PXUOe+utMiBf5G
Aud3/R/DsOR1gzjlTQIDAQAB
-----END PUBLIC KEY-----`,
                data: "test",
              });
              const random = space.crypto.randomBytes(16);
              space.terminal.write(`${encrypted.length}:${random.length}\r\n`);
              return;
            }
            const state = sessions.get(event.sessionId) || { buffered: "", seenIds: [] };
            state.buffered += event.data;
            while (true) {
              const start = state.buffered.indexOf(prefix);
              if (start < 0) {
                state.buffered = state.buffered.slice(-prefix.length);
                break;
              }
              const end = state.buffered.indexOf(suffix, start + prefix.length);
              if (end < 0) {
                state.buffered = state.buffered.slice(start);
                break;
              }
              const frame = state.buffered.slice(start, end + suffix.length);
              state.buffered = state.buffered.slice(end + suffix.length);
              const requestId = frame === "@@PING@@" ? "legacy" : frame.startsWith("@@PING:") ? frame.slice(7, -2) : "";
              if (!requestId || state.seenIds.includes(requestId)) continue;
              state.seenIds.push(requestId);
              sessions.set(event.sessionId, state);
              space.terminal.write("PONG\r\n");
            }
            sessions.set(event.sessionId, state);
          }
        )";
    }

    std::mutex mutex;
    std::condition_variable condition;
    std::string written;
    spacestation::plugins::TerminalPluginService service(root);
    service.Start();
    service.RegisterSession("session-1", "serial", "/dev/test", [&](std::string data) {
        {
            std::lock_guard lock(mutex);
            written += data;
        }
        condition.notify_all();
    });
    service.OnOutput("session-1", "noise@@PING:test");
    service.OnOutput("session-1", "-1@@tail");

    {
        std::unique_lock lock(mutex);
        const auto completed = condition.wait_for(lock, 3s, [&] { return written == "PONG\r\n"; });
        assert(completed);
    }
    service.OnOutput("session-1", "@@PING:test-1@@PONG: command not found\r\n");
    std::this_thread::sleep_for(100ms);
    {
        std::lock_guard lock(mutex);
        assert(written == "PONG\r\n");
    }
    service.OnOutput("session-1", "@@PING:test-2@@");
    {
        std::unique_lock lock(mutex);
        const auto completed = condition.wait_for(lock, 3s, [&] { return written == "PONG\r\nPONG\r\n"; });
        assert(completed);
    }
    service.OnOutput("session-1", "@@CRYPTO@@");
    {
        std::unique_lock lock(mutex);
        const auto completed = condition.wait_for(lock, 3s, [&] {
            return written == "PONG\r\nPONG\r\n172:16\r\n";
        });
        assert(completed);
    }
    const auto status = service.ListPlugins();
    assert(status["plugins"].size() == 1);
    assert(status["plugins"][0]["loaded"] == true);
    const auto effective = service.ListEffectivePlugins("serial", "/dev/test");
    assert(effective["plugins"].size() == 1);
    assert(service.ListEffectivePlugins("ssh", "host-1")["plugins"].empty());

    auto detail = service.GetPlugin("split-marker");
    auto manifest = detail["manifest"];
    manifest["transports"] = {"serial", "ssh", "browser-serial"};
    manifest["targets"] = {"*"};
    service.SavePlugin("split-marker", manifest, R"(
      function onTerminalData(event) {
        if (event.data.includes("@@RELOAD@@")) {
          space.terminal.write(event.transport + ":OK\n");
        }
      }
    )");

    std::string ssh_written;
    std::string browser_written;
    service.RegisterSession("session-ssh", "ssh", "host-1", [&](std::string data) {
        {
            std::lock_guard lock(mutex);
            ssh_written += data;
        }
        condition.notify_all();
    });
    service.RegisterSession("session-browser", "browser-serial", "share-1", [&](std::string data) {
        {
            std::lock_guard lock(mutex);
            browser_written += data;
        }
        condition.notify_all();
    });
    service.OnOutput("session-ssh", "@@RELOAD@@");
    service.OnOutput("session-browser", "@@RELOAD@@");
    {
        std::unique_lock lock(mutex);
        const auto completed = condition.wait_for(lock, 3s, [&] {
            return ssh_written == "ssh:OK\n" && browser_written == "browser-serial:OK\n";
        });
        assert(completed);
    }

    // 验证高频小分片（超过旧 512 队列上限）会合并而不丢失中间字节。
    service.SavePlugin("split-marker", manifest, R"(
      const buffers = new Map();
      function onTerminalData(event) {
        const next = (buffers.get(event.sessionId) || "") + event.data;
        buffers.set(event.sessionId, next);
        if (next.endsWith("END")) {
          space.terminal.write(`LEN:${next.length}\n`);
          buffers.set(event.sessionId, "");
        }
      }
    )");
    std::string burst_written;
    service.RegisterSession("session-burst", "serial", "/dev/ttyUSB0", [&](std::string data) {
        {
            std::lock_guard lock(mutex);
            burst_written += data;
        }
        condition.notify_all();
    });
    const std::string burst_payload = std::string(3000, 'A') + "END";
    for (std::size_t i = 0; i < burst_payload.size(); ++i)
    {
        service.OnOutput("session-burst", burst_payload.substr(i, 1));
    }
    {
        std::unique_lock lock(mutex);
        const auto completed = condition.wait_for(lock, 5s, [&] { return burst_written == "LEN:3003\n"; });
        assert(completed);
    }
    service.UnregisterSession("session-burst");
    service.UnregisterSession("session-ssh");
    service.UnregisterSession("session-browser");
    service.UnregisterSession("session-1");
    service.DeletePlugin("split-marker");
    assert(!std::filesystem::exists(plugin));
    service.Stop();
    std::filesystem::remove_all(root);
    return 0;
}
