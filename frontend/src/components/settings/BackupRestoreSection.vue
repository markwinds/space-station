<template>
  <section id="backup" class="rt-card backup-card">
    <header class="rt-card-head">
      <div class="rt-card-title-group">
        <n-icon size="17" class="rt-card-icon"><ArchiveOutline /></n-icon>
        <h3>加密备份与迁移</h3>
      </div>
      <div class="rt-head-actions">
        <span class="rt-pill rt-pill-success">AES-256-GCM</span>
        <n-button size="tiny" quaternary :loading="loadingSummary" title="刷新统计" @click="loadSummary">
          <template #icon><n-icon><RefreshOutline /></n-icon></template>
        </n-button>
      </div>
    </header>

    <n-tabs v-model:value="activeTab" type="segment" size="small" class="backup-tabs">
      <!-- Tab 1: Export -->
      <n-tab-pane name="export" tab="加密导出">
        <div class="backup-pane">
          <div class="backup-mod-header">
            <span class="rt-label">选择备份范围（已选 {{ selectedExportModules.length }}/{{ MODULE_META.length }}）</span>
            <div class="backup-mod-actions">
              <button type="button" class="rt-link-btn" @click="selectAllExport">全选</button>
              <button type="button" class="rt-link-btn" @click="selectedExportModules = []">清空</button>
            </div>
          </div>

          <div class="backup-mod-grid">
            <div
              v-for="mod in MODULE_META"
              :key="mod.id"
              role="checkbox"
              tabindex="0"
              :aria-checked="selectedExportModules.includes(mod.id)"
              class="backup-mod-item"
              :class="{ 'is-selected': selectedExportModules.includes(mod.id) }"
              @click="toggleExportModule(mod.id)"
              @keydown.enter.prevent="toggleExportModule(mod.id)"
              @keydown.space.prevent="toggleExportModule(mod.id)"
            >
              <n-checkbox
                :checked="selectedExportModules.includes(mod.id)"
                class="backup-checkbox"
                @click.stop
                @update:checked="setExportModule(mod.id, $event)"
              />
              <div class="backup-mod-body">
                <div class="backup-mod-title">
                  <strong>{{ mod.label }}</strong>
                  <span v-if="mod.hasSecrets" class="backup-secret-tag">含密钥</span>
                </div>
                <small>{{ formatModuleStat(mod.id, summary?.modules) }}</small>
              </div>
            </div>
          </div>

          <div class="backup-pass-grid">
            <div class="rt-field">
              <label class="rt-label">备份加密口令</label>
              <n-input
                v-model:value="exportPassphrase"
                type="password"
                show-password-on="click"
                placeholder="至少 6 位，迁移或恢复时需使用此口令"
              />
            </div>
            <div class="rt-field">
              <label class="rt-label">确认口令</label>
              <n-input
                v-model:value="exportPassphraseConfirm"
                type="password"
                show-password-on="click"
                placeholder="再次输入以防输错"
              />
            </div>
          </div>

          <div class="backup-pass-meta">
            <span v-if="exportPassphrase && exportPassphrase.length < 6" class="backup-warn-text">
              口令至少需要 6 个字符
            </span>
            <span
              v-else-if="exportPassphraseConfirm && exportPassphrase !== exportPassphraseConfirm"
              class="backup-warn-text"
            >
              两次输入的口令不一致
            </span>
            <span v-else class="rt-hint">
              采用 PBKDF2-SHA256 + AES-256-GCM 加密与压缩；SSH 凭据、TOTP 与 AI 密钥会自动跨机器重加密，可无缝迁移到其他设备。
            </span>
          </div>

          <div class="backup-export-footer">
            <n-input
              v-model:value="snapshotLabel"
              size="small"
              class="backup-label-input"
              placeholder="快照备注（可选，如 upgrade）"
              :maxlength="32"
            />
            <div class="backup-export-btns">
              <n-button
                size="small"
                secondary
                :loading="savingSnapshot"
                :disabled="!canExport"
                @click="handleSaveSnapshot"
              >
                <template #icon><n-icon><SaveOutline /></n-icon></template>
                存为本机快照
              </n-button>
              <n-button
                size="small"
                type="primary"
                :loading="exporting"
                :disabled="!canExport"
                @click="handleDownloadBackup"
              >
                <template #icon><n-icon><DownloadOutline /></n-icon></template>
                下载加密备份 (.ssbak)
              </n-button>
            </div>
          </div>
        </div>
      </n-tab-pane>

      <!-- Tab 2: Restore -->
      <n-tab-pane name="restore" tab="校验与恢复">
        <div class="backup-pane">
          <div class="backup-source-row">
            <div
              class="backup-dropzone"
              role="button"
              tabindex="0"
              aria-label="选择或拖拽 .ssbak 加密备份文件"
              :class="{ 'is-dragging': draggingFile, 'has-file': Boolean(restoreFile) }"
              @dragover.prevent="draggingFile = true"
              @dragleave.prevent="draggingFile = false"
              @drop.prevent="handleFileDrop"
              @click="triggerFilePicker"
              @keydown.enter.prevent="triggerFilePicker"
              @keydown.space.prevent="triggerFilePicker"
            >
              <input
                ref="fileInputRef"
                type="file"
                accept=".ssbak,application/octet-stream"
                class="hidden-file-input"
                @change="handleFileInputChange"
              />
              <n-icon size="20" class="backup-drop-icon"><CloudUploadOutline /></n-icon>
              <div class="backup-drop-text">
                <strong v-if="restoreFile">{{ restoreFile.name }}</strong>
                <strong v-else-if="selectedSnapshotForRestore">已选本机快照：{{ selectedSnapshotForRestore }}</strong>
                <strong v-else>点击或拖拽 .ssbak 加密备份文件到此处</strong>
                <small v-if="restoreFile">{{ formatBytes(restoreFile.size) }} · 点击可重新选择</small>
                <small v-else>也可从下方下拉框直接选择已保存的本机快照</small>
              </div>
              <n-button
                v-if="restoreFile || selectedSnapshotForRestore"
                size="tiny"
                quaternary
                @click.stop="clearRestoreSource"
              >
                清除
              </n-button>
            </div>

            <div v-if="snapshots.length > 0" class="rt-field">
              <label class="rt-label">或选择本机快照</label>
              <n-select
                v-model:value="selectedSnapshotForRestore"
                clearable
                placeholder="从已保存的本机快照中选择"
                :options="snapshotSelectOptions"
                @update:value="handleSnapshotSelect"
              />
            </div>
          </div>

          <div class="backup-inspect-row">
            <n-input
              v-model:value="restorePassphrase"
              type="password"
              show-password-on="click"
              placeholder="输入创建此备份时设置的口令"
              @keyup.enter="handleInspect"
            />
            <n-button
              type="primary"
              secondary
              :loading="inspecting"
              :disabled="!hasRestoreSource || !restorePassphrase"
              @click="handleInspect"
            >
              <template #icon><n-icon><ShieldCheckmarkOutline /></n-icon></template>
              解密并预览
            </n-button>
          </div>

          <div v-if="inspectError" class="rt-inline-error">
            <n-icon size="15"><AlertCircleOutline /></n-icon>
            <span>{{ inspectError }}</span>
          </div>

          <div v-if="inspectedManifest" class="backup-manifest-box">
            <div class="backup-manifest-head">
              <div>
                <strong>校验通过 · 备份内容预览</strong>
                <div class="backup-manifest-meta">
                  <span>创建时间：{{ formatTimestamp(inspectedManifest.createdAt) }}</span>
                  <span>来源：v{{ inspectedManifest.appVersion || "-" }} ({{ inspectedManifest.platform || "-" }})</span>
                  <span>体积：{{ formatBytes(inspectedManifest.archiveBytes) }}</span>
                </div>
              </div>
              <span class="rt-pill rt-pill-success">完整性已验签</span>
            </div>

            <div class="backup-mod-grid">
              <div
                v-for="mod in inspectedModulesMeta"
                :key="mod.id"
                role="checkbox"
                tabindex="0"
                :aria-checked="selectedRestoreModules.includes(mod.id)"
                class="backup-mod-item"
                :class="{ 'is-selected': selectedRestoreModules.includes(mod.id) }"
                @click="toggleRestoreModule(mod.id)"
                @keydown.enter.prevent="toggleRestoreModule(mod.id)"
                @keydown.space.prevent="toggleRestoreModule(mod.id)"
              >
                <n-checkbox
                  :checked="selectedRestoreModules.includes(mod.id)"
                  class="backup-checkbox"
                  @click.stop
                  @update:checked="setRestoreModule(mod.id, $event)"
                />
                <div class="backup-mod-body">
                  <div class="backup-mod-title">
                    <strong>{{ mod.label }}</strong>
                  </div>
                  <small>{{ formatModuleStat(mod.id, inspectedManifest.details) }}</small>
                </div>
              </div>
            </div>

            <div class="backup-restore-options">
              <div class="rt-field">
                <label class="rt-label">恢复模式</label>
                <n-radio-group v-model:value="restoreMode" size="small">
                  <n-radio-button value="replace">覆盖所选模块</n-radio-button>
                  <n-radio-button value="merge">合并保留现有</n-radio-button>
                </n-radio-group>
                <span class="rt-hint">
                  {{
                    restoreMode === "replace"
                      ? "覆盖模式会用备份完整替换所选模块数据，适合整机迁移或回滚。"
                      : "合并模式会按 ID 合并 SSH/认证器/AI/网络调试/文档文件，保留本机新增条目。"
                  }}
                </span>
              </div>

              <n-button
                :type="restoreMode === 'replace' ? 'error' : 'warning'"
                :loading="restoring"
                :disabled="selectedRestoreModules.length === 0"
                @click="confirmRestore"
              >
                <template #icon><n-icon><RefreshOutline /></n-icon></template>
                确认恢复所选模块 ({{ selectedRestoreModules.length }})
              </n-button>
            </div>
          </div>

          <n-alert v-if="restoreSuccessText" type="success" :show-icon="true" closable @close="restoreSuccessText = ''">
            {{ restoreSuccessText }}
          </n-alert>
        </div>
      </n-tab-pane>

      <!-- Tab 3: Local Snapshots -->
      <n-tab-pane name="snapshots" :tab="`本机快照 (${snapshots.length})`">
        <div class="backup-pane">
          <div v-if="summary?.backupsDir" class="backup-dir-line">
            <span>快照存储目录：</span>
            <code>{{ summary.backupsDir }}</code>
          </div>

          <div v-if="snapshots.length === 0" class="backup-empty">
            尚未保存本机快照。可在「加密导出」页点击「存为本机快照」快速生成加密还原点。
          </div>

          <div v-else class="backup-snap-list">
            <div v-for="snap in snapshots" :key="snap.filename" class="backup-snap-row">
              <div class="backup-snap-main">
                <strong>{{ snap.filename }}</strong>
                <small>{{ formatBytes(snap.size) }} · {{ formatTimestamp(snap.updatedAt) }}</small>
              </div>
              <div class="backup-snap-actions">
                <n-button size="tiny" secondary @click="useSnapshotForRestore(snap.filename)">
                  用于恢复
                </n-button>
                <n-button size="tiny" secondary @click="downloadSnapshot(snap.filename)">
                  <template #icon><n-icon><DownloadOutline /></n-icon></template>
                  下载
                </n-button>
                <n-popconfirm @positive-click="handleDeleteSnapshot(snap.filename)">
                  <template #trigger>
                    <n-button size="tiny" quaternary type="error" aria-label="删除快照" title="删除快照">
                      <template #icon><n-icon><TrashOutline /></n-icon></template>
                    </n-button>
                  </template>
                  确认删除本机快照「{{ snap.filename }}」？
                </n-popconfirm>
              </div>
            </div>
          </div>
        </div>
      </n-tab-pane>
    </n-tabs>
  </section>
