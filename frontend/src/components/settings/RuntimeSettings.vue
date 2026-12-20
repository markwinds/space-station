<template>
  <div class="runtime-shell">
    <!-- Left Column: Configuration Form -->
    <div class="runtime-form-col">
      <n-alert v-if="loadError" type="error" :show-icon="true" closable @close="loadError = ''">
        {{ loadError }}
      </n-alert>

      <n-alert v-if="saveNotice" :type="saveNotice.type" :show-icon="true" closable @close="saveNotice = null">
        {{ saveNotice.message }}
      </n-alert>

      <template v-if="form">
        <!-- Section 1: Network & Listeners -->
        <section class="rt-card">
          <header class="rt-card-head">
            <div class="rt-card-title-group">
              <n-icon size="17" class="rt-card-icon"><GlobeOutline /></n-icon>
              <h3>网络与监听</h3>
            </div>
            <span class="rt-pill rt-pill-muted">变更需重启</span>
          </header>

          <div class="rt-grid-2">
            <div class="rt-field">
              <label class="rt-label">HTTPS 监听端口</label>
              <n-input-number v-model:value="form.port" :min="1" :max="65535" :show-button="false" class="rt-full-width" />
              <span class="rt-hint">主服务安全监听端口，默认 443</span>
            </div>

            <div class="rt-field">
              <div class="rt-label-row">
                <label class="rt-label">HTTP 服务</label>
                <n-switch v-model:value="form.httpEnabled" size="small">
                  <template #checked>开启</template>
                  <template #unchecked>关闭</template>
                </n-switch>
              </div>
              <n-input-number
                v-model:value="form.httpPort"
                :min="1"
                :max="65535"
                :disabled="!form.httpEnabled"
                :show-button="false"
                class="rt-full-width"
              />
              <span class="rt-hint">
                {{ form.httpEnabled ? "开启后将额外监听 HTTP 端口（默认 80）" : "已关闭，仅通过 HTTPS 提供服务" }}
              </span>
            </div>
          </div>

          <div v-if="hasPortConflict" class="rt-inline-error">
            <n-icon size="15"><AlertCircleOutline /></n-icon>
            <span>HTTP 端口不能与 HTTPS 端口相同，请调整其中一项。</span>
          </div>
        </section>

        <!-- Section 2: TLS & Mutual TLS -->
        <section class="rt-card">
          <header class="rt-card-head">
            <div class="rt-card-title-group">
              <n-icon size="17" class="rt-card-icon"><ShieldCheckmarkOutline /></n-icon>
              <h3>TLS 与双向认证</h3>
            </div>
            <div class="rt-head-actions">
              <n-button size="tiny" secondary :loading="validatingTls" @click="runTlsValidation">
                <template #icon><n-icon><CheckmarkCircleOutline /></n-icon></template>
                校验路径
              </n-button>
              <n-button size="tiny" tertiary @click="goToCertificateTool">
                <template #icon><n-icon><KeyOutline /></n-icon></template>
                证书助手
              </n-button>
            </div>
          </header>

          <div class="rt-stack">
            <div class="rt-field">
              <label class="rt-label">HTTPS 证书路径</label>
              <div class="rt-path-input">
                <n-input
                  v-model:value="form.certificatePath"
                  placeholder="例如 data/tls/server.crt 或绝对路径"
                  @update:value="tlsCheckResult = null"
                />
                <n-button
                  v-if="localAccess"
                  size="medium"
                  secondary
                  @click="openPicker('certificatePath', 'file', '选择 HTTPS 证书文件')"
                >
                  <template #icon><n-icon><FolderOpenOutline /></n-icon></template>
                  浏览
                </n-button>
              </div>
            </div>

            <div class="rt-field">
              <label class="rt-label">HTTPS 私钥路径</label>
              <div class="rt-path-input">
                <n-input
                  v-model:value="form.privateKeyPath"
                  placeholder="例如 data/tls/server.key 或绝对路径"
                  @update:value="tlsCheckResult = null"
                />
                <n-button
                  v-if="localAccess"
                  size="medium"
                  secondary
                  @click="openPicker('privateKeyPath', 'file', '选择 HTTPS 私钥文件')"
                >
                  <template #icon><n-icon><FolderOpenOutline /></n-icon></template>
                  浏览
                </n-button>
              </div>
            </div>

            <div class="rt-field">
              <div class="rt-label-row">
                <label class="rt-label">信任根证书路径（客户端 mTLS）</label>
                <span class="rt-pill" :class="form.trustedRootCertificatePath.trim() ? 'rt-pill-info' : 'rt-pill-muted'">
                  {{ form.trustedRootCertificatePath.trim() ? "已配置双向认证" : "未启用" }}
                </span>
              </div>
              <div class="rt-path-input">
                <n-input
                  v-model:value="form.trustedRootCertificatePath"
                  clearable
                  placeholder="留空则不启用客户端证书双向认证"
                  @update:value="tlsCheckResult = null"
                />
                <n-button
                  v-if="localAccess"
                  size="medium"
                  secondary
                  @click="openPicker('trustedRootCertificatePath', 'file', '选择信任根证书文件')"
                >
                  <template #icon><n-icon><FolderOpenOutline /></n-icon></template>
                  浏览
                </n-button>
              </div>
            </div>
          </div>

          <div
            v-if="tlsCheckResult"
            class="rt-tls-check"
            :class="tlsCheckResult.valid ? 'is-valid' : 'is-invalid'"
          >
            <n-icon size="16">
              <CheckmarkCircleOutline v-if="tlsCheckResult.valid" />
              <AlertCircleOutline v-else />
            </n-icon>
            <div class="rt-tls-check-body">
              <strong>{{ tlsCheckResult.message }}</strong>
              <span v-if="tlsCheckResult.valid && tlsCheckResult.certificate?.loaded">
                CN: {{ tlsCheckResult.certificate.subjectCn || "-" }} ·
                {{ formatCertStatusLabel(tlsCheckResult.certificate) }}
                <template v-if="tlsCheckResult.certificate.validToIso">
                  · 到期 {{ formatTimestamp(tlsCheckResult.certificate.validToIso) }}
                </template>
              </span>
            </div>
          </div>

          <p class="rt-footnote">
            同路径覆盖证书或私钥文件后，后端将在约 {{ config?.runtime?.tlsHotReloadSeconds ?? 60 }} 秒内自动热重载；更换路径或启停双向认证需重启生效。
          </p>
        </section>

        <!-- Section 3: Data & Logging -->
        <section class="rt-card">
          <header class="rt-card-head">
            <div class="rt-card-title-group">
              <n-icon size="17" class="rt-card-icon"><ServerOutline /></n-icon>
              <h3>数据与日志</h3>
            </div>
          </header>

          <div class="rt-grid-data">
            <div class="rt-field">
              <label class="rt-label">数据目录</label>
              <div class="rt-path-input">
                <n-input v-model:value="form.dataPath" placeholder="例如 data 或绝对路径" />
                <n-button
                  v-if="localAccess"
                  size="medium"
                  secondary
                  @click="openPicker('dataPath', 'directory', '选择数据目录')"
                >
                  <template #icon><n-icon><FolderOpenOutline /></n-icon></template>
                  浏览
                </n-button>
              </div>
              <span class="rt-hint">存放数据库、笔记文档、插件与日志文件（变更需重启）</span>
            </div>

            <div class="rt-field">
              <div class="rt-label-row">
                <label class="rt-label">日志级别</label>
                <span class="rt-pill rt-pill-success">实时生效</span>
              </div>
              <n-select v-model:value="form.logLevel" :options="logLevelOptions" />
              <span class="rt-hint">保存后立即生效，无需重启服务</span>
            </div>
          </div>
        </section>

        <!-- Bottom Action Bar -->
        <div class="rt-action-bar" :class="{ 'is-dirty': isDirty }">
          <div class="rt-dirty-indicator">
            <span class="rt-dot" :class="isDirty ? 'is-amber' : 'is-green'" />
            <span>{{ isDirty ? `有 ${dirtyFieldLabels.length} 项未保存修改` : "当前与磁盘配置一致" }}</span>
          </div>
          <div class="rt-action-btns">
            <n-button tertiary size="medium" :loading="loading" @click="handleReload">
              <template #icon><n-icon><RefreshOutline /></n-icon></template>
              重新读取
            </n-button>
            <n-button v-if="isDirty" secondary size="medium" @click="resetChanges">
              撤销修改
            </n-button>
            <n-button
              type="primary"
              size="medium"
              :loading="saving"
              :disabled="!isDirty || hasPortConflict"
              @click="save"
            >
              <template #icon><n-icon><SaveOutline /></n-icon></template>
              保存配置
            </n-button>
          </div>
        </div>
      </template>

      <div v-else-if="loading" class="rt-loading-box">
        <n-spin size="medium" />
        <span>正在读取运行配置…</span>
      </div>

      <ai-profiles-section />
      <backup-restore-section />
    </div>

    <!-- Right Column: Runtime Telemetry & Diagnostics -->
    <aside v-if="config" class="runtime-status-col">
      <!-- Card A: Live Runtime Status -->
      <section class="rt-card rt-status-card">
        <header class="rt-card-head">
          <div class="rt-card-title-group">
            <span class="rt-live-dot" />
            <h3>当前运行状态</h3>
          </div>
          <n-button size="tiny" quaternary :loading="loading" title="刷新状态" @click="refreshStatus">
            <template #icon><n-icon><RefreshOutline /></n-icon></template>
          </n-button>
        </header>

        <div v-if="config.runtime?.pendingRestart" class="rt-pending-banner">
          <n-icon size="15"><TimeOutline /></n-icon>
          <div>
            <strong>有配置变更等待重启后生效</strong>
            <div class="rt-pending-tags">
              <span v-for="field in config.runtime.pendingRestartFields" :key="field" class="rt-mini-tag">
                {{ formatFieldName(field) }}
              </span>
            </div>
          </div>
        </div>

        <div v-if="config.runtime" class="rt-metrics-grid">
          <div class="rt-metric">
            <span class="rt-metric-label">运行时长</span>
            <strong class="rt-metric-value">{{ formatUptime(liveUptimeSeconds) }}</strong>
            <small class="rt-metric-sub">启动于 {{ formatTimestamp(config.runtime.startedAt) }}</small>
          </div>

          <div class="rt-metric">
            <span class="rt-metric-label">HTTPS 监听</span>
            <strong class="rt-metric-value">:{{ config.runtime.activePort }}</strong>
            <small class="rt-metric-sub">{{ config.runtime.activeMutualTls ? "已启用 mTLS" : "单向 TLS" }}</small>
          </div>

          <div class="rt-metric">
            <span class="rt-metric-label">HTTP 监听</span>
            <strong class="rt-metric-value">
              {{ config.runtime.activeHttpEnabled ? `:${config.runtime.activeHttpPort}` : "未开启" }}
            </strong>
            <small class="rt-metric-sub">{{ config.runtime.activeHttpEnabled ? "辅助明文端口" : "仅安全访问" }}</small>
          </div>

          <div class="rt-metric">
            <span class="rt-metric-label">数据盘可用</span>
            <strong class="rt-metric-value">
              {{ config.runtime.disk ? formatBytes(config.runtime.disk.availableBytes) : "-" }}
            </strong>
            <small v-if="config.runtime.disk" class="rt-metric-sub">
              共 {{ formatBytes(config.runtime.disk.totalBytes) }}
            </small>
            <div v-if="diskUsedPercent !== null" class="rt-disk-bar">
              <div class="rt-disk-fill" :class="{ 'is-warn': diskUsedPercent >= 85 }" :style="{ width: `${diskUsedPercent}%` }" />
            </div>
          </div>
        </div>
      </section>

      <!-- Card B: Active TLS Certificate -->
      <section v-if="activeCert" class="rt-card">
        <header class="rt-card-head">
          <div class="rt-card-title-group">
            <n-icon size="16" class="rt-card-icon"><LockClosedOutline /></n-icon>
            <h3>当前生效证书</h3>
          </div>
          <span v-if="activeCert.loaded" class="rt-pill" :class="certStatusClass(activeCert.status)">
            {{ formatCertStatusLabel(activeCert) }}
          </span>
        </header>

        <div v-if="activeCert.loaded" class="rt-cert-summary">
          <div class="rt-kv-row">
            <span>主体 CN</span>
            <code>{{ activeCert.subjectCn || "-" }}</code>
          </div>
          <div class="rt-kv-row">
            <span>颁发者</span>
            <code>
              {{ activeCert.issuerCn || "-" }}
              <em v-if="activeCert.selfSigned" class="rt-inline-badge">自签名</em>
            </code>
          </div>
          <div class="rt-kv-row">
            <span>密钥规格</span>
            <code>
              {{ activeCert.publicKeyAlgorithm || "-" }}
              <template v-if="activeCert.publicKeyBits"> {{ activeCert.publicKeyBits }} bit</template>
            </code>
          </div>
          <div class="rt-kv-row">
            <span>有效期至</span>
            <code>{{ activeCert.validToIso ? formatTimestamp(activeCert.validToIso) : activeCert.validTo }}</code>
          </div>
          <div v-if="activeCertSans.length" class="rt-kv-row rt-kv-col">
            <span>SAN 域名 / IP</span>
            <div class="rt-san-chips">
              <span v-for="san in activeCertSans" :key="san" class="rt-san-chip">{{ san }}</span>
            </div>
          </div>
          <div v-if="activeCert.sha256Fingerprint" class="rt-kv-row rt-kv-col">
            <div class="rt-kv-label-with-btn">
              <span>SHA-256 指纹</span>
              <button type="button" class="rt-link-btn" @click="copyText(activeCert.sha256Fingerprint, 'SHA-256 指纹')">
                <n-icon size="13"><CopyOutline /></n-icon>
                复制
              </button>
            </div>
            <code class="rt-fingerprint">{{ activeCert.sha256Fingerprint }}</code>
          </div>
        </div>
        <div v-else class="rt-inline-error">
          <n-icon size="15"><AlertCircleOutline /></n-icon>
          <span>{{ activeCert.error || "无法读取当前证书信息" }}</span>
        </div>
      </section>

      <!-- Card C: Build Info & Files -->
      <section class="rt-card">
        <header class="rt-card-head">
          <div class="rt-card-title-group">
            <n-icon size="16" class="rt-card-icon"><InformationCircleOutline /></n-icon>
            <h3>版本与文件</h3>
          </div>
        </header>

        <div class="rt-meta-list">
          <div v-if="config.buildInfo" class="rt-kv-row">
            <span>程序版本</span>
            <code>v{{ config.buildInfo.version }} ({{ config.buildInfo.gitCommit }}) · {{ config.buildInfo.platform }}</code>
          </div>
          <div v-if="config.buildInfo?.buildTime" class="rt-kv-row">
            <span>编译时间</span>
            <code>{{ formatTimestamp(config.buildInfo.buildTime) }}</code>
          </div>
          <div v-if="config.buildInfo?.gitCommitDate" class="rt-kv-row">
            <span>提交时间</span>
            <code>{{ formatTimestamp(config.buildInfo.gitCommitDate) }}</code>
          </div>

          <div class="rt-divider" />

          <div class="rt-file-item">
            <div class="rt-file-head">
              <span>配置文件</span>
              <button type="button" class="rt-link-btn" @click="copyText(config.configPath, '配置文件路径')">
                <n-icon size="13"><CopyOutline /></n-icon>
                复制
              </button>
            </div>
            <code class="rt-path-code">{{ config.configPath }}</code>
          </div>

          <div class="rt-file-item">
            <div class="rt-file-head">
              <span>
                日志文件
                <small v-if="config.runtime?.activeLogSize" class="rt-size-tag">
                  {{ formatBytes(config.runtime.activeLogSize) }}
                </small>
              </span>
              <div class="rt-file-actions">
                <button type="button" class="rt-link-btn" @click="copyText(config.logPath, '日志文件路径')">
                  <n-icon size="13"><CopyOutline /></n-icon>
                  复制
                </button>
                <button type="button" class="rt-link-btn is-primary" @click="openLogModal">
                  <n-icon size="13"><DocumentTextOutline /></n-icon>
                  查看日志
                </button>
                <button type="button" class="rt-link-btn" @click="downloadLogs">
                  <n-icon size="13"><DownloadOutline /></n-icon>
                  下载
                </button>
              </div>
            </div>
            <code class="rt-path-code">{{ config.logPath }}</code>
          </div>
        </div>
      </section>
    </aside>

    <!-- Local Path Picker Modal -->
    <LocalPathPickerModal
      v-model:show="pickerVisible"
      :mode="pickerMode"
      :title="pickerTitle"
      :initial-path="pickerInitialPath"
      @select="handlePickerSelect"
    />

    <!-- Runtime Log Viewer Modal -->
    <n-modal
      v-model:show="logModalVisible"
      preset="card"
      class="rt-log-modal"
      title="运行日志"
      :bordered="false"
    >
      <div class="rt-log-toolbar">
        <div class="rt-log-toolbar-left">
          <n-select
            v-model:value="logLineLimit"
            size="small"
            class="rt-log-lines-select"
            :options="logLineOptions"
            @update:value="loadLogs"
          />
          <div class="rt-log-level-tabs">
            <button
              v-for="lvl in logFilterLevels"
              :key="lvl.value"
              type="button"
              :class="{ active: logLevelFilter === lvl.value }"
              @click="logLevelFilter = lvl.value"
            >
              {{ lvl.label }}
            </button>
          </div>
        </div>
        <div class="rt-log-toolbar-right">
          <n-input v-model:value="logSearch" size="small" clearable placeholder="筛选关键字…" class="rt-log-search" />
          <n-button size="small" secondary :loading="logLoading" @click="loadLogs">
            <template #icon><n-icon><RefreshOutline /></n-icon></template>
            刷新
          </n-button>
          <n-button size="small" tertiary :disabled="!filteredLogLines.length" @click="copyVisibleLogs">
            <template #icon><n-icon><CopyOutline /></n-icon></template>
            复制
          </n-button>
          <n-button size="small" tertiary @click="downloadLogs">
            <template #icon><n-icon><DownloadOutline /></n-icon></template>
            下载完整日志
          </n-button>
        </div>
      </div>

      <div class="rt-log-meta">
        <span>{{ logMeta.path || config?.logPath }}</span>
        <span>
          <template v-if="logMeta.exists">
            显示 {{ filteredLogLines.length }} / {{ rawLogLines.length }} 行 · 文件 {{ formatBytes(logMeta.size) }}
            <template v-if="logMeta.truncated">（仅预览末尾片段）</template>
          </template>
          <template v-else>日志文件尚未生成</template>
        </span>
      </div>

      <div ref="logContainerRef" class="rt-log-box">
        <div v-if="logLoading && !rawLogLines.length" class="rt-log-empty">
          <n-spin size="small" />
          <span>正在加载日志…</span>
        </div>
        <div v-else-if="logError" class="rt-log-empty is-err">{{ logError }}</div>
        <div v-else-if="!filteredLogLines.length" class="rt-log-empty">暂无匹配的日志内容</div>
        <div v-else class="rt-log-lines">
          <div v-for="entry in filteredLogLines" :key="entry.no" class="rt-log-line" :class="entry.levelClass">
            <span class="rt-log-no">{{ entry.no }}</span>
            <span class="rt-log-text">{{ entry.text }}</span>
          </div>
        </div>
      </div>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import axios from "axios";
