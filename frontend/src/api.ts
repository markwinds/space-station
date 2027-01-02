import axios from "axios";
import { createClientId } from "@/utils/id";

export interface HealthResponse {
  ok: boolean;
  service: string;
  version: string;
}

export interface SharedCommandSnippet {
  id: string;
  name: string;
  command: string;
  action: "insert" | "run";
}

export interface BuildInfo {
  version: string;
  gitCommit: string;
  gitCommitDate: string;
  buildTime: string;
  platform: string;
}

export interface RuntimeCertificateSummary {
  loaded: boolean;
  error?: string;
  subjectCn?: string;
  issuerCn?: string;
  validFrom?: string;
  validTo?: string;
  validFromIso?: string;
  validToIso?: string;
  daysRemaining?: number;
  status?: "valid" | "expiringSoon" | "expired" | "notYetValid";
  selfSigned?: boolean;
  sha256Fingerprint?: string;
  publicKeyAlgorithm?: string;
  publicKeyBits?: number;
  sanDns?: string[];
  sanIps?: string[];
}

export interface RuntimeDiskSpace {
  availableBytes: number;
  totalBytes: number;
}

export interface RuntimeStatus {
  startedAt: string;
  uptimeSeconds: number;
  activePort: number;
  activeHttpEnabled: boolean;
  activeHttpPort: number;
  activeMutualTls: boolean;
  activeDataPath: string;
  activeLogSize: number;
  tlsHotReloadSeconds: number;
  pendingRestart: boolean;
  pendingRestartFields: string[];
  certificate?: RuntimeCertificateSummary;
  disk?: RuntimeDiskSpace | null;
}

export interface ValidateTlsPathsResponse {
  ok: boolean;
  valid: boolean;
  message: string;
  certificate?: RuntimeCertificateSummary;
}

export interface RuntimeLogsResponse {
  ok: boolean;
  exists?: boolean;
  path?: string;
  size?: number;
  lineCount?: number;
  truncated?: boolean;
  content?: string;
  message?: string;
}

export interface AppConfig {
  dataPath: string;
  logLevel: "trace" | "debug" | "info" | "warn" | "error";
  port: number;
  httpEnabled: boolean;
  httpPort: number;
  certificatePath: string;
  privateKeyPath: string;
  trustedRootCertificatePath: string;
  configPath: string;
  logPath: string;
  buildInfo?: BuildInfo;
  runtime?: RuntimeStatus;
  restartRequired?: boolean;
  immediateApplied?: string[];
}

export interface CertificateSubject {
  commonName?: string;
  organization?: string;
  organizationalUnit?: string;
  country?: string;
  state?: string;
  locality?: string;
  email?: string;
}

export interface CertificateSan {
  dns?: string[];
  ips?: string[];
  emails?: string[];
  uris?: string[];
}

export interface GenerateCertificateRequest {
  subject: CertificateSubject;
  san: CertificateSan;
  isCa: boolean;
  pathLen?: number;
  validDays: number;
  keyAlgorithm: "rsa" | "ec" | "ed25519";
  keyBits?: number;
  ecCurve?: string;
  serialNumber?: string;
  keyUsage?: string[];
  extendedKeyUsage?: string[];
}

export interface GenerateCertificateResponse {
  ok: boolean;
  error?: string;
  privateKeyPem: string;
  publicKeyPem: string;
  csrPem: string;
  certificatePem: string;
  summary?: ParsedCertificateInfo;
}

export interface SignCertificateRequest {
  caCertificatePem: string;
  caPrivateKeyPem: string;
  caPrivateKeyPassword?: string;
  csrPem: string;
  san: CertificateSan;
  isCa?: boolean;
  pathLen?: number;
  validDays: number;
  serialNumber?: string;
  keyUsage?: string[];
  extendedKeyUsage?: string[];
}

export interface SignCertificateResponse {
  ok: boolean;
  error?: string;
  certificatePem: string;
  fullchainPem?: string;
  summary?: ParsedCertificateInfo;
}

export interface ParseCsrRequest {
  csrPem: string;
}

export interface ParsedCsrResponse {
  ok: boolean;
  error?: string;
  subject: CertificateSubject & { raw: string };
  publicKeyAlgorithm: string;
  publicKeyBits: number;
  signatureAlgorithm: string;
  signatureValid: boolean;
  san: Required<CertificateSan>;
  keyUsage: string[];
  extendedKeyUsage: string[];
  keyUsageText: string;
  extendedKeyUsageText: string;
}

export interface CreateP12Request {
  certificatePem: string;
  privateKeyPem: string;
  privateKeyPassword?: string;
  caCertificatePem?: string;
  password?: string;
  friendlyName?: string;
  encryptionMode?: "compat" | "modern";
}

export interface CreateP12Response {
  ok: boolean;
  error?: string;
  filename: string;
  p12Base64: string;
  encryptionMode?: "compat" | "modern";
}

export interface ParseP12Request {
  p12Base64: string;
  password?: string;
}

export interface ParseCertificateRequest {
  certificatePem?: string;
  certificateBase64?: string;
}

export interface ParsedCertificateInfo {
  version: number;
  serialNumber: string;
  serialNumberHex: string;
  subject: CertificateSubject & { raw: string };
  issuer: CertificateSubject & { raw: string };
  validFrom: string;
  validTo: string;
  validFromIso?: string;
  validToIso?: string;
  daysRemaining?: number;
  status?: "valid" | "expiringSoon" | "expired" | "notYetValid";
  sha256Fingerprint?: string;
  sha1Fingerprint?: string;
  signatureAlgorithm: string;
  publicKeyAlgorithm: string;
  publicKeyBits: number;
  isCa: boolean;
  selfSigned: boolean;
  san: Required<CertificateSan>;
  basicConstraints: string;
  keyUsage: string;
  extendedKeyUsage: string;
  pem?: string;
}

export interface ParsedCertificateResponse extends ParsedCertificateInfo {
  ok: boolean;
  error?: string;
  chainCount?: number;
  certificates?: ParsedCertificateInfo[];
}

export interface ParsedP12Certificate extends ParsedCertificateInfo {
  role: "certificate" | "ca";
}

export interface ParsedP12Response {
  ok: boolean;
  error?: string;
  friendlyName: string;
  hasPrivateKey: boolean;
  privateKeyAlgorithm: string;
  privateKeyBits: number;
  privateKeyPem?: string;
  certificatePem?: string;
  caChainPem?: string;
  certificateCount: number;
  caCertificateCount: number;
  certificates: ParsedP12Certificate[];
}

export interface VerifyCertificateRequest {
  certificatePem: string;
  privateKeyPem?: string;
  privateKeyPassword?: string;
  caCertificatePem?: string;
}

export interface VerifyCertificateCheckItem {
  key: string;
  label: string;
  passed: boolean;
  detail: string;
}

export interface VerifyCertificateResponse {
  ok: boolean;
  error?: string;
  overallValid: boolean;
  certificate: ParsedCertificateInfo;
  checks: VerifyCertificateCheckItem[];
}

export interface InspectRemoteCertificateResponse {
  ok: boolean;
  error?: string;
  host: string;
  port: number;
  tlsVersion: string;
  cipher: string;
  chainCount: number;
  fullchainPem: string;
  certificates: ParsedP12Certificate[];
}

export interface TimeManagerBoard {
  id: string;
  name: string;
  createdAt: string;
  updatedAt: string;
}

export interface TimeManagerTask {
  id: string;
  boardId: string;
  title: string;
  icon: string;
  parentId: string | null;
  tagIds: string[];
  scheduledAt: string;
  completed: boolean;
  notes: string;
  sortOrder: number;
  createdAt: string;
  updatedAt: string;
}

export interface TimeManagerTag {
  id: string;
  name: string;
  color: string;
}

export type TimeManagerFilterField = "tag" | "completed" | "scheduledAt" | "keyword";
export type TimeManagerFilterOperator = "contains" | "equals" | "before" | "after" | "empty" | "notEmpty";

export interface TimeManagerFilterCondition {
  id: string;
  field: TimeManagerFilterField;
  operator: TimeManagerFilterOperator;
  value: string | boolean;
}

export interface TimeManagerSavedFilter {
  id: string;
  name: string;
  logic: "all" | "any";
  nodeId: string | null;
  conditions: TimeManagerFilterCondition[];
  createdAt: string;
  updatedAt: string;
}

export interface TimeManagerSettings {
  calendarStartHour: number;
  calendarEndHour: number;
  openDetailsOnNodeClick: boolean;
}

export interface TimeManagerState {
  boards: TimeManagerBoard[];
  activeBoardId: string;
  tasks: TimeManagerTask[];
  tags: TimeManagerTag[];
  filters: TimeManagerSavedFilter[];
  collapsedNodeIds: string[];
  settings: TimeManagerSettings;
}

export type HabitKind = "build" | "reduce";
export type HabitScheduleMode = "weekdays" | "weeklyTarget";

export interface Habit {
  id: string;
  title: string;
  kind: HabitKind;
  color: string;
  schedule: {
    mode: HabitScheduleMode;
    weekdays: number[];
    targetPerWeek: number;
  };
  alternative: string;
  archived: boolean;
  archivedAt: string;
  createdAt: string;
  updatedAt: string;
}

export interface HabitLog {
  habitId: string;
  date: string;
  completed: boolean;
  skipped: boolean;
  occurrences: number;
  replacements: number;
  confirmed: boolean;
  note: string;
  updatedAt: string;
}

export interface HabitState {
  version: 2;
  habits: Habit[];
  logs: HabitLog[];
  settings: {
    weekStartsOn: number;
  };
}

export interface SshHost {
  id: string;
  protocol?: "ssh" | "telnet";
  name: string;
  host: string;
  port: number;
  username: string;
  group: string;
  hostKeySha256: string;
  skipHostKeyCheck?: boolean;
  credentialId?: string;
  proxyId?: string;
  hasCredential?: boolean;
  useAgent?: boolean;
  jumpHostId?: string;
  favorite?: boolean;
  lastUsedAt?: string;
}

export interface SshCredentialProfile {
  id: string;
  name: string;
  method: "password" | "privateKey";
  username: string;
  hasPassphrase: boolean;
  usedByCount: number;
  createdAt?: string;
  updatedAt?: string;
}

export interface SaveSshCredentialPayload {
  id?: string;
  name: string;
  method: "password" | "privateKey";
  username?: string;
  password?: string;
  privateKey?: string;
  passphrase?: string;
  clearPassphrase?: boolean;
}

export interface SshProxyProfile {
  id: string;
  name: string;
  type: "socks5" | "http";
  host: string;
  port: number;
  username: string;
  hasPassword: boolean;
  usedByCount: number;
  createdAt?: string;
  updatedAt?: string;
}

export interface SaveSshProxyPayload {
  id?: string;
  name: string;
  type: "socks5" | "http";
  host: string;
  port: number;
  username?: string;
  password?: string;
  clearPassword?: boolean;
}

export interface DocFolder {
  id: string;
  name: string;
  parentId: string;
  createdAt: string;
  updatedAt: string;
}

export interface DocMeta {
  id: string;
  title: string;
  folderId: string;
  pinned: boolean;
  createdAt: string;
  updatedAt: string;
}

export interface DocDetail extends DocMeta {
  content: string;
}

export interface DocSearchResult {
  id: string;
  title: string;
  folderId: string;
  snippet: string;
  updatedAt: string;
}

export interface DocAssetResponse {
  ok: boolean;
  id?: string;
  filename: string;
  kind?: "image" | "drawio";
  url: string;
  updatedAt: string;
}

export interface SftpItem {
  name: string;
  path: string;
  type: "directory" | "file" | "symlink";
  size: number;
  modifiedAt: number;
}

export interface SftpListResponse {
  path: string;
  parentPath: string;
  items: SftpItem[];
}

export interface LocalFileBreadcrumb {
  label: string;
  path: string;
}

export interface LocalFileVolume {
  label: string;
  path: string;
  availableBytes: number;
  totalBytes: number;
}

