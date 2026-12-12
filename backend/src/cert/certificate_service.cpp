#include "cert/certificate_service.hpp"

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace spacestation::cert
{
namespace
{
template <typename T, auto Deleter>
using OpenSslPtr = std::unique_ptr<T, decltype(Deleter)>;

using BioPtr = OpenSslPtr<BIO, BIO_free>;
using BnPtr = OpenSslPtr<BIGNUM, BN_free>;
using EvpPkeyPtr = OpenSslPtr<EVP_PKEY, EVP_PKEY_free>;
using EvpPkeyCtxPtr = OpenSslPtr<EVP_PKEY_CTX, EVP_PKEY_CTX_free>;
using Pkcs12Ptr = OpenSslPtr<PKCS12, PKCS12_free>;
using X509Ptr = OpenSslPtr<X509, X509_free>;
using X509ReqPtr = OpenSslPtr<X509_REQ, X509_REQ_free>;
using Asn1IntegerPtr = OpenSslPtr<ASN1_INTEGER, ASN1_INTEGER_free>;
using Asn1BitStringPtr = OpenSslPtr<ASN1_BIT_STRING, ASN1_BIT_STRING_free>;
using Asn1TimePtr = OpenSslPtr<ASN1_TIME, ASN1_TIME_free>;
using BasicConstraintsPtr = OpenSslPtr<BASIC_CONSTRAINTS, BASIC_CONSTRAINTS_free>;

void OpenSslFree(void* value)
{
    OPENSSL_free(value);
}

void X509ExtensionStackFree(STACK_OF(X509_EXTENSION)* extensions)
{
    sk_X509_EXTENSION_pop_free(extensions, X509_EXTENSION_free);
}

void X509StackFree(STACK_OF(X509)* certificates)
{
    sk_X509_pop_free(certificates, X509_free);
}

struct SubjectAltNames
{
    std::vector<std::string> dns;
    std::vector<std::string> ips;
    std::vector<std::string> emails;
    std::vector<std::string> uris;
};

std::string StringValue(const nlohmann::json& json, std::string_view key, std::string_view fallback = "")
{
    const auto it = json.find(std::string(key));
    if (it == json.end() || !it->is_string())
    {
        return std::string(fallback);
    }
    return it->get<std::string>();
}

int IntValue(const nlohmann::json& json, std::string_view key, int fallback)
{
    const auto it = json.find(std::string(key));
    if (it == json.end() || !it->is_number_integer())
    {
        return fallback;
    }
    return it->get<int>();
}

bool BoolValue(const nlohmann::json& json, std::string_view key, bool fallback)
{
    const auto it = json.find(std::string(key));
    if (it == json.end() || !it->is_boolean())
    {
        return fallback;
    }
    return it->get<bool>();
}

std::vector<std::string> StringArrayValue(const nlohmann::json& json, std::string_view key)
{
    std::vector<std::string> values;
    const auto it = json.find(std::string(key));
    if (it == json.end() || !it->is_array())
    {
        return values;
    }

    for (const auto& value : *it)
    {
        if (value.is_string() && !value.get<std::string>().empty())
        {
            values.push_back(value.get<std::string>());
        }
    }
    return values;
}

std::string Join(const std::vector<std::string>& values, std::string_view separator)
{
    std::ostringstream output;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (i > 0)
        {
            output << separator;
        }
        output << values[i];
    }
    return output.str();
}

std::string Trim(std::string value)
{
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char c) { return std::isspace(c); });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char c) { return std::isspace(c); }).base();
    if (first >= last)
    {
        return {};
    }
    return std::string(first, last);
}

std::vector<std::string> SplitLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line))
    {
        const auto trimmed = Trim(line);
        if (!trimmed.empty())
        {
            lines.push_back(trimmed);
        }
    }
    return lines;
}

std::string BioToString(BIO* bio)
{
    BUF_MEM* buffer = nullptr;
    BIO_get_mem_ptr(bio, &buffer);
    if (!buffer)
    {
        throw std::runtime_error("无法读取 OpenSSL 内存缓冲区。");
    }
    return std::string(buffer->data, buffer->length);
}

std::string Base64Encode(const std::string& bytes)
{
    if (bytes.empty())
    {
        return {};
    }

    std::string output(4 * ((bytes.size() + 2) / 3), '\0');
    const int length = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(output.data()),
                                       reinterpret_cast<const unsigned char*>(bytes.data()),
                                       static_cast<int>(bytes.size()));
    if (length < 0)
    {
        throw std::runtime_error("P12 Base64 编码失败。");
    }
    output.resize(static_cast<std::size_t>(length));
    return output;
}

std::string Base64Decode(const std::string& base64)
{
    if (base64.empty())
    {
        return {};
    }

    std::string compact;
    compact.reserve(base64.size());
    for (const char c : base64)
    {
        if (!std::isspace(static_cast<unsigned char>(c)))
        {
            compact.push_back(c);
        }
    }

    std::string output(3 * (compact.size() / 4 + 1), '\0');
    const int length = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(output.data()),
                                       reinterpret_cast<const unsigned char*>(compact.data()),
                                       static_cast<int>(compact.size()));
    if (length < 0)
    {
        throw std::runtime_error("P12 Base64 解码失败。");
    }

    std::size_t padding = 0;
    if (!compact.empty() && compact.back() == '=')
    {
        ++padding;
        if (compact.size() > 1 && compact[compact.size() - 2] == '=')
        {
            ++padding;
        }
    }
    output.resize(static_cast<std::size_t>(length) - padding);
    return output;
}

std::string PrivateKeyPem(EVP_PKEY* key)
{
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || PEM_write_bio_PrivateKey(bio.get(), key, nullptr, nullptr, 0, nullptr, nullptr) != 1)
    {
        throw std::runtime_error("私钥导出失败。");
    }
    return BioToString(bio.get());
}

std::string Pkcs12Der(PKCS12* pkcs12)
{
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || i2d_PKCS12_bio(bio.get(), pkcs12) != 1)
    {
        throw std::runtime_error("P12 导出失败。");
    }
    return BioToString(bio.get());
}

std::string OpenSslErrorMessage()
{
    std::string message;
    unsigned long code = 0;
    while ((code = ERR_get_error()) != 0)
    {
        char buffer[256] = {};
        ERR_error_string_n(code, buffer, sizeof(buffer));
        if (!message.empty())
        {
            message += "; ";
        }
        message += buffer;
    }
    return message;
}

const char* Pkcs12Password(const std::string& password)
{
    return password.empty() ? nullptr : password.c_str();
}

bool ParsePkcs12(PKCS12* pkcs12,
                 const std::string& password,
                 EVP_PKEY** private_key,
                 X509** certificate,
                 STACK_OF(X509)** ca_chain)
{
    const auto* password_arg = Pkcs12Password(password);
    if (PKCS12_parse(pkcs12, password_arg, private_key, certificate, ca_chain) == 1)
    {
        return true;
    }
    if (!password.empty())
    {
        return false;
    }

    ERR_clear_error();
    return PKCS12_parse(pkcs12, "", private_key, certificate, ca_chain) == 1;
}

void EnsurePkcs12CanParse(const std::string& der, const std::string& password)
{
    BioPtr bio(BIO_new_mem_buf(der.data(), static_cast<int>(der.size())), BIO_free);
    Pkcs12Ptr pkcs12(d2i_PKCS12_bio(bio.get(), nullptr), PKCS12_free);
    if (!pkcs12)
    {
        throw std::runtime_error("P12 生成后校验失败。");
    }

    EVP_PKEY* raw_private_key = nullptr;
    X509* raw_certificate = nullptr;
    STACK_OF(X509)* raw_ca_chain = nullptr;
    if (!ParsePkcs12(pkcs12.get(), password, &raw_private_key, &raw_certificate, &raw_ca_chain))
    {
        const auto openssl_error = OpenSslErrorMessage();
        throw std::runtime_error(openssl_error.empty() ? "P12 生成后密码校验失败。" : "P12 生成后密码校验失败：" + openssl_error);
    }

    EvpPkeyPtr private_key(raw_private_key, EVP_PKEY_free);
    X509Ptr certificate(raw_certificate, X509_free);
    OpenSslPtr<STACK_OF(X509), X509StackFree> ca_chain(raw_ca_chain, X509StackFree);
}

