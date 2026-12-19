#include "backup/backup_service.hpp"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace spacestation::backup
{
namespace
{
constexpr std::array<unsigned char, 4> kArchiveMagic = {'S', 'S', 'B', 'K'};
constexpr std::uint16_t kArchiveVersion = 1;
constexpr std::uint16_t kFlagZlibCompressed = 1;
constexpr std::uint32_t kDefaultPbkdf2Iterations = 210000;
constexpr std::uint32_t kMinPbkdf2Iterations = 10000;
constexpr std::uint32_t kMaxPbkdf2Iterations = 2000000;
constexpr std::size_t kSaltSize = 16;
constexpr std::size_t kNonceSize = 12;
constexpr std::size_t kTagSize = 16;
constexpr std::size_t kHeaderAadSize = 4 + 2 + 2 + 4 + kSaltSize + kNonceSize; // 40 bytes
constexpr std::size_t kHeaderTotalSize = kHeaderAadSize + kTagSize;            // 56 bytes
constexpr std::size_t kMaxUncompressedBundleBytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMinPassphraseLength = 6;

struct CipherCtxDeleter
{
    void operator()(EVP_CIPHER_CTX* ctx) const { EVP_CIPHER_CTX_free(ctx); }
};
using CipherCtx = std::unique_ptr<EVP_CIPHER_CTX, CipherCtxDeleter>;

struct StringCleanser
{
    std::string& value;
    ~StringCleanser()
    {
        if (!value.empty())
        {
            OPENSSL_cleanse(value.data(), value.size());
        }
    }
};

struct KeyCleanser
{
    std::array<unsigned char, 32>& key;
    ~KeyCleanser() { OPENSSL_cleanse(key.data(), key.size()); }
};

void AppendU16BE(std::string& out, std::uint16_t v)
{
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>(v & 0xFF));
}

void AppendU32BE(std::string& out, std::uint32_t v)
{
    out.push_back(static_cast<char>((v >> 24) & 0xFF));
    out.push_back(static_cast<char>((v >> 16) & 0xFF));
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>(v & 0xFF));
}

void AppendU64BE(std::string& out, std::uint64_t v)
{
    for (int shift = 56; shift >= 0; shift -= 8)
    {
        out.push_back(static_cast<char>((v >> shift) & 0xFF));
    }
}

std::uint16_t ReadU16BE(const unsigned char* p)
{
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | static_cast<std::uint16_t>(p[1]));
}

std::uint32_t ReadU32BE(const unsigned char* p)
{
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

std::uint64_t ReadU64BE(const unsigned char* p)
{
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
    {
        v = (v << 8) | static_cast<std::uint64_t>(p[i]);
    }
    return v;
}

std::string CurrentIsoUtc()
{
    const auto now = std::chrono::system_clock::now();
    const auto sec = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &sec);
#else
    gmtime_r(&sec, &utc);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec);
    return std::string(buf);
}

std::string CurrentFilenameTimestamp()
{
    const auto now = std::chrono::system_clock::now();
    const auto sec = std::chrono::system_clock::to_time_t(now);
    std::tm local_tm{};
#ifdef _WIN32
    localtime_s(&local_tm, &sec);
#else
    localtime_r(&sec, &local_tm);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d%02d%02d-%02d%02d%02d",
                  local_tm.tm_year + 1900, local_tm.tm_mon + 1, local_tm.tm_mday,
                  local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec);
    return std::string(buf);
}

std::string FileTimeToIsoUtc(std::filesystem::file_time_type ft)
{
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const auto sec = std::chrono::system_clock::to_time_t(sctp);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &sec);
#else
    gmtime_r(&sec, &utc);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec);
    return std::string(buf);
}

std::string CompressZlib(std::string_view input)
{
    z_stream stream{};
    if (deflateInit(&stream, Z_DEFAULT_COMPRESSION) != Z_OK)
    {
        throw std::runtime_error("压缩备份数据时初始化 zlib 失败。");
    }
    struct DeflateGuard
    {
        z_stream& s;
        ~DeflateGuard() { deflateEnd(&s); }
    } guard{stream};

    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.data()));
    stream.avail_in = static_cast<uInt>(input.size());
    std::size_t remaining = input.size();
    const char* cursor = input.data();

    std::string output;
    output.reserve(std::min<std::size_t>(input.size() / 2 + 256, 4ULL * 1024ULL * 1024ULL));
    std::array<unsigned char, 32768> chunk{};

    constexpr std::size_t kMaxChunk = 1024ULL * 1024ULL * 512ULL;
    while (true)
    {
        if (stream.avail_in == 0 && remaining > 0)
        {
            const std::size_t feed = std::min<std::size_t>(remaining, kMaxChunk);
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(cursor));
            stream.avail_in = static_cast<uInt>(feed);
            cursor += feed;
            remaining -= feed;
        }
        const int flush = (remaining == 0) ? Z_FINISH : Z_NO_FLUSH;
        stream.next_out = chunk.data();
        stream.avail_out = static_cast<uInt>(chunk.size());
        const int rc = deflate(&stream, flush);
        if (rc != Z_OK && rc != Z_STREAM_END)
        {
            throw std::runtime_error("备份数据压缩失败。");
        }
        const std::size_t produced = chunk.size() - stream.avail_out;
        if (produced > 0)
        {
            output.append(reinterpret_cast<const char*>(chunk.data()), produced);
        }
        if (rc == Z_STREAM_END)
        {
            break;
        }
    }
    return output;
}

