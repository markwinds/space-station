// Pure UTF-8 / Byte encoding & decoding helpers for Dev / Codec Lab

export function utf8ToBytes(text: string): Uint8Array {
  return new TextEncoder().encode(text);
}

export function bytesToUtf8(bytes: Uint8Array): string {
  return new TextDecoder("utf-8", { fatal: false }).decode(bytes);
}

export function bytesToHex(bytes: Uint8Array, separator = "", uppercase = false): string {
  const parts: string[] = [];
  for (let i = 0; i < bytes.length; i++) {
    const h = bytes[i].toString(16).padStart(2, "0");
    parts.push(uppercase ? h.toUpperCase() : h);
  }
  return parts.join(separator);
}

export function parseHexToBytes(input: string): Uint8Array {
  // Supports "48 65 6c", "0x48, 0x65", "48:65:6c", "48656c"
  const cleaned = input
    .replace(/0x/gi, "")
    .replace(/[\s,:\-_;]+/g, "");
  if (!cleaned) return new Uint8Array(0);
  if (!/^[0-9a-fA-F]+$/.test(cleaned)) {
    throw new Error("Hex 输入包含非法字符（仅支持 0-9、A-F 及分隔符）");
  }
  if (cleaned.length % 2 !== 0) {
    throw new Error("Hex 字符串长度必须是偶数");
  }
  const out = new Uint8Array(cleaned.length / 2);
  for (let i = 0; i < out.length; i++) {
    out[i] = parseInt(cleaned.slice(i * 2, i * 2 + 2), 16);
  }
  return out;
}

export function bytesToBase64(bytes: Uint8Array, urlSafe = false): string {
  let binary = "";
  const chunk = 0x8000;
  for (let i = 0; i < bytes.length; i += chunk) {
    binary += String.fromCharCode(...bytes.subarray(i, i + chunk));
  }
  const std = btoa(binary);
  if (!urlSafe) return std;
  return std.replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
}

export function base64ToBytes(input: string): Uint8Array {
  let normalized = input.trim().replace(/\s+/g, "").replace(/-/g, "+").replace(/_/g, "/");
  if (!normalized) return new Uint8Array(0);
  while (normalized.length % 4 !== 0) normalized += "=";
  const binary = atob(normalized);
  const out = new Uint8Array(binary.length);
  for (let i = 0; i < binary.length; i++) {
    out[i] = binary.charCodeAt(i);
  }
  return out;
}

export function encodeUnicodeEscape(text: string): string {
  let out = "";
  for (const ch of text) {
    const cp = ch.codePointAt(0)!;
    if (cp < 0x20 || cp > 0x7e) {
      if (cp <= 0xffff) {
        out += `\\u${cp.toString(16).padStart(4, "0")}`;
      } else {
        out += `\\u{${cp.toString(16)}}`;
      }
    } else {
      out += ch;
    }
  }
  return out;
}

export function decodeUnicodeEscape(input: string): string {
  return input
    .replace(/\\u\{([0-9a-fA-F]+)\}/g, (_, hex: string) => {
      const cp = parseInt(hex, 16);
      return cp <= 0x10ffff ? String.fromCodePoint(cp) : _;
    })
    .replace(/\\u([0-9a-fA-F]{4})/g, (_, hex: string) => String.fromCharCode(parseInt(hex, 16)));
}

const HTML_ESCAPE_MAP: Record<string, string> = {
  "&": "&amp;",
  "<": "&lt;",
  ">": "&gt;",
  '"': "&quot;",
  "'": "&#39;",
};

export function encodeHtmlEntities(text: string): string {
  return text.replace(/[&<>"']/g, (ch) => HTML_ESCAPE_MAP[ch] || ch);
}

export function decodeHtmlEntities(input: string): string {
  const named: Record<string, string> = {
    amp: "&",
    lt: "<",
    gt: ">",
    quot: '"',
    apos: "'",
    nbsp: "\u00a0",
  };
  return input.replace(/&(#x[0-9a-fA-F]+|#[0-9]+|[a-zA-Z]+);/g, (full, body: string) => {
    if (body.startsWith("#x") || body.startsWith("#X")) {
      const cp = parseInt(body.slice(2), 16);
      return Number.isFinite(cp) && cp <= 0x10ffff ? String.fromCodePoint(cp) : full;
    }
    if (body.startsWith("#")) {
      const cp = parseInt(body.slice(1), 10);
      return Number.isFinite(cp) && cp <= 0x10ffff ? String.fromCodePoint(cp) : full;
    }
    return named[body] ?? full;
  });
}

export interface ParsedUrlInfo {
  protocol: string;
  host: string;
  pathname: string;
  hash: string;
  params: Array<{ key: string; value: string }>;
}

export function parseUrlDetails(input: string): ParsedUrlInfo | null {
  const trimmed = input.trim();
  if (!trimmed) return null;
  try {
    const u = new URL(trimmed);
    const params: Array<{ key: string; value: string }> = [];
    u.searchParams.forEach((value, key) => params.push({ key, value }));
    return {
      protocol: u.protocol,
      host: u.host,
      pathname: u.pathname,
      hash: u.hash,
      params,
    };
  } catch {
    // Also support bare query string like "a=1&b=hello%20world"
    if (trimmed.includes("=") && !/\s/.test(trimmed)) {
      const sp = new URLSearchParams(trimmed.startsWith("?") ? trimmed.slice(1) : trimmed);
      const params: Array<{ key: string; value: string }> = [];
      sp.forEach((value, key) => params.push({ key, value }));
      if (params.length > 0) {
        return { protocol: "", host: "", pathname: "", hash: "", params };
      }
    }
    return null;
  }
}
