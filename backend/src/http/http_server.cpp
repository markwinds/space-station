#include "http/http_server.hpp"

#include "cert/certificate_service.hpp"
#include "embedded_assets.hpp"
#include "http/static_asset_utils.hpp"
#include "ir/ir_presets.hpp"
#include "logging/logger.hpp"
#include "serial/serial_websocket.hpp"
#include "serial/browser_serial_share_websocket.hpp"
#include "ssh/ssh_websocket.hpp"
#include "version/build_info.hpp"

#include <drogon/utils/Utilities.h>
#include <nlohmann/json.hpp>
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace spacestation
{
namespace
{
constexpr std::size_t kMaximumHttpRequestBodySize = 128ULL * 1024ULL * 1024ULL;
constexpr double kTlsCertificateReloadIntervalSeconds = 60.0;

template <typename T, void (*Deleter)(T*)>
using OpenSslPtr = std::unique_ptr<T, decltype(Deleter)>;

std::string StripPrefix(std::string path, std::string_view prefix)
{
    if (path == prefix)
    {
        return "/";
    }
    if (path.starts_with(prefix) && path.size() > prefix.size() && path[prefix.size()] == '/')
    {
        return path.substr(prefix.size());
    }
    return path;
}

bool IsStaticAssetRequest(const std::string& path)
{
    return path.starts_with("/assets/") || path.starts_with("/drawio/");
}

std::string GunzipBuffer(const unsigned char* data, std::size_t size)
{
    z_stream stream{};
    stream.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data));
    stream.avail_in = static_cast<uInt>(size);
    if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK)
    {
        return {};
    }
    std::string output;
    std::array<char, 16384> chunk{};
    int ret = Z_OK;
    while (ret == Z_OK)
    {
        stream.next_out = reinterpret_cast<Bytef*>(chunk.data());
        stream.avail_out = static_cast<uInt>(chunk.size());
        ret = inflate(&stream, Z_NO_FLUSH);
        const auto produced = chunk.size() - stream.avail_out;
        if (produced > 0) output.append(chunk.data(), produced);
    }
    inflateEnd(&stream);
    return ret == Z_STREAM_END ? output : std::string{};
}

std::string GetOrCreateGzipFromBrotli(const std::string& cache_key, const EmbeddedAsset& asset)
{
    static std::shared_mutex cache_mutex;
    static std::unordered_map<std::string, std::string> gzip_cache;

    {
        std::shared_lock lock(cache_mutex);
        if (const auto it = gzip_cache.find(cache_key); it != gzip_cache.end())
        {
            return it->second;
        }
    }

    const auto plain = drogon::utils::brotliDecompress(reinterpret_cast<const char*>(asset.data), asset.size);
    if (plain.empty() && asset.size > 0)
    {
        return {};
    }
    auto gzipped = drogon::utils::gzipCompress(plain.data(), plain.size());
    if (gzipped.empty() && !plain.empty())
    {
        return {};
    }

    {
        std::unique_lock lock(cache_mutex);
        auto [it, inserted] = gzip_cache.emplace(cache_key, std::move(gzipped));
        return it->second;
    }
}

drogon::ContentType StaticAssetContentType(const std::string& path)
{
    const auto extension = std::filesystem::path(path).extension().string();
    if (extension == ".html")
    {
        return drogon::CT_TEXT_HTML;
    }
    if (extension == ".js" || extension == ".mjs")
    {
        return drogon::CT_TEXT_JAVASCRIPT;
    }
    if (extension == ".css")
    {
        return drogon::CT_TEXT_CSS;
    }
    if (extension == ".json" || extension == ".webmanifest")
    {
        return drogon::CT_APPLICATION_JSON;
    }
    if (extension == ".svg")
    {
        return drogon::CT_IMAGE_SVG_XML;
    }
    if (extension == ".png")
    {
        return drogon::CT_IMAGE_PNG;
    }
    if (extension == ".ico")
    {
        return drogon::CT_IMAGE_XICON;
    }
    return drogon::CT_APPLICATION_OCTET_STREAM;
}

drogon::HttpResponsePtr BuildEmbeddedAssetResponse(const EmbeddedAsset& asset,
                                                   const std::string& canonical_path,
                                                   const drogon::HttpRequestPtr& req,
                                                   bool force_no_cache)
{
    const auto accepted = http::ParseAcceptEncoding(req ? req->getHeader("accept-encoding") : std::string{});

    std::string_view chosen_encoding;
    const bool has_compressed_source = asset.encoding != EmbeddedAssetEncoding::Identity;
    if (asset.encoding == EmbeddedAssetEncoding::Brotli)
    {
        if (accepted.brotli)
        {
            chosen_encoding = "br";
        }
        else if (accepted.gzip)
        {
            chosen_encoding = "gzip";
        }
    }
    else if (asset.encoding == EmbeddedAssetEncoding::Gzip)
    {
        if (accepted.gzip)
        {
            chosen_encoding = "gzip";
        }
    }

    const auto etag = http::BuildAssetEtag(asset.etag, chosen_encoding);
    const auto cache_control = http::BuildStaticCacheControl(canonical_path, force_no_cache);

    if (!etag.empty() && req && http::MatchesIfNoneMatch(req->getHeader("if-none-match"), etag))
    {
        auto not_modified = drogon::HttpResponse::newHttpResponse();
        not_modified->setStatusCode(drogon::k304NotModified);
        not_modified->addHeader("ETag", etag);
        if (!cache_control.empty())
        {
            not_modified->addHeader("Cache-Control", cache_control);
        }
        if (has_compressed_source)
        {
            not_modified->addHeader("Vary", "Accept-Encoding");
        }
        return not_modified;
    }

    auto response = drogon::HttpResponse::newHttpResponse();
    if (asset.encoding == EmbeddedAssetEncoding::Brotli)
    {
        if (chosen_encoding == "br")
        {
            response->setBody(std::string(reinterpret_cast<const char*>(asset.data), asset.size));
            response->addHeader("Content-Encoding", "br");
        }
        else if (chosen_encoding == "gzip")
        {
            auto gzipped = GetOrCreateGzipFromBrotli(canonical_path, asset);
            if (!gzipped.empty())
            {
                response->setBody(std::move(gzipped));
                response->addHeader("Content-Encoding", "gzip");
            }
            else
            {
                chosen_encoding = {};
                response->setBody(
                    drogon::utils::brotliDecompress(reinterpret_cast<const char*>(asset.data), asset.size));
            }
        }
        else
        {
            response->setBody(drogon::utils::brotliDecompress(reinterpret_cast<const char*>(asset.data), asset.size));
        }
        response->addHeader("Vary", "Accept-Encoding");
    }
    else if (asset.encoding == EmbeddedAssetEncoding::Gzip)
    {
        if (chosen_encoding == "gzip")
        {
            response->setBody(std::string(reinterpret_cast<const char*>(asset.data), asset.size));
            response->addHeader("Content-Encoding", "gzip");
        }
        else
        {
            response->setBody(GunzipBuffer(asset.data, asset.size));
        }
        response->addHeader("Vary", "Accept-Encoding");
    }
    else
    {
        response->setBody(std::string(reinterpret_cast<const char*>(asset.data), asset.size));
    }

    if (!asset.content_type.empty())
    {
        response->setContentTypeString(std::string(asset.content_type));
    }
    else
    {
        response->setContentTypeCode(StaticAssetContentType(canonical_path));
    }

    const auto final_etag = http::BuildAssetEtag(asset.etag, chosen_encoding);
    if (!final_etag.empty())
    {
        response->addHeader("ETag", final_etag);
    }
    if (!cache_control.empty())
    {
        response->addHeader("Cache-Control", cache_control);
    }
    return response;
}

drogon::HttpResponsePtr JsonResponse(const nlohmann::json& payload,
                                     drogon::HttpStatusCode status = drogon::k200OK)
{
    auto response = drogon::HttpResponse::newHttpResponse();
    response->setContentTypeCode(drogon::CT_APPLICATION_JSON);
    response->setStatusCode(status);
    response->setBody(payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    return response;
}

std::uint64_t ParseStrictUint64(std::string_view text, const char* label)
{
    if (text.empty())
    {
        throw std::invalid_argument(std::string(label) + " 不能为空。");
    }
    std::uint64_t value = 0;
    const auto* begin = text.data();
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end)
    {
        throw std::invalid_argument(std::string(label) + " 必须是非负整数。");
    }
    return value;
}

bool ParseJsonBody(const drogon::HttpRequestPtr& req,
                   nlohmann::json& body,
                   std::function<void(const drogon::HttpResponsePtr&)>& callback)
{
    body = nlohmann::json::parse(req->body(), nullptr, false);
    if (body.is_discarded() || !body.is_object())
    {
        callback(JsonResponse({{"code", "invalid_json"}, {"message", "request body must be a JSON object"}},
                              drogon::k400BadRequest));
        return false;
    }
    return true;
}

bool RequireSecureRequest(const drogon::HttpRequestPtr& request,
                          std::function<void(const drogon::HttpResponsePtr&)>& callback)
{
    if (request->isOnSecureConnection() || request->peerAddr().isLoopbackIp())
    {
        return true;
    }
    callback(JsonResponse({{"code", "https_required"}, {"message", "SSH 管理接口只允许通过 HTTPS 访问。"}},
                          drogon::k403Forbidden));
    return false;
}

bool RequireLoopbackRequest(const drogon::HttpRequestPtr& request,
                            std::function<void(const drogon::HttpResponsePtr&)>& callback)
{
    if (request->peerAddr().isLoopbackIp())
    {
        return true;
    }
    callback(JsonResponse({{"code", "local_access_required"},
                           {"message", "文件管理器只允许从运行 Space Station 的本机访问。"}},
                          drogon::k403Forbidden));
    return false;
}

drogon::HttpStatusCode StatusForToolResult(const nlohmann::json& result)
{
    return result.value("ok", false) ? drogon::k200OK : drogon::k400BadRequest;
}

void AddCertificateExtension(X509* certificate, int nid, const char* value)
{
    X509V3_CTX context{};
    X509V3_set_ctx(&context, certificate, certificate, nullptr, nullptr, 0);
    OpenSslPtr<X509_EXTENSION, X509_EXTENSION_free> extension(
        X509V3_EXT_conf_nid(nullptr, &context, nid, const_cast<char*>(value)),
        X509_EXTENSION_free);
    if (!extension || X509_add_ext(certificate, extension.get(), -1) != 1)
    {
        throw std::runtime_error("TLS 默认证书扩展生成失败。");
    }
}

void WritePrivateKey(EVP_PKEY* key, const std::filesystem::path& path)
{
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path());
    }
#ifdef _WIN32
    OpenSslPtr<BIO, BIO_free_all> bio(BIO_new_file(path.string().c_str(), "w"), BIO_free_all);
#else
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
    {
        throw std::runtime_error("TLS 默认私钥创建失败。");
    }
    std::FILE* file = ::fdopen(fd, "w");
    if (!file)
    {
        ::close(fd);
        throw std::runtime_error("TLS 默认私钥打开失败。");
    }
    OpenSslPtr<BIO, BIO_free_all> bio(BIO_new_fp(file, BIO_CLOSE), BIO_free_all);
    if (!bio)
    {
        std::fclose(file);
        throw std::runtime_error("TLS 默认私钥写入失败。");
    }
#endif
    if (!bio || PEM_write_bio_PrivateKey(bio.get(), key, nullptr, nullptr, 0, nullptr, nullptr) != 1)
    {
        throw std::runtime_error("TLS 默认私钥写入失败。");
    }
}

void WriteCertificate(X509* certificate, const std::filesystem::path& path)
{
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path());
    }
    OpenSslPtr<BIO, BIO_free_all> bio(BIO_new_file(path.string().c_str(), "w"), BIO_free_all);
    if (!bio || PEM_write_bio_X509(bio.get(), certificate) != 1)
    {
        throw std::runtime_error("TLS 默认证书写入失败。");
    }
}

void GenerateDefaultTlsCertificate(const std::filesystem::path& certificate_path,
                                   const std::filesystem::path& private_key_path)
{
    OpenSslPtr<EVP_PKEY_CTX, EVP_PKEY_CTX_free> key_context(EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr),
                                                            EVP_PKEY_CTX_free);
    EVP_PKEY* raw_key = nullptr;
    if (!key_context || EVP_PKEY_keygen_init(key_context.get()) != 1 ||
        EVP_PKEY_CTX_set_rsa_keygen_bits(key_context.get(), 2048) != 1 ||
        EVP_PKEY_keygen(key_context.get(), &raw_key) != 1)
    {
        throw std::runtime_error("TLS 默认私钥生成失败。");
    }
    OpenSslPtr<EVP_PKEY, EVP_PKEY_free> key(raw_key, EVP_PKEY_free);

    OpenSslPtr<X509, X509_free> certificate(X509_new(), X509_free);
    OpenSslPtr<BIGNUM, BN_free> serial(BN_new(), BN_free);
    OpenSslPtr<ASN1_INTEGER, ASN1_INTEGER_free> serial_integer(ASN1_INTEGER_new(), ASN1_INTEGER_free);
    if (!certificate || !serial || !serial_integer || BN_rand(serial.get(), 128, 0, 0) != 1 ||
        BN_to_ASN1_INTEGER(serial.get(), serial_integer.get()) == nullptr ||
        X509_set_version(certificate.get(), 2L) != 1 ||
        X509_set_serialNumber(certificate.get(), serial_integer.get()) != 1 ||
        X509_gmtime_adj(X509_getm_notBefore(certificate.get()), 0) == nullptr ||
        X509_gmtime_adj(X509_getm_notAfter(certificate.get()), 3650L * 24L * 60L * 60L) == nullptr ||
        X509_set_pubkey(certificate.get(), key.get()) != 1)
    {
        throw std::runtime_error("TLS 默认证书生成失败。");
    }

    X509_NAME* name = X509_get_subject_name(certificate.get());
    if (!name ||
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                   reinterpret_cast<const unsigned char*>("localhost"), -1, -1, 0) != 1 ||
        X509_set_issuer_name(certificate.get(), name) != 1)
    {
        throw std::runtime_error("TLS 默认证书主题生成失败。");
    }

    AddCertificateExtension(certificate.get(), NID_basic_constraints, "critical,CA:FALSE");
    AddCertificateExtension(certificate.get(), NID_key_usage, "critical,digitalSignature,keyEncipherment");
    AddCertificateExtension(certificate.get(), NID_ext_key_usage, "serverAuth");
    AddCertificateExtension(certificate.get(), NID_subject_alt_name, "DNS:localhost,IP:127.0.0.1");

    if (X509_sign(certificate.get(), key.get(), EVP_sha256()) <= 0)
    {
        throw std::runtime_error("TLS 默认证书签名失败。");
    }

    WritePrivateKey(key.get(), private_key_path);
    WriteCertificate(certificate.get(), certificate_path);
}

void EnsureTlsCertificate(const std::string& certificate_path, const std::string& private_key_path)
{
    const auto cert = std::filesystem::path(certificate_path);
    const auto key = std::filesystem::path(private_key_path);
    if (std::filesystem::exists(cert) && std::filesystem::exists(key))
    {
        return;
    }
    GenerateDefaultTlsCertificate(cert, key);
}