std::string PublicKeyPem(EVP_PKEY* key)
{
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || PEM_write_bio_PUBKEY(bio.get(), key) != 1)
    {
        throw std::runtime_error("公钥导出失败。");
    }
    return BioToString(bio.get());
}

std::string CertificatePem(X509* certificate)
{
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || PEM_write_bio_X509(bio.get(), certificate) != 1)
    {
        throw std::runtime_error("证书导出失败。");
    }
    return BioToString(bio.get());
}

std::string CsrPem(X509_REQ* request)
{
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || PEM_write_bio_X509_REQ(bio.get(), request) != 1)
    {
        throw std::runtime_error("CSR 导出失败。");
    }
    return BioToString(bio.get());
}

std::string NameToString(X509_NAME* name)
{
    if (!name)
    {
        return {};
    }
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || X509_NAME_print_ex(bio.get(), name, 0, XN_FLAG_RFC2253) < 0)
    {
        throw std::runtime_error("证书名称解析失败。");
    }
    return BioToString(bio.get());
}

std::string NameEntryValue(X509_NAME* name, int nid)
{
    if (!name)
    {
        return {};
    }

    const int index = X509_NAME_get_index_by_NID(name, nid, -1);
    if (index < 0)
    {
        return {};
    }

    X509_NAME_ENTRY* entry = X509_NAME_get_entry(name, index);
    ASN1_STRING* data = entry ? X509_NAME_ENTRY_get_data(entry) : nullptr;
    unsigned char* raw = nullptr;
    const int length = ASN1_STRING_to_UTF8(&raw, data);
    if (length < 0 || !raw)
    {
        return {};
    }
    OpenSslPtr<unsigned char, OpenSslFree> value(raw, OpenSslFree);
    return std::string(reinterpret_cast<const char*>(value.get()), static_cast<std::size_t>(length));
}

nlohmann::json NameToJson(X509_NAME* name)
{
    return {
        {"commonName", NameEntryValue(name, NID_commonName)},
        {"organization", NameEntryValue(name, NID_organizationName)},
        {"organizationalUnit", NameEntryValue(name, NID_organizationalUnitName)},
        {"country", NameEntryValue(name, NID_countryName)},
        {"state", NameEntryValue(name, NID_stateOrProvinceName)},
        {"locality", NameEntryValue(name, NID_localityName)},
        {"email", NameEntryValue(name, NID_pkcs9_emailAddress)},
        {"raw", NameToString(name)},
    };
}

std::string Asn1TimeToString(const ASN1_TIME* time)
{
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || ASN1_TIME_print(bio.get(), time) != 1)
    {
        throw std::runtime_error("证书时间解析失败。");
    }
    return BioToString(bio.get());
}

std::string Asn1TimeToIso(const ASN1_TIME* time)
{
    if (!time) return {};
    std::tm tm_utc{};
    if (ASN1_TIME_to_tm(time, &tm_utc) != 1) return {};
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << (tm_utc.tm_year + 1900) << '-'
        << std::setw(2) << (tm_utc.tm_mon + 1) << '-'
        << std::setw(2) << tm_utc.tm_mday << 'T'
        << std::setw(2) << tm_utc.tm_hour << ':'
        << std::setw(2) << tm_utc.tm_min << ':'
        << std::setw(2) << tm_utc.tm_sec << 'Z';
    return out.str();
}

std::string CertificateFingerprint(X509* certificate, const EVP_MD* md)
{
    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned int len = 0;
    if (!certificate || X509_digest(certificate, md, digest.data(), &len) != 1) return {};
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(len * 3);
    for (unsigned int i = 0; i < len; ++i)
    {
        if (i > 0) out.push_back(':');
        out.push_back(hex[digest[i] >> 4]);
        out.push_back(hex[digest[i] & 0x0f]);
    }
    return out;
}

const EVP_MD* SignDigestForKey(EVP_PKEY* key)
{
    if (!key) return EVP_sha256();
    const int id = EVP_PKEY_base_id(key);
    if (id == EVP_PKEY_ED25519 || id == EVP_PKEY_ED448) return nullptr;
    return EVP_sha256();
}

std::string Asn1IntegerToDecimal(const ASN1_INTEGER* integer)
{
    BnPtr number(ASN1_INTEGER_to_BN(integer, nullptr), BN_free);
    if (!number)
    {
        return {};
    }
    char* raw = BN_bn2dec(number.get());
    if (!raw)
    {
        return {};
    }
    OpenSslPtr<char, OpenSslFree> value(raw, OpenSslFree);
    return value.get();
}

std::string Asn1IntegerToHex(const ASN1_INTEGER* integer)
{
    BnPtr number(ASN1_INTEGER_to_BN(integer, nullptr), BN_free);
    if (!number)
    {
        return {};
    }
    char* raw = BN_bn2hex(number.get());
    if (!raw)
    {
        return {};
    }
    OpenSslPtr<char, OpenSslFree> value(raw, OpenSslFree);
    return value.get();
}

std::string ExtensionToString(X509_EXTENSION* extension)
{
    BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
    if (!bio || X509V3_EXT_print(bio.get(), extension, 0, 0) != 1)
    {
        ASN1_STRING* data = X509_EXTENSION_get_data(extension);
        if (!bio || ASN1_STRING_print(bio.get(), data) != 1)
        {
            return {};
        }
    }
    return BioToString(bio.get());
}

std::string ExtensionValueByNid(X509* certificate, int nid)
{
    const int index = X509_get_ext_by_NID(certificate, nid, -1);
    if (index < 0)
    {
        return {};
    }
    X509_EXTENSION* extension = X509_get_ext(certificate, index);
    return extension ? ExtensionToString(extension) : "";
}

nlohmann::json EmptySanJson()
{
    return {
        {"dns", nlohmann::json::array()},
        {"ips", nlohmann::json::array()},
        {"emails", nlohmann::json::array()},
        {"uris", nlohmann::json::array()},
    };
}

void AppendGeneralNamesToJson(GENERAL_NAMES* names, nlohmann::json& san)
{
    if (!names)
    {
        return;
    }

    const int count = sk_GENERAL_NAME_num(names);
    for (int i = 0; i < count; ++i)
    {
        const GENERAL_NAME* name = sk_GENERAL_NAME_value(names, i);
        if (!name)
        {
            continue;
        }

        if (name->type == GEN_DNS || name->type == GEN_EMAIL || name->type == GEN_URI)
        {
            const ASN1_IA5STRING* data = name->d.ia5;
            const auto* raw = ASN1_STRING_get0_data(data);
            const auto len = ASN1_STRING_length(data);
            const std::string value = (raw && len > 0)
                                          ? std::string(reinterpret_cast<const char*>(raw), static_cast<std::size_t>(len))
                                          : std::string{};
            if (name->type == GEN_DNS)
            {
                san["dns"].push_back(value);
            }
            else if (name->type == GEN_EMAIL)
            {
                san["emails"].push_back(value);
            }
            else
            {
                san["uris"].push_back(value);
            }
            continue;
        }

        if (name->type == GEN_IPADD)
        {
            const unsigned char* data = ASN1_STRING_get0_data(name->d.iPAddress);
            const int length = ASN1_STRING_length(name->d.iPAddress);
            BioPtr bio(BIO_new(BIO_s_mem()), BIO_free);
            if (bio && length == 4)
            {
                BIO_printf(bio.get(), "%u.%u.%u.%u", data[0], data[1], data[2], data[3]);
                san["ips"].push_back(BioToString(bio.get()));
            }
            else if (bio && length == 16)
            {
                for (int part = 0; part < 8; ++part)
                {
                    if (part > 0)
                    {
                        BIO_puts(bio.get(), ":");
                    }
                    BIO_printf(bio.get(), "%x", (data[part * 2] << 8) | data[part * 2 + 1]);
                }
                san["ips"].push_back(BioToString(bio.get()));
            }
        }
    }
}

nlohmann::json ParseSubjectAltNames(X509* certificate)
{
    nlohmann::json san = EmptySanJson();

    OpenSslPtr<GENERAL_NAMES, GENERAL_NAMES_free> names(
        static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(certificate, NID_subject_alt_name, nullptr, nullptr)),
        GENERAL_NAMES_free);
    AppendGeneralNamesToJson(names.get(), san);
    return san;
}