import {
  AlertCircleOutline,
  CheckmarkCircleOutline,
  CopyOutline,
  DocumentTextOutline,
  DownloadOutline,
  FolderOpenOutline,
  GlobeOutline,
  InformationCircleOutline,
  KeyOutline,
  LockClosedOutline,
  RefreshOutline,
  SaveOutline,
  ServerOutline,
  ShieldCheckmarkOutline,
  TimeOutline,
} from "@vicons/ionicons5";
import {
  NAlert,
  NButton,
  NIcon,
  NInput,
  NInputNumber,
  NModal,
  NSelect,
  NSpin,
  NSwitch,
  useDialog,
  useMessage,
} from "naive-ui";
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import { onBeforeRouteLeave, useRoute, useRouter } from "vue-router";
import {
  fetchConfig,
  fetchRuntimeLogs,
  runtimeLogsDownloadUrl,
  updateConfig,
  validateTlsPaths,
  type AppConfig,
  type RuntimeCertificateSummary,
  type ValidateTlsPathsResponse,
} from "@/api";
import LocalPathPickerModal from "@/components/tools/transfer/LocalPathPickerModal.vue";
import AiProfilesSection from "@/components/settings/AiProfilesSection.vue";
import BackupRestoreSection from "@/components/settings/BackupRestoreSection.vue";
import { isLocalAccess } from "@/tools";
import { writeClipboard } from "@/utils/clipboard";

