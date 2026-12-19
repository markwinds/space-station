#include "clipboard/clipboard_service.hpp"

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
    const auto dir = MakeTempDir("ss-clipboard-test");
    struct Cleanup
    {
        std::filesystem::path p;
        ~Cleanup()
        {
            std::error_code ec;
            std::filesystem::remove_all(p, ec);
        }
    } cleanup{dir};

    spacestation::clipboard::ClipboardService svc(dir, false);
    std::vector<nlohmann::json> events;
    svc.SetEventCallback([&](const nlohmann::json& ev) { events.push_back(ev); });

    // Create normal text item
    const auto t1 = svc.CreateTextItem({
        {"content", "https://example.com/hello"},
        {"deviceLabel", "MacBook"},
        {"ttlSeconds", 3600},
    });
    assert(t1["ok"].get<bool>());
    const auto t1_id = t1["item"]["id"].get<std::string>();
    assert(t1["item"]["content"] == "https://example.com/hello");
    assert(!t1["item"]["masked"].get<bool>());
    assert(events.size() == 1 && events[0]["type"] == "created");

    // Create burn-after-read secret text item
    const auto secret = svc.CreateTextItem({
        {"content", "OTP-987654"},
        {"deviceLabel", "iPhone"},
        {"burnAfterRead", true},
    });
    const auto secret_id = secret["item"]["id"].get<std::string>();
    assert(secret["item"]["masked"].get<bool>());
    assert(secret["item"]["content"].get<std::string>().empty());

    // List hides burn-after-read text content
    const auto listed = svc.ListItems();
    assert(listed["items"].size() == 2);
    for (const auto& item : listed["items"])
    {
        if (item["id"] == secret_id)
        {
            assert(item["masked"].get<bool>());
            assert(item["content"].get<std::string>().empty());
        }
    }

    // Consuming burn-after-read text reveals content and deletes it immediately
    const auto consumed = svc.ConsumeTextItem(secret_id);
    assert(consumed.has_value());
    assert((*consumed)["burned"].get<bool>());
    assert((*consumed)["item"]["content"] == "OTP-987654");
    assert(!svc.ConsumeTextItem(secret_id).has_value());

    // Upload image & burn-after-read file
    const std::string png_bytes("\x89PNG\r\n\x1a\n\x00\x01\x02", 11);
    const auto img = svc.CreateFileItem("shot.png", "image/png", png_bytes, "MacBook", 3600, false, false);
    assert(img["item"]["kind"] == "image");
    const auto img_id = img["item"]["id"].get<std::string>();
    const auto img_blob = svc.ReadItemBlob(img_id, false);
    assert(img_blob.has_value() && img_blob->data == png_bytes && !img_blob->burned);

    const auto burn_file = svc.CreateFileItem("secret.key", "application/octet-stream", "PRIVATE-KEY", "Linux", 3600, true, false);
    const auto bf_id = burn_file["item"]["id"].get<std::string>();
    assert(burn_file["item"]["kind"] == "file");
    // Must reject non-consume preview read on burn-after-read blob
    assert(!svc.ReadItemBlob(bf_id, false).has_value());
    // Consume read returns bytes and burns
    const auto bf_blob = svc.ReadItemBlob(bf_id, true);
    assert(bf_blob.has_value() && bf_blob->data == "PRIVATE-KEY" && bf_blob->burned);
    assert(!svc.ReadItemBlob(bf_id, true).has_value());

    // Pin t1, then ClearItems(keep_pinned = true) keeps t1 and deletes img
    const auto pinned = svc.UpdateItem(t1_id, {{"pinned", true}});
    assert(pinned.has_value() && (*pinned)["pinned"].get<bool>());
    assert((*pinned)["expiresAtMs"].get<std::int64_t>() == 0);

    const int cleared = svc.ClearItems(true);
    assert(cleared == 1);
    const auto after_clear = svc.ListItems();
    assert(after_clear["items"].size() == 1);
    assert(after_clear["items"][0]["id"] == t1_id);
    assert(!std::filesystem::exists(dir / "blobs" / (img_id + ".bin")));

    // Delete pinned item manually
    assert(svc.DeleteItem(t1_id));
    assert(svc.ListItems()["items"].empty());

    std::cout << "clipboard_service_test passed!" << std::endl;
    return 0;
}