</template>

<script setup lang="ts">
import {
  AlertCircleOutline,
  ArchiveOutline,
  CloudUploadOutline,
  DownloadOutline,
  RefreshOutline,
  SaveOutline,
  ShieldCheckmarkOutline,
  TrashOutline,
} from "@vicons/ionicons5";
import {
  NAlert,
  NButton,
  NCheckbox,
  NIcon,
  NInput,
  NPopconfirm,
  NRadioButton,
  NRadioGroup,
  NSelect,
  NTabPane,
  NTabs,
  useDialog,
  useMessage,
} from "naive-ui";
import { computed, onMounted, ref } from "vue";
import {
  deleteLocalBackupSnapshot,
  exportEncryptedBackup,
  fetchBackupSummary,
  inspectEncryptedBackup,
  restoreEncryptedBackup,
  saveLocalBackupSnapshot,
  type BackupInspectResponse,
  type BackupModuleDetails,
  type BackupModuleId,
  type BackupSummaryResponse,
} from "@/api";

interface ModuleMeta {
  id: BackupModuleId;
  label: string;
  hasSecrets?: boolean;
}

const MODULE_META: ModuleMeta[] = [
  { id: "docs", label: "文档笔记与附件" },
  { id: "ssh", label: "远程主机与凭据", hasSecrets: true },
  { id: "authenticator", label: "TOTP 认证器", hasSecrets: true },
  { id: "ai", label: "AI 模型与密钥", hasSecrets: true },
  { id: "netDebug", label: "网络调试集合" },
  { id: "plugins", label: "终端自动化插件" },
  { id: "timeManager", label: "时间管理器" },
  { id: "habits", label: "习惯养成" },
  { id: "transfer", label: "差分传输配置" },
];