X509_EXTENSION* ExtensionByNid(const STACK_OF(X509_EXTENSION)* extensions, int nid)
{
    if (!extensions)
    {
        return nullptr;
    }

    for (int i = 0; i < sk_X509_EXTENSION_num(extensions); ++i)
    {
        X509_EXTENSION* extension = sk_X509_EXTENSION_value(extensions, i);
        const ASN1_OBJECT* object = extension ? X509_EXTENSION_get_object(extension) : nullptr;
        if (object && OBJ_obj2nid(object) == nid)
        {
            return extension;
        }
    }
    return nullptr;
}

std::string CsrExtensionValueByNid(const STACK_OF(X509_EXTENSION)* extensions, int nid)
{
    X509_EXTENSION* extension = ExtensionByNid(extensions, nid);
    return extension ? ExtensionToString(extension) : "";
}

nlohmann::json ParseSubjectAltNamesFromExtension(X509_EXTENSION* extension)
{
    nlohmann::json san = EmptySanJson();
    if (!extension)
    {
        return san;
    }

    OpenSslPtr<GENERAL_NAMES, GENERAL_NAMES_free> names(
        static_cast<GENERAL_NAMES*>(X509V3_EXT_d2i(extension)),
        GENERAL_NAMES_free);
    AppendGeneralNamesToJson(names.get(), san);
    return san;
}

std::vector<std::string> ParseKeyUsageValues(X509_EXTENSION* extension)
{
    std::vector<std::string> values;
    if (!extension)
    {
        return values;
    }

    if (X509_EXTENSION_get_critical(extension))
    {
        values.push_back("critical");
    }

    OpenSslPtr<ASN1_BIT_STRING, ASN1_BIT_STRING_free> usage(
        static_cast<ASN1_BIT_STRING*>(X509V3_EXT_d2i(extension)),
        ASN1_BIT_STRING_free);
    if (!usage)
    {
        return values;
    }

    const std::vector<std::pair<int, std::string>> known_usages = {
        {0, "digitalSignature"},
        {2, "keyEncipherment"},
        {3, "dataEncipherment"},
        {4, "keyAgreement"},
        {5, "keyCertSign"},
        {6, "cRLSign"},
    };
    for (const auto& [bit, value] : known_usages)
    {
        if (ASN1_BIT_STRING_get_bit(usage.get(), bit))
        {
            values.push_back(value);
        }
    }
    return values;
}

std::vector<std::string> ParseExtendedKeyUsageValues(X509_EXTENSION* extension)
{
    std::vector<std::string> values;
    if (!extension)
    {
        return values;
    }

    OpenSslPtr<EXTENDED_KEY_USAGE, EXTENDED_KEY_USAGE_free> usages(
        static_cast<EXTENDED_KEY_USAGE*>(X509V3_EXT_d2i(extension)),
        EXTENDED_KEY_USAGE_free);
    if (!usages)
    {
        return values;
    }

    for (int i = 0; i < sk_ASN1_OBJECT_num(usages.get()); ++i)
    {
        const ASN1_OBJECT* object = sk_ASN1_OBJECT_value(usages.get(), i);
        const int nid = object ? OBJ_obj2nid(object) : NID_undef;
        if (nid == NID_server_auth)
        {
            values.push_back("serverAuth");
        }
        else if (nid == NID_client_auth)
        {
            values.push_back("clientAuth");
        }
        else if (nid == NID_code_sign)
        {
            values.push_back("codeSigning");
        }
        else if (nid == NID_email_protect)
        {
            values.push_back("emailProtection");
        }
        else if (nid == NID_time_stamp)
        {
            values.push_back("timeStamping");
        }
        else if (nid == NID_OCSP_sign)
        {
            values.push_back("OCSPSigning");
        }
    }
    return values;
}

std::string PublicKeyAlgorithm(EVP_PKEY* key)
{
    if (!key)
    {
        return {};
    }
    const int type = EVP_PKEY_base_id(key);
    const char* name = OBJ_nid2sn(type);
    return name ? name : "unknown";
}

int PublicKeyBits(EVP_PKEY* key)
{
    return key ? EVP_PKEY_bits(key) : 0;
}

nlohmann::json CertificateToJson(X509* certificate)
{
    EvpPkeyPtr public_key(X509_get_pubkey(certificate), EVP_PKEY_free);

    const auto serial = X509_get_serialNumber(certificate);
    const auto subject = NameToJson(X509_get_subject_name(certificate));
    const auto issuer = NameToJson(X509_get_issuer_name(certificate));
    const auto basic_constraints = ExtensionValueByNid(certificate, NID_basic_constraints);
    const auto key_usage = ExtensionValueByNid(certificate, NID_key_usage);
    const auto extended_key_usage = ExtensionValueByNid(certificate, NID_ext_key_usage);
    const auto san = ParseSubjectAltNames(certificate);
    const bool names_match = X509_NAME_cmp(X509_get_subject_name(certificate), X509_get_issuer_name(certificate)) == 0;
    const bool self_signed = names_match && public_key && X509_verify(certificate, public_key.get()) == 1;
    ERR_clear_error();
    const bool is_ca = basic_constraints.find("CA:TRUE") != std::string::npos;
    const int signature_nid = X509_get_signature_nid(certificate);
    const char* signature_name = OBJ_nid2ln(signature_nid);

    const ASN1_TIME* not_before = X509_get0_notBefore(certificate);
    const ASN1_TIME* not_after = X509_get0_notAfter(certificate);
    int diff_days = 0;
    int diff_secs = 0;
    const bool has_diff = ASN1_TIME_diff(&diff_days, &diff_secs, nullptr, not_after) == 1;
    const int days_remaining = has_diff ? diff_days : 0;
    std::string status = "valid";
    if (X509_cmp_current_time(not_before) > 0) status = "notYetValid";
    else if (X509_cmp_current_time(not_after) < 0) status = "expired";
    else if (has_diff && days_remaining <= 30) status = "expiringSoon";

    return {
        {"version", X509_get_version(certificate) + 1},
        {"serialNumber", Asn1IntegerToDecimal(serial)},
        {"serialNumberHex", Asn1IntegerToHex(serial)},
        {"subject", subject},
        {"issuer", issuer},
        {"validFrom", Asn1TimeToString(not_before)},
        {"validTo", Asn1TimeToString(not_after)},
        {"validFromIso", Asn1TimeToIso(not_before)},
        {"validToIso", Asn1TimeToIso(not_after)},
        {"daysRemaining", days_remaining},
        {"status", status},
        {"sha256Fingerprint", CertificateFingerprint(certificate, EVP_sha256())},
        {"sha1Fingerprint", CertificateFingerprint(certificate, EVP_sha1())},
        {"signatureAlgorithm", signature_name ? signature_name : ""},
        {"publicKeyAlgorithm", PublicKeyAlgorithm(public_key.get())},
        {"publicKeyBits", PublicKeyBits(public_key.get())},
        {"isCa", is_ca},
        {"selfSigned", self_signed},
        {"san", san},
        {"basicConstraints", basic_constraints},
        {"keyUsage", key_usage},
        {"extendedKeyUsage", extended_key_usage},
        {"pem", CertificatePem(certificate)},
    };
}

EvpPkeyPtr ReadPrivateKey(const std::string& pem,
                          std::string_view label = "私钥",
                          const std::string& password = {})
{
    BioPtr bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
    void* pass_userdata = password.empty() ? nullptr : const_cast<char*>(password.c_str());
    EvpPkeyPtr key(PEM_read_bio_PrivateKey(bio.get(), nullptr, nullptr, pass_userdata), EVP_PKEY_free);
    if (!key)
    {
        ERR_clear_error();
        throw std::runtime_error(std::string(label) + (password.empty() ? "解析失败（如私钥有密码保护请填写密码）。" : "解析失败或私钥密码错误。"));
    }
    return key;
}

X509Ptr ReadCertificate(const std::string& pem, std::string_view label = "证书")
{
    BioPtr bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
    X509Ptr certificate(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), X509_free);
    if (!certificate)
    {
        ERR_clear_error();
        throw std::runtime_error(std::string(label) + "解析失败。");
    }
    return certificate;
}

