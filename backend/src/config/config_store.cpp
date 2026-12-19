#include "config/config_store.hpp"

#include <sqlite3.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#ifdef __APPLE__
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <unistd.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace spacestation
{
namespace
{
std::filesystem::path ExecutableDirectory();

struct SqliteDeleter
{
    void operator()(sqlite3* db) const
    {
        if (db)
        {
            sqlite3_close(db);
        }
    }
};

using SqliteDb = std::unique_ptr<sqlite3, SqliteDeleter>;

struct StatementDeleter
{
    void operator()(sqlite3_stmt* statement) const
    {
        if (statement)
        {
            sqlite3_finalize(statement);
        }
    }
};

using SqliteStatement = std::unique_ptr<sqlite3_stmt, StatementDeleter>;

inline constexpr std::string_view kSshCredentialVaultKey = "sshCredentials";
inline constexpr std::string_view kSshCredentialProfilesKey = "sshCredentialProfiles";
inline constexpr std::string_view kSshProxyProfilesKey = "sshProxyProfiles";
inline constexpr std::string_view kSshProxyVaultKey = "sshProxySecrets";
inline constexpr std::string_view kAuthenticatorVaultKey = "authenticatorEntries";
inline constexpr std::string_view kAiProfilesKey = "aiProfiles";
inline constexpr std::string_view kAiSecretsVaultKey = "aiSecrets";

struct CipherContextDeleter
{
    void operator()(EVP_CIPHER_CTX* context) const
    {
        EVP_CIPHER_CTX_free(context);
    }
};

using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, CipherContextDeleter>;

std::string HexEncode(const unsigned char* data, std::size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string encoded(size * 2, '\0');
    for (std::size_t index = 0; index < size; ++index)
    {
        encoded[index * 2] = digits[data[index] >> 4];
        encoded[index * 2 + 1] = digits[data[index] & 0x0f];
    }
    return encoded;
}

std::string TrimWhitespace(std::string value)
{
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return std::string{};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::string RandomCredentialId()
{
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("SSH 凭据 ID 生成失败。");
    }
    return "cred-" + HexEncode(bytes.data(), bytes.size());
}

std::string RandomProxyId()
{
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("SSH 代理 ID 生成失败。");
    }
    return "proxy-" + HexEncode(bytes.data(), bytes.size());
}

std::string RandomAiProfileId()
{
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("AI 模型配置 ID 生成失败。");
    }
    return "ai-" + HexEncode(bytes.data(), bytes.size());
}

double JsonDouble(const nlohmann::json& json, const char* key, double fallback)
{
    const auto it = json.find(key);
    if (it != json.end() && it->is_number())
    {
        return it->get<double>();
    }
    return fallback;
}

bool IsHttpOrHttpsUrl(std::string_view url)
{
    return url.starts_with("http://") || url.starts_with("https://");
}

std::string CurrentIsoUtcTimestamp()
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

std::vector<unsigned char> HexDecode(const std::string& value)
{
    if (value.size() % 2 != 0)
    {
        throw std::runtime_error("SSH 凭据密文格式无效。");
    }
    const auto nibble = [](char character) -> int {
        if (character >= '0' && character <= '9') return character - '0';
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        if (character >= 'a' && character <= 'f') return character - 'a' + 10;
        return -1;
    };
    std::vector<unsigned char> decoded(value.size() / 2);
    for (std::size_t index = 0; index < decoded.size(); ++index)
    {
        const auto high = nibble(value[index * 2]);
        const auto low = nibble(value[index * 2 + 1]);
        if (high < 0 || low < 0)
        {
            throw std::runtime_error("SSH 凭据密文格式无效。");
        }
        decoded[index] = static_cast<unsigned char>((high << 4) | low);
    }
    return decoded;
}

std::string TruncateUtf8(const std::string& input, std::size_t max_bytes)
{
    if (input.size() <= max_bytes)
    {
        return input;
    }
    std::size_t end = max_bytes;
    while (end > 0 && (static_cast<unsigned char>(input[end]) & 0xC0U) == 0x80U)
    {
        --end;
    }
    if (end > 0)
    {
        const auto lead = static_cast<unsigned char>(input[end - 1]);
        std::size_t expected_len = 1;
        if ((lead & 0x80U) == 0x00U) expected_len = 1;
        else if ((lead & 0xE0U) == 0xC0U) expected_len = 2;
        else if ((lead & 0xF0U) == 0xE0U) expected_len = 3;
        else if ((lead & 0xF8U) == 0xF0U) expected_len = 4;
        if (end - 1 + expected_len > max_bytes)
        {
            --end;
        }
    }
    return input.substr(0, end);
}

std::array<unsigned char, 32> LoadVaultKey(const std::filesystem::path& path)
{
    std::array<unsigned char, 32> key{};
    std::error_code exists_error;
    if (!std::filesystem::exists(path, exists_error) || exists_error)
    {
        throw std::runtime_error("SSH 凭据库主密钥不存在。");
    }
    std::ifstream input(path, std::ios::binary);
    input.read(reinterpret_cast<char*>(key.data()), static_cast<std::streamsize>(key.size()));
    if (!input || input.gcount() != static_cast<std::streamsize>(key.size()))
    {
        OPENSSL_cleanse(key.data(), key.size());
        throw std::runtime_error("SSH 凭据库主密钥长度无效。");
    }
    return key;
}

std::array<unsigned char, 32> LoadOrCreateVaultKey(const std::filesystem::path& path)
{
    std::error_code exists_error;
    if (std::filesystem::exists(path, exists_error) && !exists_error)
    {
        return LoadVaultKey(path);
    }
    std::array<unsigned char, 32> key{};
    std::filesystem::create_directories(path.parent_path());
    if (RAND_bytes(key.data(), static_cast<int>(key.size())) != 1)
    {
        throw std::runtime_error("SSH 凭据库主密钥生成失败。");
    }
#ifdef _WIN32
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(key.data()), static_cast<std::streamsize>(key.size()));
    output.close();
    if (!output)
    {
        OPENSSL_cleanse(key.data(), key.size());
        throw std::runtime_error("SSH 凭据库主密钥写入失败。");
    }
    std::error_code permission_error;
    std::filesystem::permissions(path,
                                 std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace,
                                 permission_error);
#else
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
    {
        OPENSSL_cleanse(key.data(), key.size());
        throw std::runtime_error("SSH 凭据库主密钥写入失败。");
    }
    std::size_t written = 0;
    while (written < key.size())
    {
        const auto chunk = ::write(fd, key.data() + written, key.size() - written);
        if (chunk <= 0)
        {
            if (chunk < 0 && errno == EINTR) continue;
            ::close(fd);
            OPENSSL_cleanse(key.data(), key.size());
            throw std::runtime_error("SSH 凭据库主密钥写入失败。");
        }
        written += static_cast<std::size_t>(chunk);
    }
    if (::close(fd) != 0)
    {
        OPENSSL_cleanse(key.data(), key.size());
        throw std::runtime_error("SSH 凭据库主密钥写入失败。");
    }
#endif
    return key;
}

nlohmann::json EncryptCredential(const std::filesystem::path& key_path,
                                 const std::string& host_id,
                                 const nlohmann::json& credential)
{
    auto key = LoadOrCreateVaultKey(key_path);
    struct KeyGuard
    {
        std::array<unsigned char, 32>& data;
        ~KeyGuard() { OPENSSL_cleanse(data.data(), data.size()); }
    } key_guard{key};
    std::array<unsigned char, 12> nonce{};
    std::array<unsigned char, 16> tag{};
    if (RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) != 1)
    {
        throw std::runtime_error("SSH 凭据加密随机数生成失败。");
    }
    auto plaintext = credential.dump();
    struct StringGuard
    {
        std::string& data;
        ~StringGuard()
        {
            if (!data.empty()) OPENSSL_cleanse(data.data(), data.size());
        }
    } plaintext_guard{plaintext};
    std::vector<unsigned char> ciphertext(plaintext.size() + 16);
    CipherContext context(EVP_CIPHER_CTX_new());
    int written = 0;
    int total = 0;
    const auto ok = context && EVP_EncryptInit_ex(context.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
                    EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) == 1 &&
                    EVP_EncryptInit_ex(context.get(), nullptr, nullptr, key.data(), nonce.data()) == 1 &&
                    EVP_EncryptUpdate(context.get(), nullptr, &written,
                                      reinterpret_cast<const unsigned char*>(host_id.data()), host_id.size()) == 1 &&
                    EVP_EncryptUpdate(context.get(), ciphertext.data(), &written,
                                      reinterpret_cast<const unsigned char*>(plaintext.data()), plaintext.size()) == 1;
    total = written;
    const auto final_ok = ok && EVP_EncryptFinal_ex(context.get(), ciphertext.data() + total, &written) == 1;
    total += written;
    const auto tag_ok = final_ok && EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_GET_TAG, tag.size(), tag.data()) == 1;
    if (!tag_ok)
    {
        throw std::runtime_error("SSH 凭据加密失败。");
    }
    ciphertext.resize(static_cast<std::size_t>(total));
    return {
        {"version", 1},
        {"nonce", HexEncode(nonce.data(), nonce.size())},
        {"ciphertext", HexEncode(ciphertext.data(), ciphertext.size())},
        {"tag", HexEncode(tag.data(), tag.size())},
    };
}

nlohmann::json DecryptCredential(const std::filesystem::path& key_path,
                                 const std::string& host_id,
                                 const nlohmann::json& envelope)
{
    if (!envelope.is_object() || envelope.value("version", 0) != 1)
    {
        throw std::runtime_error("SSH 凭据密文版本无效。");
    }
    auto nonce = HexDecode(envelope.value("nonce", ""));
    auto ciphertext = HexDecode(envelope.value("ciphertext", ""));
    auto tag = HexDecode(envelope.value("tag", ""));
    if (nonce.size() != 12 || tag.size() != 16)
    {
        throw std::runtime_error("SSH 凭据密文格式无效。");
    }
    auto key = LoadVaultKey(key_path);
    std::vector<unsigned char> plaintext(ciphertext.size() + 1);
    CipherContext context(EVP_CIPHER_CTX_new());
    int written = 0;
    int total = 0;
    const auto ok = context && EVP_DecryptInit_ex(context.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
                    EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) == 1 &&
                    EVP_DecryptInit_ex(context.get(), nullptr, nullptr, key.data(), nonce.data()) == 1 &&
                    EVP_DecryptUpdate(context.get(), nullptr, &written,
                                      reinterpret_cast<const unsigned char*>(host_id.data()), host_id.size()) == 1 &&
                    EVP_DecryptUpdate(context.get(), plaintext.data(), &written, ciphertext.data(), ciphertext.size()) == 1;
    total = written;
    const auto tag_ok = ok && EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG, tag.size(), tag.data()) == 1;
    const auto final_ok = tag_ok && EVP_DecryptFinal_ex(context.get(), plaintext.data() + total, &written) == 1;
    total += written;
    OPENSSL_cleanse(key.data(), key.size());
    if (!final_ok)
    {
        OPENSSL_cleanse(plaintext.data(), plaintext.size());
        throw std::runtime_error("SSH 凭据解密失败或密文已被修改。");
    }
    const auto parsed = nlohmann::json::parse(plaintext.begin(), plaintext.begin() + total, nullptr, false);
    OPENSSL_cleanse(plaintext.data(), plaintext.size());
    if (parsed.is_discarded() || !parsed.is_object())
    {
        throw std::runtime_error("SSH 凭据内容无效。");
    }
    return parsed;
}

SqliteDb OpenDatabase(const std::filesystem::path& path)
{
    std::filesystem::create_directories(path.parent_path());
    sqlite3* db = nullptr;
    if (sqlite3_open(path.string().c_str(), &db) != SQLITE_OK)
    {
        std::string message = db ? sqlite3_errmsg(db) : "unknown sqlite error";
        sqlite3_close(db);
        throw std::runtime_error("SQLite 数据库打开失败: " + message);
    }
    return SqliteDb(db);
}

void ExecuteSql(sqlite3* db, const char* sql)
{
    char* error = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK)
    {
        std::string message = error ? error : "unknown sqlite error";
        sqlite3_free(error);
        throw std::runtime_error("SQLite 执行失败: " + message);
    }
}

