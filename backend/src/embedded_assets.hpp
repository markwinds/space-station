#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace spacestation
{
enum class EmbeddedAssetEncoding : std::uint8_t
{
    Identity = 0,
    Gzip = 1,
    Brotli = 2,
};

struct EmbeddedAsset
{
    const unsigned char* data;
    std::size_t size;
    std::string_view content_type;
    EmbeddedAssetEncoding encoding = EmbeddedAssetEncoding::Identity;
    std::string_view etag;
};

using EmbeddedAssetStore = std::unordered_map<std::string, EmbeddedAsset>;

extern const EmbeddedAssetStore kEmbeddedAssets;
} // namespace spacestation
