<template>
  <div class="sftp-panel" :class="{ 'sftp-panel--compact': compact }">
    <div class="sftp-toolbar">
      <nav class="sftp-breadcrumb" :title="currentPath" aria-label="当前远程路径">
        <template v-for="(crumb, index) in breadcrumbs" :key="crumb.path">
          <span v-if="index" class="sftp-breadcrumb-separator">/</span>
          <button
            type="button"
            :class="{ current: index === currentBreadcrumbIndex, future: index > currentBreadcrumbIndex }"
            :disabled="index === currentBreadcrumbIndex"
            @click="navigate(crumb.path)"
          >{{ crumb.label }}</button>
        </template>
      </nav>
      <n-button quaternary size="small" :loading="loading" @click="refresh">刷新</n-button>
      <n-button size="small" :disabled="!canAuthenticate || busy" @click="openCreateFolder">新建文件夹</n-button>
      <n-button type="primary" size="small" :disabled="!canAuthenticate || busy" @click="chooseFiles">上传</n-button>
      <input ref="fileInput" class="sftp-file-input" type="file" multiple @change="uploadSelectedFiles" />
    </div>

    <n-alert v-if="!canAuthenticate" class="sftp-alert" type="warning" :show-icon="true">
      SFTP 需要已保存的加密凭据。请重新连接此主机，并勾选“加密保存凭据”。
      <n-button text type="warning" @click="$emit('request-credentials')">现在设置</n-button>
    </n-alert>

    <div v-if="activeUploads.length" class="sftp-uploads">
      <div class="sftp-transfer-header"><strong>上传任务</strong><span>{{ activeUploads.length }} 个</span></div>
      <div v-for="upload in activeUploads" :key="upload.path" class="sftp-upload-progress" :class="`is-${upload.status}`">
        <div class="sftp-download-summary">
          <strong>{{ uploadStatusLabel(upload) }}：{{ upload.name }}</strong>
          <span class="sftp-download-size">
            {{ formatSize(upload.loaded) }} / {{ formatSize(upload.total) }}
            <template v-if="upload.speedBps > 0 && !isFinished(upload.status)"> · {{ formatSpeed(upload.speedBps) }}</template>
          </span>
          <span class="sftp-upload-percent">{{ transferPercentage(upload) }}%</span>
          <span class="sftp-transfer-controls">
            <button
              v-if="!isFinished(upload.status)"
              class="sftp-transfer-action"
              type="button"
              @click="cancelUpload(upload)"
            >取消</button>
            <button
              v-else-if="(upload.status === 'error' || upload.status === 'cancelled') && upload.file"
              class="sftp-transfer-action"
              type="button"
              @click="retryUpload(upload)"
            >重试</button>
            <button
              v-if="isFinished(upload.status)"
              class="sftp-transfer-close"
              type="button"
              aria-label="移除上传记录"
              @click="dismissUpload(upload)"
            >×</button>
          </span>
        </div>
        <div v-if="upload.error" class="sftp-transfer-error">{{ upload.error }}</div>
        <n-progress
          type="line"
          :percentage="transferPercentage(upload)"
          :processing="upload.status === 'connecting' || upload.status === 'retrying' || upload.status === 'finalizing'"
          :show-indicator="false"
          :height="10"
          :border-radius="5"
        />
      </div>
    </div>

    <div v-if="activeDownloads.length" class="sftp-downloads">
      <div class="sftp-transfer-header"><strong>下载任务</strong><span>{{ activeDownloads.length }} 个</span></div>
      <div v-for="download in activeDownloads" :key="download.path" class="sftp-download-progress" :class="`is-${download.status}`">
        <div class="sftp-download-summary">
          <strong>{{ transferStatusLabel(download.status, "下载") }}：{{ download.name }}</strong>
          <span class="sftp-download-size">
            {{ formatSize(download.loaded) }} / {{ download.total > 0 ? formatSize(download.total) : '未知大小' }}
            <template v-if="download.speedBps > 0 && !isFinished(download.status)"> · {{ formatSpeed(download.speedBps) }}</template>
          </span>
          <span class="sftp-download-percent">{{ downloadPercentage(download) }}%</span>
          <span class="sftp-transfer-controls">
            <button
              v-if="!isFinished(download.status)"
              class="sftp-transfer-action"
              type="button"
              @click="cancelDownload(download)"
            >取消</button>
            <button
              v-if="isFinished(download.status)"
              class="sftp-transfer-close"
              type="button"
              aria-label="移除下载记录"
              @click="dismissDownload(download)"
            >×</button>
          </span>
        </div>
        <div v-if="download.error" class="sftp-transfer-error">{{ download.error }}</div>
        <n-progress
          type="line"
          :percentage="downloadPercentage(download)"
          :processing="false"
          :show-indicator="false"
          :height="10"
          :border-radius="5"
        />
      </div>
    </div>

    <div v-if="loading && items.length" class="sftp-refresh-state"><span />正在更新目录…</div>
    <div v-if="errorMessage && items.length" class="sftp-refresh-state sftp-refresh-state--error">
      <span>{{ errorMessage }}</span><button type="button" @click="refresh">重试</button>
    </div>
    <div class="sftp-list" @dblclick="handleListDoubleClick">
      <div class="sftp-list-header">
        <span>名称</span><span>大小</span><span>修改时间</span><span>操作</span>
      </div>
      <div v-if="loading && !items.length" class="sftp-empty">正在读取远程目录…</div>
      <div v-else-if="errorMessage && !items.length" class="sftp-empty sftp-empty--error">
        <span>{{ errorMessage }}</span>
        <n-button size="small" @click="refresh">重试</n-button>
      </div>
      <div v-else-if="items.length === 0" class="sftp-empty">此目录为空</div>
      <div
        v-for="item in items"
        v-else
        :key="item.path"
        class="sftp-row"
        :class="{ 'sftp-row--directory': item.type === 'directory' }"
        @dblclick.stop="item.type === 'directory' && navigate(item.path)"
      >
        <button
          class="sftp-name"
          type="button"
          @click.stop="item.type === 'directory' && navigate(item.path)"
          @dblclick.stop
        >
          <span class="sftp-kind">{{ item.type === 'directory' ? '▸' : item.type === 'symlink' ? '↗' : '·' }}</span>
          <span>{{ item.name }}</span>
        </button>
        <span class="sftp-meta">{{ item.type === 'directory' ? '—' : formatSize(item.size) }}</span>
        <span class="sftp-meta">{{ formatTime(item.modifiedAt) }}</span>
        <span class="sftp-actions">
          <button
            v-if="item.type !== 'directory'"
            class="sftp-action"
            :class="{ 'sftp-action--downloading': downloadStateFor(item.path) }"
            type="button"
            :disabled="Boolean(downloadStateFor(item.path))"
            @click="downloadItem(item)"
          >{{ downloadActionLabel(downloadStateFor(item.path)) }}</button>
          <button class="sftp-action" type="button" @click="openRename(item)">重命名</button>
          <button class="sftp-action sftp-action--danger" type="button" @click="remove(item)">删除</button>
        </span>
      </div>
    </div>

    <n-modal v-model:show="showNameDialog" preset="card" :title="dialogMode === 'folder' ? '新建文件夹' : '重命名'" class="sftp-dialog">
      <n-form-item label="名称">
        <n-input v-model:value="nameDraft" autofocus @keyup.enter="submitNameDialog" />
      </n-form-item>
      <template #footer>
        <div class="sftp-dialog-actions">
          <n-button @click="showNameDialog = false">取消</n-button>
          <n-button type="primary" :loading="busy" @click="submitNameDialog">确定</n-button>
        </div>
      </template>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import axios from "axios";