export interface LocalFileItem {
  name: string;
  path: string;
  type: "directory" | "file" | "symlink" | "other";
  size: number;
  modifiedAt: number;
  hidden: boolean;
}

export interface LocalFileListResponse {
  ok: boolean;
  path: string;
  parentPath: string;
  homePath: string;
  rootPath: string;
  availableBytes: number;
  trashSupported: boolean;
  breadcrumbs: LocalFileBreadcrumb[];
  volumes?: LocalFileVolume[];
  items: LocalFileItem[];
}

export interface LocalFileContentResponse {
  ok: boolean;
  path: string;
  name: string;
  size: number;
  modifiedAt: number;
  binary: boolean;
  truncated: boolean;
  content: string;
}

export interface SshPortForward {
  id: string;
  hostId: string;
  localPort: number;
  remoteHost: string;
  remotePort: number;
  running: boolean;
  message: string;
}

export interface TransferServerConfig {
  configVersion: number;
  listenAddress: string;
  tlsEnabled: boolean;
  tlsPort: number;
  plainEnabled: boolean;
  plainPort: number;
  certificatePath: string;
  privateKeyPath: string;
  clientCaPath: string;
  destinationRoot: string;
  basisRoots: string[];
  sameNameMatchThreshold: number;
  overwrite: boolean;
}

export interface TransferFileProgress {
  fileId: string;
  path: string;
  stage: "hashing" | "scanning" | "uploading" | "verifying" | "completed" | "failed" | "cancelled";
  fileSize: number;
  matchedBytes: number;
  uploadedBytes: number;
  wireBytes: number;
  compressedChunks: number;
  bytesPerSec?: number;
  durationMs?: number;
  compressionMode: "none" | "chunk" | "stream";
  error: string;
}

export interface TransferJob {
  id: string;
  status: "queued" | "running" | "completed" | "failed" | "cancelled";
  targetHost?: string;
  targetPort?: number;
  tlsEnabled?: boolean;
  compressionMode?: "none" | "chunk" | "stream";
  chunkSize?: number;
  requestFiles?: string[];
  createdAt?: number;
  startedAt?: number;
  finishedAt?: number;
  durationMs?: number;
  error: string;
  files: TransferFileProgress[];
}

export interface TransferDefaultTls {
  certificatePath: string;
  privateKeyPath: string;
  trustedRootCertificatePath: string;
}

export interface TransferState {
  server: TransferServerConfig;
  serverRunning: boolean;
  defaultTls?: TransferDefaultTls;
  jobs: TransferJob[];
}

export interface TransferClientRequest {
  host: string;
  port: number;
  tlsEnabled: boolean;
  certificatePath: string;
  privateKeyPath: string;
  serverCaPath: string;
  serverName: string;
  chunkSize: number;
  compressionMode: "none" | "chunk" | "stream";
  files: string[];
}

export interface BackendSerialPort {
  id: string;
  name: string;
  path: string;
}

export interface BrowserSerialShare {
  id: string;
  name: string;
  portLabel: string;
  pluginTarget?: string;
  writeEnabled: boolean;
  viewers: number;
}

export interface TcpSerialTarget {
  id: string;
  name: string;
  host: string;
  port: number;
  note?: string;
  createdAt?: string;
  updatedAt?: string;
}

export interface TerminalPluginManifest {
  id: string;
  name: string;
  enabled: boolean;
  entry: string;
  transports: Array<"serial" | "ssh" | "browser-serial">;
  targets: string[];
  allowedHosts: string[];
  memoryLimitMiB: number;
  executionTimeoutMs: number;
  maxConcurrentRequests: number;
  maxResponseBytes: number;
}

export interface TerminalPluginStatus {
  directory: string;
  id?: string;
  name?: string;
  enabled?: boolean;
  loaded: boolean;
  transports?: string[];
  targets?: string[];
  allowedHosts?: string[];
  error?: string;
}

export interface TerminalPluginListResponse {
  directory: string;
  plugins: TerminalPluginStatus[];
}

export interface EffectiveTerminalPluginResponse {
  transport: string;
  target: string;
  plugins: TerminalPluginStatus[];
}

export interface TerminalPluginDetail {
  manifest: TerminalPluginManifest;
  source: string;
}

export interface AuthenticatorEntry {
  id: string;
  name: string;
  issuer: string;
  account: string;
  algorithm: "SHA1" | "SHA256" | "SHA512";
  digits: 6 | 8;
  period: number;
  code: string;
  remaining: number;
}

export interface AuthenticatorEntryInput {
  id: string;
  name: string;
  issuer: string;
  account: string;
  secret: string;
  algorithm: "SHA1" | "SHA256" | "SHA512";
  digits: 6 | 8;
  period: number;
}

export interface AuthenticatorEntriesResponse {
  entries: AuthenticatorEntry[];
  serverTime: number;
}

const api = axios.create({
  baseURL: "/api",
  timeout: 10000,
});

async function terminalPluginRequest<T>(request: () => Promise<T>): Promise<T> {
  try {
    return await request();
  } catch (error) {
    if (!axios.isAxiosError(error) || error.response) throw error;
    await new Promise((resolve) => window.setTimeout(resolve, 250));
    return request();
  }
}

export async function fetchHealth(): Promise<HealthResponse> {
  const { data } = await api.get<HealthResponse>("/health");
  return data;
}

export async function fetchBackendSerialPorts(): Promise<{ ports: BackendSerialPort[] }> {
  const { data } = await api.get<{ ports: BackendSerialPort[] }>("/tools/serial/ports");
  return data;
}

export async function fetchBrowserSerialShares(): Promise<{ shares: BrowserSerialShare[] }> {
  const { data } = await api.get<{ shares: BrowserSerialShare[] }>("/tools/serial/browser-shares", {
    params: { _: Date.now() },
    headers: { "Cache-Control": "no-cache" },
  });
  return data;
}

export async function fetchTcpSerialTargets(): Promise<{ targets: TcpSerialTarget[] }> {
  const { data } = await api.get<{ targets: TcpSerialTarget[] }>("/tools/serial/tcp-targets", {
    params: { _: Date.now() },
    headers: { "Cache-Control": "no-cache" },
  });
  return data;
}

export async function saveTcpSerialTargets(targets: TcpSerialTarget[]): Promise<{ ok: boolean; targets: TcpSerialTarget[] }> {
  const { data } = await api.put<{ ok: boolean; targets: TcpSerialTarget[] }>("/tools/serial/tcp-targets", { targets });
  return data;
}

export async function fetchTerminalPlugins(): Promise<TerminalPluginListResponse> {
  const { data } = await terminalPluginRequest(() => api.get<TerminalPluginListResponse>("/tools/terminal/plugins", {
    params: { _: Date.now() },
  }));
  return data;
}

export async function fetchEffectiveTerminalPlugins(
  transport: string,
  target: string,
): Promise<EffectiveTerminalPluginResponse> {
  const { data } = await terminalPluginRequest(() => api.get<EffectiveTerminalPluginResponse>(
    "/tools/terminal/plugins/effective",
    { params: { transport, target, _: Date.now() } },
  ));
  return data;
}

export async function fetchTerminalPlugin(pluginId: string): Promise<TerminalPluginDetail> {
  const { data } = await terminalPluginRequest(() => api.get<TerminalPluginDetail>(`/tools/terminal/plugins/${encodeURIComponent(pluginId)}`));
  return data;
}

export async function saveTerminalPlugin(pluginId: string, detail: TerminalPluginDetail): Promise<void> {
  await terminalPluginRequest(() => api.put(`/tools/terminal/plugins/${encodeURIComponent(pluginId)}`, detail));
}

export async function deleteTerminalPlugin(pluginId: string): Promise<void> {
  await terminalPluginRequest(() => api.delete(`/tools/terminal/plugins/${encodeURIComponent(pluginId)}`));
}

export async function reloadTerminalPlugins(): Promise<void> {
  await terminalPluginRequest(() => api.post("/tools/terminal/plugins/reload"));
}

export async function fetchAuthenticatorEntries(): Promise<AuthenticatorEntriesResponse> {
  const { data } = await api.get<AuthenticatorEntriesResponse>("/tools/authenticator/entries");
  return data;
}

export async function saveAuthenticatorEntry(payload: AuthenticatorEntryInput): Promise<AuthenticatorEntry> {
  const { data } = await api.post<{ ok: boolean; entry: AuthenticatorEntry }>("/tools/authenticator/entries", payload);
  return data.entry;
}

export async function deleteAuthenticatorEntry(id: string): Promise<void> {
  await api.delete("/tools/authenticator/entries", { params: { id } });
}

export async function fetchConfig(): Promise<AppConfig> {
  const { data } = await api.get<AppConfig>("/config", {
    params: { _: Date.now() },
    headers: { "Cache-Control": "no-cache" },
  });
  return data;
}

export async function updateConfig(
  payload: Partial<
    Pick<
      AppConfig,
      | "dataPath"
      | "logLevel"
      | "port"
      | "httpEnabled"
      | "httpPort"
      | "certificatePath"
      | "privateKeyPath"
      | "trustedRootCertificatePath"
    >
  >,
): Promise<AppConfig> {
  const { data } = await api.put<AppConfig>("/config", payload);
  return data;
}

export async function validateTlsPaths(payload: {
  certificatePath: string;
  privateKeyPath: string;
  trustedRootCertificatePath: string;
}): Promise<ValidateTlsPathsResponse> {
  const { data } = await api.post<ValidateTlsPathsResponse>("/config/validate-tls", payload);
  return data;
}

export async function fetchRuntimeLogs(lines = 200): Promise<RuntimeLogsResponse> {
  const { data } = await api.get<RuntimeLogsResponse>("/config/logs", {
    params: { lines, _: Date.now() },
    headers: { "Cache-Control": "no-cache" },
  });
  return data;
}

export function runtimeLogsDownloadUrl(): string {
  return "/api/config/logs?download=1";
}

export async function generateCertificateBundle(payload: GenerateCertificateRequest): Promise<GenerateCertificateResponse> {
  const { data } = await api.post<GenerateCertificateResponse>("/certificates/generate", payload);
  return data;
}

export async function signCertificateRequest(payload: SignCertificateRequest): Promise<SignCertificateResponse> {
  const { data } = await api.post<SignCertificateResponse>("/certificates/sign", payload);
  return data;
}

export async function parseCsr(payload: ParseCsrRequest): Promise<ParsedCsrResponse> {
  const { data } = await api.post<ParsedCsrResponse>("/certificates/parse-csr", payload);
  return data;
}

export async function createP12(payload: CreateP12Request): Promise<CreateP12Response> {
  const { data } = await api.post<CreateP12Response>("/certificates/p12", payload);
  return data;
}

export async function parseP12(payload: ParseP12Request): Promise<ParsedP12Response> {
  const { data } = await api.post<ParsedP12Response>("/certificates/parse-p12", payload);
  return data;
}

export async function parseCertificate(payload: ParseCertificateRequest): Promise<ParsedCertificateResponse> {
  const { data } = await api.post<ParsedCertificateResponse>("/certificates/parse", payload);
  return data;
}

export async function verifyCertificateMatch(payload: VerifyCertificateRequest): Promise<VerifyCertificateResponse> {
  const { data } = await api.post<VerifyCertificateResponse>("/certificates/verify", payload);
  return data;
}

export async function inspectRemoteCertificate(host: string, port = 443): Promise<InspectRemoteCertificateResponse> {
  const { data } = await api.post<InspectRemoteCertificateResponse>("/certificates/inspect-remote", { host, port }, { timeout: 15000 });
  return data;
}

export async function fetchTimeManagerState(): Promise<TimeManagerState> {
  const { data } = await api.get<TimeManagerState>("/tools/time-manager/state");
  return data;
}

export async function saveTimeManagerState(payload: TimeManagerState): Promise<void> {
  await api.put("/tools/time-manager/state", payload);
}

