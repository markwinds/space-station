#include "backup/backup_service.hpp"
#include "config/config_store.hpp"
#include "netdebug/http_debug_service.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
std::filesystem::path MakeTempDir(const std::string& prefix)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() / (prefix + "-" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    return dir;
}

void WriteTextFile(const std::filesystem::path& path, const std::string& content)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    assert(out.good());
    out << content;
}

std::string ReadTextFile(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    assert(in.good());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
} // namespace

int main()
{
    const auto src_root = MakeTempDir("ss-backup-src");
    const auto dst_root = MakeTempDir("ss-backup-dst");

    struct Cleanup
    {
        std::filesystem::path a;
        std::filesystem::path b;
        ~Cleanup()
        {
            std::error_code ec;
            std::filesystem::remove_all(a, ec);
            std::filesystem::remove_all(b, ec);
        }
    } cleanup{src_root, dst_root};

    // Seed source instance
    spacestation::ConfigStore src_store(src_root / "config.json");
    src_store.SavePartial({{"dataPath", src_root.string()}});
    const auto cred = src_store.SaveSshCredentialProfile({
        {"name", "Prod Key"},
        {"method", "password"},
        {"username", "ops"},
        {"password", "s3cr3t-ssh-pass"},
    });
    const auto proxy = src_store.SaveSshProxyProfile({
        {"name", "Corp Proxy"},
        {"type", "socks5"},
        {"host", "10.0.0.2"},
        {"port", 1080},
        {"username", "proxyuser"},
        {"password", "proxy-pass-99"},
    });
    src_store.SaveSshHosts(nlohmann::json::array({
        {
            {"id", "host-1"},
            {"name", "Edge Node"},
            {"protocol", "ssh"},
            {"host", "192.168.1.50"},
            {"port", 22},
            {"username", "ops"},
            {"credentialId", cred["id"]},
            {"proxyId", proxy["id"]},
        },
    }));
    src_store.SaveAuthenticatorEntry({
        {"id", "totp-1"},
        {"name", "GitHub"},
        {"issuer", "GitHub"},
        {"account", "mark@example.com"},
        {"secret", "JBSWY3DPEHPK3PXP"},
        {"digits", 6},
        {"period", 30},
    });
    const auto ai_prof = src_store.SaveAiProfile({
        {"name", "Local LLM"},
        {"provider", "openai-compatible"},
        {"baseUrl", "https://api.example.com/v1"},
        {"model", "gpt-test"},
        {"apiKey", "sk-secret-ai-token"},
        {"isDefault", true},
    });
    src_store.SaveCommandSnippet({{"id", "snip-1"}, {"name", "Disk"}, {"command", "df -h"}, {"action", "run"}});
    src_store.SaveTimeManagerState({
        {"boards", nlohmann::json::array({{{"id", "default"}, {"name", "Work"}}})},
        {"activeBoardId", "default"},
        {"tasks", nlohmann::json::array({{{"id", "t1"}, {"boardId", "default"}, {"title", "Ship Backup"}}})},
    });
    src_store.SaveHabitState({
        {"version", 2},
        {"habits", nlohmann::json::array({{{"id", "h1"}, {"name", "Run 5km"}, {"kind", "build"}}})},
        {"logs", nlohmann::json::array()},
    });
    src_store.SaveTransferConfig({{"port", 19090}, {"rootPath", "/tmp"}});

    spacestation::netdebug::HttpDebugService src_netdebug(src_root / "net-debug.db");
    const auto col = src_netdebug.SaveCollection({{"name", "API Suite"}});
    src_netdebug.SaveRequest({{"name", "Ping"}, {"method", "GET"}, {"url", "https://example.com/ping"}, {"collectionId", col["id"]}});
    src_netdebug.SaveEnvironment({{"id", "global"}, {"name", "全局变量"}, {"isGlobal", true}, {"variables", nlohmann::json::array({{{"key", "HOST"}, {"value", "example.com"}, {"enabled", true}}})}});

    WriteTextFile(src_root / "docs" / "meta.json", R"({"docs":[{"id":"d1","title":"Welcome"}]})");
    WriteTextFile(src_root / "docs" / "d1.md", "# Hello Space Station\n");
    WriteTextFile(src_root / "docs" / "assets" / "pic.bin", std::string("\x89PNG\r\n\x1a\n\x00\x01\x02", 11));
    WriteTextFile(src_root / "plugins" / "auto-login.json", R"({"id":"auto-login","name":"Auto Login"})");
    WriteTextFile(src_root / "plugins" / "auto-login.js", "export function onOutput() {}");

    spacestation::backup::BackupService src_backup(src_store, src_netdebug, src_root, {}, "1.2.3", "macOS");
    const auto summary = src_backup.GetSummary();
    assert(summary["ok"].get<bool>());
    assert(summary["modules"]["docs"]["files"].get<int>() == 3);
    assert(summary["modules"]["plugins"]["files"].get<int>() == 2);
    assert(summary["modules"]["ssh"]["hosts"].get<int>() == 1);
    assert(summary["modules"]["authenticator"]["entries"].get<int>() == 1);
    assert(summary["modules"]["ai"]["profiles"].get<int>() == 1);
    assert(summary["modules"]["netDebug"]["requests"].get<int>() == 1);

    // Create encrypted backup
    nlohmann::json manifest;
    const std::string passphrase = "StrongBackupPass!2026";
    const auto archive = src_backup.CreateEncryptedBackup(passphrase, {}, &manifest);
    assert(archive.size() > 64);
    assert(manifest["appVersion"] == "1.2.3");
    assert(manifest["details"]["docs"]["files"].get<int>() == 3);

    // Inspect with correct passphrase
    const auto inspected = src_backup.InspectEncryptedBackup(archive, passphrase);
    assert(inspected["ok"].get<bool>());
    assert(inspected["details"]["ssh"]["credentials"].get<int>() == 1);
    assert(inspected["details"]["authenticator"]["entries"].get<int>() == 1);
    assert(inspected["details"]["ai"]["secrets"].get<int>() == 1);
    // Ensure raw secrets are not leaked in inspect response
    const auto inspected_str = inspected.dump();
    assert(inspected_str.find("s3cr3t-ssh-pass") == std::string::npos);
    assert(inspected_str.find("JBSWY3DPEHPK3PXP") == std::string::npos);
    assert(inspected_str.find("sk-secret-ai-token") == std::string::npos);

    // Wrong passphrase must fail
    bool wrong_pass_failed = false;
    try
    {
        (void)src_backup.InspectEncryptedBackup(archive, "wrong-password");
    }
    catch (const std::invalid_argument&)
    {
        wrong_pass_failed = true;
    }
    assert(wrong_pass_failed);

    // Tampered archive must fail
    bool tamper_failed = false;
    auto tampered = archive;
    tampered.back() ^= 0x5A;
    try
    {
        (void)src_backup.InspectEncryptedBackup(tampered, passphrase);
    }
    catch (const std::invalid_argument&)
    {
        tamper_failed = true;
    }
    assert(tamper_failed);

    // Restore into a completely fresh target instance (cross-machine / different vault keys!)
    spacestation::ConfigStore dst_store(dst_root / "config.json");
    dst_store.SavePartial({{"dataPath", dst_root.string()}});
    spacestation::netdebug::HttpDebugService dst_netdebug(dst_root / "net-debug.db");
    int plugins_reloaded = 0;
    spacestation::backup::BackupService dst_backup(
        dst_store, dst_netdebug, dst_root,
        {[&]() { ++plugins_reloaded; }}, "1.2.3", "Linux");

    const auto restore_res = dst_backup.RestoreEncryptedBackup(archive, passphrase, {}, "replace");
    assert(restore_res["ok"].get<bool>());
    assert(plugins_reloaded == 1);

    // Verify re-encrypted secrets work natively on target instance
    const auto dst_hosts = dst_store.LoadSshHosts();
    assert(dst_hosts.size() == 1);
    const auto loaded_ssh_cred = dst_store.LoadSshCredentialForHost(dst_hosts[0]);
    assert(loaded_ssh_cred.has_value());
    assert((*loaded_ssh_cred)["password"] == "s3cr3t-ssh-pass");

    const auto loaded_proxy = dst_store.LoadSshProxyForHost(dst_hosts[0]);
    assert(loaded_proxy.has_value());
    assert((*loaded_proxy)["password"] == "proxy-pass-99");

    const auto dst_auth = dst_store.LoadAuthenticatorEntries();
    assert(dst_auth.size() == 1);
    assert(dst_auth[0]["secret"] == "JBSWY3DPEHPK3PXP");

    const auto dst_ai = dst_store.LoadAiProfileSecret(ai_prof["id"].get<std::string>());
    assert(dst_ai.has_value());
    assert((*dst_ai)["apiKey"] == "sk-secret-ai-token");

    assert(dst_store.LoadCommandSnippets().size() == 1);
    assert(dst_store.LoadTransferConfig()["port"].get<int>() == 19090);

    // Verify docs & plugins files
    assert(ReadTextFile(dst_root / "docs" / "d1.md") == "# Hello Space Station\n");
    assert(ReadTextFile(dst_root / "docs" / "assets" / "pic.bin") == std::string("\x89PNG\r\n\x1a\n\x00\x01\x02", 11));
    assert(ReadTextFile(dst_root / "plugins" / "auto-login.js") == "export function onOutput() {}");

    // Verify netDebug workspace
    const auto dst_ws = dst_netdebug.GetWorkspace();
    assert(dst_ws["collections"].size() == 1);
    assert(dst_ws["requests"].size() == 1);

    // Verify merge mode preserves an additional authenticator entry
    dst_store.SaveAuthenticatorEntry({
        {"id", "totp-local"},
        {"name", "AWS"},
        {"secret", "MFRGGZDFMZTWQ2LK"},
    });
    const auto merge_res = dst_backup.RestoreEncryptedBackup(archive, passphrase, {"authenticator"}, "merge");
    assert(merge_res["ok"].get<bool>());
    assert(dst_store.LoadAuthenticatorEntries().size() == 2);

    // Verify local snapshot save / list / read / delete & filename safety
    const auto snap = dst_backup.SaveLocalSnapshot(passphrase, {"authenticator", "docs"}, "before upgrade");
    assert(snap["ok"].get<bool>());
    const auto snap_name = snap["snapshot"]["filename"].get<std::string>();
    const auto listed = dst_backup.ListLocalSnapshots();
    assert(listed["snapshots"].size() == 1);
    assert(listed["snapshots"][0]["filename"] == snap_name);
    const auto read_snap = dst_backup.ReadLocalSnapshot(snap_name);
    assert(read_snap.has_value());
    assert(!dst_backup.ReadLocalSnapshot("../escape.ssbak").has_value());
    assert(!dst_backup.DeleteLocalSnapshot("../escape.ssbak"));
    assert(dst_backup.DeleteLocalSnapshot(snap_name));
    assert(dst_backup.ListLocalSnapshots()["snapshots"].empty());

    std::cout << "backup_service_test passed!" << std::endl;
    return 0;
}