std::string DecompressZlib(std::string_view input)
{
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK)
    {
        throw std::runtime_error("解压备份数据时初始化 zlib 失败。");
    }
    struct InflateGuard
    {
        z_stream& s;
        ~InflateGuard() { inflateEnd(&s); }
    } guard{stream};

    const char* cursor = input.data();
    std::size_t remaining = input.size();
    std::string output;
    std::array<unsigned char, 32768> chunk{};

    while (true)
    {
        if (stream.avail_in == 0 && remaining > 0)
        {
            const std::size_t feed = std::min<std::size_t>(remaining, 512ULL * 1024ULL * 1024ULL);
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(cursor));
            stream.avail_in = static_cast<uInt>(feed);
            cursor += feed;
            remaining -= feed;
        }
        stream.next_out = chunk.data();
        stream.avail_out = static_cast<uInt>(chunk.size());
        const int rc = inflate(&stream, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END)
        {
            throw std::runtime_error("备份数据解压失败或文件已损坏。");
        }
        const std::size_t produced = chunk.size() - stream.avail_out;
        if (output.size() + produced > kMaxUncompressedBundleBytes)
        {
            throw std::runtime_error("备份文件解压后体积超过安全上限。");
        }
        if (produced > 0)
        {
            output.append(reinterpret_cast<const char*>(chunk.data()), produced);
        }
        if (rc == Z_STREAM_END)
        {
            break;
        }
        if (produced == 0 && stream.avail_in == 0 && remaining == 0)
        {
            throw std::runtime_error("备份数据不完整。");
        }
    }
    return output;
}

std::array<unsigned char, 32> DeriveKey(const std::string& passphrase,
                                        const unsigned char* salt,
                                        std::uint32_t iterations)
{
    std::array<unsigned char, 32> key{};
    if (PKCS5_PBKDF2_HMAC(passphrase.data(), static_cast<int>(passphrase.size()),
                          salt, static_cast<int>(kSaltSize),
                          static_cast<int>(iterations),
                          EVP_sha256(),
                          static_cast<int>(key.size()), key.data()) != 1)
    {
        OPENSSL_cleanse(key.data(), key.size());
        throw std::runtime_error("备份密钥派生失败。");
    }
    return key;
}

std::string EncryptArchive(const std::string& raw_bundle, const std::string& passphrase)
{
    if (passphrase.size() < kMinPassphraseLength)
    {
        throw std::invalid_argument("备份口令至少需要 6 个字符。");
    }

    auto compressed = CompressZlib(raw_bundle);
    StringCleanser compressed_guard{compressed};

    std::array<unsigned char, kSaltSize> salt{};
    std::array<unsigned char, kNonceSize> nonce{};
    std::array<unsigned char, kTagSize> tag{};
    if (RAND_bytes(salt.data(), static_cast<int>(salt.size())) != 1 ||
        RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) != 1)
    {
        throw std::runtime_error("生成备份加密随机数失败。");
    }

    auto key = DeriveKey(passphrase, salt.data(), kDefaultPbkdf2Iterations);
    KeyCleanser key_guard{key};

    std::string header_aad;
    header_aad.reserve(kHeaderAadSize);
    header_aad.append(reinterpret_cast<const char*>(kArchiveMagic.data()), kArchiveMagic.size());
    AppendU16BE(header_aad, kArchiveVersion);
    AppendU16BE(header_aad, kFlagZlibCompressed);
    AppendU32BE(header_aad, kDefaultPbkdf2Iterations);
    header_aad.append(reinterpret_cast<const char*>(salt.data()), salt.size());
    header_aad.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());

    std::string ciphertext(compressed.size() + 16, '\0');
    CipherCtx ctx(EVP_CIPHER_CTX_new());
    int written = 0;
    int total = 0;
    bool ok = ctx &&
              EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
              EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(nonce.size()), nullptr) == 1 &&
              EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), nonce.data()) == 1 &&
              EVP_EncryptUpdate(ctx.get(), nullptr, &written,
                                reinterpret_cast<const unsigned char*>(header_aad.data()),
                                static_cast<int>(header_aad.size())) == 1;

    if (ok)
    {
        std::size_t offset = 0;
        while (offset < compressed.size())
        {
            const std::size_t step = std::min<std::size_t>(compressed.size() - offset, 64ULL * 1024ULL * 1024ULL);
            if (EVP_EncryptUpdate(ctx.get(),
                                  reinterpret_cast<unsigned char*>(ciphertext.data()) + total,
                                  &written,
                                  reinterpret_cast<const unsigned char*>(compressed.data()) + offset,
                                  static_cast<int>(step)) != 1)
            {
                ok = false;
                break;
            }
            total += written;
            offset += step;
        }
    }
    if (ok && EVP_EncryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(ciphertext.data()) + total, &written) == 1)
    {
        total += written;
    }
    else
    {
        ok = false;
    }
    if (!ok || EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, static_cast<int>(tag.size()), tag.data()) != 1)
    {
        throw std::runtime_error("备份加密失败。");
    }
    ciphertext.resize(static_cast<std::size_t>(total));

    std::string archive;
    archive.reserve(kHeaderTotalSize + ciphertext.size());
    archive.append(header_aad);
    archive.append(reinterpret_cast<const char*>(tag.data()), tag.size());
    archive.append(ciphertext);
    return archive;
}

