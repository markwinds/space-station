export type HttpMethod = "GET" | "POST" | "PUT" | "PATCH" | "DELETE" | "HEAD" | "OPTIONS" | string;
export type NetDebugProtocol = "http" | "ws" | "sse" | "socket";
export type SocketTransport = "tcp" | "tls" | "udp";

export interface NetDebugWsOptions {
  subprotocols: string;
  sendFormat: "text" | "json" | "hex";
  draftMessage: string;
  autoPing: boolean;
  pingIntervalMs: number;
  pingPayload: string;
}

export interface NetDebugSocketOptions {
  transport: SocketTransport;
  host: string;
  port: number;
  sendFormat: "text" | "hex";
  lineEnding: "none" | "lf" | "crlf";
  draftMessage: string;
  autoSend: boolean;
  autoSendIntervalMs: number;
}

export interface NetDebugKeyValue {
  id: string;
  key: string;
  value: string;
  enabled: boolean;
  description?: string;
}

export interface NetDebugFormField extends NetDebugKeyValue {
  type: "text" | "file";
  fileName?: string;
  contentType?: string;
  fileField?: string;
}

export interface NetDebugAuth {
  type: "none" | "bearer" | "basic" | "apikey";
  token?: string;
  username?: string;
  password?: string;
  apiKeyName?: string;
  apiKeyValue?: string;
  apiKeyIn?: "header" | "query";
}

export type NetDebugBodyMode = "none" | "raw" | "urlencoded" | "formdata" | "binary";
export type NetDebugRawType = "json" | "text" | "xml" | "html" | "javascript";

export interface NetDebugBody {
  mode: NetDebugBodyMode;
  rawType: NetDebugRawType;
  raw: string;
  urlencoded: NetDebugKeyValue[];
  formdata: NetDebugFormField[];
  binaryFileName?: string;
  binaryContentType?: string;
}

export interface NetDebugSettings {
  timeoutMs: number;
  followRedirects: boolean;
  maxRedirects: number;
  verifyTls: boolean;
  proxy: string;
}

export interface NetDebugRequestDraft {
  id?: string;
  collectionId?: string;
  protocol: NetDebugProtocol;
  name: string;
  method: HttpMethod;
  url: string;
  params: NetDebugKeyValue[];
  headers: NetDebugKeyValue[];
  auth: NetDebugAuth;
  body: NetDebugBody;
  settings: NetDebugSettings;
  wsOptions?: NetDebugWsOptions;
  socketOptions?: NetDebugSocketOptions;
  description?: string;
}

export interface NetDebugSavedRequest extends NetDebugRequestDraft {
  id: string;
  collectionId: string;
  sortOrder?: number;
  createdAt?: string;
  updatedAt?: string;
}

export interface NetDebugCollection {
  id: string;
  name: string;
  parentId: string;
  sortOrder?: number;
  createdAt?: string;
  updatedAt?: string;
}

export interface NetDebugEnvVariable {
  id: string;
  key: string;
  value: string;
  enabled: boolean;
  secret?: boolean;
  description?: string;
}

export interface NetDebugEnvironment {
  id: string;
  name: string;
  isGlobal: boolean;
  variables: NetDebugEnvVariable[];
  createdAt?: string;
  updatedAt?: string;
}

export interface NetDebugHeaderItem {
  key: string;
  value: string;
}

export interface NetDebugCookieItem {
  name: string;
  value: string;
  domain: string;
  path: string;
  expires: string;
  maxAge: string;
  sameSite: string;
  httpOnly: boolean;
  secure: boolean;
  raw: string;
}

export interface NetDebugRedirectHop {
  statusCode: number;
  statusText: string;
  location: string;
  headers: NetDebugHeaderItem[];
}

export interface NetDebugTiming {
  dnsMs: number;
  tcpMs: number;
  tlsMs: number;
  waitMs: number;
  downloadMs: number;
  totalMs: number;
}

export interface NetDebugActualRequest {
  method: string;
  url: string;
  headers: NetDebugHeaderItem[];
  bodyPreview: string;
}