std::vector<std::pair<std::string, std::string>> BuildMutualTlsConfig(const std::string& trusted_root_certificate_path)
{
    if (trusted_root_certificate_path.empty())
    {
        return {};
    }

    if (!std::filesystem::exists(trusted_root_certificate_path))
    {
        throw std::runtime_error("TLS 客户端根证书文件不存在：" + trusted_root_certificate_path);
    }

    return {
        {"VerifyCAFile", trusted_root_certificate_path},
        {"RequestCAFile", trusted_root_certificate_path},
        {"VerifyMode", "Request,Require"},
    };
}

struct TlsCertificateSnapshot
{
    std::string certificate_pem;
    std::string private_key_pem;
    std::string trusted_root_pem;

    bool operator==(const TlsCertificateSnapshot&) const = default;
};

std::optional<std::string> ReadFileBytes(const std::string& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        return std::nullopt;
    }
    std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad())
    {
        return std::nullopt;
    }
    return content;
}

std::optional<TlsCertificateSnapshot> LoadTlsCertificateSnapshot(const std::string& certificate_path,
                                                                 const std::string& private_key_path,
                                                                 const std::string& trusted_root_certificate_path)
{
    const auto certificate_pem = ReadFileBytes(certificate_path);
    const auto private_key_pem = ReadFileBytes(private_key_path);
    if (!certificate_pem.has_value() || certificate_pem->empty() || !private_key_pem.has_value() ||
        private_key_pem->empty())
    {
        return std::nullopt;
    }

    TlsCertificateSnapshot snapshot{
        .certificate_pem = *certificate_pem,
        .private_key_pem = *private_key_pem,
    };

    if (!trusted_root_certificate_path.empty())
    {
        const auto trusted_root_pem = ReadFileBytes(trusted_root_certificate_path);
        if (!trusted_root_pem.has_value() || trusted_root_pem->empty())
        {
            return std::nullopt;
        }
        snapshot.trusted_root_pem = *trusted_root_pem;
    }

    return snapshot;
}

bool ValidateTlsCertificateSnapshot(const TlsCertificateSnapshot& snapshot)
{
    auto fail = []() {
        ERR_clear_error();
        return false;
    };

    OpenSslPtr<BIO, BIO_free_all> cert_bio(
        BIO_new_mem_buf(snapshot.certificate_pem.data(), static_cast<int>(snapshot.certificate_pem.size())),
        BIO_free_all);
    if (!cert_bio)
    {
        return fail();
    }
    OpenSslPtr<X509, X509_free> cert(PEM_read_bio_X509(cert_bio.get(), nullptr, nullptr, nullptr), X509_free);
    if (!cert)
    {
        return fail();
    }

    OpenSslPtr<BIO, BIO_free_all> key_bio(
        BIO_new_mem_buf(snapshot.private_key_pem.data(), static_cast<int>(snapshot.private_key_pem.size())),
        BIO_free_all);
    if (!key_bio)
    {
        return fail();
    }
    OpenSslPtr<EVP_PKEY, EVP_PKEY_free> key(PEM_read_bio_PrivateKey(key_bio.get(), nullptr, nullptr, nullptr),
                                            EVP_PKEY_free);
    if (!key)
    {
        return fail();
    }

    if (X509_check_private_key(cert.get(), key.get()) != 1)
    {
        return fail();
    }

    if (!snapshot.trusted_root_pem.empty())
    {
        OpenSslPtr<BIO, BIO_free_all> ca_bio(
            BIO_new_mem_buf(snapshot.trusted_root_pem.data(), static_cast<int>(snapshot.trusted_root_pem.size())),
            BIO_free_all);
        if (!ca_bio)
        {
            return fail();
        }
        OpenSslPtr<X509, X509_free> ca_cert(PEM_read_bio_X509(ca_bio.get(), nullptr, nullptr, nullptr), X509_free);
        if (!ca_cert)
        {
            return fail();
        }
    }

    return true;
}

template <typename AddListener>
void AddAllAddressListeners(AddListener&& add_listener)
{
    add_listener("0.0.0.0");
    add_listener("::");
}

std::string SanitizeFileName(std::string file_name)
{
    for (auto& character : file_name)
    {
        const auto byte = static_cast<unsigned char>(character);
        if (character == '/' || character == '\\' || character == ':' || character == '"' ||
            character == ';' || byte < 0x20 || byte == 0x7f)
        {
            character = '_';
        }
    }
    if (file_name.empty() || file_name == "." || file_name == "..")
    {
        return "download";
    }
    return file_name;
}

std::string FormatIsoUtcNow()
{
    const auto now = std::chrono::system_clock::now();
    const auto seconds = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec);
    return std::string(buffer);
}

std::string TrimCopy(std::string value)
{
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::string NormalizePathForCompare(const std::string& path)
{
    if (path.empty()) return {};
    return std::filesystem::path(path).lexically_normal().generic_string();
}

nlohmann::json BuildCertificateSummaryFromFile(const std::string& cert_path)
{
    if (cert_path.empty())
    {
        return {{"loaded", false}, {"error", "未配置证书路径"}};
    }
    const auto pem = ReadFileBytes(cert_path);
    if (!pem.has_value() || pem->empty())
    {
        return {{"loaded", false}, {"error", "证书文件不存在或无法读取"}};
    }
    const auto parsed = cert::ParseCertificate({{"certificatePem", *pem}});
    if (!parsed.value("ok", false))
    {
        return {{"loaded", false}, {"error", parsed.value("error", "证书解析失败")}};
    }
    const auto subject = parsed.value("subject", nlohmann::json::object());
    const auto issuer = parsed.value("issuer", nlohmann::json::object());
    const auto san = parsed.value("san", nlohmann::json::object());
    return {
        {"loaded", true},
        {"subjectCn", subject.value("commonName", subject.value("raw", ""))},
        {"issuerCn", issuer.value("commonName", issuer.value("raw", ""))},
        {"validFrom", parsed.value("validFrom", "")},
        {"validTo", parsed.value("validTo", "")},
        {"validFromIso", parsed.value("validFromIso", "")},
        {"validToIso", parsed.value("validToIso", "")},
        {"daysRemaining", parsed.value("daysRemaining", 0)},
        {"status", parsed.value("status", "valid")},
        {"selfSigned", parsed.value("selfSigned", false)},
        {"sha256Fingerprint", parsed.value("sha256Fingerprint", "")},
        {"publicKeyAlgorithm", parsed.value("publicKeyAlgorithm", "")},
        {"publicKeyBits", parsed.value("publicKeyBits", 0)},
        {"sanDns", san.value("dns", nlohmann::json::array())},
        {"sanIps", san.value("ips", nlohmann::json::array())},
    };
}

void ValidateTlsPathsOrThrow(const std::string& certificate_path,
                             const std::string& private_key_path,
                             const std::string& trusted_root_certificate_path)
{
    std::error_code ec;
    if (!std::filesystem::is_regular_file(certificate_path, ec))
    {
        throw std::invalid_argument("HTTPS 证书文件不存在或不可访问：" + certificate_path);
    }
    const auto cert_pem = ReadFileBytes(certificate_path);
    if (!cert_pem.has_value() || cert_pem->empty())
    {
        throw std::invalid_argument("无法读取 HTTPS 证书文件：" + certificate_path);
    }

    if (!std::filesystem::is_regular_file(private_key_path, ec))
    {
        throw std::invalid_argument("HTTPS 私钥文件不存在或不可访问：" + private_key_path);
    }
    const auto key_pem = ReadFileBytes(private_key_path);
    if (!key_pem.has_value() || key_pem->empty())
    {
        throw std::invalid_argument("无法读取 HTTPS 私钥文件：" + private_key_path);
    }

    OpenSslPtr<BIO, BIO_free_all> cert_bio(
        BIO_new_mem_buf(cert_pem->data(), static_cast<int>(cert_pem->size())), BIO_free_all);
    OpenSslPtr<X509, X509_free> cert(
        cert_bio ? PEM_read_bio_X509(cert_bio.get(), nullptr, nullptr, nullptr) : nullptr, X509_free);
    if (!cert)
    {
        ERR_clear_error();
        throw std::invalid_argument("HTTPS 证书文件不是有效的 PEM X.509 证书。");
    }

    OpenSslPtr<BIO, BIO_free_all> key_bio(
        BIO_new_mem_buf(key_pem->data(), static_cast<int>(key_pem->size())), BIO_free_all);
    auto no_password_cb = [](char*, int, int, void*) -> int { return 0; };
    OpenSslPtr<EVP_PKEY, EVP_PKEY_free> key(
        key_bio ? PEM_read_bio_PrivateKey(key_bio.get(), nullptr, no_password_cb, nullptr) : nullptr, EVP_PKEY_free);
    if (!key)
    {
        ERR_clear_error();
        throw std::invalid_argument("HTTPS 私钥文件不是有效的未加密 PEM 私钥。");
    }

    if (X509_check_private_key(cert.get(), key.get()) != 1)
    {
        ERR_clear_error();
        throw std::invalid_argument("HTTPS 证书与私钥不匹配，请检查文件路径。");
    }

    if (!trusted_root_certificate_path.empty())
    {
        if (!std::filesystem::is_regular_file(trusted_root_certificate_path, ec))
        {
            throw std::invalid_argument("信任根证书文件不存在或不可访问：" + trusted_root_certificate_path);
        }
        const auto ca_pem = ReadFileBytes(trusted_root_certificate_path);
        if (!ca_pem.has_value() || ca_pem->empty())
        {
            throw std::invalid_argument("无法读取信任根证书文件：" + trusted_root_certificate_path);
        }
        OpenSslPtr<BIO, BIO_free_all> ca_bio(
            BIO_new_mem_buf(ca_pem->data(), static_cast<int>(ca_pem->size())), BIO_free_all);
        OpenSslPtr<X509, X509_free> ca_cert(
            ca_bio ? PEM_read_bio_X509(ca_bio.get(), nullptr, nullptr, nullptr) : nullptr, X509_free);
        if (!ca_cert)
        {
            ERR_clear_error();
            throw std::invalid_argument("信任根证书文件不是有效的 PEM X.509 证书。");
        }
    }
}

nlohmann::json ReadTailLogLines(const std::filesystem::path& log_path, std::size_t max_lines)
{
    constexpr std::uint64_t kMaxTailReadBytes = 512ULL * 1024ULL;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(log_path, ec))
    {
        return {
            {"ok", true},
            {"exists", false},
            {"path", log_path.string()},
            {"size", 0},
            {"lineCount", 0},
            {"truncated", false},
            {"content", ""},
        };
    }

    const auto file_size = std::filesystem::file_size(log_path, ec);
    if (ec)
    {
        return {{"ok", false}, {"message", "无法获取日志文件大小。"}};
    }

    std::ifstream input(log_path, std::ios::binary);
    if (!input)
    {
        return {{"ok", false}, {"message", "无法打开日志文件。"}};
    }

    bool truncated = false;
    std::uint64_t start_offset = 0;
    if (file_size > kMaxTailReadBytes)
    {
        start_offset = file_size - kMaxTailReadBytes;
        truncated = true;
        input.seekg(static_cast<std::streamoff>(start_offset), std::ios::beg);
    }

    std::string raw((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (truncated)
    {
        const auto first_nl = raw.find('\n');
        if (first_nl != std::string::npos)
        {
            raw.erase(0, first_nl + 1);
        }
    }

    std::vector<std::string_view> lines;
    std::size_t pos = 0;
    while (pos < raw.size())
    {
        const auto nl = raw.find('\n', pos);
        if (nl == std::string::npos)
        {
            lines.emplace_back(raw.data() + pos, raw.size() - pos);
            break;
        }
        std::size_t len = nl - pos;
        if (len > 0 && raw[pos + len - 1] == '\r')
        {
            --len;
        }
        lines.emplace_back(raw.data() + pos, len);
        pos = nl + 1;
    }

    if (lines.size() > max_lines)
    {
        truncated = true;
        lines.erase(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(lines.size() - max_lines));
    }

    std::string content;
    content.reserve(raw.size());
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (i > 0) content.push_back('\n');
        content.append(lines[i].data(), lines[i].size());
    }

    return {
        {"ok", true},
        {"exists", true},
        {"path", log_path.string()},
        {"size", file_size},
        {"lineCount", lines.size()},
        {"truncated", truncated},
        {"content", std::move(content)},
    };
}

} // namespace

HttpServer::HttpServer(ConfigStore& config_store, AppConfig config)
    : data_path_(config.data_path),
      port_(static_cast<std::uint16_t>(config.port)),
      http_enabled_(config.http_enabled),
      http_port_(static_cast<std::uint16_t>(config.http_port)),
      certificate_path_(std::move(config.certificate_path)),
      private_key_path_(std::move(config.private_key_path)),
      trusted_root_certificate_path_(std::move(config.trusted_root_certificate_path)),
      started_at_(std::chrono::steady_clock::now()),
      started_at_iso_(FormatIsoUtcNow()),
      config_store_(config_store),
      docs_service_(config_store),
      authenticator_service_(config_store),
      transfer_manager_(config_store),
      terminal_plugin_service_(std::filesystem::path(data_path_) / "plugins"),
      serial_service_(&terminal_plugin_service_),
      browser_serial_share_service_(&terminal_plugin_service_),
      sftp_service_(config_store),
      ssh_monitor_service_(
          [this](const std::string& host_id, const std::string& command, int timeout_seconds) {
              return sftp_service_.ExecCommand(host_id, command, timeout_seconds);
          },
          std::filesystem::path(data_path_) / "ssh-monitor.db",
          true),
      http_debug_service_(std::filesystem::path(data_path_) / "net-debug.db"),
      backup_service_(
          config_store,
          http_debug_service_,
          std::filesystem::path(data_path_),
          {[this]() { terminal_plugin_service_.Reload(); }},
          std::string(GetBuildInfo().version),
          std::string(GetBuildInfo().platform)),
      clipboard_service_(std::filesystem::path(data_path_) / "clipboard", true),
      webhook_service_(std::filesystem::path(data_path_) / "webhook-mock.db"),
      watchdog_service_(std::filesystem::path(data_path_) / "watchdog.db", true),
      ir_service_(std::filesystem::path(data_path_) / "ir-remote.db")
{
    try
    {
        const auto saved_hosts = config_store_.LoadSshHosts();
        if (saved_hosts.is_array())
        {
            std::unordered_set<std::string> valid_host_ids;
            for (const auto& item : saved_hosts)
            {
                if (item.is_object())
                {
                    const auto id = item.value("id", "");
                    if (!id.empty()) valid_host_ids.insert(id);
                }
            }
            ssh_monitor_service_.PruneDeletedHosts(valid_host_ids);
        }
    }
    catch (...)
    {
    }
    RegisterRoutes();
}

