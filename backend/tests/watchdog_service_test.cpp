#include "watchdog/watchdog_service.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{
std::filesystem::path MakeTempDir(const std::string& prefix)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() / (prefix + "-" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    return dir;
}
} // namespace

int main()
{
    const auto dir = MakeTempDir("ss-watchdog-test");
    struct Cleanup
    {
        std::filesystem::path p;
        ~Cleanup()
        {
            std::error_code ec;
            std::filesystem::remove_all(p, ec);
        }
    } cleanup{dir};

    // Deterministic fake probe sequence: up -> down -> down (hits threshold 2 -> alertActive) -> up (recovers)
    int call_idx = 0;
    auto fake_probe = [&](const spacestation::watchdog::MonitorRecord&) -> spacestation::watchdog::ProbeOutcome {
        ++call_idx;
        if (call_idx == 1) return {"up", 42, 200, 65, "HTTP 200 OK"};
        if (call_idx == 2) return {"down", 5000, 0, -9999, "timeout"};
        if (call_idx == 3) return {"down", 5000, 503, -9999, "HTTP 503"};
        return {"up", 35, 200, 65, "HTTP 200 OK"};
    };

    spacestation::watchdog::WatchdogService svc(dir / "watchdog.db", false, fake_probe);
    std::vector<nlohmann::json> events;
    svc.SetEventCallback([&](const nlohmann::json& ev) { events.push_back(ev); });

    const auto created = svc.CreateMonitor({
        {"name", "Main API"},
        {"type", "http"},
        {"target", "https://api.example.com/health"},
        {"intervalSeconds", 30},
        {"alertEnabled", true},
        {"alertFailThreshold", 2},
        {"alertChannel", "feishu"},
        {"alertWebhookUrl", ""}, // empty url skips network send while testing alert state transitions
    });
    assert(created["ok"].get<bool>());
    const auto id = created["monitor"]["id"].get<std::string>();

    // Check 1: UP
    const auto r1 = svc.CheckMonitorNow(id);
    assert(r1.has_value());
    assert((*r1)["monitor"]["currentStatus"] == "up");
    assert((*r1)["monitor"]["uptime24h"].get<double>() == 100.0);
    assert((*r1)["monitor"]["lastCertDays"].get<int>() == 65);
    assert(!(*r1)["monitor"]["alertActive"].get<bool>());

    // Check 2: 1st failure (below threshold 2)
    const auto r2 = svc.CheckMonitorNow(id);
    assert((*r2)["monitor"]["currentStatus"] == "down");
    assert((*r2)["monitor"]["consecutiveFailures"].get<int>() == 1);
    assert(!(*r2)["monitor"]["alertActive"].get<bool>());

    // Check 3: 2nd failure -> alert becomes active
    const auto r3 = svc.CheckMonitorNow(id);
    assert((*r3)["monitor"]["consecutiveFailures"].get<int>() == 2);
    assert((*r3)["monitor"]["alertActive"].get<bool>());

    // Check 4: recovers -> alert cleared, uptime = 2/4 = 50%
    const auto r4 = svc.CheckMonitorNow(id);
    assert((*r4)["monitor"]["currentStatus"] == "up");
    assert((*r4)["monitor"]["consecutiveFailures"].get<int>() == 0);
    assert(!(*r4)["monitor"]["alertActive"].get<bool>());
    assert((*r4)["monitor"]["uptime24h"].get<double>() == 50.0);

    // Detail history
    const auto detail = svc.GetMonitorDetail(id, 50);
    assert(detail.has_value());
    assert((*detail)["checks"].size() == 4);

    // Alert payload formatting
    spacestation::watchdog::MonitorRecord dummy;
    dummy.name = "Edge";
    dummy.target = "https://edge.local";
    spacestation::watchdog::ProbeOutcome out{"down", 120, 502, -9999, "Bad Gateway"};
    const auto feishu = spacestation::watchdog::WatchdogService::BuildAlertPayload("feishu", dummy, out, false);
    assert(feishu["msg_type"] == "text");
    const auto bark = spacestation::watchdog::WatchdogService::BuildAlertPayload("bark", dummy, out, true);
    assert(bark["group"] == "SpaceStation");

    // Update & delete
    const auto upd = svc.UpdateMonitor(id, {{"enabled", false}, {"name", "Main API (Paused)"}});
    assert(upd.has_value() && !(*upd)["enabled"].get<bool>());
    assert(svc.DeleteMonitor(id));
    assert(svc.ListMonitors()["monitors"].empty());

    std::cout << "watchdog_service_test passed!" << std::endl;
    return 0;
}
