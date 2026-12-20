#include "http/static_asset_utils.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
void Expect(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void TestAcceptEncodingParsing()
{
    {
        const auto enc = spacestation::http::ParseAcceptEncoding("gzip, deflate, br, zstd");
        Expect(enc.brotli, "br should be accepted");
        Expect(enc.gzip, "gzip should be accepted");
    }
    {
        const auto enc = spacestation::http::ParseAcceptEncoding("gzip;q=0.8, br;q=0");
        Expect(!enc.brotli, "br with q=0 must be rejected");
        Expect(enc.gzip, "gzip with q=0.8 must be accepted");
    }
    {
        const auto enc = spacestation::http::ParseAcceptEncoding("BR;Q=1.0");
        Expect(enc.brotli, "case-insensitive BR should be accepted");
        Expect(!enc.gzip, "gzip should not be accepted when omitted");
    }
    {
        const auto enc = spacestation::http::ParseAcceptEncoding("*;q=0.5, br;q=0");
        Expect(!enc.brotli, "explicit br;q=0 overrides wildcard");
        Expect(enc.gzip, "wildcard q>0 allows gzip");
    }
    {
        const auto enc = spacestation::http::ParseAcceptEncoding("identity");
        Expect(!enc.brotli && !enc.gzip, "identity accepts neither br nor gzip");
    }
}

void TestDynamicHashedAssetFallback()
{
    static constexpr unsigned char kDummyA[] = {'a'};
    static constexpr unsigned char kDummyB[] = {'b'};
    static constexpr unsigned char kDummyC[] = {'c'};
    static constexpr unsigned char kDummyD[] = {'d'};

    spacestation::EmbeddedAssetStore store{
        {"/assets/DocsTool-CkNPWayM.js",
         {kDummyA, sizeof(kDummyA), "application/javascript; charset=utf-8", spacestation::EmbeddedAssetEncoding::Brotli,
          "aaaa"}},
        {"/assets/TransferTool-BpWLU-b2.js",
         {kDummyB, sizeof(kDummyB), "application/javascript; charset=utf-8", spacestation::EmbeddedAssetEncoding::Brotli,
          "bbbb"}},
        {"/assets/index-DZDpIe8-.js",
         {kDummyC, sizeof(kDummyC), "application/javascript; charset=utf-8", spacestation::EmbeddedAssetEncoding::Brotli,
          "cccc"}},
        {"/assets/Form-DVjSpKvK.js",
         {kDummyA, sizeof(kDummyA), "application/javascript; charset=utf-8", spacestation::EmbeddedAssetEncoding::Brotli,
          "dddd"}},
        {"/assets/Form-Extra-Ab12Cd34.js",
         {kDummyB, sizeof(kDummyB), "application/javascript; charset=utf-8", spacestation::EmbeddedAssetEncoding::Brotli,
          "eeee"}},
        {"/assets/json.worker-BW3AFRap.js",
         {kDummyC, sizeof(kDummyC), "application/javascript; charset=utf-8", spacestation::EmbeddedAssetEncoding::Brotli,
          "ffff"}},
        {"/assets/json.worker-BJvkdhY4.js",
         {kDummyD, sizeof(kDummyD), "application/javascript; charset=utf-8", spacestation::EmbeddedAssetEncoding::Brotli,
          "1111"}},
    };

    // Previously missing from hardcoded 17-prefix list: DocsTool
    {
        const auto match = spacestation::http::FindCurrentHashedAsset(store, "/assets/DocsTool-OLD12345.js");
        Expect(match.has_value(), "DocsTool stale hash should resolve dynamically");
        Expect(match->path == "/assets/DocsTool-CkNPWayM.js", "DocsTool resolved path mismatch");
    }

    // Hash containing internal hyphen (BpWLU-b2)
    {
        const auto match = spacestation::http::FindCurrentHashedAsset(store, "/assets/TransferTool-Xy_1-9zQ.js");
        Expect(match.has_value(), "TransferTool with hyphenated hash should resolve");
        Expect(match->path == "/assets/TransferTool-BpWLU-b2.js", "TransferTool resolved path mismatch");
    }

    // Hash ending with hyphen (DZDpIe8-)
    {
        const auto match = spacestation::http::FindCurrentHashedAsset(store, "/assets/index-12345678.js");
        Expect(match.has_value(), "index with trailing-hyphen hash should resolve");
        Expect(match->path == "/assets/index-DZDpIe8-.js", "index resolved path mismatch");
    }

    // Prefix collision protection: Form-* must NOT collide with Form-Extra-*
    {
        const auto form_match = spacestation::http::FindCurrentHashedAsset(store, "/assets/Form-11112222.js");
        Expect(form_match.has_value() && form_match->path == "/assets/Form-DVjSpKvK.js",
               "Form-* must match Form only, not Form-Extra");

        const auto extra_match = spacestation::http::FindCurrentHashedAsset(store, "/assets/Form-Extra-99998888.js");
        Expect(extra_match.has_value() && extra_match->path == "/assets/Form-Extra-Ab12Cd34.js",
               "Form-Extra-* must match Form-Extra only");
    }

    // Ambiguous duplicate stem (two json.worker-*.js) must return nullopt rather than guess
    {
        const auto dup_match = spacestation::http::FindCurrentHashedAsset(store, "/assets/json.worker-OLD99999.js");
        Expect(!dup_match.has_value(), "ambiguous duplicate stem must return nullopt");
    }

    // Extension mismatch must not match
    {
        const auto ext_match = spacestation::http::FindCurrentHashedAsset(store, "/assets/DocsTool-OLD12345.css");
        Expect(!ext_match.has_value(), "extension mismatch must not match");
    }

    // Non-hashed paths must not be treated as hashed
    {
        Expect(!spacestation::http::IsHashedStaticAsset("/assets/plain.js"), "plain.js is not hashed");
        Expect(!spacestation::http::IsHashedStaticAsset("/index.html"), "/index.html is not hashed");
        Expect(!spacestation::http::IsHashedStaticAsset("/drawio/app-12345678.js"), "drawio is not /assets/");
    }
}

void TestEtagAndCacheControl()
{
    const auto br_etag = spacestation::http::BuildAssetEtag("0123456789abcdef", "br");
    Expect(br_etag == "\"0123456789abcdef-br\"", "brotli etag format mismatch");

    const auto raw_etag = spacestation::http::BuildAssetEtag("0123456789abcdef", "");
    Expect(raw_etag == "\"0123456789abcdef\"", "identity etag format mismatch");

    Expect(spacestation::http::MatchesIfNoneMatch("\"0123456789abcdef-br\"", br_etag), "exact ETag should match");
    Expect(spacestation::http::MatchesIfNoneMatch("W/\"0123456789abcdef-br\"", br_etag), "weak ETag should match");
    Expect(spacestation::http::MatchesIfNoneMatch("\"other\", \"0123456789abcdef-br\"", br_etag),
           "ETag list should match");
    Expect(spacestation::http::MatchesIfNoneMatch("*", br_etag), "wildcard If-None-Match should match");
    Expect(!spacestation::http::MatchesIfNoneMatch("\"0123456789abcdef-gzip\"", br_etag),
           "different encoding ETag must not match");

    Expect(spacestation::http::BuildStaticCacheControl("/assets/vendor-vue-DzhOpHSY.js", false) ==
               "public, max-age=31536000, immutable",
           "hashed asset should be immutable");
    Expect(spacestation::http::BuildStaticCacheControl("/assets/vendor-vue-DzhOpHSY.js", true) == "no-cache",
           "fallback hashed asset must be no-cache");
    Expect(spacestation::http::BuildStaticCacheControl("/index.html", false) == "no-cache",
           "index.html must be no-cache");
    Expect(spacestation::http::BuildStaticCacheControl("/drawio/js/app.min.js", false) == "public, max-age=604800",
           "drawio asset should cache 7 days");
}
} // namespace

int main()
{
    try
    {
        TestAcceptEncodingParsing();
        TestDynamicHashedAssetFallback();
        TestEtagAndCacheControl();
        std::cout << "static_asset_utils_test passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "static_asset_utils_test failed: " << error.what() << '\n';
        return 1;
    }
}