std::string DecryptArchive(const std::string& archive_bytes, const std::string& passphrase)
{
    if (passphrase.empty())
    {
        throw std::invalid_argument("请输入备份口令。");
    }
    if (archive_bytes.size() < kHeaderTotalSize)
    {
        throw std::invalid_argument("无效的 Space Station 备份文件（文件头不完整）。");
    }

    const auto* raw = reinterpret_cast<const unsigned char*>(archive_bytes.data());
    if (std::memcmp(raw, kArchiveMagic.data(), kArchiveMagic.size()) != 0)
    {
        throw std::invalid_argument("文件格式不匹配，不是有效的 Space Station 加密备份（.ssbak）。");
    }

    const std::uint16_t version = ReadU16BE(raw + 4);
    const std::uint16_t flags = ReadU16BE(raw + 6);
    const std::uint32_t iterations = ReadU32BE(raw + 8);
    if (version != kArchiveVersion)
    {
        throw std::invalid_argument("不支持的备份文件版本：" + std::to_string(version));
    }
    if (iterations < kMinPbkdf2Iterations || iterations > kMaxPbkdf2Iterations)
    {
        throw std::invalid_argument("备份文件密钥参数无效。");
    }

    const unsigned char* salt = raw + 12;
    const unsigned char* nonce = raw + 12 + kSaltSize;
    const unsigned char* tag = raw + kHeaderAadSize;
    const unsigned char* ciphertext = raw + kHeaderTotalSize;
    const std::size_t ciphertext_len = archive_bytes.size() - kHeaderTotalSize;

    auto key = DeriveKey(passphrase, salt, iterations);
    KeyCleanser key_guard{key};

    std::string plaintext(ciphertext_len + 16, '\0');
    StringCleanser plaintext_guard{plaintext};

    CipherCtx ctx(EVP_CIPHER_CTX_new());
    int written = 0;
    int total = 0;
    bool ok = ctx &&
              EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
              EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(kNonceSize), nullptr) == 1 &&
              EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), nonce) == 1 &&
              EVP_DecryptUpdate(ctx.get(), nullptr, &written, raw, static_cast<int>(kHeaderAadSize)) == 1;

    if (ok)
    {
        std::size_t offset = 0;
        while (offset < ciphertext_len)
        {
            const std::size_t step = std::min<std::size_t>(ciphertext_len - offset, 64ULL * 1024ULL * 1024ULL);
            if (EVP_DecryptUpdate(ctx.get(),
                                  reinterpret_cast<unsigned char*>(plaintext.data()) + total,
                                  &written,
                                  ciphertext + offset,
                                  static_cast<int>(step)) != 1)
            {
                ok = false;
                break;
            }
            total += written;
            offset += step;
        }
    }
    if (ok && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, static_cast<int>(kTagSize),
                                  const_cast<unsigned char*>(tag)) != 1)
    {
        ok = false;
    }
    if (ok && EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(plaintext.data()) + total, &written) == 1)
    {
        total += written;
    }
    else
    {
        ok = false;
    }
    if (!ok)
    {
        throw std::invalid_argument("备份口令错误，或备份文件已被篡改/损坏。");
    }
    plaintext.resize(static_cast<std::size_t>(total));

    if ((flags & kFlagZlibCompressed) != 0)
    {
        return DecompressZlib(plaintext);
    }
    return plaintext;
}

bool IsSafeRelativePath(std::string_view rel)
{
    if (rel.empty() || rel.size() > 1024) return false;
    if (rel.front() == '/' || rel.front() == '\\') return false;
    if (rel.find('\0') != std::string_view::npos) return false;
    if (rel.size() >= 2 && rel[1] == ':') return false;

    std::size_t start = 0;
    while (start <= rel.size())
    {
        const auto slash = rel.find_first_of("/\\", start);
        const auto part = (slash == std::string_view::npos) ? rel.substr(start) : rel.substr(start, slash - start);
        if (part.empty() || part == "." || part == "..")
        {
            return false;
        }
        if (slash == std::string_view::npos) break;
        start = slash + 1;
    }
    return true;
}

bool IsSafeSnapshotFilename(std::string_view name)
{
    if (name.size() < 7 || name.size() > 160) return false;
    if (!name.ends_with(".ssbak")) return false;
    if (name.find("..") != std::string_view::npos) return false;
    for (unsigned char ch : name)
    {
        if (!(std::isalnum(ch) || ch == '.' || ch == '_' || ch == '-'))
        {
            return false;
        }
    }
    return true;
}