type ConfigForm = Pick<
  AppConfig,
  | "dataPath"
  | "logLevel"
  | "port"
  | "httpEnabled"
  | "httpPort"
  | "certificatePath"
  | "privateKeyPath"
  | "trustedRootCertificatePath"
>;

type PathFieldKey = "dataPath" | "certificatePath" | "privateKeyPath" | "trustedRootCertificatePath";

const logLevelOptions = [
  { label: "Trace（最详细）", value: "trace" },
  { label: "Debug（调试）", value: "debug" },
  { label: "Info（默认）", value: "info" },
  { label: "Warn（警告）", value: "warn" },
  { label: "Error（仅错误）", value: "error" },
];

const logLineOptions = [
  { label: "最近 100 行", value: 100 },
  { label: "最近 200 行", value: 200 },
  { label: "最近 500 行", value: 500 },
  { label: "最近 1000 行", value: 1000 },
];

const logFilterLevels = [
  { label: "全部", value: "all" },
  { label: "ERROR", value: "ERROR" },
  { label: "WARN", value: "WARN" },
  { label: "INFO", value: "INFO" },
  { label: "DEBUG", value: "DEBUG" },
];

const fieldLabels: Record<string, string> = {
  port: "HTTPS 端口",
  httpEnabled: "HTTP 开关",
  httpPort: "HTTP 端口",
  dataPath: "数据目录",
  logLevel: "日志级别",
  certificatePath: "HTTPS 证书路径",
  privateKeyPath: "HTTPS 私钥路径",
  trustedRootCertificatePath: "信任根证书路径",
};