std::vector<X509Ptr> ReadCertificatesFlexible(const std::string& pem, const std::string& der_base64)
{
    std::vector<X509Ptr> result;
    if (!pem.empty())
    {
        BioPtr bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
        while (bio)
        {
            X509* raw = PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr);
            if (!raw) break;
            result.emplace_back(raw, X509_free);
        }
        ERR_clear_error();
    }
    if (result.empty() && !der_base64.empty())
    {
        const auto der = Base64Decode(der_base64);
        const unsigned char* p = reinterpret_cast<const unsigned char*>(der.data());
        X509* raw = d2i_X509(nullptr, &p, static_cast<long>(der.size()));
        if (raw)
        {
            result.emplace_back(raw, X509_free);
        }
        else
        {
            ERR_clear_error();
        }
    }
    if (result.empty())
    {
        throw std::runtime_error("证书解析失败，请确认内容是有效的 PEM 或 DER 格式 X.509 证书。");
    }
    return result;
}

X509ReqPtr ReadCsr(const std::string& pem)
{
    BioPtr bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
    X509ReqPtr request(PEM_read_bio_X509_REQ(bio.get(), nullptr, nullptr, nullptr), X509_REQ_free);
    if (!request)
    {
        throw std::runtime_error("CSR 解析失败。");
    }
    return request;
}

OpenSslPtr<STACK_OF(X509), X509StackFree> ReadCertificateChain(const std::string& pem)
{
    OpenSslPtr<STACK_OF(X509), X509StackFree> certificates(nullptr, X509StackFree);
    if (pem.empty())
    {
        return certificates;
    }

    BioPtr bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
    certificates.reset(sk_X509_new_null());
    if (!bio || !certificates)
    {
        throw std::runtime_error("CA 链证书集合创建失败。");
    }

    while (true)
    {
        X509* raw_certificate = PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr);
        if (!raw_certificate)
        {
            break;
        }
        X509Ptr certificate(raw_certificate, X509_free);
        if (sk_X509_push(certificates.get(), certificate.get()) <= 0)
        {
            throw std::runtime_error("CA 链证书写入失败。");
        }
        certificate.release();
    }

    if (sk_X509_num(certificates.get()) == 0)
    {
        throw std::runtime_error("CA 链证书解析失败。");
    }
    return certificates;
}

void EnsureCertificateValidity(X509* certificate, std::string_view label)
{
    if (X509_cmp_current_time(X509_get0_notBefore(certificate)) > 0)
    {
        throw std::runtime_error(std::string(label) + "尚未生效。");
    }
    if (X509_cmp_current_time(X509_get0_notAfter(certificate)) < 0)
    {
        throw std::runtime_error(std::string(label) + "已经过期。");
    }
}

void EnsureCaCertificate(X509* certificate)
{
    int basic_constraints_critical = -1;
    BasicConstraintsPtr basic_constraints(
        static_cast<BASIC_CONSTRAINTS*>(
            X509_get_ext_d2i(certificate, NID_basic_constraints, &basic_constraints_critical, nullptr)),
        BASIC_CONSTRAINTS_free);
    if (!basic_constraints || basic_constraints->ca == 0)
    {
        throw std::runtime_error("签发者证书不是有效的 CA 证书（缺少 CA:TRUE）。");
    }

    int critical = -1;
    Asn1BitStringPtr key_usage(
        static_cast<ASN1_BIT_STRING*>(X509_get_ext_d2i(certificate, NID_key_usage, &critical, nullptr)),
        ASN1_BIT_STRING_free);
    if (!key_usage && critical != -1)
    {
        throw std::runtime_error("签发者证书的 Key Usage 扩展无效。");
    }
    if (key_usage && ASN1_BIT_STRING_get_bit(key_usage.get(), 5) != 1)
    {
        throw std::runtime_error("签发者证书缺少 keyCertSign 用途。");
    }
}

bool IsSignedBy(X509* certificate, X509* issuer)
{
    if (X509_NAME_cmp(X509_get_issuer_name(certificate), X509_get_subject_name(issuer)) != 0)
    {
        return false;
    }
    EvpPkeyPtr issuer_public_key(X509_get_pubkey(issuer), EVP_PKEY_free);
    const bool valid = issuer_public_key && X509_verify(certificate, issuer_public_key.get()) == 1;
    ERR_clear_error();
    return valid;
}

bool IsCryptographicallySelfSigned(X509* certificate)
{
    return IsSignedBy(certificate, certificate);
}

bool HasCompleteCertificatePath(X509* certificate,
                                STACK_OF(X509)* ca_chain,
                                std::vector<bool>& used_certificates)
{
    const int count = sk_X509_num(ca_chain);
    for (int i = 0; i < count; ++i)
    {
        if (used_certificates[static_cast<std::size_t>(i)])
        {
            continue;
        }
        X509* issuer = sk_X509_value(ca_chain, i);
        if (!issuer || !IsSignedBy(certificate, issuer))
        {
            continue;
        }

        EnsureCertificateValidity(issuer, "CA 证书");
        EnsureCaCertificate(issuer);
        if (IsCryptographicallySelfSigned(issuer))
        {
            return true;
        }

        used_certificates[static_cast<std::size_t>(i)] = true;
        if (HasCompleteCertificatePath(issuer, ca_chain, used_certificates))
        {
            return true;
        }
        used_certificates[static_cast<std::size_t>(i)] = false;
    }
    return false;
}

void EnsureCompleteCertificateChain(X509* certificate, STACK_OF(X509)* ca_chain)
{
    if (!ca_chain || sk_X509_num(ca_chain) == 0)
    {
        return;
    }

    EnsureCertificateValidity(certificate, "证书");
    std::vector<bool> used_certificates(static_cast<std::size_t>(sk_X509_num(ca_chain)), false);
    if (!HasCompleteCertificatePath(certificate, ca_chain, used_certificates))
    {
        throw std::runtime_error("证书无法通过提供的完整 CA 链校验，请检查签发证书和 CA 链是否配套。");
    }
}

EvpPkeyPtr GenerateKey(const nlohmann::json& request)
{
    const auto algorithm = StringValue(request, "keyAlgorithm", "rsa");
    if (algorithm == "ed25519")
    {
        EvpPkeyCtxPtr key_context(EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr), EVP_PKEY_CTX_free);
        EVP_PKEY* raw_key = nullptr;
        if (!key_context || EVP_PKEY_keygen_init(key_context.get()) != 1 || EVP_PKEY_keygen(key_context.get(), &raw_key) != 1)
        {
            throw std::runtime_error("Ed25519 密钥生成失败。");
        }
        return EvpPkeyPtr(raw_key, EVP_PKEY_free);
    }
    if (algorithm == "ec")
    {
        const auto curve = StringValue(request, "ecCurve", "prime256v1");
        const int nid = OBJ_txt2nid(curve.c_str());
        if (nid == NID_undef)
        {
            throw std::runtime_error("不支持的 EC 曲线。");
        }

        EvpPkeyCtxPtr params_context(EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr), EVP_PKEY_CTX_free);
        EVP_PKEY* raw_params = nullptr;
        if (!params_context || EVP_PKEY_paramgen_init(params_context.get()) != 1 ||
            EVP_PKEY_CTX_set_ec_paramgen_curve_nid(params_context.get(), nid) != 1 ||
            EVP_PKEY_paramgen(params_context.get(), &raw_params) != 1)
        {
            throw std::runtime_error("EC 曲线参数生成失败。");
        }

        EvpPkeyPtr params(raw_params, EVP_PKEY_free);
        EvpPkeyCtxPtr key_context(EVP_PKEY_CTX_new(params.get(), nullptr), EVP_PKEY_CTX_free);
        EVP_PKEY* raw_key = nullptr;
        if (!key_context || EVP_PKEY_keygen_init(key_context.get()) != 1 || EVP_PKEY_keygen(key_context.get(), &raw_key) != 1)
        {
            throw std::runtime_error("EC 密钥生成失败。");
        }
        return EvpPkeyPtr(raw_key, EVP_PKEY_free);
    }

    const auto bits = std::clamp(IntValue(request, "keyBits", 2048), 2048, 8192);
    EvpPkeyCtxPtr key_context(EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr), EVP_PKEY_CTX_free);
    EVP_PKEY* raw_key = nullptr;
    if (!key_context || EVP_PKEY_keygen_init(key_context.get()) != 1 ||
        EVP_PKEY_CTX_set_rsa_keygen_bits(key_context.get(), bits) != 1 ||
        EVP_PKEY_keygen(key_context.get(), &raw_key) != 1)
    {
        throw std::runtime_error("RSA 密钥生成失败。");
    }
    return EvpPkeyPtr(raw_key, EVP_PKEY_free);
}