void EnsureSchema(sqlite3* db)
{
    ExecuteSql(db,
               "CREATE TABLE IF NOT EXISTS app_state ("
               "key TEXT PRIMARY KEY,"
               "value TEXT NOT NULL,"
               "updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
               ")");
}

SqliteStatement PrepareStatement(sqlite3* db, const char* sql)
{
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(std::string("SQLite 语句准备失败: ") + sqlite3_errmsg(db));
    }
    return SqliteStatement(statement);
}

nlohmann::json LoadJsonFromDatabase(const std::filesystem::path& path,
                                    const std::string& key,
                                    const nlohmann::json& fallback)
{
    const auto db = OpenDatabase(path);
    EnsureSchema(db.get());

    const auto statement = PrepareStatement(db.get(), "SELECT value FROM app_state WHERE key = ?");
    sqlite3_bind_text(statement.get(), 1, key.c_str(), -1, SQLITE_TRANSIENT);
    const auto rc = sqlite3_step(statement.get());
    if (rc == SQLITE_DONE)
    {
        return fallback;
    }
    if (rc != SQLITE_ROW)
    {
        throw std::runtime_error(std::string("SQLite 读取失败: ") + sqlite3_errmsg(db.get()));
    }

    const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0));
    if (!text)
    {
        return fallback;
    }
    const auto parsed = nlohmann::json::parse(text, nullptr, false);
    return parsed.is_discarded() ? fallback : parsed;
}

void SaveJsonToDatabase(const std::filesystem::path& path, const std::string& key, const nlohmann::json& json)
{
    const auto db = OpenDatabase(path);
    EnsureSchema(db.get());

    const auto statement = PrepareStatement(
        db.get(),
        "INSERT INTO app_state (key, value, updated_at) VALUES (?, ?, CURRENT_TIMESTAMP) "
        "ON CONFLICT(key) DO UPDATE SET value = excluded.value, updated_at = CURRENT_TIMESTAMP");
    const auto value = json.dump();
    sqlite3_bind_text(statement.get(), 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement.get(), 2, value.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(statement.get()) != SQLITE_DONE)
    {
        throw std::runtime_error(std::string("SQLite 写入失败: ") + sqlite3_errmsg(db.get()));
    }
}

int ClampPort(int port)
{
    if (port < 1 || port > 65535)
    {
        return 443;
    }
    return port;
}

int ClampHttpPort(int port)
{
    if (port < 1 || port > 65535)
    {
        return 80;
    }
    return port;
}

std::string StringOrFallback(const nlohmann::json& json, const char* key, const std::filesystem::path& fallback)
{
    const auto it = json.find(key);
    if (it == json.end() || !it->is_string() || it->get<std::string>().empty())
    {
        return fallback.string();
    }
    return it->get<std::string>();
}

std::filesystem::path RelativeDefaultDataPath()
{
    return "data";
}

std::filesystem::path RelativeDefaultCertificatePath()
{
    return RelativeDefaultDataPath() / "tls" / "server.crt";
}

std::filesystem::path RelativeDefaultPrivateKeyPath()
{
    return RelativeDefaultDataPath() / "tls" / "server.key";
}

std::filesystem::path ResolveExecutableRelativePath(const std::string& path)
{
    const auto parsed = std::filesystem::path(path);
    if (parsed.is_absolute())
    {
        return parsed.lexically_normal();
    }
    return (ExecutableDirectory() / parsed).lexically_normal();
}

std::string ResolvePathString(const std::string& path)
{
    if (path.empty())
    {
        return {};
    }
    return ResolveExecutableRelativePath(path).string();
}

bool IsPathInside(const std::filesystem::path& root, const std::filesystem::path& path)
{
    const auto normalized_root = root.lexically_normal();
    const auto normalized_path = path.lexically_normal();
    auto root_it = normalized_root.begin();
    auto path_it = normalized_path.begin();
    for (; root_it != normalized_root.end(); ++root_it, ++path_it)
    {
        if (path_it == normalized_path.end() || *root_it != *path_it)
        {
            return false;
        }
    }
    return true;
}

std::string DisplayPath(const std::filesystem::path& path)
{
    const auto root = ExecutableDirectory().lexically_normal();
    const auto normalized = path.lexically_normal();
    if (IsPathInside(root, normalized))
    {
        std::error_code ec;
        const auto relative = std::filesystem::relative(normalized, root, ec);
        if (!ec && !relative.empty() && relative != ".")
        {
            return relative.generic_string();
        }
    }
    return normalized.string();
}

std::string OptionalString(const nlohmann::json& json, const char* key)
{
    const auto it = json.find(key);
    if (it == json.end() || !it->is_string())
    {
        return {};
    }
    return it->get<std::string>();
}

std::filesystem::path ExecutableDirectory()
{
#ifdef __APPLE__
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) == 0)
    {
        return std::filesystem::weakly_canonical(std::filesystem::path(buffer.c_str())).parent_path();
    }
#elif defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0)
    {
        buffer.resize(length);
        return std::filesystem::path(buffer).parent_path();
    }
#else
    std::array<char, 4096> buffer{};
    const auto length = readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (length > 0)
    {
        return std::filesystem::path(std::string(buffer.data(), static_cast<std::size_t>(length))).parent_path();
    }
#endif
    return std::filesystem::current_path();
}

std::string NormalizeLogLevel(std::string level)
{
    if (level == "trace" || level == "debug" || level == "info" || level == "warn" || level == "error")
    {
        return level;
    }
    return "info";
}

std::string JsonString(const nlohmann::json& json, const char* key, const std::string& fallback = {})
{
    const auto it = json.find(key);
    return it != json.end() && it->is_string() ? it->get<std::string>() : fallback;
}

int JsonInt(const nlohmann::json& json, const char* key, int fallback)
{
    const auto it = json.find(key);
    return it != json.end() && it->is_number_integer() ? it->get<int>() : fallback;
}

bool JsonBool(const nlohmann::json& json, const char* key, bool fallback = false)
{
    const auto it = json.find(key);
    return it != json.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

std::vector<int> NormalizeWeekdays(const nlohmann::json& value)
{
    std::vector<int> weekdays;
    if (value.is_array())
    {
        for (const auto& item : value)
        {
            if (!item.is_number_integer())
            {
                continue;
            }
            const auto day = item.get<int>();
            if (day >= 0 && day <= 6 && std::find(weekdays.begin(), weekdays.end(), day) == weekdays.end())
            {
                weekdays.push_back(day);
            }
        }
    }
    std::sort(weekdays.begin(), weekdays.end());
    return weekdays;
}

nlohmann::json NormalizeHabit(const nlohmann::json& input)
{
    if (!input.is_object())
    {
        return nullptr;
    }
    const auto id = JsonString(input, "id");
    const auto title = JsonString(input, "title");
    if (id.empty() || title.empty())
    {
        return nullptr;
    }

    const auto kind = JsonString(input, "kind") == "reduce" ? std::string("reduce") : std::string("build");
    auto mode = std::string("weekdays");
    auto weekdays = std::vector<int>{1, 2, 3, 4, 5};
    auto target_per_week = 3;
    const auto schedule_it = input.find("schedule");
    if (schedule_it != input.end() && schedule_it->is_object())
    {
        mode = JsonString(*schedule_it, "mode") == "weeklyTarget" ? "weeklyTarget" : "weekdays";
        weekdays = NormalizeWeekdays(schedule_it->value("weekdays", nlohmann::json::array()));
        target_per_week = std::clamp(JsonInt(*schedule_it, "targetPerWeek", 3), 1, 7);
    }
    else
    {
        mode = JsonString(input, "schedule") == "weekly" ? "weeklyTarget" : "weekdays";
        weekdays = NormalizeWeekdays(input.value("weekdays", nlohmann::json::array()));
        target_per_week = std::clamp(JsonInt(input, "targetCount", 3), 1, 7);
    }
    if (weekdays.empty())
    {
        weekdays = {1, 2, 3, 4, 5};
    }
    if (kind == "reduce")
    {
        mode = "weekdays";
        weekdays = {0, 1, 2, 3, 4, 5, 6};
        target_per_week = 1;
    }

    return {
        {"id", id},
        {"title", title},
        {"kind", kind},
        {"color", JsonString(input, "color", "#4f7c66")},
        {"schedule",
         {
             {"mode", mode},
             {"weekdays", weekdays},
             {"targetPerWeek", target_per_week},
         }},
        {"alternative", JsonString(input, "alternative", JsonString(input, "replacementAction"))},
        {"archived", JsonBool(input, "archived")},
        {"archivedAt", JsonString(input, "archivedAt")},
        {"createdAt", JsonString(input, "createdAt")},
        {"updatedAt", JsonString(input, "updatedAt")},
    };
}

nlohmann::json NormalizeHabitState(const nlohmann::json& input)
{
    nlohmann::json state = {
        {"version", 2},
        {"habits", nlohmann::json::array()},
        {"logs", nlohmann::json::array()},
        {"settings", {{"weekStartsOn", 1}}},
    };
    if (!input.is_object())
    {
        return state;
    }

    std::unordered_set<std::string> habit_ids;
    const auto habits_it = input.find("habits");
    if (habits_it != input.end() && habits_it->is_array())
    {
        for (const auto& item : *habits_it)
        {
            auto habit = NormalizeHabit(item);
            if (!habit.is_object())
            {
                continue;
            }
            const auto id = habit["id"].get<std::string>();
            if (habit_ids.insert(id).second)
            {
                state["habits"].push_back(std::move(habit));
            }
        }
    }

    std::unordered_map<std::string, std::size_t> log_indices;
    const auto append_log = [&](const nlohmann::json& item, bool legacy) {
        if (!item.is_object())
        {
            return;
        }
        const auto habit_id = JsonString(item, "habitId");
        const auto date = JsonString(item, "date");
        if (!habit_ids.contains(habit_id) || date.size() != 10)
        {
            return;
        }

        auto completed = JsonBool(item, "completed");
        auto skipped = JsonBool(item, "skipped");
        auto occurrences = std::max(0, JsonInt(item, "occurrences", 0));
        auto replacements = std::max(0, JsonInt(item, "replacements", 0));
        auto confirmed = JsonBool(item, "confirmed");
        if (legacy)
        {
            const auto status = JsonString(item, "status");
            completed = status == "completed";
            skipped = status == "skipped";
            occurrences = status == "occurred" ? std::max(1, JsonInt(item, "count", 1)) : 0;
            replacements = status == "replaced" ? 1 : 0;
            confirmed = completed || skipped || occurrences > 0 || replacements > 0;
        }

        nlohmann::json log = {
            {"habitId", habit_id},
            {"date", date},
            {"completed", completed},
            {"skipped", completed ? false : skipped},
            {"occurrences", occurrences},
            {"replacements", replacements},
            {"confirmed", confirmed || occurrences > 0 || replacements > 0},
            {"note", JsonString(item, "note")},
            {"updatedAt", JsonString(item, "updatedAt", JsonString(item, "createdAt"))},
        };
        const auto key = habit_id + '\n' + date;
        const auto found = log_indices.find(key);
        if (found == log_indices.end())
        {
            log_indices.emplace(key, state["logs"].size());
            state["logs"].push_back(std::move(log));
        }
        else
        {
            state["logs"][found->second] = std::move(log);
        }
    };

    const auto logs_it = input.find("logs");
    if (logs_it != input.end() && logs_it->is_array())
    {
        for (const auto& item : *logs_it)
        {
            append_log(item, false);
        }
    }
    const auto records_it = input.find("records");
    if (records_it != input.end() && records_it->is_array())
    {
        for (const auto& item : *records_it)
        {
            append_log(item, true);
        }
    }

    const auto settings_it = input.find("settings");
    if (settings_it != input.end() && settings_it->is_object())
    {
        state["settings"]["weekStartsOn"] = JsonInt(*settings_it, "weekStartsOn", 1) == 0 ? 0 : 1;
    }
    return state;
}

nlohmann::json NormalizeCommandSnippet(const nlohmann::json& input)
{
    if (!input.is_object())
    {
        return nullptr;
    }
    const auto id = JsonString(input, "id");
    const auto name = JsonString(input, "name");
    const auto command = JsonString(input, "command");
    if (id.empty() || id.size() > 128 || name.empty() || name.size() > 120 || command.empty() || command.size() > 65536)
    {
        return nullptr;
    }
    return {
        {"id", id},
        {"name", name},
        {"command", command},
        {"action", JsonString(input, "action") == "insert" ? "insert" : "run"},
    };
}

nlohmann::json NormalizeCommandSnippets(const nlohmann::json& input)
{
    auto result = nlohmann::json::array();
    if (!input.is_array())
    {
        return result;
    }
    std::unordered_set<std::string> ids;
    for (const auto& item : input)
    {
        auto snippet = NormalizeCommandSnippet(item);
        if (!snippet.is_object())
        {
            continue;
        }
        const auto id = snippet["id"].get<std::string>();
        if (ids.insert(id).second)
        {
            result.push_back(std::move(snippet));
        }
    }
    return result;
}
} // namespace