const message = useMessage();
const dialog = useDialog();
const activeTab = ref<"export" | "restore" | "snapshots">("export");
const loadingSummary = ref(false);
const summary = ref<BackupSummaryResponse | null>(null);

const selectedExportModules = ref<BackupModuleId[]>(MODULE_META.map((m) => m.id));
const exportPassphrase = ref("");
const exportPassphraseConfirm = ref("");
const snapshotLabel = ref("");
const exporting = ref(false);
const savingSnapshot = ref(false);

const fileInputRef = ref<HTMLInputElement | null>(null);
const draggingFile = ref(false);
const restoreFile = ref<File | null>(null);
const selectedSnapshotForRestore = ref<string | null>(null);
const restorePassphrase = ref("");
const inspecting = ref(false);
const inspectError = ref("");
const inspectedManifest = ref<BackupInspectResponse | null>(null);
const selectedRestoreModules = ref<BackupModuleId[]>([]);
const restoreMode = ref<"replace" | "merge">("replace");
const restoring = ref(false);
const restoreSuccessText = ref("");

const snapshots = computed(() => summary.value?.snapshots ?? []);
const snapshotSelectOptions = computed(() =>
  snapshots.value.map((s) => ({
    label: `${s.filename} (${formatBytes(s.size)})`,
    value: s.filename,
  })),
);