export async function fetchHabitState(): Promise<HabitState> {
  const { data } = await api.get<HabitState>("/tools/habits/state");
  return data;
}

export async function saveHabitState(payload: HabitState): Promise<void> {
  await api.put("/tools/habits/state", payload);
}

export async function fetchSharedCommandSnippets(): Promise<SharedCommandSnippet[]> {
  const { data } = await api.get<{ snippets: SharedCommandSnippet[] }>("/tools/terminal/snippets");
  return data.snippets;
}

export async function saveSharedCommandSnippet(snippet: SharedCommandSnippet): Promise<SharedCommandSnippet> {
  const { data } = await api.put<{ snippet: SharedCommandSnippet }>("/tools/terminal/snippets", snippet);
  return data.snippet;
}

export async function deleteSharedCommandSnippet(id: string): Promise<void> {
  await api.delete("/tools/terminal/snippets", { params: { id } });
}

export async function fetchSshHosts(): Promise<{ hosts: SshHost[] }> {
  const { data } = await api.get<{ hosts: SshHost[] }>("/tools/ssh/hosts");
  return data;
}

export async function saveSshHosts(hosts: SshHost[]): Promise<void> {
  await api.put("/tools/ssh/hosts", { hosts });
}

export async function fetchSshCredentials(): Promise<{ credentials: SshCredentialProfile[] }> {
  const { data } = await api.get<{ credentials: SshCredentialProfile[] }>("/tools/ssh/credentials");
  return data;
}

export async function saveSshCredential(
  payload: SaveSshCredentialPayload,
): Promise<{ ok: boolean; credential: SshCredentialProfile }> {
  const { data } = await api.put<{ ok: boolean; credential: SshCredentialProfile }>("/tools/ssh/credentials", payload);
  return data;
}

export async function deleteSshCredentialProfile(id: string): Promise<void> {
  await api.delete("/tools/ssh/credentials", { params: { id } });
}

export async function fetchSshProxies(): Promise<{ proxies: SshProxyProfile[] }> {
  const { data } = await api.get<{ proxies: SshProxyProfile[] }>("/tools/ssh/proxies");
  return data;
}

export async function saveSshProxy(
  payload: SaveSshProxyPayload,
): Promise<{ ok: boolean; proxy: SshProxyProfile }> {
  const { data } = await api.put<{ ok: boolean; proxy: SshProxyProfile }>("/tools/ssh/proxies", payload);
  return data;
}

export async function deleteSshProxyProfile(id: string): Promise<void> {
  await api.delete("/tools/ssh/proxies", { params: { id } });
}

export async function fetchDocsTree(): Promise<{ folders: DocFolder[]; docs: DocMeta[] }> {
  const { data } = await api.get<{ folders: DocFolder[]; docs: DocMeta[] }>("/tools/docs/tree");
  return data;
}

export async function createDocFolder(payload: { name: string; parentId?: string }): Promise<DocFolder> {
  const { data } = await api.post<{ ok: boolean; folder: DocFolder }>("/tools/docs/folders", payload);
  return data.folder;
}

export async function updateDocFolder(payload: { id: string; name?: string; parentId?: string }): Promise<DocFolder> {
  const { data } = await api.put<{ ok: boolean; folder: DocFolder }>("/tools/docs/folders", payload);
  return data.folder;
}

export async function deleteDocFolder(id: string): Promise<void> {
  await api.delete("/tools/docs/folders", { params: { id } });
}

export async function fetchDoc(id: string): Promise<DocDetail> {
  const { data } = await api.get<{ doc: DocDetail }>("/tools/docs/doc", { params: { id } });
  return data.doc;
}

export async function createDoc(payload: { title?: string; folderId?: string; content?: string }): Promise<DocDetail> {
  const { data } = await api.post<{ ok: boolean; doc: DocDetail }>("/tools/docs/doc", payload);
  return data.doc;
}

export async function updateDoc(payload: {
  id: string;
  title?: string;
  folderId?: string;
  pinned?: boolean;
  content?: string;
}): Promise<DocDetail> {
  const { data } = await api.put<{ ok: boolean; doc: DocDetail }>("/tools/docs/doc", payload);
  return data.doc;
}

export async function deleteDoc(id: string): Promise<void> {
  await api.delete("/tools/docs/doc", { params: { id } });
}

export async function searchDocs(q: string): Promise<DocSearchResult[]> {
  const { data } = await api.get<{ results: DocSearchResult[] }>("/tools/docs/search", { params: { q } });
  return data.results;
}

export async function uploadDocAsset(ext: string, content: Blob | string): Promise<DocAssetResponse> {
  const contentType = typeof content === "string" ? "image/svg+xml" : (content.type || "application/octet-stream");
  const { data } = await api.post<DocAssetResponse>("/tools/docs/assets", content, {
    params: { ext },
    headers: { "Content-Type": contentType },
    timeout: 60000,
  });
  return data;
}

export async function updateDocAsset(filename: string, content: Blob | string): Promise<DocAssetResponse> {
  const contentType = typeof content === "string" ? "image/svg+xml" : (content.type || "application/octet-stream");
  const { data } = await api.put<DocAssetResponse>(`/tools/docs/assets/${encodeURIComponent(filename)}`, content, {
    headers: { "Content-Type": contentType },
    timeout: 60000,
  });
  return data;
}

export async function listLocalFiles(path = ""): Promise<LocalFileListResponse> {
  const { data } = await api.get<LocalFileListResponse>("/tools/files/list", { params: { path }, timeout: 30000 });
  return data;
}

export async function createLocalFolder(parent: string, name: string): Promise<void> {
  await api.post("/tools/files/folder", { parent, name });
}

export async function renameLocalFile(path: string, name: string): Promise<void> {
  await api.put("/tools/files/rename", { path, name });
}

export async function deleteLocalFile(path: string): Promise<void> {
  await api.delete("/tools/files/item", { data: { path }, timeout: 30000 });
}

export async function moveLocalFilesToTrash(paths: string[]): Promise<void> {
  await api.post("/tools/files/trash", { paths }, { timeout: 300000 });
}

export type LocalFileConflictPolicy = "error" | "replace" | "keepBoth" | "skip";

export async function transferLocalFiles(
  sources: string[],
  destination: string,
  operation: "copy" | "move",
  conflictPolicy: LocalFileConflictPolicy = "error",
): Promise<{ completed: number; skipped: number }> {
  const { data } = await api.post<{ completed: number; skipped: number }>("/tools/files/transfer", {
    sources,
    destination,
    operation,
    conflictPolicy,
  }, { timeout: 300000 });
  return data;
}

export async function uploadLocalFile(
  directory: string,
  file: File,
  onProgress?: (loaded: number) => void,
): Promise<void> {
  const chunkSize = 8 * 1024 * 1024;
  const uploadId = createClientId("up");
  let offset = 0;
  do {
    const end = Math.min(file.size, offset + chunkSize);
    const chunk = file.slice(offset, end);
    const formData = new FormData();
    formData.append("uploadId", uploadId);
    formData.append("directory", directory);
    formData.append("fileName", file.name);
    formData.append("offset", String(offset));
    formData.append("totalSize", String(file.size));
    formData.append("files", chunk, "chunk");
    const chunkStart = offset;
    await api.post("/tools/files/upload", formData, {
      timeout: 300000,
      onUploadProgress: (event) => onProgress?.(Math.min(file.size, chunkStart + Math.min(chunk.size, event.loaded))),
    });
    offset = end;
    onProgress?.(offset);
  } while (offset < file.size);
}

export function localFileDownloadUrl(path: string) {
  return `/api/tools/files/download?${new URLSearchParams({ path }).toString()}`;
}

export function localFilePreviewUrl(path: string) {
  return `/api/tools/files/preview?${new URLSearchParams({ path }).toString()}`;
}

export async function createLocalFile(parent: string, name: string): Promise<void> {
  await api.post("/tools/files/file", { parent, name });
}

export async function readLocalFileContent(path: string): Promise<LocalFileContentResponse> {
  const { data } = await api.get<LocalFileContentResponse>("/tools/files/content", { params: { path }, timeout: 30000 });
  return data;
}

export async function writeLocalFileContent(path: string, content: string): Promise<{ size: number; modifiedAt: number }> {
  const { data } = await api.put<{ size: number; modifiedAt: number }>("/tools/files/content", { path, content }, { timeout: 30000 });
  return data;
}

export async function revealLocalFile(path: string): Promise<void> {
  await api.post("/tools/files/reveal", { path });
}

export async function openLocalFileWithSystem(path: string): Promise<void> {
  await api.post("/tools/files/open", { path });
}

export async function compressLocalFiles(sources: string[], name = ""): Promise<{ path: string; name: string }> {
  const { data } = await api.post<{ path: string; name: string }>("/tools/files/compress", { sources, name }, { timeout: 300000 });
  return data;
}

export async function extractLocalArchive(path: string, toSubfolder = true): Promise<{ targetDir: string; name: string }> {
  const { data } = await api.post<{ targetDir: string; name: string }>("/tools/files/extract", { path, toSubfolder }, { timeout: 300000 });
  return data;
}

export async function prewarmSftp(hostId: string): Promise<void> {
  try {
    await api.post("/tools/ssh/sftp/prewarm", { hostId }, { timeout: 10000 });
  } catch {
    // 预热失败不影响后续按需建连。
  }
}

export async function listSftp(hostId: string, path = "/", signal?: AbortSignal): Promise<SftpListResponse> {
  const { data } = await api.get<SftpListResponse>("/tools/ssh/sftp/list", {
    params: { hostId, path },
    timeout: 45000,
    signal,
  });
  return data;
}

export async function createSftpFolder(hostId: string, path: string): Promise<void> {
  await api.post("/tools/ssh/sftp/folder", { hostId, path }, { timeout: 45000 });
}

export async function deleteSftpItem(hostId: string, path: string, directory: boolean): Promise<void> {
  await api.delete("/tools/ssh/sftp/item", { data: { hostId, path, directory }, timeout: 45000 });
}

export async function renameSftpItem(hostId: string, from: string, to: string): Promise<void> {
  await api.put("/tools/ssh/sftp/rename", { hostId, from, to }, { timeout: 45000 });
}

export interface SftpUploadStatus {
  found: boolean;
  id?: string;
  status?: "queued" | "connecting" | "uploading" | "retrying" | "finalizing" | "success" | "error" | "cancelled";
  writtenBytes?: number;
  acceptedBytes?: number;
  totalBytes?: number;
  queuedChunks?: number;
  maxQueuedChunks?: number;
  speedBytesPerSec?: number;
  retryCount?: number;
  message?: string;
}

export async function fetchSftpUploadStatus(uploadId: string): Promise<SftpUploadStatus> {
  const { data } = await api.get<SftpUploadStatus>("/tools/ssh/sftp/upload/status", {
    params: { uploadId },
    timeout: 15000,
  });
  return data;
}

export async function dismissSftpUpload(uploadId: string, cancel = false): Promise<void> {
  await api.delete("/tools/ssh/sftp/upload/status", {
    params: cancel ? { uploadId, cancel: "1" } : { uploadId },
    timeout: 30000,
  });
}

export interface UploadSftpOptions {
  uploadId?: string;
  signal?: AbortSignal;
  onStatus?: (status: SftpUploadStatus) => void;
}

function sleepAbortable(ms: number, signal?: AbortSignal): Promise<void> {
  return new Promise((resolve, reject) => {
    if (signal?.aborted) {
      reject(new Error("上传已取消"));
      return;
    }
    const timer = window.setTimeout(() => {
      signal?.removeEventListener("abort", onAbort);
      resolve();
    }, ms);
    const onAbort = () => {
      window.clearTimeout(timer);
      reject(new Error("上传已取消"));
    };
    signal?.addEventListener("abort", onAbort, { once: true });
  });
}