std::string ConfigStore::ResolvePath(const std::string& path)
{
    return ResolvePathString(path);
}

ConfigStore::ConfigStore() : ConfigStore(DefaultConfigPath())
{
}

ConfigStore::ConfigStore(std::filesystem::path config_path) : config_path_(std::move(config_path))
{
}

AppConfig ConfigStore::Load()
{
    std::lock_guard lock(mutex_);
    const auto json = LoadJsonUnlocked();
    AppConfig config;
    config.data_path = ResolvePathString(JsonString(json, "dataPath", RelativeDefaultDataPath().string()));
    config.log_level = NormalizeLogLevel(JsonString(json, "logLevel", "info"));
    config.port = ClampPort(JsonInt(json, "port", 443));
    config.http_enabled = JsonBool(json, "httpEnabled", false);
    config.http_port = ClampHttpPort(JsonInt(json, "httpPort", 80));
    config.certificate_path = ResolvePathString(StringOrFallback(json, "certificatePath", RelativeDefaultCertificatePath()));
    config.private_key_path = ResolvePathString(StringOrFallback(json, "privateKeyPath", RelativeDefaultPrivateKeyPath()));
    config.trusted_root_certificate_path = ResolvePathString(OptionalString(json, "trustedRootCertificatePath"));
    return config;
}

void ConfigStore::SavePartial(const nlohmann::json& patch)
{
    if (!patch.is_object())
    {
        return;
    }

    std::lock_guard lock(mutex_);
    auto current = LoadJsonUnlocked();
    constexpr std::array<const char*, 8> kAllowedKeys = {
        "dataPath",
        "logLevel",
        "port",
        "httpEnabled",
        "httpPort",
        "certificatePath",
        "privateKeyPath",
        "trustedRootCertificatePath",
    };
    for (const auto* key : kAllowedKeys)
    {
        if (const auto found = patch.find(key); found != patch.end())
        {
            current[key] = *found;
        }
    }
    current["logLevel"] = NormalizeLogLevel(JsonString(current, "logLevel", "info"));
    const int port = ClampPort(JsonInt(current, "port", 443));
    const bool http_enabled = JsonBool(current, "httpEnabled", false);
    const int http_port = ClampHttpPort(JsonInt(current, "httpPort", 80));
    if (http_enabled && http_port == port)
    {
        throw std::invalid_argument("HTTP 端口不能与 HTTPS 端口相同。");
    }
    current["port"] = port;
    current["httpEnabled"] = http_enabled;
    current["httpPort"] = http_port;
    current["certificatePath"] = StringOrFallback(current, "certificatePath", RelativeDefaultCertificatePath());
    current["privateKeyPath"] = StringOrFallback(current, "privateKeyPath", RelativeDefaultPrivateKeyPath());
    current["trustedRootCertificatePath"] = OptionalString(current, "trustedRootCertificatePath");
    if (!current.contains("dataPath") || !current["dataPath"].is_string() || current["dataPath"].get<std::string>().empty())
    {
        current["dataPath"] = RelativeDefaultDataPath().string();
    }
    SaveJsonUnlocked(current);
}

nlohmann::json ConfigStore::ToJson(const AppConfig& config) const
{
    return {
        {"dataPath", DisplayPath(config.data_path)},
        {"logLevel", config.log_level},
        {"port", config.port},
        {"httpEnabled", config.http_enabled},
        {"httpPort", config.http_port},
        {"certificatePath", DisplayPath(config.certificate_path)},
        {"privateKeyPath", DisplayPath(config.private_key_path)},
        {"trustedRootCertificatePath",
         config.trusted_root_certificate_path.empty() ? "" : DisplayPath(config.trusted_root_certificate_path)},
        {"configPath", config_path_.string()},
        {"logPath", DisplayPath(std::filesystem::path(config.data_path) / "logs" / "space-station.log")},
    };
}

nlohmann::json ConfigStore::LoadTimeManagerState()
{
    std::lock_guard lock(mutex_);
    return NormalizeTimeManagerState(LoadBusinessJsonUnlocked("timeManagerState", BuildDefaultTimeManagerStateJson()));
}

void ConfigStore::SaveTimeManagerState(const nlohmann::json& json)
{
    std::lock_guard lock(mutex_);
    SaveBusinessJsonUnlocked("timeManagerState", NormalizeTimeManagerState(json));
}

nlohmann::json ConfigStore::NormalizeTimeManagerState(const nlohmann::json& input) const
{
    const auto defaults = BuildDefaultTimeManagerStateJson();
    auto state = input.is_object() ? input : defaults;

    auto boards = nlohmann::json::array();
    if (state.contains("boards") && state["boards"].is_array())
    {
        for (const auto& board : state["boards"])
        {
            if (!board.is_object() || !board.contains("id") || !board["id"].is_string() ||
                board["id"].get<std::string>().empty())
            {
                continue;
            }
            auto normalized = board;
            if (!normalized.contains("name") || !normalized["name"].is_string() ||
                normalized["name"].get<std::string>().empty())
            {
                normalized["name"] = "未命名计划表";
            }
            boards.push_back(std::move(normalized));
        }
    }
    if (boards.empty())
    {
        boards = defaults["boards"];
    }
    state["boards"] = boards;

    std::unordered_set<std::string> board_ids;
    for (const auto& board : boards)
    {
        board_ids.insert(board["id"].get<std::string>());
    }
    const auto first_board_id = boards.front()["id"].get<std::string>();
    if (!state.contains("activeBoardId") || !state["activeBoardId"].is_string() ||
        !board_ids.contains(state["activeBoardId"].get<std::string>()))
    {
        state["activeBoardId"] = first_board_id;
    }

    auto tasks = nlohmann::json::array();
    if (state.contains("tasks") && state["tasks"].is_array())
    {
        for (const auto& task : state["tasks"])
        {
            if (!task.is_object())
            {
                continue;
            }
            auto normalized = task;
            if (!normalized.contains("boardId") || !normalized["boardId"].is_string() ||
                !board_ids.contains(normalized["boardId"].get<std::string>()))
            {
                normalized["boardId"] = first_board_id;
            }
            tasks.push_back(std::move(normalized));
        }
    }
    state["tasks"] = std::move(tasks);

    for (const auto* key : {"tags", "filters", "collapsedNodeIds"})
    {
        if (!state.contains(key) || !state[key].is_array())
        {
            state[key] = key == std::string_view("tags") ? defaults["tags"] : nlohmann::json::array();
        }
    }
    if (!state.contains("settings") || !state["settings"].is_object())
    {
        state["settings"] = defaults["settings"];
    }
    else
    {
        for (const auto& [key, value] : defaults["settings"].items())
        {
            if (!state["settings"].contains(key))
            {
                state["settings"][key] = value;
            }
        }
    }
    return state;
}

nlohmann::json ConfigStore::LoadHabitState()
{
    std::lock_guard lock(mutex_);
    return NormalizeHabitState(LoadBusinessJsonUnlocked("habitState", BuildDefaultHabitStateJson()));
}

void ConfigStore::SaveHabitState(const nlohmann::json& json)
{
    std::lock_guard lock(mutex_);
    SaveBusinessJsonUnlocked("habitState", NormalizeHabitState(json));
}

nlohmann::json ConfigStore::LoadCommandSnippets()
{
    std::lock_guard lock(mutex_);
    return NormalizeCommandSnippets(LoadBusinessJsonUnlocked("commandSnippets", nlohmann::json::array()));
}

nlohmann::json ConfigStore::SaveCommandSnippet(const nlohmann::json& json)
{
    auto snippet = NormalizeCommandSnippet(json);
    if (!snippet.is_object())
    {
        throw std::runtime_error("片段必须包含有效的 id、名称和命令。");
    }
    std::lock_guard lock(mutex_);
    auto snippets = NormalizeCommandSnippets(LoadBusinessJsonUnlocked("commandSnippets", nlohmann::json::array()));
    const auto id = snippet["id"].get<std::string>();
    const auto found = std::find_if(snippets.begin(), snippets.end(), [&id](const auto& item) {
        return item.value("id", "") == id;
    });
    if (found == snippets.end())
    {
        snippets.push_back(snippet);
    }
    else
    {
        *found = snippet;
    }
    SaveBusinessJsonUnlocked("commandSnippets", snippets);
    return snippet;
}

bool ConfigStore::DeleteCommandSnippet(const std::string& id)
{
    if (id.empty())
    {
        return false;
    }
    std::lock_guard lock(mutex_);
    auto snippets = NormalizeCommandSnippets(LoadBusinessJsonUnlocked("commandSnippets", nlohmann::json::array()));
    const auto original_size = snippets.size();
    snippets.erase(std::remove_if(snippets.begin(), snippets.end(), [&id](const auto& item) {
        return item.value("id", "") == id;
    }), snippets.end());
    if (snippets.size() == original_size)
    {
        return false;
    }
    SaveBusinessJsonUnlocked("commandSnippets", snippets);
    return true;
}

nlohmann::json ConfigStore::LoadTransferConfig()
{
    std::lock_guard lock(mutex_);
    const auto json = LoadJsonUnlocked();
    const auto found = json.find("transferServer");
    return found != json.end() && found->is_object() ? *found : nlohmann::json::object();
}

void ConfigStore::SaveTransferConfig(const nlohmann::json& transfer_config)
{
    std::lock_guard lock(mutex_);
    auto json = LoadJsonUnlocked();
    json["transferServer"] = transfer_config.is_object() ? transfer_config : nlohmann::json::object();
    SaveJsonUnlocked(json);
}

nlohmann::json ConfigStore::LoadSshHosts()
{
    std::lock_guard lock(mutex_);
    auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());
    return hosts.is_array() ? hosts : nlohmann::json::array();
}

nlohmann::json ConfigStore::LoadTcpSerialTargets()
{
    std::lock_guard lock(mutex_);
    const auto stored = LoadBusinessJsonUnlocked("tcpSerialTargets", nlohmann::json::array());
    const auto trim = [](std::string value) {
        const auto start = value.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) return std::string{};
        const auto end = value.find_last_not_of(" \t\r\n");
        return value.substr(start, end - start + 1);
    };
    auto targets = nlohmann::json::array();
    std::unordered_set<std::string> ids;
    if (stored.is_array())
    {
        for (const auto& item : stored)
        {
            if (!item.is_object())
            {
                continue;
            }
            const auto id = trim(JsonString(item, "id"));
            const auto host = trim(JsonString(item, "host"));
            const auto port = JsonInt(item, "port", 0);
            if (id.empty() || host.empty() || host.size() > 255 || port < 1 || port > 65535 || !ids.insert(id).second)
            {
                continue;
            }
            auto name = trim(JsonString(item, "name"));
            if (name.empty())
            {
                name = host + ":" + std::to_string(port);
            }
            const auto note = TruncateUtf8(trim(JsonString(item, "note")), 256);
            targets.push_back({
                {"id", id},
                {"name", TruncateUtf8(name, 120)},
                {"host", host},
                {"port", port},
                {"note", note},
                {"createdAt", JsonString(item, "createdAt")},
                {"updatedAt", JsonString(item, "updatedAt")},
            });
        }
    }
    return targets;
}