export interface NetDebugResponse {
  ok: boolean;
  cancelled?: boolean;
  requestId?: string;
  error?: string;
  statusCode: number;
  statusText: string;
  httpVersion: string;
  contentType: string;
  headers: NetDebugHeaderItem[];
  cookies: NetDebugCookieItem[];
  redirects: NetDebugRedirectHop[];
  body: string;
  bodyEncoding: "utf8" | "base64";
  isBinary: boolean;
  truncated: boolean;
  bodyBytes: number;
  totalReceivedBytes: number;
  sizeDownload: number;
  sizeUpload: number;
  headerSize: number;
  effectiveUrl: string;
  remoteIp: string;
  remotePort: number;
  localIp: string;
  redirectCount: number;
  timing: NetDebugTiming;
  actualRequest?: NetDebugActualRequest;
  timestamp?: string;
}

export interface NetDebugHistoryItem {
  id: string;
  method: string;
  url: string;
  statusCode: number;
  durationMs: number;
  responseSize: number;
  error: string;
  request: Partial<NetDebugRequestDraft>;
  response: Partial<NetDebugResponse>;
  createdAt: string;
}

export interface NetDebugTab {
  tabId: string;
  savedRequestId: string | null;
  draft: NetDebugRequestDraft;
  dirty: boolean;
  sending: boolean;
  activeRequestId: string | null;
  response: NetDebugResponse | null;
  // Runtime-only File objects keyed by formdata row id or "__binary__"
  attachedFiles: Record<string, File>;
}

export const HTTP_METHODS: HttpMethod[] = [
  "GET",
  "POST",
  "PUT",
  "PATCH",
  "DELETE",
  "HEAD",
  "OPTIONS",
];

export const COMMON_HEADERS: string[] = [
  "Accept",
  "Accept-Encoding",
  "Accept-Language",
  "Authorization",
  "Cache-Control",
  "Content-Type",
  "Cookie",
  "Host",
  "If-Modified-Since",
  "If-None-Match",
  "Origin",
  "Pragma",
  "Referer",
  "User-Agent",
  "X-Api-Key",
  "X-Forwarded-For",
  "X-Request-ID",
  "X-Requested-With",
];

export function nextRowId(): string {
  return `r_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 8)}`;
}

export function createEmptyKeyValue(): NetDebugKeyValue {
  return { id: nextRowId(), key: "", value: "", enabled: true, description: "" };
}

export function createEmptyFormField(): NetDebugFormField {
  return { id: nextRowId(), key: "", value: "", enabled: true, type: "text", description: "" };
}

export function createEmptyEnvVariable(): NetDebugEnvVariable {
  return { id: nextRowId(), key: "", value: "", enabled: true, secret: false, description: "" };
}

export function createDefaultSettings(): NetDebugSettings {
  return {
    timeoutMs: 30000,
    followRedirects: true,
    maxRedirects: 10,
    verifyTls: true,
    proxy: "",
  };
}

export function createDefaultWsOptions(): NetDebugWsOptions {
  return {
    subprotocols: "",
    sendFormat: "json",
    draftMessage: "",
    autoPing: false,
    pingIntervalMs: 15000,
    pingPayload: "",
  };
}

export function createDefaultSocketOptions(transport: SocketTransport = "tcp"): NetDebugSocketOptions {
  return {
    transport,
    host: "127.0.0.1",
    port: transport === "tls" ? 443 : 8080,
    sendFormat: "text",
    lineEnding: "crlf",
    draftMessage: "",
    autoSend: false,
    autoSendIntervalMs: 3000,
  };
}

