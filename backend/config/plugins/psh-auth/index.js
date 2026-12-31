// 在 Web 插件管理中填写账号、密码和可选代理，然后启用插件。
// 该文件独立于 Space Station 主程序编译，OA/PSH 登录流程只存在于插件源码中。
const CONFIG = {
  username: "",
  password: "",
  // 支持 http://、https://、socks4://、socks5:// 和 socks5h://。
  proxy: "",
  verifyTls: true,
  ssoCacheMs: 60 * 60 * 1000,
  tokenCacheEntries: 256,
};

const SSO_URL =
  "https://sso.hikvision.com/login?service=http%3A%2F%2Fpsh.hikvision.com.cn%2Fquery-tools%2Fpsh-shell";
const TOKEN_URL = "https://psh.hikvision.com.cn/api/web/password/shell";
const OA_PUBLIC_KEY = `-----BEGIN PUBLIC KEY-----
MIGfMA0GCSqGSIb3DQEBAQUAA4GNADCBiQKBgQCqc90wxTr7Biug8nciEMrSygRg
Yvo31+shw+gxp0LqVbVCeGklV/Mwx7HXeGbbK9HHHAORE6lDgIb7tgCPZHygA2vJ
tBhlhIy2IgHDpsp8Hv0UjwCML8/6KvChE3YChPffs6UUUgwJOQiDWOe/i2dCT4J2
p/AR1kFcd2UFEGaW1QIDAQAB
-----END PUBLIC KEY-----`;

const sessions = new Map();
// A challenge always maps to the same PSH token. Keep the bounded cache in
// plugin memory so repeated prompts do not need another OA/PSH request and no
// generated token is written to the plugin source or configuration database.
const tokenCache = new Map();
let cachedSso = null;

class CookieJar {
  constructor(values) {
    this.values = values ? { ...values } : {};
  }

  absorb(response) {
    for (const line of response.setCookies || []) {
      const pair = line.split(";", 1)[0];
      const separator = pair.indexOf("=");
      if (separator <= 0) continue;
      const name = pair.slice(0, separator).trim();
      const value = pair.slice(separator + 1).trim();
      if (!name) continue;
      if (value) this.values[name] = value;
      else delete this.values[name];
    }
  }

  has(name) {
    return Object.prototype.hasOwnProperty.call(this.values, name);
  }

  header() {
    return Object.keys(this.values)
      .map((name) => `${name}=${this.values[name]}`)
      .join("; ");
  }
}

function assertConfigured() {
  if (!CONFIG.username || !CONFIG.password) {
    throw new Error("请先在 PSH 插件源码顶部填写 OA 用户名和密码");
  }
  if (!/^[a-zA-Z0-9.]+$/.test(CONFIG.username)) {
    throw new Error("OA 用户名必须使用英文名");
  }
}