nlohmann::json ConfigStore::SaveTcpSerialTargets(const nlohmann::json& json)
{
    std::lock_guard lock(mutex_);
    const auto trim = [](std::string value) {
        const auto start = value.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) return std::string{};
        const auto end = value.find_last_not_of(" \t\r\n");
        return value.substr(start, end - start + 1);
    };
    auto targets = nlohmann::json::array();
    std::unordered_set<std::string> ids;
    if (json.is_array())
    {
        for (const auto& item : json)
        {
            if (!item.is_object())
            {
                continue;
            }
            const auto id = trim(JsonString(item, "id"));
            const auto host = trim(JsonString(item, "host"));
            const auto port = JsonInt(item, "port", 0);
            if (id.empty() || host.empty() || host.size() > 255 || port < 1 || port > 65535 || !ids.insert(id).second)
            {
                continue;
            }
            auto name = trim(JsonString(item, "name"));
            if (name.empty())
            {
                name = host + ":" + std::to_string(port);
            }
            const auto note = TruncateUtf8(trim(JsonString(item, "note")), 256);
            targets.push_back({
                {"id", id},
                {"name", TruncateUtf8(name, 120)},
                {"host", host},
                {"port", port},
                {"note", note},
                {"createdAt", JsonString(item, "createdAt")},
                {"updatedAt", JsonString(item, "updatedAt")},
            });
        }
    }
    SaveBusinessJsonUnlocked("tcpSerialTargets", targets);
    return targets;
}

void ConfigStore::SaveSshHosts(const nlohmann::json& json)
{
    std::lock_guard lock(mutex_);
    const auto profiles = LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array());
    std::unordered_map<std::string, nlohmann::json> profile_map;
    if (profiles.is_array())
    {
        for (const auto& profile : profiles)
        {
            if (profile.is_object())
            {
                const auto profile_id = TrimWhitespace(JsonString(profile, "id"));
                if (!profile_id.empty())
                {
                    profile_map.emplace(profile_id, profile);
                }
            }
        }
    }
    const auto proxy_profiles = LoadBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), nlohmann::json::array());
    std::unordered_set<std::string> proxy_ids;
    if (proxy_profiles.is_array())
    {
        for (const auto& proxy : proxy_profiles)
        {
            if (proxy.is_object())
            {
                const auto proxy_id = TrimWhitespace(JsonString(proxy, "id"));
                if (!proxy_id.empty()) proxy_ids.insert(proxy_id);
            }
        }
    }

    auto hosts = nlohmann::json::array();
    std::unordered_set<std::string> ids;
    if (json.is_array())
    {
        for (const auto& item : json)
        {
            if (!item.is_object())
            {
                continue;
            }
            const auto id = JsonString(item, "id");
            const auto name = JsonString(item, "name");
            const auto host = JsonString(item, "host");
            const auto username = TrimWhitespace(JsonString(item, "username"));
            const auto protocol = JsonString(item, "protocol", "ssh") == "telnet" ? "telnet" : "ssh";
            const auto port = std::clamp(JsonInt(item, "port", protocol == std::string("telnet") ? 23 : 22), 1, 65535);
            const auto use_agent = protocol == std::string("ssh") && JsonBool(item, "useAgent", false);
            auto credential_id = use_agent ? std::string{} : TrimWhitespace(JsonString(item, "credentialId"));
            std::string profile_username;
            if (!credential_id.empty())
            {
                const auto found = profile_map.find(credential_id);
                if (found == profile_map.end())
                {
                    credential_id.clear();
                }
                else
                {
                    if (protocol == std::string("telnet") &&
                        JsonString(found->second, "method") != "password")
                    {
                        throw std::runtime_error("Telnet 主机只能使用密码凭据。");
                    }
                    profile_username = TrimWhitespace(JsonString(found->second, "username"));
                }
            }
            auto proxy_id = TrimWhitespace(JsonString(item, "proxyId"));
            if (!proxy_id.empty() && !proxy_ids.contains(proxy_id))
            {
                proxy_id.clear();
            }
            const auto effective_username = !username.empty() ? username : profile_username;
            if (id.empty() || name.empty() || host.empty() ||
                (protocol == std::string("ssh") && effective_username.empty()) || !ids.insert(id).second)
            {
                continue;
            }
            hosts.push_back({
                {"id", id},
                {"name", name},
                {"host", host},
                {"port", port},
                {"username", username},
                {"protocol", protocol},
                {"group", JsonString(item, "group")},
                {"hostKeySha256", JsonString(item, "hostKeySha256")},
                {"skipHostKeyCheck", protocol == std::string("ssh") && JsonBool(item, "skipHostKeyCheck", false)},
                {"credentialId", credential_id},
                {"proxyId", proxy_id},
                {"useAgent", use_agent},
                {"jumpHostId", protocol == std::string("ssh") ? JsonString(item, "jumpHostId") : std::string{}},
                {"favorite", JsonBool(item, "favorite", false)},
                {"lastUsedAt", JsonString(item, "lastUsedAt")},
            });
        }
    }
    for (const auto& host : hosts)
    {
        const auto id = host.value("id", "");
        const auto jump_host_id = host.value("jumpHostId", "");
        if (jump_host_id.empty()) continue;
        if (host.value("protocol", "ssh") != "ssh")
            throw std::runtime_error("Telnet 主机不能使用 SSH 跳板机。");
        if (jump_host_id == id) throw std::runtime_error("SSH 主机不能将自己设置为跳板机。");
        if (!ids.contains(jump_host_id)) throw std::runtime_error("SSH 主机引用的跳板机不存在。");
        const auto jump_host = std::find_if(hosts.begin(), hosts.end(), [&](const auto& candidate) {
            return candidate.value("id", "") == jump_host_id;
        });
        if (jump_host != hosts.end() && !jump_host->value("jumpHostId", "").empty())
            throw std::runtime_error("当前只支持单层跳板，跳板机自身不能再配置跳板机。");
        if (jump_host != hosts.end() && jump_host->value("protocol", "ssh") != "ssh")
            throw std::runtime_error("跳板机必须使用 SSH 协议。");
    }
    SaveBusinessJsonUnlocked("sshHosts", hosts);
    ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);
}

bool ConfigStore::SaveSshHostFingerprint(const std::string& id, const std::string& fingerprint)
{
    std::lock_guard lock(mutex_);
    auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());
    if (!hosts.is_array())
    {
        return false;
    }
    for (auto& host : hosts)
    {
        if (host.is_object() && host.value("id", "") == id)
        {
            host["hostKeySha256"] = fingerprint;
            SaveBusinessJsonUnlocked("sshHosts", hosts);
            ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

nlohmann::json ConfigStore::LoadSshCredentialProfiles()
{
    std::lock_guard lock(mutex_);
    const auto profiles = LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array());
    const auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());
    const auto vault = LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object());

    std::unordered_map<std::string, int> usage_counts;
    if (hosts.is_array())
    {
        for (const auto& host : hosts)
        {
            if (!host.is_object()) continue;
            const auto credential_id = TrimWhitespace(JsonString(host, "credentialId"));
            if (!credential_id.empty())
            {
                usage_counts[credential_id] += 1;
            }
        }
    }

    auto result = nlohmann::json::array();
    if (profiles.is_array())
    {
        for (const auto& item : profiles)
        {
            if (!item.is_object()) continue;
            const auto id = TrimWhitespace(JsonString(item, "id"));
            const auto method = JsonString(item, "method");
            if (id.empty() || (method != "password" && method != "privateKey")) continue;
            if (!vault.is_object() || !vault.contains(id) || !vault[id].is_object()) continue;
            result.push_back({
                {"id", id},
                {"name", TruncateUtf8(TrimWhitespace(JsonString(item, "name")), 120)},
                {"method", method},
                {"username", TruncateUtf8(TrimWhitespace(JsonString(item, "username")), 128)},
                {"hasPassphrase", method == "privateKey" && JsonBool(item, "hasPassphrase", false)},
                {"usedByCount", usage_counts[id]},
                {"createdAt", JsonString(item, "createdAt")},
                {"updatedAt", JsonString(item, "updatedAt")},
            });
        }
    }
    return result;
}

nlohmann::json ConfigStore::SaveSshCredentialProfile(const nlohmann::json& profile)
{
    if (!profile.is_object())
    {
        throw std::invalid_argument("SSH 凭据参数无效。");
    }
    const auto requested_id = TrimWhitespace(JsonString(profile, "id"));
    const auto name = TruncateUtf8(TrimWhitespace(JsonString(profile, "name")), 120);
    const auto method = JsonString(profile, "method");
    const auto username = TruncateUtf8(TrimWhitespace(JsonString(profile, "username")), 128);
    const auto password = JsonString(profile, "password");
    const auto private_key = JsonString(profile, "privateKey");
    const auto passphrase = JsonString(profile, "passphrase");
    const auto clear_passphrase = JsonBool(profile, "clearPassphrase", false);

    if (name.empty())
    {
        throw std::invalid_argument("凭据名称不能为空。");
    }
    if (method != "password" && method != "privateKey")
    {
        throw std::invalid_argument("不支持的凭据认证方式。");
    }

    std::lock_guard lock(mutex_);
    auto profiles = LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array());
    if (!profiles.is_array()) profiles = nlohmann::json::array();
    auto vault = LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object());
    if (!vault.is_object()) vault = nlohmann::json::object();
    auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());

    auto found = profiles.end();
    if (!requested_id.empty())
    {
        found = std::find_if(profiles.begin(), profiles.end(), [&](const auto& item) {
            return item.is_object() && TrimWhitespace(JsonString(item, "id")) == requested_id;
        });
    }

    const auto key_path = DatabasePathForConfigJson(LoadJsonUnlocked()).parent_path() / "ssh" / "vault.key";
    const auto now = CurrentIsoUtcTimestamp();

    std::string final_id;
    std::string final_password;
    std::string final_private_key;
    std::string final_passphrase;
    std::string created_at = now;
    std::string previous_username;

    if (found != profiles.end())
    {
        final_id = requested_id;
        created_at = JsonString(*found, "createdAt", now);
        previous_username = TrimWhitespace(JsonString(*found, "username"));
        if (method == "privateKey" && hosts.is_array())
        {
            for (const auto& host : hosts)
            {
                if (host.is_object() && JsonString(host, "protocol", "ssh") == "telnet" &&
                    TrimWhitespace(JsonString(host, "credentialId")) == final_id)
                {
                    throw std::invalid_argument("该凭据正被 Telnet 主机使用，不能切换为私钥认证。");
                }
            }
        }
        std::optional<nlohmann::json> existing_secret;
        if (vault.contains(final_id) && vault[final_id].is_object())
        {
            existing_secret = DecryptCredential(key_path, final_id, vault[final_id]);
        }
        if (method == "password")
        {
            if (!password.empty())
            {
                final_password = password;
            }
            else if (existing_secret && JsonString(*existing_secret, "method") == "password" &&
                     !JsonString(*existing_secret, "password").empty())
            {
                final_password = JsonString(*existing_secret, "password");
            }
            else
            {
                throw std::invalid_argument("请输入密码。");
            }
        }
        else
        {
            if (!private_key.empty())
            {
                final_private_key = private_key;
                final_passphrase = clear_passphrase ? "" : passphrase;
            }
            else if (existing_secret && JsonString(*existing_secret, "method") == "privateKey" &&
                     !JsonString(*existing_secret, "privateKey").empty())
            {
                final_private_key = JsonString(*existing_secret, "privateKey");
                if (clear_passphrase)
                {
                    final_passphrase.clear();
                }
                else if (!passphrase.empty())
                {
                    final_passphrase = passphrase;
                }
                else
                {
                    final_passphrase = JsonString(*existing_secret, "passphrase");
                }
            }
            else
            {
                throw std::invalid_argument("请输入私钥内容。");
            }
        }
    }
    else
    {
        final_id = requested_id.empty() ? RandomCredentialId() : requested_id;
        while (vault.contains(final_id))
        {
            final_id = RandomCredentialId();
        }
        if (method == "password")
        {
            if (password.empty()) throw std::invalid_argument("请输入密码。");
            final_password = password;
        }
        else
        {
            if (private_key.empty()) throw std::invalid_argument("请输入私钥内容。");
            final_private_key = private_key;
            final_passphrase = clear_passphrase ? "" : passphrase;
        }
    }

    vault[final_id] = EncryptCredential(key_path, final_id, {
        {"method", method},
        {"password", method == "password" ? final_password : ""},
        {"privateKey", method == "privateKey" ? final_private_key : ""},
        {"passphrase", method == "privateKey" ? final_passphrase : ""},
    });

    nlohmann::json stored_profile = {
        {"id", final_id},
        {"name", name},
        {"method", method},
        {"username", username},
        {"hasPassphrase", method == "privateKey" && !final_passphrase.empty()},
        {"createdAt", created_at},
        {"updatedAt", now},
    };
    if (found != profiles.end())
    {
        *found = stored_profile;
    }
    else
    {
        profiles.push_back(stored_profile);
    }

    bool hosts_changed = false;
    int used_by_count = 0;
    if (hosts.is_array())
    {
        for (auto& host : hosts)
        {
            if (!host.is_object()) continue;
            if (TrimWhitespace(JsonString(host, "credentialId")) == final_id)
            {
                used_by_count += 1;
                if (username.empty() && !previous_username.empty() &&
                    JsonString(host, "protocol", "ssh") == "ssh" &&
                    TrimWhitespace(JsonString(host, "username")).empty())
                {
                    host["username"] = previous_username;
                    hosts_changed = true;
                }
            }
        }
    }

    SaveBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), vault);
    SaveBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), profiles);
    if (hosts_changed)
    {
        SaveBusinessJsonUnlocked("sshHosts", hosts);
    }
    ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);

    stored_profile["usedByCount"] = used_by_count;
    return stored_profile;
}