export async function uploadSftpFile(
  hostId: string,
  path: string,
  file: File,
  options: UploadSftpOptions = {},
): Promise<void> {
  const maximumFileSize = 2 * 1024 * 1024 * 1024;
  const chunkSize = 2 * 1024 * 1024;
  if (file.size > maximumFileSize) throw new Error(`“${file.name}”超过 2 GiB 上传限制`);
  const uploadId = options.uploadId ?? createClientId("sftp");
  let pollTimer: number | undefined;
  let pollInFlight = false;
  let stopped = false;
  let backendTerminated = false;
  let latestStatus: SftpUploadStatus | undefined;

  const syncStatus = async (): Promise<SftpUploadStatus | undefined> => {
    if (stopped || pollInFlight) return latestStatus;
    pollInFlight = true;
    try {
      const status = await fetchSftpUploadStatus(uploadId);
      if (!stopped) {
        latestStatus = status;
        if (status.found) {
          options.onStatus?.(status);
          if (status.status === "success" || status.status === "error" || status.status === "cancelled") {
            backendTerminated = true;
          }
        }
      }
      return status;
    } catch {
      return undefined;
    } finally {
      pollInFlight = false;
    }
  };

  const assertBackendHealthy = () => {
    if (!latestStatus?.found) return;
    if (latestStatus.status === "error") {
      backendTerminated = true;
      throw new Error(latestStatus.message || "上传失败");
    }
    if (latestStatus.status === "cancelled") {
      backendTerminated = true;
      throw new Error("上传已取消");
    }
  };

  const handleAbort = () => {
    void dismissSftpUpload(uploadId, true).catch(() => undefined);
  };
  if (options.signal) {
    if (options.signal.aborted) {
      throw new Error("上传已取消");
    }
    options.signal.addEventListener("abort", handleAbort, { once: true });
  }

  pollTimer = window.setInterval(() => void syncStatus(), 350);
  try {
    let offset = 0;
    do {
      if (options.signal?.aborted) throw new Error("上传已取消");
      assertBackendHealthy();

      // Proactive backpressure: wait while backend chunk queue is already full.
      while (
        offset > 0 &&
        latestStatus?.found &&
        (latestStatus.queuedChunks ?? 0) >= (latestStatus.maxQueuedChunks ?? 3)
      ) {
        assertBackendHealthy();
        await sleepAbortable(350, options.signal);
        await syncStatus();
      }
      assertBackendHealthy();

      const end = Math.min(file.size, offset + chunkSize);
      const chunk = file.slice(offset, end);
      const formData = new FormData();
      formData.append("uploadId", uploadId);
      formData.append("hostId", hostId);
      formData.append("path", path);
      formData.append("offset", String(offset));
      formData.append("totalSize", String(file.size));
      formData.append("files", chunk, file.name);

      const { data } = await api.post<{
        ok?: boolean;
        accepted?: boolean;
        retryAfterMs?: number;
        message?: string;
      }>("/tools/ssh/sftp/upload", formData, {
        timeout: 60000,
        signal: options.signal,
      });

      if (data?.accepted === false) {
        await sleepAbortable(Math.max(200, Number(data.retryAfterMs) || 400), options.signal);
        await syncStatus();
        continue;
      }

      offset = end;
      if (offset === chunkSize || offset === file.size) void syncStatus();
    } while (offset < file.size);

    // All chunks have been accepted by backend; wait for remote SFTP write, fstat, and atomic rename.
    let consecutivePollErrors = 0;
    while (true) {
      if (options.signal?.aborted) throw new Error("上传已取消");
      const status = await syncStatus();
      if (!status) {
        consecutivePollErrors += 1;
        if (consecutivePollErrors >= 15) throw new Error("无法获取上传完成状态，请检查服务连接");
        await sleepAbortable(500, options.signal);
        continue;
      }
      consecutivePollErrors = 0;
      if (!status.found) {
        backendTerminated = true;
        throw new Error("上传会话已失效，请重新上传");
      }
      if (status.status === "success") {
        backendTerminated = true;
        options.onStatus?.({
          ...status,
          writtenBytes: file.size,
          acceptedBytes: file.size,
          totalBytes: file.size,
          speedBytesPerSec: 0,
        });
        return;
      }
      if (status.status === "error") {
        backendTerminated = true;
        throw new Error(status.message || "上传失败");
      }
      if (status.status === "cancelled") {
        backendTerminated = true;
        throw new Error("上传已取消");
      }
      await sleepAbortable(350, options.signal);
    }
  } catch (error) {
    if (!backendTerminated) {
      void dismissSftpUpload(uploadId, true).catch(() => undefined);
    }
    if (options.signal?.aborted || (axios.isAxiosError(error) && error.code === "ERR_CANCELED")) {
      throw new Error("上传已取消");
    }
    throw error;
  } finally {
    stopped = true;
    if (pollTimer !== undefined) window.clearInterval(pollTimer);
    options.signal?.removeEventListener("abort", handleAbort);
  }
}

export interface SftpDownloadStatus {
  found: boolean;
  id?: string;
  status?: "queued" | "downloading" | "success" | "error";
  downloadedBytes?: number;
  totalBytes?: number;
  speedBytesPerSec?: number;
  message?: string;
}

export function sftpDownloadUrl(hostId: string, path: string, downloadId: string): string {
  const query = new URLSearchParams({ hostId, path, downloadId });
  return `/api/tools/ssh/sftp/download?${query.toString()}`;
}

export async function streamSftpDownload(
  hostId: string,
  path: string,
  downloadId: string,
  filename: string,
  onProgress?: (loaded: number) => void,
  signal?: AbortSignal,
): Promise<void> {
  const response = await fetch(sftpDownloadUrl(hostId, path, downloadId), {
    cache: "no-store",
    credentials: "same-origin",
    signal,
  });
  if (!response.ok) {
    let detail = `下载请求失败（HTTP ${response.status}）`;
    try {
      const body = await response.json() as { message?: string };
      if (body.message) detail = body.message;
    } catch {
      // Keep the HTTP error when the server did not return JSON.
    }
    throw new Error(detail);
  }
  if (!response.body) throw new Error("浏览器不支持流式下载响应");

  const temporaryName = `space-station-download-${downloadId}`;
  const storage = navigator.storage as StorageManager & {
    getDirectory?: () => Promise<FileSystemDirectoryHandle>;
  };
  let directory: FileSystemDirectoryHandle | undefined;
  let temporaryFile: FileSystemFileHandle | undefined;
  let writer: FileSystemWritableFileStream | undefined;
  try {
    directory = await storage.getDirectory?.();
    if (directory) {
      temporaryFile = await directory.getFileHandle(temporaryName, { create: true });
      writer = await temporaryFile.createWritable();
    }
  } catch {
    directory = undefined;
    temporaryFile = undefined;
    writer = undefined;
  }

  const chunks: BlobPart[] = [];
  const reader = response.body.getReader();
  let loaded = 0;
  let blob: Blob;
  try {
    while (true) {
      const { done, value } = await reader.read();
      if (done) break;
      if (writer) await writer.write(new Blob([value]));
      else chunks.push(value.slice().buffer);
      loaded += value.byteLength;
      onProgress?.(loaded);
    }
    if (writer) {
      await writer.close();
      writer = undefined;
    }
    try {
      const status = await fetchSftpDownloadStatus(downloadId);
      if (status.found && status.status === "error") {
        throw new Error(status.message || "远程文件下载失败");
      }
    } catch (statusError) {
      if (statusError instanceof Error && !axios.isAxiosError(statusError)) {
        throw statusError;
      }
    }
    blob = temporaryFile ? await temporaryFile.getFile() : new Blob(chunks, { type: "application/octet-stream" });
  } catch (error) {
    await reader.cancel().catch(() => undefined);
    await writer?.abort().catch(() => undefined);
    if (directory) await directory.removeEntry(temporaryName).catch(() => undefined);
    if (signal?.aborted) throw new Error("下载已取消");
    throw error;
  }

  const objectUrl = URL.createObjectURL(blob);
  const anchor = document.createElement("a");
  anchor.href = objectUrl;
  anchor.download = filename;
  document.body.appendChild(anchor);
  anchor.click();
  anchor.remove();

  window.setTimeout(() => {
    URL.revokeObjectURL(objectUrl);
    if (directory) void directory.removeEntry(temporaryName).catch(() => undefined);
  }, 60_000);
}

export async function fetchSftpDownloadStatus(downloadId: string): Promise<SftpDownloadStatus> {
  const { data } = await api.get<SftpDownloadStatus>("/tools/ssh/sftp/download/status", {
    params: { downloadId },
    timeout: 30000,
  });
  return data;
}

export async function dismissSftpDownload(downloadId: string, cancel = false): Promise<void> {
  await api.delete("/tools/ssh/sftp/download/status", {
    params: cancel ? { downloadId, cancel: "1" } : { downloadId },
    timeout: 30000,
  });
}

export async function fetchSshPortForwards(): Promise<{ forwards: SshPortForward[] }> {
  const { data } = await api.get<{ forwards: SshPortForward[] }>("/tools/ssh/forwards");
  return data;
}

export async function startSshPortForward(payload: { hostId: string; localPort: number; remoteHost: string; remotePort: number }): Promise<void> {
  await api.post("/tools/ssh/forwards", payload);
}

export async function stopSshPortForward(id: string): Promise<void> {
  await api.delete(`/tools/ssh/forwards/${encodeURIComponent(id)}`);
}

export interface SshMonitorCpuTicks {
  id: string;
  user: number;
  system: number;
  iowait: number;
  idle: number;
  steal: number;
  total: number;
}

export interface SshMonitorProcessSample {
  pid: number;
  matchTag: string;
  matchedPattern: string;
  comm: string;
  cmdline: string;
  cpuTicks: number;
  rssKiB: number;
  vmSizeKiB: number;
  threads: number;
  fdReadable: boolean;
  fdCount: number;
  fdSoftLimit: number;
  fdHardLimit: number;
}

export interface SshMonitorSampleResponse {
  supported: boolean;
  os?: string;
  message?: string;
  timestampMs: number;
  host?: {
    hostname: string;
    kernel: string;
    arch: string;
    uptimeSeconds: number;
    load1: number;
    load5: number;
    load15: number;
  };
  cpu?: {
    total: SshMonitorCpuTicks;
    cores: SshMonitorCpuTicks[];
  };
  memory?: {
    totalKiB: number;
    availableKiB: number;
    usedKiB: number;
    freeKiB: number;
    buffersKiB: number;
    cachedKiB: number;
    swapTotalKiB: number;
    swapUsedKiB: number;
  };
  systemFd?: {
    allocated: number;
    free: number;
    max: number;
  };
  processes?: SshMonitorProcessSample[];
}

export interface SshMonitorProcessListItem {
  pid: number;
  comm: string;
  cmdline: string;
  rssKiB: number;
  threads: number;
  fdReadable: boolean;
  fdCount: number;
}

export interface SshMonitorProcessListResponse {
  supported: boolean;
  os?: string;
  processes: SshMonitorProcessListItem[];
}

export interface SshMonitorFdDetailResponse {
  found: boolean;
  permissionDenied?: boolean;
  pid: number;
  comm?: string;
  total?: number;
  sampled?: number;
  truncated?: boolean;
  softLimit?: number;
  hardLimit?: number;
  message?: string;
  categories?: {
    socket: number;
    pipe: number;
    anon_inode: number;
    device: number;
    file: number;
    deleted: number;
  };
  topTargets?: Array<{ target: string; count: number }>;
}

export async function fetchSshMonitorSample(payload: {
  hostId: string;
  pids?: number[];
  processPatterns?: string[];
}): Promise<SshMonitorSampleResponse> {
  const { data } = await api.post<SshMonitorSampleResponse>("/tools/ssh/monitor/sample", payload, { timeout: 15000 });
  return data;
}

export async function fetchSshMonitorProcesses(payload: {
  hostId: string;
  query?: string;
}): Promise<SshMonitorProcessListResponse> {
  const { data } = await api.post<SshMonitorProcessListResponse>("/tools/ssh/monitor/processes", payload, { timeout: 18000 });
  return data;
}

