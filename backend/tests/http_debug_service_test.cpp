#include "netdebug/http_debug_service.hpp"

#include <cassert>
#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_map>

using spacestation::netdebug::HttpDebugService;

int main()
{
    // 1. Variable substitution tests
    {
        std::unordered_map<std::string, std::string> vars{
            {"host", "api.example.com"},
            {"token", "abc123"},
        };
        const auto resolved = HttpDebugService::SubstituteVariables(
            "https://{{host}}/v1?t={{ token }}&missing={{unknown}}", vars);
        assert(resolved == "https://api.example.com/v1?t=abc123&missing={{unknown}}");

        const auto dyn = HttpDebugService::SubstituteVariables("{{$uuid}}|{{$timestamp}}|{{$randomInt}}", vars);
        assert(dyn.find("{{") == std::string::npos);
        assert(dyn.size() > 40);
    }

    // 2. Set-Cookie parser tests
    {
        const auto c = HttpDebugService::ParseSetCookieHeader(
            "sid=xyz789; Domain=.example.com; Path=/; HttpOnly; Secure; SameSite=Lax; Max-Age=3600");
        assert(c["name"] == "sid");
        assert(c["value"] == "xyz789");
        assert(c["domain"] == ".example.com");
        assert(c["path"] == "/");
        assert(c["httpOnly"] == true);
        assert(c["secure"] == true);
        assert(c["sameSite"] == "Lax");
        assert(c["maxAge"] == "3600");
    }

    // 3. SQLite workspace CRUD & cascade delete tests
    const auto temp_dir = std::filesystem::temp_directory_path() / "space-station-net-debug-test";
    std::filesystem::remove_all(temp_dir);
    const auto db_path = temp_dir / "net-debug.db";

    {
        HttpDebugService svc(db_path);

        auto ws = svc.GetWorkspace();
        assert(ws["ok"] == true);
        assert(ws["environments"].size() == 1);
        assert(ws["environments"][0]["isGlobal"] == true);

        const auto parent = svc.SaveCollection({{"name", "核心服务"}});
        const auto child = svc.SaveCollection({{"name", "用户模块"}, {"parentId", parent["id"]}});
        const auto req = svc.SaveRequest({
            {"name", "获取用户"},
            {"collectionId", child["id"]},
            {"method", "get"},
            {"url", "https://{{host}}/users"},
        });
        assert(req["method"] == "GET");

        const auto env = svc.SaveEnvironment({
            {"name", "开发环境"},
            {"variables", nlohmann::json::array({{{"key", "host"}, {"value", "127.0.0.1"}, {"enabled", true}}})},
        });
        assert(env["isGlobal"] == false);

        ws = svc.GetWorkspace();
        assert(ws["collections"].size() == 2);
        assert(ws["requests"].size() == 1);
        assert(ws["environments"].size() == 2);

        // Cascade delete parent removes child folder & request inside
        assert(svc.DeleteCollection(parent["id"].get<std::string>()));
        ws = svc.GetWorkspace();
        assert(ws["collections"].empty());
        assert(ws["requests"].empty());

        // Import workspace
        const auto imported = svc.ImportWorkspace({
            {"collections", nlohmann::json::array({{{"id", "c1"}, {"name", "导入集合"}}})},
            {"requests", nlohmann::json::array({{{"name", "健康检查"}, {"collectionId", "c1"}, {"method", "GET"}, {"url", "http://127.0.0.1/health"}}})},
        });
        assert(imported["imported"]["collections"] == 1);
        assert(imported["imported"]["requests"] == 1);
        assert(imported["collections"].size() == 1);
        assert(imported["requests"].size() == 1);
        assert(imported["requests"][0]["collectionId"] == imported["collections"][0]["id"]);

        // Delete non-global environment works; global cannot be deleted
        assert(!svc.DeleteEnvironment("global"));
        assert(svc.DeleteEnvironment(env["id"].get<std::string>()));
    }

    std::filesystem::remove_all(temp_dir);
    std::cout << "http-debug-service-test passed\n";
    return 0;
}