const canExport = computed(
  () =>
    selectedExportModules.value.length > 0 &&
    exportPassphrase.value.length >= 6 &&
    exportPassphrase.value === exportPassphraseConfirm.value,
);

const hasRestoreSource = computed(() => Boolean(restoreFile.value || selectedSnapshotForRestore.value));

const inspectedModulesMeta = computed(() => {
  if (!inspectedManifest.value) return [];
  const available = new Set(inspectedManifest.value.modules);
  return MODULE_META.filter((m) => available.has(m.id));
});

function selectAllExport() {
  selectedExportModules.value = MODULE_META.map((m) => m.id);
}

function setExportModule(id: BackupModuleId, checked: boolean) {
  if (checked) {
    if (!selectedExportModules.value.includes(id)) {
      selectedExportModules.value = [...selectedExportModules.value, id];
    }
  } else {
    selectedExportModules.value = selectedExportModules.value.filter((item) => item !== id);
  }
}

function toggleExportModule(id: BackupModuleId) {
  setExportModule(id, !selectedExportModules.value.includes(id));
}

function setRestoreModule(id: BackupModuleId, checked: boolean) {
  if (checked) {
    if (!selectedRestoreModules.value.includes(id)) {
      selectedRestoreModules.value = [...selectedRestoreModules.value, id];
    }
  } else {
    selectedRestoreModules.value = selectedRestoreModules.value.filter((item) => item !== id);
  }
}

