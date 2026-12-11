#include "config/config_store.hpp"
#include "docs/docs_service.hpp"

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
    const auto root = std::filesystem::temp_directory_path() / ("space-station-docs-test-" + unique);
    try
    {
        spacestation::ConfigStore store(root / "config.json");
        store.SavePartial({{"dataPath", (root / "data").string()}});
        spacestation::docs::DocsService docs(store);

        const auto folder = docs.CreateFolder({{"name", "架构文档"}});
        const auto folder_id = folder.value("id", "");
        Expect(!folder_id.empty(), "folder id was empty");

        const auto sub = docs.CreateFolder({{"name", "设计"}, {"parentId", folder_id}});
        const auto sub_id = sub.value("id", "");
        Expect(sub.value("parentId", "") == folder_id, "subfolder parent mismatch");

        const auto doc = docs.CreateDocument({
            {"title", "系统架构"},
            {"folderId", sub_id},
            {"content", "# 标题\n\n这是 Markdown 文档内容，支持关键词搜索。"},
        });
        const auto doc_id = doc.value("id", "");
        Expect(!doc_id.empty(), "doc id was empty");
        Expect(std::filesystem::is_regular_file(root / "data" / "docs" / "pages" / (doc_id + ".md")),
               "markdown file was not written to disk");

        const auto loaded = docs.GetDocument(doc_id);
        Expect(loaded.value("content", "").find("关键词搜索") != std::string::npos, "loaded content mismatch");

        const auto search = docs.SearchDocuments("关键词");
        Expect(search.size() == 1 && search[0].value("id", "") == doc_id, "search failed");

        const auto updated = docs.UpdateDocument({
            {"id", doc_id},
            {"title", "系统架构 v2"},
            {"pinned", true},
            {"content", "# 新标题"},
        });
        Expect(updated.value("title", "") == "系统架构 v2" && updated.value("pinned", false), "doc update failed");

        const auto diagram = docs.CreateAsset("drawio.svg", "<svg content=\"v1\"></svg>");
        const auto filename = diagram.value("filename", "");
        Expect(diagram.value("kind", "") == "drawio" && filename.ends_with(".drawio.svg"), "drawio asset creation failed");
        const auto read_v1 = docs.ReadAsset(filename);
        Expect(read_v1.has_value() && read_v1->data == "<svg content=\"v1\"></svg>" && read_v1->content_type == "image/svg+xml",
               "drawio asset read failed");

        docs.UpdateAsset(filename, "<svg content=\"v2\"></svg>");
        const auto read_v2 = docs.ReadAsset(filename);
        Expect(read_v2.has_value() && read_v2->data == "<svg content=\"v2\"></svg>", "drawio asset update failed");

        Expect(!docs.ReadAsset("../escape.svg").has_value(), "path traversal was not blocked");
        Expect(docs.DeleteFolder(folder_id), "folder deletion failed");
        Expect(docs.GetTree()["folders"].empty() && docs.GetTree()["docs"].empty(), "recursive folder delete did not clean children");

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