export async function fetchSshMonitorFdDetail(payload: {
  hostId: string;
  pid: number;
}): Promise<SshMonitorFdDetailResponse> {
  const { data } = await api.post<SshMonitorFdDetailResponse>("/tools/ssh/monitor/fd-detail", payload, { timeout: 15000 });
  return data;
}

export interface SshMonitorConfig {
  hostId: string;
  enabled: boolean;
  intervalSeconds: number;
  retentionHours: number;
  pids: number[];
  processPatterns: string[];
  updatedAtMs: number;
}

export interface SshMonitorCollectorStatus {
  running: boolean;
  lastSampleMs: number;
  lastError: string;
  consecutiveErrors: number;
  hostMeta?: {
    hostname?: string;
    kernel?: string;
    arch?: string;
    uptimeSeconds?: number;
    load1?: number;
    load5?: number;
    load15?: number;
  };
}

export interface SshMonitorStorageStats {
  sampleCount: number;
  oldestSampleMs: number;
  newestSampleMs: number;
}

export interface SshMonitorConfigResponse {
  config: SshMonitorConfig;
  status: SshMonitorCollectorStatus;
  storage: SshMonitorStorageStats;
}

export interface SshMonitorHistoryProcessPoint {
  pid: number;
  comm: string;
  cmdline?: string;
  matchedPattern?: string;
  fdReadable: boolean;
  fdCount: number;
  fdSoftLimit: number;
  fdHardLimit: number;
  rssKiB: number;
  threads: number;
  cpuPct: number | null;
}

export interface SshMonitorHistoryPoint {
  tsMs: number;
  cpuTotal: number | null;
  cpuUser: number | null;
  cpuSys: number | null;
  cpuIowait: number | null;
  cores: Record<string, number>;
  memTotalKiB: number;
  memUsedKiB: number;
  memAvailKiB: number;
  memCachedKiB: number;
  swapTotalKiB: number;
  swapUsedKiB: number;
  sysFdAlloc: number;
  sysFdMax: number;
  load1: number;
  load5: number;
  load15: number;
  uptimeSec: number;
  processes: SshMonitorHistoryProcessPoint[];
}

export interface SshMonitorHistoryResponse extends SshMonitorConfigResponse {
  totalInRange: number;
  points: SshMonitorHistoryPoint[];
}

export async function fetchSshMonitorConfig(hostId: string): Promise<SshMonitorConfigResponse> {
  const { data } = await api.get<SshMonitorConfigResponse>("/tools/ssh/monitor/config", { params: { hostId } });
  return data;
}

export async function saveSshMonitorConfig(payload: {
  hostId: string;
  enabled?: boolean;
  intervalSeconds?: number;
  retentionHours?: number;
  pids?: number[];
  processPatterns?: string[];
}): Promise<SshMonitorConfigResponse> {
  const { data } = await api.put<SshMonitorConfigResponse>("/tools/ssh/monitor/config", payload);
  return data;
}

export async function fetchSshMonitorHistory(payload: {
  hostId: string;
  rangeMinutes?: number;
  fromMs?: number;
  toMs?: number;
  maxPoints?: number;
}): Promise<SshMonitorHistoryResponse> {
  const { data } = await api.post<SshMonitorHistoryResponse>("/tools/ssh/monitor/history", payload, { timeout: 15000 });
  return data;
}

export async function clearSshMonitorHistory(hostId: string): Promise<{ ok: boolean; deleted: number }> {
  const { data } = await api.delete<{ ok: boolean; deleted: number }>("/tools/ssh/monitor/history", { params: { hostId } });
  return data;
}

export async function fetchTransferState(): Promise<TransferState> {
  const { data } = await api.get<TransferState>("/tools/transfer/state");
  return data;
}

export async function saveTransferServerConfig(config: TransferServerConfig): Promise<TransferServerConfig> {
  const { data } = await api.put<TransferServerConfig>("/tools/transfer/server/config", config);
  return data;
}

export async function startTransferServer(): Promise<void> {
  await api.post("/tools/transfer/server/start");
}

export async function stopTransferServer(): Promise<void> {
  await api.post("/tools/transfer/server/stop");
}

export async function startTransferClientJob(config: TransferClientRequest): Promise<{ jobId: string }> {
  const { data } = await api.post<{ jobId: string }>("/tools/transfer/client/jobs", config);
  return data;
}

export async function testTransferConnection(
  config: Omit<TransferClientRequest, "files" | "chunkSize" | "compressionMode">,
): Promise<{ ok: boolean; latencyMs: number; protocolVersion: number; tlsEnabled: boolean }> {
  const { data } = await api.post<{ ok: boolean; latencyMs: number; protocolVersion: number; tlsEnabled: boolean }>(
    "/tools/transfer/client/test",
    config,
    { timeout: 15000 },
  );
  return data;
}

export async function cancelTransferClientJob(id: string): Promise<void> {
  await api.post(`/tools/transfer/client/jobs/${encodeURIComponent(id)}/cancel`);
}

export async function deleteTransferClientJob(id: string): Promise<void> {
  await api.delete(`/tools/transfer/client/jobs/${encodeURIComponent(id)}`);
}

export async function clearFinishedTransferJobs(): Promise<{ removed: number }> {
  const { data } = await api.delete<{ removed: number }>("/tools/transfer/client/jobs");
  return data;
}

export interface AiProfile {
  id: string;
  name: string;
  provider: "openai-compatible";
  baseUrl: string;
  model: string;
  hasApiKey: boolean;
  proxy: string;
  verifyTls: boolean;
  temperature: number;
  maxTokens: number;
  timeoutSeconds: number;
  isDefault: boolean;
  createdAt?: string;
  updatedAt?: string;
}

export interface SaveAiProfilePayload {
  id?: string;
  name: string;
  provider?: "openai-compatible";
  baseUrl: string;
  model: string;
  apiKey?: string;
  clearApiKey?: boolean;
  proxy?: string;
  verifyTls?: boolean;
  temperature?: number;
  maxTokens?: number;
  timeoutSeconds?: number;
  isDefault?: boolean;
}

export interface TestAiProfilePayload {
  id?: string;
  baseUrl: string;
  model?: string;
  apiKey?: string;
  clearApiKey?: boolean;
  proxy?: string;
  verifyTls?: boolean;
  timeoutSeconds?: number;
}

export interface TestAiProfileResponse {
  ok: boolean;
  status?: number;
  latencyMs?: number;
  message: string;
  models: string[];
}

export interface AiChatMessagePayload {
  role: "user" | "assistant";
  content: string;
}

export interface AiTerminalContextPayload {
  source?: "selection" | "tail";
  text?: string;
  lineCount?: number;
  title?: string;
  protocol?: string;
  target?: string;
  baudRate?: number;
  receiveMode?: string;
  sendMode?: string;
  lineEnding?: string;
}

export interface AiChatStreamRequest {
  profileId?: string;
  model?: string;
  mode: "ssh" | "serial" | "ssh-inline" | "serial-inline" | "terminal-plugin" | "general";
  messages: AiChatMessagePayload[];
  terminalContext?: AiTerminalContextPayload;
}

export interface AiChatStreamCallbacks {
  onDelta: (delta: { content?: string; reasoning?: string }) => void;
  onDone?: (payload: { finishReason?: string }) => void;
  onError?: (message: string) => void;
}

export async function fetchAiProfiles(): Promise<AiProfile[]> {
  const { data } = await api.get<{ profiles: AiProfile[] }>("/ai/profiles");
  return Array.isArray(data.profiles) ? data.profiles : [];
}

export async function saveAiProfile(payload: SaveAiProfilePayload): Promise<{ profile: AiProfile; profiles: AiProfile[] }> {
  const { data } = await api.put<{ ok: boolean; profile: AiProfile; profiles: AiProfile[] }>("/ai/profiles", payload);
  return { profile: data.profile, profiles: Array.isArray(data.profiles) ? data.profiles : [] };
}

export async function deleteAiProfile(id: string): Promise<AiProfile[]> {
  const { data } = await api.delete<{ ok: boolean; profiles: AiProfile[] }>("/ai/profiles", { params: { id } });
  return Array.isArray(data.profiles) ? data.profiles : [];
}

export async function testAiProfile(payload: TestAiProfilePayload): Promise<TestAiProfileResponse> {
  const { data } = await api.post<TestAiProfileResponse>("/ai/profiles/test", payload, { timeout: 25000 });
  return data;
}

export async function streamAiChat(
  request: AiChatStreamRequest,
  callbacks: AiChatStreamCallbacks,
  signal?: AbortSignal,
): Promise<void> {
  const response = await fetch("/api/ai/chat/stream", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      Accept: "text/event-stream",
    },
    body: JSON.stringify(request),
    signal,
  });

  if (!response.ok) {
    let message = `AI 请求失败（HTTP ${response.status}）`;
    try {
      const json = await response.json();
      if (typeof json?.message === "string" && json.message.trim()) {
        message = json.message;
      }
    } catch {
      // ignore non-json error response
    }
    throw new Error(message);
  }

  if (!response.body) {
    throw new Error("浏览器不支持流式读取响应。");
  }

  const reader = response.body.getReader();
  const decoder = new TextDecoder("utf-8");
  let buffer = "";
  let currentEvent = "message";
  let dataLines: string[] = [];
  let finished = false;

  const dispatchEvent = () => {
    if (dataLines.length === 0) {
      currentEvent = "message";
      return;
    }
    const rawData = dataLines.join("\n").trim();
    const eventName = currentEvent || "message";
    currentEvent = "message";
    dataLines = [];
    if (!rawData) return;

    let parsed: Record<string, unknown> | null = null;
    try {
      parsed = JSON.parse(rawData) as Record<string, unknown>;
    } catch {
      return;
    }

    if (eventName === "delta") {
      callbacks.onDelta({
        content: typeof parsed.content === "string" ? parsed.content : undefined,
        reasoning: typeof parsed.reasoning === "string" ? parsed.reasoning : undefined,
      });
    } else if (eventName === "error") {
      const errMsg = typeof parsed.message === "string" && parsed.message ? parsed.message : "AI 响应出错";
      finished = true;
      callbacks.onError?.(errMsg);
    } else if (eventName === "done") {
      finished = true;
      callbacks.onDone?.({
        finishReason: typeof parsed.finishReason === "string" ? parsed.finishReason : undefined,
      });
    }
  };

  try {
    while (true) {
      const { value, done } = await reader.read();
      if (done) break;
      buffer += decoder.decode(value, { stream: true });
      const lines = buffer.split("\n");
      buffer = lines.pop() ?? "";
      for (const rawLine of lines) {
        const line = rawLine.endsWith("\r") ? rawLine.slice(0, -1) : rawLine;
        if (line === "") {
          dispatchEvent();
        } else if (line.startsWith("event:")) {
          currentEvent = line.slice(6).trim();
        } else if (line.startsWith("data:")) {
          dataLines.push(line.slice(5).trimStart());
        }
      }
    }
    buffer += decoder.decode();
    if (buffer.trim()) {
      for (const rawLine of buffer.split("\n")) {
        const line = rawLine.endsWith("\r") ? rawLine.slice(0, -1) : rawLine;
        if (line === "") dispatchEvent();
        else if (line.startsWith("event:")) currentEvent = line.slice(6).trim();
        else if (line.startsWith("data:")) dataLines.push(line.slice(5).trimStart());
      }
    }
    dispatchEvent();
    if (!finished) {
      callbacks.onDone?.({});
    }
  } finally {
    reader.releaseLock();
  }
}

// --- Network Debug (Postman-like HTTP Client) ---
import type {
  NetDebugCollection,
  NetDebugEnvironment,
  NetDebugHistoryItem,
  NetDebugRequestDraft,
  NetDebugResponse,
  NetDebugSavedRequest,
} from "@/components/tools/netdebug/types";