std::string SanitizeSnapshotLabel(std::string_view label)
{
    std::string out;
    out.reserve(std::min<std::size_t>(label.size(), 40));
    for (unsigned char ch : label)
    {
        if (out.size() >= 40) break;
        if (std::isalnum(ch) || ch == '-' || ch == '_')
        {
            out.push_back(static_cast<char>(ch));
        }
        else if (ch == ' ' || ch == '.')
        {
            if (!out.empty() && out.back() != '-') out.push_back('-');
        }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

struct BundleFile
{
    std::string module;
    std::string relative_path;
    std::string content;
};

struct DecodedBundle
{
    nlohmann::json payload;
    std::vector<BundleFile> files;
};

std::string EncodeBundle(const nlohmann::json& payload, const std::vector<BundleFile>& files)
{
    const auto manifest_text = payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    std::string out;
    std::size_t estimated = 8 + manifest_text.size();
    for (const auto& f : files)
    {
        estimated += 14 + f.module.size() + f.relative_path.size() + f.content.size();
    }
    out.reserve(estimated);
    AppendU32BE(out, static_cast<std::uint32_t>(manifest_text.size()));
    out.append(manifest_text);
    AppendU32BE(out, static_cast<std::uint32_t>(files.size()));
    for (const auto& f : files)
    {
        AppendU16BE(out, static_cast<std::uint16_t>(f.module.size()));
        out.append(f.module);
        AppendU32BE(out, static_cast<std::uint32_t>(f.relative_path.size()));
        out.append(f.relative_path);
        AppendU64BE(out, static_cast<std::uint64_t>(f.content.size()));
        out.append(f.content);
    }
    return out;
}

DecodedBundle DecodeBundle(std::string_view raw)
{
    const auto* ptr = reinterpret_cast<const unsigned char*>(raw.data());
    std::size_t pos = 0;
    auto require = [&](std::size_t n) {
        if (n > raw.size() || pos > raw.size() - n)
        {
            throw std::invalid_argument("备份内部数据结构不完整或已损坏。");
        }
    };

    require(4);
    const std::uint32_t manifest_len = ReadU32BE(ptr + pos);
    pos += 4;
    require(manifest_len);
    auto payload = nlohmann::json::parse(raw.substr(pos, manifest_len), nullptr, false);
    pos += manifest_len;
    if (payload.is_discarded() || !payload.is_object())
    {
        throw std::invalid_argument("备份清单 JSON 解析失败。");
    }

    require(4);
    const std::uint32_t file_count = ReadU32BE(ptr + pos);
    pos += 4;
    if (file_count > 100000)
    {
        throw std::invalid_argument("备份包含的文件数量超过安全限制。");
    }

    std::vector<BundleFile> files;
    files.reserve(file_count);
    for (std::uint32_t i = 0; i < file_count; ++i)
    {
        require(2);
        const std::uint16_t mod_len = ReadU16BE(ptr + pos);
        pos += 2;
        require(mod_len);
        std::string module(raw.substr(pos, mod_len));
        pos += mod_len;

        require(4);
        const std::uint32_t path_len = ReadU32BE(ptr + pos);
        pos += 4;
        require(path_len);
        std::string rel_path(raw.substr(pos, path_len));
        pos += path_len;

        if (!IsSafeRelativePath(rel_path))
        {
            throw std::invalid_argument("备份包含非法文件路径：" + rel_path);
        }

        require(8);
        const std::uint64_t content_len = ReadU64BE(ptr + pos);
        pos += 8;
        if (content_len > kMaxUncompressedBundleBytes)
        {
            throw std::invalid_argument("备份中单个文件体积超出限制。");
        }
        require(static_cast<std::size_t>(content_len));
        std::string content(raw.substr(pos, static_cast<std::size_t>(content_len)));
        pos += static_cast<std::size_t>(content_len);

        files.push_back({std::move(module), std::move(rel_path), std::move(content)});
    }

    return {std::move(payload), std::move(files)};
}

void CollectDirectoryFiles(const std::filesystem::path& root,
                           const std::string& module_name,
                           std::vector<BundleFile>& out_files,
                           std::uint64_t& out_total_bytes)
{
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || ec || !std::filesystem::is_directory(root, ec) || ec)
    {
        return;
    }

    for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec))
    {
        const auto& entry = *it;
        std::error_code status_ec;
        if (entry.is_symlink(status_ec) || !entry.is_regular_file(status_ec) || status_ec)
        {
            continue;
        }
        const auto rel = std::filesystem::relative(entry.path(), root, status_ec).generic_string();
        if (status_ec || !IsSafeRelativePath(rel)) continue;
        // Skip transient temp files.
        if (rel.ends_with(".tmp")) continue;

        std::ifstream input(entry.path(), std::ios::binary);
        if (!input) continue;
        std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        out_total_bytes += content.size();
        out_files.push_back({module_name, rel, std::move(content)});
    }
}

std::pair<std::size_t, std::uint64_t> MeasureDirectory(const std::filesystem::path& root)
{
    std::size_t count = 0;
    std::uint64_t bytes = 0;
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || ec || !std::filesystem::is_directory(root, ec) || ec)
    {
        return {0, 0};
    }
    for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec))
    {
        std::error_code st_ec;
        if (it->is_symlink(st_ec) || !it->is_regular_file(st_ec) || st_ec) continue;
        const auto filename = it->path().filename().string();
        if (filename.ends_with(".tmp")) continue;
        ++count;
        const auto sz = it->file_size(st_ec);
        if (!st_ec) bytes += sz;
    }
    return {count, bytes};
}