export function createEmptyRequestDraft(overrides?: Partial<NetDebugRequestDraft>): NetDebugRequestDraft {
  const protocol: NetDebugProtocol = overrides?.protocol || "http";
  let defaultName = "新建请求";
  let defaultMethod: HttpMethod = "GET";
  let defaultUrl = "";

  if (protocol === "ws") {
    defaultName = "新建 WebSocket";
    defaultMethod = "WS";
    defaultUrl = "wss://echo.websocket.events";
  } else if (protocol === "sse") {
    defaultName = "新建 SSE 流";
    defaultMethod = "GET";
  } else if (protocol === "socket") {
    const tr = overrides?.socketOptions?.transport || "tcp";
    defaultName = `新建 ${tr.toUpperCase()} 连接`;
    defaultMethod = tr.toUpperCase();
    defaultUrl = `${tr}://127.0.0.1:${tr === "tls" ? 443 : 8080}`;
  }

  return {
    protocol,
    name: defaultName,
    method: defaultMethod,
    url: defaultUrl,
    params: [],
    headers: [],
    auth: {
      type: "none",
      token: "",
      username: "",
      password: "",
      apiKeyName: "X-API-Key",
      apiKeyValue: "",
      apiKeyIn: "header",
    },
    body: {
      mode: "none",
      rawType: "json",
      raw: "",
      urlencoded: [],
      formdata: [],
    },
    settings: createDefaultSettings(),
    wsOptions: protocol === "ws" ? createDefaultWsOptions() : undefined,
    socketOptions: protocol === "socket" ? createDefaultSocketOptions() : undefined,
    description: "",
    ...overrides,
  };
}

export function normalizeRequestDraft(input?: Partial<NetDebugRequestDraft> | null): NetDebugRequestDraft {
  const base = createEmptyRequestDraft();
  if (!input || typeof input !== "object") return base;

  const ensureKv = (arr: unknown): NetDebugKeyValue[] => {
    if (!Array.isArray(arr)) return [];
    return arr
      .filter((x): x is Record<string, unknown> => Boolean(x) && typeof x === "object")
      .map((x) => ({
        id: typeof x.id === "string" && x.id ? x.id : nextRowId(),
        key: typeof x.key === "string" ? x.key : "",
        value: typeof x.value === "string" ? x.value : "",
        enabled: typeof x.enabled === "boolean" ? x.enabled : true,
        description: typeof x.description === "string" ? x.description : "",
      }));
  };

  const ensureForm = (arr: unknown): NetDebugFormField[] => {
    if (!Array.isArray(arr)) return [];
    return arr
      .filter((x): x is Record<string, unknown> => Boolean(x) && typeof x === "object")
      .map((x) => ({
        id: typeof x.id === "string" && x.id ? x.id : nextRowId(),
        key: typeof x.key === "string" ? x.key : "",
        value: typeof x.value === "string" ? x.value : "",
        enabled: typeof x.enabled === "boolean" ? x.enabled : true,
        type: x.type === "file" ? "file" : "text",
        fileName: typeof x.fileName === "string" ? x.fileName : undefined,
        contentType: typeof x.contentType === "string" ? x.contentType : undefined,
        fileField: typeof x.fileField === "string" ? x.fileField : undefined,
        description: typeof x.description === "string" ? x.description : "",
      }));
  };

  const authIn = input.auth && typeof input.auth === "object" ? input.auth : base.auth;
  const bodyIn = input.body && typeof input.body === "object" ? input.body : base.body;
  const settingsIn = input.settings && typeof input.settings === "object" ? input.settings : base.settings;

  const url = typeof input.url === "string" ? input.url : "";
  const params = ensureKv(input.params);
  const syncedParams = params.length > 0 ? params : parseParamsFromUrl(url);

  const rawProto = input.protocol;
  const inferredProto: NetDebugProtocol =
    rawProto === "ws" || rawProto === "sse" || rawProto === "socket" || rawProto === "http"
      ? rawProto
      : input.method === "WS"
        ? "ws"
        : input.method === "SSE"
          ? "sse"
          : input.method === "TCP" || input.method === "TLS" || input.method === "UDP"
            ? "socket"
            : "http";

  const wsIn = input.wsOptions && typeof input.wsOptions === "object" ? input.wsOptions : undefined;
  const sockIn = input.socketOptions && typeof input.socketOptions === "object" ? input.socketOptions : undefined;
  const sockTransport: SocketTransport =
    sockIn?.transport === "tls" || sockIn?.transport === "udp"
      ? sockIn.transport
      : input.method === "TLS"
        ? "tls"
        : input.method === "UDP"
          ? "udp"
          : "tcp";

  return {
    id: typeof input.id === "string" ? input.id : undefined,
    collectionId: typeof input.collectionId === "string" ? input.collectionId : undefined,
    protocol: inferredProto,
    name: typeof input.name === "string" && input.name.trim() ? input.name : base.name,
    method: typeof input.method === "string" && input.method.trim() ? input.method.toUpperCase() : "GET",
    url,
    params: syncedParams,
    headers: ensureKv(input.headers),
    auth: {
      type: authIn.type === "bearer" || authIn.type === "basic" || authIn.type === "apikey" ? authIn.type : "none",
      token: typeof authIn.token === "string" ? authIn.token : "",
      username: typeof authIn.username === "string" ? authIn.username : "",
      password: typeof authIn.password === "string" ? authIn.password : "",
      apiKeyName: typeof authIn.apiKeyName === "string" ? authIn.apiKeyName : "X-API-Key",
      apiKeyValue: typeof authIn.apiKeyValue === "string" ? authIn.apiKeyValue : "",
      apiKeyIn: authIn.apiKeyIn === "query" ? "query" : "header",
    },
    body: {
      mode:
        bodyIn.mode === "raw" ||
        bodyIn.mode === "urlencoded" ||
        bodyIn.mode === "formdata" ||
        bodyIn.mode === "binary"
          ? bodyIn.mode
          : "none",
      rawType:
        bodyIn.rawType === "text" ||
        bodyIn.rawType === "xml" ||
        bodyIn.rawType === "html" ||
        bodyIn.rawType === "javascript"
          ? bodyIn.rawType
          : "json",
      raw: typeof bodyIn.raw === "string" ? bodyIn.raw : "",
      urlencoded: ensureKv(bodyIn.urlencoded),
      formdata: ensureForm(bodyIn.formdata),
      binaryFileName: typeof bodyIn.binaryFileName === "string" ? bodyIn.binaryFileName : undefined,
      binaryContentType: typeof bodyIn.binaryContentType === "string" ? bodyIn.binaryContentType : undefined,
    },
    settings: {
      timeoutMs: typeof settingsIn.timeoutMs === "number" ? settingsIn.timeoutMs : 30000,
      followRedirects: typeof settingsIn.followRedirects === "boolean" ? settingsIn.followRedirects : true,
      maxRedirects: typeof settingsIn.maxRedirects === "number" ? settingsIn.maxRedirects : 10,
      verifyTls: typeof settingsIn.verifyTls === "boolean" ? settingsIn.verifyTls : true,
      proxy: typeof settingsIn.proxy === "string" ? settingsIn.proxy : "",
    },
    wsOptions:
      inferredProto === "ws"
        ? {
            ...createDefaultWsOptions(),
            ...wsIn,
          }
        : undefined,
    socketOptions:
      inferredProto === "socket"
        ? {
            ...createDefaultSocketOptions(sockTransport),
            ...sockIn,
            transport: sockTransport,
          }
        : undefined,
    description: typeof input.description === "string" ? input.description : "",
  };
}