export interface NetDebugWorkspaceResponse {
  ok: boolean;
  collections: NetDebugCollection[];
  requests: NetDebugSavedRequest[];
  environments: NetDebugEnvironment[];
}

export async function fetchNetDebugWorkspace(): Promise<NetDebugWorkspaceResponse> {
  const { data } = await axios.get<NetDebugWorkspaceResponse>("/api/tools/net-debug/workspace");
  return data;
}

export async function sendNetDebugRequest(
  payload: NetDebugRequestDraft & {
    requestId: string;
    environmentId?: string;
    saveHistory?: boolean;
  },
  attachedFiles?: Record<string, File>,
): Promise<NetDebugResponse> {
  const hasFiles =
    attachedFiles &&
    ((payload.body.mode === "binary" && Boolean(attachedFiles["__binary__"])) ||
      (payload.body.mode === "formdata" &&
        payload.body.formdata.some((f) => f.enabled && f.type === "file" && Boolean(attachedFiles[f.id]))));

  if (hasFiles && attachedFiles) {
    const form = new FormData();
    const clonedPayload = JSON.parse(JSON.stringify(payload));
    if (payload.body.mode === "binary" && attachedFiles["__binary__"]) {
      const binFile = attachedFiles["__binary__"];
      clonedPayload.body.binaryFileName = binFile.name;
      clonedPayload.body.binaryContentType = binFile.type || "application/octet-stream";
      form.append("file_binary", binFile, binFile.name);
    } else if (payload.body.mode === "formdata") {
      clonedPayload.body.formdata = payload.body.formdata.map((f, index) => {
        if (f.enabled && f.type === "file" && attachedFiles[f.id]) {
          const fileObj = attachedFiles[f.id];
          const fieldAlias = `file_${index}`;
          form.append(fieldAlias, fileObj, fileObj.name);
          return {
            ...f,
            fileField: fieldAlias,
            fileName: fileObj.name,
            contentType: fileObj.type || "application/octet-stream",
          };
        }
        return f;
      });
    }
    form.append("payload", JSON.stringify(clonedPayload));
    const { data } = await axios.post<NetDebugResponse>("/api/tools/net-debug/send", form);
    return data;
  }

  const { data } = await axios.post<NetDebugResponse>("/api/tools/net-debug/send", payload);
  return data;
}

export async function cancelNetDebugRequest(requestId: string): Promise<{ ok: boolean; cancelled: boolean }> {
  const { data } = await axios.post<{ ok: boolean; cancelled: boolean }>("/api/tools/net-debug/cancel", {
    requestId,
  });
  return data;
}

export async function saveNetDebugCollection(
  payload: Partial<NetDebugCollection> & { name: string },
): Promise<{ ok: boolean; collection: NetDebugCollection }> {
  const { data } = await axios.post<{ ok: boolean; collection: NetDebugCollection }>(
    "/api/tools/net-debug/collections",
    payload,
  );
  return data;
}

export async function deleteNetDebugCollection(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>("/api/tools/net-debug/collections", {
    params: { id },
  });
  return data;
}

export async function saveNetDebugRequest(
  payload: NetDebugRequestDraft,
): Promise<{ ok: boolean; request: NetDebugSavedRequest }> {
  const { data } = await axios.post<{ ok: boolean; request: NetDebugSavedRequest }>(
    "/api/tools/net-debug/requests",
    payload,
  );
  return data;
}

export async function deleteNetDebugRequest(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>("/api/tools/net-debug/requests", {
    params: { id },
  });
  return data;
}

export async function saveNetDebugEnvironment(
  payload: Partial<NetDebugEnvironment> & { name: string; variables: NetDebugEnvironment["variables"] },
): Promise<{ ok: boolean; environment: NetDebugEnvironment }> {
  const { data } = await axios.post<{ ok: boolean; environment: NetDebugEnvironment }>(
    "/api/tools/net-debug/environments",
    payload,
  );
  return data;
}

export async function deleteNetDebugEnvironment(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>("/api/tools/net-debug/environments", {
    params: { id },
  });
  return data;
}

export async function importNetDebugWorkspace(payload: {
  collections?: unknown[];
  requests?: unknown[];
  environments?: unknown[];
}): Promise<
  NetDebugWorkspaceResponse & { imported?: { collections: number; requests: number; environments: number } }
> {
  const { data } = await axios.post("/api/tools/net-debug/import", payload);
  return data;
}

export async function fetchNetDebugHistory(limit = 100): Promise<{ ok: boolean; items: NetDebugHistoryItem[] }> {
  const { data } = await axios.get<{ ok: boolean; items: NetDebugHistoryItem[] }>("/api/tools/net-debug/history", {
    params: { limit },
  });
  return data;
}

export async function deleteNetDebugHistoryItem(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>("/api/tools/net-debug/history", {
    params: { id },
  });
  return data;
}

export async function clearNetDebugHistory(): Promise<{ ok: boolean; cleared: boolean }> {
  const { data } = await axios.delete<{ ok: boolean; cleared: boolean }>("/api/tools/net-debug/history");
  return data;
}

export type BackupModuleId =
  | "docs"
  | "ssh"
  | "authenticator"
  | "ai"
  | "timeManager"
  | "habits"
  | "netDebug"
  | "plugins"
  | "transfer";

export interface BackupModuleDetails {
  docs?: { files: number; bytes: number };
  plugins?: { files: number; bytes: number };
  ssh?: {
    hosts: number;
    credentials: number;
    proxies: number;
    tcpSerialTargets: number;
    commandSnippets: number;
  };
  authenticator?: { entries: number };
  ai?: { profiles: number; secrets: number };
  timeManager?: { boards: number; tasks: number };
  habits?: { habits: number; logs: number };
  netDebug?: { collections: number; requests: number; environments: number };
  transfer?: { configured: boolean };
}

export interface BackupSnapshotItem {
  filename: string;
  size: number;
  updatedAt: string;
}

export interface BackupSummaryResponse {
  ok: boolean;
  modules: BackupModuleDetails;
  backupsDir: string;
  snapshots: BackupSnapshotItem[];
}

export interface BackupInspectResponse {
  ok: boolean;
  formatVersion: number;
  createdAt: string;
  appVersion: string;
  platform: string;
  modules: BackupModuleId[];
  details: BackupModuleDetails;
  totalFiles: number;
  totalFileBytes: number;
  archiveBytes: number;
}

export interface BackupRestoreResponse {
  ok: boolean;
  mode: "replace" | "merge";
  restoredModules: BackupModuleId[];
  report: Record<string, unknown>;
}

function extractAxiosErrorMessage(error: unknown, fallback: string): string {
  if (axios.isAxiosError(error)) {
    const data = error.response?.data;
    if (data && typeof data === "object" && "message" in data && typeof (data as { message?: unknown }).message === "string") {
      return (data as { message: string }).message;
    }
    if (typeof data === "string" && data.trim()) {
      try {
        const parsed = JSON.parse(data) as { message?: string };
        if (parsed.message) return parsed.message;
      } catch {
        // ignore
      }
    }
  }
  return error instanceof Error ? error.message : fallback;
}

export async function fetchBackupSummary(): Promise<BackupSummaryResponse> {
  const { data } = await axios.get<BackupSummaryResponse>("/api/backup/summary");
  return data;
}

export async function exportEncryptedBackup(
  passphrase: string,
  modules: BackupModuleId[],
): Promise<{ blob: Blob; filename: string }> {
  try {
    const response = await axios.post<Blob>(
      "/api/backup/export",
      { passphrase, modules },
      { responseType: "blob" },
    );
    const disposition = String(response.headers["content-disposition"] || "");
    const match = disposition.match(/filename="([^"]+)"/i);
    const filename = match?.[1] || "space-station-backup.ssbak";
    return { blob: response.data, filename };
  } catch (error) {
    if (axios.isAxiosError(error) && error.response?.data instanceof Blob) {
      try {
        const text = await error.response.data.text();
        const parsed = JSON.parse(text) as { message?: string };
        if (parsed.message) throw new Error(parsed.message);
      } catch (inner) {
        if (inner instanceof Error && inner.message) throw inner;
      }
    }
    throw new Error(extractAxiosErrorMessage(error, "导出加密备份失败"));
  }
}

export async function saveLocalBackupSnapshot(
  passphrase: string,
  modules: BackupModuleId[],
  label?: string,
): Promise<{ ok: boolean; snapshot: BackupSnapshotItem; snapshots: BackupSnapshotItem[] }> {
  try {
    const { data } = await axios.post("/api/backup/snapshots", { passphrase, modules, label });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "保存本机备份快照失败"));
  }
}

export async function deleteLocalBackupSnapshot(
  filename: string,
): Promise<{ ok: boolean; snapshots: BackupSnapshotItem[] }> {
  try {
    const { data } = await axios.delete(`/api/backup/snapshots/${encodeURIComponent(filename)}`);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除快照失败"));
  }
}

export async function inspectEncryptedBackup(params: {
  file?: File | null;
  snapshotFilename?: string;
  passphrase: string;
}): Promise<BackupInspectResponse> {
  try {
    if (params.file) {
      const form = new FormData();
      form.append("file", params.file);
      form.append("passphrase", params.passphrase);
      const { data } = await axios.post<BackupInspectResponse>("/api/backup/inspect", form);
      return data;
    }
    const { data } = await axios.post<BackupInspectResponse>("/api/backup/inspect", {
      snapshotFilename: params.snapshotFilename,
      passphrase: params.passphrase,
    });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "解密或校验备份文件失败"));
  }
}

export async function restoreEncryptedBackup(params: {
  file?: File | null;
  snapshotFilename?: string;
  passphrase: string;
  modules: BackupModuleId[];
  mode: "replace" | "merge";
}): Promise<BackupRestoreResponse> {
  try {
    if (params.file) {
      const form = new FormData();
      form.append("file", params.file);
      form.append("passphrase", params.passphrase);
      form.append("modules", JSON.stringify(params.modules));
      form.append("mode", params.mode);
      const { data } = await axios.post<BackupRestoreResponse>("/api/backup/restore", form);
      return data;
    }
    const { data } = await axios.post<BackupRestoreResponse>("/api/backup/restore", {
      snapshotFilename: params.snapshotFilename,
      passphrase: params.passphrase,
      modules: params.modules,
      mode: params.mode,
    });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "恢复备份数据失败"));
  }
}

export type ClipboardItemKind = "text" | "image" | "file";

export interface ClipboardItem {
  id: string;
  kind: ClipboardItemKind;
  content: string;
  filename: string;
  mimeType: string;
  sizeBytes: number;
  deviceLabel: string;
  pinned: boolean;
  burnAfterRead: boolean;
  masked: boolean;
  createdAtMs: number;
  expiresAtMs: number;
}

export interface ClipboardListResponse {
  ok: boolean;
  items: ClipboardItem[];
  totalBytes: number;
  serverTimeMs: number;
  onlineCount: number;
}

export async function fetchClipboardItems(params?: {
  kind?: string;
  q?: string;
}): Promise<ClipboardListResponse> {
  const { data } = await axios.get<ClipboardListResponse>("/api/tools/clipboard/items", { params });
  return data;
}

export async function createClipboardTextItem(payload: {
  content: string;
  deviceLabel?: string;
  ttlSeconds?: number;
  burnAfterRead?: boolean;
  pinned?: boolean;
}): Promise<{ ok: boolean; item: ClipboardItem }> {
  try {
    const { data } = await axios.post<{ ok: boolean; item: ClipboardItem }>("/api/tools/clipboard/items", payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "发送文本失败"));
  }
}