void AddNameEntry(X509_NAME* name, const char* field, const std::string& value)
{
    if (value.empty())
    {
        return;
    }
    if (X509_NAME_add_entry_by_txt(name,
                                   field,
                                   MBSTRING_UTF8,
                                   reinterpret_cast<const unsigned char*>(value.c_str()),
                                   -1,
                                   -1,
                                   0) != 1)
    {
        throw std::runtime_error("证书主题字段写入失败。");
    }
}

OpenSslPtr<X509_NAME, X509_NAME_free> BuildSubjectName(const nlohmann::json& subject)
{
    OpenSslPtr<X509_NAME, X509_NAME_free> name(X509_NAME_new(), X509_NAME_free);
    if (!name)
    {
        throw std::runtime_error("证书主题创建失败。");
    }
    AddNameEntry(name.get(), "C", StringValue(subject, "country"));
    AddNameEntry(name.get(), "ST", StringValue(subject, "state"));
    AddNameEntry(name.get(), "L", StringValue(subject, "locality"));
    AddNameEntry(name.get(), "O", StringValue(subject, "organization"));
    AddNameEntry(name.get(), "OU", StringValue(subject, "organizationalUnit"));
    AddNameEntry(name.get(), "CN", StringValue(subject, "commonName", "space-station.local"));
    AddNameEntry(name.get(), "emailAddress", StringValue(subject, "email"));
    return name;
}

SubjectAltNames ParseSans(const nlohmann::json& request)
{
    const auto san = request.value("san", nlohmann::json::object());
    return {
        StringArrayValue(san, "dns"),
        StringArrayValue(san, "ips"),
        StringArrayValue(san, "emails"),
        StringArrayValue(san, "uris"),
    };
}

std::string BuildSanExtensionValue(const SubjectAltNames& san)
{
    std::vector<std::string> parts;
    for (const auto& value : san.dns)
    {
        parts.push_back("DNS:" + value);
    }
    for (const auto& value : san.ips)
    {
        parts.push_back("IP:" + value);
    }
    for (const auto& value : san.emails)
    {
        parts.push_back("email:" + value);
    }
    for (const auto& value : san.uris)
    {
        parts.push_back("URI:" + value);
    }
    return Join(parts, ",");
}

void AddExtension(X509* certificate, X509* issuer, X509_REQ* csr, int nid, const std::string& value)
{
    if (value.empty())
    {
        return;
    }

    X509V3_CTX context;
    X509V3_set_ctx(&context, issuer, certificate, csr, nullptr, 0);
    X509_EXTENSION* raw_extension = X509V3_EXT_conf_nid(nullptr, &context, nid, value.c_str());
    OpenSslPtr<X509_EXTENSION, X509_EXTENSION_free> extension(raw_extension, X509_EXTENSION_free);
    if (!extension || X509_add_ext(certificate, extension.get(), -1) != 1)
    {
        throw std::runtime_error("证书扩展写入失败。");
    }
}

std::string BuildKeyUsage(bool is_ca, const nlohmann::json& request)
{
    const auto requested = StringArrayValue(request, "keyUsage");
    if (!requested.empty())
    {
        return Join(requested, ",");
    }
    if (is_ca)
    {
        return "critical,keyCertSign,cRLSign";
    }
    return "critical,digitalSignature,keyEncipherment";
}

std::string BuildExtendedKeyUsage(const nlohmann::json& request)
{
    return Join(StringArrayValue(request, "extendedKeyUsage"), ",");
}

void AddCsrExtension(STACK_OF(X509_EXTENSION)* extensions, X509_REQ* request, int nid, const std::string& value)
{
    if (value.empty())
    {
        return;
    }

    X509V3_CTX context;
    X509V3_set_ctx(&context, nullptr, nullptr, request, nullptr, 0);
    X509_EXTENSION* raw_extension = X509V3_EXT_conf_nid(nullptr, &context, nid, value.c_str());
    OpenSslPtr<X509_EXTENSION, X509_EXTENSION_free> extension(raw_extension, X509_EXTENSION_free);
    if (!extension || sk_X509_EXTENSION_push(extensions, extension.get()) <= 0)
    {
        throw std::runtime_error("CSR 扩展写入失败。");
    }
    extension.release();
}

void AddCsrExtensionRequest(X509_REQ* request, const nlohmann::json& source)
{
    OpenSslPtr<STACK_OF(X509_EXTENSION), X509ExtensionStackFree> extensions(
        sk_X509_EXTENSION_new_null(),
        X509ExtensionStackFree);
    if (!extensions)
    {
        throw std::runtime_error("CSR 扩展集合创建失败。");
    }

    AddCsrExtension(extensions.get(), request, NID_key_usage, BuildKeyUsage(BoolValue(source, "isCa", false), source));
    AddCsrExtension(extensions.get(), request, NID_ext_key_usage, BuildExtendedKeyUsage(source));
    AddCsrExtension(extensions.get(), request, NID_subject_alt_name, BuildSanExtensionValue(ParseSans(source)));

    if (sk_X509_EXTENSION_num(extensions.get()) > 0 && X509_REQ_add_extensions(request, extensions.get()) != 1)
    {
        throw std::runtime_error("CSR 扩展请求写入失败。");
    }
}

void SetSerialNumber(X509* certificate, const nlohmann::json& request)
{
    const auto serial_text = StringValue(request, "serialNumber");
    Asn1IntegerPtr serial(ASN1_INTEGER_new(), ASN1_INTEGER_free);
    if (!serial)
    {
        throw std::runtime_error("证书序列号创建失败。");
    }

    if (!serial_text.empty())
    {
        const bool all_digits = std::all_of(serial_text.begin(), serial_text.end(), [](unsigned char ch) {
            return std::isdigit(ch) != 0;
        });
        if (!all_digits)
        {
            throw std::runtime_error("序列号必须是正十进制整数。");
        }
        BnPtr number(nullptr, BN_free);
        BIGNUM* raw_number = nullptr;
        if (BN_dec2bn(&raw_number, serial_text.c_str()) == 0)
        {
            throw std::runtime_error("序列号必须是正十进制整数。");
        }
        number.reset(raw_number);
        if (BN_is_zero(number.get()) || BN_is_negative(number.get()))
        {
            throw std::runtime_error("序列号必须是正十进制整数。");
        }
        if (BN_to_ASN1_INTEGER(number.get(), serial.get()) == nullptr)
        {
            throw std::runtime_error("序列号写入失败。");
        }
    }
    else
    {
        unsigned char bytes[16] = {};
        if (RAND_bytes(bytes, sizeof(bytes)) != 1)
        {
            throw std::runtime_error("随机序列号生成失败。");
        }
        bytes[0] &= 0x7F;
        BnPtr number(BN_bin2bn(bytes, sizeof(bytes), nullptr), BN_free);
        if (!number || BN_to_ASN1_INTEGER(number.get(), serial.get()) == nullptr)
        {
            throw std::runtime_error("随机序列号写入失败。");
        }
    }

    if (X509_set_serialNumber(certificate, serial.get()) != 1)
    {
        throw std::runtime_error("证书序列号设置失败。");
    }
}

void SetValidity(X509* certificate, int days, bool is_ca)
{
    const auto safe_days = std::clamp(days, 1, is_ca ? 36500 : 3650);
    if (X509_gmtime_adj(X509_getm_notBefore(certificate), 0) == nullptr ||
        X509_time_adj_ex(X509_getm_notAfter(certificate), safe_days, 0, nullptr) == nullptr)
    {
        throw std::runtime_error("证书有效期设置失败。");
    }
}

nlohmann::json SubjectFromRequest(const nlohmann::json& request)
{
    const auto subject = request.value("subject", nlohmann::json::object());
    return subject.is_object() ? subject : nlohmann::json::object();
}