function toggleRestoreModule(id: BackupModuleId) {
  setRestoreModule(id, !selectedRestoreModules.value.includes(id));
}

function confirmRestore() {
  if (!hasRestoreSource.value || !restorePassphrase.value || selectedRestoreModules.value.length === 0) return;
  const moduleNames = selectedRestoreModules.value
    .map((id) => MODULE_META.find((m) => m.id === id)?.label || id)
    .join("、");
  const isReplace = restoreMode.value === "replace";
  dialog.warning({
    title: isReplace ? "确认完全覆盖恢复？" : "确认合并恢复所选模块？",
    content: isReplace
      ? `将使用备份彻底覆盖当前实例中以下 ${selectedRestoreModules.value.length} 个模块的数据：${moduleNames}。当前本机未备份的新增数据将被不可逆地替换，建议先保存一份本机快照。`
      : `将以合并方式恢复以下 ${selectedRestoreModules.value.length} 个模块：${moduleNames}，并保留本机新增条目。`,
    positiveText: isReplace ? "确认覆盖恢复" : "确认合并恢复",
    negativeText: "取消",
    positiveButtonProps: isReplace ? { type: "error" } : { type: "warning" },
    onPositiveClick: () => {
      void handleRestore();
    },
  });
}

function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return "0 B";
  const units = ["B", "KB", "MB", "GB"];
  let val = bytes;
  let idx = 0;
  while (val >= 1024 && idx < units.length - 1) {
    val /= 1024;
    idx += 1;
  }
  return `${val >= 100 || idx === 0 ? val.toFixed(0) : val.toFixed(1)} ${units[idx]}`;
}

function formatTimestamp(iso?: string): string {
  if (!iso) return "-";
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return iso;
  return d.toLocaleString();
}

function formatModuleStat(id: BackupModuleId, details?: BackupModuleDetails): string {
  if (!details) return "读取中…";
  switch (id) {
    case "docs": {
      const d = details.docs;
      return d ? `${d.files} 个文件 · ${formatBytes(d.bytes)}` : "无数据";
    }
    case "plugins": {
      const p = details.plugins;
      return p ? `${p.files} 个文件 · ${formatBytes(p.bytes)}` : "无数据";
    }
    case "ssh": {
      const s = details.ssh;
      return s ? `${s.hosts} 主机 · ${s.credentials} 凭据 · ${s.commandSnippets} 片段` : "无数据";
    }
    case "authenticator": {
      const a = details.authenticator;
      return a ? `${a.entries} 个动态令牌` : "无数据";
    }
    case "ai": {
      const a = details.ai;
      return a ? `${a.profiles} 个模型 · ${a.secrets} 组密钥` : "无数据";
    }
    case "netDebug": {
      const n = details.netDebug;
      return n ? `${n.collections} 集合 · ${n.requests} 请求 · ${n.environments} 环境` : "无数据";
    }
    case "timeManager": {
      const t = details.timeManager;
      return t ? `${t.boards} 计划表 · ${t.tasks} 任务` : "无数据";
    }
    case "habits": {
      const h = details.habits;
      return h ? `${h.habits} 习惯 · ${h.logs} 打卡记录` : "无数据";
    }
    case "transfer": {
      return details.transfer?.configured ? "已配置服务端参数" : "默认配置";
    }
  }
}