export async function uploadClipboardFiles(params: {
  files: File[];
  deviceLabel?: string;
  ttlSeconds?: number;
  burnAfterRead?: boolean;
  pinned?: boolean;
  onProgress?: (percent: number) => void;
}): Promise<{ ok: boolean; items: ClipboardItem[] }> {
  try {
    const form = new FormData();
    for (const file of params.files) {
      form.append("file", file, file.name || "clipboard-file.bin");
    }
    if (params.deviceLabel) form.append("deviceLabel", params.deviceLabel);
    if (params.ttlSeconds !== undefined) form.append("ttlSeconds", String(params.ttlSeconds));
    if (params.burnAfterRead) form.append("burnAfterRead", "1");
    if (params.pinned) form.append("pinned", "1");
    if (params.files.length === 1 && params.files[0].type) {
      form.append("mimeType", params.files[0].type);
    }
    const { data } = await axios.post<{ ok: boolean; items: ClipboardItem[] }>("/api/tools/clipboard/items", form, {
      onUploadProgress(event) {
        if (params.onProgress && event.total && event.total > 0) {
          params.onProgress(Math.min(100, Math.round((event.loaded * 100) / event.total)));
        }
      },
    });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "上传文件失败"));
  }
}

export async function updateClipboardItem(
  id: string,
  patch: { pinned?: boolean },
): Promise<{ ok: boolean; item: ClipboardItem }> {
  try {
    const { data } = await axios.patch<{ ok: boolean; item: ClipboardItem }>(
      `/api/tools/clipboard/items/${encodeURIComponent(id)}`,
      patch,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "更新条目失败"));
  }
}

export async function consumeClipboardTextItem(
  id: string,
): Promise<{ ok: boolean; item: ClipboardItem; burned: boolean }> {
  try {
    const { data } = await axios.post<{ ok: boolean; item: ClipboardItem; burned: boolean }>(
      `/api/tools/clipboard/items/${encodeURIComponent(id)}/consume`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "提取阅后即焚内容失败"));
  }
}

export async function deleteClipboardItem(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  try {
    const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>(
      `/api/tools/clipboard/items/${encodeURIComponent(id)}`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除条目失败"));
  }
}

export async function clearClipboardItems(keepPinned = true): Promise<{ ok: boolean; removed: number }> {
  try {
    const { data } = await axios.delete<{ ok: boolean; removed: number }>("/api/tools/clipboard/items", {
      params: { keepPinned: keepPinned ? "1" : "0" },
    });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "清空剪切板失败"));
  }
}

export function clipboardBlobUrl(id: string, options?: { download?: boolean; consume?: boolean }): string {
  const qs = new URLSearchParams();
  if (options?.download) qs.set("download", "1");
  if (options?.consume) qs.set("consume", "1");
  const suffix = qs.toString();
  return `/api/tools/clipboard/items/${encodeURIComponent(id)}/blob${suffix ? `?${suffix}` : ""}`;
}

export interface WebhookKeyValue {
  key: string;
  value: string;
}

export interface WebhookMockRule {
  id: string;
  name: string;
  enabled: boolean;
  method: string;
  pathPattern: string;
  statusCode: number;
  delayMs: number;
  contentType: string;
  headers: WebhookKeyValue[];
  body: string;
}

export interface WebhookEndpoint {
  id: string;
  name: string;
  slug: string;
  enabled: boolean;
  corsEnabled: boolean;
  defaultStatus: number;
  defaultContentType: string;
  defaultHeaders: WebhookKeyValue[];
  defaultBody: string;
  defaultDelayMs: number;
  rules: WebhookMockRule[];
  maxRequests: number;
  createdAtMs: number;
  updatedAtMs: number;
  requestCount: number;
}

export interface WebhookCapturedRequest {
  id: string;
  endpointId: string;
  method: string;
  path: string;
  subpath: string;
  queryString: string;
  queryParams: WebhookKeyValue[];
  headers: WebhookKeyValue[];
  contentType: string;
  body: string;
  bodyIsBase64: boolean;
  bodySize: number;
  clientIp: string;
  matchedRuleId: string;
  matchedRuleName: string;
  responseStatus: number;
  responseDelayMs: number;
  responseHeaders: WebhookKeyValue[];
  responseBody: string;
  createdAtMs: number;
}

export async function fetchWebhookEndpoints(): Promise<{ ok: boolean; endpoints: WebhookEndpoint[] }> {
  const { data } = await axios.get<{ ok: boolean; endpoints: WebhookEndpoint[] }>("/api/tools/webhook/endpoints");
  return data;
}

export async function createWebhookEndpoint(
  payload: Partial<WebhookEndpoint> = {},
): Promise<{ ok: boolean; endpoint: WebhookEndpoint }> {
  try {
    const { data } = await axios.post<{ ok: boolean; endpoint: WebhookEndpoint }>(
      "/api/tools/webhook/endpoints",
      payload,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "创建 Webhook 端点失败"));
  }
}

export async function updateWebhookEndpoint(
  id: string,
  payload: Partial<WebhookEndpoint>,
): Promise<{ ok: boolean; endpoint: WebhookEndpoint }> {
  try {
    const { data } = await axios.put<{ ok: boolean; endpoint: WebhookEndpoint }>(
      `/api/tools/webhook/endpoints/${encodeURIComponent(id)}`,
      payload,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "保存端点配置失败"));
  }
}

export async function deleteWebhookEndpoint(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  try {
    const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>(
      `/api/tools/webhook/endpoints/${encodeURIComponent(id)}`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除端点失败"));
  }
}

export async function fetchWebhookRequests(
  endpointId: string,
  params?: { method?: string; q?: string; limit?: number },
): Promise<{ ok: boolean; requests: WebhookCapturedRequest[] }> {
  const { data } = await axios.get<{ ok: boolean; requests: WebhookCapturedRequest[] }>(
    `/api/tools/webhook/endpoints/${encodeURIComponent(endpointId)}/requests`,
    { params },
  );
  return data;
}

export async function clearWebhookRequests(endpointId: string): Promise<{ ok: boolean; removed: number }> {
  try {
    const { data } = await axios.delete<{ ok: boolean; removed: number }>(
      `/api/tools/webhook/endpoints/${encodeURIComponent(endpointId)}/requests`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "清空抓包记录失败"));
  }
}

export async function deleteWebhookRequest(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  try {
    const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>(
      `/api/tools/webhook/requests/${encodeURIComponent(id)}`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除抓包记录失败"));
  }
}

export type WatchdogProbeType = "http" | "tcp" | "tls";
export type WatchdogStatus = "unknown" | "up" | "degraded" | "down";
export type WatchdogAlertChannel = "generic" | "feishu" | "dingtalk" | "slack" | "bark";

export interface WatchdogHeartbeat {
  status: "up" | "degraded" | "down";
  latencyMs: number;
  statusCode: number;
  message: string;
  checkedAtMs: number;
}

export interface WatchdogCheckEntry extends WatchdogHeartbeat {
  id: number;
  certDaysRemaining: number | null;
}

export interface WatchdogMonitor {
  id: string;
  name: string;
  type: WatchdogProbeType;
  target: string;
  enabled: boolean;
  intervalSeconds: number;
  timeoutSeconds: number;
  expectedStatus: number;
  keyword: string;
  verifyTls: boolean;
  tlsWarnDays: number;
  alertEnabled: boolean;
  alertFailThreshold: number;
  alertWebhookUrl: string;
  alertChannel: WatchdogAlertChannel;
  currentStatus: WatchdogStatus;
  consecutiveFailures: number;
  alertActive: boolean;
  lastCheckMs: number;
  lastLatencyMs: number;
  lastMessage: string;
  lastCertDays: number | null;
  createdAtMs: number;
  updatedAtMs: number;
  uptime24h: number | null;
  uptime7d: number | null;
  avgLatency24h: number | null;
  heartbeats: WatchdogHeartbeat[];
}

export async function fetchWatchdogMonitors(): Promise<{ ok: boolean; monitors: WatchdogMonitor[] }> {
  const { data } = await axios.get<{ ok: boolean; monitors: WatchdogMonitor[] }>("/api/tools/watchdog/monitors");
  return data;
}

export async function fetchWatchdogMonitorDetail(
  id: string,
  limit = 80,
): Promise<{ ok: boolean; monitor: WatchdogMonitor; checks: WatchdogCheckEntry[] }> {
  const { data } = await axios.get<{ ok: boolean; monitor: WatchdogMonitor; checks: WatchdogCheckEntry[] }>(
    `/api/tools/watchdog/monitors/${encodeURIComponent(id)}`,
    { params: { limit } },
  );
  return data;
}

export async function createWatchdogMonitor(
  payload: Partial<WatchdogMonitor>,
): Promise<{ ok: boolean; monitor: WatchdogMonitor }> {
  try {
    const { data } = await axios.post<{ ok: boolean; monitor: WatchdogMonitor }>(
      "/api/tools/watchdog/monitors",
      payload,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "创建监控项失败"));
  }
}

export async function updateWatchdogMonitor(
  id: string,
  payload: Partial<WatchdogMonitor>,
): Promise<{ ok: boolean; monitor: WatchdogMonitor }> {
  try {
    const { data } = await axios.put<{ ok: boolean; monitor: WatchdogMonitor }>(
      `/api/tools/watchdog/monitors/${encodeURIComponent(id)}`,
      payload,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "保存监控项失败"));
  }
}

export async function deleteWatchdogMonitor(id: string): Promise<{ ok: boolean; deleted: boolean }> {
  try {
    const { data } = await axios.delete<{ ok: boolean; deleted: boolean }>(
      `/api/tools/watchdog/monitors/${encodeURIComponent(id)}`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除监控项失败"));
  }
}

export async function triggerWatchdogCheckNow(
  id: string,
): Promise<{ ok: boolean; monitor: WatchdogMonitor; check: WatchdogCheckEntry }> {
  try {
    const { data } = await axios.post<{ ok: boolean; monitor: WatchdogMonitor; check: WatchdogCheckEntry }>(
      `/api/tools/watchdog/monitors/${encodeURIComponent(id)}/check`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "立即探测失败"));
  }
}

export async function sendWatchdogTestAlert(
  alertChannel: WatchdogAlertChannel,
  alertWebhookUrl: string,
): Promise<{ ok: boolean; statusCode: number; responsePreview: string }> {
  try {
    const { data } = await axios.post<{ ok: boolean; statusCode: number; responsePreview: string }>(
      "/api/tools/watchdog/test-alert",
      { alertChannel, alertWebhookUrl },
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "发送测试告警失败"));
  }
}

// --- Generic IR Remote (v2 Many-to-Many) ---

export type IrAcMode = "auto" | "cool" | "dry" | "fan" | "heat";
export type IrAcFan = "auto" | "low" | "mid" | "high" | "1" | "2" | "3" | "4" | "5";

export interface IrAcState {
  power: boolean;
  mode: IrAcMode;
  temp: number;
  fan: IrAcFan;
  swingV: boolean;
  swingH: boolean;
  turbo: boolean;
  light: boolean;
  sleep: boolean;
  quiet: boolean;
  model: string;
}

export interface IrCustomButton {
  id: string;
  label: string;
  type: "key" | "raw";
  protocol: string;
  code?: string;
  bits?: number;
  freqKhz?: number;
  timings?: number[];
  span?: number;
  icon?: string;
  color?: string;
}

export interface IrRemoteTemplate {
  id: string;
  name: string;
  brand?: string;
  category?: "ac" | "tv" | "fan" | "stb" | "custom";
  kind: "ac" | "custom";
  protocol: string;
  model: string;
  buttons: IrCustomButton[];
  isBuiltin: boolean;
  sortOrder: number;
  createdAt: string;
  updatedAt: string;
}

export interface IrPresetTestButton {
  id: string;
  label: string;
  icon: string;
  type: "key";
  protocol: string;
  code: string;
  bits: number;
}

export interface IrPresetMatch {
  presetId: string;
  name: string;
  brand: string;
  category: "ac" | "tv" | "fan" | "stb" | "custom";
  kind: "ac" | "custom";
  protocol: string;
  model: string;
  buttonCount: number;
  testButtons: IrPresetTestButton[];
  score: number;
  exactHits: number;
  addressHits: number;
  totalSignals: number;
  matchedKeys: string[];
  detectedAcState?: IrAcState;
}