export function cloneRequestDraft(draft: NetDebugRequestDraft): NetDebugRequestDraft {
  return normalizeRequestDraft(JSON.parse(JSON.stringify(draft)));
}

export function parseParamsFromUrl(url: string): NetDebugKeyValue[] {
  const hashIdx = url.indexOf("#");
  const withoutHash = hashIdx >= 0 ? url.slice(0, hashIdx) : url;
  const qIdx = withoutHash.indexOf("?");
  if (qIdx < 0) return [];
  const query = withoutHash.slice(qIdx + 1);
  if (!query) return [];

  const result: NetDebugKeyValue[] = [];
  for (const segment of query.split("&")) {
    if (!segment) continue;
    const eqIdx = segment.indexOf("=");
    const rawKey = eqIdx >= 0 ? segment.slice(0, eqIdx) : segment;
    const rawVal = eqIdx >= 0 ? segment.slice(eqIdx + 1) : "";
    const safeDecode = (s: string) => {
      try {
        return decodeURIComponent(s.replace(/\+/g, " "));
      } catch {
        return s;
      }
    };
    result.push({
      id: nextRowId(),
      key: safeDecode(rawKey),
      value: safeDecode(rawVal),
      enabled: true,
      description: "",
    });
  }
  return result;
}

export function applyParamsToUrl(url: string, params: NetDebugKeyValue[]): string {
  const hashIdx = url.indexOf("#");
  const fragment = hashIdx >= 0 ? url.slice(hashIdx) : "";
  const withoutHash = hashIdx >= 0 ? url.slice(0, hashIdx) : url;
  const qIdx = withoutHash.indexOf("?");
  const base = qIdx >= 0 ? withoutHash.slice(0, qIdx) : withoutHash;

  const active = params.filter((p) => p.enabled && (p.key !== "" || p.value !== ""));
  if (active.length === 0) return base + fragment;

  // Preserve {{var}} cleanly in the visual URL bar without percent-encoding braces
  const encodePreservingVars = (str: string) =>
    str
      .split(/(\{\{[^}]+\}\})/g)
      .map((part) => (part.startsWith("{{") && part.endsWith("}}") ? part : encodeURIComponent(part)))
      .join("");

  const query = active.map((p) => `${encodePreservingVars(p.key)}=${encodePreservingVars(p.value)}`).join("&");
  return `${base}?${query}${fragment}`;
}