const route = useRoute();
const router = useRouter();
const toast = useMessage();
const dialog = useDialog();
const localAccess = isLocalAccess();

const config = ref<AppConfig | null>(null);
const form = ref<ConfigForm | null>(null);
const loading = ref(false);
const saving = ref(false);
const loadError = ref("");
const saveNotice = ref<{ type: "success" | "info" | "warning"; message: string } | null>(null);

const validatingTls = ref(false);
const tlsCheckResult = ref<ValidateTlsPathsResponse | null>(null);

// Live uptime ticker
const uptimeOffsetSeconds = ref(0);
let uptimeTimer: number | null = null;

// Local path picker state
const pickerVisible = ref(false);
const pickerField = ref<PathFieldKey>("dataPath");
const pickerMode = ref<"file" | "directory">("file");
const pickerTitle = ref("选择本机路径");
const pickerInitialPath = ref("");

// Log modal state
const logModalVisible = ref(false);
const logLoading = ref(false);
const logError = ref("");
const logLineLimit = ref(200);
const logSearch = ref("");
const logLevelFilter = ref("all");
const logContent = ref("");
const logMeta = reactive({
  exists: false,
  path: "",
  size: 0,
  truncated: false,
});
const logContainerRef = ref<HTMLElement | null>(null);

const hasPortConflict = computed(() => {
  if (!form.value) return false;
  return form.value.httpEnabled && Number(form.value.httpPort) === Number(form.value.port);
});

const dirtyFieldLabels = computed(() => {
  if (!config.value || !form.value) return [];
  const changed: string[] = [];
  const c = config.value;
  const f = form.value;
  if (f.dataPath.trim() !== c.dataPath) changed.push(fieldLabels.dataPath);
  if (f.logLevel !== c.logLevel) changed.push(fieldLabels.logLevel);
  if (Number(f.port) !== Number(c.port)) changed.push(fieldLabels.port);
  if (f.httpEnabled !== c.httpEnabled) changed.push(fieldLabels.httpEnabled);
  if (Number(f.httpPort) !== Number(c.httpPort)) changed.push(fieldLabels.httpPort);
  if (f.certificatePath.trim() !== c.certificatePath) changed.push(fieldLabels.certificatePath);
  if (f.privateKeyPath.trim() !== c.privateKeyPath) changed.push(fieldLabels.privateKeyPath);
  if (f.trustedRootCertificatePath.trim() !== c.trustedRootCertificatePath) {
    changed.push(fieldLabels.trustedRootCertificatePath);
  }
  return changed;
});

