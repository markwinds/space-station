#include "webhook/webhook_service.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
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
    // Test path pattern matching
    {
        std::unordered_map<std::string, std::string> params;
        assert(spacestation::webhook::WebhookService::MatchPathPattern("/users/:id/orders/:oid", "/users/42/orders/99", &params));
        assert(params["id"] == "42");
        assert(params["oid"] == "99");

        assert(spacestation::webhook::WebhookService::MatchPathPattern("/v1/*", "/v1/a/b/c", &params));
        assert(!spacestation::webhook::WebhookService::MatchPathPattern("/v1/exact", "/v1/other", &params));
        assert(spacestation::webhook::WebhookService::MatchPathPattern("*", "/anything/at/all", &params));
    }

    const auto dir = MakeTempDir("ss-webhook-test");
    struct Cleanup
    {
        std::filesystem::path p;
        ~Cleanup()
        {
            std::error_code ec;
            std::filesystem::remove_all(p, ec);
        }
    } cleanup{dir};

    spacestation::webhook::WebhookService svc(dir / "webhook-mock.db");
    std::vector<nlohmann::json> events;
    svc.SetEventCallback([&](const nlohmann::json& ev) { events.push_back(ev); });

    // Create endpoint with custom slug and mock rules
    const auto ep_res = svc.CreateEndpoint({
        {"name", "Order Mock"},
        {"slug", "order-api"},
        {"defaultStatus", 200},
        {"defaultBody", R"({"default":true,"method":"{{method}}","subpath":"{{subpath}}"})"},
        {"rules",
         nlohmann::json::array({
             {
                 {"name", "Get Order"},
                 {"method", "GET"},
                 {"pathPattern", "/orders/:id"},
                 {"statusCode", 201},
                 {"delayMs", 50},
                 {"headers", nlohmann::json::array({{{"key", "X-Order-Id"}, {"value", "{{param.id}}"}}})},
                 {"body", R"({"id":"{{param.id}}","q":"{{query.expand}}","hdr":"{{header.x-trace}}"})"},
             },
         })},
    });
    assert(ep_res["ok"].get<bool>());
    const auto ep_id = ep_res["endpoint"]["id"].get<std::string>();

    // Duplicate slug rejected
    bool dup_failed = false;
    try
    {
        (void)svc.CreateEndpoint({{"slug", "order-api"}});
    }
    catch (const std::invalid_argument&)
    {
        dup_failed = true;
    }
    assert(dup_failed);

    // Dispatch matching rule
    spacestation::webhook::IncomingHttpRequest req1;
    req1.slug = "order-api";
    req1.method = "GET";
    req1.full_path = "/hook/order-api/orders/777";
    req1.subpath = "/orders/777";
    req1.query_string = "expand=items";
    req1.query_params = {{"expand", "items"}};
    req1.headers = {{"X-Trace", "tr-999"}};
    req1.client_ip = "127.0.0.1";

    const auto disp1 = svc.HandleIncomingRequest(req1);
    assert(disp1.endpoint_found && disp1.endpoint_enabled);
    assert(disp1.status_code == 201);
    assert(disp1.delay_ms == 50);
    assert(disp1.body == R"({"id":"777","q":"items","hdr":"tr-999"})");
    assert(disp1.headers.size() == 1 && disp1.headers[0].second == "777");

    // Dispatch fallback to default response + binary body base64 capture
    spacestation::webhook::IncomingHttpRequest req2;
    req2.slug = "order-api";
    req2.method = "POST";
    req2.full_path = "/hook/order-api/webhook";
    req2.subpath = "/webhook";
    req2.body = std::string("\x00\x01\x02\xFF", 4);
    req2.client_ip = "10.0.0.5";

    const auto disp2 = svc.HandleIncomingRequest(req2);
    assert(disp2.status_code == 200);
    assert(disp2.body == R"({"default":true,"method":"POST","subpath":"/webhook"})");

    // Verify captured list
    const auto listed = svc.ListRequests(ep_id);
    assert(listed["requests"].size() == 2);
    assert(listed["requests"][0]["bodyIsBase64"].get<bool>());
    assert(listed["requests"][1]["matchedRuleName"] == "Get Order");

    // Pause endpoint -> returns 503 and does not record
    const auto paused = svc.UpdateEndpoint(ep_id, {{"enabled", false}});
    assert(paused.has_value() && !(*paused)["enabled"].get<bool>());
    const auto disp3 = svc.HandleIncomingRequest(req1);
    assert(disp3.endpoint_found && !disp3.endpoint_enabled && disp3.status_code == 503);
    assert(svc.ListRequests(ep_id)["requests"].size() == 2);

    // Clear & delete
    assert(svc.ClearRequests(ep_id) == 2);
    assert(svc.ListRequests(ep_id)["requests"].empty());
    assert(svc.DeleteEndpoint(ep_id));
    assert(svc.ListEndpoints()["endpoints"].empty());

    std::cout << "webhook_service_test passed!" << std::endl;
    return 0;
}