nlohmann::json HttpServer::BuildRuntimeStatusJson(const AppConfig& saved_config) const
{
    const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::steady_clock::now() - started_at_)
                            .count();

    auto pending_fields = nlohmann::json::array();
    if (saved_config.port != static_cast<int>(port_)) pending_fields.push_back("port");
    if (saved_config.http_enabled != http_enabled_) pending_fields.push_back("httpEnabled");
    if (saved_config.http_port != static_cast<int>(http_port_)) pending_fields.push_back("httpPort");
    if (NormalizePathForCompare(saved_config.data_path) != NormalizePathForCompare(data_path_))
    {
        pending_fields.push_back("dataPath");
    }
    if (NormalizePathForCompare(saved_config.certificate_path) != NormalizePathForCompare(certificate_path_))
    {
        pending_fields.push_back("certificatePath");
    }
    if (NormalizePathForCompare(saved_config.private_key_path) != NormalizePathForCompare(private_key_path_))
    {
        pending_fields.push_back("privateKeyPath");
    }
    if (NormalizePathForCompare(saved_config.trusted_root_certificate_path) !=
        NormalizePathForCompare(trusted_root_certificate_path_))
    {
        pending_fields.push_back("trustedRootCertificatePath");
    }

    nlohmann::json disk = nullptr;
    std::error_code ec;
    const auto space = std::filesystem::space(data_path_, ec);
    if (!ec && space.capacity > 0)
    {
        disk = {
            {"availableBytes", space.available},
            {"totalBytes", space.capacity},
        };
    }

    std::uint64_t log_size = 0;
    const auto active_log_path = std::filesystem::path(data_path_) / "logs" / "space-station.log";
    if (std::filesystem::is_regular_file(active_log_path, ec))
    {
        log_size = std::filesystem::file_size(active_log_path, ec);
    }

    return {
        {"startedAt", started_at_iso_},
        {"uptimeSeconds", uptime < 0 ? 0 : uptime},
        {"activePort", port_},
        {"activeHttpEnabled", http_enabled_},
        {"activeHttpPort", http_port_},
        {"activeMutualTls", !trusted_root_certificate_path_.empty()},
        {"activeDataPath", data_path_},
        {"activeLogSize", log_size},
        {"tlsHotReloadSeconds", static_cast<int>(kTlsCertificateReloadIntervalSeconds)},
        {"pendingRestart", !pending_fields.empty()},
        {"pendingRestartFields", std::move(pending_fields)},
        {"certificate", BuildCertificateSummaryFromFile(certificate_path_)},
        {"disk", std::move(disk)},
    };
}

HttpServer::~HttpServer()
{
    Stop();
}

void HttpServer::Start()
{
    if (started_.exchange(true))
    {
        return;
    }

    drogon::app().setThreadNum(std::max(2u, std::thread::hardware_concurrency()));
    drogon::app().setClientMaxBodySize(kMaximumHttpRequestBodySize);
    drogon::app().setIdleConnectionTimeout(300);
    drogon::app().enableGzip(true);
    drogon::app().enableBrotli(true);
    drogon::app().disableSigtermHandling();
    EnsureTlsCertificate(certificate_path_, private_key_path_);
    const auto loaded_tls_snapshot = std::make_shared<std::optional<TlsCertificateSnapshot>>(
        LoadTlsCertificateSnapshot(certificate_path_, private_key_path_, trusted_root_certificate_path_));
    terminal_plugin_service_.Start();
    if (http_enabled_)
    {
        AddAllAddressListeners([this](const std::string& ip) {
            drogon::app().addListener(ip, http_port_, false);
        });
    }
    drogon::app().setSSLFiles(certificate_path_, private_key_path_);
    const auto mutual_tls_config = BuildMutualTlsConfig(trusted_root_certificate_path_);
    if (!mutual_tls_config.empty())
    {
        logI("HTTPS mutual TLS enabled");
        drogon::app().setSSLConfigCommands(mutual_tls_config);
    }
    AddAllAddressListeners([this](const std::string& ip) {
        drogon::app().addListener(ip, port_, true);
    });
    const auto cert_path = certificate_path_;
    const auto key_path = private_key_path_;
    const auto ca_path = trusted_root_certificate_path_;
    drogon::app().registerBeginningAdvice([this, cert_path, key_path, ca_path, loaded_tls_snapshot] {
        drogon::app().getLoop()->runEvery(
            kTlsCertificateReloadIntervalSeconds,
            [cert_path, key_path, ca_path, loaded_tls_snapshot] {
                const auto current = LoadTlsCertificateSnapshot(cert_path, key_path, ca_path);
                if (!current.has_value())
                {
                    logW("TLS 证书定时检查跳过：证书或私钥文件不可读");
                    return;
                }
                if (loaded_tls_snapshot->has_value() && *current == **loaded_tls_snapshot)
                {
                    return;
                }
                if (!ValidateTlsCertificateSnapshot(*current))
                {
                    logW("TLS 证书定时重载跳过：新证书与私钥校验未通过，将在下个周期重试");
                    return;
                }
                try
                {
                    drogon::app().reloadSSLFiles();
                    *loaded_tls_snapshot = *current;
                    logI("TLS 证书已热重载");
                }
                catch (const std::exception& error)
                {
                    const auto message = std::string("TLS 证书热重载失败：") + error.what();
                    logE(message.c_str());
                }
            });
        drogon::app().getLoop()->runEvery(15.0, [this]() {
            if (ir_device_websocket_controller_)
            {
                ir_device_websocket_controller_->EvictStaleDevices();
            }
        });
        drogon::app().getLoop()->runEvery(10.0, [this]() {
            try
            {
                const auto due = ir_service_.CollectDueSchedulesAndAdvance();
                for (const auto& sch : due)
                {
                    const auto name = sch.value("name", std::string{"定时任务"});
                    const auto target_type = sch.value("targetType", std::string{});
                    const auto target = sch.contains("target") ? sch["target"] : nlohmann::json::object();
                    ir_service_.RecordLog("scheduler", "sys", "触发云端定时: " + name, sch);
                    if (target_type == "scene")
                    {
                        const auto scene_id = target.value("sceneId", std::string{});
                        if (!scene_id.empty()) ExecuteIrScene(scene_id);
                    }
                    else
                    {
                        ExecuteIrAction(target);
                    }
                }
            }
            catch (...)
            {
            }
        });
    });
    server_thread_ = std::thread([] { drogon::app().run(); });
}

void HttpServer::Stop()
{
    if (!started_.exchange(false))
    {
        return;
    }

    drogon::app().quit();
    if (server_thread_.joinable())
    {
        server_thread_.join();
    }
    ssh_websocket_controller_->StopAll();
    if (telnet_websocket_controller_) telnet_websocket_controller_->StopAll();
    if (network_scan_websocket_controller_) network_scan_websocket_controller_->StopAll();
    if (net_debug_websocket_controller_) net_debug_websocket_controller_->StopAll();
    if (clipboard_websocket_controller_) clipboard_websocket_controller_->StopAll();
    if (webhook_websocket_controller_) webhook_websocket_controller_->StopAll();
    if (watchdog_websocket_controller_) watchdog_websocket_controller_->StopAll();
    if (ir_device_websocket_controller_) ir_device_websocket_controller_->StopAll();
    if (ir_client_websocket_controller_) ir_client_websocket_controller_->StopAll();
    clipboard_service_.Stop();
    watchdog_service_.Stop();
    serial_service_.StopAll();
    browser_serial_share_service_.StopAll();
    terminal_plugin_service_.Stop();
}

std::string HttpServer::UiUrl() const
{
    return "https://127.0.0.1:" + std::to_string(port_) + "/web/";
}