std::unordered_set<std::string> ResolveModuleSet(const std::vector<std::string>& requested)
{
    const auto& all = BackupService::AllModules();
    std::unordered_set<std::string> allowed(all.begin(), all.end());
    if (requested.empty())
    {
        return allowed;
    }
    std::unordered_set<std::string> selected;
    for (const auto& mod : requested)
    {
        if (allowed.contains(mod))
        {
            selected.insert(mod);
        }
    }
    if (selected.empty())
    {
        throw std::invalid_argument("请至少选择一个有效的备份模块。");
    }
    return selected;
}

void WriteFileBytesAtomic(const std::filesystem::path& target, std::string_view content)
{
    std::filesystem::create_directories(target.parent_path());
    const auto tmp = target.parent_path() / (target.filename().string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            throw std::runtime_error("无法写入文件：" + target.string());
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out)
        {
            std::error_code ignored;
            std::filesystem::remove(tmp, ignored);
            throw std::runtime_error("写入文件失败：" + target.string());
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    if (ec)
    {
        std::error_code rm_ec;
        std::filesystem::remove(target, rm_ec);
        ec.clear();
        std::filesystem::rename(tmp, target, ec);
        if (ec)
        {
            std::filesystem::remove(tmp, rm_ec);
            throw std::runtime_error("替换文件失败：" + target.string());
        }
    }
}

nlohmann::json BuildSafeManifestSummary(const nlohmann::json& payload, const std::vector<BundleFile>& files)
{
    const auto& data = payload.contains("data") && payload["data"].is_object()
                           ? payload["data"]
                           : nlohmann::json::object();

    std::size_t docs_files = 0;
    std::uint64_t docs_bytes = 0;
    std::size_t plugins_files = 0;
    std::uint64_t plugins_bytes = 0;
    for (const auto& f : files)
    {
        if (f.module == "docs")
        {
            ++docs_files;
            docs_bytes += f.content.size();
        }
        else if (f.module == "plugins")
        {
            ++plugins_files;
            plugins_bytes += f.content.size();
        }
    }

    nlohmann::json modules_info = nlohmann::json::object();
    const auto included_list = payload.contains("modules") && payload["modules"].is_array()
                                   ? payload["modules"]
                                   : nlohmann::json::array();
    std::unordered_set<std::string> included;
    for (const auto& m : included_list)
    {
        if (m.is_string()) included.insert(m.get<std::string>());
    }

    if (included.contains("docs"))
    {
        modules_info["docs"] = {{"files", docs_files}, {"bytes", docs_bytes}};
    }
    if (included.contains("plugins"))
    {
        modules_info["plugins"] = {{"files", plugins_files}, {"bytes", plugins_bytes}};
    }
    if (included.contains("ssh") && data.contains("ssh") && data["ssh"].is_object())
    {
        const auto& s = data["ssh"];
        modules_info["ssh"] = {
            {"hosts", s.contains("hosts") && s["hosts"].is_array() ? s["hosts"].size() : 0},
            {"credentials", s.contains("credentials") && s["credentials"].is_object() ? s["credentials"].size() : 0},
            {"proxies", s.contains("proxyProfiles") && s["proxyProfiles"].is_array() ? s["proxyProfiles"].size() : 0},
            {"tcpSerialTargets",
             s.contains("tcpSerialTargets") && s["tcpSerialTargets"].is_array() ? s["tcpSerialTargets"].size() : 0},
            {"commandSnippets",
             s.contains("commandSnippets") && s["commandSnippets"].is_array() ? s["commandSnippets"].size() : 0},
        };
    }
    if (included.contains("authenticator") && data.contains("authenticator") && data["authenticator"].is_object())
    {
        const auto& a = data["authenticator"];
        modules_info["authenticator"] = {
            {"entries", a.contains("entries") && a["entries"].is_array() ? a["entries"].size() : 0},
        };
    }
    if (included.contains("ai") && data.contains("ai") && data["ai"].is_object())
    {
        const auto& a = data["ai"];
        modules_info["ai"] = {
            {"profiles", a.contains("profiles") && a["profiles"].is_array() ? a["profiles"].size() : 0},
            {"secrets", a.contains("secrets") && a["secrets"].is_object() ? a["secrets"].size() : 0},
        };
    }
    if (included.contains("timeManager") && data.contains("timeManager") && data["timeManager"].is_object())
    {
        const auto& t = data["timeManager"];
        modules_info["timeManager"] = {
            {"boards", t.contains("boards") && t["boards"].is_array() ? t["boards"].size() : 0},
            {"tasks", t.contains("tasks") && t["tasks"].is_array() ? t["tasks"].size() : 0},
        };
    }
    if (included.contains("habits") && data.contains("habits") && data["habits"].is_object())
    {
        const auto& h = data["habits"];
        modules_info["habits"] = {
            {"habits", h.contains("habits") && h["habits"].is_array() ? h["habits"].size() : 0},
            {"logs", h.contains("logs") && h["logs"].is_array() ? h["logs"].size() : 0},
        };
    }
    if (included.contains("netDebug") && data.contains("netDebug") && data["netDebug"].is_object())
    {
        const auto& n = data["netDebug"];
        modules_info["netDebug"] = {
            {"collections", n.contains("collections") && n["collections"].is_array() ? n["collections"].size() : 0},
            {"requests", n.contains("requests") && n["requests"].is_array() ? n["requests"].size() : 0},
            {"environments", n.contains("environments") && n["environments"].is_array() ? n["environments"].size() : 0},
        };
    }
    if (included.contains("transfer"))
    {
        modules_info["transfer"] = {{"configured", data.contains("transfer") && data["transfer"].is_object() && !data["transfer"].empty()}};
    }

    return {
        {"formatVersion", payload.value("formatVersion", 1)},
        {"createdAt", payload.value("createdAt", "")},
        {"appVersion", payload.value("appVersion", "")},
        {"platform", payload.value("platform", "")},
        {"modules", included_list},
        {"details", std::move(modules_info)},
        {"totalFiles", files.size()},
        {"totalFileBytes", docs_bytes + plugins_bytes},
    };
}
} // namespace

