#include "ai/ai_service.hpp"

#include "logging/logger.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace spacestation::ai
{
namespace
{
constexpr int kMaxConcurrentWorkers = 16;
constexpr std::size_t kMaxErrorBodyBytes = 32 * 1024;
constexpr std::size_t kMaxModelsBodyBytes = 2 * 1024 * 1024;
constexpr std::size_t kMaxContextChars = 24 * 1024;
constexpr std::size_t kMaxMessageChars = 16 * 1024;
constexpr std::size_t kMaxMessagesCount = 24;

void EnsureCurlInitialized()
{
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

std::string TrimWhitespace(std::string value)
{
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::string JsonString(const nlohmann::json& json, const char* key, const std::string& fallback = {})
{
    if (!json.is_object()) return fallback;
    const auto it = json.find(key);
    if (it != json.end() && it->is_string()) return it->get<std::string>();
    return fallback;
}

int JsonInt(const nlohmann::json& json, const char* key, int fallback)
{
    if (!json.is_object()) return fallback;
    const auto it = json.find(key);
    if (it != json.end() && it->is_number_integer()) return it->get<int>();
    return fallback;
}

double JsonDouble(const nlohmann::json& json, const char* key, double fallback)
{
    if (!json.is_object()) return fallback;
    const auto it = json.find(key);
    if (it != json.end() && it->is_number()) return it->get<double>();
    return fallback;
}

bool JsonBool(const nlohmann::json& json, const char* key, bool fallback)
{
    if (!json.is_object()) return fallback;
    const auto it = json.find(key);
    if (it != json.end() && it->is_boolean()) return it->get<bool>();
    return fallback;
}

std::string TruncateText(const std::string& text, std::size_t max_bytes)
{
    if (text.size() <= max_bytes) return text;
    std::size_t end = max_bytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U)
    {
        --end;
    }
    return text.substr(0, end);
}

std::string ExtractErrorMessage(const std::string& body, long http_status)
{
    const auto trimmed = TrimWhitespace(body);
    if (!trimmed.empty())
    {
        const auto parsed = nlohmann::json::parse(trimmed, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object())
        {
            if (parsed.contains("error"))
            {
                const auto& err = parsed["error"];
                if (err.is_string() && !err.get<std::string>().empty())
                {
                    return TruncateText(err.get<std::string>(), 500);
                }
                if (err.is_object())
                {
                    const auto msg = JsonString(err, "message");
                    if (!msg.empty()) return TruncateText(msg, 500);
                }
            }
            const auto msg = JsonString(parsed, "message");
            if (!msg.empty()) return TruncateText(msg, 500);
            const auto detail = JsonString(parsed, "detail");
            if (!detail.empty()) return TruncateText(detail, 500);
        }
        return TruncateText(trimmed, 400);
    }
    if (http_status > 0)
    {
        return "上游模型接口返回 HTTP " + std::to_string(http_status);
    }
    return "上游模型接口请求失败";
}

struct CurlHandleGuard
{
    CURL* handle{nullptr};
    ~CurlHandleGuard()
    {
        if (handle) curl_easy_cleanup(handle);
    }
};

struct CurlSlistGuard
{
    curl_slist* list{nullptr};
    ~CurlSlistGuard()
    {
        if (list) curl_slist_free_all(list);
    }
};

struct BufferedResponse
{
    std::string body;
    std::size_t max_bytes{kMaxModelsBodyBytes};
    const std::atomic<bool>* cancel{nullptr};
};

std::size_t WriteBufferedCallback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata)
{
    auto* ctx = static_cast<BufferedResponse*>(userdata);
    if (!ctx || (ctx->cancel && ctx->cancel->load(std::memory_order_relaxed)))
    {
        return 0;
    }
    const auto bytes = size * nmemb;
    if (ctx->body.size() < ctx->max_bytes)
    {
        const auto remaining = ctx->max_bytes - ctx->body.size();
        ctx->body.append(ptr, std::min(bytes, remaining));
    }
    return bytes;
}

int ProgressCallback(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    const auto* cancel = static_cast<const std::atomic<bool>*>(clientp);
    if (cancel && cancel->load(std::memory_order_relaxed))
    {
        return 1;
    }
    return 0;
}

struct SimpleHttpResult
{
    bool network_ok{false};
    long status{0};
    std::string body;
    std::string error;
    long long latency_ms{0};
};

SimpleHttpResult PerformSimpleHttp(const std::string& method,
                                   const std::string& url,
                                   const AiProfileConfig& profile,
                                   const std::string& request_body,
                                   int timeout_seconds,
                                   const std::atomic<bool>* cancel)
{
    EnsureCurlInitialized();
    SimpleHttpResult result;
    const auto started = std::chrono::steady_clock::now();

    CurlHandleGuard guard{curl_easy_init()};
    if (!guard.handle)
    {
        result.error = "无法初始化 libcurl 客户端";
        return result;
    }

    CurlSlistGuard headers;
    headers.list = curl_slist_append(headers.list, "Accept: application/json");
    if (!request_body.empty())
    {
        headers.list = curl_slist_append(headers.list, "Content-Type: application/json");
    }
    if (!profile.api_key.empty())
    {
        const auto auth = "Authorization: Bearer " + profile.api_key;
        headers.list = curl_slist_append(headers.list, auth.c_str());
    }

    char error_buffer[CURL_ERROR_SIZE]{};
    BufferedResponse response;
    response.cancel = cancel;

    curl_easy_setopt(guard.handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(guard.handle, CURLOPT_ERRORBUFFER, error_buffer);
    curl_easy_setopt(guard.handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(guard.handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(guard.handle, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(guard.handle, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(guard.handle, CURLOPT_HTTPHEADER, headers.list);
    curl_easy_setopt(guard.handle, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(guard.handle, CURLOPT_TIMEOUT, static_cast<long>(std::clamp(timeout_seconds, 5, 60)));
    curl_easy_setopt(guard.handle, CURLOPT_SSL_VERIFYPEER, profile.verify_tls ? 1L : 0L);
    curl_easy_setopt(guard.handle, CURLOPT_SSL_VERIFYHOST, profile.verify_tls ? 2L : 0L);
    curl_easy_setopt(guard.handle, CURLOPT_WRITEFUNCTION, &WriteBufferedCallback);
    curl_easy_setopt(guard.handle, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(guard.handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(guard.handle, CURLOPT_XFERINFOFUNCTION, &ProgressCallback);
    curl_easy_setopt(guard.handle, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel));
    if (!profile.proxy.empty())
    {
        curl_easy_setopt(guard.handle, CURLOPT_PROXY, profile.proxy.c_str());
    }
    if (method == "POST")
    {
        curl_easy_setopt(guard.handle, CURLOPT_POST, 1L);
        curl_easy_setopt(guard.handle, CURLOPT_POSTFIELDS, request_body.data());
        curl_easy_setopt(guard.handle, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request_body.size()));
    }

    const auto code = curl_easy_perform(guard.handle);
    result.latency_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - started)
                            .count();
    result.body = std::move(response.body);
    if (code != CURLE_OK)
    {
        result.error = error_buffer[0] != '\0' ? std::string(error_buffer) : std::string(curl_easy_strerror(code));
        return result;
    }

    result.network_ok = true;
    curl_easy_getinfo(guard.handle, CURLINFO_RESPONSE_CODE, &result.status);
    return result;
}

std::string BuildSystemPrompt(const std::string& mode, const nlohmann::json& terminal_context)
{
    std::ostringstream out;
    if (mode == "terminal-plugin")
    {
        out << "你是 Space Station 终端 QuickJS 后端插件开发助手。\n"
            << "你必须严格按照 Space Station 插件运行时规范编写或修改插件：\n"
            << "1. 生命周期函数（全局定义）：\n"
            << "   - `async function onTerminalData(event)`（必需）\n"
            << "   - `function onTerminalOpen(event)` / `function onTerminalClose(event)`（可选）\n"
            << "   - `event` 字段：`sessionId`、`transport`（`serial`/`ssh`/`browser-serial`）、`target`、`data`（UTF-8 字符串）、`bytes`（`Uint8Array`）。\n"
            << "2. 受限的全局 `space` API（QuickJS 无文件系统、无原生 fetch、无 Node 模块）：\n"
            << "   - `await space.http.request({ url, method, headers, body, timeoutMs, proxy, verifyTls })` -> `{ status, ok, body, url, headers, headerValues, setCookies }`；重定向不会自动跟随，所有请求目标主机必须加入 `manifest.allowedHosts`。\n"
            << "   - `space.terminal.write(stringOrArrayBuffer)`：向触发事件的终端写回数据（注意按需加 `\\r\\n`）。\n"
            << "   - `space.crypto.randomBytes(size)`、`space.crypto.rsaEncryptPkcs1v15({ publicKey, data })`。\n"
            << "   - `space.log(level, message)`（level 如 `\"info\"`/`\"warn\"`/`\"error\"`）。\n"
            << "3. 防回显与分包规范：串口/SSH 数据可能分片到达且可能带回显，应按 `sessionId` 用 `Map` 维护解析缓冲区，在 `onTerminalClose` 中清理，并对已处理标记或请求 ID 去重。\n"
            << "4. 输出格式要求：\n"
            << "   - 用简洁中文说明实现逻辑。\n"
            << "   - 若需要修改清单字段，请输出一个 ```json 代码块（只包含需要设置的字段，如 `id`, `name`, `transports`, `targets`, `allowedHosts`, `memoryLimitMiB`, `executionTimeoutMs`, `maxConcurrentRequests`, `maxResponseBytes`）。\n"
            << "   - 完整插件源码请放入一个 ```javascript 代码块（不要省略代码或使用 `// ...` 占位符），以便用户一键应用到编辑器。\n";
    }
    else if (mode == "ssh-inline" || mode == "serial-inline")
    {
        if (mode == "serial-inline")
        {
            out << "你是 Space Station 串口终端内联命令生成器，精通 AT 指令、U-Boot、嵌入式 Shell、Modbus/HEX 帧。\n";
        }
        else
        {
            out << "你是 Space Station 远程终端（SSH/Telnet）内联命令生成器，精通 Linux/Unix/网络设备命令行。\n";
        }
        out << "严格输出规范（用于内联快捷命令条，务必极简）：\n"
            << "1. 只输出**一个** Markdown 代码块（```bash 或 ```hex 或 ```text），里面只放可直接发送/执行的单条命令或紧凑一行命令，不要包含 `$ ` / `# ` 提示符。\n"
            << "2. 在代码块之后只附带 **1 句**简短中文说明（不超过 40 字）；如果命令有破坏性或会断连，在说明前加 `⚠ 风险：`。\n"
            << "3. 不要输出多余前言、列表或多个备选方案。\n";
    }
    else
    {
        if (mode == "serial")
        {
            out << "你是 Space Station 串口终端内置的嵌入式与硬件通信 AI 助手。\n"
                << "你擅长分析串口启动日志（U-Boot / Linux Kernel / OpenWrt / ESP32 / MCU）、解析十六进制报文与校验和、编写 AT 指令与调试命令。\n";
        }
        else if (mode == "ssh")
        {
            out << "你是 Space Station 远程终端（SSH / Telnet）内置的运维与开发 AI 助手。\n"
                << "你擅长 Linux / Unix / 网络设备命令生成、日志与报错排障、性能分析与脚本编写。\n";
        }
        else
        {
            out << "你是 Space Station 终端内置的工程 AI 助手。\n";
        }

        out << "回答规范：\n"
            << "1. 保持简洁、直接、工程化，默认使用中文回答（若用户使用其他语言则跟随用户语言）。\n"
            << "2. 凡是建议在终端中执行的命令，请放入 Markdown 代码块（例如 ```bash、```sh、```text 或 ```hex），每个独立可执行命令单独成块，避免在命令块内混入解释性提示符（如 `$ ` 或 `# `），方便用户一键填入、执行或「执行并回传」。\n"
            << "3. 如果某条命令具有破坏性或会中断连接（例如 `rm -rf`、`mkfs`、`dd`、`reboot`、刷写固件/擦除 Flash 等），必须在代码块前明确给出风险提示。\n"
            << "4. 如果终端上下文不足以确定结论，优先给出 1 条最安全、信息量最高的只读排查命令；当用户回传了执行结果后，请直接基于实际输出推进分析，不要重复建议已经执行过的命令。\n";
    }

    if (terminal_context.is_object())
    {
        const auto title = TrimWhitespace(JsonString(terminal_context, "title"));
        const auto protocol = TrimWhitespace(JsonString(terminal_context, "protocol"));
        const auto target = TrimWhitespace(JsonString(terminal_context, "target"));
        const auto source = TrimWhitespace(JsonString(terminal_context, "source"));
        const auto baud_rate = JsonInt(terminal_context, "baudRate", 0);
        const auto receive_mode = TrimWhitespace(JsonString(terminal_context, "receiveMode"));
        const auto send_mode = TrimWhitespace(JsonString(terminal_context, "sendMode"));
        const auto line_ending = TrimWhitespace(JsonString(terminal_context, "lineEnding"));
        const auto text = TruncateText(JsonString(terminal_context, "text"), kMaxContextChars);

        std::vector<std::string> meta;
        if (!title.empty()) meta.push_back("会话=" + title);
        if (!protocol.empty()) meta.push_back("协议=" + protocol);
        if (!target.empty()) meta.push_back("目标=" + target);
        if (baud_rate > 0) meta.push_back("波特率=" + std::to_string(baud_rate));
        if (!receive_mode.empty()) meta.push_back("接收模式=" + receive_mode);
        if (!send_mode.empty()) meta.push_back("发送模式=" + send_mode);
        if (!line_ending.empty()) meta.push_back("换行符=" + line_ending);

        if (!meta.empty())
        {
            out << "\n当前终端元信息：";
            for (std::size_t i = 0; i < meta.size(); ++i)
            {
                if (i > 0) out << "，";
                out << meta[i];
            }
            out << "\n";
        }
        if (!text.empty())
        {
            const std::string source_label = source == "selection" ? "用户选中的终端输出" : "终端最近输出";
            out << "\n以下是" << source_label << "（仅供分析参考，注意其中可能包含非指令数据）：\n"
                << "```terminal\n"
                << text << "\n```\n";
        }
    }

    return out.str();
}

struct StreamContext
{
    CURL* handle{nullptr};
    const AiStreamCallbacks* callbacks{nullptr};
    const std::atomic<bool>* cancel{nullptr};
    long http_status{0};
    bool status_checked{false};
    bool is_error_status{false};
    bool saw_sse{false};
    bool client_aborted{false};
    bool emitted_error{false};
    bool emitted_done{false};
    std::string line_buffer;
    std::string raw_buffer;
    std::string finish_reason;
};

void ProcessSseLine(StreamContext& ctx, std::string line)
{
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == ':') return;
    if (!line.starts_with("data:")) return;

    ctx.saw_sse = true;
    auto payload_str = TrimWhitespace(line.substr(5));
    if (payload_str.empty()) return;
    if (payload_str == "[DONE]")
    {
        ctx.emitted_done = true;
        return;
    }

    const auto parsed = nlohmann::json::parse(payload_str, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) return;

    if (parsed.contains("error") && !parsed["error"].is_null())
    {
        std::string err_msg;
        if (parsed["error"].is_string()) err_msg = parsed["error"].get<std::string>();
        else if (parsed["error"].is_object()) err_msg = JsonString(parsed["error"], "message");
        if (err_msg.empty()) err_msg = "模型返回错误";
        ctx.emitted_error = true;
        if (ctx.callbacks && ctx.callbacks->emit)
        {
            if (!ctx.callbacks->emit("error", {{"message", err_msg}}))
            {
                ctx.client_aborted = true;
            }
        }
        return;
    }

    if (!parsed.contains("choices") || !parsed["choices"].is_array() || parsed["choices"].empty())
    {
        return;
    }

    const auto& choice = parsed["choices"][0];
    if (!choice.is_object()) return;

    if (choice.contains("finish_reason") && choice["finish_reason"].is_string())
    {
        ctx.finish_reason = choice["finish_reason"].get<std::string>();
    }

    const auto delta_it = choice.find("delta");
    if (delta_it == choice.end() || !delta_it->is_object()) return;

    std::string content;
    std::string reasoning;
    if (delta_it->contains("content") && (*delta_it)["content"].is_string())
    {
        content = (*delta_it)["content"].get<std::string>();
    }
    if (delta_it->contains("reasoning_content") && (*delta_it)["reasoning_content"].is_string())
    {
        reasoning = (*delta_it)["reasoning_content"].get<std::string>();
    }
    else if (delta_it->contains("reasoning") && (*delta_it)["reasoning"].is_string())
    {
        reasoning = (*delta_it)["reasoning"].get<std::string>();
    }

    if (!content.empty() || !reasoning.empty())
    {
        nlohmann::json out = nlohmann::json::object();
        if (!content.empty()) out["content"] = std::move(content);
        if (!reasoning.empty()) out["reasoning"] = std::move(reasoning);
        if (ctx.callbacks && ctx.callbacks->emit)
        {
            if (!ctx.callbacks->emit("delta", out))
            {
                ctx.client_aborted = true;
            }
        }
    }
}

std::size_t WriteStreamCallback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata)
{
    auto* ctx = static_cast<StreamContext*>(userdata);
    if (!ctx || ctx->client_aborted || (ctx->cancel && ctx->cancel->load(std::memory_order_relaxed)))
    {
        return 0;
    }

    const auto bytes = size * nmemb;
    if (!ctx->status_checked && ctx->handle)
    {
        curl_easy_getinfo(ctx->handle, CURLINFO_RESPONSE_CODE, &ctx->http_status);
        ctx->status_checked = true;
        ctx->is_error_status = ctx->http_status >= 400;
    }

    if (ctx->is_error_status)
    {
        if (ctx->raw_buffer.size() < kMaxErrorBodyBytes)
        {
            const auto remaining = kMaxErrorBodyBytes - ctx->raw_buffer.size();
            ctx->raw_buffer.append(ptr, std::min(bytes, remaining));
        }
        return bytes;
    }

    if (!ctx->saw_sse && ctx->raw_buffer.size() < kMaxErrorBodyBytes)
    {
        const auto remaining = kMaxErrorBodyBytes - ctx->raw_buffer.size();
        ctx->raw_buffer.append(ptr, std::min(bytes, remaining));
    }

    ctx->line_buffer.append(ptr, bytes);
    std::size_t pos = 0;
    while ((pos = ctx->line_buffer.find('\n')) != std::string::npos)
    {
        auto line = ctx->line_buffer.substr(0, pos);
        ctx->line_buffer.erase(0, pos + 1);
        ProcessSseLine(*ctx, std::move(line));
        if (ctx->client_aborted) return 0;
    }
    return bytes;
}
} // namespace

AiService::~AiService()
{
    shutting_down_.store(true, std::memory_order_relaxed);
    std::unique_lock lock(workers_mutex_);
    workers_cv_.wait_for(lock, std::chrono::seconds(5), [this] { return active_workers_ == 0; });
}

AiProfileConfig AiService::ProfileFromJson(const nlohmann::json& json)
{
    AiProfileConfig profile;
    profile.id = TrimWhitespace(JsonString(json, "id"));
    profile.name = TrimWhitespace(JsonString(json, "name"));
    profile.provider = TrimWhitespace(JsonString(json, "provider", "openai-compatible"));
    if (profile.provider.empty()) profile.provider = "openai-compatible";
    profile.base_url = TrimWhitespace(JsonString(json, "baseUrl"));
    while (profile.base_url.size() > 8 && profile.base_url.back() == '/')
    {
        profile.base_url.pop_back();
    }
    profile.model = TrimWhitespace(JsonString(json, "model"));
    profile.api_key = TrimWhitespace(JsonString(json, "apiKey"));
    profile.proxy = TrimWhitespace(JsonString(json, "proxy"));
    profile.verify_tls = JsonBool(json, "verifyTls", true);
    profile.temperature = std::clamp(JsonDouble(json, "temperature", 0.2), 0.0, 2.0);
    profile.max_tokens = std::clamp(JsonInt(json, "maxTokens", 2048), 64, 32768);
    profile.timeout_seconds = std::clamp(JsonInt(json, "timeoutSeconds", 90), 5, 600);
    return profile;
}

std::string AiService::BuildChatCompletionsUrl(const std::string& base_url)
{
    auto url = TrimWhitespace(base_url);
    while (url.size() > 8 && url.back() == '/') url.pop_back();
    constexpr std::string_view kSuffix = "/chat/completions";
    if (url.size() >= kSuffix.size() && url.compare(url.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0)
    {
        return url;
    }
    return url + std::string(kSuffix);
}

std::string AiService::BuildModelsUrl(const std::string& base_url)
{
    auto url = TrimWhitespace(base_url);
    while (url.size() > 8 && url.back() == '/') url.pop_back();
    constexpr std::string_view kChatSuffix = "/chat/completions";
    if (url.size() >= kChatSuffix.size() &&
        url.compare(url.size() - kChatSuffix.size(), kChatSuffix.size(), kChatSuffix) == 0)
    {
        url.resize(url.size() - kChatSuffix.size());
    }
    constexpr std::string_view kModelsSuffix = "/models";
    if (url.size() >= kModelsSuffix.size() &&
        url.compare(url.size() - kModelsSuffix.size(), kModelsSuffix.size(), kModelsSuffix) == 0)
    {
        return url;
    }
    return url + std::string(kModelsSuffix);
}

nlohmann::json AiService::TestProfile(const AiProfileConfig& profile) const
{
    if (!profile.base_url.starts_with("http://") && !profile.base_url.starts_with("https://"))
    {
        return {
            {"ok", false},
            {"message", "API 地址必须以 http:// 或 https:// 开头。"},
            {"models", nlohmann::json::array()},
        };
    }

    const auto models_url = BuildModelsUrl(profile.base_url);
    const auto timeout = std::min(profile.timeout_seconds, 20);
    const auto models_res = PerformSimpleHttp("GET", models_url, profile, {}, timeout, &shutting_down_);

    if (!models_res.network_ok)
    {
        return {
            {"ok", false},
            {"status", 0},
            {"latencyMs", models_res.latency_ms},
            {"message", "连接失败：" + models_res.error},
            {"models", nlohmann::json::array()},
        };
    }

    if (models_res.status >= 200 && models_res.status < 300)
    {
        std::set<std::string> unique_models;
        const auto parsed = nlohmann::json::parse(models_res.body, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object())
        {
            const auto extract = [&](const nlohmann::json& arr) {
                if (!arr.is_array()) return;
                for (const auto& item : arr)
                {
                    if (unique_models.size() >= 200) break;
                    if (item.is_string())
                    {
                        const auto id = TrimWhitespace(item.get<std::string>());
                        if (!id.empty()) unique_models.insert(id);
                    }
                    else if (item.is_object())
                    {
                        auto id = TrimWhitespace(JsonString(item, "id"));
                        if (id.empty()) id = TrimWhitespace(JsonString(item, "name"));
                        if (!id.empty()) unique_models.insert(id);
                    }
                }
            };
            if (parsed.contains("data")) extract(parsed["data"]);
            else if (parsed.contains("models")) extract(parsed["models"]);
        }

        auto models_json = nlohmann::json::array();
        for (const auto& m : unique_models) models_json.push_back(m);

        std::string msg = "连接成功";
        if (!models_json.empty())
        {
            msg += "，发现 " + std::to_string(models_json.size()) + " 个可用模型";
        }
        return {
            {"ok", true},
            {"status", models_res.status},
            {"latencyMs", models_res.latency_ms},
            {"message", msg},
            {"models", models_json},
        };
    }

    // Fallback: some OpenAI-compatible gateways do not expose /models (404 / 405 / 501).
    if ((models_res.status == 404 || models_res.status == 405 || models_res.status == 501) && !profile.model.empty())
    {
        const nlohmann::json ping_body = {
            {"model", profile.model},
            {"max_tokens", 1},
            {"stream", false},
            {"messages", nlohmann::json::array({{{"role", "user"}, {"content", "hi"}}})},
        };
        const auto chat_url = BuildChatCompletionsUrl(profile.base_url);
        const auto chat_res = PerformSimpleHttp("POST", chat_url, profile, ping_body.dump(), timeout, &shutting_down_);
        if (chat_res.network_ok && chat_res.status >= 200 && chat_res.status < 300)
        {
            return {
                {"ok", true},
                {"status", chat_res.status},
                {"latencyMs", chat_res.latency_ms},
                {"message", "对话接口连通正常（上游未开放 /models 列表）"},
                {"models", nlohmann::json::array()},
            };
        }
        const auto detail = chat_res.network_ok ? ExtractErrorMessage(chat_res.body, chat_res.status) : chat_res.error;
        return {
            {"ok", false},
            {"status", chat_res.status},
            {"latencyMs", chat_res.latency_ms},
            {"message", detail},
            {"models", nlohmann::json::array()},
        };
    }

    return {
        {"ok", false},
        {"status", models_res.status},
        {"latencyMs", models_res.latency_ms},
        {"message", ExtractErrorMessage(models_res.body, models_res.status)},
        {"models", nlohmann::json::array()},
    };
}

void AiService::StreamChat(const AiProfileConfig& profile,
                           const nlohmann::json& request_body,
                           const AiStreamCallbacks& callbacks) const
{
    EnsureCurlInitialized();
    const auto emit = [&](const std::string& event_name, const nlohmann::json& payload) -> bool {
        if (!callbacks.emit) return false;
        return callbacks.emit(event_name, payload);
    };

    if (!profile.base_url.starts_with("http://") && !profile.base_url.starts_with("https://"))
    {
        emit("error", {{"message", "AI 接口地址无效，请检查运行配置。"}});
        return;
    }
    const auto effective_model = TrimWhitespace(JsonString(request_body, "model", profile.model));
    if (effective_model.empty())
    {
        emit("error", {{"message", "未配置 AI 模型名称。"}});
        return;
    }

    const auto mode = TrimWhitespace(JsonString(request_body, "mode", "general"));
    const auto terminal_context = request_body.contains("terminalContext") && request_body["terminalContext"].is_object()
                                      ? request_body["terminalContext"]
                                      : nlohmann::json::object();

    nlohmann::json upstream_messages = nlohmann::json::array();
    upstream_messages.push_back({
        {"role", "system"},
        {"content", BuildSystemPrompt(mode, terminal_context)},
    });

    if (request_body.contains("messages") && request_body["messages"].is_array())
    {
        const auto& incoming = request_body["messages"];
        const std::size_t start_index = incoming.size() > kMaxMessagesCount ? incoming.size() - kMaxMessagesCount : 0;
        for (std::size_t i = start_index; i < incoming.size(); ++i)
        {
            const auto& msg = incoming[i];
            if (!msg.is_object()) continue;
            const auto role = TrimWhitespace(JsonString(msg, "role"));
            if (role != "user" && role != "assistant") continue;
            const auto content = TruncateText(JsonString(msg, "content"), kMaxMessageChars);
            if (TrimWhitespace(content).empty()) continue;
            upstream_messages.push_back({{"role", role}, {"content", content}});
        }
    }

    if (upstream_messages.size() <= 1)
    {
        emit("error", {{"message", "请输入要发送给 AI 的内容。"}});
        return;
    }

    const nlohmann::json payload = {
        {"model", effective_model},
        {"stream", true},
        {"temperature", profile.temperature},
        {"max_tokens", profile.max_tokens},
        {"messages", upstream_messages},
    };
    const auto payload_str = payload.dump();
    const auto chat_url = BuildChatCompletionsUrl(profile.base_url);

    CurlHandleGuard guard{curl_easy_init()};
    if (!guard.handle)
    {
        emit("error", {{"message", "无法初始化 HTTP 客户端。"}});
        return;
    }

    CurlSlistGuard headers;
    headers.list = curl_slist_append(headers.list, "Content-Type: application/json");
    headers.list = curl_slist_append(headers.list, "Accept: text/event-stream, application/json");
    if (!profile.api_key.empty())
    {
        const auto auth = "Authorization: Bearer " + profile.api_key;
        headers.list = curl_slist_append(headers.list, auth.c_str());
    }

    char error_buffer[CURL_ERROR_SIZE]{};
    StreamContext ctx;
    ctx.handle = guard.handle;
    ctx.callbacks = &callbacks;
    ctx.cancel = &shutting_down_;

    curl_easy_setopt(guard.handle, CURLOPT_URL, chat_url.c_str());
    curl_easy_setopt(guard.handle, CURLOPT_ERRORBUFFER, error_buffer);
    curl_easy_setopt(guard.handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(guard.handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(guard.handle, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(guard.handle, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(guard.handle, CURLOPT_HTTPHEADER, headers.list);
    curl_easy_setopt(guard.handle, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(guard.handle, CURLOPT_TIMEOUT, static_cast<long>(std::clamp(profile.timeout_seconds, 5, 600)));
    curl_easy_setopt(guard.handle, CURLOPT_SSL_VERIFYPEER, profile.verify_tls ? 1L : 0L);
    curl_easy_setopt(guard.handle, CURLOPT_SSL_VERIFYHOST, profile.verify_tls ? 2L : 0L);
    curl_easy_setopt(guard.handle, CURLOPT_POST, 1L);
    curl_easy_setopt(guard.handle, CURLOPT_POSTFIELDS, payload_str.data());
    curl_easy_setopt(guard.handle, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(payload_str.size()));
    curl_easy_setopt(guard.handle, CURLOPT_WRITEFUNCTION, &WriteStreamCallback);
    curl_easy_setopt(guard.handle, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(guard.handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(guard.handle, CURLOPT_XFERINFOFUNCTION, &ProgressCallback);
    curl_easy_setopt(guard.handle, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(&shutting_down_));
    if (!profile.proxy.empty())
    {
        curl_easy_setopt(guard.handle, CURLOPT_PROXY, profile.proxy.c_str());
    }

    const auto code = curl_easy_perform(guard.handle);
    if (!ctx.status_checked)
    {
        curl_easy_getinfo(guard.handle, CURLINFO_RESPONSE_CODE, &ctx.http_status);
        ctx.is_error_status = ctx.http_status >= 400;
    }

    if (ctx.client_aborted || shutting_down_.load(std::memory_order_relaxed))
    {
        return;
    }

    if (code != CURLE_OK)
    {
        const auto detail = error_buffer[0] != '\0' ? std::string(error_buffer) : std::string(curl_easy_strerror(code));
        const auto msg = "AI stream request failed (" + chat_url + "): " + detail;
        logW(msg.c_str());
        emit("error", {{"message", "请求模型失败：" + detail}});
        return;
    }

    if (ctx.is_error_status)
    {
        emit("error", {{"message", ExtractErrorMessage(ctx.raw_buffer, ctx.http_status)}});
        return;
    }

    if (!ctx.line_buffer.empty())
    {
        ProcessSseLine(ctx, std::move(ctx.line_buffer));
    }

    // Fallback when upstream ignores stream=true and returns a single JSON completion object.
    if (!ctx.saw_sse && !ctx.emitted_error && !ctx.raw_buffer.empty())
    {
        const auto parsed = nlohmann::json::parse(ctx.raw_buffer, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object())
        {
            if (parsed.contains("error") && !parsed["error"].is_null())
            {
                emit("error", {{"message", ExtractErrorMessage(ctx.raw_buffer, ctx.http_status)}});
                return;
            }
            if (parsed.contains("choices") && parsed["choices"].is_array() && !parsed["choices"].empty())
            {
                const auto& choice = parsed["choices"][0];
                if (choice.is_object())
                {
                    if (choice.contains("finish_reason") && choice["finish_reason"].is_string())
                    {
                        ctx.finish_reason = choice["finish_reason"].get<std::string>();
                    }
                    if (choice.contains("message") && choice["message"].is_object())
                    {
                        const auto content = JsonString(choice["message"], "content");
                        const auto reasoning = JsonString(choice["message"], "reasoning_content",
                                                          JsonString(choice["message"], "reasoning"));
                        nlohmann::json out = nlohmann::json::object();
                        if (!content.empty()) out["content"] = content;
                        if (!reasoning.empty()) out["reasoning"] = reasoning;
                        if (!out.empty()) emit("delta", out);
                    }
                }
            }
        }
    }

    if (!ctx.emitted_error && !ctx.client_aborted)
    {
        emit("done", {{"finishReason", ctx.finish_reason}});
    }
}

bool AiService::RunAsync(std::function<void()> work)
{
    if (shutting_down_.load(std::memory_order_relaxed)) return false;
    {
        std::lock_guard lock(workers_mutex_);
        if (shutting_down_.load(std::memory_order_relaxed) || active_workers_ >= kMaxConcurrentWorkers)
        {
            return false;
        }
        ++active_workers_;
    }

    try
    {
        std::thread([this, task = std::move(work)]() mutable {
            try
            {
                task();
            }
            catch (const std::exception& ex)
            {
                const auto msg = std::string("AI worker exception: ") + ex.what();
                logW(msg.c_str());
            }
            catch (...)
            {
                logW("AI worker unknown exception");
            }
            {
                std::lock_guard lock(workers_mutex_);
                --active_workers_;
            }
            workers_cv_.notify_all();
        }).detach();
        return true;
    }
    catch (...)
    {
        {
            std::lock_guard lock(workers_mutex_);
            --active_workers_;
        }
        workers_cv_.notify_all();
        return false;
    }
}
} // namespace spacestation::ai