bool ConfigStore::DeleteSshCredentialProfile(const std::string& id)
{
    const auto target_id = TrimWhitespace(id);
    if (target_id.empty())
    {
        return false;
    }
    std::lock_guard lock(mutex_);
    auto profiles = LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array());
    auto vault = LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object());
    auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());

    bool deleted = false;
    std::string deleted_username;
    if (profiles.is_array())
    {
        for (auto it = profiles.begin(); it != profiles.end();)
        {
            if (it->is_object() && TrimWhitespace(JsonString(*it, "id")) == target_id)
            {
                deleted_username = TrimWhitespace(JsonString(*it, "username"));
                it = profiles.erase(it);
                deleted = true;
            }
            else
            {
                ++it;
            }
        }
    }
    if (vault.is_object() && vault.erase(target_id) > 0)
    {
        deleted = true;
    }
    bool hosts_changed = false;
    if (hosts.is_array())
    {
        for (auto& host : hosts)
        {
            if (!host.is_object()) continue;
            if (TrimWhitespace(JsonString(host, "credentialId")) == target_id)
            {
                host["credentialId"] = "";
                if (!deleted_username.empty() && TrimWhitespace(JsonString(host, "username")).empty())
                {
                    host["username"] = deleted_username;
                }
                hosts_changed = true;
            }
        }
    }
    if (!deleted && !hosts_changed)
    {
        return false;
    }
    SaveBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), profiles);
    SaveBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), vault);
    if (hosts_changed)
    {
        SaveBusinessJsonUnlocked("sshHosts", hosts);
    }
    ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

nlohmann::json ConfigStore::LoadSshProxyProfiles()
{
    std::lock_guard lock(mutex_);
    const auto proxies = LoadBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), nlohmann::json::array());
    const auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());
    const auto vault = LoadBusinessJsonUnlocked(std::string(kSshProxyVaultKey), nlohmann::json::object());

    std::unordered_map<std::string, int> usage_counts;
    if (hosts.is_array())
    {
        for (const auto& host : hosts)
        {
            if (!host.is_object()) continue;
            const auto proxy_id = TrimWhitespace(JsonString(host, "proxyId"));
            if (!proxy_id.empty()) usage_counts[proxy_id] += 1;
        }
    }

    auto result = nlohmann::json::array();
    if (proxies.is_array())
    {
        for (const auto& item : proxies)
        {
            if (!item.is_object()) continue;
            const auto id = TrimWhitespace(JsonString(item, "id"));
            const auto type = JsonString(item, "type");
            const auto host = TrimWhitespace(JsonString(item, "host"));
            const auto port = std::clamp(JsonInt(item, "port", 0), 0, 65535);
            if (id.empty() || (type != "socks5" && type != "http") || host.empty() || port < 1) continue;
            const bool has_password = vault.is_object() && vault.contains(id) && vault[id].is_object();
            result.push_back({
                {"id", id},
                {"name", TruncateUtf8(TrimWhitespace(JsonString(item, "name")), 120)},
                {"type", type},
                {"host", host},
                {"port", port},
                {"username", TruncateUtf8(TrimWhitespace(JsonString(item, "username")), 128)},
                {"hasPassword", has_password},
                {"usedByCount", usage_counts[id]},
                {"createdAt", JsonString(item, "createdAt")},
                {"updatedAt", JsonString(item, "updatedAt")},
            });
        }
    }
    return result;
}

nlohmann::json ConfigStore::SaveSshProxyProfile(const nlohmann::json& profile)
{
    if (!profile.is_object())
    {
        throw std::invalid_argument("代理配置参数无效。");
    }
    const auto requested_id = TrimWhitespace(JsonString(profile, "id"));
    auto name = TruncateUtf8(TrimWhitespace(JsonString(profile, "name")), 120);
    const auto type = JsonString(profile, "type");
    const auto host = TruncateUtf8(TrimWhitespace(JsonString(profile, "host")), 255);
    const auto port = JsonInt(profile, "port", 0);
    const auto username = TruncateUtf8(TrimWhitespace(JsonString(profile, "username")), 128);
    const auto password = JsonString(profile, "password");
    const auto clear_password = JsonBool(profile, "clearPassword", false);

    if (type != "socks5" && type != "http")
    {
        throw std::invalid_argument("不支持的代理协议类型，仅支持 SOCKS5 和 HTTP。");
    }
    if (host.empty())
    {
        throw std::invalid_argument("代理服务器地址不能为空。");
    }
    if (port < 1 || port > 65535)
    {
        throw std::invalid_argument("代理端口必须在 1 到 65535 之间。");
    }
    if (name.empty())
    {
        name = TruncateUtf8(host + ":" + std::to_string(port), 120);
    }

    std::lock_guard lock(mutex_);
    auto proxies = LoadBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), nlohmann::json::array());
    if (!proxies.is_array()) proxies = nlohmann::json::array();
    auto vault = LoadBusinessJsonUnlocked(std::string(kSshProxyVaultKey), nlohmann::json::object());
    if (!vault.is_object()) vault = nlohmann::json::object();
    const auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());

    auto found = proxies.end();
    if (!requested_id.empty())
    {
        found = std::find_if(proxies.begin(), proxies.end(), [&](const auto& item) {
            return item.is_object() && TrimWhitespace(JsonString(item, "id")) == requested_id;
        });
    }

    const auto key_path = DatabasePathForConfigJson(LoadJsonUnlocked()).parent_path() / "ssh" / "vault.key";
    const auto now = CurrentIsoUtcTimestamp();

    std::string final_id;
    std::string created_at = now;
    if (found != proxies.end())
    {
        final_id = requested_id;
        created_at = JsonString(*found, "createdAt", now);
    }
    else
    {
        final_id = requested_id.empty() ? RandomProxyId() : requested_id;
        while (std::any_of(proxies.begin(), proxies.end(), [&](const auto& item) {
            return item.is_object() && TrimWhitespace(JsonString(item, "id")) == final_id;
        }))
        {
            final_id = RandomProxyId();
        }
    }

    const std::string aad = "proxy:" + final_id;
    if (clear_password)
    {
        vault.erase(final_id);
    }
    else if (!password.empty())
    {
        vault[final_id] = EncryptCredential(key_path, aad, {{"password", password}});
    }
    const bool has_password = vault.contains(final_id) && vault[final_id].is_object();

    nlohmann::json stored = {
        {"id", final_id},
        {"name", name},
        {"type", type},
        {"host", host},
        {"port", port},
        {"username", username},
        {"hasPassword", has_password},
        {"createdAt", created_at},
        {"updatedAt", now},
    };
    if (found != proxies.end())
    {
        *found = stored;
    }
    else
    {
        proxies.push_back(stored);
    }

    int used_by_count = 0;
    if (hosts.is_array())
    {
        for (const auto& item : hosts)
        {
            if (item.is_object() && TrimWhitespace(JsonString(item, "proxyId")) == final_id)
            {
                used_by_count += 1;
            }
        }
    }

    SaveBusinessJsonUnlocked(std::string(kSshProxyVaultKey), vault);
    SaveBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), proxies);
    ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);

    stored["usedByCount"] = used_by_count;
    return stored;
}

bool ConfigStore::DeleteSshProxyProfile(const std::string& id)
{
    const auto target_id = TrimWhitespace(id);
    if (target_id.empty()) return false;
    std::lock_guard lock(mutex_);
    auto proxies = LoadBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), nlohmann::json::array());
    auto vault = LoadBusinessJsonUnlocked(std::string(kSshProxyVaultKey), nlohmann::json::object());
    auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());

    bool deleted = false;
    if (proxies.is_array())
    {
        const auto original_size = proxies.size();
        proxies.erase(std::remove_if(proxies.begin(), proxies.end(), [&](const auto& item) {
            return item.is_object() && TrimWhitespace(JsonString(item, "id")) == target_id;
        }), proxies.end());
        deleted = proxies.size() != original_size;
    }
    if (vault.is_object() && vault.erase(target_id) > 0)
    {
        deleted = true;
    }
    bool hosts_changed = false;
    if (hosts.is_array())
    {
        for (auto& host : hosts)
        {
            if (host.is_object() && TrimWhitespace(JsonString(host, "proxyId")) == target_id)
            {
                host["proxyId"] = "";
                hosts_changed = true;
            }
        }
    }
    if (!deleted && !hosts_changed) return false;
    SaveBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), proxies);
    SaveBusinessJsonUnlocked(std::string(kSshProxyVaultKey), vault);
    if (hosts_changed)
    {
        SaveBusinessJsonUnlocked("sshHosts", hosts);
    }
    ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

std::optional<nlohmann::json> ConfigStore::LoadSshProxyForHost(const nlohmann::json& host)
{
    if (!host.is_object()) return std::nullopt;
    const auto proxy_id = TrimWhitespace(JsonString(host, "proxyId"));
    if (proxy_id.empty()) return std::nullopt;

    std::lock_guard lock(mutex_);
    const auto proxies = LoadBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), nlohmann::json::array());
    if (!proxies.is_array()) return std::nullopt;
    for (const auto& item : proxies)
    {
        if (!item.is_object() || TrimWhitespace(JsonString(item, "id")) != proxy_id) continue;
        const auto type = JsonString(item, "type");
        const auto proxy_host = TrimWhitespace(JsonString(item, "host"));
        const auto port = std::clamp(JsonInt(item, "port", 0), 0, 65535);
        if ((type != "socks5" && type != "http") || proxy_host.empty() || port < 1) return std::nullopt;
        std::string password;
        const auto vault = LoadBusinessJsonUnlocked(std::string(kSshProxyVaultKey), nlohmann::json::object());
        if (vault.is_object() && vault.contains(proxy_id) && vault[proxy_id].is_object())
        {
            const auto key_path = DatabasePathForConfigJson(LoadJsonUnlocked()).parent_path() / "ssh" / "vault.key";
            const auto decrypted = DecryptCredential(key_path, "proxy:" + proxy_id, vault[proxy_id]);
            password = JsonString(decrypted, "password");
        }
        return nlohmann::json{
            {"id", proxy_id},
            {"name", JsonString(item, "name")},
            {"type", type},
            {"host", proxy_host},
            {"port", port},
            {"username", TrimWhitespace(JsonString(item, "username"))},
            {"password", password},
        };
    }
    return std::nullopt;
}

bool ConfigStore::HostHasSshCredential(const nlohmann::json& host)
{
    if (!host.is_object())
    {
        return false;
    }
    const auto credential_id = TrimWhitespace(JsonString(host, "credentialId"));
    if (credential_id.empty())
    {
        return false;
    }
    std::lock_guard lock(mutex_);
    const auto vault = LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object());
    return vault.is_object() && vault.contains(credential_id) && vault[credential_id].is_object();
}

