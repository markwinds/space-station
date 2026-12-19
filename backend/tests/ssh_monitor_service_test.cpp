#include "ssh/ssh_monitor_service.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace
{
void Expect(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
} // namespace

int main()
{
    const auto unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root = std::filesystem::temp_directory_path() / ("space-station-monitor-test-" + unique);
    try
    {
        // 1. Test /proc sample parser
        const std::string sample_out =
            "===HOST===\n"
            "hostname|orange-pi\n"
            "kernel|6.1.31-sun50iw9\n"
            "arch|aarch64\n"
            "uptime|12345.67 40000.00\n"
            "loadavg|0.42 0.31 0.25 1/120 4321\n"
            "===STAT===\n"
            "cpu  1000 50 300 8000 20 10 15 0 0 0\n"
            "cpu0 500 25 150 4000 10 5 5 0 0 0\n"
            "cpu1 500 25 150 4000 10 5 10 0 0 0\n"
            "===MEM===\n"
            "MemTotal:        2048000 kB\n"
            "MemFree:          512000 kB\n"
            "MemAvailable:    1024000 kB\n"
            "Buffers:          100000 kB\n"
            "Cached:           400000 kB\n"
            "SwapTotal:        512000 kB\n"
            "SwapFree:         256000 kB\n"
            "===FILENR===\n"
            "1824\t0\t1048576\n"
            "===PROCS===\n"
            "P|4321|pat:0|my-app|/usr/bin/my-app --serve\n"
            "STAT|4321 (my-app (v2)) S 1 4321 4321 0 -1 4194304 100 0 0 0 250 75 0 0 20 0 4 0 100\n"
            "MEM|VmRSS:    65536 kB|VmSize:   262144 kB|Threads:  4\n"
            "FD|1|128|Max open files            1024                 4096                 files\n";

        const auto parsed = spacestation::ssh::SshMonitorService::ParseSampleOutput(sample_out, {}, {"my-app"});
        Expect(parsed.value("supported", false), "sample should be supported");
        Expect(parsed["host"].value("hostname", "") == "orange-pi", "hostname mismatch");
        Expect(parsed["cpu"]["cores"].size() == 2, "expected 2 cpu cores");
        Expect(parsed["memory"].value("usedKiB", 0ULL) == 1024000ULL, "memory used mismatch");
        Expect(parsed["systemFd"].value("allocated", 0ULL) == 1824ULL, "system fd mismatch");
        Expect(parsed["processes"].size() == 1, "expected 1 process");
        Expect(parsed["processes"][0].value("cpuTicks", 0ULL) == 325ULL, "proc stat ticks with parens in comm failed");
        Expect(parsed["processes"][0].value("fdCount", -1) == 128, "proc fd count mismatch");
        Expect(parsed["processes"][0].value("fdSoftLimit", -1) == 1024, "proc fd soft limit mismatch");

        // 2. Test FD detail parser
        const std::string fd_out =
            "===META===\n"
            "comm|my-app\n"
            "limit|Max open files            1024                 4096                 files\n"
            "total|5\n"
            "===FDS===\n"
            "socket:[1001]\n"
            "socket:[1002]\n"
            "pipe:[2001]\n"
            "anon_inode:[eventpoll]\n"
            "/var/log/app.log (deleted)\n";
        const auto fd_detail = spacestation::ssh::SshMonitorService::ParseFdDetailOutput(fd_out, 4321);
        Expect(fd_detail.value("found", false), "fd detail should be found");
        Expect(fd_detail["categories"].value("socket", 0) == 2, "expected 2 sockets");
        Expect(fd_detail["categories"].value("deleted", 0) == 1, "expected 1 deleted file");

        // 3. Test SQLite config, storage, downsampling, retention pruning
        {
            spacestation::ssh::SshMonitorService service(nullptr, root / "ssh-monitor.db", false);
            const auto saved = service.SaveHostConfig({
                {"hostId", "host-a"},
                {"enabled", true},
                {"intervalSeconds", 5},
                {"retentionHours", 2},
                {"pids", nlohmann::json::array({4321})},
                {"processPatterns", nlohmann::json::array({"my-app"})},
            });
            Expect(saved["config"].value("enabled", false), "config enabled was not persisted");
            Expect(saved["config"].value("intervalSeconds", 0) == 5, "interval mismatch");
            Expect(saved["config"].value("retentionHours", 0) == 2, "retention mismatch");

            const std::int64_t base_ms = 1700000000000LL;
            for (int i = 0; i < 60; ++i)
            {
                service.StorePoint("host-a", {
                    {"tsMs", base_ms + i * 5000LL},
                    {"cpuTotal", 10.0 + i * 0.5},
                    {"cores", {{"cpu0", 15.0}, {"cpu1", 25.0}}},
                    {"memTotalKiB", 2048000},
                    {"memUsedKiB", 1024000 + i * 1000},
                    {"sysFdAlloc", 1800 + i},
                    {"sysFdMax", 1048576},
                    {"processes", nlohmann::json::array({{{"pid", 4321}, {"comm", "my-app"}, {"fdCount", 100 + i}}})},
                });
            }

            const auto hist = service.QueryHistory("host-a", base_ms, base_ms + 60 * 5000LL, 20);
            Expect(hist.value("totalInRange", 0) == 60, "expected 60 total samples");
            Expect(hist["points"].size() == 20, "expected downsampled 20 points");
            Expect(hist["points"].front().value("tsMs", 0LL) == base_ms, "first point timestamp lost");
            Expect(hist["points"].back().value("tsMs", 0LL) == base_ms + 59 * 5000LL, "last point timestamp lost");

            // Prune samples older than 2 hours from base_ms + 3 hours
            const int pruned = service.PruneExpiredForHost("host-a", 2, base_ms + 3LL * 3600LL * 1000LL);
            Expect(pruned == 60, "expected all 60 old samples pruned");
            Expect(service.GetHostConfigAndStatus("host-a")["storage"].value("sampleCount", -1) == 0,
                   "expected 0 samples after prune");
        }

        // Reload database to verify persistence across restarts
        {
            spacestation::ssh::SshMonitorService reloaded(nullptr, root / "ssh-monitor.db", false);
            const auto cfg = reloaded.GetHostConfigAndStatus("host-a")["config"];
            Expect(cfg.value("enabled", false), "config enabled lost after reopen");
            Expect(cfg["processPatterns"].size() == 1 && cfg["processPatterns"][0] == "my-app",
                   "processPatterns lost after reopen");

            reloaded.StorePoint("host-a", {{"tsMs", 1700000000000LL}, {"cpuTotal", 20.0}});
            Expect(reloaded.GetHostConfigAndStatus("host-a")["storage"].value("sampleCount", 0) == 1,
                   "expected 1 sample before host prune");
            const int pruned_hosts = reloaded.PruneDeletedHosts({"other-host"});
            Expect(pruned_hosts == 1, "expected 1 deleted host pruned");
            Expect(!reloaded.GetHostConfigAndStatus("host-a")["config"].value("enabled", true),
                   "deleted host config should be cleared");
            Expect(reloaded.GetHostConfigAndStatus("host-a")["storage"].value("sampleCount", -1) == 0,
                   "deleted host samples should be cleared");
        }

        std::filesystem::remove_all(root);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        return 1;
    }
}