void HttpServer::RegisterRoutes()
{
    serial_websocket_controller_ = std::make_shared<serial::SerialWebSocketController>(serial_service_);
    drogon::app().registerController(serial_websocket_controller_);
    browser_serial_share_websocket_controller_ =
        std::make_shared<serial::BrowserSerialShareWebSocketController>(browser_serial_share_service_);
    drogon::app().registerController(browser_serial_share_websocket_controller_);
    ssh_websocket_controller_ =
        std::make_shared<ssh::SshWebSocketController>(config_store_, terminal_plugin_service_);
    drogon::app().registerController(ssh_websocket_controller_);
    telnet_websocket_controller_ = std::make_shared<telnet::TelnetWebSocketController>(config_store_);
    drogon::app().registerController(telnet_websocket_controller_);
    network_scan_websocket_controller_ = std::make_shared<network::NetworkScanWebSocketController>();
    drogon::app().registerController(network_scan_websocket_controller_);
    net_debug_websocket_controller_ = std::make_shared<netdebug::NetDebugWebSocketController>(http_debug_service_);
    drogon::app().registerController(net_debug_websocket_controller_);
    clipboard_websocket_controller_ = std::make_shared<clipboard::ClipboardWebSocketController>();
    drogon::app().registerController(clipboard_websocket_controller_);
    clipboard_service_.SetEventCallback([this](const nlohmann::json& event) {
        if (clipboard_websocket_controller_)
        {
            clipboard_websocket_controller_->BroadcastEvent(event);
        }
    });

    auto encode_rfc5987_filename = [](const std::string& filename) {
        constexpr char hex[] = "0123456789ABCDEF";
        std::string encoded;
        encoded.reserve(filename.size() * 3);
        for (unsigned char ch : filename)
        {
            if (std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_')
            {
                encoded.push_back(static_cast<char>(ch));
            }
            else
            {
                encoded.push_back('%');
                encoded.push_back(hex[ch >> 4]);
                encoded.push_back(hex[ch & 0x0F]);
            }
        }
        return encoded;
    };

    drogon::app().registerHandler(
        "/api/tools/clipboard/items",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                auto res = clipboard_service_.ListItems(req->getParameter("kind"), req->getParameter("q"));
                res["onlineCount"] = clipboard_websocket_controller_ ? clipboard_websocket_controller_->OnlineCount() : 0;
                callback(JsonResponse(res));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/clipboard/items",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                auto ct = req->getHeader("content-type");
                std::transform(ct.begin(), ct.end(), ct.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ct.find("multipart/form-data") != std::string::npos)
                {
                    drogon::MultiPartParser parser;
                    if (parser.parse(req) != 0)
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "无效的文件上传表单数据。"}},
                                              drogon::k400BadRequest));
                        return;
                    }
                    const auto& files = parser.getFiles();
                    if (files.empty())
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "请选择要上传的图片或文件。"}},
                                              drogon::k400BadRequest));
                        return;
                    }
                    const auto device_label = parser.getParameter<std::string>("deviceLabel");
                    int ttl_seconds = 86400;
                    const auto ttl_param = parser.getParameter<std::string>("ttlSeconds");
                    if (!ttl_param.empty())
                    {
                        try
                        {
                            ttl_seconds = std::stoi(ttl_param);
                        }
                        catch (...)
                        {
                            ttl_seconds = 86400;
                        }
                    }
                    const bool burn = parser.getParameter<std::string>("burnAfterRead") == "1" ||
                                      parser.getParameter<std::string>("burnAfterRead") == "true";
                    const bool pinned = parser.getParameter<std::string>("pinned") == "1" ||
                                        parser.getParameter<std::string>("pinned") == "true";

                    nlohmann::json created_items = nlohmann::json::array();
                    for (const auto& file : files)
                    {
                        std::string bytes(file.fileData(), file.fileLength());
                        std::string mime = parser.getParameter<std::string>("mimeType");
                        const auto res = clipboard_service_.CreateFileItem(
                            file.getFileName(), mime, bytes, device_label, ttl_seconds, burn, pinned);
                        created_items.push_back(res["item"]);
                    }
                    callback(JsonResponse({
                        {"ok", true},
                        {"item", created_items.empty() ? nlohmann::json(nullptr) : created_items.back()},
                        {"items", std::move(created_items)},
                    }));
                    return;
                }

                nlohmann::json body;
                if (!ParseJsonBody(req, body, callback)) return;
                callback(JsonResponse(clipboard_service_.CreateTextItem(body)));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/clipboard/items",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const auto kp = req->getParameter("keepPinned");
                const bool keep_pinned = !(kp == "0" || kp == "false");
                const int removed = clipboard_service_.ClearItems(keep_pinned);
                callback(JsonResponse({{"ok", true}, {"removed", removed}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/clipboard/items/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto updated = clipboard_service_.UpdateItem(id, body);
                if (!updated.has_value())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "条目不存在或已过期。"}}, drogon::k404NotFound));
                    return;
                }
                callback(JsonResponse({{"ok", true}, {"item", *updated}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Patch, drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/clipboard/items/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const bool deleted = clipboard_service_.DeleteItem(id);
                callback(JsonResponse({{"ok", deleted}, {"deleted", deleted}},
                                      deleted ? drogon::k200OK : drogon::k404NotFound));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/clipboard/items/{1}/consume",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const auto result = clipboard_service_.ConsumeTextItem(id);
                if (!result.has_value())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "条目不存在、已过期或已被销毁。"}},
                                          drogon::k404NotFound));
                    return;
                }
                callback(JsonResponse(*result));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/clipboard/items/{1}/blob",
        [this, encode_rfc5987_filename](const drogon::HttpRequestPtr& req,
                                        std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                                        const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const bool consume = req->getParameter("consume") == "1";
                const bool download = req->getParameter("download") == "1";
                const auto blob = clipboard_service_.ReadItemBlob(id, consume);
                if (!blob.has_value())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "文件不存在、已过期或需要阅后即焚确认。"}},
                                          drogon::k404NotFound));
                    return;
                }
                auto response = drogon::HttpResponse::newHttpResponse();
                response->setStatusCode(drogon::k200OK);
                response->setContentTypeString(blob->mime_type.empty() ? "application/octet-stream" : blob->mime_type);
                const std::string disposition_type = download ? "attachment" : "inline";
                response->addHeader("Content-Disposition",
                                    disposition_type + "; filename*=UTF-8''" + encode_rfc5987_filename(blob->filename));
                response->addHeader("Cache-Control", "no-store");
                response->addHeader("X-Content-Type-Options", "nosniff");
                response->setBody(blob->data);
                callback(response);
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});
    drogon::app().registerHandler(
        "/api/tools/ssh/session/terminate",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto token = body.contains("resumeToken") && body["resumeToken"].is_string()
                                   ? body["resumeToken"].get<std::string>()
                                   : std::string{};
            const auto terminated = ssh_websocket_controller_->TerminateSession(token);
            callback(JsonResponse({{"ok", true}, {"terminated", terminated}}));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/",
        [](const drogon::HttpRequestPtr&, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            callback(drogon::HttpResponse::newRedirectionResponse("/web/"));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/health",
        [](const drogon::HttpRequestPtr&, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            const auto& info = GetBuildInfo();
            callback(JsonResponse({
                {"ok", true},
                {"service", "space-station"},
                {"version", info.version},
                {"gitCommit", info.git_commit},
                {"gitCommitDate", info.git_commit_date},
                {"buildTime", info.build_time},
                {"platform", info.platform},
            }));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/serial/ports",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(serial_service_.ListPorts()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/serial/browser-shares",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            auto response = JsonResponse(browser_serial_share_service_.ListShares());
            response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
            response->addHeader("Pragma", "no-cache");
            callback(response);
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/serial/tcp-targets",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                auto response = JsonResponse({{"targets", config_store_.LoadTcpSerialTargets()}});
                response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
                callback(response);
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/serial/tcp-targets",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto targets = body.value("targets", nlohmann::json::array());
            if (!targets.is_array())
            {
                callback(JsonResponse({{"code", "invalid_targets"}, {"message", "TCP 串口配置必须是数组。"}},
                                      drogon::k400BadRequest));
                return;
            }
            try
            {
                const auto saved = config_store_.SaveTcpSerialTargets(targets);
                callback(JsonResponse({{"ok", true}, {"targets", saved}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/terminal/plugins",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            callback(JsonResponse(terminal_plugin_service_.ListPlugins()));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/terminal/plugins/reload",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                terminal_plugin_service_.Reload();
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/terminal/plugins/effective",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto transport = req->getParameter("transport");
            const auto target = req->getParameter("target");
            if (transport.empty() || target.empty())
            {
                callback(JsonResponse({{"ok", false}, {"message", "transport 和 target 不能为空。"}},
                                      drogon::k400BadRequest));
                return;
            }
            auto response = JsonResponse(terminal_plugin_service_.ListEffectivePlugins(transport, target));
            response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
            callback(response);
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/terminal/plugins/{1}",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& plugin_id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(terminal_plugin_service_.GetPlugin(plugin_id)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/terminal/plugins/{1}",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& plugin_id) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                terminal_plugin_service_.SavePlugin(plugin_id, body.value("manifest", nlohmann::json::object()),
                                                     body.value("source", ""));
                callback(JsonResponse({{"ok", true}, {"plugin", terminal_plugin_service_.GetPlugin(plugin_id)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/terminal/plugins/{1}",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& plugin_id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                terminal_plugin_service_.DeletePlugin(plugin_id);
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/authenticator/entries",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(authenticator_service_.ListCodes()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/authenticator/entries",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"entry", authenticator_service_.SaveEntry(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/authenticator/entries",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                authenticator_service_.DeleteEntry(req->getParameter("id"));
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/config",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const auto saved_config = config_store_.Load();
                auto response = config_store_.ToJson(saved_config);
                const auto& info = GetBuildInfo();
                response["buildInfo"] = {
                    {"version", info.version},
                    {"gitCommit", info.git_commit},
                    {"gitCommitDate", info.git_commit_date},
                    {"buildTime", info.build_time},
                    {"platform", info.platform},
                };
                response["runtime"] = BuildRuntimeStatusJson(saved_config);
                callback(JsonResponse(std::move(response)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/config",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto body = nlohmann::json::parse(req->body(), nullptr, false);
            if (body.is_discarded() || !body.is_object())
            {
                callback(JsonResponse({{"code", "invalid_json"}, {"message", "请求体必须是有效的 JSON 对象。"}},
                                      drogon::k400BadRequest));
                return;
            }

            try
            {
                const auto previous = config_store_.Load();

                auto resolve_candidate = [&](const char* key,
                                             const std::string& current_value,
                                             const std::string& default_value,
                                             bool allow_empty) -> std::string {
                    const auto it = body.find(key);
                    if (it == body.end())
                    {
                        return current_value;
                    }
                    if (!it->is_string())
                    {
                        return allow_empty ? std::string{} : default_value;
                    }
                    const auto trimmed = TrimCopy(it->get<std::string>());
                    if (trimmed.empty())
                    {
                        return allow_empty ? std::string{} : default_value;
                    }
                    return ConfigStore::ResolvePath(trimmed);
                };

                const auto candidate_cert = resolve_candidate(
                    "certificatePath", previous.certificate_path, ConfigStore::DefaultCertificatePath().string(), false);
                const auto candidate_key = resolve_candidate(
                    "privateKeyPath", previous.private_key_path, ConfigStore::DefaultPrivateKeyPath().string(), false);
                const auto candidate_ca =
                    resolve_candidate("trustedRootCertificatePath", previous.trusted_root_certificate_path, "", true);

                ValidateTlsPathsOrThrow(candidate_cert, candidate_key, candidate_ca);

                config_store_.SavePartial(body);
                const auto config = config_store_.Load();
                Logger::Instance().SetLevel(ParseLogLevel(config.log_level));
                logI("Configuration updated");

                auto immediate_applied = nlohmann::json::array();
                if (config.log_level != previous.log_level)
                {
                    immediate_applied.push_back("logLevel");
                }

                auto runtime = BuildRuntimeStatusJson(config);
                const bool restart_required = runtime.value("pendingRestart", false);

                auto response = config_store_.ToJson(config);
                const auto& info = GetBuildInfo();
                response["buildInfo"] = {
                    {"version", info.version},
                    {"gitCommit", info.git_commit},
                    {"gitCommitDate", info.git_commit_date},
                    {"buildTime", info.build_time},
                    {"platform", info.platform},
                };
                response["runtime"] = std::move(runtime);
                response["restartRequired"] = restart_required;
                response["immediateApplied"] = std::move(immediate_applied);
                callback(JsonResponse(std::move(response)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/config/validate-tls",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto cert_raw = TrimCopy(body.value("certificatePath", std::string{}));
                const auto key_raw = TrimCopy(body.value("privateKeyPath", std::string{}));
                const auto ca_raw = TrimCopy(body.value("trustedRootCertificatePath", std::string{}));
                const auto cert_path =
                    cert_raw.empty() ? ConfigStore::DefaultCertificatePath().string() : ConfigStore::ResolvePath(cert_raw);
                const auto key_path =
                    key_raw.empty() ? ConfigStore::DefaultPrivateKeyPath().string() : ConfigStore::ResolvePath(key_raw);
                const auto ca_path = ca_raw.empty() ? std::string{} : ConfigStore::ResolvePath(ca_raw);

                ValidateTlsPathsOrThrow(cert_path, key_path, ca_path);
                callback(JsonResponse({
                    {"ok", true},
                    {"valid", true},
                    {"message", ca_path.empty() ? "证书与私钥文件有效且匹配。" : "证书、私钥与信任根证书均有效且匹配。"},
                    {"certificate", BuildCertificateSummaryFromFile(cert_path)},
                }));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", true}, {"valid", false}, {"message", error.what()}}));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/config/logs",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const auto log_path = std::filesystem::path(data_path_) / "logs" / "space-station.log";
                if (req->getParameter("download") == "1")
                {
                    std::error_code ec;
                    if (!std::filesystem::is_regular_file(log_path, ec))
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "日志文件尚未生成。"}}, drogon::k404NotFound));
                        return;
                    }
                    auto response = drogon::HttpResponse::newFileResponse(
                        log_path.string(), "space-station.log", drogon::CT_TEXT_PLAIN);
                    response->addHeader("Cache-Control", "no-store");
                    callback(response);
                    return;
                }

                std::size_t lines = 200;
                const auto lines_param = req->getParameter("lines");
                if (!lines_param.empty())
                {
                    std::size_t parsed = 200;
                    const auto [ptr, ec] =
                        std::from_chars(lines_param.data(), lines_param.data() + lines_param.size(), parsed);
                    if (ec == std::errc() && ptr == lines_param.data() + lines_param.size())
                    {
                        lines = std::clamp<std::size_t>(parsed, 20, 2000);
                    }
                }
                const auto result = ReadTailLogLines(log_path, lines);
                callback(JsonResponse(result, result.value("ok", false) ? drogon::k200OK : drogon::k500InternalServerError));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/ai/profiles",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse({{"profiles", config_store_.LoadAiProfiles()}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/ai/profiles",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto saved = config_store_.SaveAiProfile(body);
                callback(JsonResponse({{"ok", true}, {"profile", saved}, {"profiles", config_store_.LoadAiProfiles()}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put, drogon::Post});

    drogon::app().registerHandler(
        "/api/ai/profiles",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto id = req->getParameter("id");
            if (id.empty())
            {
                callback(JsonResponse({{"ok", false}, {"message", "缺少 AI 配置 ID。"}}, drogon::k400BadRequest));
                return;
            }
            try
            {
                config_store_.DeleteAiProfile(id);
                callback(JsonResponse({{"ok", true}, {"profiles", config_store_.LoadAiProfiles()}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/backup/summary",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(backup_service_.GetSummary()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/backup/export",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto passphrase = body.value("passphrase", std::string{});
                std::vector<std::string> modules;
                if (body.contains("modules") && body["modules"].is_array())
                {
                    for (const auto& item : body["modules"])
                    {
                        if (item.is_string()) modules.push_back(item.get<std::string>());
                    }
                }
                const auto archive = backup_service_.CreateEncryptedBackup(passphrase, modules);
                const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
                std::tm local_tm{};
#ifdef _WIN32
                localtime_s(&local_tm, &now);
#else
                localtime_r(&now, &local_tm);
#endif
                char fname[64]{};
                std::snprintf(fname, sizeof(fname), "space-station-backup-%04d%02d%02d-%02d%02d%02d.ssbak",
                              local_tm.tm_year + 1900, local_tm.tm_mon + 1, local_tm.tm_mday,
                              local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec);
                auto response = drogon::HttpResponse::newHttpResponse();
                response->setStatusCode(drogon::k200OK);
                response->setContentTypeCode(drogon::CT_APPLICATION_OCTET_STREAM);
                response->addHeader("Content-Disposition", std::string("attachment; filename=\"") + fname + "\"");
                response->addHeader("Cache-Control", "no-store");
                response->setBody(archive);
                callback(response);
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/backup/inspect",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                std::string archive_bytes;
                std::string passphrase;
                auto ct = req->getHeader("content-type");
                std::transform(ct.begin(), ct.end(), ct.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ct.find("multipart/form-data") != std::string::npos)
                {
                    drogon::MultiPartParser parser;
                    if (parser.parse(req) != 0)
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "无效的上传表单数据。"}}, drogon::k400BadRequest));
                        return;
                    }
                    passphrase = parser.getParameter<std::string>("passphrase");
                    const auto& files = parser.getFiles();
                    if (files.empty())
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "请选择 .ssbak 备份文件。"}}, drogon::k400BadRequest));
                        return;
                    }
                    archive_bytes.assign(files[0].fileData(), files[0].fileLength());
                }
                else
                {
                    nlohmann::json body;
                    if (!ParseJsonBody(req, body, callback)) return;
                    passphrase = body.value("passphrase", std::string{});
                    const auto snapshot_name = body.value("snapshotFilename", std::string{});
                    const auto snap = backup_service_.ReadLocalSnapshot(snapshot_name);
                    if (!snap.has_value())
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "未找到指定的本机备份快照。"}}, drogon::k404NotFound));
                        return;
                    }
                    archive_bytes = std::move(snap->second);
                }
                callback(JsonResponse(backup_service_.InspectEncryptedBackup(archive_bytes, passphrase)));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/backup/restore",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                std::string archive_bytes;
                std::string passphrase;
                std::vector<std::string> modules;
                std::string mode = "replace";

                auto ct = req->getHeader("content-type");
                std::transform(ct.begin(), ct.end(), ct.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ct.find("multipart/form-data") != std::string::npos)
                {
                    drogon::MultiPartParser parser;
                    if (parser.parse(req) != 0)
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "无效的上传表单数据。"}}, drogon::k400BadRequest));
                        return;
                    }
                    passphrase = parser.getParameter<std::string>("passphrase");
                    const auto mode_param = parser.getParameter<std::string>("mode");
                    if (!mode_param.empty()) mode = mode_param;
                    const auto modules_text = parser.getParameter<std::string>("modules");
                    if (!modules_text.empty())
                    {
                        const auto parsed = nlohmann::json::parse(modules_text, nullptr, false);
                        if (parsed.is_array())
                        {
                            for (const auto& m : parsed)
                            {
                                if (m.is_string()) modules.push_back(m.get<std::string>());
                            }
                        }
                    }
                    const auto& files = parser.getFiles();
                    if (files.empty())
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "请选择 .ssbak 备份文件。"}}, drogon::k400BadRequest));
                        return;
                    }
                    archive_bytes.assign(files[0].fileData(), files[0].fileLength());
                }
                else
                {
                    nlohmann::json body;
                    if (!ParseJsonBody(req, body, callback)) return;
                    passphrase = body.value("passphrase", std::string{});
                    mode = body.value("mode", std::string("replace"));
                    if (body.contains("modules") && body["modules"].is_array())
                    {
                        for (const auto& m : body["modules"])
                        {
                            if (m.is_string()) modules.push_back(m.get<std::string>());
                        }
                    }
                    const auto snapshot_name = body.value("snapshotFilename", std::string{});
                    const auto snap = backup_service_.ReadLocalSnapshot(snapshot_name);
                    if (!snap.has_value())
                    {
                        callback(JsonResponse({{"ok", false}, {"message", "未找到指定的本机备份快照。"}}, drogon::k404NotFound));
                        return;
                    }
                    archive_bytes = std::move(snap->second);
                }

                const auto result = backup_service_.RestoreEncryptedBackup(archive_bytes, passphrase, modules, mode);
                callback(JsonResponse(result));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/backup/snapshots",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto passphrase = body.value("passphrase", std::string{});
                const auto label = body.value("label", std::string{});
                std::vector<std::string> modules;
                if (body.contains("modules") && body["modules"].is_array())
                {
                    for (const auto& item : body["modules"])
                    {
                        if (item.is_string()) modules.push_back(item.get<std::string>());
                    }
                }
                auto res = backup_service_.SaveLocalSnapshot(passphrase, modules, label);
                res["snapshots"] = backup_service_.ListLocalSnapshots()["snapshots"];
                callback(JsonResponse(res));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/backup/snapshots/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& filename) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto snap = backup_service_.ReadLocalSnapshot(filename);
            if (!snap.has_value())
            {
                callback(JsonResponse({{"ok", false}, {"message", "快照文件不存在。"}}, drogon::k404NotFound));
                return;
            }
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k200OK);
            response->setContentTypeCode(drogon::CT_APPLICATION_OCTET_STREAM);
            response->addHeader("Content-Disposition", "attachment; filename=\"" + snap->first + "\"");
            response->addHeader("Cache-Control", "no-store");
            response->setBody(snap->second);
            callback(response);
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/backup/snapshots/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& filename) {
            if (!RequireSecureRequest(req, callback)) return;
            if (!backup_service_.DeleteLocalSnapshot(filename))
            {
                callback(JsonResponse({{"ok", false}, {"message", "快照文件不存在或无法删除。"}}, drogon::k404NotFound));
                return;
            }
            callback(JsonResponse({{"ok", true}, {"snapshots", backup_service_.ListLocalSnapshots()["snapshots"]}}));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/ai/profiles/test",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;

            ai::AiProfileConfig profile;
            try
            {
                const auto profile_id = body.value("id", body.value("profileId", ""));
                const bool clear_api_key = body.value("clearApiKey", false);
                if (!profile_id.empty())
                {
                    if (const auto stored = config_store_.LoadAiProfileSecret(profile_id))
                    {
                        auto merged = *stored;
                        for (const auto& [k, v] : body.items())
                        {
                            if (k == "apiKey")
                            {
                                if (v.is_string() && !v.get<std::string>().empty())
                                {
                                    merged["apiKey"] = v;
                                }
                            }
                            else if (k != "clearApiKey")
                            {
                                merged[k] = v;
                            }
                        }
                        if (clear_api_key) merged["apiKey"] = "";
                        profile = ai::AiService::ProfileFromJson(merged);
                    }
                    else
                    {
                        profile = ai::AiService::ProfileFromJson(body);
                    }
                }
                else
                {
                    profile = ai::AiService::ProfileFromJson(body);
                }
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                return;
            }

            auto cb = std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            const bool launched = ai_service_.RunAsync([this, profile = std::move(profile), cb]() {
                try
                {
                    const auto result = ai_service_.TestProfile(profile);
                    (*cb)(JsonResponse(result));
                }
                catch (const std::exception& error)
                {
                    (*cb)(JsonResponse({{"ok", false}, {"message", error.what()}, {"models", nlohmann::json::array()}}));
                }
            });
            if (!launched)
            {
                (*cb)(JsonResponse({{"ok", false}, {"message", "AI 服务当前繁忙，请稍后再试。"}},
                                   drogon::k503ServiceUnavailable));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/ai/chat/stream",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;

            const auto profile_id = body.value("profileId", "");
            std::optional<nlohmann::json> stored;
            try
            {
                stored = config_store_.LoadAiProfileSecret(profile_id);
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
                return;
            }
            if (!stored)
            {
                callback(JsonResponse(
                    {{"ok", false}, {"code", "ai_profile_missing"}, {"message", "尚未配置可用的 AI 模型，请先前往运行配置添加。"}},
                    drogon::k400BadRequest));
                return;
            }

            auto profile_ptr = std::make_shared<ai::AiProfileConfig>(ai::AiService::ProfileFromJson(*stored));
            auto body_ptr = std::make_shared<nlohmann::json>(std::move(body));

            auto response = drogon::HttpResponse::newAsyncStreamResponse(
                [this, profile_ptr, body_ptr](drogon::ResponseStreamPtr stream) {
                    auto shared_stream = std::shared_ptr<drogon::ResponseStream>(std::move(stream));
                    const bool launched = ai_service_.RunAsync([this, profile_ptr, body_ptr, shared_stream]() {
                        ai::AiStreamCallbacks stream_callbacks;
                        stream_callbacks.emit = [shared_stream](const std::string& event_name,
                                                                const nlohmann::json& payload) -> bool {
                            if (!shared_stream) return false;
                            const std::string frame = "event: " + event_name + "\ndata: " + payload.dump() + "\n\n";
                            return shared_stream->send(frame);
                        };
                        ai_service_.StreamChat(*profile_ptr, *body_ptr, stream_callbacks);
                        if (shared_stream)
                        {
                            shared_stream->close();
                        }
                    });
                    if (!launched && shared_stream)
                    {
                        const std::string busy =
                            "event: error\ndata: {\"message\":\"当前并发 AI 请求过多，请稍后重试。\"}\n\n";
                        shared_stream->send(busy);
                        shared_stream->close();
                    }
                },
                true);
            response->setContentTypeString("text/event-stream; charset=utf-8");
            response->addHeader("Cache-Control", "no-cache, no-transform");
            response->addHeader("X-Accel-Buffering", "no");
            callback(response);
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/generate",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::GenerateCertificateBundle(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/sign",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::SignCertificateRequest(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/parse",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::ParseCertificate(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/parse-csr",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::ParseCsr(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/p12",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::CreatePkcs12(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/parse-p12",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::ParsePkcs12(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/verify",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::VerifyCertificateMatch(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/certificates/inspect-remote",
        [](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto result = cert::InspectRemoteCertificate(body);
            callback(JsonResponse(result, StatusForToolResult(result)));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/time-manager/state",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(config_store_.LoadTimeManagerState()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/time-manager/state",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto body = nlohmann::json::parse(req->body(), nullptr, false);
            if (body.is_discarded() || !body.is_object())
            {
                callback(JsonResponse({{"code", "invalid_json"}, {"message", "时间管理器状态不是合法 JSON。"}},
                                      drogon::k400BadRequest));
                return;
            }
            try
            {
                config_store_.SaveTimeManagerState(body);
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/habits/state",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(config_store_.LoadHabitState()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/habits/state",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            try
            {
                config_store_.SaveHabitState(body);
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/terminal/snippets",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            auto response = JsonResponse({{"snippets", config_store_.LoadCommandSnippets()}});
            response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
            callback(response);
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/terminal/snippets",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"snippet", config_store_.SaveCommandSnippet(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/terminal/snippets",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto id = req->getParameter("id");
            if (id.empty())
            {
                callback(JsonResponse({{"ok", false}, {"message", "片段 id 不能为空。"}}, drogon::k400BadRequest));
                return;
            }
            if (!config_store_.DeleteCommandSnippet(id))
            {
                callback(JsonResponse({{"ok", false}, {"message", "共享片段不存在。"}}, drogon::k404NotFound));
                return;
            }
            callback(JsonResponse({{"ok", true}}));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/transfer/state",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            callback(JsonResponse(transfer_manager_.State()));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/transfer/server/config",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            try
            {
                callback(JsonResponse(transfer_manager_.UpdateServerConfig(body)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/transfer/server/start",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(transfer_manager_.StartServer()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/transfer/server/stop",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            callback(JsonResponse(transfer_manager_.StopServer()));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/transfer/client/jobs",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            try
            {
                callback(JsonResponse(transfer_manager_.StartClientJob(body), drogon::k202Accepted));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/transfer/client/jobs",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            callback(JsonResponse(transfer_manager_.ClearFinishedJobs()));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/transfer/client/jobs/{1}/cancel",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(transfer_manager_.CancelClientJob(id)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/transfer/client/jobs/{1}",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(transfer_manager_.DeleteClientJob(id)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/transfer/client/test",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            try
            {
                callback(JsonResponse(transfer_manager_.TestClientConnection(body)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/hosts",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            auto hosts = config_store_.LoadSshHosts();
            for (auto& host : hosts)
            {
                if (host.is_object())
                {
                    host["hasCredential"] = config_store_.HostHasSshCredential(host);
                }
            }
            callback(JsonResponse({{"hosts", hosts}}));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/hosts",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            const auto hosts = body.value("hosts", nlohmann::json::array());
            if (!hosts.is_array())
            {
                callback(JsonResponse({{"code", "invalid_hosts"}, {"message", "SSH 主机必须是数组。"}},
                                      drogon::k400BadRequest));
                return;
            }
            try
            {
                const auto started = std::chrono::steady_clock::now();
                config_store_.SaveSshHosts(hosts);
                std::unordered_set<std::string> valid_host_ids;
                for (const auto& item : hosts)
                {
                    if (item.is_object())
                    {
                        const auto id = item.value("id", "");
                        if (!id.empty()) valid_host_ids.insert(id);
                    }
                }
                const int pruned_monitor_hosts = ssh_monitor_service_.PruneDeletedHosts(valid_host_ids);
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started).count();
                const auto message = "SSH hosts saved: count=" + std::to_string(hosts.size()) +
                                     " prunedMonitorHosts=" + std::to_string(pruned_monitor_hosts) +
                                     " elapsedMs=" + std::to_string(elapsed);
                logI(message.c_str());
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/ssh/credentials",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            callback(JsonResponse({{"credentials", config_store_.LoadSshCredentialProfiles()}}));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/credentials",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            try
            {
                const auto saved = config_store_.SaveSshCredentialProfile(body);
                callback(JsonResponse({{"ok", true}, {"credential", saved}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/ssh/credentials",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            const auto id = req->getParameter("id");
            if (id.empty())
            {
                callback(JsonResponse({{"code", "missing_credential_id"}, {"message", "缺少凭据 ID。"}},
                                      drogon::k400BadRequest));
                return;
            }
            config_store_.DeleteSshCredentialProfile(id);
            callback(JsonResponse({{"ok", true}}));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ssh/proxies",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            callback(JsonResponse({{"proxies", config_store_.LoadSshProxyProfiles()}}));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/proxies",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback))
            {
                return;
            }
            try
            {
                const auto saved = config_store_.SaveSshProxyProfile(body);
                callback(JsonResponse({{"ok", true}, {"proxy", saved}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/ssh/proxies",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback))
            {
                return;
            }
            const auto id = req->getParameter("id");
            if (id.empty())
            {
                callback(JsonResponse({{"code", "missing_proxy_id"}, {"message", "缺少代理 ID。"}},
                                      drogon::k400BadRequest));
                return;
            }
            config_store_.DeleteSshProxyProfile(id);
            callback(JsonResponse({{"ok", true}}));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/prewarm",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto host_id = body.value("hostId", "");
            if (!host_id.empty())
            {
                sftp_service_.Prewarm(host_id);
            }
            callback(JsonResponse({{"ok", true}}));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/monitor/sample",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto host_id = body.value("hostId", "");
            std::vector<int> pids;
            if (body.contains("pids") && body["pids"].is_array())
            {
                for (const auto& item : body["pids"])
                {
                    if (item.is_number_integer()) pids.push_back(item.get<int>());
                }
            }
            std::vector<std::string> patterns;
            if (body.contains("processPatterns") && body["processPatterns"].is_array())
            {
                for (const auto& item : body["processPatterns"])
                {
                    if (item.is_string()) patterns.push_back(item.get<std::string>());
                }
            }
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, host_id, pids = std::move(pids), patterns = std::move(patterns),
                                    response_callback]() {
                try
                {
                    (*response_callback)(JsonResponse(ssh_monitor_service_.Sample(host_id, pids, patterns)));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/monitor/processes",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto host_id = body.value("hostId", "");
            const auto query = body.value("query", "");
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, host_id, query, response_callback]() {
                try
                {
                    (*response_callback)(JsonResponse(ssh_monitor_service_.ListProcesses(host_id, query)));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/monitor/fd-detail",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto host_id = body.value("hostId", "");
            const int pid = body.contains("pid") && body["pid"].is_number_integer() ? body["pid"].get<int>() : 0;
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, host_id, pid, response_callback]() {
                try
                {
                    (*response_callback)(JsonResponse(ssh_monitor_service_.InspectProcessFds(host_id, pid)));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/monitor/config",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto host_id = req->getParameter("hostId");
            try
            {
                callback(JsonResponse(ssh_monitor_service_.GetHostConfigAndStatus(host_id)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/monitor/config",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse(ssh_monitor_service_.SaveHostConfig(body)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put, drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/monitor/history",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto host_id = body.value("hostId", "");
                const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::system_clock::now().time_since_epoch())
                                        .count();
                std::int64_t from_ms = body.value("fromMs", std::int64_t{0});
                const std::int64_t to_ms = body.value("toMs", std::int64_t{0});
                if (from_ms <= 0)
                {
                    const int range_minutes = std::clamp(body.value("rangeMinutes", 60), 1, 720 * 60);
                    from_ms = now_ms - static_cast<std::int64_t>(range_minutes) * 60LL * 1000LL;
                }
                const int max_points = body.value("maxPoints", 240);
                callback(JsonResponse(ssh_monitor_service_.QueryHistory(host_id, from_ms, to_ms, max_points)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/monitor/history",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto host_id = req->getParameter("hostId");
            try
            {
                const int deleted = ssh_monitor_service_.ClearHistory(host_id);
                callback(JsonResponse({{"ok", true}, {"deleted", deleted}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/list",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto host_id = req->getParameter("hostId");
            const auto path = req->getParameter("path");
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, host_id, path, response_callback] {
                try
                {
                    (*response_callback)(JsonResponse(sftp_service_.List(host_id, path)));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/folder",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto host_id = body.value("hostId", "");
            const auto path = body.value("path", "");
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, host_id, path, response_callback] {
                try
                {
                    sftp_service_.CreateDirectory(host_id, path);
                    (*response_callback)(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/item",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto host_id = body.value("hostId", "");
            const auto path = body.value("path", "");
            const auto directory = body.value("directory", false);
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, host_id, path, directory, response_callback] {
                try
                {
                    sftp_service_.Remove(host_id, path, directory);
                    (*response_callback)(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/rename",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto host_id = body.value("hostId", "");
            const auto from = body.value("from", "");
            const auto to = body.value("to", "");
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, host_id, from, to, response_callback] {
                try
                {
                    sftp_service_.Rename(host_id, from, to);
                    (*response_callback)(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/upload",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            drogon::MultiPartParser parser;
            if (parser.parse(req) != 0)
            {
                callback(JsonResponse({{"code", "invalid_multipart"}}, drogon::k400BadRequest));
                return;
            }
            const auto host_id = parser.getParameter<std::string>("hostId");
            const auto upload_id = parser.getParameter<std::string>("uploadId");
            const auto path = parser.getParameter<std::string>("path");
            const auto& files = parser.getFiles();
            if (upload_id.empty() || host_id.empty() || files.size() != 1)
            {
                callback(JsonResponse({{"code", "missing_host_or_file"}}, drogon::k400BadRequest));
                return;
            }
            try
            {
                const auto& file = files.front();
                const auto filename = SanitizeFileName(file.getFileName());
                const auto destination = path.empty() || path == "/" ? "/" + filename : path + "/" + filename;
                const auto offset_text = parser.getParameter<std::string>("offset");
                const auto total_size_text = parser.getParameter<std::string>("totalSize");
                const auto offset = offset_text.empty() ? 0ULL : ParseStrictUint64(offset_text, "offset");
                const auto total_size = total_size_text.empty()
                                            ? static_cast<std::uint64_t>(file.fileLength())
                                            : ParseStrictUint64(total_size_text, "totalSize");
                auto content = std::string(file.fileData(), file.fileLength());
                const auto uploaded_size = static_cast<std::uint64_t>(content.size());
                if (offset > total_size || uploaded_size > total_size - offset)
                {
                    throw std::invalid_argument("上传分块范围无效。");
                }
                const auto result = sftp_service_.StartUploadChunk(
                    upload_id, host_id, destination, offset, total_size, std::move(content));
                callback(JsonResponse(result));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/upload/status",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            callback(JsonResponse(sftp_service_.UploadState(req->getParameter("uploadId"))));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/upload/status",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto upload_id = req->getParameter("uploadId");
            const auto cancel_param = req->getParameter("cancel");
            const bool cancel = cancel_param == "1" || cancel_param == "true";
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, upload_id, cancel, response_callback] {
                try
                {
                    sftp_service_.RemoveUpload(upload_id, cancel);
                    (*response_callback)(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/download",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto host_id = req->getParameter("hostId");
            const auto path = req->getParameter("path");
            const auto download_id = req->getParameter("downloadId");
            if (download_id.empty() || host_id.empty() || path.empty())
            {
                callback(JsonResponse({{"ok", false}, {"message", "缺少 SFTP 主机或文件路径。"}},
                                      drogon::k400BadRequest));
                return;
            }
            auto response = drogon::HttpResponse::newAsyncStreamResponse(
                [this, download_id, host_id, path](drogon::ResponseStreamPtr stream) {
                    auto shared_stream = std::shared_ptr<drogon::ResponseStream>(stream.release());
                    try
                    {
                        sftp_service_.StartDownload(
                            download_id,
                            host_id,
                            path,
                            [shared_stream](std::string_view chunk) {
                                return shared_stream->send(std::string(chunk));
                            },
                            [shared_stream, path](const std::string& error) {
                                if (!error.empty())
                                {
                                    const auto log_message = "SFTP download failed for " + path + ": " + error;
                                    logE(log_message.c_str());
                                }
                                shared_stream->close();
                            });
                    }
                    catch (const std::exception& error)
                    {
                        const auto log_message = "SFTP download could not start for " + path + ": " + error.what();
                        logE(log_message.c_str());
                        shared_stream->close();
                    }
                },
                true);
            response->setContentTypeCode(drogon::CT_APPLICATION_OCTET_STREAM);
            response->addHeader("Content-Disposition",
                                "attachment; filename=\"" +
                                    SanitizeFileName(std::filesystem::path(path).filename().string()) + "\"");
            callback(response);
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/download/status",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            callback(JsonResponse(sftp_service_.DownloadState(req->getParameter("downloadId"))));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/sftp/download/status",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto download_id = req->getParameter("downloadId");
            const auto cancel_param = req->getParameter("cancel");
            const bool cancel = cancel_param == "1" || cancel_param == "true";
            auto response_callback =
                std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            sftp_service_.RunAsync([this, download_id, cancel, response_callback] {
                try
                {
                    sftp_service_.RemoveDownload(download_id, cancel);
                    (*response_callback)(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    (*response_callback)(
                        JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
            });
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ssh/forwards",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            callback(JsonResponse(sftp_service_.ForwardState()));
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ssh/forwards",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse(sftp_service_.StartForward(body.value("hostId", ""), body.value("localPort", 0),
                                                                  body.value("remoteHost", ""), body.value("remotePort", 0))));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ssh/forwards/{1}",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            sftp_service_.StopForward(id);
            callback(JsonResponse({{"ok", true}}));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/files/list",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            try
            {
                auto response = JsonResponse(file_manager_service_.List(req->getParameter("path")));
                response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
                callback(response);
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/files/folder",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                file_manager_service_.CreateDirectory(body.value("parent", ""), body.value("name", ""));
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/rename",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                file_manager_service_.Rename(body.value("path", ""), body.value("name", ""));
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/files/item",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"removed", file_manager_service_.Remove(body.value("path", ""))}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/files/transfer",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto sources = body.value("sources", std::vector<std::string>{});
                callback(JsonResponse(file_manager_service_.Transfer(
                    sources,
                    body.value("destination", ""),
                    body.value("operation", "copy") == "move",
                    body.value("conflictPolicy", "error"))));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/trash",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse(file_manager_service_.MoveToTrash(
                    body.value("paths", std::vector<std::string>{}))));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/upload",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            drogon::MultiPartParser parser;
            if (parser.parse(req) != 0)
            {
                callback(JsonResponse({{"ok", false}, {"message", "上传请求格式无效。"}}, drogon::k400BadRequest));
                return;
            }
            const auto& files = parser.getFiles();
            if (files.size() != 1)
            {
                callback(JsonResponse({{"ok", false}, {"message", "每个上传分块必须包含一个文件。"}}, drogon::k400BadRequest));
                return;
            }
            try
            {
                const auto offset_text = parser.getParameter<std::string>("offset");
                const auto total_size_text = parser.getParameter<std::string>("totalSize");
                if (offset_text.empty() || total_size_text.empty())
                {
                    throw std::invalid_argument("上传请求缺少文件大小或分块偏移。");
                }
                const auto& file = files.front();
                callback(JsonResponse(file_manager_service_.WriteUploadChunk(
                    parser.getParameter<std::string>("uploadId"),
                    parser.getParameter<std::string>("directory"),
                    parser.getParameter<std::string>("fileName"),
                    ParseStrictUint64(offset_text, "offset"),
                    ParseStrictUint64(total_size_text, "totalSize"),
                    std::string_view(file.fileData(), file.fileLength()))));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/download",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            try
            {
                const auto path = file_manager_service_.DownloadPath(req->getParameter("path"));
                auto response = drogon::HttpResponse::newFileResponse(
                    path.string(), SanitizeFileName(path.filename().string()), drogon::CT_APPLICATION_OCTET_STREAM, "", req);
                response->addHeader("Cache-Control", "no-store");
                callback(response);
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/files/preview",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            try
            {
                const auto path = file_manager_service_.DownloadPath(req->getParameter("path"));
                auto response = drogon::HttpResponse::newFileResponse(path.string(), "", drogon::CT_NONE, "", req);
                response->addHeader("Cache-Control", "no-store");
                callback(response);
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/files/file",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                file_manager_service_.CreateFile(body.value("parent", ""), body.value("name", ""));
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/content",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            try
            {
                auto response = JsonResponse(file_manager_service_.ReadTextContent(req->getParameter("path")));
                response->addHeader("Cache-Control", "no-store");
                callback(response);
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/files/content",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto path = body.value("path", "");
                const auto content = body.value("content", "");
                callback(JsonResponse(file_manager_service_.WriteTextContent(path, content)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/files/reveal",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                file_manager_service_.RevealInSystem(body.value("path", ""));
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/open",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                file_manager_service_.OpenWithSystem(body.value("path", ""));
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/compress",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto sources = body.value("sources", std::vector<std::string>{});
                callback(JsonResponse(file_manager_service_.Compress(sources, body.value("name", ""))));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/files/extract",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireLoopbackRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse(file_manager_service_.Extract(
                    body.value("path", ""),
                    body.value("toSubfolder", true))));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/docs/tree",
        [this](const drogon::HttpRequestPtr&, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            try
            {
                callback(JsonResponse(docs_service_.GetTree()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/docs/folders",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"folder", docs_service_.CreateFolder(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/docs/folders",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"folder", docs_service_.UpdateFolder(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/docs/folders",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            const auto id = req->getParameter("id");
            if (id.empty())
            {
                callback(JsonResponse({{"ok", false}, {"message", "缺少目录 ID。"}}, drogon::k400BadRequest));
                return;
            }
            callback(JsonResponse({{"ok", docs_service_.DeleteFolder(id)}}));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/docs/doc",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            const auto id = req->getParameter("id");
            try
            {
                callback(JsonResponse({{"doc", docs_service_.GetDocument(id)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k404NotFound));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/docs/doc",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"doc", docs_service_.CreateDocument(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/docs/doc",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"doc", docs_service_.UpdateDocument(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/docs/doc",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            const auto id = req->getParameter("id");
            if (id.empty())
            {
                callback(JsonResponse({{"ok", false}, {"message", "缺少文档 ID。"}}, drogon::k400BadRequest));
                return;
            }
            callback(JsonResponse({{"ok", docs_service_.DeleteDocument(id)}}));
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/docs/search",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            try
            {
                callback(JsonResponse({{"results", docs_service_.SearchDocuments(req->getParameter("q"))}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/docs/assets",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            try
            {
                const auto ext = req->getParameter("ext");
                const auto result = docs_service_.CreateAsset(ext, std::string(req->body()));
                callback(JsonResponse(result));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandlerViaRegex(
        "^/api/tools/docs/assets/([A-Za-z0-9._-]+)$",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& filename) {
            if (req->method() == drogon::Put)
            {
                try
                {
                    callback(JsonResponse(docs_service_.UpdateAsset(filename, std::string(req->body()))));
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
                return;
            }
            const auto asset = docs_service_.ReadAsset(filename);
            if (!asset)
            {
                callback(drogon::HttpResponse::newNotFoundResponse());
                return;
            }
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setBody(asset->data);
            response->setContentTypeString(asset->content_type);
            response->addHeader("Cache-Control", "no-cache");
            response->addHeader("X-Content-Type-Options", "nosniff");
            callback(response);
        },
        {drogon::Get, drogon::Put});

    // --- Network Debug (Postman-like HTTP Client) ---
    drogon::app().registerHandler(
        "/api/tools/net-debug/send",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;

            nlohmann::json payload;
            std::vector<netdebug::UploadedFilePart> uploaded_files;

            auto ct = req->getHeader("content-type");
            std::transform(ct.begin(), ct.end(), ct.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ct.find("multipart/form-data") != std::string::npos)
            {
                drogon::MultiPartParser parser;
                if (parser.parse(req) != 0)
                {
                    callback(JsonResponse({{"ok", false}, {"error", "无效的 multipart 请求数据。"}},
                                          drogon::k400BadRequest));
                    return;
                }
                const auto payload_text = parser.getParameter<std::string>("payload");
                payload = nlohmann::json::parse(payload_text, nullptr, false);
                if (payload.is_discarded() || !payload.is_object())
                {
                    callback(JsonResponse({{"ok", false}, {"error", "payload 必须是合法的 JSON 对象。"}},
                                          drogon::k400BadRequest));
                    return;
                }
                for (const auto& file : parser.getFiles())
                {
                    netdebug::UploadedFilePart part;
                    part.field_name = file.getItemName();
                    part.filename = file.getFileName();
                    part.data.assign(file.fileData(), file.fileLength());
                    uploaded_files.push_back(std::move(part));
                }
            }
            else
            {
                if (!ParseJsonBody(req, payload, callback)) return;
            }

            auto cb = std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            auto payload_ptr = std::make_shared<nlohmann::json>(std::move(payload));
            auto files_ptr = std::make_shared<std::vector<netdebug::UploadedFilePart>>(std::move(uploaded_files));

            const bool launched = http_debug_service_.RunAsync([this, payload_ptr, files_ptr, cb]() {
                try
                {
                    const auto result = http_debug_service_.ExecuteRequest(*payload_ptr, *files_ptr);
                    (*cb)(JsonResponse(result));
                }
                catch (const std::exception& error)
                {
                    (*cb)(JsonResponse({{"ok", false}, {"error", error.what()}}));
                }
            });
            if (!launched)
            {
                (*cb)(JsonResponse({{"ok", false}, {"error", "当前并发调试请求过多，请稍后再试。"}},
                                   drogon::k503ServiceUnavailable));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/net-debug/cancel",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto request_id = body.value("requestId", std::string{});
            const bool cancelled = http_debug_service_.CancelRequest(request_id);
            callback(JsonResponse({{"ok", true}, {"cancelled", cancelled}}));
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/net-debug/workspace",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(http_debug_service_.GetWorkspace()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/net-debug/collections",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Delete)
            {
                try
                {
                    const auto id = req->getParameter("id");
                    const bool deleted = http_debug_service_.DeleteCollection(id);
                    callback(JsonResponse({{"ok", true}, {"deleted", deleted}}));
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"collection", http_debug_service_.SaveCollection(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post, drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/net-debug/requests",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Delete)
            {
                try
                {
                    const auto id = req->getParameter("id");
                    const bool deleted = http_debug_service_.DeleteRequest(id);
                    callback(JsonResponse({{"ok", true}, {"deleted", deleted}}));
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"request", http_debug_service_.SaveRequest(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post, drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/net-debug/environments",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Delete)
            {
                try
                {
                    const auto id = req->getParameter("id");
                    const bool deleted = http_debug_service_.DeleteEnvironment(id);
                    callback(JsonResponse({{"ok", true}, {"deleted", deleted}}));
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"environment", http_debug_service_.SaveEnvironment(body)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post, drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/net-debug/import",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse(http_debug_service_.ImportWorkspace(body)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/net-debug/history",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Delete)
            {
                try
                {
                    const auto id = req->getParameter("id");
                    if (!id.empty())
                    {
                        const bool deleted = http_debug_service_.DeleteHistoryItem(id);
                        callback(JsonResponse({{"ok", true}, {"deleted", deleted}}));
                    }
                    else
                    {
                        http_debug_service_.ClearHistory();
                        callback(JsonResponse({{"ok", true}, {"cleared", true}}));
                    }
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
                }
                return;
            }
            try
            {
                int limit = 100;
                const auto limit_str = req->getParameter("limit");
                if (!limit_str.empty())
                {
                    try
                    {
                        limit = std::stoi(limit_str);
                    }
                    catch (...)
                    {
                    }
                }
                callback(JsonResponse(http_debug_service_.ListHistory(limit)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get, drogon::Delete});

    drogon::app().registerHandlerViaRegex(
        "^/web(?:/.*)?$",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            HandleStaticAsset(req, StripPrefix(req->path(), "/web"), std::move(callback));
        },
        {drogon::Get, drogon::Head});

    webhook_websocket_controller_ = std::make_shared<webhook::WebhookWebSocketController>();
    drogon::app().registerController(webhook_websocket_controller_);
    webhook_service_.SetEventCallback([this](const nlohmann::json& event) {
        if (webhook_websocket_controller_)
        {
            webhook_websocket_controller_->BroadcastEvent(event);
        }
    });

    watchdog_websocket_controller_ = std::make_shared<watchdog::WatchdogWebSocketController>();
    drogon::app().registerController(watchdog_websocket_controller_);
    watchdog_service_.SetEventCallback([this](const nlohmann::json& event) {
        if (watchdog_websocket_controller_)
        {
            watchdog_websocket_controller_->BroadcastEvent(event);
        }
    });

    ir_client_websocket_controller_ = std::make_shared<ir::IrClientWebSocketController>();
    drogon::app().registerController(ir_client_websocket_controller_);
    ir_device_websocket_controller_ =
        std::make_shared<ir::IrDeviceWebSocketController>(ir_service_, ir_client_websocket_controller_);
    drogon::app().registerController(ir_device_websocket_controller_);
    ir_service_.SetEventCallback([this](const nlohmann::json& event) {
        if (ir_client_websocket_controller_)
        {
            ir_client_websocket_controller_->BroadcastEvent(event);
        }
    });

    drogon::app().registerHandler(
        "/api/tools/ir/state",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const int limit = req->getParameter("limit").empty() ? 80 : std::stoi(req->getParameter("limit"));
                callback(JsonResponse({
                    {"ok", true},
                    {"devices", ir_device_websocket_controller_ ? ir_device_websocket_controller_->ListDevices()
                                                                : ir_service_.ListSavedDevices()},
                    {"templates", ir_service_.ListTemplates()},
                    {"bindings", ir_service_.ListBindings()},
                    {"logs", ir_service_.ListLogs(limit)},
                    {"firmware", ir_service_.GetFirmwareInfo()},
                    {"scenes", ir_service_.ListScenes()},
                    {"schedules", ir_service_.ListSchedules()},
                }));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    // --- Shared Remote Templates ---
    drogon::app().registerHandler(
        "/api/tools/ir/templates",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"template", ir_service_.CreateTemplate(body)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/templates/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Delete)
            {
                try
                {
                    ir_service_.DeleteTemplate(id);
                    callback(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
                }
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"template", ir_service_.UpdateTemplate(id, body)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ir/templates/{1}/buttons",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"template", ir_service_.AddTemplateButton(id, body)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/templates/{1}/buttons/{2}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& template_id,
               const std::string& button_id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"template", ir_service_.DeleteTemplateButton(template_id, button_id)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    // --- Device <-> Template Many-to-Many Bindings ---
    drogon::app().registerHandler(
        "/api/tools/ir/bindings",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                auto binding = ir_service_.BindTemplateToDevice(
                    body.value("deviceMac", std::string{}),
                    body.value("templateId", std::string{}),
                    body.value("customName", std::string{}));
                callback(JsonResponse({{"ok", true}, {"binding", std::move(binding)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/bindings/copy-state",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto src_id = body.value("sourceBindingId", std::string{});
                const auto dst_id = body.value("targetBindingId", std::string{});
                const bool also_send = body.value("send", false);
                auto updated = ir_service_.CopyBindingState(src_id, dst_id);
                nlohmann::json send_res;
                if (also_send && ir_device_websocket_controller_)
                {
                    send_res = ir_device_websocket_controller_->SendCommand(
                        updated.value("deviceMac", std::string{}),
                        {
                            {"type", "ac"},
                            {"protocol", updated.value("protocol", std::string{"gree"})},
                            {"state", updated["state"]},
                        });
                }
                callback(JsonResponse({{"ok", true}, {"binding", std::move(updated)}, {"sendResult", std::move(send_res)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/bindings/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Delete)
            {
                try
                {
                    ir_service_.DeleteBinding(id);
                    callback(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
                }
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"binding", ir_service_.UpdateBinding(id, body)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ir/send",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                std::string device_id = body.value("deviceId", std::string{});
                const std::string binding_id = body.value("bindingId", std::string{});
                const std::string cmd_type = body.value("type", std::string{});

                nlohmann::json updated_binding;
                nlohmann::json wire_cmd = body;
                wire_cmd.erase("bindingId");
                wire_cmd.erase("deviceId");

                if (!binding_id.empty())
                {
                    auto binding = ir_service_.GetBinding(binding_id);
                    if (!binding.is_null())
                    {
                        if (device_id.empty()) device_id = binding.value("deviceMac", std::string{});
                        if (cmd_type == "ac" && body.contains("state") && body["state"].is_object())
                        {
                            updated_binding = ir_service_.UpdateBindingAcState(binding_id, body["state"]);
                            wire_cmd = {
                                {"type", "ac"},
                                {"protocol", updated_binding.value("protocol", std::string{"gree"})},
                                {"state", updated_binding["state"]},
                            };
                        }
                    }
                }

                auto send_result = ir_device_websocket_controller_
                                       ? ir_device_websocket_controller_->SendCommand(device_id, wire_cmd)
                                       : nlohmann::json{{"ok", false}, {"message", "IR WebSocket 未初始化"}};
                if (!updated_binding.is_null()) send_result["binding"] = updated_binding;
                const auto status = send_result.value("ok", false) ? drogon::k200OK : drogon::k503ServiceUnavailable;
                callback(JsonResponse(send_result, status));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/learn",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const std::string device_id = body.value("deviceId", std::string{});
                const bool enabled = body.value("enabled", false);
                auto res = ir_device_websocket_controller_
                               ? ir_device_websocket_controller_->SetLearnMode(device_id, enabled)
                               : nlohmann::json{{"ok", false}, {"message", "IR WebSocket 未初始化"}};
                const auto status = res.value("ok", false) ? drogon::k200OK : drogon::k503ServiceUnavailable;
                callback(JsonResponse(res, status));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/match",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto signals = body.contains("signals") ? body["signals"] : nlohmann::json::array();
                auto matches = ir_service_.MatchPresets(signals);
                callback(JsonResponse({{"ok", true}, {"matches", std::move(matches)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/identify",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const std::string query = body.value("query", std::string{});
                const std::string image_data_url = body.value("imageDataUrl", std::string{});
                const std::string requested_profile_id = body.value("profileId", std::string{});
                const bool use_ai = body.value("useAi", !image_data_url.empty() || !requested_profile_id.empty());

                if (query.empty() && image_data_url.empty())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "请输入型号/品牌，或上传空调/遥控器照片"}}, drogon::k400BadRequest));
                    return;
                }

                // Pure local offline match when no image and AI not requested
                if (!use_ai && image_data_url.empty())
                {
                    auto local = ir::IrPresetLibrary::MatchByQuery(query, 6);
                    nlohmann::json arr = nlohmann::json::array();
                    for (const auto& m : local) arr.push_back(m.ToJson());
                    callback(JsonResponse({
                        {"ok", true},
                        {"mode", "local"},
                        {"reason", arr.empty() ? "本地型号库未匹配，可配置 AI 模型后重试或直接按原装遥控器录入" : "已通过本地离线型号库匹配"},
                        {"matches", std::move(arr)},
                    }));
                    return;
                }

                // Resolve AI profile (specified profileId or first available profile)
                std::optional<nlohmann::json> stored_profile;
                if (!requested_profile_id.empty())
                {
                    stored_profile = config_store_.LoadAiProfileSecret(requested_profile_id);
                }
                else
                {
                    const auto profiles = config_store_.LoadAiProfiles();
                    if (profiles.is_array() && !profiles.empty())
                    {
                        const auto first_id = profiles[0].value("id", std::string{});
                        if (!first_id.empty()) stored_profile = config_store_.LoadAiProfileSecret(first_id);
                    }
                }

                if (!stored_profile.has_value())
                {
                    if (!query.empty() && image_data_url.empty())
                    {
                        auto local = ir::IrPresetLibrary::MatchByQuery(query, 6);
                        nlohmann::json arr = nlohmann::json::array();
                        for (const auto& m : local) arr.push_back(m.ToJson());
                        callback(JsonResponse({
                            {"ok", true},
                            {"mode", "local"},
                            {"reason", "未配置 AI 模型，已自动降级为本地离线型号库匹配"},
                            {"matches", std::move(arr)},
                        }));
                        return;
                    }
                    callback(JsonResponse({{"ok", false}, {"message", "拍照识别需要先在「设置 → AI 模型」中配置一个支持视觉的模型"}}, drogon::k400BadRequest));
                    return;
                }

                auto profile = ai::AiService::ProfileFromJson(*stored_profile);
                profile.temperature = 0.1;
                profile.max_tokens = 600;

                std::ostringstream catalog;
                for (const auto& p : ir::IrPresetLibrary::All())
                {
                    catalog << "- " << p.id << ": " << p.name << " [" << p.brand << ", " << p.category << ", proto=" << p.protocol << "]\n";
                }

                const std::string sys_prompt =
                    "你是红外遥控器协议识别专家。请根据用户提供的电器/遥控器型号文字和/或照片（铭牌、遥控器正背面），"
                    "识别出品牌、具体型号，并从下面支持的 presetId 列表中选出最可能的 1~3 个候选（按可能性从高到低排序）。\n"
                    "支持的 presetId 列表：\n" + catalog.str() +
                    "\n请严格只输出一个 JSON 对象，不要 markdown 代码块，格式如下：\n"
                    "{\"brand\":\"识别出的品牌\",\"model\":\"识别出的型号\",\"reason\":\"一句话说明判断依据\",\"presetIds\":[\"preset_id_1\",\"preset_id_2\"]}";

                nlohmann::json user_content = nlohmann::json::array();
                std::string user_text = query.empty()
                                            ? "请识别照片中的空调/电视/风扇或其遥控器型号，并推荐最匹配的红外协议 presetId。"
                                            : ("用户输入型号/描述：" + query + "\n请结合输入信息（及照片如有）识别并推荐最匹配的 presetId。");
                user_content.push_back({{"type", "text"}, {"text", user_text}});
                if (!image_data_url.empty())
                {
                    user_content.push_back({
                        {"type", "image_url"},
                        {"image_url", {{"url", image_data_url}}},
                    });
                }

                nlohmann::json req_body = {
                    {"model", profile.model},
                    {"stream", true},
                    {"temperature", 0.1},
                    {"max_tokens", 600},
                    {"messages", nlohmann::json::array({
                        {{"role", "system"}, {"content", sys_prompt}},
                        {{"role", "user"}, {"content", std::move(user_content)}},
                    })},
                };

                auto cb = std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
                const bool started = ai_service_.RunAsync([this, profile = std::move(profile), req_body = std::move(req_body), query, cb]() {
                    std::string full_text;
                    std::string err_msg;
                    ai::AiStreamCallbacks cbs;
                    cbs.emit = [&](const std::string& ev, const nlohmann::json& payload) -> bool {
                        if (ev == "delta" && payload.contains("content") && payload["content"].is_string())
                        {
                            full_text += payload["content"].get<std::string>();
                        }
                        else if (ev == "error")
                        {
                            err_msg = payload.value("message", std::string{"AI 识别请求失败"});
                        }
                        return true;
                    };
                    ai_service_.StreamChat(profile, req_body, cbs);

                    if (!err_msg.empty() && full_text.empty())
                    {
                        (*cb)(JsonResponse({{"ok", false}, {"message", err_msg}}, drogon::k502BadGateway));
                        return;
                    }

                    nlohmann::json parsed;
                    const auto lb = full_text.find('{');
                    const auto rb = full_text.rfind('}');
                    if (lb != std::string::npos && rb != std::string::npos && rb > lb)
                    {
                        parsed = nlohmann::json::parse(full_text.substr(lb, rb - lb + 1), nullptr, false);
                    }

                    std::string brand;
                    std::string model;
                    std::string reason;
                    nlohmann::json matches_arr = nlohmann::json::array();

                    if (parsed.is_object())
                    {
                        brand = parsed.value("brand", std::string{});
                        model = parsed.value("model", std::string{});
                        reason = parsed.value("reason", std::string{});
                        if (parsed.contains("presetIds") && parsed["presetIds"].is_array())
                        {
                            int rank = 0;
                            for (const auto& pid : parsed["presetIds"])
                            {
                                if (!pid.is_string()) continue;
                                if (const auto* preset = ir::IrPresetLibrary::FindById(pid.get<std::string>()))
                                {
                                    ir::PresetMatchResult r;
                                    r.preset = preset;
                                    r.score = 200 - rank * 20;
                                    r.exact_hits = rank == 0 ? 1 : 0;
                                    r.address_hits = 1;
                                    r.total_signals = 1;
                                    if (!model.empty()) r.matched_keys.push_back("AI 识别: " + brand + " " + model);
                                    else if (!brand.empty()) r.matched_keys.push_back("AI 识别: " + brand);
                                    matches_arr.push_back(r.ToJson());
                                    ++rank;
                                }
                            }
                        }
                    }

                    if (matches_arr.empty())
                    {
                        const std::string fallback_q = brand + " " + model + " " + query;
                        for (const auto& m : ir::IrPresetLibrary::MatchByQuery(fallback_q, 4))
                        {
                            matches_arr.push_back(m.ToJson());
                        }
                    }

                    if (reason.empty())
                    {
                        reason = matches_arr.empty() ? "AI 未能匹配到内置红外方案，建议直接按原装遥控器录入" : "AI 已完成识别";
                    }

                    (*cb)(JsonResponse({
                        {"ok", true},
                        {"mode", "ai"},
                        {"brand", brand},
                        {"model", model},
                        {"reason", reason},
                        {"matches", std::move(matches_arr)},
                    }));
                });

                if (!started)
                {
                    (*cb)(JsonResponse({{"ok", false}, {"message", "AI 识别任务队列繁忙，请稍后再试"}}, drogon::k503ServiceUnavailable));
                }
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/quick-build",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const std::string preset_id = body.value("presetId", std::string{});
                const std::string device_id = body.value("deviceId", std::string{});
                const std::string custom_name = body.value("customName", std::string{});
                const auto initial_ac = body.contains("initialAcState") ? body["initialAcState"] : nlohmann::json{};
                auto res = ir_service_.QuickBuildFromPreset(preset_id, device_id, custom_name, initial_ac);
                res["ok"] = true;
                callback(JsonResponse(res));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/cli",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const std::string device_id = body.value("deviceId", std::string{});
                const std::string command = body.value("command", std::string{});
                auto res = ir_device_websocket_controller_
                               ? ir_device_websocket_controller_->SendCliCommand(device_id, command)
                               : nlohmann::json{{"ok", false}, {"message", "IR WebSocket 未初始化"}};
                const auto status = res.value("ok", false) ? drogon::k200OK : drogon::k503ServiceUnavailable;
                callback(JsonResponse(res, status));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/firmware",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse({{"ok", true}, {"firmware", ir_service_.GetFirmwareInfo()}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/ir/firmware/upload",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const std::string raw(req->body());
                auto meta = ir_service_.SaveSignedFirmwarePackage(raw);
                nlohmann::json auto_triggered = nlohmann::json::array();
                if (meta.value("autoUpgrade", false) && ir_device_websocket_controller_)
                {
                    auto ota_res = ir_device_websocket_controller_->TriggerOta("all", true);
                    if (ota_res.contains("triggered")) auto_triggered = ota_res["triggered"];
                }
                callback(JsonResponse({{"ok", true}, {"firmware", std::move(meta)}, {"autoTriggered", std::move(auto_triggered)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/firmware/settings",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const bool auto_upgrade = body.value("autoUpgrade", false);
                auto meta = ir_service_.SetFirmwareAutoUpgrade(auto_upgrade);
                if (auto_upgrade && meta.value("hasFirmware", false) && ir_device_websocket_controller_)
                {
                    ir_device_websocket_controller_->TriggerOta("all", true);
                }
                callback(JsonResponse({{"ok", true}, {"firmware", std::move(meta)}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/ir/firmware/ota",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const std::string device_id = body.value("deviceId", std::string{});
                const bool only_if_newer = body.value("onlyIfNewer", device_id == "all");
                auto res = ir_device_websocket_controller_
                               ? ir_device_websocket_controller_->TriggerOta(device_id, only_if_newer)
                               : nlohmann::json{{"ok", false}, {"message", "IR WebSocket 未初始化"}};
                const auto status = res.value("ok", false) ? drogon::k200OK : drogon::k400BadRequest;
                callback(JsonResponse(res, status));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/firmware/download",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            const auto bin_path = ir_service_.GetFirmwareBinaryPath();
            std::error_code ec;
            if (!std::filesystem::exists(bin_path, ec) || ec)
            {
                callback(JsonResponse({{"ok", false}, {"message", "未找到已上传的固件文件"}}, drogon::k404NotFound));
                return;
            }
            auto resp = drogon::HttpResponse::newFileResponse(
                bin_path.string(), "", drogon::CT_APPLICATION_OCTET_STREAM);
            callback(resp);
        },
        {drogon::Get});

    // --- IR Scenes ---
    drogon::app().registerHandler(
        "/api/tools/ir/scenes",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Get)
            {
                callback(JsonResponse({{"ok", true}, {"scenes", ir_service_.ListScenes()}}));
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                auto created = ir_service_.CreateScene(body);
                callback(JsonResponse({{"ok", true}, {"scene", std::move(created)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get, drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/scenes/{1}",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               std::string scene_id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                if (req->method() == drogon::Delete)
                {
                    ir_service_.DeleteScene(scene_id);
                    callback(JsonResponse({{"ok", true}}));
                    return;
                }
                nlohmann::json body;
                if (!ParseJsonBody(req, body, callback)) return;
                auto updated = ir_service_.UpdateScene(scene_id, body);
                callback(JsonResponse({{"ok", true}, {"scene", std::move(updated)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ir/scenes/{1}/run",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               std::string scene_id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                auto res = ExecuteIrScene(scene_id);
                const auto status = res.value("ok", false) ? drogon::k200OK : drogon::k400BadRequest;
                callback(JsonResponse(res, status));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    // --- IR Cloud Schedules ---
    drogon::app().registerHandler(
        "/api/tools/ir/schedules",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Get)
            {
                callback(JsonResponse({{"ok", true}, {"schedules", ir_service_.ListSchedules()}}));
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                auto created = ir_service_.CreateSchedule(body);
                callback(JsonResponse({{"ok", true}, {"schedule", std::move(created)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get, drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/ir/schedules/{1}",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               std::string schedule_id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                if (req->method() == drogon::Delete)
                {
                    ir_service_.DeleteSchedule(schedule_id);
                    callback(JsonResponse({{"ok", true}}));
                    return;
                }
                nlohmann::json body;
                if (!ParseJsonBody(req, body, callback)) return;
                auto updated = ir_service_.UpdateSchedule(schedule_id, body);
                callback(JsonResponse({{"ok", true}, {"schedule", std::move(updated)}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ir/devices/order",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                if (!body.contains("order") || !body["order"].is_array())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "缺少 order 数组"}}, drogon::k400BadRequest));
                    return;
                }
                std::vector<std::string> order;
                for (const auto& item : body["order"])
                {
                    if (item.is_string()) order.push_back(item.get<std::string>());
                }
                auto res = ir_device_websocket_controller_
                               ? ir_device_websocket_controller_->ReorderDevices(order)
                               : ir_service_.ReorderDevices(order);
                callback(JsonResponse(res));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put});

    drogon::app().registerHandler(
        "/api/tools/ir/devices/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& device_id) {
            if (!RequireSecureRequest(req, callback)) return;
            if (req->method() == drogon::Delete)
            {
                try
                {
                    if (ir_device_websocket_controller_) ir_device_websocket_controller_->DeleteDevice(device_id);
                    else ir_service_.DeleteDevice(device_id);
                    callback(JsonResponse({{"ok", true}}));
                }
                catch (const std::exception& error)
                {
                    callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
                }
                return;
            }
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto alias = body.value("alias", std::string{});
                auto res = ir_device_websocket_controller_
                               ? ir_device_websocket_controller_->RenameDevice(device_id, alias)
                               : ir_service_.SetDeviceAlias(device_id, alias);
                callback(JsonResponse(res));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/ir/logs",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                ir_service_.ClearLogs();
                callback(JsonResponse({{"ok", true}}));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/watchdog/monitors",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(watchdog_service_.ListMonitors()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/watchdog/monitors",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                callback(JsonResponse(watchdog_service_.CreateMonitor(body)));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/watchdog/monitors/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                int limit = 80;
                const auto lim = req->getParameter("limit");
                if (!lim.empty())
                {
                    try
                    {
                        limit = std::stoi(lim);
                    }
                    catch (...)
                    {
                    }
                }
                const auto detail = watchdog_service_.GetMonitorDetail(id, limit);
                if (!detail.has_value())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "监控项不存在。"}}, drogon::k404NotFound));
                    return;
                }
                callback(JsonResponse(*detail));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/watchdog/monitors/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto updated = watchdog_service_.UpdateMonitor(id, body);
                if (!updated.has_value())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "监控项不存在。"}}, drogon::k404NotFound));
                    return;
                }
                callback(JsonResponse({{"ok", true}, {"monitor", *updated}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put, drogon::Patch});

    drogon::app().registerHandler(
        "/api/tools/watchdog/monitors/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const bool deleted = watchdog_service_.DeleteMonitor(id);
                callback(JsonResponse({{"ok", deleted}, {"deleted", deleted}},
                                      deleted ? drogon::k200OK : drogon::k404NotFound));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/watchdog/monitors/{1}/check",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            auto cb = std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            const bool launched = http_debug_service_.RunAsync([this, id, cb]() {
                try
                {
                    const auto res = watchdog_service_.CheckMonitorNow(id);
                    if (!res.has_value())
                    {
                        (*cb)(JsonResponse({{"ok", false}, {"message", "监控项不存在。"}}, drogon::k404NotFound));
                        return;
                    }
                    (*cb)(JsonResponse(*res));
                }
                catch (const std::exception& error)
                {
                    (*cb)(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
                }
            });
            if (!launched)
            {
                (*cb)(JsonResponse({{"ok", false}, {"message", "并发探测任务已满，请稍后再试。"}},
                                   drogon::k503ServiceUnavailable));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/watchdog/test-alert",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            const auto channel = body.value("alertChannel", std::string("generic"));
            const auto url = body.value("alertWebhookUrl", std::string{});
            auto cb = std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
            const bool launched = http_debug_service_.RunAsync([this, channel, url, cb]() {
                try
                {
                    (*cb)(JsonResponse(watchdog_service_.SendTestAlert(channel, url)));
                }
                catch (const std::invalid_argument& error)
                {
                    (*cb)(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
                }
                catch (const std::exception& error)
                {
                    (*cb)(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
                }
            });
            if (!launched)
            {
                (*cb)(JsonResponse({{"ok", false}, {"message", "并发任务已满，请稍后再试。"}},
                                   drogon::k503ServiceUnavailable));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/webhook/endpoints",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                callback(JsonResponse(webhook_service_.ListEndpoints()));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/tools/webhook/endpoints",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body = nlohmann::json::object();
            if (!req->body().empty())
            {
                if (!ParseJsonBody(req, body, callback)) return;
            }
            try
            {
                callback(JsonResponse(webhook_service_.CreateEndpoint(body)));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/tools/webhook/endpoints/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            nlohmann::json body;
            if (!ParseJsonBody(req, body, callback)) return;
            try
            {
                const auto updated = webhook_service_.UpdateEndpoint(id, body);
                if (!updated.has_value())
                {
                    callback(JsonResponse({{"ok", false}, {"message", "端点不存在。"}}, drogon::k404NotFound));
                    return;
                }
                callback(JsonResponse({{"ok", true}, {"endpoint", *updated}}));
            }
            catch (const std::invalid_argument& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Put, drogon::Patch});

    drogon::app().registerHandler(
        "/api/tools/webhook/endpoints/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const bool deleted = webhook_service_.DeleteEndpoint(id);
                callback(JsonResponse({{"ok", deleted}, {"deleted", deleted}},
                                      deleted ? drogon::k200OK : drogon::k404NotFound));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/webhook/endpoints/{1}/requests",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& endpoint_id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                if (req->method() == drogon::Delete)
                {
                    const int removed = webhook_service_.ClearRequests(endpoint_id);
                    callback(JsonResponse({{"ok", true}, {"removed", removed}}));
                    return;
                }
                int limit = 200;
                const auto lim_str = req->getParameter("limit");
                if (!lim_str.empty())
                {
                    try
                    {
                        limit = std::stoi(lim_str);
                    }
                    catch (...)
                    {
                    }
                }
                callback(JsonResponse(webhook_service_.ListRequests(
                    endpoint_id, req->getParameter("method"), req->getParameter("q"), limit)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get, drogon::Delete});

    drogon::app().registerHandler(
        "/api/tools/webhook/requests/{1}",
        [this](const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               const std::string& id) {
            if (!RequireSecureRequest(req, callback)) return;
            try
            {
                const bool deleted = webhook_service_.DeleteRequest(id);
                callback(JsonResponse({{"ok", deleted}, {"deleted", deleted}},
                                      deleted ? drogon::k200OK : drogon::k404NotFound));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Delete});

    // Live public Webhook capture & Mock Server receiver: /hook/<slug> and /hook/<slug>/<subpath...>
    drogon::app().registerHandlerViaRegex(
        "^/hook/[A-Za-z0-9_-]{3,64}(?:/.*)?$",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            try
            {
                const std::string full_path = req->path();
                const std::string_view prefix = "/hook/";
                const auto rest = std::string_view(full_path).substr(prefix.size());
                const auto slash = rest.find('/');
                const std::string slug(slash == std::string_view::npos ? rest : rest.substr(0, slash));
                const std::string subpath = slash == std::string_view::npos ? "/" : std::string(rest.substr(slash));

                webhook::IncomingHttpRequest incoming;
                incoming.slug = slug;
                incoming.method = req->methodString();
                incoming.full_path = full_path;
                incoming.subpath = subpath;
                incoming.query_string = req->query();
                for (const auto& [k, v] : req->parameters())
                {
                    incoming.query_params.emplace_back(k, v);
                }
                for (const auto& [k, v] : req->headers())
                {
                    incoming.headers.emplace_back(k, v);
                }
                incoming.content_type = req->getHeader("content-type");
                incoming.body.assign(req->body().data(), req->body().size());

                auto client_ip = req->getHeader("x-forwarded-for");
                if (!client_ip.empty())
                {
                    const auto comma = client_ip.find(',');
                    if (comma != std::string::npos) client_ip.resize(comma);
                }
                else
                {
                    client_ip = req->getHeader("x-real-ip");
                }
                if (client_ip.empty())
                {
                    client_ip = req->getPeerAddr().toIp();
                }
                incoming.client_ip = client_ip;

                const auto dispatch = webhook_service_.HandleIncomingRequest(incoming);

                auto response = drogon::HttpResponse::newHttpResponse();
                response->setStatusCode(static_cast<drogon::HttpStatusCode>(dispatch.status_code));
                if (!dispatch.content_type.empty())
                {
                    response->setContentTypeString(dispatch.content_type);
                }
                response->addHeader("Cache-Control", "no-store");
                if (dispatch.cors_enabled)
                {
                    const auto origin = req->getHeader("origin");
                    response->addHeader("Access-Control-Allow-Origin", origin.empty() ? "*" : origin);
                    response->addHeader("Access-Control-Allow-Methods", "GET,POST,PUT,PATCH,DELETE,HEAD,OPTIONS");
                    const auto req_headers = req->getHeader("access-control-request-headers");
                    response->addHeader("Access-Control-Allow-Headers",
                                        req_headers.empty() ? "*" : req_headers);
                    if (!origin.empty())
                    {
                        response->addHeader("Access-Control-Allow-Credentials", "true");
                    }
                }
                for (const auto& [k, v] : dispatch.headers)
                {
                    response->addHeader(k, v);
                }
                if (req->method() != drogon::Head)
                {
                    response->setBody(dispatch.body);
                }

                if (dispatch.delay_ms > 0)
                {
                    auto cb_ptr =
                        std::make_shared<std::function<void(const drogon::HttpResponsePtr&)>>(std::move(callback));
                    drogon::app().getLoop()->runAfter(
                        static_cast<double>(dispatch.delay_ms) / 1000.0,
                        [cb_ptr, response]() { (*cb_ptr)(response); });
                }
                else
                {
                    callback(response);
                }
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k500InternalServerError));
            }
        },
        {drogon::Get, drogon::Post, drogon::Put, drogon::Patch, drogon::Delete, drogon::Head, drogon::Options});
}

void HttpServer::HandleStaticAsset(const drogon::HttpRequestPtr& req,
                                   const std::string& request_path,
                                   std::function<void(const drogon::HttpResponsePtr&)>&& callback) const
{
    std::string path = request_path;
    if (path == "/")
    {
        path = "/index.html";
    }
    else if (path == "/drawio" || path == "/drawio/")
    {
        path = "/drawio/index.html";
    }

    if (const auto it = kEmbeddedAssets.find(path); it != kEmbeddedAssets.end())
    {
        callback(BuildEmbeddedAssetResponse(it->second, path, req, false));
        return;
    }

    if (IsStaticAssetRequest(path))
    {
        if (const auto match = http::FindCurrentHashedAsset(kEmbeddedAssets, path))
        {
            callback(BuildEmbeddedAssetResponse(*match->asset, match->path, req, true));
            return;
        }
        callback(drogon::HttpResponse::newNotFoundResponse());
        return;
    }

    if (const auto index_it = kEmbeddedAssets.find("/index.html"); index_it != kEmbeddedAssets.end())
    {
        callback(BuildEmbeddedAssetResponse(index_it->second, "/index.html", req, true));
        return;
    }

    callback(drogon::HttpResponse::newNotFoundResponse());
}

nlohmann::json HttpServer::ExecuteIrAction(const nlohmann::json& action)
{
    if (!action.is_object() || !ir_device_websocket_controller_)
    {
        return {{"ok", false}, {"message", "无效动作或 IR WebSocket 未初始化"}};
    }
    std::string device_id = action.value("deviceId", action.value("deviceMac", std::string{}));
    const std::string binding_id = action.value("bindingId", std::string{});
    const std::string cmd_type = action.value("type", std::string{});

    nlohmann::json wire_cmd = action;
    wire_cmd.erase("bindingId");
    wire_cmd.erase("deviceId");
    wire_cmd.erase("deviceMac");
    wire_cmd.erase("label");

    if (!binding_id.empty())
    {
        auto binding = ir_service_.GetBinding(binding_id);
        if (!binding.is_null())
        {
            if (device_id.empty()) device_id = binding.value("deviceMac", std::string{});
            if (cmd_type == "ac" && action.contains("state") && action["state"].is_object())
            {
                auto merged = binding["state"];
                if (!merged.is_object()) merged = nlohmann::json::object();
                for (const auto& [k, v] : action["state"].items()) merged[k] = v;
                auto updated = ir_service_.UpdateBindingAcState(binding_id, merged);
                wire_cmd = {
                    {"type", "ac"},
                    {"protocol", updated.value("protocol", std::string{"gree"})},
                    {"state", updated["state"]},
                };
            }
        }
    }

    return ir_device_websocket_controller_->SendCommand(device_id, wire_cmd);
}

nlohmann::json HttpServer::ExecuteIrScene(const std::string& scene_id)
{
    auto scene = ir_service_.GetScene(scene_id);
    if (scene.is_null()) return {{"ok", false}, {"message", "找不到场景: " + scene_id}};
    const auto actions = scene.contains("actions") && scene["actions"].is_array() ? scene["actions"] : nlohmann::json::array();
    if (actions.empty()) return {{"ok", false}, {"message", "该场景没有任何动作"}};

    const auto name = scene.value("name", std::string{"场景"});
    ir_service_.RecordLog("scene", "sys", "执行一键场景: " + name + " (" + std::to_string(actions.size()) + " 个动作)", scene);

    int dispatched = 0;
    for (size_t i = 0; i < actions.size(); ++i)
    {
        const auto act = actions[i];
        if (i == 0)
        {
            if (ExecuteIrAction(act).value("ok", false)) ++dispatched;
        }
        else
        {
            ++dispatched;
            drogon::app().getLoop()->runAfter(static_cast<double>(i) * 0.35, [this, act]() {
                try
                {
                    ExecuteIrAction(act);
                }
                catch (...)
                {
                }
            });
        }
    }
    return {{"ok", true}, {"name", name}, {"actionCount", actions.size()}, {"dispatched", dispatched}};
}
} // namespace spacestation