async function loadSummary() {
  loadingSummary.value = true;
  try {
    summary.value = await fetchBackupSummary();
  } catch (error) {
    message.error(error instanceof Error ? error.message : "读取备份概览失败");
  } finally {
    loadingSummary.value = false;
  }
}

async function handleDownloadBackup() {
  if (!canExport.value) return;
  exporting.value = true;
  try {
    const { blob, filename } = await exportEncryptedBackup(
      exportPassphrase.value,
      selectedExportModules.value,
    );
    const url = URL.createObjectURL(blob);
    const link = document.createElement("a");
    link.href = url;
    link.download = filename;
    document.body.appendChild(link);
    link.click();
    link.remove();
    URL.revokeObjectURL(url);
    message.success(`已导出加密备份：${filename}`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "导出加密备份失败");
  } finally {
    exporting.value = false;
  }
}

async function handleSaveSnapshot() {
  if (!canExport.value) return;
  savingSnapshot.value = true;
  try {
    const res = await saveLocalBackupSnapshot(
      exportPassphrase.value,
      selectedExportModules.value,
      snapshotLabel.value.trim(),
    );
    if (summary.value) {
      summary.value = { ...summary.value, snapshots: res.snapshots };
    }
    snapshotLabel.value = "";
    message.success(`已保存本机快照：${res.snapshot.filename}`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "保存本机快照失败");
  } finally {
    savingSnapshot.value = false;
  }
}

function triggerFilePicker() {
  fileInputRef.value?.click();
}

function handleFileInputChange(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0] ?? null;
  if (file) {
    restoreFile.value = file;
    selectedSnapshotForRestore.value = null;
    inspectedManifest.value = null;
    inspectError.value = "";
    restoreSuccessText.value = "";
  }
  input.value = "";
}

function handleFileDrop(event: DragEvent) {
  draggingFile.value = false;
  const file = event.dataTransfer?.files?.[0] ?? null;
  if (file) {
    restoreFile.value = file;
    selectedSnapshotForRestore.value = null;
    inspectedManifest.value = null;
    inspectError.value = "";
    restoreSuccessText.value = "";
  }
}

function handleSnapshotSelect(value: string | null) {
  if (value) {
    restoreFile.value = null;
  }
  inspectedManifest.value = null;
  inspectError.value = "";
  restoreSuccessText.value = "";
}

function clearRestoreSource() {
  restoreFile.value = null;
  selectedSnapshotForRestore.value = null;
  inspectedManifest.value = null;
  inspectError.value = "";
  restoreSuccessText.value = "";
}

async function handleInspect() {
  if (!hasRestoreSource.value || !restorePassphrase.value) return;
  inspecting.value = true;
  inspectError.value = "";
  restoreSuccessText.value = "";
  try {
    const res = await inspectEncryptedBackup({
      file: restoreFile.value,
      snapshotFilename: selectedSnapshotForRestore.value ?? undefined,
      passphrase: restorePassphrase.value,
    });
    inspectedManifest.value = res;
    selectedRestoreModules.value = [...res.modules];
    message.success("解密校验通过，请选择要恢复的模块");
  } catch (error) {
    inspectedManifest.value = null;
    inspectError.value = error instanceof Error ? error.message : "解密或校验失败";
  } finally {
    inspecting.value = false;
  }
}

async function handleRestore() {
  if (!hasRestoreSource.value || !restorePassphrase.value || selectedRestoreModules.value.length === 0) return;
  restoring.value = true;
  restoreSuccessText.value = "";
  try {
    const res = await restoreEncryptedBackup({
      file: restoreFile.value,
      snapshotFilename: selectedSnapshotForRestore.value ?? undefined,
      passphrase: restorePassphrase.value,
      modules: selectedRestoreModules.value,
      mode: restoreMode.value,
    });
    const labels = res.restoredModules
      .map((id) => MODULE_META.find((m) => m.id === id)?.label || id)
      .join("、");
    restoreSuccessText.value = `已成功恢复（${res.mode === "replace" ? "覆盖" : "合并"}模式）：${labels}。如相关页面已打开，刷新即可看到最新数据。`;
    message.success("数据恢复完成");
    await loadSummary();
  } catch (error) {
    message.error(error instanceof Error ? error.message : "恢复失败");
  } finally {
    restoring.value = false;
  }
}