X509ReqPtr BuildCsr(EVP_PKEY* key, const nlohmann::json& source)
{
    X509ReqPtr request(X509_REQ_new(), X509_REQ_free);
    if (!request || X509_REQ_set_version(request.get(), 0L) != 1)
    {
        throw std::runtime_error("CSR 创建失败。");
    }

    const auto subject_json = SubjectFromRequest(source);
    auto subject = BuildSubjectName(subject_json);
    if (X509_REQ_set_subject_name(request.get(), subject.get()) != 1 || X509_REQ_set_pubkey(request.get(), key) != 1)
    {
        throw std::runtime_error("CSR 主题或公钥写入失败。");
    }

    AddCsrExtensionRequest(request.get(), source);

    if (X509_REQ_sign(request.get(), key, SignDigestForKey(key)) <= 0)
    {
        throw std::runtime_error("CSR 签名失败。");
    }
    return request;
}

X509Ptr BuildCertificate(EVP_PKEY* subject_key,
                         X509_NAME* subject,
                         X509* issuer_certificate,
                         EVP_PKEY* issuer_key,
                         X509_REQ* csr,
                         const nlohmann::json& request,
                         bool is_ca)
{
    X509Ptr certificate(X509_new(), X509_free);
    if (!certificate || X509_set_version(certificate.get(), 2L) != 1)
    {
        throw std::runtime_error("证书创建失败。");
    }

    SetSerialNumber(certificate.get(), request);
    SetValidity(certificate.get(), IntValue(request, "validDays", is_ca ? 3650 : 825), is_ca);

    if (X509_set_subject_name(certificate.get(), subject) != 1)
    {
        throw std::runtime_error("证书主题设置失败。");
    }

    X509_NAME* issuer_name = issuer_certificate ? X509_get_subject_name(issuer_certificate) : subject;
    if (X509_set_issuer_name(certificate.get(), issuer_name) != 1 || X509_set_pubkey(certificate.get(), subject_key) != 1)
    {
        throw std::runtime_error("证书签发者或公钥设置失败。");
    }

    std::string bc_value = is_ca ? "critical,CA:TRUE" : "critical,CA:FALSE";
    if (is_ca && request.contains("pathLen") && request["pathLen"].is_number_integer())
    {
        const int path_len = std::max(0, request["pathLen"].get<int>());
        bc_value += ",pathlen:" + std::to_string(path_len);
    }
    AddExtension(certificate.get(), issuer_certificate, csr, NID_basic_constraints, bc_value);
    AddExtension(certificate.get(), issuer_certificate, csr, NID_key_usage, BuildKeyUsage(is_ca, request));
    AddExtension(certificate.get(), issuer_certificate, csr, NID_ext_key_usage, BuildExtendedKeyUsage(request));
    AddExtension(certificate.get(), issuer_certificate, csr, NID_subject_alt_name, BuildSanExtensionValue(ParseSans(request)));
    X509* extension_issuer = issuer_certificate ? issuer_certificate : certificate.get();
    AddExtension(certificate.get(), extension_issuer, csr, NID_subject_key_identifier, "hash");
    AddExtension(certificate.get(), extension_issuer, csr, NID_authority_key_identifier, "keyid,issuer");

    if (X509_sign(certificate.get(), issuer_key, SignDigestForKey(issuer_key)) <= 0)
    {
        throw std::runtime_error("证书签名失败。");
    }
    return certificate;
}

nlohmann::json ErrorJson(const std::exception& error)
{
    return {
        {"ok", false},
        {"error", error.what()},
    };
}

} // namespace