std::optional<nlohmann::json> ConfigStore::LoadSshCredentialForHost(const nlohmann::json& host,
                                                                    std::string* resolved_username)
{
    if (!host.is_object())
    {
        if (resolved_username) resolved_username->clear();
        return std::nullopt;
    }
    std::lock_guard lock(mutex_);
    const auto host_username = TrimWhitespace(JsonString(host, "username"));
    const auto credential_id = TrimWhitespace(JsonString(host, "credentialId"));
    if (credential_id.empty())
    {
        if (resolved_username) *resolved_username = host_username;
        return std::nullopt;
    }

    std::string profile_username;
    const auto profiles = LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array());
    if (profiles.is_array())
    {
        for (const auto& profile : profiles)
        {
            if (profile.is_object() && TrimWhitespace(JsonString(profile, "id")) == credential_id)
            {
                profile_username = TrimWhitespace(JsonString(profile, "username"));
                break;
            }
        }
    }
    if (resolved_username)
    {
        *resolved_username = !host_username.empty() ? host_username : profile_username;
    }
    const auto vault = LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object());
    if (!vault.is_object() || !vault.contains(credential_id) || !vault[credential_id].is_object())
    {
        return std::nullopt;
    }
    const auto key_path = DatabasePathForConfigJson(LoadJsonUnlocked()).parent_path() / "ssh" / "vault.key";
    return DecryptCredential(key_path, credential_id, vault[credential_id]);
}

std::string ConfigStore::SaveHostSessionCredential(const std::string& host_id, const nlohmann::json& credential)
{
    if (host_id.empty() || !credential.is_object())
    {
        throw std::invalid_argument("SSH 凭据不能为空。");
    }
    const auto method = JsonString(credential, "method");
    const auto password = JsonString(credential, "password");
    const auto private_key = JsonString(credential, "privateKey");
    const auto passphrase = JsonString(credential, "passphrase");
    if ((method != "password" && method != "privateKey") ||
        (method == "password" && password.empty()) || (method == "privateKey" && private_key.empty()))
    {
        throw std::invalid_argument("SSH 凭据内容无效。");
    }

    std::lock_guard lock(mutex_);
    auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());
    auto profiles = LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array());
    auto vault = LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object());
    if (!profiles.is_array()) profiles = nlohmann::json::array();
    if (!vault.is_object()) vault = nlohmann::json::object();

    std::string host_name;
    std::string host_username;
    nlohmann::json* matched_host = nullptr;
    if (hosts.is_array())
    {
        for (auto& host : hosts)
        {
            if (host.is_object() && JsonString(host, "id") == host_id)
            {
                matched_host = &host;
                host_name = TrimWhitespace(JsonString(host, "name"));
                if (host_name.empty()) host_name = TrimWhitespace(JsonString(host, "host"));
                host_username = TrimWhitespace(JsonString(host, "username"));
                break;
            }
        }
    }

    std::string new_id;
    do
    {
        new_id = RandomCredentialId();
    } while (vault.contains(new_id));

    const auto key_path = DatabasePathForConfigJson(LoadJsonUnlocked()).parent_path() / "ssh" / "vault.key";
    vault[new_id] = EncryptCredential(key_path, new_id, {
        {"method", method},
        {"password", method == "password" ? password : ""},
        {"privateKey", method == "privateKey" ? private_key : ""},
        {"passphrase", method == "privateKey" ? passphrase : ""},
    });

    const auto now = CurrentIsoUtcTimestamp();
    profiles.push_back({
        {"id", new_id},
        {"name", TruncateUtf8(host_name.empty() ? host_id : host_name, 120)},
        {"method", method},
        {"username", TruncateUtf8(host_username, 128)},
        {"hasPassphrase", method == "privateKey" && !passphrase.empty()},
        {"createdAt", now},
        {"updatedAt", now},
    });

    if (matched_host)
    {
        (*matched_host)["credentialId"] = new_id;
        (*matched_host)["useAgent"] = false;
        SaveBusinessJsonUnlocked("sshHosts", hosts);
    }
    SaveBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), vault);
    SaveBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), profiles);
    ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);
    return new_id;
}

std::uint64_t ConfigStore::SshConfigRevision() const noexcept
{
    return ssh_config_revision_.load(std::memory_order_relaxed);
}

nlohmann::json ConfigStore::LoadAuthenticatorEntries()
{
    std::lock_guard lock(mutex_);
    const auto vault = LoadBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), nlohmann::json::object());
    auto entries = nlohmann::json::array();
    if (!vault.is_object())
    {
        return entries;
    }
    const auto database_path = DatabasePathForConfigJson(LoadJsonUnlocked());
    const auto key_path = database_path.parent_path() / "authenticator" / "vault.key";
    for (const auto& [id, envelope] : vault.items())
    {
        if (!envelope.is_object()) continue;
        auto entry = DecryptCredential(key_path, id, envelope);
        entry["id"] = id;
        entries.push_back(std::move(entry));
    }
    return entries;
}

void ConfigStore::SaveAuthenticatorEntry(const nlohmann::json& entry)
{
    if (!entry.is_object()) throw std::invalid_argument("认证器条目不能为空。");
    const auto id = JsonString(entry, "id");
    const auto name = JsonString(entry, "name");
    const auto secret = JsonString(entry, "secret");
    if (id.empty() || name.empty() || secret.empty()) throw std::invalid_argument("认证器条目内容不完整。");
    std::lock_guard lock(mutex_);
    auto vault = LoadBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), nlohmann::json::object());
    if (!vault.is_object()) vault = nlohmann::json::object();
    const auto database_path = DatabasePathForConfigJson(LoadJsonUnlocked());
    vault[id] = EncryptCredential(database_path.parent_path() / "authenticator" / "vault.key", id, entry);
    SaveBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), vault);
}

void ConfigStore::DeleteAuthenticatorEntry(const std::string& id)
{
    std::lock_guard lock(mutex_);
    auto vault = LoadBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), nlohmann::json::object());
    if (!vault.is_object() || vault.erase(id) == 0) return;
    SaveBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), vault);
}

nlohmann::json ConfigStore::LoadAiProfiles()
{
    std::lock_guard lock(mutex_);
    const auto profiles = LoadBusinessJsonUnlocked(std::string(kAiProfilesKey), nlohmann::json::array());
    const auto vault = LoadBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), nlohmann::json::object());

    auto result = nlohmann::json::array();
    bool has_default = false;
    if (profiles.is_array())
    {
        for (const auto& item : profiles)
        {
            if (!item.is_object()) continue;
            const auto id = TrimWhitespace(JsonString(item, "id"));
            const auto base_url = TrimWhitespace(JsonString(item, "baseUrl"));
            const auto model = TrimWhitespace(JsonString(item, "model"));
            if (id.empty() || !IsHttpOrHttpsUrl(base_url) || model.empty()) continue;
            const auto provider = JsonString(item, "provider", "openai-compatible");
            const bool is_default = JsonBool(item, "isDefault", false) && !has_default;
            if (is_default) has_default = true;
            const bool has_api_key = vault.is_object() && vault.contains(id) && vault[id].is_object();
            result.push_back({
                {"id", id},
                {"name", TruncateUtf8(TrimWhitespace(JsonString(item, "name", model)), 120)},
                {"provider", provider.empty() ? "openai-compatible" : provider},
                {"baseUrl", TruncateUtf8(base_url, 512)},
                {"model", TruncateUtf8(model, 200)},
                {"hasApiKey", has_api_key},
                {"proxy", TruncateUtf8(TrimWhitespace(JsonString(item, "proxy")), 256)},
                {"verifyTls", JsonBool(item, "verifyTls", true)},
                {"temperature", std::clamp(JsonDouble(item, "temperature", 0.2), 0.0, 2.0)},
                {"maxTokens", std::clamp(JsonInt(item, "maxTokens", 2048), 64, 32768)},
                {"timeoutSeconds", std::clamp(JsonInt(item, "timeoutSeconds", 90), 5, 600)},
                {"isDefault", is_default},
                {"createdAt", JsonString(item, "createdAt")},
                {"updatedAt", JsonString(item, "updatedAt")},
            });
        }
    }
    if (!result.empty() && !has_default)
    {
        result[0]["isDefault"] = true;
    }
    return result;
}

nlohmann::json ConfigStore::SaveAiProfile(const nlohmann::json& profile)
{
    if (!profile.is_object())
    {
        throw std::invalid_argument("AI 模型配置参数无效。");
    }

    const auto requested_id = TrimWhitespace(JsonString(profile, "id"));
    auto name = TruncateUtf8(TrimWhitespace(JsonString(profile, "name")), 120);
    auto provider = TrimWhitespace(JsonString(profile, "provider", "openai-compatible"));
    if (provider.empty()) provider = "openai-compatible";
    if (provider != "openai-compatible")
    {
        throw std::invalid_argument("当前仅支持 OpenAI 兼容协议（openai-compatible）。");
    }

    auto base_url = TruncateUtf8(TrimWhitespace(JsonString(profile, "baseUrl")), 512);
    while (base_url.size() > 8 && base_url.back() == '/')
    {
        base_url.pop_back();
    }
    const auto model = TruncateUtf8(TrimWhitespace(JsonString(profile, "model")), 200);
    const auto api_key = TrimWhitespace(JsonString(profile, "apiKey"));
    const auto clear_api_key = JsonBool(profile, "clearApiKey", false);
    const auto proxy = TruncateUtf8(TrimWhitespace(JsonString(profile, "proxy")), 256);
    const auto verify_tls = JsonBool(profile, "verifyTls", true);
    const auto temperature = std::clamp(JsonDouble(profile, "temperature", 0.2), 0.0, 2.0);
    const auto max_tokens = std::clamp(JsonInt(profile, "maxTokens", 2048), 64, 32768);
    const auto timeout_seconds = std::clamp(JsonInt(profile, "timeoutSeconds", 90), 5, 600);
    const bool request_default = JsonBool(profile, "isDefault", false);

    if (!IsHttpOrHttpsUrl(base_url))
    {
        throw std::invalid_argument("API 地址必须以 http:// 或 https:// 开头。");
    }
    if (model.empty())
    {
        throw std::invalid_argument("模型名称不能为空。");
    }
    if (name.empty())
    {
        name = TruncateUtf8(model, 120);
    }

    std::lock_guard lock(mutex_);
    auto profiles = LoadBusinessJsonUnlocked(std::string(kAiProfilesKey), nlohmann::json::array());
    if (!profiles.is_array()) profiles = nlohmann::json::array();
    auto vault = LoadBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), nlohmann::json::object());
    if (!vault.is_object()) vault = nlohmann::json::object();

    auto found = profiles.end();
    if (!requested_id.empty())
    {
        found = std::find_if(profiles.begin(), profiles.end(), [&](const auto& item) {
            return item.is_object() && TrimWhitespace(JsonString(item, "id")) == requested_id;
        });
    }

    const auto key_path = DatabasePathForConfigJson(LoadJsonUnlocked()).parent_path() / "ai" / "vault.key";
    const auto now = CurrentIsoUtcTimestamp();

    std::string final_id;
    std::string created_at = now;
    bool was_default = false;
    if (found != profiles.end())
    {
        final_id = requested_id;
        created_at = JsonString(*found, "createdAt", now);
        was_default = JsonBool(*found, "isDefault", false);
    }
    else
    {
        final_id = requested_id.empty() ? RandomAiProfileId() : requested_id;
        while (std::any_of(profiles.begin(), profiles.end(), [&](const auto& item) {
            return item.is_object() && TrimWhitespace(JsonString(item, "id")) == final_id;
        }))
        {
            final_id = RandomAiProfileId();
        }
    }

    const std::string aad = "ai:" + final_id;
    if (clear_api_key)
    {
        vault.erase(final_id);
    }
    else if (!api_key.empty())
    {
        vault[final_id] = EncryptCredential(key_path, aad, {{"apiKey", api_key}});
    }
    const bool has_api_key = vault.contains(final_id) && vault[final_id].is_object();

    const bool effective_default = request_default || profiles.empty() || (was_default && profiles.size() == 1);
    if (effective_default)
    {
        for (auto& item : profiles)
        {
            if (item.is_object()) item["isDefault"] = false;
        }
    }

    nlohmann::json stored = {
        {"id", final_id},
        {"name", name},
        {"provider", provider},
        {"baseUrl", base_url},
        {"model", model},
        {"hasApiKey", has_api_key},
        {"proxy", proxy},
        {"verifyTls", verify_tls},
        {"temperature", temperature},
        {"maxTokens", max_tokens},
        {"timeoutSeconds", timeout_seconds},
        {"isDefault", effective_default},
        {"createdAt", created_at},
        {"updatedAt", now},
    };
    if (found != profiles.end())
    {
        *found = stored;
    }
    else
    {
        profiles.push_back(stored);
    }

    bool any_default = false;
    for (const auto& item : profiles)
    {
        if (item.is_object() && JsonBool(item, "isDefault", false))
        {
            any_default = true;
            break;
        }
    }
    if (!any_default && !profiles.empty() && profiles[0].is_object())
    {
        profiles[0]["isDefault"] = true;
        if (JsonString(profiles[0], "id") == final_id)
        {
            stored["isDefault"] = true;
        }
    }

    SaveBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), vault);
    SaveBusinessJsonUnlocked(std::string(kAiProfilesKey), profiles);
    return stored;
}