function useSnapshotForRestore(filename: string) {
  restoreFile.value = null;
  selectedSnapshotForRestore.value = filename;
  inspectedManifest.value = null;
  inspectError.value = "";
  restoreSuccessText.value = "";
  activeTab.value = "restore";
}

function downloadSnapshot(filename: string) {
  const link = document.createElement("a");
  link.href = `/api/backup/snapshots/${encodeURIComponent(filename)}`;
  link.download = filename;
  document.body.appendChild(link);
  link.click();
  link.remove();
}

async function handleDeleteSnapshot(filename: string) {
  try {
    const res = await deleteLocalBackupSnapshot(filename);
    if (summary.value) {
      summary.value = { ...summary.value, snapshots: res.snapshots };
    }
    if (selectedSnapshotForRestore.value === filename) {
      selectedSnapshotForRestore.value = null;
      inspectedManifest.value = null;
    }
    message.success("已删除快照");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "删除快照失败");
  }
}

onMounted(() => {
  void loadSummary();
});
</script>

<style scoped>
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
  gap: 8px;
}

.rt-pill {
  display: inline-flex;
  align-items: center;
  padding: 2px 8px;
  border-radius: 999px;
  font-size: 11px;
  font-weight: 600;
}

.rt-pill-success {
  background: rgba(24, 160, 88, 0.12);
  color: #16794b;
}

.rt-field {
  display: grid;
  gap: 6px;
  min-width: 0;
}

.rt-label {
  font-size: 12.5px;
  font-weight: 600;
  color: #334155;
}

.rt-hint {
  font-size: 12px;
  color: #64748b;
  line-height: 1.5;
}

.rt-link-btn {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 0;
  border: 0;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.rt-link-btn:hover {
  text-decoration: underline;
}

.rt-inline-error {
  display: flex;
  align-items: center;
  gap: 6px;
  padding: 8px 10px;
  border-radius: 8px;
  background: rgba(220, 38, 38, 0.08);
  color: #b91c1c;
  font-size: 12.5px;
}

.backup-tabs {
  margin-top: 2px;
}

.backup-pane {
  display: grid;
  gap: 14px;
  padding-top: 10px;
}

.backup-mod-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.backup-mod-actions {
  display: inline-flex;
  gap: 10px;
}

.backup-mod-grid {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 8px;
}

.backup-mod-item {
  display: flex;
  align-items: flex-start;
  gap: 8px;
  padding: 9px 10px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 8px;
  background: rgba(247, 250, 252, 0.72);
  cursor: pointer;
  transition: 140ms ease;
}

.backup-mod-item:hover {
  border-color: rgba(37, 99, 235, 0.42);
}

.backup-mod-item.is-selected {
  border-color: rgba(37, 99, 235, 0.55);
  background: rgba(37, 99, 235, 0.06);
}

.backup-checkbox {
  margin-top: 1px;
  flex: 0 0 auto;
}

.backup-mod-body {
  min-width: 0;
  display: grid;
  gap: 2px;
}

.backup-mod-title {
  display: flex;
  align-items: center;
  gap: 5px;
  flex-wrap: wrap;
}

.backup-mod-title strong {
  font-size: 13px;
  color: #1f3344;
}

.backup-mod-body small {
  font-size: 11.5px;
  color: #647687;
  line-height: 1.35;
}

.backup-secret-tag {
  padding: 0 5px;
  border-radius: 4px;
  font-size: 10px;
  font-weight: 700;
  background: rgba(217, 119, 6, 0.13);
  color: #b45309;
}

.backup-pass-grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 12px;
}