const isDirty = computed(() => dirtyFieldLabels.value.length > 0);

const liveUptimeSeconds = computed(() => {
  const base = config.value?.runtime?.uptimeSeconds ?? 0;
  return base + uptimeOffsetSeconds.value;
});

const activeCert = computed<RuntimeCertificateSummary | null>(() => {
  return config.value?.runtime?.certificate ?? null;
});

const activeCertSans = computed(() => {
  const cert = activeCert.value;
  if (!cert || !cert.loaded) return [];
  return [...(cert.sanDns ?? []), ...(cert.sanIps ?? [])];
});

const diskUsedPercent = computed(() => {
  const disk = config.value?.runtime?.disk;
  if (!disk || !disk.totalBytes) return null;
  const used = Math.max(0, disk.totalBytes - disk.availableBytes);
  return Math.min(100, Math.round((used / disk.totalBytes) * 100));
});

const rawLogLines = computed(() => {
  if (!logContent.value) return [];
  return logContent.value.split("\n").map((text, index) => {
    let levelClass = "";
    if (text.includes("[ERROR]")) levelClass = "lvl-error";
    else if (text.includes("[WARN]")) levelClass = "lvl-warn";
    else if (text.includes("[INFO]")) levelClass = "lvl-info";
    else if (text.includes("[DEBUG]") || text.includes("[TRACE]")) levelClass = "lvl-debug";
    return { no: index + 1, text, levelClass };
  });
});

const filteredLogLines = computed(() => {
  const keyword = logSearch.value.trim().toLowerCase();
  const level = logLevelFilter.value;
  return rawLogLines.value.filter((entry) => {
    if (level !== "all" && !entry.text.includes(`[${level}]`)) return false;
    if (keyword && !entry.text.toLowerCase().includes(keyword)) return false;
    return true;
  });
});

function handleBeforeUnload(event: BeforeUnloadEvent) {
  if (!isDirty.value) return;
  event.preventDefault();
  event.returnValue = "";
}

function scrollToHashIfNeeded() {
  if (route.hash === "#backup") {
    void nextTick(() => {
      document.getElementById("backup")?.scrollIntoView({ behavior: "smooth", block: "start" });
    });
  }
}

watch(
  () => route.hash,
  () => {
    scrollToHashIfNeeded();
  },
);

onMounted(() => {
  void load().then(() => {
    scrollToHashIfNeeded();
  });
  uptimeTimer = window.setInterval(() => {
    uptimeOffsetSeconds.value += 1;
  }, 1000);
  window.addEventListener("beforeunload", handleBeforeUnload);
});

onBeforeUnmount(() => {
  if (uptimeTimer !== null) {
    window.clearInterval(uptimeTimer);
    uptimeTimer = null;
  }
  window.removeEventListener("beforeunload", handleBeforeUnload);
});

onBeforeRouteLeave(() => {
  if (!isDirty.value) return true;
  return new Promise<boolean>((resolve) => {
    dialog.warning({
      title: "存在未保存的配置",
      content: "当前页面还有未保存的修改，离开后这些修改将丢失，确定要离开吗？",
      positiveText: "放弃修改并离开",
      negativeText: "留在当前页面",
      onPositiveClick: () => resolve(true),
      onNegativeClick: () => resolve(false),
      onClose: () => resolve(false),
      onMaskClick: () => resolve(false),
      onEsc: () => resolve(false),
    });
  });
});

function extractErrorMessage(error: unknown, fallback: string): string {
  if (axios.isAxiosError(error)) {
    const data = error.response?.data as { message?: string; error?: string } | undefined;
    if (data?.message && typeof data.message === "string") return data.message;
    if (data?.error && typeof data.error === "string") return data.error;
  }
  if (error instanceof Error && error.message) return error.message;
  return fallback;
}

function syncFormFromConfig(nextConfig: AppConfig) {
  form.value = reactive({
    dataPath: nextConfig.dataPath,
    logLevel: nextConfig.logLevel,
    port: nextConfig.port,
    httpEnabled: nextConfig.httpEnabled,
    httpPort: nextConfig.httpPort,
    certificatePath: nextConfig.certificatePath,
    privateKeyPath: nextConfig.privateKeyPath,
    trustedRootCertificatePath: nextConfig.trustedRootCertificatePath,
  });
}

async function load(preserveForm = false) {
  loading.value = true;
  loadError.value = "";
  if (!preserveForm) {
    saveNotice.value = null;
    tlsCheckResult.value = null;
  }
  try {
    const nextConfig = await fetchConfig();
    config.value = nextConfig;
    uptimeOffsetSeconds.value = 0;
    if (!preserveForm || !form.value) {
      syncFormFromConfig(nextConfig);
    }
  } catch (error) {
    loadError.value = extractErrorMessage(error, "未连接到后端，暂时无法读取配置。");
  } finally {
    loading.value = false;
  }
}

function handleReload() {
  if (!isDirty.value) {
    void load(false);
    return;
  }
  dialog.warning({
    title: "重新读取配置",
    content: "重新读取将覆盖当前未保存的修改，是否继续？",
    positiveText: "确认覆盖",
    negativeText: "取消",
    onPositiveClick: () => {
      void load(false);
    },
  });
}

function refreshStatus() {
  void load(true);
}

function resetChanges() {
  if (!config.value) return;
  syncFormFromConfig(config.value);
  tlsCheckResult.value = null;
  saveNotice.value = null;
  loadError.value = "";
  toast.info("已撤销未保存的修改");
}

