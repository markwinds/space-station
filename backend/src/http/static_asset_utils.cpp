#include "http/static_asset_utils.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace spacestation::http
{
namespace
{
std::string_view TrimAsciiWhitespace(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
    {
        text.remove_suffix(1);
    }
    return text;
}

std::string ToLowerAscii(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

bool IsViteHashChar(char ch)
{
    const auto uch = static_cast<unsigned char>(ch);
    return std::isalnum(uch) != 0 || ch == '_' || ch == '-';
}

double ParseQValue(std::string_view params)
{
    while (!params.empty())
    {
        const auto semi = params.find(';');
        const auto token = TrimAsciiWhitespace(semi == std::string_view::npos ? params : params.substr(0, semi));
        if (semi == std::string_view::npos)
        {
            params = {};
        }
        else
        {
            params.remove_prefix(semi + 1);
        }

        const auto eq = token.find('=');
        if (eq == std::string_view::npos)
        {
            continue;
        }
        const auto key = ToLowerAscii(TrimAsciiWhitespace(token.substr(0, eq)));
        if (key != "q")
        {
            continue;
        }
        const auto val_view = TrimAsciiWhitespace(token.substr(eq + 1));
        if (val_view.empty())
        {
            return 0.0;
        }
        std::string val_str(val_view);
        char* end = nullptr;
        const double parsed = std::strtod(val_str.c_str(), &end);
        if (end == val_str.c_str() || *end != '\0')
        {
            return 0.0;
        }
        return parsed;
    }
    return 1.0;
}

std::string_view StripWeakPrefix(std::string_view tag)
{
    tag = TrimAsciiWhitespace(tag);
    if (tag.size() >= 2 && (tag[0] == 'W' || tag[0] == 'w') && tag[1] == '/')
    {
        tag.remove_prefix(2);
    }
    return TrimAsciiWhitespace(tag);
}
} // namespace

AcceptedEncodings ParseAcceptEncoding(std::string_view header)
{
    bool br_seen = false;
    bool br_allowed = false;
    bool gzip_seen = false;
    bool gzip_allowed = false;
    bool wildcard_seen = false;
    bool wildcard_allowed = false;

    while (!header.empty())
    {
        const auto comma = header.find(',');
        const auto item = TrimAsciiWhitespace(comma == std::string_view::npos ? header : header.substr(0, comma));
        if (comma == std::string_view::npos)
        {
            header = {};
        }
        else
        {
            header.remove_prefix(comma + 1);
        }
        if (item.empty())
        {
            continue;
        }

        const auto semi = item.find(';');
        const auto coding = ToLowerAscii(TrimAsciiWhitespace(semi == std::string_view::npos ? item : item.substr(0, semi)));
        const double q = semi == std::string_view::npos ? 1.0 : ParseQValue(item.substr(semi + 1));
        const bool allowed = q > 0.0;

        if (coding == "br")
        {
            br_seen = true;
            br_allowed = allowed;
        }
        else if (coding == "gzip" || coding == "x-gzip")
        {
            gzip_seen = true;
            gzip_allowed = allowed;
        }
        else if (coding == "*")
        {
            wildcard_seen = true;
            wildcard_allowed = allowed;
        }
    }

    AcceptedEncodings result;
    result.brotli = br_seen ? br_allowed : (wildcard_seen && wildcard_allowed);
    result.gzip = gzip_seen ? gzip_allowed : (wildcard_seen && wildcard_allowed);
    return result;
}

bool ShouldRevalidateStaticAsset(std::string_view path)
{
    return path == "/index.html" || path == "/sw.js" || path == "/manifest.webmanifest" ||
           path == "/drawio/index.html" || path == "/drawio/js/PreConfig.js";
}

std::optional<HashedAssetKey> ExtractHashedAssetKey(std::string_view path)
{
    constexpr std::string_view kAssetsPrefix = "/assets/";
    if (!path.starts_with(kAssetsPrefix))
    {
        return std::nullopt;
    }

    const auto filename = path.substr(kAssetsPrefix.size());
    if (filename.empty() || filename.find('/') != std::string_view::npos)
    {
        return std::nullopt;
    }

    const auto dot = filename.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= filename.size())
    {
        return std::nullopt;
    }

    const auto base = filename.substr(0, dot);
    const auto ext = filename.substr(dot);

    // Vite emits `<name>-<8-char-base64url-hash>.<ext>` (hash itself may contain `-` or `_`).
    constexpr std::size_t kViteHashLength = 8;
    if (base.size() <= kViteHashLength + 1 || base[base.size() - kViteHashLength - 1] != '-')
    {
        return std::nullopt;
    }

    const auto hash_part = base.substr(base.size() - kViteHashLength);
    if (!std::all_of(hash_part.begin(), hash_part.end(), IsViteHashChar))
    {
        return std::nullopt;
    }

    const auto stem_with_dash = base.substr(0, base.size() - kViteHashLength);
    return HashedAssetKey{
        std::string(kAssetsPrefix) + std::string(stem_with_dash),
        std::string(ext),
    };
}

bool IsHashedStaticAsset(std::string_view path)
{
    return ExtractHashedAssetKey(path).has_value();
}

std::optional<ResolvedAssetMatch> FindCurrentHashedAsset(const EmbeddedAssetStore& store, std::string_view path)
{
    const auto requested_key = ExtractHashedAssetKey(path);
    if (!requested_key)
    {
        return std::nullopt;
    }

    std::optional<ResolvedAssetMatch> match;
    for (const auto& [asset_path, asset] : store)
    {
        const auto candidate_key = ExtractHashedAssetKey(asset_path);
        if (!candidate_key || *candidate_key != *requested_key)
        {
            continue;
        }
        if (match.has_value())
        {
            // Ambiguous stem+extension (e.g. multiple chunks with identical base name);
            // let the client reload instead of risking serving the wrong bundle.
            return std::nullopt;
        }
        match = ResolvedAssetMatch{asset_path, &asset};
    }

    return match;
}

std::string BuildAssetEtag(std::string_view base_etag, std::string_view content_encoding)
{
    if (base_etag.empty())
    {
        return {};
    }
    std::string out;
    out.reserve(base_etag.size() + content_encoding.size() + 3);
    out.push_back('"');
    out.append(base_etag);
    if (!content_encoding.empty())
    {
        out.push_back('-');
        out.append(content_encoding);
    }
    out.push_back('"');
    return out;
}

bool MatchesIfNoneMatch(std::string_view if_none_match, std::string_view current_etag)
{
    if (if_none_match.empty() || current_etag.empty())
    {
        return false;
    }

    const auto normalized_current = StripWeakPrefix(current_etag);
    if (normalized_current.empty())
    {
        return false;
    }

    while (!if_none_match.empty())
    {
        const auto comma = if_none_match.find(',');
        const auto token = TrimAsciiWhitespace(
            comma == std::string_view::npos ? if_none_match : if_none_match.substr(0, comma));
        if (comma == std::string_view::npos)
        {
            if_none_match = {};
        }
        else
        {
            if_none_match.remove_prefix(comma + 1);
        }

        if (token == "*")
        {
            return true;
        }
        if (StripWeakPrefix(token) == normalized_current)
        {
            return true;
        }
    }
    return false;
}

std::string BuildStaticCacheControl(std::string_view path, bool force_no_cache)
{
    if (force_no_cache || ShouldRevalidateStaticAsset(path))
    {
        return "no-cache";
    }
    if (IsHashedStaticAsset(path))
    {
        return "public, max-age=31536000, immutable";
    }
    if (path.starts_with("/assets/") || path.starts_with("/drawio/"))
    {
        return "public, max-age=604800";
    }
    return "public, max-age=86400";
}
} // namespace spacestation::http
