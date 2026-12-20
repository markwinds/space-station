#pragma once

#include "embedded_assets.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace spacestation::http
{
struct AcceptedEncodings
{
    bool brotli = false;
    bool gzip = false;
};

struct HashedAssetKey
{
    std::string prefix;
    std::string extension;

    bool operator==(const HashedAssetKey&) const = default;
};

struct ResolvedAssetMatch
{
    std::string path;
    const EmbeddedAsset* asset = nullptr;
};

AcceptedEncodings ParseAcceptEncoding(std::string_view header);

bool ShouldRevalidateStaticAsset(std::string_view path);

std::optional<HashedAssetKey> ExtractHashedAssetKey(std::string_view path);

bool IsHashedStaticAsset(std::string_view path);

std::optional<ResolvedAssetMatch> FindCurrentHashedAsset(const EmbeddedAssetStore& store, std::string_view path);

std::string BuildAssetEtag(std::string_view base_etag, std::string_view content_encoding);

bool MatchesIfNoneMatch(std::string_view if_none_match, std::string_view current_etag);

std::string BuildStaticCacheControl(std::string_view path, bool force_no_cache);
} // namespace spacestation::http