async function save() {
  if (!form.value || hasPortConflict.value) return;

  saving.value = true;
  saveNotice.value = null;
  loadError.value = "";
  try {
    const nextConfig = await updateConfig({
      dataPath: form.value.dataPath.trim(),
      logLevel: form.value.logLevel,
      port: Number(form.value.port),
      httpEnabled: form.value.httpEnabled,
      httpPort: Number(form.value.httpPort),
      certificatePath: form.value.certificatePath.trim(),
      privateKeyPath: form.value.privateKeyPath.trim(),
      trustedRootCertificatePath: form.value.trustedRootCertificatePath.trim(),
    });
    config.value = nextConfig;
    uptimeOffsetSeconds.value = 0;
    syncFormFromConfig(nextConfig);
    tlsCheckResult.value = null;

    const pendingFields = nextConfig.runtime?.pendingRestartFields ?? [];
    const immediate = nextConfig.immediateApplied ?? [];
    if (nextConfig.restartRequired && pendingFields.length) {
      const names = pendingFields.map((f) => formatFieldName(f)).join("、");
      const immediateHint = immediate.includes("logLevel") ? "日志级别已立即生效；" : "";
      saveNotice.value = {
        type: "warning",
        message: `配置已保存。${immediateHint}以下变更将在重启后端后生效：${names}。`,
      };
    } else if (immediate.includes("logLevel")) {
      saveNotice.value = {
        type: "success",
        message: "配置已保存，日志级别已实时生效，无需重启服务。",
      };
    } else {
      saveNotice.value = {
        type: "success",
        message: "配置已保存。",
      };
    }
  } catch (error) {
    loadError.value = extractErrorMessage(error, "保存失败，请检查配置项或确认后端正在运行。");
  } finally {
    saving.value = false;
  }
}

async function runTlsValidation() {
  if (!form.value) return;
  validatingTls.value = true;
  tlsCheckResult.value = null;
  try {
    tlsCheckResult.value = await validateTlsPaths({
      certificatePath: form.value.certificatePath.trim(),
      privateKeyPath: form.value.privateKeyPath.trim(),
      trustedRootCertificatePath: form.value.trustedRootCertificatePath.trim(),
    });
  } catch (error) {
    tlsCheckResult.value = {
      ok: false,
      valid: false,
      message: extractErrorMessage(error, "校验请求失败，请确认后端正在运行。"),
    };
  } finally {
    validatingTls.value = false;
  }
}

function goToCertificateTool() {
  void router.push("/tools/certificate");
}

function resolvePickerStartDir(rawPath: string, mode: "file" | "directory"): string {
  const trimmed = rawPath.trim();
  const isAbs = trimmed.startsWith("/") || /^[A-Za-z]:[\\/]/.test(trimmed);
  if (isAbs) {
    if (mode === "directory") return trimmed;
    const slashIdx = Math.max(trimmed.lastIndexOf("/"), trimmed.lastIndexOf("\\"));
    return slashIdx > 0 ? trimmed.slice(0, slashIdx) : "/";
  }
  const activeData = config.value?.runtime?.activeDataPath ?? "";
  if (activeData && (activeData.startsWith("/") || /^[A-Za-z]:[\\/]/.test(activeData))) {
    return activeData;
  }
  return "";
}

function openPicker(field: PathFieldKey, mode: "file" | "directory", title: string) {
  if (!form.value) return;
  pickerField.value = field;
  pickerMode.value = mode;
  pickerTitle.value = title;
  pickerInitialPath.value = resolvePickerStartDir(form.value[field], mode);
  pickerVisible.value = true;
}

function handlePickerSelect(paths: string[]) {
  if (!form.value || !paths.length) return;
  form.value[pickerField.value] = paths[0];
  if (pickerField.value !== "dataPath") {
    tlsCheckResult.value = null;
  }
}

async function copyText(text: string, label: string) {
  if (!text) return;
  const ok = await writeClipboard(text);
  if (ok) {
    toast.success(`已复制${label}`);
  } else {
    toast.error("复制失败");
  }
}

function openLogModal() {
  logModalVisible.value = true;
  void loadLogs();
}

async function loadLogs() {
  logLoading.value = true;
  logError.value = "";
  try {
    const res = await fetchRuntimeLogs(logLineLimit.value);
    if (!res.ok) {
      logError.value = res.message || "读取日志失败";
      return;
    }
    logMeta.exists = Boolean(res.exists);
    logMeta.path = res.path || "";
    logMeta.size = res.size || 0;
    logMeta.truncated = Boolean(res.truncated);
    logContent.value = res.content || "";
    await nextTick();
    if (logContainerRef.value) {
      logContainerRef.value.scrollTop = logContainerRef.value.scrollHeight;
    }
  } catch (error) {
    logError.value = extractErrorMessage(error, "读取日志失败，请确认后端正在运行。");
  } finally {
    logLoading.value = false;
  }
}

async function copyVisibleLogs() {
  const text = filteredLogLines.value.map((line) => line.text).join("\n");
  await copyText(text, "当前日志内容");
}

function downloadLogs() {
  const anchor = document.createElement("a");
  anchor.href = runtimeLogsDownloadUrl();
  anchor.download = "space-station.log";
  anchor.click();
}

function formatFieldName(field: string): string {
  return fieldLabels[field] || field;
}

