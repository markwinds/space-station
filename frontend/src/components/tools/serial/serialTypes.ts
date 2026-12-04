import type { TerminalRecordingTarget } from "@/components/terminal/terminalRecording";
import type { TerminalRenderer, WebTerminalHandle } from "@/components/terminal/WebTerminal.types";

export type Location = "browser" | "shared" | "server" | "tcp";
export type SessionStatus = "connecting" | "open" | "closed" | "error";
export type SendMode = "text" | "hex";
export type ReceiveMode = "text" | "hex";
export type LineEnding = "none" | "lf" | "crlf";

export interface SerialSettings {
  baudRate: number;
  dataBits: 7 | 8;
  stopBits: 1 | 2;
  parity: "none" | "even" | "odd";
  flowControl: "none" | "hardware";
}

export interface BrowserPortItem {
  id: string;
  label: string;
  pluginTarget: string;
  port: SerialPort;
}

export interface BrowserShareSettings {
  enabled: boolean;
  name: string;
  writeEnabled: boolean;
}

export interface BrowserShareStatus {
  kind: "online" | "pending" | "offline";
  text: string;
}

export interface TcpTargetDraft {
  name: string;
  host: string;
  port: number | null;
  note: string;
}

export interface ByteRing {
  readonly byteLength: number;
  append(input: Uint8Array): number;
  take(maximumBytes: number): Uint8Array;
  snapshot(): Uint8Array;
  clear(): void;
}

export class BoundedByteRing implements ByteRing {
  private readonly storage: Uint8Array;
  private start = 0;
  private length = 0;

  constructor(capacity: number) {
    this.storage = new Uint8Array(capacity);
  }

  get byteLength() {
    return this.length;
  }

  append(input: Uint8Array) {
    if (!input.byteLength) return 0;
    const capacity = this.storage.byteLength;
    if (input.byteLength >= capacity) {
      const dropped = this.length + input.byteLength - capacity;
      this.storage.set(input.subarray(input.byteLength - capacity));
      this.start = 0;
      this.length = capacity;
      return dropped;
    }

    const overflow = Math.max(0, this.length + input.byteLength - capacity);
    if (overflow) {
      this.start = (this.start + overflow) % capacity;
      this.length -= overflow;
    }
    const end = (this.start + this.length) % capacity;
    const firstLength = Math.min(input.byteLength, capacity - end);
    this.storage.set(input.subarray(0, firstLength), end);
    if (firstLength < input.byteLength) this.storage.set(input.subarray(firstLength), 0);
    this.length += input.byteLength;
    return overflow;
  }

  take(maximumBytes: number) {
    const count = Math.min(this.length, Math.max(0, maximumBytes));
    const output = new Uint8Array(count);
    const firstLength = Math.min(count, this.storage.byteLength - this.start);
    output.set(this.storage.subarray(this.start, this.start + firstLength));
    if (firstLength < count) output.set(this.storage.subarray(0, count - firstLength), firstLength);
    this.start = (this.start + count) % this.storage.byteLength;
    this.length -= count;
    return output;
  }

  snapshot() {
    const output = this.take(this.length);
    this.append(output);
    return output;
  }

  clear() {
    this.start = 0;
    this.length = 0;
  }
}

export interface SerialRenderQueue {
  buffer: ByteRing;
  frame: number;
  writing: boolean;
  droppedBytes: number;
}

export interface SerialSession {
  key: string;
  location: Location;
  portId: string;
  name: string;
  tcpHost?: string;
  tcpPort?: number;
  settings: SerialSettings;
  status: SessionStatus;
  error: string;
  closing: boolean;
  reconnecting: boolean;
  rxBytes: number;
  txBytes: number;
  dtr: boolean;
  rts: boolean;
  history: ByteRing;
  renderQueue: SerialRenderQueue;
  socket?: WebSocket;
  socketOpened: boolean;
  keepaliveTimer?: number;
  retryTimer?: number;
  viewers: number;
  writeEnabled: boolean;
  relaySocket?: WebSocket;
  relayKeepaliveTimer?: number;
  relayRetryTimer?: number;
  relayRetryAttempt?: number;
  shareId?: string;
  pluginTarget?: string;
  bridgeConnected: boolean;
  sharing: boolean;
  relayBackpressured: boolean;
  readOnlyHintShown: boolean;
  browserPort?: SerialPort;
  reader?: ReadableStreamDefaultReader<Uint8Array>;
  readTask?: Promise<void>;
  writeChain: Promise<void>;
}

export interface SerialView extends TerminalRecordingTarget {
  id: string;
  sessionKey: string;
  title: string;
  command: string;
  commandHistory: string[];
  sendMode: SendMode;
  receiveMode: ReceiveMode;
  lineEnding: LineEnding;
  paused: boolean;
  pauseBuffer: ByteRing;
  pauseDroppedBytes: number;
  pauseBufferedBytes: number;
  hexColumnCount: number;
  repeatEnabled: boolean;
  repeatIntervalMs: number;
  repeatTimer?: number;
  ctrlModifier: boolean;
  altModifier: boolean;
  terminalView?: WebTerminalHandle;
  clipboardCleanup?: () => void;
  renderer: TerminalRenderer;
  searchResultIndex: number;
  searchResultCount: number;
  searchResultLimited: boolean;
}

