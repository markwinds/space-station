import type { Terminal } from "@xterm/xterm";
import type { SshHost } from "@/api";
import type { TerminalRecordingTarget } from "@/components/terminal/terminalRecording";
import type { WebTerminalHandle } from "@/components/terminal/WebTerminal.types";

export type ConnectionStatus = "connecting" | "reconnecting" | "authenticating" | "connected" | "closed" | "error";
export type HostView = "all" | "favorites" | "recent";
export type HostSortMode = "added" | "name";
export type HostSortDirection = "asc" | "desc";

export interface HostSortConfiguration {
  mode: HostSortMode;
  addedDirection: HostSortDirection;
  nameDirection: HostSortDirection;
}

export type TerminalModifier = "ctrl" | "alt";
export type TerminalSpecialKey =
  | "escape"
  | "tab"
  | "arrowLeft"
  | "arrowDown"
  | "arrowUp"
  | "arrowRight"
  | "home"
  | "end"
  | "pageUp"
  | "pageDown"
  | "pipe"
  | "slash"
  | "dash"
  | "tilde";

export interface CredentialData {
  method: string;
  password: string;
  privateKey: string;
  passphrase: string;
}

export interface CredentialDraft extends CredentialData {
  remember: boolean;
  persist: boolean;
}

export interface FingerprintRequest {
  tabId: string;
  host: string;
  port: number;
  fingerprint: string;
}

export interface TerminalTab extends TerminalRecordingTarget {
  id: string;
  host: SshHost;
  customTitle: string;
  pinned: boolean;
  status: ConnectionStatus;
  message: string;
  socket: WebSocket;
  terminal?: Terminal;
  terminalView?: WebTerminalHandle;
  connectPayload: Record<string, unknown>;
  pendingCredential?: CredentialData;
  rememberCredential: boolean;
  persistCredential: boolean;
  usedStoredCredential: boolean;
  restoreBuffer?: string;
  renderer: "webgl" | "canvas";
  searchResultIndex: number;
  searchResultCount: number;
  searchResultLimited: boolean;
  clipboardCleanup?: () => void;
  reconnectHintShown: boolean;
  socketReady: boolean;
  automaticRetryCount: number;
  resumeToken: string;
  connectionId: string;
  lastServerSequence: number;
  pendingOutput: Uint8Array[];
  reconnectTimer?: number;
  resumeDeadline?: number;
  heartbeatTimer?: number;
  lastClientPongAt?: number;
  intentionalClose: boolean;
  commandDraft: string;
  commandHistory: string[];
  ctrlModifier: boolean;
  altModifier: boolean;
}

export function createSshId(): string {
  return window.crypto?.randomUUID?.() || `${Date.now()}-${Math.random().toString(16).slice(2)}`;
}

export function emptyHost(): SshHost {
  return {
    id: "",
    protocol: "ssh",
    name: "",
    host: "",
    port: 22,
    username: "root",
    group: "",
    hostKeySha256: "",
    useAgent: false,
    jumpHostId: "",
    favorite: false,
    lastUsedAt: "",
  };
}

export function isTelnet(host: Pick<SshHost, "protocol">): boolean {
  return host.protocol === "telnet";
}

export function hostProtocolLabel(host: Pick<SshHost, "protocol">): string {
  return isTelnet(host) ? "TELNET" : "SSH";
}

export function tabTitle(tab: Pick<TerminalTab, "customTitle" | "host">): string {
  return tab.customTitle.trim() || tab.host.name;
}

export function isTransientSshError(content: string): boolean {
  return /无法连接 (?:SSH|Telnet) 主机|Telnet 连接超时|DNS 解析超时|TCP 连接超时|SSH 握手(?:失败|超时)|socket|Unable to exchange encryption keys|Failure establishing SSH session/i.test(content);
}

export function controlCharacter(data: string): string {
  if (data.length !== 1) return data;
  if (data === "/") return "\x1f";
  if (data === "?") return "\x7f";
  const code = data.toUpperCase().charCodeAt(0);
  return code >= 64 && code <= 95 ? String.fromCharCode(code - 64) : data;
}

export function applyTerminalModifiers(tab: Pick<TerminalTab, "ctrlModifier" | "altModifier">, data: string): string {
  const useCtrl = tab.ctrlModifier;
  const useAlt = tab.altModifier;
  tab.ctrlModifier = false;
  tab.altModifier = false;
  const result = useCtrl ? controlCharacter(data) : data;
  return useAlt ? `\x1b${result}` : result;
}

const ARROW_KEY_FINALS: Partial<Record<TerminalSpecialKey, string>> = {
  arrowLeft: "D",
  arrowDown: "B",
  arrowUp: "A",
  arrowRight: "C",
};

const SPECIAL_KEY_MAP: Partial<Record<TerminalSpecialKey, string>> = {
  escape: "\x1b",
  tab: "\t",
  home: "\x1b[H",
  end: "\x1b[F",
  pageUp: "\x1b[5~",
  pageDown: "\x1b[6~",
  pipe: "|",
  slash: "/",
  dash: "-",
  tilde: "~",
};

export function buildSpecialKeySequence(
  tab: Pick<TerminalTab, "ctrlModifier" | "altModifier" | "terminal">,
  key: TerminalSpecialKey,
): string {
  const useCtrl = tab.ctrlModifier;
  const useAlt = tab.altModifier;
  tab.ctrlModifier = false;
  tab.altModifier = false;

  const arrowFinal = ARROW_KEY_FINALS[key];
  if (arrowFinal) {
    if (useCtrl || useAlt) {
      const modifier = useCtrl && useAlt ? 7 : useCtrl ? 5 : 3;
      return `\x1b[1;${modifier}${arrowFinal}`;
    }
    return tab.terminal?.modes.applicationCursorKeysMode ? `\x1bO${arrowFinal}` : `\x1b[${arrowFinal}`;
  }

  let data = SPECIAL_KEY_MAP[key] || "";
  if (useCtrl) data = controlCharacter(data);
  if (useAlt) data = `\x1b${data}`;
  return data;
}