import { NAlert, NButton, NFormItem, NInput, NModal, NProgress, useDialog, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import {
  createSftpFolder,
  deleteSftpItem,
  dismissSftpDownload,
  dismissSftpUpload,
  fetchSftpDownloadStatus,
  listSftp,
  renameSftpItem,
  streamSftpDownload,
  uploadSftpFile,
  type SftpItem,
  type SftpListResponse,
  type SshHost,
} from "@/api";

const props = defineProps<{ host: SshHost; compact?: boolean }>();
defineEmits<{ (event: "request-credentials"): void }>();

const message = useMessage();
const dialog = useDialog();
const canAuthenticate = computed(() => Boolean(props.host.credentialId || props.host.hasCredential || props.host.useAgent));
const items = ref<SftpItem[]>([]);
const currentPath = ref("/");
const parentPath = ref("/");
const loading = ref(false);
const busy = ref(false);
const errorMessage = ref("");
const fileInput = ref<HTMLInputElement | null>(null);
const showNameDialog = ref(false);
const dialogMode = ref<"folder" | "rename">("folder");
const nameDraft = ref("");
const editingItem = ref<SftpItem | null>(null);

type TransferStatus =
  | "queued"
  | "connecting"
  | "uploading"
  | "retrying"
  | "finalizing"
  | "downloading"
  | "success"
  | "error"
  | "cancelled";

type UploadState = {
  id: string;
  path: string;
  targetDirectory: string;
  name: string;
  file?: File;
  loaded: number;
  total: number;
  speedBps: number;
  retryCount: number;
  status: TransferStatus;
  error: string;
};

type DownloadState = {
  id: string;
  path: string;
  name: string;
  loaded: number;
  total: number;
  speedBps: number;
  status: TransferStatus;
  error: string;
  missingPolls: number;
};

const maximumConcurrentUploads = 2;
const maximumConcurrentDownloads = 2;
const directoryCacheFreshTtlMs = 5000;
const uploadStates = reactive(new Map<string, UploadState>());
const downloadStates = reactive(new Map<string, DownloadState>());
const uploadControllers = new Map<string, AbortController>();
const downloadControllers = new Map<string, AbortController>();
const activeUploads = computed(() => Array.from(uploadStates.values()));
const activeDownloads = computed(() => Array.from(downloadStates.values()));
let downloadPollTimer: number | undefined;
const breadcrumbTrail = ref<Array<{ label: string; path: string }>>([{ label: "/", path: "/" }]);
const directoryCache = new Map<string, { data: SftpListResponse; fetchedAt: number }>();
const maximumCachedDirectories = 64;
let directoryRequestSequence = 0;
let inFlightDirectoryPath: string | null = null;
let directoryAbortController: AbortController | null = null;
const dateTimeFormatter = new Intl.DateTimeFormat(undefined, {
  year: "numeric",
  month: "2-digit",
  day: "2-digit",
  hour: "2-digit",
  minute: "2-digit",
  second: "2-digit",
  hour12: false,
});

function downloadPercentage(state: DownloadState) {
  if (state.status === "success") return 100;
  if (state.total <= 0) return 0;
  return Math.min(100, Math.round((state.loaded / state.total) * 100));
}

function transferPercentage(state: UploadState) {
  if (state.status === "success") return 100;
  if (state.total <= 0) return state.status === "queued" ? 0 : 100;
  return Math.min(100, Math.round((state.loaded / state.total) * 100));
}

function downloadStateFor(path: string) {
  return downloadStates.get(path);
}

function isFinished(status: TransferStatus) {
  return status === "success" || status === "error" || status === "cancelled";
}

function isActiveUpload(status: TransferStatus) {
  return status === "connecting" || status === "uploading" || status === "retrying" || status === "finalizing";
}

function uploadStatusLabel(upload: UploadState) {
  if (upload.status === "queued") return "排队中";
  if (upload.status === "connecting") return "连接中";
  if (upload.status === "retrying") return upload.retryCount > 0 ? `重连续传 (${upload.retryCount})` : "重连续传";
  if (upload.status === "finalizing") return "校验中";
  if (upload.status === "success") return "已完成";
  if (upload.status === "cancelled") return "已取消";
  if (upload.status === "error") return "失败";
  return "正在上传";
}

function transferStatusLabel(status: TransferStatus, action: "上传" | "下载") {
  if (status === "queued") return "等待";
  if (status === "success") return "已完成";
  if (status === "cancelled") return "已取消";
  if (status === "error") return "失败";
  return `正在${action}`;
}

function downloadActionLabel(state?: DownloadState) {
  if (!state) return "下载";
  if (state.status === "queued") return "等待中";
  if (state.status === "success") return "已完成";
  if (state.status === "cancelled") return "已取消";
  if (state.status === "error") return "失败";
  return `${downloadPercentage(state)}%`;
}

const breadcrumbs = computed(() => breadcrumbTrail.value);
const currentBreadcrumbIndex = computed(() => {
  const index = breadcrumbTrail.value.findIndex((crumb) => crumb.path === currentPath.value);
  return index < 0 ? breadcrumbTrail.value.length - 1 : index;
});

function breadcrumbsForPath(pathValue: string) {
  const parts = pathValue.split("/").filter(Boolean);
  const result = [{ label: "/", path: "/" }];
  let path = "";
  for (const part of parts) {
    path += `/${part}`;
    result.push({ label: part, path });
  }
  return result;
}

function rememberPath(path: string) {
  if (!breadcrumbTrail.value.some((crumb) => crumb.path === path)) {
    breadcrumbTrail.value = breadcrumbsForPath(path);
  }
  currentPath.value = path;
}

let unmounted = false;
let pollInFlight = false;

onMounted(() => {
  if (canAuthenticate.value) void refresh();
});
onBeforeUnmount(() => {
  unmounted = true;
  directoryAbortController?.abort();
  directoryAbortController = null;
  for (const controller of uploadControllers.values()) controller.abort();
  uploadControllers.clear();
  for (const controller of downloadControllers.values()) controller.abort();
  downloadControllers.clear();
  if (downloadPollTimer) {
    window.clearInterval(downloadPollTimer);
    downloadPollTimer = undefined;
  }
});

watch(() => props.host.id, () => {
  directoryAbortController?.abort();
  directoryAbortController = null;
  inFlightDirectoryPath = null;
  directoryRequestSequence += 1;
  directoryCache.clear();
  loading.value = false;
  currentPath.value = "/";
  parentPath.value = "/";
  breadcrumbTrail.value = [{ label: "/", path: "/" }];
  items.value = [];
  errorMessage.value = "";
  if (canAuthenticate.value) void refresh();
});
watch(() => [props.host.hasCredential, props.host.credentialId, props.host.useAgent], ([hasCredential, credentialId, useAgent]) => {
  if (hasCredential || credentialId || useAgent) void refresh();
});

async function refresh() {
  await loadDirectory(currentPath.value, true, true);
}

function applyDirectory(result: SftpListResponse) {
  rememberPath(result.path);
  parentPath.value = result.parentPath;
  items.value = result.items;
}

function cacheDirectory(result: SftpListResponse) {
  directoryCache.delete(result.path);
  directoryCache.set(result.path, { data: result, fetchedAt: Date.now() });
  while (directoryCache.size > maximumCachedDirectories) {
    const oldest = directoryCache.keys().next().value;
    if (typeof oldest !== "string") break;
    directoryCache.delete(oldest);
  }
}

async function loadDirectory(path: string, preserveItems: boolean, force = false) {
  if (!canAuthenticate.value) return;
  if (!force && inFlightDirectoryPath === path && loading.value) return;
  directoryAbortController?.abort();
  const controller = new AbortController();
  directoryAbortController = controller;
  inFlightDirectoryPath = path;

  const requestSequence = ++directoryRequestSequence;
  if (!preserveItems) items.value = [];
  loading.value = true;
  errorMessage.value = "";
  try {
    const result = await listSftp(props.host.id, path, controller.signal);
    if (unmounted || requestSequence !== directoryRequestSequence || currentPath.value !== path) return;
    cacheDirectory(result);
    applyDirectory(result);
  } catch (error) {
    if (axios.isAxiosError(error) && error.code === "ERR_CANCELED") return;
    if (unmounted || requestSequence !== directoryRequestSequence || currentPath.value !== path) return;
    errorMessage.value = errorText(error, "远程目录读取失败");
  } finally {
    if (requestSequence === directoryRequestSequence) {
      loading.value = false;
      inFlightDirectoryPath = null;
      if (directoryAbortController === controller) directoryAbortController = null;
    }
  }
}

async function navigate(path: string) {
  if (path === currentPath.value && inFlightDirectoryPath === path && loading.value) return;
  rememberPath(path);
  const cached = directoryCache.get(path);
  if (cached) {
    directoryCache.delete(path);
    directoryCache.set(path, cached);
    applyDirectory(cached.data);
    errorMessage.value = "";
    if (Date.now() - cached.fetchedAt < directoryCacheFreshTtlMs) {
      directoryAbortController?.abort();
      directoryAbortController = null;
      inFlightDirectoryPath = null;
      loading.value = false;
      return;
    }
  }
  await loadDirectory(path, Boolean(cached));
}

function invalidateDirectoryCache() {
  directoryCache.clear();
}

function handleListDoubleClick(event: MouseEvent) {
  const target = event.target as HTMLElement;
  const clickedBackground = target === event.currentTarget ||
    (target.classList.contains("sftp-empty") && !target.classList.contains("sftp-empty--error"));
  if (!clickedBackground || currentPath.value === "/" || loading.value || busy.value) return;
  void navigate(parentPath.value);
}

function openCreateFolder() {
  dialogMode.value = "folder";
  editingItem.value = null;
  nameDraft.value = "";
  showNameDialog.value = true;
}

function openRename(item: SftpItem) {
  dialogMode.value = "rename";
  editingItem.value = item;
  nameDraft.value = item.name;
  showNameDialog.value = true;
}

async function submitNameDialog() {
  const name = nameDraft.value.trim();
  if (!name || name.includes("/") || name === "." || name === "..") {
    message.warning("请输入不包含 / 的有效名称");
    return;
  }
  busy.value = true;
  try {
    const destination = joinPath(currentPath.value, name);
    if (dialogMode.value === "folder") await createSftpFolder(props.host.id, destination);
    else if (editingItem.value) await renameSftpItem(props.host.id, editingItem.value.path, destination);
    showNameDialog.value = false;
    invalidateDirectoryCache();
    await refresh();
  } catch (error) {
    message.error(errorText(error, "操作失败"));
  } finally {
    busy.value = false;
  }
}

async function remove(item: SftpItem) {
  const confirmed = await new Promise<boolean>((resolve) => {
    dialog.warning({
      title: "确认删除",
      content: `确定删除“${item.name}”吗？${item.type === "directory" ? "目录必须为空。" : ""}`,
      positiveText: "删除",
      negativeText: "取消",
      onPositiveClick: () => resolve(true),
      onNegativeClick: () => resolve(false),
      onClose: () => resolve(false),
      onMaskClick: () => resolve(false),
    });
  });
  if (!confirmed) return;
  busy.value = true;
  try {
    await deleteSftpItem(props.host.id, item.path, item.type === "directory");
    invalidateDirectoryCache();
    await refresh();
  } catch (error) {
    message.error(errorText(error, "删除失败"));
  } finally {
    busy.value = false;
  }
}

function chooseFiles() {
  fileInput.value?.click();
}

function uploadSelectedFiles(event: Event) {
  const input = event.target as HTMLInputElement;
  if (!input.files?.length) return;
  const selectedFiles = Array.from(input.files);
  input.value = "";
  const targetDirectory = currentPath.value;
  for (const file of selectedFiles) {
    if (file.size > 2 * 1024 * 1024 * 1024) {
      message.error(`“${file.name}”超过 2 GiB 上传限制`);
      continue;
    }
    const destination = joinPath(targetDirectory, file.name);
    const existing = uploadStates.get(destination);
    if (existing && !isFinished(existing.status)) {
      message.warning(`“${file.name}”正在上传中`);
      continue;
    }
    if (existing) uploadStates.delete(destination);
    uploadStates.set(destination, {
      id: crypto.randomUUID(),
      path: destination,
      targetDirectory,
      name: file.name,
      file,
      loaded: 0,
      total: file.size,
      speedBps: 0,
      retryCount: 0,
      status: "queued",
      error: "",
    });
  }
  pumpUploadQueue();
}

function pumpUploadQueue() {
  let running = activeUploads.value.filter((upload) => isActiveUpload(upload.status)).length;
  for (const upload of activeUploads.value) {
    if (running >= maximumConcurrentUploads || upload.status !== "queued") continue;
    upload.status = "connecting";
    void runUpload(upload);
    running += 1;
  }
}

async function runUpload(transfer: UploadState) {
  if (!transfer.file) return;
  const controller = new AbortController();
  uploadControllers.set(transfer.path, controller);
  try {
    await uploadSftpFile(props.host.id, transfer.targetDirectory, transfer.file, {
      uploadId: transfer.id,
      signal: controller.signal,
      onStatus: (status) => {
        if (isFinished(transfer.status)) return;
        if (typeof status.writtenBytes === "number") transfer.loaded = Math.min(transfer.total, status.writtenBytes);
        if (typeof status.speedBytesPerSec === "number") transfer.speedBps = status.speedBytesPerSec;
        if (typeof status.retryCount === "number") transfer.retryCount = status.retryCount;
        if (status.status && !isFinished(status.status)) transfer.status = status.status;
      },
    });
    transfer.loaded = transfer.total;
    transfer.speedBps = 0;
    transfer.status = "success";
    transfer.error = "";
    transfer.file = undefined;
    message.success(`已上传 ${transfer.name}`);
    invalidateDirectoryCache();
    if (!unmounted && currentPath.value === transfer.targetDirectory) void refresh();
  } catch (error) {
    transfer.speedBps = 0;
    if (controller.signal.aborted) {
      transfer.status = "cancelled";
      transfer.error = "已取消上传";
    } else {
      const detail = errorText(error, "上传失败");
      transfer.status = "error";
      transfer.error = detail;
      message.error(`${transfer.name}：${detail}`);
    }
  } finally {
    if (uploadControllers.get(transfer.path) === controller) uploadControllers.delete(transfer.path);
    if (!unmounted) pumpUploadQueue();
  }
}

function cancelUpload(transfer: UploadState) {
  if (isFinished(transfer.status)) return;
  if (transfer.status === "queued") {
    transfer.status = "cancelled";
    transfer.error = "已取消上传";
    transfer.speedBps = 0;
    return;
  }
  const controller = uploadControllers.get(transfer.path);
  controller?.abort();
  void dismissSftpUpload(transfer.id, true).catch(() => undefined);
}

function retryUpload(transfer: UploadState) {
  if (!transfer.file || !isFinished(transfer.status)) return;
  transfer.id = crypto.randomUUID();
  transfer.loaded = 0;
  transfer.speedBps = 0;
  transfer.retryCount = 0;
  transfer.error = "";
  transfer.status = "queued";
  pumpUploadQueue();
}

async function dismissUpload(transfer: UploadState) {
  if (!isFinished(transfer.status)) return;
  try {
    await dismissSftpUpload(transfer.id, false);
  } catch {
    // 后端可能已清理状态；本地记录仍允许移除。
  }
  uploadStates.delete(transfer.path);
}

function downloadItem(item: SftpItem) {
  if (downloadStates.has(item.path)) return;
  const state: DownloadState = {
    id: crypto.randomUUID(),
    path: item.path,
    name: item.name,
    loaded: 0,
    total: item.type === "file" ? item.size : 0,
    speedBps: 0,
    status: "queued",
    error: "",
    missingPolls: 0,
  };
  downloadStates.set(item.path, state);
  pumpDownloadQueue();
}

function pumpDownloadQueue() {
  let running = activeDownloads.value.filter((download) => download.status === "downloading").length;
  for (const download of activeDownloads.value) {
    if (running >= maximumConcurrentDownloads || download.status !== "queued") continue;
    download.status = "downloading";
    void runDownload(download);
    running += 1;
  }
  ensureDownloadPolling();
}

async function runDownload(download: DownloadState) {
  const controller = new AbortController();
  downloadControllers.set(download.path, controller);
  try {
    await streamSftpDownload(
      props.host.id,
      download.path,
      download.id,
      download.name,
      (loaded) => {
        if (!isFinished(download.status)) download.loaded = loaded;
      },
      controller.signal,
    );
  } catch (error) {
    if (controller.signal.aborted) {
      finishDownload(download, "cancelled", "已取消下载");
    } else {
      finishDownload(download, "error", errorText(error, "下载失败"));
    }
  } finally {
    if (downloadControllers.get(download.path) === controller) downloadControllers.delete(download.path);
  }
}

function cancelDownload(download: DownloadState) {
  if (isFinished(download.status)) return;
  if (download.status === "queued") {
    finishDownload(download, "cancelled", "已取消下载");
    return;
  }
  downloadControllers.get(download.path)?.abort();
  void dismissSftpDownload(download.id, true).catch(() => undefined);
  finishDownload(download, "cancelled", "已取消下载");
}

function ensureDownloadPolling() {
  if (downloadPollTimer || !activeDownloads.value.some((download) => !isFinished(download.status))) return;
  downloadPollTimer = window.setInterval(() => void pollDownloads(), 500);
  void pollDownloads();
}

async function pollDownloads() {
  if (unmounted || pollInFlight) return;
  pollInFlight = true;
  try {
    const running = activeDownloads.value.filter((download) => download.status === "downloading");
    await Promise.all(running.map(async (download) => {
      try {
        const result = await fetchSftpDownloadStatus(download.id);
        if (unmounted || isFinished(download.status)) return;
        if (!result.found) {
          download.missingPolls += 1;
          if (download.missingPolls >= 20) finishDownload(download, "error", "浏览器未启动下载，请检查多文件下载权限");
          return;
        }
        download.missingPolls = 0;
        download.loaded = result.downloadedBytes ?? download.loaded;
        download.total = result.totalBytes || download.total;
        download.speedBps = result.speedBytesPerSec ?? download.speedBps;
        if (result.status === "success") finishDownload(download, "success", "");
        else if (result.status === "error") finishDownload(download, "error", result.message || "下载失败");
      } catch {
        if (unmounted || isFinished(download.status)) return;
        download.missingPolls += 1;
        if (download.missingPolls >= 20) finishDownload(download, "error", "无法读取下载进度，请检查连接状态");
      }
    }));
    if (unmounted) return;
    pumpDownloadQueue();
    if (!activeDownloads.value.some((download) => !isFinished(download.status)) && downloadPollTimer) {
      window.clearInterval(downloadPollTimer);
      downloadPollTimer = undefined;
    }
  } finally {
    pollInFlight = false;
  }
}

function finishDownload(download: DownloadState, status: "success" | "error" | "cancelled", detail: string) {
  if (isFinished(download.status)) return;
  download.status = status;
  download.error = detail;
  download.speedBps = 0;
  if (status === "success") {
    download.loaded = download.total;
    message.success(`已下载 ${download.name}`);
  } else if (status === "error") {
    message.error(`${download.name}：${detail}`);
  }
}

async function dismissDownload(download: DownloadState) {
  if (!isFinished(download.status)) return;
  try {
    await dismissSftpDownload(download.id, false);
  } catch {
    // 后端可能已清理状态；本地历史仍允许用户主动移除。
  }
  downloadStates.delete(download.path);
}

function joinPath(parent: string, name: string) {
  return parent === "/" ? `/${name}` : `${parent}/${name}`;
}

function formatSize(size: number) {
  if (size < 1024) return `${size} B`;
  if (size < 1024 ** 2) return `${(size / 1024).toFixed(1)} KiB`;
  if (size < 1024 ** 3) return `${(size / 1024 ** 2).toFixed(1)} MiB`;
  return `${(size / 1024 ** 3).toFixed(1)} GiB`;
}

function formatSpeed(bytesPerSec: number) {
  return `${formatSize(bytesPerSec)}/s`;
}

function formatTime(seconds: number) {
  return seconds ? dateTimeFormatter.format(new Date(seconds * 1000)) : "—";
}

function errorText(error: unknown, fallback: string) {
  if (axios.isAxiosError(error)) {
    if (error.response?.status === 413) return "上传分片过大，请刷新页面后重试";
    return String(error.response?.data?.message || error.message || fallback);
  }
  return error instanceof Error ? error.message : fallback;
}
</script>

<style scoped>
.sftp-panel { min-width: 0; min-height: 0; display: flex; flex-direction: column; background: #101418; }
.sftp-toolbar { min-width: 0; padding: 8px 12px; display: flex; align-items: center; gap: 7px; border-bottom: 1px solid #34414b; background: #1b2329; }
.sftp-toolbar :deep(.n-button) { color: #d3dce2; }
.sftp-toolbar :deep(.n-button:not(.n-button--disabled):hover) { color: #9fd0cc; }
.sftp-breadcrumb { min-width: 80px; flex: 1; padding: 4px 8px; display: flex; align-items: center; gap: 5px; overflow-x: auto; border: 1px solid #303b45; border-radius: 5px; color: #b7c2ca; font: 12px/1.4 monospace; scrollbar-width: thin; scrollbar-color: #52636f transparent; }
.sftp-breadcrumb button { padding: 1px 3px; flex: 0 0 auto; border: 0; border-radius: 3px; background: transparent; color: #91bbb8; font: inherit; cursor: pointer; }
.sftp-breadcrumb button:hover:not(:disabled) { background: #2b373f; color: #c3e0de; }
.sftp-breadcrumb button.current { background: #3a4a54; box-shadow: inset 0 0 0 1px #668079; color: #f0f5f6; cursor: default; }
.sftp-breadcrumb button.future { color: #667781; }
.sftp-breadcrumb button.future:hover:not(:disabled) { color: #b7d5d2; }
.sftp-breadcrumb-separator { color: #5f6e79; }
.sftp-file-input { display: none; }
.sftp-alert { margin: 12px; }
.sftp-uploads { max-height: min(360px, 42dvh); overflow-y: auto; border-bottom: 1px solid #41515b; background: #20272f; scrollbar-width: thin; scrollbar-color: #527c7a #171e24; }
.sftp-uploads::-webkit-scrollbar, .sftp-downloads::-webkit-scrollbar { width: 7px; }
.sftp-uploads::-webkit-scrollbar-track, .sftp-downloads::-webkit-scrollbar-track { background: #171e24; }
.sftp-uploads::-webkit-scrollbar-thumb, .sftp-downloads::-webkit-scrollbar-thumb { border-radius: 999px; background: #527c7a; }
.sftp-uploads::-webkit-scrollbar-thumb:hover, .sftp-downloads::-webkit-scrollbar-thumb:hover { background: #83b3af; }
.sftp-transfer-header { position: sticky; top: 0; z-index: 1; padding: 7px 14px; display: flex; justify-content: space-between; border-bottom: 1px solid #41515b; background: #192128; color: #b9c7cf; font-size: 12px; }
.sftp-upload-progress { padding: 11px 14px 12px; border-bottom: 1px solid #34434c; }
.sftp-upload-progress:last-child { border-bottom: 0; }
.sftp-upload-percent { min-width: 52px; padding: 3px 8px; border: 1px solid #8fb7d4; border-radius: 999px; background: #9bc5e2; color: #101719; font-weight: 800; text-align: center; font-variant-numeric: tabular-nums; }
.sftp-upload-progress :deep(.n-progress-graph-line-rail) { background: #0d1215; }
.sftp-upload-progress :deep(.n-progress-graph-line-fill) { background: #9bc5e2; box-shadow: 0 0 8px rgb(155 197 226 / 45%); }
.sftp-downloads { max-height: min(360px, 42dvh); overflow-y: auto; border-bottom: 1px solid #41515b; background: #202a31; scrollbar-width: thin; scrollbar-color: #527c7a #171e24; }
.sftp-download-progress { padding: 11px 14px 12px; border-bottom: 1px solid #34434c; }
.sftp-download-progress:last-child { border-bottom: 0; }
.sftp-download-summary { margin-bottom: 9px; display: grid; grid-template-columns: minmax(0, 1fr) auto auto auto; align-items: center; gap: 12px; font-size: 13px; }
.sftp-download-summary strong { min-width: 0; overflow: hidden; color: #f0f5f6; font-weight: 650; text-overflow: ellipsis; white-space: nowrap; }
.sftp-download-size { color: #d2dde2; font-variant-numeric: tabular-nums; white-space: nowrap; }
.sftp-download-percent { min-width: 52px; padding: 3px 8px; border: 1px solid #91c5c1; border-radius: 999px; background: #9fd0cc; color: #101719; font-weight: 800; text-align: center; font-variant-numeric: tabular-nums; }
.sftp-transfer-controls { display: inline-flex; align-items: center; gap: 6px; }
.sftp-transfer-action { padding: 2px 8px; border: 1px solid #60717c; border-radius: 4px; background: #26323a; color: #d8e1e6; font-size: 12px; cursor: pointer; }
.sftp-transfer-action:hover { border-color: #a9c6c3; background: #34454e; color: #fff; }
.sftp-transfer-close { width: 24px; height: 24px; padding: 0; border: 1px solid #60717c; border-radius: 50%; background: #26323a; color: #d8e1e6; font: 18px/20px sans-serif; cursor: pointer; }
.sftp-transfer-close:hover { border-color: #a9c6c3; background: #34454e; color: #fff; }
.sftp-transfer-error { margin: -3px 0 8px; color: #f0a5aa; font-size: 12px; }
.sftp-upload-progress.is-error, .sftp-download-progress.is-error { background: rgb(113 39 47 / 18%); }
.sftp-upload-progress.is-cancelled, .sftp-download-progress.is-cancelled { background: rgb(110 92 48 / 16%); }
.sftp-upload-progress.is-success, .sftp-download-progress.is-success { background: rgb(43 105 75 / 14%); }
.sftp-download-progress :deep(.n-progress-graph-line-rail) { background: #0d1215; }
.sftp-download-progress :deep(.n-progress-graph-line-fill) { background: #9fd0cc; box-shadow: 0 0 8px rgb(159 208 204 / 45%); }
.sftp-list-header, .sftp-row { display: grid; grid-template-columns: minmax(220px, 1fr) 110px 170px 190px; align-items: center; }
.sftp-list-header { position: sticky; top: 0; z-index: 2; min-width: 690px; padding: 8px 14px; border-bottom: 1px solid #27313a; background: #101418; color: #71808b; font-size: 11px; }
.sftp-refresh-state { min-height: 28px; padding: 0 14px; display: flex; align-items: center; gap: 8px; border-bottom: 1px solid #2f414a; background: #183036; color: #9fd0cc; font-size: 11px; }
.sftp-refresh-state > span:empty { width: 9px; height: 9px; flex: 0 0 auto; border: 2px solid #527c7a; border-top-color: #b9e3df; border-radius: 50%; animation: sftp-refresh-spin .75s linear infinite; }
.sftp-refresh-state--error { justify-content: space-between; border-color: #5c3439; background: #351f23; color: #e7a0a6; }
.sftp-refresh-state--error button { padding: 2px 7px; border: 1px solid #86545b; border-radius: 4px; background: transparent; color: #f0b4b9; cursor: pointer; }
@keyframes sftp-refresh-spin { to { transform: rotate(360deg); } }
@media (prefers-reduced-motion: reduce) { .sftp-refresh-state > span:empty { animation: none; } }
.sftp-list { min-width: 0; min-height: 0; flex: 1; overflow: auto; }
.sftp-row { min-width: 690px; min-height: 42px; padding: 0 14px; border-bottom: 1px solid #20282f; }
.sftp-row:hover { background: #171e24; }
.sftp-name { min-width: 0; padding: 0; display: flex; align-items: center; gap: 8px; overflow: hidden; border: 0; background: transparent; color: #d5dce1; text-align: left; }
.sftp-name span:last-child { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.sftp-row--directory .sftp-name { color: #8eb9b6; cursor: pointer; }
.sftp-kind { width: 14px; flex: 0 0 auto; color: #718f9c; font-family: monospace; }
.sftp-meta { color: #7f8c96; font-size: 12px; }
.sftp-actions { display: flex; gap: 12px; }
.sftp-action { padding: 0; border: 0; background: transparent; color: #86aaa8; font-size: 12px; text-decoration: none; cursor: pointer; }
.sftp-action:disabled { color: #52616b; cursor: not-allowed; }
.sftp-action--downloading { color: #b9e3df; font-weight: 750; font-variant-numeric: tabular-nums; }
.sftp-action--danger { color: #c97b81; }
.sftp-panel--compact .sftp-list-header,
.sftp-panel--compact .sftp-row {
  min-width: 0;
  grid-template-columns: minmax(120px, 1fr) 78px 136px;
}
.sftp-panel--compact .sftp-list-header > :nth-child(3),
.sftp-panel--compact .sftp-row > :nth-child(3) {
  display: none;
}
.sftp-panel--compact .sftp-actions {
  gap: 8px;
}
@media (max-width: 720px) {
  .sftp-toolbar {
    padding: 8px;
    flex-wrap: wrap;
  }
  .sftp-list-header,
  .sftp-row {
    min-width: 0;
    padding: 0 10px;
    grid-template-columns: minmax(110px, 1fr) 68px 124px;
  }
  .sftp-list-header {
    padding: 8px 10px;
  }
  .sftp-list-header > :nth-child(3),
  .sftp-row > :nth-child(3) {
    display: none;
  }
  .sftp-actions {
    gap: 8px;
  }
}
.sftp-empty { min-height: 220px; display: grid; place-content: center; justify-items: center; gap: 12px; color: #71808b; }
.sftp-empty--error { color: #c77a80; }
.sftp-dialog-actions { display: flex; justify-content: flex-end; gap: 9px; }
:global(.sftp-dialog) { width: min(440px, calc(100vw - 32px)); }
@media (max-width: 720px) {
  .sftp-toolbar { padding: 7px; flex-wrap: wrap; }
  .sftp-breadcrumb { order: -1; flex-basis: 100%; }
  .sftp-download-summary { grid-template-columns: minmax(0, 1fr) auto auto; gap: 7px 10px; }
  .sftp-download-size { grid-column: 1 / -1; grid-row: 2; }
  .sftp-download-percent { grid-column: 2; grid-row: 1; }
  .sftp-transfer-controls { grid-column: 3; grid-row: 1; }
  .sftp-alert { margin: 8px; }
  :global(.sftp-dialog) { width: 100vw; max-width: 100vw; margin: 0; border-radius: 0; }
}
</style>
