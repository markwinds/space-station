import type { Terminal } from "@xterm/xterm";
import type { SshCredentialProfile, SshHost, SshProxyProfile } from "@/api";
import type { TerminalRecordingTarget } from "@/components/terminal/terminalRecording";
import type { WebTerminalHandle } from "@/components/terminal/WebTerminal.types";
export {
  applyTerminalModifiers,
  buildSpecialKeySequence,
  controlCharacter,
  type TerminalModifier,
  type TerminalSpecialKey,
} from "@/components/terminal/terminalKeys";

export type ConnectionStatus = "connecting" | "reconnecting" | "authenticating" | "connected" | "closed" | "error";
export type HostView = "all" | "favorites" | "recent";
export type HostSortMode = "added" | "name";
export type HostSortDirection = "asc" | "desc";

export interface HostSortConfiguration {
  mode: HostSortMode;
  addedDirection: HostSortDirection;
  nameDirection: HostSortDirection;
}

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
    skipHostKeyCheck: false,
    credentialId: "",
    proxyId: "",
    hasCredential: false,
    useAgent: false,
    jumpHostId: "",
    favorite: false,
    lastUsedAt: "",
  };
}

export function effectiveHostUsername(
  host: Pick<SshHost, "username" | "credentialId">,
  credentials: SshCredentialProfile[],
): string {
  const own = host.username.trim();
  if (own) return own;
  if (!host.credentialId) return "";
  return credentials.find((item) => item.id === host.credentialId)?.username.trim() || "";
}

export function credentialMethodLabel(method: SshCredentialProfile["method"]): string {
  return method === "privateKey" ? "私钥" : "密码";
}

export function credentialOptionLabel(credential: SshCredentialProfile): string {
  const parts = [credential.name, credentialMethodLabel(credential.method)];
  if (credential.username.trim()) parts.push(credential.username.trim());
  return parts.join(" · ");
}

export function proxyTypeLabel(type: SshProxyProfile["type"]): string {
  return type === "http" ? "HTTP" : "SOCKS5";
}

export function proxyOptionLabel(proxy: SshProxyProfile): string {
  return `${proxy.name} · ${proxyTypeLabel(proxy.type)} · ${proxy.host}:${proxy.port}`;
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
