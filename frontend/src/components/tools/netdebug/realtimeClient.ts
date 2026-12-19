import type { NetDebugHeaderItem } from "./types";

export interface RealtimeBridgeEvent {
  type: "connected" | "message" | "sse_event" | "closed" | "error";
  mode?: string;
  url?: string;
  peer?: string;
  statusCode?: number;
  statusText?: string;
  contentType?: string;
  headers?: NetDebugHeaderItem[];
  remoteIp?: string;
  remotePort?: number;
  tls?: { version?: string; cipher?: string; subject?: string };
  direction?: "in" | "out";
  frameType?: "text" | "binary" | "ping" | "pong" | "close" | "data";
  text?: string;
  base64?: string;
  size?: number;
  event?: string;
  id?: string;
  data?: string;
  raw?: string;
  code?: number;
  reason?: string;
  message?: string;
  timestamp?: string;
}

export function buildNetDebugWsUrl(): string {
  const proto = window.location.protocol === "https:" ? "wss:" : "ws:";
  return `${proto}//${window.location.host}/api/tools/net-debug/ws`;
}

export class RealtimeDebugClient {
  private ws: WebSocket | null = null;
  private onEvent: (ev: RealtimeBridgeEvent) => void;
  private onTransportClose: () => void;

  constructor(onEvent: (ev: RealtimeBridgeEvent) => void, onTransportClose: () => void) {
    this.onEvent = onEvent;
    this.onTransportClose = onTransportClose;
  }

  connect(payload: { mode: string; config: unknown; environmentId?: string }) {
    this.dispose();
    const ws = new WebSocket(buildNetDebugWsUrl());
    this.ws = ws;

    ws.onopen = () => {
      if (this.ws !== ws) return;
      ws.send(JSON.stringify({ type: "connect", ...payload }));
    };

    ws.onmessage = (event) => {
      if (this.ws !== ws) return;
      try {
        const parsed = JSON.parse(String(event.data)) as RealtimeBridgeEvent;
        this.onEvent(parsed);
      } catch {
        // Ignore malformed
      }
    };

    ws.onerror = () => {
      if (this.ws !== ws) return;
      this.onEvent({
        type: "error",
        message: "无法连接到后端调试通道 (/api/tools/net-debug/ws)",
        timestamp: new Date().toISOString(),
      });
    };

    ws.onclose = () => {
      if (this.ws !== ws) return;
      this.ws = null;
      this.onTransportClose();
    };
  }

  sendData(payload: { format: "text" | "hex" | "base64"; data: string; lineEnding?: "none" | "lf" | "crlf" }) {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) return false;
    this.ws.send(JSON.stringify({ type: "send", ...payload }));
    return true;
  }

  sendPing(data = "") {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) return false;
    this.ws.send(JSON.stringify({ type: "ping", data }));
    return true;
  }

  disconnect(mode?: string) {
    if (!this.ws) return;
    if (this.ws.readyState === WebSocket.OPEN) {
      this.ws.send(JSON.stringify({ type: "disconnect", mode, immediate: mode === "sse" }));
    }
    const ws = this.ws;
    window.setTimeout(() => {
      if (ws.readyState === WebSocket.OPEN || ws.readyState === WebSocket.CONNECTING) {
        ws.close();
      }
    }, 300);
  }

  dispose() {
    if (this.ws) {
      const ws = this.ws;
      this.ws = null;
      try {
        ws.close();
      } catch {
        // ignore
      }
    }
  }
}

export function base64ToUint8Array(b64: string): Uint8Array {
  if (!b64) return new Uint8Array(0);
  const raw = atob(b64);
  const out = new Uint8Array(raw.length);
  for (let i = 0; i < raw.length; i++) out[i] = raw.charCodeAt(i);
  return out;
}

export function base64ToHexInline(b64: string, maxBytes = 2048): string {
  const bytes = base64ToUint8Array(b64);
  const limit = Math.min(bytes.length, maxBytes);
  const parts: string[] = [];
  for (let i = 0; i < limit; i++) {
    parts.push(bytes[i].toString(16).toUpperCase().padStart(2, "0"));
  }
  const suffix = bytes.length > maxBytes ? ` … (+${bytes.length - maxBytes} B)` : "";
  return parts.join(" ") + suffix;
}

export function base64ToHexDump(b64: string, maxBytes = 4096): string {
  const bytes = base64ToUint8Array(b64);
  const limit = Math.min(bytes.length, maxBytes);
  const lines: string[] = [];
  for (let offset = 0; offset < limit; offset += 16) {
    const addr = offset.toString(16).toUpperCase().padStart(8, "0");
    const hexCols: string[] = [];
    let ascii = "";
    for (let i = 0; i < 16; i++) {
      if (offset + i < limit) {
        const b = bytes[offset + i];
        hexCols.push(b.toString(16).toUpperCase().padStart(2, "0"));
        ascii += b >= 32 && b <= 126 ? String.fromCharCode(b) : ".";
      } else {
        hexCols.push("  ");
        ascii += " ";
      }
    }
    const leftHex = hexCols.slice(0, 8).join(" ");
    const rightHex = hexCols.slice(8).join(" ");
    lines.push(`${addr}  ${leftHex}  ${rightHex}  |${ascii}|`);
  }
  if (bytes.length > maxBytes) {
    lines.push(`... 仅显示前 ${maxBytes} 字节，总计 ${bytes.length} 字节`);
  }
  return lines.join("\n");
}

export function tryFormatJson(text: string): { ok: boolean; formatted: string } {
  const trimmed = text.trim();
  if (!trimmed || (!trimmed.startsWith("{") && !trimmed.startsWith("["))) {
    return { ok: false, formatted: text };
  }
  try {
    return { ok: true, formatted: JSON.stringify(JSON.parse(trimmed), null, 2) };
  } catch {
    return { ok: false, formatted: text };
  }
}

export function formatShortClock(iso?: string): string {
  if (!iso) return "";
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return "";
  return `${String(d.getHours()).padStart(2, "0")}:${String(d.getMinutes()).padStart(2, "0")}:${String(d.getSeconds()).padStart(2, "0")}.${String(d.getMilliseconds()).padStart(3, "0")}`;
}