function resolveUrl(base, location) {
  if (/^https?:\/\//i.test(location)) return location;
  const origin = base.match(/^(https?):\/\/([^/]+)/i);
  if (!origin) throw new Error("无法解析重定向基准地址");
  if (location.startsWith("//")) return `${origin[1]}:${location}`;
  if (location.startsWith("/")) return `${origin[1]}://${origin[2]}${location}`;
  const cleanBase = base.split("#", 1)[0].split("?", 1)[0];
  return `${cleanBase.slice(0, cleanBase.lastIndexOf("/") + 1)}${location}`;
}

function formEncode(values) {
  return Object.keys(values)
    .map((name) => `${encodeURIComponent(name)}=${encodeURIComponent(values[name])}`)
    .join("&");
}

function localDate() {
  const now = new Date();
  const year = String(now.getFullYear());
  const month = String(now.getMonth() + 1).padStart(2, "0");
  const day = String(now.getDate()).padStart(2, "0");
  return `${year}-${month}-${day}`;
}

async function requestWithRedirects(options, jar, stopBeforeRedirect) {
  let url = options.url;
  let method = options.method || "GET";
  let body = options.body || "";
  let headers = { ...(options.headers || {}) };
  const allSetCookies = [];

  for (let redirectCount = 0; redirectCount <= 10; redirectCount += 1) {
    const cookie = jar.header();
    const requestHeaders = { ...headers };
    if (cookie) requestHeaders.Cookie = cookie;
    const response = await space.http.request({
      url,
      method,
      body,
      headers: requestHeaders,
      proxy: CONFIG.proxy,
      verifyTls: CONFIG.verifyTls,
      timeoutMs: 15000,
    });
    jar.absorb(response);
    allSetCookies.push(...(response.setCookies || []));

    const location = response.headers.location;
    if (response.status < 300 || response.status >= 400 || !location) {
      response.allSetCookies = allSetCookies;
      return response;
    }
    const nextUrl = resolveUrl(url, location);
    if (stopBeforeRedirect && stopBeforeRedirect(nextUrl, response)) {
      response.allSetCookies = allSetCookies;
      return response;
    }
    if (response.status === 303 || ((response.status === 301 || response.status === 302) && method === "POST")) {
      method = "GET";
      body = "";
      headers = { ...headers };
      delete headers["Content-Type"];
      delete headers["content-type"];
    }
    url = nextUrl;
  }
  throw new Error("SSO 重定向次数超过限制");
}

function hiddenValue(html, id, name) {
  const pattern = new RegExp(
    `<input[^>]*(?:id=["']${id}["']|name=["']${name}["'])[^>]*value=["']([^"']*)["']`,
    "i",
  );
  const reversePattern = new RegExp(
    `<input[^>]*value=["']([^"']*)["'][^>]*(?:id=["']${id}["']|name=["']${name}["'])`,
    "i",
  );
  const match = html.match(pattern) || html.match(reversePattern);
  return match ? match[1] : "";
}

function stripTerminalControl(text) {
  return text
    .replace(/\0/g, "")
    .replace(/\x1b\][^\x07\x1b]*(?:\x07|\x1b\\)/g, "")
    .replace(/\x1b\[[0-9;?]*[ -/]*[@-~]/g, "")
    .replace(/\x1b[@-Z\\-_]/g, "");
}

function escapeForLog(text) {
  return text.replace(/[\x00-\x1f\x7f]/g, (ch) => {
    const code = ch.charCodeAt(0);
    if (code === 0x0a) return "\\n";
    if (code === 0x0d) return "\\r";
    if (code === 0x09) return "\\t";
    return `\\x${code.toString(16).padStart(2, "0")}`;
  });
}

function parseChallengeLine(line, allowShort) {
  const trimmed = line.replace(/^#?[ \t]*/, "").trim();
  if (trimmed.length < 20) return "";
  if (allowShort && !/\s/.test(trimmed)) {
    // 旧设备使用固定 20 字符挑战串；兼容旧提示符在固定长度挑战串后附带的单个分隔字符。
    if (trimmed.length === 20) return trimmed;
    if (trimmed.length === 21) return trimmed.slice(0, 20);
  }
  const minBase64Length = allowShort ? 24 : 64;
  if (
    trimmed.length >= minBase64Length &&
    trimmed.length <= 2048 &&
    trimmed.length % 4 === 0 &&
    /^[A-Za-z0-9+/]+={0,2}$/.test(trimmed)
  ) {
    return trimmed;
  }
  // 兼容同行前面粘了提示符或未换行日志，从行尾提取高置信度长 Base64 挑战串。
  const tailMatch = trimmed.match(/(?:^|[\s:#>\]])([A-Za-z0-9+/]{64,2048}={0,2})$/);
  if (tailMatch && tailMatch[1].length % 4 === 0) {
    return tailMatch[1];
  }
  return "";
}

function findPromptIndex(cleaned) {
  // 优先匹配末尾独立的 Password(:) 提示符；也兼容 Password: 后紧跟异步设备日志的场景。
  const endMatch = cleaned.match(/(?:^|\r?\n|\r)Password:?\s*$/);
  if (endMatch && typeof endMatch.index === "number") return endMatch.index;

  const regex = /(?:^|\r?\n|\r)Password:[ \t]*/g;
  let lastIndex = -1;
  let match;
  while ((match = regex.exec(cleaned)) !== null) {
    lastIndex = match.index;
  }
  // 仅当 Password: 出现在缓冲区尾部较近位置时才触发，避免回扫陈旧历史。
  if (lastIndex >= 0 && cleaned.length - lastIndex <= 1024) {
    return lastIndex;
  }
  return -1;
}

function detectChallenge(buffer) {
  const cleaned = stripTerminalControl(buffer);
  const promptIndex = findPromptIndex(cleaned);
  if (promptIndex < 0) return "";

  const beforePrompt = cleaned.slice(0, promptIndex);
  if (!beforePrompt) return "";
  const lines = beforePrompt.split(/\r\n|\n|\r/);

  // 忽略 Password 前可能出现的空行。
  let idx = lines.length - 1;
  while (idx >= 0 && !lines[idx].trim()) idx -= 1;
  if (idx < 0) return "";

  // 优先在最近 9 行中匹配高置信度长 Base64 挑战串，避免紧邻的短日志抢先命中旧 20/21 字符规则。
  const lowerBound = Math.max(0, idx - 8);
  for (let i = idx; i >= lowerBound; i -= 1) {
    const longCandidate = parseChallengeLine(lines[i], false);
    if (longCandidate) return longCandidate;
  }

  // 未找到长 Base64 挑战串时，回退检查紧邻非空行是否符合旧设备 20/21 字符挑战串。
  return parseChallengeLine(lines[idx], true);
}

async function loadLoginPage() {
  const maximumAttempts = 3;
  let lastError = null;

  for (let attempt = 1; attempt <= maximumAttempts; attempt += 1) {
    const jar = new CookieJar();
    try {
      const response = await requestWithRedirects(
        {
          url: SSO_URL,
          headers: {
            Accept: "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8",
            "User-Agent": "Mozilla/5.0",
          },
        },
        jar,
      );
      if (response.status < 500 || response.status >= 600) return { jar, response };
      lastError = new Error(`SSO 登录页返回 HTTP ${response.status}`);
    } catch (error) {
      lastError = error;
    }

    if (attempt < maximumAttempts) {
      space.log("warn", `SSO 登录页请求失败，正在重试 (${attempt}/${maximumAttempts})`);
    }
  }

  throw new Error(`SSO 登录页连续 ${maximumAttempts} 次请求失败: ${String(lastError)}`);
}

async function loginSso() {
  assertConfigured();
  if (cachedSso && cachedSso.expiresAt > Date.now()) {
    return new CookieJar(cachedSso.cookies);
  }

  const loaded = await loadLoginPage();
  const jar = loaded.jar;
  const loginPage = loaded.response;
  if (loginPage.status >= 400) throw new Error(`SSO 登录页返回 HTTP ${loginPage.status}`);
  const salt = hiddenValue(loginPage.body, "salt", "salt");
  const lt = hiddenValue(loginPage.body, "lt", "lt");
  if (!salt || !lt || !jar.has("SESSION")) throw new Error("SSO 页面格式不匹配或缺少 SESSION");

  const encryptedPassword = space.crypto.rsaEncryptPkcs1v15({
    publicKey: OA_PUBLIC_KEY,
    data: salt + CONFIG.password,
  });
  const body = formEncode({
    username: CONFIG.username,
    localDate: localDate(),
    password: encryptedPassword,
    lt,
    execution: "e1s1",
    _eventId: "submit",
    ver: "2.0",
  });
  let receivedTicket = false;
  const loginResponse = await requestWithRedirects(
    {
      url: SSO_URL,
      method: "POST",
      body,
      headers: {
        "Content-Type": "application/x-www-form-urlencoded",
        "User-Agent": "Mozilla/5.0",
      },
    },
    jar,
    (nextUrl) => {
      if (/[?&]ticket=/.test(nextUrl)) {
        receivedTicket = true;
        return false;
      }
      return receivedTicket;
    },
  );
  if (!receivedTicket) throw new Error("OA 认证失败，请检查用户名、密码或账号状态");
  if (loginResponse.status >= 400) throw new Error(`PSH 登录跳转返回 HTTP ${loginResponse.status}`);

  cachedSso = {
    cookies: { ...jar.values },
    expiresAt: Date.now() + CONFIG.ssoCacheMs,
  };
  return jar;
}

async function getPshToken(challenge) {
  const cachedToken = tokenCache.get(challenge);
  if (cachedToken) {
    // Refresh insertion order so frequently used entries survive eviction.
    tokenCache.delete(challenge);
    tokenCache.set(challenge, cachedToken);
    return cachedToken;
  }
  const jar = await loginSso();
  const response = await requestWithRedirects(
    {
      url: TOKEN_URL,
      method: "POST",
      body: JSON.stringify({ customMsg: challenge, source: challenge }),
      headers: {
        "Content-Type": "application/json",
        "User-Agent": "Mozilla/5.0",
      },
    },
    jar,
  );
  if (!response.ok) throw new Error(`PSH 服务返回 HTTP ${response.status}`);
  let payload;
  try {
    payload = JSON.parse(response.body);
  } catch (_) {
    throw new Error("PSH 服务返回了无效 JSON");
  }
  if (!payload || typeof payload !== "object" || Array.isArray(payload)) {
    throw new Error("PSH 服务返回的 JSON 结构无效");
  }
  const responseCode =
    typeof payload.code === "string" || typeof payload.code === "number" ? String(payload.code) : "<missing>";
  if (responseCode !== "000") {
    const responseMessage =
      typeof payload.msg === "string" ? payload.msg.replace(/[\r\n]+/g, " ").slice(0, 200) : "";
    throw new Error(
      `PSH 服务返回业务错误: code=${responseCode}${responseMessage ? ` msg=${responseMessage}` : ""}`,
    );
  }
  if (typeof payload.data !== "string") {
    throw new Error(`PSH 服务返回的口令类型无效: type=${typeof payload.data}`);
  }
  // 服务返回什么口令就原样写入，仅拒绝空值、超长值和会注入额外终端行的控制字符。
  const token = payload.data;
  if (!token || token.length > 2048 || /[\r\n\0]/.test(token)) {
    throw new Error(`PSH 服务返回的口令格式无效: length=${token.length}`);
  }
  tokenCache.set(challenge, token);
  while (tokenCache.size > Math.max(1, CONFIG.tokenCacheEntries)) {
    tokenCache.delete(tokenCache.keys().next().value);
  }
  return token;
}

async function onTerminalData(event) {
  const state = sessions.get(event.sessionId) || {
    buffered: "",
    inFlight: false,
    lastChallenge: "",
    lastAttemptAt: 0,
    lastMissLogAt: 0,
  };
  state.buffered = (state.buffered + event.data).slice(-4096);
  if (!state.buffered.includes("Password")) {
    sessions.set(event.sessionId, state);
    return;
  }
  const cleanedBuffer = stripTerminalControl(state.buffered);
  const challenge = detectChallenge(cleanedBuffer);
  if (!challenge || state.inFlight) {
    if (!challenge && !state.inFlight) {
      const promptIndex = findPromptIndex(cleanedBuffer);
      if (promptIndex >= 0) {
        const now = Date.now();
        if (now - state.lastMissLogAt >= 3000) {
          state.lastMissLogAt = now;
          const prevLines = cleanedBuffer
            .slice(0, promptIndex)
            .split(/\r\n|\n|\r/)
            .filter((line) => line.trim());
          const prevLine = prevLines.length ? prevLines[prevLines.length - 1] : "";
          space.log(
            "warn",
            `检测到 Password 提示符但未匹配到挑战串: prevLen=${prevLine.length} prevHead=${escapeForLog(prevLine.slice(0, 80))} tail=${escapeForLog(state.buffered.slice(-240))}`,
          );
        }
      }
    }
    sessions.set(event.sessionId, state);
    return;
  }

  const now = Date.now();
  if (challenge === state.lastChallenge && now - state.lastAttemptAt < 3000) {
    sessions.set(event.sessionId, state);
    return;
  }
  state.inFlight = true;
  state.buffered = "";
  state.lastChallenge = challenge;
  state.lastAttemptAt = now;
  sessions.set(event.sessionId, state);

  try {
    const token = await getPshToken(challenge);
    space.terminal.write(`${token}\n`);
    space.log("info", `PSH 自动认证已写入口令: challengeLength=${challenge.length}`);
  } catch (error) {
    // 不向终端打印认证细节，避免干扰设备输入；错误只进入后端日志。
    space.log("error", `PSH 自动认证失败: ${String(error)}`);
    cachedSso = null;
  } finally {
    state.inFlight = false;
    sessions.set(event.sessionId, state);
  }
}

function onTerminalClose(event) {
  sessions.delete(event.sessionId);
}