BackupService::BackupService(ConfigStore& config_store,
                             netdebug::HttpDebugService& http_debug_service,
                             std::filesystem::path data_root,
                             BackupServiceCallbacks callbacks,
                             std::string app_version,
                             std::string platform)
    : config_store_(config_store),
      http_debug_service_(http_debug_service),
      data_root_(std::move(data_root)),
      callbacks_(std::move(callbacks)),
      app_version_(std::move(app_version)),
      platform_(std::move(platform))
{
}

const std::vector<std::string>& BackupService::AllModules()
{
    static const std::vector<std::string> kModules = {
        "docs", "ssh", "authenticator", "ai", "timeManager", "habits", "netDebug", "plugins", "transfer",
    };
    return kModules;
}

std::filesystem::path BackupService::BackupsDirectory() const
{
    return data_root_ / "backups";
}

std::filesystem::path BackupService::DocsDirectory() const
{
    return data_root_ / "docs";
}

std::filesystem::path BackupService::PluginsDirectory() const
{
    return data_root_ / "plugins";
}

nlohmann::json BackupService::GetSummary()
{
    std::lock_guard lock(mutex_);
    const auto all_set = std::unordered_set<std::string>(AllModules().begin(), AllModules().end());
    const auto exported = config_store_.ExportBackupModules(all_set);
    const auto ws = http_debug_service_.GetWorkspace();
    const auto [docs_files, docs_bytes] = MeasureDirectory(DocsDirectory());
    const auto [plugins_files, plugins_bytes] = MeasureDirectory(PluginsDirectory());

    nlohmann::json modules = nlohmann::json::object();
    modules["docs"] = {{"files", docs_files}, {"bytes", docs_bytes}};
    modules["plugins"] = {{"files", plugins_files}, {"bytes", plugins_bytes}};

    if (exported.contains("ssh") && exported["ssh"].is_object())
    {
        const auto& s = exported["ssh"];
        modules["ssh"] = {
            {"hosts", s["hosts"].size()},
            {"credentials", s["credentials"].size()},
            {"proxies", s["proxyProfiles"].size()},
            {"tcpSerialTargets", s["tcpSerialTargets"].size()},
            {"commandSnippets", s["commandSnippets"].size()},
        };
    }
    if (exported.contains("authenticator") && exported["authenticator"].is_object())
    {
        modules["authenticator"] = {{"entries", exported["authenticator"]["entries"].size()}};
    }
    if (exported.contains("ai") && exported["ai"].is_object())
    {
        modules["ai"] = {
            {"profiles", exported["ai"]["profiles"].size()},
            {"secrets", exported["ai"]["secrets"].size()},
        };
    }
    if (exported.contains("timeManager") && exported["timeManager"].is_object())
    {
        const auto& t = exported["timeManager"];
        modules["timeManager"] = {
            {"boards", t.contains("boards") && t["boards"].is_array() ? t["boards"].size() : 0},
            {"tasks", t.contains("tasks") && t["tasks"].is_array() ? t["tasks"].size() : 0},
        };
    }
    if (exported.contains("habits") && exported["habits"].is_object())
    {
        const auto& h = exported["habits"];
        modules["habits"] = {
            {"habits", h.contains("habits") && h["habits"].is_array() ? h["habits"].size() : 0},
            {"logs", h.contains("logs") && h["logs"].is_array() ? h["logs"].size() : 0},
        };
    }
    modules["netDebug"] = {
        {"collections", ws.contains("collections") && ws["collections"].is_array() ? ws["collections"].size() : 0},
        {"requests", ws.contains("requests") && ws["requests"].is_array() ? ws["requests"].size() : 0},
        {"environments", ws.contains("environments") && ws["environments"].is_array() ? ws["environments"].size() : 0},
    };
    modules["transfer"] = {
        {"configured", exported.contains("transfer") && exported["transfer"].is_object() && !exported["transfer"].empty()},
    };

    return {
        {"ok", true},
        {"modules", std::move(modules)},
        {"backupsDir", BackupsDirectory().string()},
        {"snapshots", ListLocalSnapshots()["snapshots"]},
    };
}