nlohmann::json GenerateCertificateBundle(const nlohmann::json& request)
{
    try
    {
        auto key = GenerateKey(request);
        const auto subject_json = SubjectFromRequest(request);
        auto csr = BuildCsr(key.get(), request);
        const bool is_ca = BoolValue(request, "isCa", false);

        auto subject = BuildSubjectName(subject_json);
        auto certificate = BuildCertificate(key.get(), subject.get(), nullptr, key.get(), nullptr, request, is_ca);

        return {
            {"ok", true},
            {"privateKeyPem", PrivateKeyPem(key.get())},
            {"publicKeyPem", PublicKeyPem(key.get())},
            {"csrPem", CsrPem(csr.get())},
            {"certificatePem", CertificatePem(certificate.get())},
            {"summary", CertificateToJson(certificate.get())},
        };
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}

nlohmann::json SignCertificateRequest(const nlohmann::json& request)
{
    try
    {
        const auto ca_certificate_pem = StringValue(request, "caCertificatePem");
        const auto ca_private_key_pem = StringValue(request, "caPrivateKeyPem");
        const auto ca_private_key_password = StringValue(request, "caPrivateKeyPassword");
        const auto csr_pem = StringValue(request, "csrPem");
        const bool is_ca = BoolValue(request, "isCa", false);
        if (ca_certificate_pem.empty() || ca_private_key_pem.empty() || csr_pem.empty())
        {
            throw std::runtime_error("请提供 CA 证书、CA 私钥和 CSR。");
        }

        auto ca_certificate = ReadCertificate(ca_certificate_pem, "CA 证书");
        auto ca_private_key = ReadPrivateKey(ca_private_key_pem, "CA 私钥", ca_private_key_password);
        auto csr = ReadCsr(csr_pem);
        if (X509_check_private_key(ca_certificate.get(), ca_private_key.get()) != 1)
        {
            ERR_clear_error();
            throw std::runtime_error("CA 证书与 CA 私钥不匹配。");
        }
        EnsureCertificateValidity(ca_certificate.get(), "CA 证书");
        EnsureCaCertificate(ca_certificate.get());
        EvpPkeyPtr subject_key(X509_REQ_get_pubkey(csr.get()), EVP_PKEY_free);
        if (!subject_key)
        {
            throw std::runtime_error("CSR 公钥读取失败。");
        }
        if (X509_REQ_verify(csr.get(), subject_key.get()) != 1)
        {
            throw std::runtime_error("CSR 自签名校验失败。");
        }

        X509_NAME* subject = X509_REQ_get_subject_name(csr.get());
        auto certificate =
            BuildCertificate(subject_key.get(), subject, ca_certificate.get(), ca_private_key.get(), csr.get(), request, is_ca);
        EvpPkeyPtr ca_public_key(X509_get_pubkey(ca_certificate.get()), EVP_PKEY_free);
        if (!ca_public_key || X509_verify(certificate.get(), ca_public_key.get()) != 1)
        {
            ERR_clear_error();
            throw std::runtime_error("签发后的证书无法通过 CA 公钥校验。");
        }

        const auto signed_pem = CertificatePem(certificate.get());
        const auto fullchain_pem = signed_pem + "\n" + Trim(ca_certificate_pem) + "\n";

        return {
            {"ok", true},
            {"certificatePem", signed_pem},
            {"fullchainPem", fullchain_pem},
            {"summary", CertificateToJson(certificate.get())},
        };
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}

nlohmann::json ParseCertificate(const nlohmann::json& request)
{
    try
    {
        const auto certificate_pem = StringValue(request, "certificatePem");
        const auto certificate_base64 = StringValue(request, "certificateBase64");
        if (certificate_pem.empty() && certificate_base64.empty())
        {
            throw std::runtime_error("请提供证书 PEM 或 DER 文件。");
        }

        auto certificates = ReadCertificatesFlexible(certificate_pem, certificate_base64);
        auto result = CertificateToJson(certificates.front().get());
        nlohmann::json chain = nlohmann::json::array();
        for (const auto& cert : certificates)
        {
            chain.push_back(CertificateToJson(cert.get()));
        }
        result["certificates"] = std::move(chain);
        result["chainCount"] = certificates.size();
        result["ok"] = true;
        return result;
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}

nlohmann::json ParseCsr(const nlohmann::json& request)
{
    try
    {
        const auto csr_pem = StringValue(request, "csrPem");
        if (csr_pem.empty())
        {
            throw std::runtime_error("请提供 CSR PEM。");
        }

        auto csr = ReadCsr(csr_pem);
        EvpPkeyPtr public_key(X509_REQ_get_pubkey(csr.get()), EVP_PKEY_free);
        if (!public_key)
        {
            throw std::runtime_error("CSR 公钥读取失败。");
        }

        OpenSslPtr<STACK_OF(X509_EXTENSION), X509ExtensionStackFree> extensions(
            X509_REQ_get_extensions(csr.get()),
            X509ExtensionStackFree);
        X509_EXTENSION* san_extension = ExtensionByNid(extensions.get(), NID_subject_alt_name);
        X509_EXTENSION* key_usage_extension = ExtensionByNid(extensions.get(), NID_key_usage);
        X509_EXTENSION* extended_key_usage_extension = ExtensionByNid(extensions.get(), NID_ext_key_usage);
        const int signature_nid = X509_REQ_get_signature_nid(csr.get());
        const char* signature_name = OBJ_nid2ln(signature_nid);

        return {
            {"ok", true},
            {"subject", NameToJson(X509_REQ_get_subject_name(csr.get()))},
            {"publicKeyAlgorithm", PublicKeyAlgorithm(public_key.get())},
            {"publicKeyBits", PublicKeyBits(public_key.get())},
            {"signatureAlgorithm", signature_name ? signature_name : ""},
            {"signatureValid", X509_REQ_verify(csr.get(), public_key.get()) == 1},
            {"san", ParseSubjectAltNamesFromExtension(san_extension)},
            {"keyUsage", ParseKeyUsageValues(key_usage_extension)},
            {"extendedKeyUsage", ParseExtendedKeyUsageValues(extended_key_usage_extension)},
            {"keyUsageText", CsrExtensionValueByNid(extensions.get(), NID_key_usage)},
            {"extendedKeyUsageText", CsrExtensionValueByNid(extensions.get(), NID_ext_key_usage)},
        };
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}

nlohmann::json CreatePkcs12(const nlohmann::json& request)
{
    try
    {
        const auto certificate_pem = StringValue(request, "certificatePem");
        const auto private_key_pem = StringValue(request, "privateKeyPem");
        const auto private_key_password = StringValue(request, "privateKeyPassword");
        const auto ca_certificate_pem = StringValue(request, "caCertificatePem");
        const auto password = StringValue(request, "password");
        const auto friendly_name = StringValue(request, "friendlyName", "space-station");
        const auto encryption_mode = StringValue(request, "encryptionMode", "compat");
        if (certificate_pem.empty() || private_key_pem.empty())
        {
            throw std::runtime_error("请提供证书 PEM 和私钥 PEM。");
        }

        auto certificate = ReadCertificate(certificate_pem, "证书");
        auto private_key = ReadPrivateKey(private_key_pem, "私钥", private_key_password);
        auto ca_chain = ReadCertificateChain(ca_certificate_pem);
        if (X509_check_private_key(certificate.get(), private_key.get()) != 1)
        {
            ERR_clear_error();
            throw std::runtime_error("证书和私钥不匹配。");
        }
        EnsureCompleteCertificateChain(certificate.get(), ca_chain.get());

        const bool modern = encryption_mode == "modern";
        const int key_nid = modern ? NID_aes_256_cbc : NID_pbe_WithSHA1And3_Key_TripleDES_CBC;
        const int cert_nid = modern ? NID_aes_256_cbc : NID_pbe_WithSHA1And3_Key_TripleDES_CBC;
        const EVP_MD* mac_md = modern ? EVP_sha256() : EVP_sha1();

        const auto* password_arg = Pkcs12Password(password);
        Pkcs12Ptr pkcs12(PKCS12_create(password_arg,
                                       friendly_name.c_str(),
                                       private_key.get(),
                                       certificate.get(),
                                       ca_chain.get(),
                                       key_nid,
                                       cert_nid,
                                       PKCS12_DEFAULT_ITER,
                                       PKCS12_DEFAULT_ITER,
                                       0),
                         PKCS12_free);
        if (!pkcs12)
        {
            throw std::runtime_error("P12 合成失败。");
        }
        if (PKCS12_set_mac(pkcs12.get(), password_arg, -1, nullptr, 0, PKCS12_DEFAULT_ITER, mac_md) != 1)
        {
            throw std::runtime_error("P12 MAC 设置失败。");
        }
        const auto p12_der = Pkcs12Der(pkcs12.get());
        EnsurePkcs12CanParse(p12_der, password);

        return {
            {"ok", true},
            {"filename", friendly_name.empty() ? "certificate.p12" : friendly_name + ".p12"},
            {"p12Base64", Base64Encode(p12_der)},
            {"encryptionMode", modern ? "modern" : "compat"},
        };
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}

nlohmann::json ParsePkcs12(const nlohmann::json& request)
{
    try
    {
        const auto p12_base64 = StringValue(request, "p12Base64");
        const auto password = StringValue(request, "password");
        if (p12_base64.empty())
        {
            throw std::runtime_error("请提供 P12 文件内容。");
        }

        const auto p12_der = Base64Decode(p12_base64);
        BioPtr bio(BIO_new_mem_buf(p12_der.data(), static_cast<int>(p12_der.size())), BIO_free);
        Pkcs12Ptr pkcs12(d2i_PKCS12_bio(bio.get(), nullptr), PKCS12_free);
        if (!pkcs12)
        {
            throw std::runtime_error("P12 解析失败。");
        }

        EVP_PKEY* raw_private_key = nullptr;
        X509* raw_certificate = nullptr;
        STACK_OF(X509)* raw_ca_chain = nullptr;
        if (!ParsePkcs12(pkcs12.get(), password, &raw_private_key, &raw_certificate, &raw_ca_chain))
        {
            throw std::runtime_error("P12 密码错误或内容无效。");
        }

        EvpPkeyPtr private_key(raw_private_key, EVP_PKEY_free);
        X509Ptr certificate(raw_certificate, X509_free);
        OpenSslPtr<STACK_OF(X509), X509StackFree> ca_chain(raw_ca_chain, X509StackFree);

        nlohmann::json certificates = nlohmann::json::array();
        std::string cert_pem;
        if (certificate)
        {
            auto certificate_json = CertificateToJson(certificate.get());
            certificate_json["role"] = "certificate";
            cert_pem = certificate_json.value("pem", "");
            certificates.push_back(std::move(certificate_json));
        }

        std::string ca_chain_pem;
        const int ca_count = ca_chain ? sk_X509_num(ca_chain.get()) : 0;
        for (int i = 0; i < ca_count; ++i)
        {
            X509* ca_certificate = sk_X509_value(ca_chain.get(), i);
            if (!ca_certificate)
            {
                continue;
            }
            auto certificate_json = CertificateToJson(ca_certificate);
            certificate_json["role"] = "ca";
            ca_chain_pem += certificate_json.value("pem", "");
            certificates.push_back(std::move(certificate_json));
        }

        std::string friendly_name;
        if (certificate)
        {
            int alias_length = 0;
            unsigned char* alias = X509_alias_get0(certificate.get(), &alias_length);
            if (alias && alias_length > 0)
            {
                friendly_name.assign(reinterpret_cast<const char*>(alias), static_cast<std::size_t>(alias_length));
            }
        }

        return {
            {"ok", true},
            {"friendlyName", friendly_name},
            {"hasPrivateKey", private_key != nullptr},
            {"privateKeyAlgorithm", PublicKeyAlgorithm(private_key.get())},
            {"privateKeyBits", PublicKeyBits(private_key.get())},
            {"privateKeyPem", private_key ? PrivateKeyPem(private_key.get()) : ""},
            {"certificatePem", cert_pem},
            {"caChainPem", ca_chain_pem},
            {"certificateCount", certificates.size()},
            {"caCertificateCount", ca_count},
            {"certificates", certificates},
        };
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}

nlohmann::json VerifyCertificateMatch(const nlohmann::json& request)
{
    try
    {
        const auto certificate_pem = StringValue(request, "certificatePem");
        const auto private_key_pem = StringValue(request, "privateKeyPem");
        const auto private_key_password = StringValue(request, "privateKeyPassword");
        const auto ca_certificate_pem = StringValue(request, "caCertificatePem");
        if (certificate_pem.empty())
        {
            throw std::runtime_error("请先提供待校验的证书 PEM。");
        }

        auto certs = ReadCertificatesFlexible(certificate_pem, "");
        X509* primary = certs.front().get();
        auto cert_json = CertificateToJson(primary);
        nlohmann::json checks = nlohmann::json::array();
        bool overall_valid = true;

        const auto status = cert_json.value("status", "valid");
        const bool time_ok = status == "valid" || status == "expiringSoon";
        if (!time_ok) overall_valid = false;
        checks.push_back({
            {"key", "validity"},
            {"label", "证书有效期"},
            {"passed", time_ok},
            {"detail",
             status == "expired"
                 ? "证书已过期"
                 : (status == "notYetValid"
                        ? "证书尚未生效"
                        : ("当前有效，剩余 " + std::to_string(cert_json.value("daysRemaining", 0)) + " 天"))},
        });

        if (!private_key_pem.empty())
        {
            try
            {
                auto key = ReadPrivateKey(private_key_pem, "私钥", private_key_password);
                const bool matched = X509_check_private_key(primary, key.get()) == 1;
                ERR_clear_error();
                if (!matched) overall_valid = false;
                checks.push_back({
                    {"key", "privateKey"},
                    {"label", "私钥匹配"},
                    {"passed", matched},
                    {"detail",
                     matched ? ("私钥与证书公钥完全匹配（" + PublicKeyAlgorithm(key.get()) + " / " +
                                std::to_string(PublicKeyBits(key.get())) + " bits）")
                             : "私钥与该证书不匹配"},
                });
            }
            catch (const std::exception& err)
            {
                overall_valid = false;
                checks.push_back({
                    {"key", "privateKey"},
                    {"label", "私钥匹配"},
                    {"passed", false},
                    {"detail", err.what()},
                });
            }
        }

        // Combine any extra certs in certificatePem with explicit caCertificatePem
        std::string combined_ca = ca_certificate_pem;
        for (std::size_t i = 1; i < certs.size(); ++i)
        {
            combined_ca += "\n" + CertificatePem(certs[i].get());
        }
        if (!Trim(combined_ca).empty())
        {
            try
            {
                auto ca_chain = ReadCertificateChain(combined_ca);
                EnsureCompleteCertificateChain(primary, ca_chain.get());
                checks.push_back({
                    {"key", "chain"},
                    {"label", "CA 信任链"},
                    {"passed", true},
                    {"detail", "证书已通过完整 CA 信任链签名校验"},
                });
            }
            catch (const std::exception& err)
            {
                overall_valid = false;
                checks.push_back({
                    {"key", "chain"},
                    {"label", "CA 信任链"},
                    {"passed", false},
                    {"detail", err.what()},
                });
            }
        }

        return {
            {"ok", true},
            {"overallValid", overall_valid},
            {"certificate", std::move(cert_json)},
            {"checks", std::move(checks)},
        };
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}

nlohmann::json InspectRemoteCertificate(const nlohmann::json& request)
{
    try
    {
        auto raw_host = Trim(StringValue(request, "host"));
        int port = IntValue(request, "port", 443);
        if (raw_host.empty())
        {
            throw std::runtime_error("请输入要检查的域名或地址。");
        }
        if (raw_host.rfind("https://", 0) == 0) raw_host.erase(0, 8);
        else if (raw_host.rfind("http://", 0) == 0) raw_host.erase(0, 7);
        const auto slash = raw_host.find('/');
        if (slash != std::string::npos) raw_host.resize(slash);
        if (!raw_host.empty() && raw_host.front() != '[')
        {
            const auto colon = raw_host.rfind(':');
            if (colon != std::string::npos && raw_host.find(':') == colon)
            {
                const auto port_str = raw_host.substr(colon + 1);
                if (!port_str.empty() && std::all_of(port_str.begin(), port_str.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; }))
                {
                    port = std::stoi(port_str);
                    raw_host.resize(colon);
                }
            }
        }
        if (raw_host.empty() || port < 1 || port > 65535)
        {
            throw std::runtime_error("主机名或端口无效。");
        }

#ifdef _WIN32
        WSADATA wsa_data{};
        WSAStartup(MAKEWORD(2, 2), &wsa_data);
        struct WsaCleanup { ~WsaCleanup() { WSACleanup(); } } wsa_cleanup;
        using SockType = SOCKET;
        constexpr SockType kBadSock = INVALID_SOCKET;
        auto close_sock = [](SockType s) { if (s != INVALID_SOCKET) closesocket(s); };
#else
        using SockType = int;
        constexpr SockType kBadSock = -1;
        auto close_sock = [](SockType s) { if (s >= 0) close(s); };
#endif

        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* addrs = nullptr;
        const auto service = std::to_string(port);
        if (getaddrinfo(raw_host.c_str(), service.c_str(), &hints, &addrs) != 0)
        {
            throw std::runtime_error("无法解析主机名：" + raw_host);
        }

        SockType sock = kBadSock;
        for (auto* rp = addrs; rp; rp = rp->ai_next)
        {
            auto fd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (fd == kBadSock) continue;
#ifndef _WIN32
            const int flags = fcntl(fd, F_GETFL, 0);
            if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
            int rc = ::connect(fd, rp->ai_addr, rp->ai_addrlen);
            if (rc < 0 && errno == EINPROGRESS)
            {
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(fd, &wfds);
                timeval tv{8, 0};
                if (select(fd + 1, nullptr, &wfds, nullptr, &tv) > 0)
                {
                    int so_err = 0;
                    socklen_t len = sizeof(so_err);
                    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &len) == 0 && so_err == 0) rc = 0;
                }
            }
            if (flags >= 0) fcntl(fd, F_SETFL, flags);
            if (rc == 0)
            {
                timeval io_tv{8, 0};
                setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &io_tv, sizeof(io_tv));
                setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));
                sock = fd;
                break;
            }
#else
            if (::connect(fd, rp->ai_addr, static_cast<int>(rp->ai_addrlen)) == 0)
            {
                DWORD ms = 8000;
                setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
                setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
                sock = fd;
                break;
            }
#endif
            close_sock(fd);
        }
        freeaddrinfo(addrs);
        if (sock == kBadSock)
        {
            throw std::runtime_error("连接超时或目标拒绝连接：" + raw_host + ":" + service);
        }

        struct SockGuard { SockType s; decltype(close_sock) fn; ~SockGuard() { fn(s); } } sock_guard{sock, close_sock};

        OpenSslPtr<SSL_CTX, SSL_CTX_free> ctx(SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
        if (!ctx) throw std::runtime_error("无法初始化 TLS 上下文。");
        SSL_CTX_set_verify(ctx.get(), SSL_VERIFY_NONE, nullptr);

        OpenSslPtr<SSL, SSL_free> ssl(SSL_new(ctx.get()), SSL_free);
        if (!ssl) throw std::runtime_error("无法创建 TLS 会话。");
        SSL_set_fd(ssl.get(), static_cast<int>(sock));
        SSL_set_tlsext_host_name(ssl.get(), raw_host.c_str());

        if (SSL_connect(ssl.get()) != 1)
        {
            const auto err = OpenSslErrorMessage();
            throw std::runtime_error(err.empty() ? "TLS 握手失败。" : ("TLS 握手失败：" + err));
        }

        nlohmann::json certificates = nlohmann::json::array();
        std::string fullchain_pem;
        STACK_OF(X509)* chain = SSL_get_peer_cert_chain(ssl.get());
        if (chain && sk_X509_num(chain) > 0)
        {
            for (int i = 0; i < sk_X509_num(chain); ++i)
            {
                X509* cert = sk_X509_value(chain, i);
                if (!cert) continue;
                auto item = CertificateToJson(cert);
                item["role"] = i == 0 ? "certificate" : "ca";
                fullchain_pem += item.value("pem", "");
                certificates.push_back(std::move(item));
            }
        }
        else
        {
            X509Ptr peer(SSL_get_peer_certificate(ssl.get()), X509_free);
            if (peer)
            {
                auto item = CertificateToJson(peer.get());
                item["role"] = "certificate";
                fullchain_pem = item.value("pem", "");
                certificates.push_back(std::move(item));
            }
        }
        if (certificates.empty())
        {
            throw std::runtime_error("对端未返回任何证书。");
        }

        const char* tls_ver = SSL_get_version(ssl.get());
        const char* cipher = SSL_get_cipher_name(ssl.get());
        SSL_shutdown(ssl.get());

        return {
            {"ok", true},
            {"host", raw_host},
            {"port", port},
            {"tlsVersion", tls_ver ? tls_ver : ""},
            {"cipher", cipher ? cipher : ""},
            {"chainCount", certificates.size()},
            {"fullchainPem", fullchain_pem},
            {"certificates", std::move(certificates)},
        };
    }
    catch (const std::exception& error)
    {
        return ErrorJson(error);
    }
}
} // namespace spacestation::cert