export const baudOptions = [1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600, 1500000, 2000000]
  .map((value) => ({ label: String(value), value }));
export const dataBitsOptions = [7, 8].map((value) => ({ label: String(value), value }));
export const stopBitsOptions = [1, 2].map((value) => ({ label: String(value), value }));
export const parityOptions = [
  { label: "无", value: "none" },
  { label: "偶校验", value: "even" },
  { label: "奇校验", value: "odd" },
];
export const flowOptions = [
  { label: "无", value: "none" },
  { label: "硬件 RTS/CTS", value: "hardware" },
];
export const sendModeOptions = [
  { label: "文本", value: "text" },
  { label: "HEX", value: "hex" },
];
export const lineEndingOptions = [
  { label: "不追加", value: "none" },
  { label: "LF", value: "lf" },
  { label: "CRLF", value: "crlf" },
];

export const browserSerialBufferSize = 8 * 1024 * 1024;
export const serialHistoryBytes = 512 * 1024;
export const serialRenderQueueBytes = 2 * 1024 * 1024;
export const serialPauseBufferBytes = 1024 * 1024;
export const serialRenderBatchBytes = 64 * 1024;
export const serialRelayMaximumBufferedBytes = 4 * 1024 * 1024;
export const maximumConsecutiveSerialReadErrors = 12;
export const recoverableSerialReadErrors = new Set([
  "BufferOverrunError",
  "BreakError",
  "FramingError",
  "ParityError",
  "UnknownError",
]);

export function createClientId(): string {
  return window.crypto?.randomUUID?.() || `${Date.now()}-${Math.random().toString(16).slice(2)}`;
}

export function websocketUrl(path: string): string {
  const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  return `${protocol}//${window.location.host}${path}`;
}

export function formatTcpEndpoint(host: string, port: number): string {
  const normalizedHost = host.trim();
  const bracketed = normalizedHost.includes(":") && !normalizedHost.startsWith("[") ? `[${normalizedHost}]` : normalizedHost;
  return `tcp://${bracketed}:${port}`;
}

export function settingsMatch(left: SerialSettings, right: SerialSettings): boolean {
  return left.baudRate === right.baudRate
    && left.dataBits === right.dataBits
    && left.stopBits === right.stopBits
    && left.parity === right.parity
    && left.flowControl === right.flowControl;
}

export function formatSerialFrameSummary(settings: SerialSettings): string {
  const parityCode = settings.parity === "even" ? "E" : settings.parity === "odd" ? "O" : "N";
  return `${settings.dataBits}${parityCode}${settings.stopBits}`;
}

export function formatByteCount(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

export function formatHexOutput(bytes: Uint8Array, startColumn = 0): { text: string; nextColumn: number } {
  const parts: string[] = [];
  let column = startColumn;
  for (let index = 0; index < bytes.byteLength; index += 1) {
    const hex = bytes[index].toString(16).toUpperCase().padStart(2, "0");
    if (column > 0) {
      parts.push(column === 8 ? "  " : " ");
    }
    parts.push(hex);
    column += 1;
    if (column >= 16) {
      parts.push("\r\n");
      column = 0;
    }
  }
  return { text: parts.join(""), nextColumn: column };
}

export function statusText(session: SerialSession): string {
  if (session.status === "connecting") return "连接中";
  if (session.status === "error") return "连接失败";
  if (session.status === "closed") return "已断开";
  if (session.location === "server" || session.location === "tcp") return `已连接 · ${session.viewers || 1} 个客户端`;
  if (session.location === "shared") return `已连接 · ${session.viewers || 1} 个订阅`;
  return session.sharing ? `已连接 · 已共享 · ${session.viewers} 个远程客户端` : "已连接";
}

export function locationText(location: Location): string {
  return location === "browser" ? "本机浏览器" : location === "shared" ? "浏览器共享" : location === "tcp" ? "TCP 透传" : "服务器";
}

export function errorMessage(error: unknown): string {
  if (error instanceof Error) return error.message;
  return String(error);
}

export function serialReadErrorName(error: unknown): string {
  if (error && typeof error === "object" && "name" in error && typeof error.name === "string") return error.name;
  return /buffer\s*overrun/i.test(errorMessage(error)) ? "BufferOverrunError" : "";
}

export function encodeSerialComposerPayload(command: string, sendMode: SendMode, lineEnding: LineEnding): Uint8Array {
  if (sendMode === "hex") {
    const tokens = command.trim().split(/[\s,;:-]+/).filter(Boolean);
    const bytes: number[] = [];
    for (const rawToken of tokens) {
      const token = rawToken.replace(/^0x/i, "");
      if (!token || token.length % 2 !== 0 || !/^[0-9a-f]+$/i.test(token)) {
        throw new Error("HEX 内容必须由完整的两位十六进制字节组成。");
      }
      for (let offset = 0; offset < token.length; offset += 2) {
        bytes.push(Number.parseInt(token.slice(offset, offset + 2), 16));
      }
    }
    if (!bytes.length) throw new Error("HEX 内容必须由完整的两位十六进制字节组成。");
    return Uint8Array.from(bytes);
  }
  const ending = lineEnding === "lf" ? "\n" : lineEnding === "crlf" ? "\r\n" : "";
  return new TextEncoder().encode(command + ending);
}