export function methodColor(method: string, protocol?: NetDebugProtocol): string {
  if (protocol === "ws") return "#9333ea";
  if (protocol === "sse") return "#0d9488";
  if (protocol === "socket") {
    const u = method.toUpperCase();
    if (u === "TLS") return "#0284c7";
    if (u === "UDP") return "#ea580c";
    return "#0369a1";
  }
  switch (method.toUpperCase()) {
    case "GET":
      return "#0f9d58";
    case "POST":
      return "#d97706";
    case "PUT":
      return "#2563eb";
    case "PATCH":
      return "#7c3aed";
    case "DELETE":
      return "#dc2626";
    case "HEAD":
      return "#0891b2";
    case "OPTIONS":
      return "#4f46e5";
    case "WS":
      return "#9333ea";
    case "SSE":
      return "#0d9488";
    case "TCP":
      return "#0369a1";
    case "TLS":
      return "#0284c7";
    case "UDP":
      return "#ea580c";
    default:
      return "#475569";
  }
}

export function displayProtocolBadge(method: string, protocol?: NetDebugProtocol): string {
  if (protocol === "ws") return "WS";
  if (protocol === "sse") return "SSE";
  if (protocol === "socket") return method.toUpperCase().slice(0, 3);
  const m = method.toUpperCase();
  if (m === "DELETE") return "DEL";
  if (m === "OPTIONS") return "OPT";
  if (m === "PATCH") return "PAT";
  return m.slice(0, 4);
}

export function statusColor(code: number): string {
  if (code >= 200 && code < 300) return "#16a34a";
  if (code >= 300 && code < 400) return "#2563eb";
  if (code >= 400 && code < 500) return "#d97706";
  if (code >= 500) return "#dc2626";
  return "#64748b";
}

export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes < 0) return "0 B";
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(bytes < 10 * 1024 ? 2 : 1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

export function formatDuration(ms: number): string {
  if (!Number.isFinite(ms) || ms < 0) return "0 ms";
  if (ms < 1000) return `${Math.round(ms)} ms`;
  return `${(ms / 1000).toFixed(2)} s`;
}

export function resolveEnvVariables(
  environments: NetDebugEnvironment[],
  activeEnvId: string,
): Record<string, string> {
  const map: Record<string, string> = {};
  const globalEnv = environments.find((e) => e.isGlobal);
  if (globalEnv) {
    for (const v of globalEnv.variables) {
      if (v.enabled && v.key.trim()) map[v.key.trim()] = v.value;
    }
  }
  if (activeEnvId && activeEnvId !== "global") {
    const active = environments.find((e) => e.id === activeEnvId);
    if (active) {
      for (const v of active.variables) {
        if (v.enabled && v.key.trim()) map[v.key.trim()] = v.value;
      }
    }
  }
  return map;
}

export function substitutePreview(input: string, vars: Record<string, string>): string {
  if (!input || !input.includes("{{")) return input;
  return input.replace(/\{\{\s*([^}]+?)\s*\}\}/g, (match, key: string) => {
    if (key in vars) return vars[key];
    return match;
  });
}
