#include "http/http_server.hpp"

#include "cert/certificate_service.hpp"
#include "embedded_assets.hpp"
#include "logging/logger.hpp"
#include "serial/serial_websocket.hpp"
#include "serial/browser_serial_share_websocket.hpp"
#include "ssh/ssh_websocket.hpp"
#include "version/build_info.hpp"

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
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace spacestation
{
namespace
{
constexpr std::size_t kMaximumHttpRequestBodySize = 12ULL * 1024ULL * 1024ULL;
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

bool ShouldRevalidateStaticAsset(const std::string& path)
{
    return path == "/index.html" || path == "/sw.js" || path == "/manifest.webmanifest" ||
           path == "/drawio/index.html" || path == "/drawio/js/PreConfig.js";
}

bool ClientAcceptsGzip(const drogon::HttpRequestPtr& req)
{
    if (!req) return false;
    auto header = req->getHeader("accept-encoding");
    std::transform(header.begin(), header.end(), header.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return header.find("gzip") != std::string::npos;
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

drogon::ContentType StaticAssetContentType(const std::string& path)
{
    const auto extension = std::filesystem::path(path).extension().string();
    if (extension == ".html")
    {
        return drogon::CT_TEXT_HTML;
    }
    if (extension == ".js")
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
                                                   const std::string& path,
                                                   bool accepts_gzip,
                                                   bool force_no_cache)
{
    auto response = drogon::HttpResponse::newHttpResponse();
    if (asset.gzipped && accepts_gzip)
    {
        response->setBody(std::string(reinterpret_cast<const char*>(asset.data), asset.size));
        response->addHeader("Content-Encoding", "gzip");
        response->addHeader("Vary", "Accept-Encoding");
    }
    else if (asset.gzipped)
    {
        response->setBody(GunzipBuffer(asset.data, asset.size));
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
        response->setContentTypeCode(StaticAssetContentType(path));
    }
    if (force_no_cache || ShouldRevalidateStaticAsset(path))
    {
        response->addHeader("Cache-Control", "no-cache");
    }
    else if (path.starts_with("/assets/") || path.starts_with("/drawio/"))
    {
        response->addHeader("Cache-Control", "public, max-age=604800");
    }
    return response;
}

const EmbeddedAsset* FindCurrentHashedAsset(const std::string& path)
{
    const std::array<std::string_view, 17> hashed_asset_prefixes{
        "/assets/index-",
        "/assets/TimeManagerTool-",
        "/assets/FileManagerTool-",
        "/assets/HabitTool-",
        "/assets/DatePicker-",
        "/assets/TransferTool-",
        "/assets/TextCompareTool-",
        "/assets/SshTool-",
        "/assets/SerialTool-",
        "/assets/TerminalPluginTool-",
        "/assets/AuthenticatorTool-",
        "/assets/WebTerminal-",
        "/assets/editor.worker-",
        "/assets/binaryCompare.worker-",
        "/assets/folderCompare.worker-",
        "/assets/codicon-",
        "/assets/_plugin-vue_export-helper-",
    };

    for (const auto prefix : hashed_asset_prefixes)
    {
        if (!path.starts_with(prefix))
        {
            continue;
        }
        const auto extension = std::filesystem::path(path).extension().string();
        for (const auto& [asset_path, asset] : kEmbeddedAssets)
        {
            if (asset_path.starts_with(prefix) && std::filesystem::path(asset_path).extension() == extension)
            {
                return &asset;
            }
        }
    }
    return nullptr;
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

} // namespace

HttpServer::HttpServer(ConfigStore& config_store, AppConfig config)
    : port_(static_cast<std::uint16_t>(config.port)),
      http_enabled_(config.http_enabled),
      http_port_(static_cast<std::uint16_t>(config.http_port)),
      certificate_path_(std::move(config.certificate_path)),
      private_key_path_(std::move(config.private_key_path)),
      trusted_root_certificate_path_(std::move(config.trusted_root_certificate_path)),
      config_store_(config_store),
      docs_service_(config_store),
      authenticator_service_(config_store),
      transfer_manager_(config_store),
      terminal_plugin_service_(std::filesystem::path(config.data_path) / "plugins"),
      serial_service_(&terminal_plugin_service_),
      browser_serial_share_service_(&terminal_plugin_service_),
      sftp_service_(config_store)
{
    RegisterRoutes();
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
    drogon::app().registerBeginningAdvice([cert_path, key_path, ca_path, loaded_tls_snapshot] {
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
                auto response = config_store_.ToJson(config_store_.Load());
                const auto& info = GetBuildInfo();
                response["buildInfo"] = {
                    {"version", info.version},
                    {"gitCommit", info.git_commit},
                    {"gitCommitDate", info.git_commit_date},
                    {"buildTime", info.build_time},
                    {"platform", info.platform},
                };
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
                callback(JsonResponse({{"code", "invalid_json"}, {"message", "request body must be a JSON object"}},
                                      drogon::k400BadRequest));
                return;
            }

            try
            {
                config_store_.SavePartial(body);
                const auto config = config_store_.Load();
                Logger::Instance().SetLevel(ParseLogLevel(config.log_level));
                logI("Configuration updated");
                auto response = config_store_.ToJson(config);
                const auto& info = GetBuildInfo();
                response["buildInfo"] = {
                    {"version", info.version},
                    {"gitCommit", info.git_commit},
                    {"gitCommitDate", info.git_commit_date},
                    {"buildTime", info.build_time},
                    {"platform", info.platform},
                };
                callback(JsonResponse(std::move(response)));
            }
            catch (const std::exception& error)
            {
                callback(JsonResponse({{"ok", false}, {"message", error.what()}}, drogon::k400BadRequest));
            }
        },
        {drogon::Put});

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
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started).count();
                const auto message = "SSH hosts saved: count=" + std::to_string(hosts.size()) +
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

    drogon::app().registerHandlerViaRegex(
        "^/web(?:/.*)?$",
        [this](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            HandleStaticAsset(req, StripPrefix(req->path(), "/web"), std::move(callback));
        },
        {drogon::Get});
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

    const bool accepts_gzip = ClientAcceptsGzip(req);
    if (const auto it = kEmbeddedAssets.find(path); it != kEmbeddedAssets.end())
    {
        callback(BuildEmbeddedAssetResponse(it->second, path, accepts_gzip, false));
        return;
    }

    if (IsStaticAssetRequest(path))
    {
        if (const auto* asset = FindCurrentHashedAsset(path))
        {
            callback(BuildEmbeddedAssetResponse(*asset, path, accepts_gzip, true));
            return;
        }
        callback(drogon::HttpResponse::newNotFoundResponse());
        return;
    }

    if (const auto index_it = kEmbeddedAssets.find("/index.html"); index_it != kEmbeddedAssets.end())
    {
        callback(BuildEmbeddedAssetResponse(index_it->second, "/index.html", accepts_gzip, true));
        return;
    }

    callback(drogon::HttpResponse::newNotFoundResponse());
}
} // namespace spacestation