std::string BackupService::CreateEncryptedBackup(const std::string& passphrase,
                                                 const std::vector<std::string>& requested_modules,
                                                 nlohmann::json* out_manifest)
{
    if (passphrase.size() < kMinPassphraseLength)
    {
        throw std::invalid_argument("备份口令至少需要 6 个字符。");
    }

    const auto selected = ResolveModuleSet(requested_modules);
    std::lock_guard lock(mutex_);

    auto data = config_store_.ExportBackupModules(selected);
    if (selected.contains("netDebug"))
    {
        const auto ws = http_debug_service_.GetWorkspace();
        data["netDebug"] = {
            {"collections", ws.contains("collections") ? ws["collections"] : nlohmann::json::array()},
            {"requests", ws.contains("requests") ? ws["requests"] : nlohmann::json::array()},
            {"environments", ws.contains("environments") ? ws["environments"] : nlohmann::json::array()},
        };
    }

    std::vector<BundleFile> files;
    std::uint64_t total_file_bytes = 0;
    if (selected.contains("docs"))
    {
        CollectDirectoryFiles(DocsDirectory(), "docs", files, total_file_bytes);
    }
    if (selected.contains("plugins"))
    {
        CollectDirectoryFiles(PluginsDirectory(), "plugins", files, total_file_bytes);
    }

    nlohmann::json module_list = nlohmann::json::array();
    for (const auto& mod : AllModules())
    {
        if (selected.contains(mod)) module_list.push_back(mod);
    }

    nlohmann::json payload = {
        {"formatVersion", 1},
        {"createdAt", CurrentIsoUtc()},
        {"appVersion", app_version_},
        {"platform", platform_},
        {"modules", module_list},
        {"data", std::move(data)},
    };

    if (out_manifest)
    {
        *out_manifest = BuildSafeManifestSummary(payload, files);
    }

    auto raw_bundle = EncodeBundle(payload, files);
    StringCleanser raw_guard{raw_bundle};
    return EncryptArchive(raw_bundle, passphrase);
}

nlohmann::json BackupService::InspectEncryptedBackup(const std::string& archive_bytes,
                                                     const std::string& passphrase) const
{
    auto raw_bundle = DecryptArchive(archive_bytes, passphrase);
    StringCleanser raw_guard{raw_bundle};
    const auto decoded = DecodeBundle(raw_bundle);
    auto manifest = BuildSafeManifestSummary(decoded.payload, decoded.files);
    manifest["ok"] = true;
    manifest["archiveBytes"] = archive_bytes.size();
    return manifest;
}

nlohmann::json BackupService::RestoreEncryptedBackup(const std::string& archive_bytes,
                                                     const std::string& passphrase,
                                                     const std::vector<std::string>& requested_modules,
                                                     const std::string& mode)
{
    const bool merge = (mode == "merge");
    if (mode != "replace" && mode != "merge")
    {
        throw std::invalid_argument("恢复模式必须是 replace 或 merge。");
    }

    auto raw_bundle = DecryptArchive(archive_bytes, passphrase);
    StringCleanser raw_guard{raw_bundle};
    const auto decoded = DecodeBundle(raw_bundle);

    std::unordered_set<std::string> available;
    if (decoded.payload.contains("modules") && decoded.payload["modules"].is_array())
    {
        for (const auto& m : decoded.payload["modules"])
        {
            if (m.is_string()) available.insert(m.get<std::string>());
        }
    }

    const auto desired = ResolveModuleSet(requested_modules);
    std::unordered_set<std::string> effective;
    for (const auto& mod : desired)
    {
        if (available.contains(mod))
        {
            effective.insert(mod);
        }
    }
    if (effective.empty())
    {
        throw std::invalid_argument("备份文件中不包含所选的模块数据。");
    }

    std::lock_guard lock(mutex_);
    const auto& data = decoded.payload.contains("data") && decoded.payload["data"].is_object()
                           ? decoded.payload["data"]
                           : nlohmann::json::object();

    nlohmann::json restored_report = config_store_.ImportBackupModules(data, effective, merge);

    if (effective.contains("netDebug") && data.contains("netDebug") && data["netDebug"].is_object())
    {
        const auto ws_result = merge ? http_debug_service_.ImportWorkspace(data["netDebug"])
                                     : http_debug_service_.ReplaceWorkspace(data["netDebug"]);
        if (ws_result.contains("restored"))
        {
            restored_report["netDebug"] = ws_result["restored"];
        }
        else if (ws_result.contains("imported"))
        {
            restored_report["netDebug"] = ws_result["imported"];
        }
    }

    auto restore_dir_module = [&](const std::string& mod_name, const std::filesystem::path& target_dir) {
        if (!effective.contains(mod_name)) return;
        std::size_t file_count = 0;
        std::uint64_t byte_count = 0;

        if (!merge)
        {
            const auto staging = target_dir.parent_path() / (target_dir.filename().string() + ".restore-staging");
            const auto backup_old = target_dir.parent_path() / (target_dir.filename().string() + ".restore-prev");
            std::error_code ec;
            std::filesystem::remove_all(staging, ec);
            std::filesystem::remove_all(backup_old, ec);
            std::filesystem::create_directories(staging);

            for (const auto& f : decoded.files)
            {
                if (f.module != mod_name) continue;
                const auto dest = staging / std::filesystem::path(f.relative_path);
                WriteFileBytesAtomic(dest, f.content);
                ++file_count;
                byte_count += f.content.size();
            }

            const bool had_existing = std::filesystem::exists(target_dir, ec) && !ec;
            if (had_existing)
            {
                std::filesystem::rename(target_dir, backup_old, ec);
                if (ec)
                {
                    std::filesystem::remove_all(staging, ec);
                    throw std::runtime_error("替换目录失败：" + target_dir.string());
                }
            }
            std::filesystem::rename(staging, target_dir, ec);
            if (ec)
            {
                if (had_existing)
                {
                    std::error_code rollback_ec;
                    std::filesystem::rename(backup_old, target_dir, rollback_ec);
                }
                throw std::runtime_error("提交恢复目录失败：" + target_dir.string());
            }
            if (had_existing)
            {
                std::filesystem::remove_all(backup_old, ec);
            }
        }
        else
        {
            std::filesystem::create_directories(target_dir);
            for (const auto& f : decoded.files)
            {
                if (f.module != mod_name) continue;
                const auto dest = target_dir / std::filesystem::path(f.relative_path);
                WriteFileBytesAtomic(dest, f.content);
                ++file_count;
                byte_count += f.content.size();
            }
        }

        restored_report[mod_name] = {{"files", file_count}, {"bytes", byte_count}};
    };

    restore_dir_module("docs", DocsDirectory());
    restore_dir_module("plugins", PluginsDirectory());

    if (effective.contains("plugins") && callbacks_.on_plugins_restored)
    {
        callbacks_.on_plugins_restored();
    }

    nlohmann::json restored_modules = nlohmann::json::array();
    for (const auto& mod : AllModules())
    {
        if (effective.contains(mod)) restored_modules.push_back(mod);
    }

    return {
        {"ok", true},
        {"mode", mode},
        {"restoredModules", std::move(restored_modules)},
        {"report", std::move(restored_report)},
    };
}

