#include "config/config_store.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace
{
void Expect(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

template <typename Action>
void ExpectThrows(Action&& action, const char* message)
{
    try
    {
        action();
    }
    catch (const std::exception&)
    {
        return;
    }
    throw std::runtime_error(message);
}
} // namespace

int main()
{
    const auto unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root = std::filesystem::temp_directory_path() / ("space-station-vault-test-" + unique);
    try
    {
        spacestation::ConfigStore store(root / "config.json");
        store.SavePartial({{"dataPath", (root / "data").string()}});
        const auto basic_cred = store.SaveSshCredentialProfile({
            {"name", "Basic Vault Cred"},
            {"method", "password"},
            {"username", "root"},
            {"password", "correct horse battery staple"},
        });
        const auto basic_cred_id = basic_cred.value("id", "");
        Expect(!basic_cred_id.empty(), "saved credential profile id was empty");
        const auto basic_host = nlohmann::json{{"id", "host-1"}, {"username", ""}, {"credentialId", basic_cred_id}};
        Expect(store.HostHasSshCredential(basic_host), "saved credential was not found");
        const auto credential = store.LoadSshCredentialForHost(basic_host);
        Expect(credential.has_value(), "saved credential could not be decrypted");
        Expect(credential->value("password", "") == "correct horse battery staple", "credential changed after decrypt");
        const auto database = root / "data" / "space-station.db";
        const auto key = root / "data" / "ssh" / "vault.key";
        Expect(std::filesystem::is_regular_file(database), "vault database was not created");
        Expect(std::filesystem::file_size(key) == 32, "vault key has the wrong size");
        Expect(store.DeleteSshCredentialProfile(basic_cred_id), "credential was not deleted");
        Expect(!store.HostHasSshCredential(basic_host), "deleted credential was still found");

        store.SaveAuthenticatorEntry({
            {"id", "otp-1"},
            {"name", "Example"},
            {"issuer", "Example Inc"},
            {"account", "user@example.com"},
            {"secret", "JBSWY3DPEHPK3PXP"},
            {"algorithm", "SHA1"},
            {"digits", 6},
            {"period", 30},
        });
        const auto authenticator_entries = store.LoadAuthenticatorEntries();
        Expect(authenticator_entries.size() == 1, "authenticator entry was not saved");
        Expect(authenticator_entries[0].value("secret", "") == "JBSWY3DPEHPK3PXP", "authenticator secret changed after decrypt");
        const auto authenticator_key = root / "data" / "authenticator" / "vault.key";
        Expect(std::filesystem::file_size(authenticator_key) == 32, "authenticator vault key has the wrong size");
        std::ifstream database_input(database, std::ios::binary);
        const std::string database_contents((std::istreambuf_iterator<char>(database_input)), std::istreambuf_iterator<char>());
        Expect(database_contents.find("JBSWY3DPEHPK3PXP") == std::string::npos, "authenticator secret was stored as plaintext");
        store.DeleteAuthenticatorEntry("otp-1");
        Expect(store.LoadAuthenticatorEntries().empty(), "authenticator entry was not deleted");

        store.SaveSshHosts(nlohmann::json::array({
            {
                {"id", "jump-1"},
                {"name", "Jump"},
                {"host", "192.0.2.10"},
                {"port", 22},
                {"username", "jump-user"},
                {"useAgent", true},
                {"favorite", true},
                {"lastUsedAt", "2026-07-26T12:34:56.000Z"},
            },
            {
                {"id", "target-1"},
                {"name", "Target"},
                {"host", "192.0.2.20"},
                {"port", 22},
                {"username", "target-user"},
                {"jumpHostId", "jump-1"},
                {"skipHostKeyCheck", true},
            },
        }));
        const auto hosts = store.LoadSshHosts();
        Expect(hosts.size() == 2, "SSH hosts were not saved");
        Expect(hosts[0].value("useAgent", false), "SSH agent setting was not persisted");
        Expect(hosts[0].value("favorite", false), "SSH favorite setting was not persisted");
        Expect(hosts[0].value("lastUsedAt", "") == "2026-07-26T12:34:56.000Z", "SSH recent-use timestamp was not persisted");
        Expect(hosts[1].value("jumpHostId", "") == "jump-1", "jump host setting was not persisted");
        Expect(hosts[1].value("skipHostKeyCheck", false), "skipHostKeyCheck setting was not persisted");

        const auto saved_snippet = store.SaveCommandSnippet({
            {"id", "snippet-1"},
            {"name", "Disk usage"},
            {"command", "df -h"},
            {"action", "insert"},
            {"pinned", true},
        });
        Expect(saved_snippet.value("action", "") == "insert", "command snippet action was not saved");
        Expect(!saved_snippet.contains("pinned"), "browser-only pinned state was stored in the shared library");
        store.SaveCommandSnippet({
            {"id", "snippet-1"},
            {"name", "Disk usage updated"},
            {"command", "df -h /"},
            {"action", "run"},
        });
        const auto snippets = store.LoadCommandSnippets();
        Expect(snippets.size() == 1, "saving a shared snippet created a duplicate");
        Expect(snippets[0].value("name", "") == "Disk usage updated", "shared snippet was not updated by id");
        Expect(store.DeleteCommandSnippet("snippet-1"), "shared snippet was not deleted");
        Expect(store.LoadCommandSnippets().empty(), "deleted shared snippet was still returned");
        Expect(!store.DeleteCommandSnippet("missing"), "deleting a missing shared snippet reported success");
        ExpectThrows([&] {
            store.SaveCommandSnippet({{"id", "invalid"}, {"name", ""}, {"command", "whoami"}});
        }, "invalid shared snippet was accepted");

        ExpectThrows([&] {
            store.SaveSshHosts(nlohmann::json::array({{
                {"id", "self"},
                {"name", "Self"},
                {"host", "192.0.2.30"},
                {"port", 22},
                {"username", "root"},
                {"jumpHostId", "self"},
            }}));
        }, "self-referencing jump host was accepted");
        ExpectThrows([&] {
            store.SaveSshHosts(nlohmann::json::array({
                {
                    {"id", "first"},
                    {"name", "First"},
                    {"host", "192.0.2.40"},
                    {"port", 22},
                    {"username", "root"},
                    {"jumpHostId", "second"},
                },
                {
                    {"id", "second"},
                    {"name", "Second"},
                    {"host", "192.0.2.50"},
                    {"port", 22},
                    {"username", "root"},
                    {"jumpHostId", "first"},
                },
            }));
        }, "nested jump hosts were accepted");
        ExpectThrows([&] {
            store.SavePartial({{"httpEnabled", true}, {"port", 8443}, {"httpPort", 8443}});
        }, "conflicting HTTP and HTTPS ports were accepted");

        // Shared SSH credential profiles: create, reuse across hosts, username fallback/override, update, delete, migration
        const auto shared_cred = store.SaveSshCredentialProfile({
            {"name", "Prod Ops"},
            {"method", "password"},
            {"username", "ops"},
            {"password", "shared-secret-1"},
        });
        const auto shared_cred_id = shared_cred.value("id", "");
        Expect(!shared_cred_id.empty(), "shared credential id was empty");
        Expect(shared_cred.value("username", "") == "ops", "shared credential username was not saved");
        Expect(!shared_cred.contains("password"), "shared credential metadata leaked password");

        store.SaveSshHosts(nlohmann::json::array({
            {
                {"id", "shared-h1"},
                {"name", "App 1"},
                {"host", "192.0.2.101"},
                {"port", 22},
                {"username", ""},
                {"credentialId", shared_cred_id},
            },
            {
                {"id", "shared-h2"},
                {"name", "App 2"},
                {"host", "192.0.2.102"},
                {"port", 22},
                {"username", "ubuntu"},
                {"credentialId", shared_cred_id},
            },
        }));
        const auto shared_hosts = store.LoadSshHosts();
        Expect(shared_hosts.size() == 2, "hosts using shared credential were not saved");
        std::string resolved_user_1;
        const auto resolved_cred_1 = store.LoadSshCredentialForHost(shared_hosts[0], &resolved_user_1);
        Expect(resolved_cred_1.has_value() && resolved_cred_1->value("password", "") == "shared-secret-1",
               "host 1 could not load shared credential");
        Expect(resolved_user_1 == "ops", "host 1 did not inherit credential default username");
        std::string resolved_user_2;
        const auto resolved_cred_2 = store.LoadSshCredentialForHost(shared_hosts[1], &resolved_user_2);
        Expect(resolved_cred_2.has_value() && resolved_cred_2->value("password", "") == "shared-secret-1",
               "host 2 could not load shared credential");
        Expect(resolved_user_2 == "ubuntu", "host 2 username override did not take precedence");

        const auto profiles_before = store.LoadSshCredentialProfiles();
        Expect(profiles_before.size() == 1 && profiles_before[0].value("usedByCount", 0) == 2,
               "shared credential usedByCount was wrong");

        // Deleting one referencing host must keep the shared credential intact
        store.SaveSshHosts(nlohmann::json::array({shared_hosts[0]}));
        Expect(store.HostHasSshCredential(shared_hosts[0]), "deleting sibling host removed shared credential");

        // Updating profile metadata without resending secret keeps secret
        store.SaveSshCredentialProfile({
            {"id", shared_cred_id},
            {"name", "Prod Ops Renamed"},
            {"method", "password"},
            {"username", "ops2"},
        });
        const auto after_rename = store.LoadSshCredentialForHost(shared_hosts[0], &resolved_user_1);
        Expect(after_rename.has_value() && after_rename->value("password", "") == "shared-secret-1",
               "updating profile metadata wiped saved password");
        Expect(resolved_user_1 == "ops2", "updated credential default username did not take effect");

        // Deleting shared credential detaches host and backfills username so host remains valid
        Expect(store.DeleteSshCredentialProfile(shared_cred_id), "shared credential profile was not deleted");
        const auto detached_hosts = store.LoadSshHosts();
        Expect(detached_hosts.size() == 1, "host disappeared after deleting shared credential");
        Expect(detached_hosts[0].value("credentialId", "").empty(), "deleted credentialId was not cleared from host");
        Expect(detached_hosts[0].value("username", "") == "ops2",
               "host with empty username did not receive backfilled default username");

        // Shared SSH proxy profiles: create, encrypt password, bind host, update keeping password, delete detaches host
        const auto saved_proxy = store.SaveSshProxyProfile({
            {"name", "Local Clash"},
            {"type", "socks5"},
            {"host", "127.0.0.1"},
            {"port", 7890},
            {"username", "proxy-user"},
            {"password", "proxy-pass-1"},
        });
        const auto proxy_id = saved_proxy.value("id", "");
        Expect(!proxy_id.empty(), "proxy id was empty");
        Expect(saved_proxy.value("hasPassword", false), "proxy password flag was false");
        Expect(!saved_proxy.contains("password"), "proxy profile leaked plaintext password");

        auto hosts_with_proxy = store.LoadSshHosts();
        hosts_with_proxy[0]["proxyId"] = proxy_id;
        store.SaveSshHosts(hosts_with_proxy);
        const auto loaded_proxies = store.LoadSshProxyProfiles();
        Expect(loaded_proxies.size() == 1 && loaded_proxies[0].value("usedByCount", 0) == 1,
               "proxy usedByCount was wrong");
        const auto resolved_proxy = store.LoadSshProxyForHost(store.LoadSshHosts()[0]);
        Expect(resolved_proxy.has_value() && resolved_proxy->value("password", "") == "proxy-pass-1",
               "resolved proxy password did not match");

        store.SaveSshProxyProfile({
            {"id", proxy_id},
            {"name", "Local Clash Updated"},
            {"type", "http"},
            {"host", "127.0.0.1"},
            {"port", 7891},
            {"username", "proxy-user"},
        });
        const auto updated_proxy = store.LoadSshProxyForHost(store.LoadSshHosts()[0]);
        Expect(updated_proxy.has_value() && updated_proxy->value("type", "") == "http" &&
                   updated_proxy->value("port", 0) == 7891 && updated_proxy->value("password", "") == "proxy-pass-1",
               "updating proxy metadata did not preserve saved password");

        Expect(store.DeleteSshProxyProfile(proxy_id), "proxy profile was not deleted");
        Expect(store.LoadSshHosts()[0].value("proxyId", "").empty(), "deleted proxyId was not cleared from host");
        Expect(!store.LoadSshProxyForHost(store.LoadSshHosts()[0]).has_value(), "deleted proxy still resolved");

        // Regression: UTF-8 multi-byte truncation in TCP serial targets must produce valid UTF-8 JSON
        std::string long_chinese_note;
        for (int i = 0; i < 120; ++i) long_chinese_note += "中文";
        const auto saved_tcp = store.SaveTcpSerialTargets(nlohmann::json::array({{
            {"id", "tcp-1"},
            {"name", long_chinese_note},
            {"host", "192.168.1.10"},
            {"port", 8080},
            {"note", long_chinese_note},
        }}));
        Expect(saved_tcp.size() == 1, "TCP serial target was not saved");
        Expect(!saved_tcp.dump().empty(), "TCP serial target UTF-8 serialization failed");
        const auto reloaded_tcp = store.LoadTcpSerialTargets();
        Expect(reloaded_tcp.size() == 1 && !reloaded_tcp.dump().empty(), "TCP serial target UTF-8 reload failed");

        // AI profile vault tests
        const auto saved_ai = store.SaveAiProfile({
            {"name", "DeepSeek"},
            {"baseUrl", "https://api.deepseek.com/v1/"},
            {"model", "deepseek-chat"},
            {"apiKey", "sk-secret-test-key-12345"},
            {"proxy", "http://127.0.0.1:7890"},
            {"temperature", 0.3},
            {"maxTokens", 4096},
            {"timeoutSeconds", 60},
        });
        const auto ai_id = saved_ai.value("id", "");
        Expect(!ai_id.empty(), "saved AI profile id was empty");
        Expect(saved_ai.value("baseUrl", "") == "https://api.deepseek.com/v1", "AI baseUrl trailing slash was not trimmed");
        Expect(saved_ai.value("hasApiKey", false), "saved AI profile did not mark hasApiKey");
        Expect(!saved_ai.contains("apiKey"), "saved AI profile leaked plaintext apiKey");
        Expect(saved_ai.value("isDefault", false), "first AI profile should become default");

        std::ifstream ai_db_input(database, std::ios::binary);
        const std::string ai_db_contents((std::istreambuf_iterator<char>(ai_db_input)), std::istreambuf_iterator<char>());
        Expect(ai_db_contents.find("sk-secret-test-key-12345") == std::string::npos, "AI apiKey was stored as plaintext");
        Expect(std::filesystem::file_size(root / "data" / "ai" / "vault.key") == 32, "AI vault key has the wrong size");

        const auto resolved_ai = store.LoadAiProfileSecret();
        Expect(resolved_ai.has_value() && resolved_ai->value("apiKey", "") == "sk-secret-test-key-12345",
               "default AI profile secret did not decrypt");

        store.SaveAiProfile({
            {"id", ai_id},
            {"name", "DeepSeek Updated"},
            {"baseUrl", "https://api.deepseek.com/v1"},
            {"model", "deepseek-reasoner"},
        });
        const auto updated_ai = store.LoadAiProfileSecret(ai_id);
        Expect(updated_ai.has_value() && updated_ai->value("model", "") == "deepseek-reasoner" &&
                   updated_ai->value("apiKey", "") == "sk-secret-test-key-12345",
               "updating AI profile metadata did not preserve saved apiKey");

        store.SaveAiProfile({
            {"id", ai_id},
            {"name", "DeepSeek NoKey"},
            {"baseUrl", "https://api.deepseek.com/v1"},
            {"model", "deepseek-chat"},
            {"clearApiKey", true},
        });
        const auto cleared_ai = store.LoadAiProfileSecret(ai_id);
        Expect(cleared_ai.has_value() && cleared_ai->value("apiKey", "").empty() && !cleared_ai->value("hasApiKey", true),
               "clearing AI apiKey failed");

        const auto second_ai = store.SaveAiProfile({
            {"name", "Local Ollama"},
            {"baseUrl", "http://127.0.0.1:11434/v1"},
            {"model", "qwen2.5-coder:7b"},
            {"isDefault", true},
        });
        const auto second_ai_id = second_ai.value("id", "");
        const auto all_ai = store.LoadAiProfiles();
        Expect(all_ai.size() == 2, "expected 2 AI profiles");
        Expect(!all_ai[0].value("isDefault", true) && all_ai[1].value("isDefault", false),
               "default flag did not transfer to second AI profile");

        Expect(store.DeleteAiProfile(second_ai_id), "second AI profile was not deleted");
        const auto remaining_ai = store.LoadAiProfiles();
        Expect(remaining_ai.size() == 1 && remaining_ai[0].value("isDefault", false),
               "remaining AI profile did not become default after deletion");
        Expect(store.DeleteAiProfile(ai_id), "first AI profile was not deleted");
        Expect(store.LoadAiProfiles().empty(), "AI profiles should be empty");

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