export interface IrDeviceBinding {
  id: string;
  deviceMac: string;
  templateId: string;
  customName: string;
  name: string;
  templateName: string;
  kind: "ac" | "custom";
  protocol: string;
  model: string;
  state: IrAcState;
  buttons: IrCustomButton[];
  sortOrder: number;
  createdAt: string;
  updatedAt: string;
}

export interface IrDeviceInfo {
  deviceId: string;
  mac?: string;
  name: string;
  firmware: string;
  ip: string;
  rssi: number;
  irTxPin?: number;
  irRxPin?: number;
  hasRx: boolean;
  learnMode: boolean;
  online: boolean;
  sortOrder?: number;
  connectedAt?: string;
  lastSeenAt: string;
}

export interface IrLogEntry {
  id: number;
  deviceId: string;
  direction: "tx" | "rx" | "sys";
  summary: string;
  payload: Record<string, unknown>;
  createdAt: string;
}

export interface IrCapturePayload {
  protocol: string;
  kind?: "ac" | "key" | "raw";
  code?: string;
  bits?: number;
  freqKhz?: number;
  timings?: number[];
  description?: string;
  decodedBy?: string;
  acState?: IrAcState;
  capturedAt?: string;
  deviceId?: string;
}

export interface IrFirmwareInfo {
  hasFirmware: boolean;
  version: string;
  size: number;
  sha256: string;
  sig?: string;
  uploadedAt: string;
  autoUpgrade: boolean;
}

export interface IrOtaStatusEvent {
  deviceId: string;
  state: "downloading" | "verifying" | "rebooting" | "error" | string;
  progress: number;
  version: string;
  message: string;
}

export interface IrSceneAction {
  bindingId?: string;
  deviceId?: string;
  label: string;
  type: "ac" | "key" | "raw";
  protocol: string;
  state?: Partial<IrAcState>;
  code?: string;
  bits?: number;
  freqKhz?: number;
  timings?: number[];
}

export interface IrScene {
  id: string;
  name: string;
  icon: string;
  actions: IrSceneAction[];
  createdAt: string;
  updatedAt: string;
}

export interface IrSchedule {
  id: string;
  name: string;
  enabled: boolean;
  kind: "once" | "daily" | "weekdays" | "weekends";
  timeHhmm: string;
  tzOffsetMin: number;
  targetType: "scene" | "ac" | "action";
  target: Record<string, unknown>;
  lastRunAt: string;
  nextRunAt: string;
  createdAt: string;
  updatedAt: string;
}

export async function fetchIrState(limit = 80): Promise<{
  ok: boolean;
  devices: IrDeviceInfo[];
  templates: IrRemoteTemplate[];
  bindings: IrDeviceBinding[];
  logs: IrLogEntry[];
  firmware?: IrFirmwareInfo;
  scenes?: IrScene[];
  schedules?: IrSchedule[];
}> {
  try {
    const { data } = await axios.get("/api/tools/ir/state", { params: { limit } });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "加载红外遥控状态失败"));
  }
}

export async function createIrTemplate(payload: {
  name: string;
  brand?: string;
  category?: string;
  kind: "ac" | "custom";
  protocol: string;
  model?: string;
  buttons?: Array<Omit<IrCustomButton, "id">>;
}): Promise<{ ok: boolean; template: IrRemoteTemplate }> {
  try {
    const { data } = await axios.post("/api/tools/ir/templates", payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "创建遥控器模板失败"));
  }
}

export async function updateIrTemplate(
  id: string,
  payload: Partial<Pick<IrRemoteTemplate, "name" | "protocol" | "model" | "buttons">>,
): Promise<{ ok: boolean; template: IrRemoteTemplate }> {
  try {
    const { data } = await axios.put(`/api/tools/ir/templates/${encodeURIComponent(id)}`, payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "更新遥控器模板失败"));
  }
}

export async function deleteIrTemplate(id: string): Promise<void> {
  try {
    await axios.delete(`/api/tools/ir/templates/${encodeURIComponent(id)}`);
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除遥控器模板失败"));
  }
}

export async function addIrTemplateButton(
  templateId: string,
  button: Omit<IrCustomButton, "id">,
): Promise<{ ok: boolean; template: IrRemoteTemplate }> {
  try {
    const { data } = await axios.post(`/api/tools/ir/templates/${encodeURIComponent(templateId)}/buttons`, button);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "添加按键失败"));
  }
}

export async function deleteIrTemplateButton(
  templateId: string,
  buttonId: string,
): Promise<{ ok: boolean; template: IrRemoteTemplate }> {
  try {
    const { data } = await axios.delete(
      `/api/tools/ir/templates/${encodeURIComponent(templateId)}/buttons/${encodeURIComponent(buttonId)}`,
    );
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除按键失败"));
  }
}

export async function bindIrTemplate(
  deviceMac: string,
  templateId: string,
  customName = "",
): Promise<{ ok: boolean; binding: IrDeviceBinding }> {
  try {
    const { data } = await axios.post("/api/tools/ir/bindings", { deviceMac, templateId, customName });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "绑定遥控器失败"));
  }
}

export async function deleteIrBinding(bindingId: string): Promise<void> {
  try {
    await axios.delete(`/api/tools/ir/bindings/${encodeURIComponent(bindingId)}`);
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "解绑遥控器失败"));
  }
}

export async function copyIrBindingState(
  sourceBindingId: string,
  targetBindingId: string,
  send = false,
): Promise<{ ok: boolean; binding: IrDeviceBinding }> {
  try {
    const { data } = await axios.post("/api/tools/ir/bindings/copy-state", {
      sourceBindingId,
      targetBindingId,
      send,
    });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "复制状态失败"));
  }
}

export async function sendIrCommand(payload: Record<string, unknown>): Promise<{
  ok: boolean;
  deviceId?: string;
  requestId?: string;
  message?: string;
  binding?: IrDeviceBinding;
}> {
  try {
    const { data } = await axios.post("/api/tools/ir/send", payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "发送红外指令失败"));
  }
}

export async function matchIrPresets(signals: IrCapturePayload[]): Promise<{
  ok: boolean;
  matches: IrPresetMatch[];
}> {
  try {
    const { data } = await axios.post("/api/tools/ir/match", { signals });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "匹配红外码库失败"));
  }
}

export async function identifyIrByModelOrImage(payload: {
  query?: string;
  imageDataUrl?: string;
  profileId?: string;
  useAi?: boolean;
}): Promise<{
  ok: boolean;
  mode: "local" | "ai";
  brand?: string;
  model?: string;
  reason?: string;
  matches: IrPresetMatch[];
}> {
  try {
    const { data } = await axios.post("/api/tools/ir/identify", payload, { timeout: 60000 });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "识别型号失败"));
  }
}

export async function quickBuildIrRemote(payload: {
  presetId: string;
  deviceId?: string;
  customName?: string;
  initialAcState?: IrAcState;
}): Promise<{
  ok: boolean;
  template: IrRemoteTemplate;
  binding?: IrDeviceBinding | null;
}> {
  try {
    const { data } = await axios.post("/api/tools/ir/quick-build", payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "一键生成遥控器失败"));
  }
}

export async function sendIrCliCommand(deviceId: string, command: string): Promise<{
  ok: boolean;
  deviceId?: string;
  requestId?: string;
  message?: string;
}> {
  try {
    const { data } = await axios.post("/api/tools/ir/cli", { deviceId, command });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "发送远程命令失败"));
  }
}

export async function uploadIrFirmwarePackage(file: File): Promise<{
  ok: boolean;
  firmware: IrFirmwareInfo;
  autoTriggered?: string[];
}> {
  try {
    const buf = await file.arrayBuffer();
    const { data } = await axios.post("/api/tools/ir/firmware/upload", buf, {
      headers: { "Content-Type": "application/octet-stream" },
    });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "上传签名固件包失败"));
  }
}

export async function setIrFirmwareAutoUpgrade(autoUpgrade: boolean): Promise<{
  ok: boolean;
  firmware: IrFirmwareInfo;
}> {
  try {
    const { data } = await axios.put("/api/tools/ir/firmware/settings", { autoUpgrade });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "更新自动升级设置失败"));
  }
}

export async function triggerIrOta(deviceId: string, onlyIfNewer = false): Promise<{
  ok: boolean;
  version?: string;
  triggered?: string[];
  message?: string;
}> {
  try {
    const { data } = await axios.post("/api/tools/ir/firmware/ota", { deviceId, onlyIfNewer });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "触发 OTA 升级失败"));
  }
}

export async function createIrScene(payload: {
  name: string;
  icon?: string;
  actions: IrSceneAction[];
}): Promise<{ ok: boolean; scene: IrScene }> {
  try {
    const { data } = await axios.post("/api/tools/ir/scenes", payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "创建场景失败"));
  }
}

export async function updateIrScene(
  id: string,
  payload: { name: string; icon?: string; actions: IrSceneAction[] },
): Promise<{ ok: boolean; scene: IrScene }> {
  try {
    const { data } = await axios.put(`/api/tools/ir/scenes/${encodeURIComponent(id)}`, payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "更新场景失败"));
  }
}

export async function deleteIrScene(id: string): Promise<void> {
  try {
    await axios.delete(`/api/tools/ir/scenes/${encodeURIComponent(id)}`);
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除场景失败"));
  }
}

export async function runIrScene(id: string): Promise<{ ok: boolean; name?: string; actionCount?: number }> {
  try {
    const { data } = await axios.post(`/api/tools/ir/scenes/${encodeURIComponent(id)}/run`);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "执行场景失败"));
  }
}

export async function createIrSchedule(payload: {
  name: string;
  kind: "once" | "daily" | "weekdays" | "weekends";
  delayMinutes?: number;
  timeHhmm?: string;
  tzOffsetMin?: number;
  targetType: "scene" | "ac" | "action";
  target: Record<string, unknown>;
  enabled?: boolean;
}): Promise<{ ok: boolean; schedule: IrSchedule }> {
  try {
    const { data } = await axios.post("/api/tools/ir/schedules", payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "创建定时任务失败"));
  }
}

export async function updateIrSchedule(
  id: string,
  payload: { enabled: boolean },
): Promise<{ ok: boolean; schedule: IrSchedule }> {
  try {
    const { data } = await axios.put(`/api/tools/ir/schedules/${encodeURIComponent(id)}`, payload);
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "更新定时任务失败"));
  }
}

export async function deleteIrSchedule(id: string): Promise<void> {
  try {
    await axios.delete(`/api/tools/ir/schedules/${encodeURIComponent(id)}`);
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除定时任务失败"));
  }
}

export async function setIrLearnMode(
  deviceId: string,
  enabled: boolean,
): Promise<{ ok: boolean; deviceId?: string; learnMode?: boolean }> {
  try {
    const { data } = await axios.post("/api/tools/ir/learn", { deviceId, enabled });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "切换红外学习模式失败"));
  }
}

export async function renameIrDevice(
  deviceId: string,
  alias: string,
): Promise<{ ok: boolean; mac: string; alias: string; devices?: IrDeviceInfo[] }> {
  try {
    const { data } = await axios.put(`/api/tools/ir/devices/${encodeURIComponent(deviceId)}`, { alias });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "修改设备别名失败"));
  }
}

export async function deleteIrDevice(deviceId: string): Promise<void> {
  try {
    await axios.delete(`/api/tools/ir/devices/${encodeURIComponent(deviceId)}`);
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "删除设备失败"));
  }
}

export async function reorderIrDevices(
  order: string[],
): Promise<{ ok: boolean; devices?: IrDeviceInfo[] }> {
  try {
    const { data } = await axios.put("/api/tools/ir/devices/order", { order });
    return data;
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "保存设备排序失败"));
  }
}

export async function clearIrLogs(): Promise<void> {
  try {
    await axios.delete("/api/tools/ir/logs");
  } catch (error) {
    throw new Error(extractAxiosErrorMessage(error, "清空日志失败"));
  }
}