function formatTimestamp(iso: string): string {
  const date = new Date(iso);
  if (Number.isNaN(date.getTime())) return iso;
  const pad = (n: number) => String(n).padStart(2, "0");
  return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())} ${pad(date.getHours())}:${pad(date.getMinutes())}:${pad(date.getSeconds())}`;
}

function formatUptime(totalSeconds: number): string {
  const sec = Math.max(0, Math.floor(totalSeconds));
  const days = Math.floor(sec / 86400);
  const hours = Math.floor((sec % 86400) / 3600);
  const mins = Math.floor((sec % 3600) / 60);
  const secs = sec % 60;
  if (days > 0) return `${days} 天 ${hours} 小时`;
  if (hours > 0) return `${hours} 小时 ${mins} 分`;
  if (mins > 0) return `${mins} 分 ${secs} 秒`;
  return `${secs} 秒`;
}

function formatBytes(bytes: number): string {
  if (!bytes || bytes <= 0) return "0 B";
  const units = ["B", "KB", "MB", "GB", "TB"];
  const idx = Math.min(Math.floor(Math.log(bytes) / Math.log(1024)), units.length - 1);
  return `${(bytes / 1024 ** idx).toLocaleString(undefined, { maximumFractionDigits: idx >= 2 ? 1 : 0 })} ${units[idx]}`;
}

function certStatusClass(status?: RuntimeCertificateSummary["status"]): string {
  if (status === "expired" || status === "notYetValid") return "rt-pill-danger";
  if (status === "expiringSoon") return "rt-pill-warn";
  return "rt-pill-success";
}

function formatCertStatusLabel(cert: RuntimeCertificateSummary): string {
  if (cert.status === "expired") return "已过期";
  if (cert.status === "notYetValid") return "尚未生效";
  const days = cert.daysRemaining ?? 0;
  if (cert.status === "expiringSoon") return `即将过期 · 剩 ${days} 天`;
  return `有效 · 剩 ${days} 天`;
}
</script>

<style scoped>
.runtime-shell {
  display: grid;
  grid-template-columns: minmax(0, 1.45fr) minmax(300px, 0.95fr);
  gap: 16px;
  align-items: start;
}

.runtime-form-col,
.runtime-status-col {
  display: grid;
  gap: 14px;
  min-width: 0;
}

.rt-card {
  background: rgba(255, 255, 255, 0.96);
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 12px;
  padding: 18px 20px;
  display: grid;
  gap: 14px;
  min-width: 0;
  box-shadow: 0 1px 3px rgba(15, 23, 42, 0.04);
}

.rt-card-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.rt-card-title-group {
  display: flex;
  align-items: center;
  gap: 8px;
  min-width: 0;
}

.rt-card-title-group h3 {
  margin: 0;
  font-size: 15px;
  font-weight: 700;
  color: #182734;
}

.rt-card-icon {
  color: #2563eb;
  flex: 0 0 auto;
}

.rt-head-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}

.rt-grid-2 {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 14px;
}

.rt-grid-data {
  display: grid;
  grid-template-columns: minmax(0, 1.4fr) minmax(170px, 0.9fr);
  gap: 14px;
}

.rt-stack {
  display: grid;
  gap: 12px;
}

.rt-field {
  display: grid;
  gap: 6px;
  min-width: 0;
  align-content: start;
}

.rt-label-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.rt-label {
  font-size: 12.5px;
  font-weight: 600;
  color: #2d4050;
}

.rt-hint {
  font-size: 11.5px;
  color: #708291;
  line-height: 1.4;
}

.rt-full-width {
  width: 100%;
}

.rt-path-input {
  display: flex;
  align-items: center;
  gap: 8px;
  min-width: 0;
}

.rt-path-input > :first-child {
  flex: 1;
  min-width: 0;
}

.rt-pill {
  display: inline-flex;
  align-items: center;
  height: 21px;
  padding: 0 8px;
  border-radius: 999px;
  font-size: 11px;
  font-weight: 600;
  white-space: nowrap;
}

.rt-pill-muted {
  background: #eff4f8;
  color: #5d7080;
}

.rt-pill-success {
  background: #e6f6ee;
  color: #157347;
}

.rt-pill-info {
  background: #e4f1fb;
  color: #195f94;
}

.rt-pill-warn {
  background: #fff4de;
  color: #a86400;
}

.rt-pill-danger {
  background: #fdeaea;
  color: #b42318;
}

.rt-inline-error {
  display: flex;
  align-items: center;
  gap: 7px;
  padding: 8px 11px;
  border-radius: 8px;
  background: #fef2f2;
  border: 1px solid #fecaca;
  color: #b42318;
  font-size: 12.5px;
}

.rt-tls-check {
  display: flex;
  align-items: flex-start;
  gap: 8px;
  padding: 10px 12px;
  border-radius: 8px;
  font-size: 12.5px;
}

.rt-tls-check.is-valid {
  background: #edf9f2;
  border: 1px solid #bce8cf;
  color: #146c43;
}

.rt-tls-check.is-invalid {
  background: #fef2f2;
  border: 1px solid #fecaca;
  color: #b42318;
}

.rt-tls-check-body {
  display: grid;
  gap: 2px;
  min-width: 0;
}

.rt-tls-check-body span {
  font-size: 11.5px;
  opacity: 0.9;
  word-break: break-word;
}

.rt-footnote {
  margin: 0;
  font-size: 11.5px;
  color: #6b7d8c;
  line-height: 1.5;
}

.rt-action-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  flex-wrap: wrap;
  padding: 12px 16px;
  border-radius: 12px;
  background: rgba(255, 255, 255, 0.96);
  border: 1px solid #dfe7ee;
  transition: border-color 0.2s ease, background-color 0.2s ease;
}

.rt-action-bar.is-dirty {
  border-color: #f0c27b;
  background: #fffcf5;
}

.rt-dirty-indicator {
  display: inline-flex;
  align-items: center;
  gap: 8px;
  font-size: 12.5px;
  color: #4b5e6d;
  font-weight: 500;
}

.rt-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  flex: 0 0 auto;
}

.rt-dot.is-green {
  background: #22a06b;
}

.rt-dot.is-amber {
  background: #d97706;
}

.rt-action-btns {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.rt-loading-box {
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 10px;
  padding: 48px 16px;
  background: #ffffff;
  border: 1px solid #dfe7ee;
  border-radius: 12px;
  color: #647685;
  font-size: 13px;
}

/* Right column status cards */
.rt-live-dot {
  width: 9px;
  height: 9px;
  border-radius: 50%;
  background: #1ea668;
  box-shadow: 0 0 0 3px rgba(30, 166, 104, 0.18);
  flex: 0 0 auto;
}

.rt-pending-banner {
  display: flex;
  align-items: flex-start;
  gap: 8px;
  padding: 10px 12px;
  border-radius: 8px;
  background: #fff7e6;
  border: 1px solid #f5d393;
  color: #935400;
  font-size: 12px;
}

.rt-pending-tags {
  display: flex;
  flex-wrap: wrap;
  gap: 4px;
  margin-top: 6px;
}

.rt-mini-tag {
  padding: 1px 7px;
  border-radius: 999px;
  background: rgba(180, 105, 0, 0.12);
  color: #854a00;
  font-size: 11px;
  font-weight: 600;
}

.rt-metrics-grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 10px;
}

.rt-metric {
  padding: 10px 12px;
  border-radius: 9px;
  background: #f6f9fc;
  border: 1px solid #e6eef5;
  display: grid;
  gap: 3px;
  min-width: 0;
}

.rt-metric-label {
  font-size: 11.5px;
  color: #647685;
}

.rt-metric-value {
  font-size: 16px;
  font-weight: 700;
  color: #162532;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.rt-metric-sub {
  font-size: 11px;
  color: #778998;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.rt-disk-bar {
  height: 4px;
  border-radius: 999px;
  background: #dde7f0;
  overflow: hidden;
  margin-top: 4px;
}

.rt-disk-fill {
  height: 100%;
  border-radius: 999px;
  background: #2b7bba;
}

.rt-disk-fill.is-warn {
  background: #d97706;
}

/* Certificate summary & metadata */
.rt-cert-summary,
.rt-meta-list {
  display: grid;
  gap: 9px;
}

.rt-kv-row {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  gap: 12px;
  font-size: 12.5px;
}

.rt-kv-row > span {
  color: #647685;
  flex: 0 0 auto;
}

.rt-kv-row code {
  color: #1e3140;
  font-size: 12px;
  text-align: right;
  word-break: break-word;
}

.rt-kv-col {
  display: grid;
  gap: 5px;
}

.rt-kv-col code {
  text-align: left;
}

.rt-kv-label-with-btn {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  color: #647685;
}

.rt-inline-badge {
  display: inline-block;
  margin-left: 4px;
  padding: 0 5px;
  border-radius: 4px;
  background: #eff4f8;
  color: #526675;
  font-style: normal;
  font-size: 10.5px;
}

.rt-san-chips {
  display: flex;
  flex-wrap: wrap;
  gap: 5px;
}

.rt-san-chip {
  padding: 2px 7px;
  border-radius: 6px;
  background: #eef4f9;
  color: #264863;
  font-size: 11.5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
}

.rt-fingerprint {
  display: block;
  padding: 6px 8px;
  border-radius: 6px;
  background: #f4f7fa;
  border: 1px solid #e4ecf2;
  font-size: 11px !important;
  color: #364a59;
  word-break: break-all;
}

.rt-divider {
  height: 1px;
  background: #e9eff4;
  margin: 2px 0;
}

.rt-file-item {
  display: grid;
  gap: 5px;
}

.rt-file-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  font-size: 12px;
  color: #647685;
  flex-wrap: wrap;
}

.rt-size-tag {
  margin-left: 5px;
  padding: 1px 6px;
  border-radius: 999px;
  background: #eef3f7;
  color: #4f6474;
  font-size: 10.5px;
}

.rt-file-actions {
  display: inline-flex;
  align-items: center;
  gap: 8px;
}

.rt-link-btn {
  display: inline-flex;
  align-items: center;
  gap: 3px;
  border: 0;
  padding: 2px 5px;
  border-radius: 5px;
  background: transparent;
  color: #4f6576;
  font-size: 11.5px;
  cursor: pointer;
}

.rt-link-btn:hover {
  background: #edf3f8;
  color: #195f94;
}

.rt-link-btn.is-primary {
  color: #1d649c;
  font-weight: 600;
}

.rt-path-code {
  display: block;
  padding: 7px 9px;
  border-radius: 7px;
  background: #f5f8fb;
  border: 1px solid #e5edf3;
  color: #243645;
  font-size: 11.5px;
  word-break: break-all;
}

/* Log viewer modal */
:global(.rt-log-modal) {
  width: min(960px, 94vw) !important;
  max-height: 92dvh;
  display: flex;
  flex-direction: column;
}

:global(.rt-log-modal > .n-card-header) {
  flex: 0 0 auto;
}

:global(.rt-log-modal > .n-card__content) {
  flex: 1 1 auto;
  min-height: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.rt-log-toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
  margin-bottom: 10px;
}

.rt-log-toolbar-left,
.rt-log-toolbar-right {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.rt-log-lines-select {
  width: 132px;
}

.rt-log-search {
  width: 180px;
}

.rt-log-level-tabs {
  display: inline-flex;
  padding: 2px;
  border-radius: 7px;
  background: #eef3f7;
  gap: 2px;
}

.rt-log-level-tabs button {
  border: 0;
  background: transparent;
  color: #546878;
  font-size: 11.5px;
  font-weight: 600;
  padding: 4px 8px;
  border-radius: 5px;
  cursor: pointer;
}

.rt-log-level-tabs button.active {
  background: #ffffff;
  color: #162532;
  box-shadow: 0 1px 2px rgba(15, 23, 42, 0.08);
}

.rt-log-meta {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
  font-size: 11.5px;
  color: #6b7d8c;
  margin-bottom: 8px;
}

.rt-log-box {
  flex: 1 1 auto;
  min-height: 220px;
  height: min(56dvh, 480px);
  overflow: auto;
  border-radius: 9px;
  background: #141c24;
  color: #dce6ef;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  font-size: 12px;
  line-height: 1.55;
  padding: 10px 0;
}

.rt-log-empty {
  height: 100%;
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 8px;
  color: #93a6b7;
}

.rt-log-empty.is-err {
  color: #f87171;
}

.rt-log-lines {
  display: grid;
}

.rt-log-line {
  display: grid;
  grid-template-columns: 48px minmax(0, 1fr);
  gap: 10px;
  padding: 1px 12px;
}

.rt-log-line:hover {
  background: rgba(255, 255, 255, 0.04);
}

.rt-log-no {
  color: #63788b;
  text-align: right;
  user-select: none;
}

.rt-log-text {
  white-space: pre-wrap;
  word-break: break-all;
}

.rt-log-line.lvl-error .rt-log-text {
  color: #fca5a5;
}

.rt-log-line.lvl-warn .rt-log-text {
  color: #fcd34d;
}

.rt-log-line.lvl-info .rt-log-text {
  color: #dbeafe;
}

.rt-log-line.lvl-debug .rt-log-text {
  color: #94a3b8;
}

@media (max-width: 960px) {
  .runtime-shell {
    grid-template-columns: minmax(0, 1fr);
  }
}

@media (max-width: 640px) {
  .rt-card {
    padding: 14px;
  }

  .rt-grid-2,
  .rt-grid-data {
    grid-template-columns: minmax(0, 1fr);
  }

  .rt-metrics-grid {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }

  .rt-action-bar {
    padding: 12px 14px;
  }

  .rt-action-btns {
    width: 100%;
    justify-content: flex-end;
  }

  .rt-log-search {
    width: 100%;
  }

  :global(.rt-log-modal) {
    width: 100vw !important;
    max-width: 100vw !important;
    height: 100dvh;
    max-height: 100dvh !important;
    margin: 0 !important;
    border-radius: 0 !important;
  }

  :global(.rt-log-modal > .n-card-header) {
    padding-top: calc(14px + env(safe-area-inset-top, 0px));
  }

  :global(.rt-log-modal > .n-card__content) {
    padding-bottom: calc(14px + env(safe-area-inset-bottom, 0px));
  }
}
</style>