bool ConfigStore::DeleteAiProfile(const std::string& id)
{
    const auto target_id = TrimWhitespace(id);
    if (target_id.empty()) return false;
    std::lock_guard lock(mutex_);
    auto profiles = LoadBusinessJsonUnlocked(std::string(kAiProfilesKey), nlohmann::json::array());
    auto vault = LoadBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), nlohmann::json::object());

    bool deleted = false;
    if (profiles.is_array())
    {
        const auto original_size = profiles.size();
        profiles.erase(std::remove_if(profiles.begin(), profiles.end(), [&](const auto& item) {
            return item.is_object() && TrimWhitespace(JsonString(item, "id")) == target_id;
        }), profiles.end());
        deleted = profiles.size() != original_size;
    }
    if (vault.is_object() && vault.erase(target_id) > 0)
    {
        deleted = true;
    }
    if (!deleted) return false;

    bool any_default = false;
    if (profiles.is_array())
    {
        for (const auto& item : profiles)
        {
            if (item.is_object() && JsonBool(item, "isDefault", false))
            {
                any_default = true;
                break;
            }
        }
        if (!any_default && !profiles.empty() && profiles[0].is_object())
        {
            profiles[0]["isDefault"] = true;
        }
    }

    SaveBusinessJsonUnlocked(std::string(kAiProfilesKey), profiles);
    SaveBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), vault);
    return true;
}

std::optional<nlohmann::json> ConfigStore::LoadAiProfileSecret(const std::string& id)
{
    const auto requested_id = TrimWhitespace(id);
    std::lock_guard lock(mutex_);
    const auto profiles = LoadBusinessJsonUnlocked(std::string(kAiProfilesKey), nlohmann::json::array());
    if (!profiles.is_array() || profiles.empty()) return std::nullopt;

    const nlohmann::json* chosen = nullptr;
    if (!requested_id.empty())
    {
        for (const auto& item : profiles)
        {
            if (item.is_object() && TrimWhitespace(JsonString(item, "id")) == requested_id)
            {
                chosen = &item;
                break;
            }
        }
    }
    else
    {
        for (const auto& item : profiles)
        {
            if (item.is_object() && JsonBool(item, "isDefault", false))
            {
                chosen = &item;
                break;
            }
        }
        if (!chosen)
        {
            for (const auto& item : profiles)
            {
                if (item.is_object())
                {
                    chosen = &item;
                    break;
                }
            }
        }
    }

    if (!chosen) return std::nullopt;
    const auto profile_id = TrimWhitespace(JsonString(*chosen, "id"));
    const auto base_url = TrimWhitespace(JsonString(*chosen, "baseUrl"));
    const auto model = TrimWhitespace(JsonString(*chosen, "model"));
    if (profile_id.empty() || !IsHttpOrHttpsUrl(base_url) || model.empty()) return std::nullopt;

    std::string api_key;
    const auto vault = LoadBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), nlohmann::json::object());
    if (vault.is_object() && vault.contains(profile_id) && vault[profile_id].is_object())
    {
        const auto key_path = DatabasePathForConfigJson(LoadJsonUnlocked()).parent_path() / "ai" / "vault.key";
        const auto decrypted = DecryptCredential(key_path, "ai:" + profile_id, vault[profile_id]);
        api_key = JsonString(decrypted, "apiKey");
    }

    return nlohmann::json{
        {"id", profile_id},
        {"name", JsonString(*chosen, "name", model)},
        {"provider", JsonString(*chosen, "provider", "openai-compatible")},
        {"baseUrl", base_url},
        {"model", model},
        {"apiKey", api_key},
        {"hasApiKey", !api_key.empty()},
        {"proxy", TrimWhitespace(JsonString(*chosen, "proxy"))},
        {"verifyTls", JsonBool(*chosen, "verifyTls", true)},
        {"temperature", std::clamp(JsonDouble(*chosen, "temperature", 0.2), 0.0, 2.0)},
        {"maxTokens", std::clamp(JsonInt(*chosen, "maxTokens", 2048), 64, 32768)},
        {"timeoutSeconds", std::clamp(JsonInt(*chosen, "timeoutSeconds", 90), 5, 600)},
        {"isDefault", JsonBool(*chosen, "isDefault", false)},
    };
}

nlohmann::json ConfigStore::ExportBackupModules(const std::unordered_set<std::string>& modules)
{
    std::lock_guard lock(mutex_);
    const auto config_json = LoadJsonUnlocked();
    const auto data_root = DatabasePathForConfigJson(config_json).parent_path();
    nlohmann::json exported = nlohmann::json::object();

    if (modules.contains("ssh"))
    {
        const auto ssh_key_path = data_root / "ssh" / "vault.key";
        const auto hosts = LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array());
        const auto cred_profiles = LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array());
        const auto cred_vault = LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object());
        const auto proxy_profiles = LoadBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), nlohmann::json::array());
        const auto proxy_vault = LoadBusinessJsonUnlocked(std::string(kSshProxyVaultKey), nlohmann::json::object());
        const auto tcp_targets = LoadBusinessJsonUnlocked("tcpSerialTargets", nlohmann::json::array());
        const auto snippets = LoadBusinessJsonUnlocked("commandSnippets", nlohmann::json::array());

        nlohmann::json decrypted_creds = nlohmann::json::object();
        if (cred_vault.is_object() && !cred_vault.empty())
        {
            for (const auto& [id, envelope] : cred_vault.items())
            {
                if (!envelope.is_object()) continue;
                try
                {
                    decrypted_creds[id] = DecryptCredential(ssh_key_path, id, envelope);
                }
                catch (...)
                {
                    // Skip unreadable legacy entries rather than aborting full backup.
                }
            }
        }

        nlohmann::json decrypted_proxies = nlohmann::json::object();
        if (proxy_vault.is_object() && !proxy_vault.empty())
        {
            for (const auto& [id, envelope] : proxy_vault.items())
            {
                if (!envelope.is_object()) continue;
                try
                {
                    decrypted_proxies[id] = DecryptCredential(ssh_key_path, "proxy:" + id, envelope);
                }
                catch (...)
                {
                }
            }
        }

        exported["ssh"] = {
            {"hosts", hosts.is_array() ? hosts : nlohmann::json::array()},
            {"credentialProfiles", cred_profiles.is_array() ? cred_profiles : nlohmann::json::array()},
            {"credentials", std::move(decrypted_creds)},
            {"proxyProfiles", proxy_profiles.is_array() ? proxy_profiles : nlohmann::json::array()},
            {"proxySecrets", std::move(decrypted_proxies)},
            {"tcpSerialTargets", tcp_targets.is_array() ? tcp_targets : nlohmann::json::array()},
            {"commandSnippets", snippets.is_array() ? snippets : nlohmann::json::array()},
        };
    }

    if (modules.contains("authenticator"))
    {
        const auto auth_key_path = data_root / "authenticator" / "vault.key";
        const auto vault = LoadBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), nlohmann::json::object());
        nlohmann::json entries = nlohmann::json::array();
        if (vault.is_object() && !vault.empty())
        {
            for (const auto& [id, envelope] : vault.items())
            {
                if (!envelope.is_object()) continue;
                try
                {
                    auto entry = DecryptCredential(auth_key_path, id, envelope);
                    entry["id"] = id;
                    entries.push_back(std::move(entry));
                }
                catch (...)
                {
                }
            }
        }
        exported["authenticator"] = {
            {"entries", std::move(entries)},
        };
    }

    if (modules.contains("ai"))
    {
        const auto ai_key_path = data_root / "ai" / "vault.key";
        const auto profiles = LoadBusinessJsonUnlocked(std::string(kAiProfilesKey), nlohmann::json::array());
        const auto vault = LoadBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), nlohmann::json::object());
        nlohmann::json decrypted_secrets = nlohmann::json::object();
        if (vault.is_object() && !vault.empty())
        {
            for (const auto& [id, envelope] : vault.items())
            {
                if (!envelope.is_object()) continue;
                try
                {
                    decrypted_secrets[id] = DecryptCredential(ai_key_path, "ai:" + id, envelope);
                }
                catch (...)
                {
                }
            }
        }
        exported["ai"] = {
            {"profiles", profiles.is_array() ? profiles : nlohmann::json::array()},
            {"secrets", std::move(decrypted_secrets)},
        };
    }

    if (modules.contains("timeManager"))
    {
        exported["timeManager"] = NormalizeTimeManagerState(
            LoadBusinessJsonUnlocked("timeManagerState", BuildDefaultTimeManagerStateJson()));
    }

    if (modules.contains("habits"))
    {
        exported["habits"] = NormalizeHabitState(
            LoadBusinessJsonUnlocked("habitState", BuildDefaultHabitStateJson()));
    }

    if (modules.contains("transfer"))
    {
        const auto found = config_json.find("transferServer");
        exported["transfer"] =
            (found != config_json.end() && found->is_object()) ? *found : nlohmann::json::object();
    }

    return exported;
}