.backup-pass-meta {
  min-height: 18px;
}

.backup-warn-text {
  font-size: 12px;
  font-weight: 600;
  color: #dc2626;
}

.backup-export-footer {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.backup-label-input {
  width: 210px;
}

.backup-export-btns {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.backup-source-row {
  display: grid;
  gap: 10px;
}

.backup-dropzone {
  display: flex;
  align-items: center;
  gap: 12px;
  padding: 14px 16px;
  border: 1.5px dashed rgba(48, 67, 86, 0.28);
  border-radius: 10px;
  background: rgba(247, 250, 252, 0.7);
  cursor: pointer;
  transition: 150ms ease;
}

.backup-dropzone:hover,
.backup-dropzone.is-dragging {
  border-color: #2563eb;
  background: rgba(37, 99, 235, 0.06);
}

.backup-dropzone.has-file {
  border-style: solid;
  border-color: rgba(22, 163, 74, 0.5);
  background: rgba(22, 163, 74, 0.05);
}

.backup-drop-icon {
  color: #3b82f6;
  flex: 0 0 auto;
}

.backup-drop-text {
  flex: 1;
  min-width: 0;
  display: grid;
  gap: 2px;
}

.backup-drop-text strong {
  font-size: 13px;
  color: #1f3344;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.backup-drop-text small {
  font-size: 12px;
  color: #647687;
}

.backup-inspect-row {
  display: flex;
  align-items: center;
  gap: 10px;
}

.backup-manifest-box {
  display: grid;
  gap: 12px;
  padding: 14px;
  border: 1px solid rgba(22, 163, 74, 0.28);
  border-radius: 10px;
  background: rgba(240, 253, 244, 0.55);
}

.backup-manifest-head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.backup-manifest-head strong {
  font-size: 13.5px;
  color: #164e2a;
}

.backup-manifest-meta {
  display: flex;
  flex-wrap: wrap;
  gap: 10px;
  margin-top: 3px;
  font-size: 12px;
  color: #4b6354;
}

.backup-restore-options {
  display: flex;
  align-items: flex-end;
  justify-content: space-between;
  gap: 12px;
  flex-wrap: wrap;
  padding-top: 4px;
  border-top: 1px solid rgba(48, 67, 86, 0.1);
}

.backup-dir-line {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
  font-size: 12px;
  color: #647687;
}

.backup-dir-line code {
  padding: 2px 6px;
  border-radius: 5px;
  background: rgba(48, 67, 86, 0.08);
  color: #1f3344;
  word-break: break-all;
}

.backup-empty {
  padding: 18px 12px;
  text-align: center;
  font-size: 13px;
  color: #647687;
  border: 1px dashed rgba(48, 67, 86, 0.18);
  border-radius: 8px;
}

.backup-snap-list {
  display: grid;
  gap: 8px;
}

.backup-snap-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 10px 12px;
  border: 1px solid rgba(48, 67, 86, 0.12);
  border-radius: 8px;
  background: rgba(247, 250, 252, 0.72);
}

.backup-snap-main {
  min-width: 0;
  display: grid;
  gap: 2px;
}

.backup-snap-main strong {
  font-size: 13px;
  color: #1f3344;
  word-break: break-all;
}

.backup-snap-main small {
  font-size: 11.5px;
  color: #647687;
}

.backup-snap-actions {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  flex: 0 0 auto;
}

@media (max-width: 760px) {
  .backup-mod-grid {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }

  .backup-pass-grid {
    grid-template-columns: 1fr;
  }

  .backup-label-input {
    width: 100%;
  }
}

@media (max-width: 640px) {
  .rt-card {
    padding: 14px;
  }
}

@media (max-width: 560px) {
  .backup-inspect-row {
    flex-direction: column;
    align-items: stretch;
  }
}

@media (max-width: 480px) {
  .backup-mod-grid {
    grid-template-columns: 1fr;
  }

  .backup-snap-row {
    flex-direction: column;
    align-items: flex-start;
  }
}
</style>