nlohmann::json BackupService::ListLocalSnapshots() const
{
    nlohmann::json list = nlohmann::json::array();
    const auto dir = BackupsDirectory();
    std::error_code ec;
    if (std::filesystem::exists(dir, ec) && !ec && std::filesystem::is_directory(dir, ec) && !ec)
    {
        struct SnapshotRow
        {
            std::string filename;
            std::uint64_t size;
            std::string updated_at;
            std::filesystem::file_time_type mtime;
        };
        std::vector<SnapshotRow> rows;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
        {
            if (ec) break;
            std::error_code st_ec;
            if (!entry.is_regular_file(st_ec) || st_ec) continue;
            const auto name = entry.path().filename().string();
            if (!IsSafeSnapshotFilename(name)) continue;
            const auto sz = entry.file_size(st_ec);
            if (st_ec) continue;
            const auto ft = entry.last_write_time(st_ec);
            if (st_ec) continue;
            rows.push_back({name, sz, FileTimeToIsoUtc(ft), ft});
        }
        std::sort(rows.begin(), rows.end(), [](const SnapshotRow& a, const SnapshotRow& b) {
            return a.mtime > b.mtime;
        });
        for (const auto& row : rows)
        {
            list.push_back({
                {"filename", row.filename},
                {"size", row.size},
                {"updatedAt", row.updated_at},
            });
        }
    }
    return {{"ok", true}, {"snapshots", std::move(list)}, {"directory", dir.string()}};
}

nlohmann::json BackupService::SaveLocalSnapshot(const std::string& passphrase,
                                                const std::vector<std::string>& requested_modules,
                                                const std::string& label)
{
    nlohmann::json manifest;
    const auto archive = CreateEncryptedBackup(passphrase, requested_modules, &manifest);

    const auto clean_label = SanitizeSnapshotLabel(label);
    std::string filename = "space-station-" + CurrentFilenameTimestamp();
    if (!clean_label.empty())
    {
        filename += "-" + clean_label;
    }
    filename += ".ssbak";

    const auto target = BackupsDirectory() / filename;
    WriteFileBytesAtomic(target, archive);

    return {
        {"ok", true},
        {"snapshot",
         {
             {"filename", filename},
             {"size", archive.size()},
             {"updatedAt", CurrentIsoUtc()},
             {"path", target.string()},
         }},
        {"manifest", std::move(manifest)},
    };
}

std::optional<std::pair<std::string, std::string>> BackupService::ReadLocalSnapshot(const std::string& filename) const
{
    if (!IsSafeSnapshotFilename(filename))
    {
        return std::nullopt;
    }
    const auto path = BackupsDirectory() / filename;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec || !std::filesystem::is_regular_file(path, ec) || ec)
    {
        return std::nullopt;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) return std::nullopt;
    std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return std::make_pair(filename, std::move(content));
}

bool BackupService::DeleteLocalSnapshot(const std::string& filename)
{
    if (!IsSafeSnapshotFilename(filename))
    {
        return false;
    }
    const auto path = BackupsDirectory() / filename;
    std::error_code ec;
    return std::filesystem::remove(path, ec) && !ec;
}
} // namespace spacestation::backup