nlohmann::json ConfigStore::ImportBackupModules(const nlohmann::json& data,
                                                const std::unordered_set<std::string>& modules,
                                                bool merge)
{
    if (!data.is_object())
    {
        throw std::invalid_argument("备份数据格式无效。");
    }

    auto merge_array_by_id = [](const nlohmann::json& existing, const nlohmann::json& incoming) -> nlohmann::json {
        nlohmann::json result = existing.is_array() ? existing : nlohmann::json::array();
        std::unordered_map<std::string, std::size_t> index_by_id;
        for (std::size_t i = 0; i < result.size(); ++i)
        {
            if (result[i].is_object())
            {
                const auto id = TrimWhitespace(JsonString(result[i], "id"));
                if (!id.empty()) index_by_id[id] = i;
            }
        }
        if (incoming.is_array())
        {
            for (const auto& item : incoming)
            {
                if (!item.is_object()) continue;
                const auto id = TrimWhitespace(JsonString(item, "id"));
                if (!id.empty() && index_by_id.contains(id))
                {
                    result[index_by_id[id]] = item;
                }
                else
                {
                    if (!id.empty()) index_by_id[id] = result.size();
                    result.push_back(item);
                }
            }
        }
        return result;
    };

    std::lock_guard lock(mutex_);
    auto config_json = LoadJsonUnlocked();
    const auto data_root = DatabasePathForConfigJson(config_json).parent_path();
    nlohmann::json report = nlohmann::json::object();

    if (modules.contains("ssh") && data.contains("ssh") && data["ssh"].is_object())
    {
        const auto& section = data["ssh"];
        const auto ssh_key_path = data_root / "ssh" / "vault.key";

        const auto incoming_hosts = section.contains("hosts") && section["hosts"].is_array()
                                        ? section["hosts"]
                                        : nlohmann::json::array();
        const auto incoming_cred_profiles =
            section.contains("credentialProfiles") && section["credentialProfiles"].is_array()
                ? section["credentialProfiles"]
                : nlohmann::json::array();
        const auto incoming_proxy_profiles =
            section.contains("proxyProfiles") && section["proxyProfiles"].is_array()
                ? section["proxyProfiles"]
                : nlohmann::json::array();
        const auto incoming_tcp = section.contains("tcpSerialTargets") && section["tcpSerialTargets"].is_array()
                                      ? section["tcpSerialTargets"]
                                      : nlohmann::json::array();
        const auto incoming_snippets = section.contains("commandSnippets") && section["commandSnippets"].is_array()
                                           ? section["commandSnippets"]
                                           : nlohmann::json::array();

        const auto final_hosts =
            merge ? merge_array_by_id(LoadBusinessJsonUnlocked("sshHosts", nlohmann::json::array()), incoming_hosts)
                  : incoming_hosts;
        const auto final_cred_profiles =
            merge ? merge_array_by_id(
                        LoadBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), nlohmann::json::array()),
                        incoming_cred_profiles)
                  : incoming_cred_profiles;
        const auto final_proxy_profiles =
            merge ? merge_array_by_id(
                        LoadBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), nlohmann::json::array()),
                        incoming_proxy_profiles)
                  : incoming_proxy_profiles;
        const auto final_tcp =
            merge ? merge_array_by_id(LoadBusinessJsonUnlocked("tcpSerialTargets", nlohmann::json::array()), incoming_tcp)
                  : incoming_tcp;
        const auto final_snippets =
            merge ? merge_array_by_id(LoadBusinessJsonUnlocked("commandSnippets", nlohmann::json::array()),
                                      incoming_snippets)
                  : incoming_snippets;

        nlohmann::json cred_vault =
            merge ? LoadBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), nlohmann::json::object())
                  : nlohmann::json::object();
        if (!cred_vault.is_object()) cred_vault = nlohmann::json::object();
        int restored_creds = 0;
        if (section.contains("credentials") && section["credentials"].is_object())
        {
            for (const auto& [id, secret] : section["credentials"].items())
            {
                if (id.empty() || !secret.is_object()) continue;
                cred_vault[id] = EncryptCredential(ssh_key_path, id, secret);
                ++restored_creds;
            }
        }

        nlohmann::json proxy_vault =
            merge ? LoadBusinessJsonUnlocked(std::string(kSshProxyVaultKey), nlohmann::json::object())
                  : nlohmann::json::object();
        if (!proxy_vault.is_object()) proxy_vault = nlohmann::json::object();
        int restored_proxy_secrets = 0;
        if (section.contains("proxySecrets") && section["proxySecrets"].is_object())
        {
            for (const auto& [id, secret] : section["proxySecrets"].items())
            {
                if (id.empty() || !secret.is_object()) continue;
                proxy_vault[id] = EncryptCredential(ssh_key_path, "proxy:" + id, secret);
                ++restored_proxy_secrets;
            }
        }

        SaveBusinessJsonUnlocked("sshHosts", final_hosts);
        SaveBusinessJsonUnlocked(std::string(kSshCredentialProfilesKey), final_cred_profiles);
        SaveBusinessJsonUnlocked(std::string(kSshCredentialVaultKey), cred_vault);
        SaveBusinessJsonUnlocked(std::string(kSshProxyProfilesKey), final_proxy_profiles);
        SaveBusinessJsonUnlocked(std::string(kSshProxyVaultKey), proxy_vault);
        SaveBusinessJsonUnlocked("tcpSerialTargets", final_tcp);
        SaveBusinessJsonUnlocked("commandSnippets", NormalizeCommandSnippets(final_snippets));
        ssh_config_revision_.fetch_add(1, std::memory_order_relaxed);

        report["ssh"] = {
            {"hosts", incoming_hosts.size()},
            {"credentials", restored_creds},
            {"proxies", incoming_proxy_profiles.size()},
            {"proxySecrets", restored_proxy_secrets},
            {"tcpSerialTargets", incoming_tcp.size()},
            {"commandSnippets", incoming_snippets.size()},
        };
    }

    if (modules.contains("authenticator") && data.contains("authenticator") && data["authenticator"].is_object())
    {
        const auto& section = data["authenticator"];
        const auto auth_key_path = data_root / "authenticator" / "vault.key";
        nlohmann::json vault =
            merge ? LoadBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), nlohmann::json::object())
                  : nlohmann::json::object();
        if (!vault.is_object()) vault = nlohmann::json::object();

        int count = 0;
        if (section.contains("entries") && section["entries"].is_array())
        {
            for (const auto& entry : section["entries"])
            {
                if (!entry.is_object()) continue;
                const auto id = TrimWhitespace(JsonString(entry, "id"));
                const auto name = JsonString(entry, "name");
                const auto secret = JsonString(entry, "secret");
                if (id.empty() || name.empty() || secret.empty()) continue;
                vault[id] = EncryptCredential(auth_key_path, id, entry);
                ++count;
            }
        }
        SaveBusinessJsonUnlocked(std::string(kAuthenticatorVaultKey), vault);
        report["authenticator"] = {{"entries", count}};
    }

    if (modules.contains("ai") && data.contains("ai") && data["ai"].is_object())
    {
        const auto& section = data["ai"];
        const auto ai_key_path = data_root / "ai" / "vault.key";
        const auto incoming_profiles = section.contains("profiles") && section["profiles"].is_array()
                                           ? section["profiles"]
                                           : nlohmann::json::array();
        const auto final_profiles =
            merge ? merge_array_by_id(LoadBusinessJsonUnlocked(std::string(kAiProfilesKey), nlohmann::json::array()),
                                      incoming_profiles)
                  : incoming_profiles;

        nlohmann::json vault =
            merge ? LoadBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), nlohmann::json::object())
                  : nlohmann::json::object();
        if (!vault.is_object()) vault = nlohmann::json::object();
        int secret_count = 0;
        if (section.contains("secrets") && section["secrets"].is_object())
        {
            for (const auto& [id, secret] : section["secrets"].items())
            {
                if (id.empty() || !secret.is_object()) continue;
                vault[id] = EncryptCredential(ai_key_path, "ai:" + id, secret);
                ++secret_count;
            }
        }
        SaveBusinessJsonUnlocked(std::string(kAiProfilesKey), final_profiles);
        SaveBusinessJsonUnlocked(std::string(kAiSecretsVaultKey), vault);
        report["ai"] = {{"profiles", incoming_profiles.size()}, {"secrets", secret_count}};
    }

    if (modules.contains("timeManager") && data.contains("timeManager") && data["timeManager"].is_object())
    {
        const auto normalized = NormalizeTimeManagerState(data["timeManager"]);
        SaveBusinessJsonUnlocked("timeManagerState", normalized);
        report["timeManager"] = {
            {"boards", normalized.contains("boards") && normalized["boards"].is_array() ? normalized["boards"].size() : 0},
            {"tasks", normalized.contains("tasks") && normalized["tasks"].is_array() ? normalized["tasks"].size() : 0},
        };
    }

    if (modules.contains("habits") && data.contains("habits") && data["habits"].is_object())
    {
        const auto normalized = NormalizeHabitState(data["habits"]);
        SaveBusinessJsonUnlocked("habitState", normalized);
        report["habits"] = {
            {"habits", normalized.contains("habits") && normalized["habits"].is_array() ? normalized["habits"].size() : 0},
            {"logs", normalized.contains("logs") && normalized["logs"].is_array() ? normalized["logs"].size() : 0},
        };
    }

    if (modules.contains("transfer") && data.contains("transfer") && data["transfer"].is_object())
    {
        config_json["transferServer"] = data["transfer"];
        SaveJsonUnlocked(config_json);
        report["transfer"] = {{"restored", true}};
    }

    return report;
}

std::filesystem::path ConfigStore::DefaultDataPath()
{
    return ExecutableDirectory() / "data";
}

std::filesystem::path ConfigStore::DefaultConfigPath()
{
    return DefaultDataPath() / "config.json";
}

std::filesystem::path ConfigStore::DefaultCertificatePath()
{
    return DefaultDataPath() / "tls" / "server.crt";
}

std::filesystem::path ConfigStore::DefaultPrivateKeyPath()
{
    return DefaultDataPath() / "tls" / "server.key";
}

nlohmann::json ConfigStore::LoadJsonUnlocked()
{
    std::filesystem::create_directories(config_path_.parent_path());
    std::error_code exists_error;
    const bool exists = std::filesystem::exists(config_path_, exists_error);
    if (exists_error)
    {
        throw std::runtime_error("无法访问配置文件：" + config_path_.string());
    }
    if (!exists)
    {
        const auto defaults = BuildDefaultJson();
        SaveJsonUnlocked(defaults);
        return defaults;
    }

    std::ifstream input(config_path_);
    if (!input)
    {
        throw std::runtime_error("无法读取配置文件：" + config_path_.string());
    }

    nlohmann::json json = nlohmann::json::parse(input, nullptr, false);
    if (json.is_discarded() || !json.is_object())
    {
        throw std::runtime_error("配置文件 JSON 格式无效：" + config_path_.string());
    }
    return json;
}

void ConfigStore::SaveJsonUnlocked(const nlohmann::json& json)
{
    std::filesystem::create_directories(config_path_.parent_path());
    const auto temporary = config_path_.parent_path() / (config_path_.filename().string() + ".tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output << json.dump(2);
        output.flush();
        if (!output)
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw std::runtime_error("写入配置文件失败：" + config_path_.string());
        }
    }
    std::error_code rename_error;
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), config_path_.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        rename_error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
    }
#else
    std::filesystem::rename(temporary, config_path_, rename_error);
#endif
    if (rename_error)
    {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("保存配置文件失败：" + config_path_.string());
    }
}

nlohmann::json ConfigStore::BuildDefaultJson() const
{
    return {
        {"dataPath", RelativeDefaultDataPath().generic_string()},
        {"logLevel", "info"},
        {"port", 443},
        {"httpEnabled", false},
        {"httpPort", 80},
        {"certificatePath", RelativeDefaultCertificatePath().generic_string()},
        {"privateKeyPath", RelativeDefaultPrivateKeyPath().generic_string()},
        {"trustedRootCertificatePath", ""},
    };
}

nlohmann::json ConfigStore::BuildDefaultTimeManagerStateJson() const
{
    return {
        {"boards",
         nlohmann::json::array({
             {{"id", "default"}, {"name", "我的计划"}, {"createdAt", ""}, {"updatedAt", ""}},
         })},
        {"activeBoardId", "default"},
        {"tasks", nlohmann::json::array()},
        {"tags",
         nlohmann::json::array({
             {{"id", "focus"}, {"name", "专注"}, {"color", "#2563eb"}},
             {{"id", "life"}, {"name", "生活"}, {"color", "#16a34a"}},
         })},
        {"filters", nlohmann::json::array()},
        {"collapsedNodeIds", nlohmann::json::array()},
        {"settings",
         {
             {"calendarStartHour", 7},
             {"calendarEndHour", 22},
             {"openDetailsOnNodeClick", false},
         }},
    };
}

nlohmann::json ConfigStore::BuildDefaultHabitStateJson() const
{
    return {
        {"version", 2},
        {"habits", nlohmann::json::array()},
        {"logs", nlohmann::json::array()},
        {"settings", {{"weekStartsOn", 1}}},
    };
}

std::filesystem::path ConfigStore::DatabasePathForConfigJson(const nlohmann::json& json) const
{
    const auto data_path = ResolveExecutableRelativePath(JsonString(json, "dataPath", RelativeDefaultDataPath().string()));
    return data_path / "space-station.db";
}

nlohmann::json ConfigStore::LoadBusinessJsonUnlocked(const std::string& key, const nlohmann::json& fallback)
{
    const auto config_json = LoadJsonUnlocked();
    return LoadJsonFromDatabase(DatabasePathForConfigJson(config_json), key, fallback);
}

void ConfigStore::SaveBusinessJsonUnlocked(const std::string& key, const nlohmann::json& json)
{
    const auto config_json = LoadJsonUnlocked();
    SaveJsonToDatabase(DatabasePathForConfigJson(config_json), key, json);
}
} // namespace spacestation
