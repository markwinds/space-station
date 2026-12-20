<template>
  <section
    class="cb-shell"
    @dragenter.prevent="onDragEnter"
    @dragover.prevent
    @dragleave.prevent="onDragLeave"
    @drop.prevent="onDropFiles"
  >
    <!-- Full-screen drag-and-drop overlay -->
    <div v-if="dragDepth > 0" class="cb-drop-overlay">
      <div class="cb-drop-overlay-inner">
        <n-icon size="36"><CloudUploadOutline /></n-icon>
        <strong>松开鼠标即可同步到全部在线设备</strong>
        <span>支持多文件与图片，单文件最大 64 MB</span>
      </div>
    </div>

    <!-- Compact Top Bar -->
    <header class="cb-topbar">
      <div class="cb-topbar-left">
        <span class="cb-sync-pill" :class="wsConnected ? 'is-online' : 'is-offline'">
          <span class="cb-sync-dot" />
          {{ wsConnected ? `${onlineCount} 台设备在线` : "重连中…" }}
        </span>

        <button
          type="button"
          class="cb-device-btn"
          title="点击修改当前设备标识"
          @click="openDeviceNameModal"
        >
          <n-icon size="13"><LaptopOutline /></n-icon>
          <span>{{ deviceLabel }}</span>
        </button>

        <span class="cb-count-hint">
          {{ items.length }} 条 · {{ formatBytes(totalBytes) }}
        </span>
      </div>

      <div class="cb-topbar-right">
        <n-button size="small" secondary @click="openPageQrModal">
          <template #icon><n-icon><QrCodeOutline /></n-icon></template>
          扫码互联
        </n-button>
        <n-dropdown trigger="click" placement="bottom-end" :options="moreMenuOptions" @select="handleMoreMenuSelect">
          <n-button size="small" quaternary aria-label="更多操作" title="更多操作">
            <template #icon><n-icon><EllipsisHorizontalOutline /></n-icon></template>
          </n-button>
        </n-dropdown>
      </div>
    </header>

    <!-- Streamlined Composer -->
    <section class="cb-composer" :class="{ 'is-burn-mode': burnAfterRead, 'is-focused': composerFocused }">
      <textarea
        ref="textareaRef"
        v-model="draftText"
        class="cb-input"
        rows="2"
        placeholder="输入或粘贴文本、链接、代码… 页面任意位置按 ⌘/Ctrl+V 可直接发送文本或截图，或拖入文件"
        @focus="composerFocused = true"
        @blur="composerFocused = false"
        @input="autoResizeTextarea"
        @keydown="handleTextareaKeydown"
      />

      <div v-if="uploading" class="cb-progress-track">
        <div class="cb-progress-bar" :style="{ width: `${uploadPercent}%` }" />
      </div>

      <div class="cb-composer-bar">
        <div class="cb-composer-left">
          <input
            ref="fileInputRef"
            type="file"
            multiple
            class="hidden-file-input"
            @change="handleFilePickerChange"
          />
          <button
            type="button"
            class="cb-tool-pill"
            :disabled="uploading"
            title="上传图片或文件"
            @click="triggerFilePicker"
          >
            <n-icon size="15"><AttachOutline /></n-icon>
            <span>{{ uploading ? `上传中 ${uploadPercent}%` : "文件 / 图片" }}</span>
          </button>

          <button
            type="button"
            class="cb-tool-pill"
            :disabled="readingClipboard"
            title="读取系统剪贴板并立即发送"
            @click="handlePasteAndSend"
          >
            <n-icon size="15"><ClipboardOutline /></n-icon>
            <span>粘贴即发</span>
          </button>

          <span class="cb-bar-divider" />

          <n-select
            v-model:value="ttlSeconds"
            size="tiny"
            class="cb-ttl-select"
            :options="TTL_OPTIONS"
            @update:value="saveTtlPreference"
          />

          <button
            type="button"
            class="cb-burn-pill"
            :class="{ 'is-active': burnAfterRead }"
            :aria-pressed="burnAfterRead"
            title="开启后，内容查看/下载一次即自动彻底销毁"
            @click="burnAfterRead = !burnAfterRead"
          >
            <n-icon size="14"><FlameOutline /></n-icon>
            <span>阅后即焚</span>
          </button>
        </div>

        <n-button
          size="small"
          type="primary"
          class="cb-send-btn"
          :loading="sendingText"
          :disabled="!draftText.trim()"
          @click="handleSendText"
        >
          <template #icon><n-icon><SendOutline /></n-icon></template>
          发送
          <kbd class="cb-send-kbd" data-i18n-ignore="true">{{ sendShortcutLabel }}</kbd>
        </n-button>
      </div>
    </section>

    <!-- Single-row Filter & Search -->
    <div v-if="items.length > 0 || searchQuery" class="cb-filter-row">
      <div class="cb-filter-pills" role="tablist" aria-label="按类型筛选">
        <button
          v-for="tab in filterTabs"
          :key="tab.id"
          type="button"
          role="tab"
          class="cb-filter-pill"
          :class="{ 'is-active': activeFilter === tab.id }"
          :aria-selected="activeFilter === tab.id"
          @click="activeFilter = tab.id"
        >
          <span>{{ tab.label }}</span>
          <em v-if="tab.count > 0">{{ tab.count }}</em>
        </button>
      </div>

      <n-input
        v-model:value="searchQuery"
        size="small"
        clearable
        class="cb-search-box"
        placeholder="搜索内容、文件名或设备…"
      >
        <template #prefix>
          <n-icon size="14"><SearchOutline /></n-icon>
        </template>
      </n-input>
    </div>

    <!-- Feed -->
    <div v-if="loading && items.length === 0" class="cb-empty">
      <n-spin size="medium" />
      <span>正在同步剪切板…</span>
    </div>

    <div v-else-if="filteredItems.length === 0" class="cb-empty">
      <n-icon size="32" class="cb-empty-icon"><ClipboardOutline /></n-icon>
      <strong>{{ items.length === 0 ? "跨设备剪切板就绪" : "没有找到匹配的内容" }}</strong>
      <p>
        {{
          items.length === 0
            ? "直接按 ⌘/Ctrl+V 粘贴文字或截图、拖入文件，或点右上角「扫码互联」用手机打开即可实时互传。"
            : "可以切换分类标签或清空搜索关键词查看全部条目。"
        }}
      </p>
    </div>

    <transition-group v-else name="cb-feed" tag="div" class="cb-feed">
      <article
        v-for="(item, idx) in filteredItems"
        :key="item.id"
        class="cb-item"
        :class="{
          'is-pinned': item.pinned,
          'is-burn': item.burnAfterRead,
          'is-copied': copiedItemId === item.id,
        }"
      >
        <!-- Main Content Area -->
        <div class="cb-item-main">
          <!-- Burn-after-read masked card -->
          <div v-if="item.masked" class="cb-burn-panel">
            <div class="cb-burn-lead">
              <span class="cb-burn-badge-icon"><n-icon size="17"><FlameOutline /></n-icon></span>
              <div class="cb-burn-text">
                <strong>
                  {{
                    item.kind === "text"
                      ? `阅后即焚私密文本 · ${formatBytes(item.sizeBytes)}`
                      : `阅后即焚文件 · ${item.filename}`
                  }}
                </strong>
                <small>
                  {{ item.kind === "text" ? "提取后将自动复制并从全部设备销毁" : `${formatBytes(item.sizeBytes)} · 下载一次后立即销毁` }}
                </small>
              </div>
            </div>
            <n-button
              v-if="item.kind === 'text'"
              size="small"
              type="warning"
              :loading="consumingId === item.id"
              @click="handleConsumeText(item)"
            >
              提取并销毁
            </n-button>
            <n-button
              v-else
              size="small"
              type="warning"
              @click="downloadItemBlob(item, true)"
            >
              下载并销毁
            </n-button>
          </div>

          <!-- Normal text / URL / short code -->
          <div v-else-if="item.kind === 'text'" class="cb-text-wrap">
            <div
              v-if="extractSingleUrl(item.content)"
              class="cb-url-row"
              title="点击复制链接"
              @click="handleTextBlockClick(item)"
            >
              <n-icon size="15" class="cb-url-icon"><LinkOutline /></n-icon>
              <span class="cb-url-text">{{ item.content.trim() }}</span>
            </div>

            <div
              v-else-if="isShortSnippet(item.content)"
              class="cb-short-text"
              title="点击复制"
              @click="handleTextBlockClick(item)"
            >
              {{ item.content.trim() }}
            </div>

            <template v-else>
              <pre
                class="cb-text-block"
                :class="{ 'is-collapsed': !expandedIds.has(item.id) && isLongText(item.content) }"
                title="点击复制全文"
                @click="handleTextBlockClick(item)"
              >{{ item.content }}</pre>
              <button
                v-if="isLongText(item.content)"
                type="button"
                class="cb-expand-link"
                @click="toggleExpand(item.id)"
              >
                {{ expandedIds.has(item.id) ? "收起" : `展开全文 (${lineCount(item.content)} 行 · ${item.content.length} 字)` }}
              </button>
            </template>
          </div>

          <!-- Image card -->
          <div v-else-if="item.kind === 'image'" class="cb-image-row">
            <button type="button" class="cb-thumb-btn" title="点击查看大图" @click="openImagePreview(item)">
              <img
                :src="clipboardBlobUrl(item.id)"
                :alt="item.filename"
                class="cb-thumb-img"
                loading="lazy"
              />
            </button>
            <div class="cb-file-info">
              <strong>{{ item.filename }}</strong>
              <small>{{ formatBytes(item.sizeBytes) }} · 点击缩略图可查看大图</small>
            </div>
          </div>

          <!-- File card -->
          <div v-else class="cb-file-row" @click="downloadItemBlob(item, false)" title="点击下载文件">
            <span class="cb-ext-badge">{{ fileExtensionBadge(item.filename) }}</span>
            <div class="cb-file-info">
              <strong>{{ item.filename }}</strong>
              <small>{{ formatBytes(item.sizeBytes) }} · {{ item.mimeType }}</small>
            </div>
          </div>

          <!-- Subtle Bottom Meta & Action Footer -->
          <footer class="cb-item-footer">
            <div class="cb-item-meta">
              <span v-if="idx === 0 && !item.pinned && activeFilter === 'all' && !searchQuery" class="cb-pill cb-pill--new">最新</span>
              <span v-if="item.pinned" class="cb-pill cb-pill--pin">置顶</span>
              <span v-if="item.burnAfterRead" class="cb-pill cb-pill--burn">阅后即焚</span>
              <span class="cb-meta-chip">{{ itemKindLabel(item) }}</span>
              <span v-if="item.deviceLabel" class="cb-meta-sep">·</span>
              <span v-if="item.deviceLabel" class="cb-meta-chip">{{ item.deviceLabel }}</span>
              <span class="cb-meta-sep">·</span>
              <span class="cb-meta-chip">{{ formatRelativeTime(item.createdAtMs) }}</span>
              <span class="cb-meta-sep">·</span>
              <span class="cb-meta-chip">{{ formatExpiry(item) }}</span>
            </div>

            <div class="cb-item-actions">
              <!-- Primary quick action -->
              <template v-if="item.kind === 'text' && !item.masked">
                <button
                  type="button"
                  class="cb-act-primary"
                  :class="{ 'is-done': copiedItemId === item.id }"
                  @click="copyItemText(item)"
                >
                  <n-icon size="14">
                    <component :is="copiedItemId === item.id ? CheckmarkOutline : CopyOutline" />
                  </n-icon>
                  <span>{{ copiedItemId === item.id ? "已复制" : "复制" }}</span>
                </button>
                <a
                  v-if="extractSingleUrl(item.content)"
                  class="cb-act-icon"
                  :href="extractSingleUrl(item.content) || undefined"
                  target="_blank"
                  rel="noopener noreferrer"
                  title="在新标签页打开链接"
                >
                  <n-icon size="15"><OpenOutline /></n-icon>
                </a>
                <button
                  v-if="utf8ByteLength(item.content) <= 240"
                  type="button"
                  class="cb-act-icon"
                  title="生成二维码"
                  @click="openQrModal(item.content, '扫码获取内容')"
                >
                  <n-icon size="15"><QrCodeOutline /></n-icon>
                </button>
              </template>

              <template v-else-if="item.kind === 'image' && !item.masked">
                <button
                  type="button"
                  class="cb-act-primary"
                  :class="{ 'is-done': copiedItemId === item.id }"
                  @click="copyImageToClipboard(item)"
                >
                  <n-icon size="14">
                    <component :is="copiedItemId === item.id ? CheckmarkOutline : CopyOutline" />
                  </n-icon>
                  <span>{{ copiedItemId === item.id ? "已复制" : "复制图片" }}</span>
                </button>
                <button type="button" class="cb-act-icon" title="下载原图" @click="downloadItemBlob(item, false)">
                  <n-icon size="15"><DownloadOutline /></n-icon>
                </button>
              </template>

              <template v-else-if="item.kind === 'file' && !item.masked">
                <button type="button" class="cb-act-primary" @click="downloadItemBlob(item, false)">
                  <n-icon size="14"><DownloadOutline /></n-icon>
                  <span>下载</span>
                </button>
              </template>

              <!-- Secondary management actions (separated to avoid misclicks) -->
              <span class="cb-act-gap" />
              <button
                v-if="!item.burnAfterRead"
                type="button"
                class="cb-act-icon"
                :class="{ 'is-pinned': item.pinned }"
                :title="item.pinned ? '取消置顶' : '置顶并永久保留'"
                @click="togglePin(item)"
              >
                <n-icon size="15"><component :is="item.pinned ? Star : StarOutline" /></n-icon>
              </button>

              <n-popconfirm @positive-click="handleDelete(item)">
                <template #trigger>
                  <button
                    type="button"
                    class="cb-act-icon is-danger"
                    :title="item.pinned ? '删除置顶条目' : '删除'"
                  >
                    <n-icon size="15"><TrashOutline /></n-icon>
                  </button>
                </template>
                {{ item.pinned ? "这条内容已置顶，确认删除？" : "确认删除这条内容？" }}
              </n-popconfirm>
            </div>
          </footer>
        </div>
      </article>
    </transition-group>

    <!-- QR Modal -->
    <n-modal v-model:show="qrModalVisible" preset="card" class="cb-qr-modal" :title="qrModalTitle" :bordered="false">
      <div class="cb-qr-body">
        <img v-if="qrDataUrl" :src="qrDataUrl" alt="QR Code" class="cb-qr-img" />
        <p class="cb-qr-text">{{ qrRawText }}</p>
        <n-button size="small" type="primary" secondary @click="copyRawText(qrRawText)">
          <template #icon><n-icon><CopyOutline /></n-icon></template>
          复制链接 / 内容
        </n-button>
      </div>
    </n-modal>

    <!-- Burned Text One-Time Reveal Modal -->
    <n-modal
      v-model:show="burnedModalVisible"
      preset="card"
      class="cb-burned-modal"
      title="已提取阅后即焚内容（服务端已销毁）"
      :bordered="false"
      :mask-closable="false"
      :close-on-esc="false"
    >
      <div class="cb-burned-content">
        <pre class="cb-text-block">{{ burnedRevealedText }}</pre>
        <div class="cb-burned-footer">
          <span class="cb-meta-chip">已自动尝试复制到剪贴板，关闭后无法再次找回</span>
          <n-button size="small" type="primary" @click="copyRawText(burnedRevealedText)">
            <template #icon><n-icon><CopyOutline /></n-icon></template>
            再次复制
          </n-button>
        </div>
      </div>
    </n-modal>

    <!-- Image Lightbox Modal -->
    <n-modal
      v-model:show="previewModalVisible"
      preset="card"
      class="cb-preview-modal"
      :title="previewItem?.filename || '图片预览'"
      :bordered="false"
    >
      <div v-if="previewItem" class="cb-preview-body">
        <img :src="clipboardBlobUrl(previewItem.id)" :alt="previewItem.filename" class="cb-preview-img" />
        <div class="cb-preview-actions">
          <n-button size="small" secondary @click="copyImageToClipboard(previewItem)">
            <template #icon><n-icon><CopyOutline /></n-icon></template>
            复制图片
          </n-button>
          <n-button size="small" type="primary" @click="downloadItemBlob(previewItem, false)">
            <template #icon><n-icon><DownloadOutline /></n-icon></template>
            下载原图
          </n-button>
        </div>
      </div>
    </n-modal>

    <!-- Device Name Modal -->
    <n-modal v-model:show="deviceModalVisible" preset="card" class="cb-device-modal" title="设置当前设备标识" :bordered="false">
      <div class="cb-device-form">
        <n-input
          v-model:value="deviceLabelDraft"
          :maxlength="48"
          placeholder="例如：MacBook Pro、iPhone、公司台式机"
          @keyup.enter="saveDeviceLabel"
        />
        <div class="cb-device-actions">
          <n-button size="small" quaternary @click="deviceModalVisible = false">取消</n-button>
          <n-button size="small" type="primary" @click="saveDeviceLabel">保存</n-button>
        </div>
      </div>
    </n-modal>
  </section>
</template>

<script setup lang="ts">
import {
  AttachOutline,
  CheckmarkOutline,
  ClipboardOutline,
  CloudUploadOutline,
  CopyOutline,
  DownloadOutline,
  EllipsisHorizontalOutline,
  FlameOutline,
  LaptopOutline,
  LinkOutline,
  OpenOutline,
  QrCodeOutline,
  SearchOutline,
  SendOutline,
  Star,
  StarOutline,
  TrashOutline,
} from "@vicons/ionicons5";
import {
  NButton,
  NDropdown,
  NIcon,
  NInput,
  NModal,
  NPopconfirm,
  NSelect,
  NSpin,
  useDialog,
  useMessage,
} from "naive-ui";
import { computed, nextTick, onBeforeUnmount, onMounted, ref } from "vue";
import {
  clearClipboardItems,
  clipboardBlobUrl,
  consumeClipboardTextItem,
  createClipboardTextItem,
  deleteClipboardItem,
  fetchClipboardItems,
  updateClipboardItem,
  uploadClipboardFiles,
  type ClipboardItem,
} from "@/api";
import { writeClipboard } from "@/utils/clipboard";
import { generateQrSvgDataUrl } from "@/utils/qrSvg";

type FilterId = "all" | "text" | "image" | "file" | "pinned";

const DEVICE_STORAGE_KEY = "space-station:clipboard-device-label";
const TTL_STORAGE_KEY = "space-station:clipboard-ttl";
const MAX_UPLOAD_BYTES = 64 * 1024 * 1024;

const TTL_OPTIONS = [
  { label: "10 分钟", value: 600 },
  { label: "1 小时", value: 3600 },
  { label: "24 小时", value: 86400 },
  { label: "7 天", value: 604800 },
  { label: "永久保留", value: 0 },
];

const isMac =
  typeof navigator !== "undefined" && /Mac|iPhone|iPad|iPod/i.test(navigator.platform || navigator.userAgent);
const sendShortcutLabel = isMac ? "⌘↵" : "Ctrl↵";

function detectDefaultDeviceLabel(): string {
  if (typeof navigator === "undefined") return "未知设备";
  const ua = navigator.userAgent;
  let os = "Desktop";
  if (/iPhone/i.test(ua)) os = "iPhone";
  else if (/iPad/i.test(ua)) os = "iPad";
  else if (/Android/i.test(ua)) os = "Android";
  else if (/Mac OS X|Macintosh/i.test(ua)) os = "macOS";
  else if (/Windows/i.test(ua)) os = "Windows";
  else if (/Linux/i.test(ua)) os = "Linux";

  let browser = "Browser";
  if (/Edg\//i.test(ua)) browser = "Edge";
  else if (/Chrome\//i.test(ua) && !/Edg\//i.test(ua)) browser = "Chrome";
  else if (/Safari\//i.test(ua) && !/Chrome\//i.test(ua)) browser = "Safari";
  else if (/Firefox\//i.test(ua)) browser = "Firefox";
  return `${os} · ${browser}`;
}

function loadDeviceLabel(): string {
  try {
    const saved = window.localStorage.getItem(DEVICE_STORAGE_KEY)?.trim();
    if (saved) return saved;
  } catch {
    // ignore
  }
  return detectDefaultDeviceLabel();
}

function loadTtlPreference(): number {
  try {
    const raw = window.localStorage.getItem(TTL_STORAGE_KEY);
    if (raw !== null) {
      const n = Number(raw);
      if (TTL_OPTIONS.some((o) => o.value === n)) return n;
    }
  } catch {
    // ignore
  }
  return 86400;
}

const message = useMessage();
const dialog = useDialog();

const items = ref<ClipboardItem[]>([]);
const totalBytes = ref(0);
const onlineCount = ref(1);
const wsConnected = ref(false);
const loading = ref(true);

const deviceLabel = ref(loadDeviceLabel());
const deviceModalVisible = ref(false);
const deviceLabelDraft = ref("");

const draftText = ref("");
const composerFocused = ref(false);
const ttlSeconds = ref<number>(loadTtlPreference());
const burnAfterRead = ref(false);
const sendingText = ref(false);
const readingClipboard = ref(false);
const uploading = ref(false);
const uploadPercent = ref(0);
const dragDepth = ref(0);

const activeFilter = ref<FilterId>("all");
const searchQuery = ref("");
const expandedIds = ref<Set<string>>(new Set());
const consumingId = ref("");
const copiedItemId = ref("");
let copiedResetTimer: number | undefined;

const textareaRef = ref<HTMLTextAreaElement | null>(null);
const fileInputRef = ref<HTMLInputElement | null>(null);

const qrModalVisible = ref(false);
const qrModalTitle = ref("扫码互联");
const qrRawText = ref("");
const qrDataUrl = ref<string | null>(null);

const burnedModalVisible = ref(false);
const burnedRevealedText = ref("");

const previewModalVisible = ref(false);
const previewItem = ref<ClipboardItem | null>(null);

const nowTick = ref(Date.now());
let clockTimer: number | undefined;
let ws: WebSocket | null = null;
let wsPingTimer: number | undefined;
let wsReconnectTimer: number | undefined;
let reconnectAttempt = 0;
let unmounted = false;

const unpinnedCount = computed(() => items.value.filter((i) => !i.pinned).length);

const moreMenuOptions = computed(() => [
  { label: "刷新列表", key: "refresh" },
  { label: "修改本机设备名", key: "device" },
  { type: "divider", key: "d1" },
  {
    label: `清空非置顶条目 (${unpinnedCount.value})`,
    key: "clear-unpinned",
    disabled: unpinnedCount.value === 0,
  },
]);

const filterTabs = computed(() => [
  { id: "all" as FilterId, label: "全部", count: items.value.length },
  { id: "text" as FilterId, label: "文本", count: items.value.filter((i) => i.kind === "text").length },
  { id: "image" as FilterId, label: "图片", count: items.value.filter((i) => i.kind === "image").length },
  { id: "file" as FilterId, label: "文件", count: items.value.filter((i) => i.kind === "file").length },
  { id: "pinned" as FilterId, label: "置顶", count: items.value.filter((i) => i.pinned).length },
]);

const filteredItems = computed(() => {
  const q = searchQuery.value.trim().toLowerCase();
  return items.value.filter((item) => {
    if (activeFilter.value === "pinned" && !item.pinned) return false;
    if (activeFilter.value !== "all" && activeFilter.value !== "pinned" && item.kind !== activeFilter.value) {
      return false;
    }
    if (!q) return true;
    const hay = `${item.content} ${item.filename} ${item.deviceLabel}`.toLowerCase();
    return hay.includes(q);
  });
});

function saveTtlPreference(value: number) {
  try {
    window.localStorage.setItem(TTL_STORAGE_KEY, String(value));
  } catch {
    // ignore
  }
}

function autoResizeTextarea() {
  const el = textareaRef.value;
  if (!el) return;
  el.style.height = "auto";
  el.style.height = `${Math.min(Math.max(el.scrollHeight, 56), 240)}px`;
}

function handleMoreMenuSelect(key: string | number) {
  if (key === "refresh") {
    void loadItems();
  } else if (key === "device") {
    openDeviceNameModal();
  } else if (key === "clear-unpinned") {
    dialog.warning({
      title: "清空未置顶内容",
      content: `确认清空全部 ${unpinnedCount.value} 条未置顶条目？置顶内容将会保留。`,
      positiveText: "确认清空",
      negativeText: "取消",
      onPositiveClick: () => {
        void handleClearUnpinned();
      },
    });
  }
}

function sortItems(list: ClipboardItem[]): ClipboardItem[] {
  return [...list].sort((a, b) => {
    if (a.pinned !== b.pinned) return a.pinned ? -1 : 1;
    return b.createdAtMs - a.createdAtMs;
  });
}

function recalcTotalBytes() {
  totalBytes.value = items.value.reduce((acc, item) => acc + (item.sizeBytes || 0), 0);
}

function upsertItem(item: ClipboardItem) {
  const idx = items.value.findIndex((i) => i.id === item.id);
  if (idx >= 0) {
    items.value[idx] = item;
    items.value = sortItems(items.value);
  } else {
    items.value = sortItems([item, ...items.value]);
  }
  recalcTotalBytes();
}

function removeItemById(id: string) {
  const next = items.value.filter((i) => i.id !== id);
  if (next.length !== items.value.length) {
    items.value = next;
    recalcTotalBytes();
  }
}

async function loadItems() {
  loading.value = true;
  try {
    const res = await fetchClipboardItems();
    items.value = sortItems(res.items || []);
    totalBytes.value = res.totalBytes || 0;
    if (typeof res.onlineCount === "number" && res.onlineCount > 0) {
      onlineCount.value = res.onlineCount;
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "加载剪切板失败");
  } finally {
    loading.value = false;
  }
}

function connectWebSocket() {
  if (unmounted) return;
  cleanupWebSocket();

  const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  const url = `${protocol}//${window.location.host}/api/tools/clipboard/ws`;
  const socket = new WebSocket(url);
  ws = socket;

  socket.onopen = () => {
    wsConnected.value = true;
    const wasReconnect = reconnectAttempt > 0;
    reconnectAttempt = 0;
    if (wasReconnect) void loadItems();
    wsPingTimer = window.setInterval(() => {
      if (socket.readyState === WebSocket.OPEN) socket.send("ping");
    }, 25000);
  };

  socket.onmessage = (event) => {
    try {
      const msg = JSON.parse(String(event.data || "{}"));
      if (msg.type === "presence" || msg.type === "pong") {
        if (typeof msg.onlineCount === "number") onlineCount.value = msg.onlineCount;
      } else if (msg.type === "created" && msg.item) {
        upsertItem(msg.item as ClipboardItem);
      } else if (msg.type === "updated" && msg.item) {
        upsertItem(msg.item as ClipboardItem);
      } else if (msg.type === "deleted" && msg.id) {
        removeItemById(String(msg.id));
      } else if (msg.type === "cleared") {
        if (msg.keepPinned) {
          items.value = items.value.filter((i) => i.pinned);
          recalcTotalBytes();
        } else {
          items.value = [];
          totalBytes.value = 0;
        }
      }
    } catch {
      // ignore malformed messages
    }
  };

  socket.onclose = () => {
    wsConnected.value = false;
    if (wsPingTimer !== undefined) {
      window.clearInterval(wsPingTimer);
      wsPingTimer = undefined;
    }
    if (!unmounted) {
      reconnectAttempt += 1;
      const delay = Math.min(1000 * Math.pow(1.6, Math.min(reconnectAttempt, 6)), 12000);
      wsReconnectTimer = window.setTimeout(connectWebSocket, delay);
    }
  };

  socket.onerror = () => {
    socket.close();
  };
}

function cleanupWebSocket() {
  if (wsPingTimer !== undefined) {
    window.clearInterval(wsPingTimer);
    wsPingTimer = undefined;
  }
  if (wsReconnectTimer !== undefined) {
    window.clearTimeout(wsReconnectTimer);
    wsReconnectTimer = undefined;
  }
  if (ws) {
    ws.onopen = null;
    ws.onmessage = null;
    ws.onclose = null;
    ws.onerror = null;
    ws.close();
    ws = null;
  }
}

async function sendTextContent(text: string, clearDraft: boolean) {
  if (!text.trim() || sendingText.value) return;
  sendingText.value = true;
  try {
    const res = await createClipboardTextItem({
      content: text,
      deviceLabel: deviceLabel.value,
      ttlSeconds: ttlSeconds.value,
      burnAfterRead: burnAfterRead.value,
    });
    if (res.item) upsertItem(res.item);
    if (clearDraft) {
      draftText.value = "";
      void nextTick(autoResizeTextarea);
    }
    burnAfterRead.value = false;
    message.success("已同步");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "发送失败");
  } finally {
    sendingText.value = false;
  }
}

async function handleSendText() {
  await sendTextContent(draftText.value, true);
}

function handleTextareaKeydown(event: KeyboardEvent) {
  if ((event.metaKey || event.ctrlKey) && event.key === "Enter") {
    event.preventDefault();
    void handleSendText();
  }
}

async function uploadFiles(files: File[]) {
  if (!files.length || uploading.value) return;
  const oversized = files.filter((f) => f.size > MAX_UPLOAD_BYTES);
  if (oversized.length > 0) {
    const names = oversized.slice(0, 3).map((f) => f.name).join("、");
    message.warning(`文件超过 64 MB 上限，无法上传：${names}${oversized.length > 3 ? " 等" : ""}`);
    const validFiles = files.filter((f) => f.size <= MAX_UPLOAD_BYTES);
    if (validFiles.length === 0) return;
    files = validFiles;
  }
  uploading.value = true;
  uploadPercent.value = 0;
  try {
    const res = await uploadClipboardFiles({
      files,
      deviceLabel: deviceLabel.value,
      ttlSeconds: ttlSeconds.value,
      burnAfterRead: burnAfterRead.value,
      onProgress: (pct) => {
        uploadPercent.value = pct;
      },
    });
    for (const item of res.items || []) {
      upsertItem(item);
    }
    burnAfterRead.value = false;
    message.success(files.length === 1 ? `已同步：${files[0].name}` : `已同步 ${files.length} 个文件`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "上传失败");
  } finally {
    uploading.value = false;
    uploadPercent.value = 0;
  }
}

function triggerFilePicker() {
  fileInputRef.value?.click();
}

function handleFilePickerChange(event: Event) {
  const input = event.target as HTMLInputElement;
  const list = input.files ? Array.from(input.files) : [];
  input.value = "";
  if (list.length > 0) void uploadFiles(list);
}

async function handlePasteAndSend() {
  if (readingClipboard.value) return;
  readingClipboard.value = true;
  try {
    if (navigator.clipboard?.read) {
      try {
        const clipItems = await navigator.clipboard.read();
        const imageFiles: File[] = [];
        for (const ci of clipItems) {
          const imgType = ci.types.find((t) => t.startsWith("image/"));
          if (imgType) {
            const blob = await ci.getType(imgType);
            const ext = imgType.split("/")[1]?.replace(/[^a-z0-9]/gi, "") || "png";
            imageFiles.push(new File([blob], `pasted-${Date.now()}.${ext}`, { type: imgType }));
          }
        }
        if (imageFiles.length > 0) {
          await uploadFiles(imageFiles);
          return;
        }
      } catch {
        // fall back to readText
      }
    }
    if (navigator.clipboard?.readText) {
      const text = await navigator.clipboard.readText();
      if (!text.trim()) {
        message.warning("系统剪贴板为空");
        return;
      }
      await sendTextContent(text, false);
      return;
    }
    message.warning("浏览器不支持直接读取剪贴板，请按 ⌘/Ctrl+V 粘贴");
  } catch {
    message.warning("未授予剪贴板读取权限，请直接按 ⌘/Ctrl+V 粘贴");
  } finally {
    readingClipboard.value = false;
  }
}

function isEditableElement(target: EventTarget | null): boolean {
  if (!(target instanceof HTMLElement)) return false;
  const tag = target.tagName;
  return tag === "INPUT" || tag === "TEXTAREA" || target.isContentEditable;
}

function handleGlobalPaste(event: ClipboardEvent) {
  if (deviceModalVisible.value || qrModalVisible.value || burnedModalVisible.value) return;
  const dt = event.clipboardData;
  if (!dt) return;

  // Always intercept pasted images / files anywhere on the page
  const files: File[] = [];
  for (const item of Array.from(dt.items || [])) {
    if (item.kind === "file") {
      const file = item.getAsFile();
      if (file) {
        const named =
          file.name && file.name !== "image.png"
            ? file
            : new File(
                [file],
                `screenshot-${Date.now()}.${(file.type.split("/")[1] || "png").replace(/[^a-z0-9]/gi, "")}`,
                { type: file.type || "image/png" },
              );
        files.push(named);
      }
    }
  }
  if (files.length > 0) {
    event.preventDefault();
    void uploadFiles(files);
    return;
  }

  // If user presses Ctrl/Cmd+V outside an input/textarea, immediately send pasted text!
  if (!isEditableElement(event.target)) {
    const pastedText = dt.getData("text/plain");
    if (pastedText && pastedText.trim()) {
      event.preventDefault();
      void sendTextContent(pastedText, false);
    }
  }
}

function onDragEnter(event: DragEvent) {
  if (event.dataTransfer?.types?.includes("Files")) dragDepth.value += 1;
}

function onDragLeave(event: DragEvent) {
  if (event.dataTransfer?.types?.includes("Files")) dragDepth.value = Math.max(0, dragDepth.value - 1);
}

function onDropFiles(event: DragEvent) {
  dragDepth.value = 0;
  const files = event.dataTransfer?.files ? Array.from(event.dataTransfer.files) : [];
  if (files.length > 0) void uploadFiles(files);
}

function markCopiedFeedback(itemId: string) {
  copiedItemId.value = itemId;
  if (copiedResetTimer !== undefined) window.clearTimeout(copiedResetTimer);
  copiedResetTimer = window.setTimeout(() => {
    if (copiedItemId.value === itemId) copiedItemId.value = "";
  }, 1600);
}

async function copyRawText(text: string) {
  const ok = await writeClipboard(text);
  if (ok) message.success("已复制到剪贴板");
  else message.error("复制失败");
}

function handleTextBlockClick(item: ClipboardItem) {
  const selected = window.getSelection?.()?.toString().trim();
  if (selected) return;
  void copyItemText(item);
}

async function copyItemText(item: ClipboardItem) {
  const ok = await writeClipboard(item.content);
  if (ok) {
    markCopiedFeedback(item.id);
  } else {
    message.error("复制失败");
  }
}

async function copyImageToClipboard(item: ClipboardItem) {
  try {
    if (typeof window.ClipboardItem === "undefined" || !navigator.clipboard?.write) {
      message.warning("当前浏览器不支持直接复制图片，请点击下载");
      return;
    }
    const resp = await fetch(clipboardBlobUrl(item.id));
    if (!resp.ok) throw new Error("获取图片失败");
    const blob = await resp.blob();
    let pngBlob = blob;
    if (blob.type !== "image/png") {
      const bitmap = await createImageBitmap(blob);
      try {
        const canvas = document.createElement("canvas");
        canvas.width = bitmap.width;
        canvas.height = bitmap.height;
        const ctx = canvas.getContext("2d");
        ctx?.drawImage(bitmap, 0, 0);
        pngBlob = await new Promise<Blob>((resolve, reject) =>
          canvas.toBlob((b) => (b ? resolve(b) : reject(new Error("PNG 转换失败"))), "image/png"),
        );
      } finally {
        bitmap.close();
      }
    }
    await navigator.clipboard.write([new window.ClipboardItem({ "image/png": pngBlob })]);
    markCopiedFeedback(item.id);
  } catch {
    message.warning("浏览器限制了复制图片，请点击右侧下载原图");
  }
}

function downloadItemBlob(item: ClipboardItem, consume: boolean) {
  const url = clipboardBlobUrl(item.id, { download: true, consume });
  const a = document.createElement("a");
  a.href = url;
  a.download = item.filename || "download";
  document.body.appendChild(a);
  a.click();
  a.remove();
  if (consume) {
    removeItemById(item.id);
    message.info("已开始下载并销毁该阅后即焚文件");
  }
}

async function handleConsumeText(item: ClipboardItem) {
  consumingId.value = item.id;
  try {
    const res = await consumeClipboardTextItem(item.id);
    removeItemById(item.id);
    const revealed = res.item?.content || "";
    burnedRevealedText.value = revealed;
    burnedModalVisible.value = true;
    const copied = await writeClipboard(revealed);
    if (copied) message.success("已提取并自动复制到剪贴板");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "提取失败");
  } finally {
    consumingId.value = "";
  }
}

async function togglePin(item: ClipboardItem) {
  try {
    const res = await updateClipboardItem(item.id, { pinned: !item.pinned });
    if (res.item) upsertItem(res.item);
    message.success(res.item.pinned ? "已置顶（永久保留）" : "已取消置顶");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "操作失败");
  }
}

async function handleDelete(item: ClipboardItem) {
  try {
    await deleteClipboardItem(item.id);
    removeItemById(item.id);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "删除失败");
  }
}

async function handleClearUnpinned() {
  try {
    const res = await clearClipboardItems(true);
    items.value = items.value.filter((i) => i.pinned);
    recalcTotalBytes();
    message.success(`已清空 ${res.removed} 条未置顶内容`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "清空失败");
  }
}

function openQrModal(text: string, title: string) {
  const dataUrl = generateQrSvgDataUrl(text);
  if (!dataUrl) {
    message.warning("内容过长，无法生成二维码");
    return;
  }
  qrModalTitle.value = title;
  qrRawText.value = text;
  qrDataUrl.value = dataUrl;
  qrModalVisible.value = true;
}

function openPageQrModal() {
  openQrModal(window.location.href, "手机扫码打开跨设备剪切板");
}

function openImagePreview(item: ClipboardItem) {
  previewItem.value = item;
  previewModalVisible.value = true;
}

function openDeviceNameModal() {
  deviceLabelDraft.value = deviceLabel.value;
  deviceModalVisible.value = true;
}

function saveDeviceLabel() {
  const cleaned = deviceLabelDraft.value.trim();
  deviceLabel.value = cleaned || detectDefaultDeviceLabel();
  try {
    window.localStorage.setItem(DEVICE_STORAGE_KEY, deviceLabel.value);
  } catch {
    // ignore
  }
  deviceModalVisible.value = false;
  message.success(`当前设备标识：${deviceLabel.value}`);
}

function toggleExpand(id: string) {
  const next = new Set(expandedIds.value);
  if (next.has(id)) next.delete(id);
  else next.add(id);
  expandedIds.value = next;
}

function lineCount(text: string): number {
  return text.split("\n").length;
}

function isShortSnippet(text: string): boolean {
  const t = text.trim();
  return t.length > 0 && t.length <= 36 && !t.includes("\n");
}

function isLongText(text: string): boolean {
  return text.length > 320 || lineCount(text) > 7;
}

function extractSingleUrl(text: string): string | null {
  const trimmed = text.trim();
  return /^https?:\/\/\S+$/i.test(trimmed) ? trimmed : null;
}

function utf8ByteLength(text: string): number {
  return new TextEncoder().encode(text).length;
}

function itemKindLabel(item: ClipboardItem): string {
  if (item.kind === "text") return !item.masked && extractSingleUrl(item.content) ? "链接" : "文本";
  if (item.kind === "image") return "图片";
  return "文件";
}

function fileExtensionBadge(filename: string): string {
  const idx = filename.lastIndexOf(".");
  if (idx <= 0 || idx === filename.length - 1) return "FILE";
  return filename.slice(idx + 1, idx + 6).toUpperCase();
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

function formatRelativeTime(tsMs: number): string {
  const diffSec = Math.max(0, Math.floor((nowTick.value - tsMs) / 1000));
  if (diffSec < 10) return "刚刚";
  if (diffSec < 60) return `${diffSec} 秒前`;
  const diffMin = Math.floor(diffSec / 60);
  if (diffMin < 60) return `${diffMin} 分钟前`;
  const diffHr = Math.floor(diffMin / 60);
  if (diffHr < 24) return `${diffHr} 小时前`;
  return new Date(tsMs).toLocaleDateString();
}

function formatExpiry(item: ClipboardItem): string {
  if (item.pinned || !item.expiresAtMs) return "永久保留";
  const remSec = Math.max(0, Math.floor((item.expiresAtMs - nowTick.value) / 1000));
  if (remSec === 0) return "即将过期";
  if (remSec < 60) return `${remSec} 秒后过期`;
  const remMin = Math.floor(remSec / 60);
  if (remMin < 60) return `${remMin} 分钟后过期`;
  const remHr = Math.floor(remMin / 60);
  if (remHr < 48) return `${remHr} 小时后过期`;
  return `${Math.ceil(remHr / 24)} 天后过期`;
}

onMounted(() => {
  void loadItems();
  connectWebSocket();
  window.addEventListener("paste", handleGlobalPaste);
  clockTimer = window.setInterval(() => {
    nowTick.value = Date.now();
  }, 15000);
});

onBeforeUnmount(() => {
  unmounted = true;
  cleanupWebSocket();
  window.removeEventListener("paste", handleGlobalPaste);
  if (clockTimer !== undefined) window.clearInterval(clockTimer);
  if (copiedResetTimer !== undefined) window.clearTimeout(copiedResetTimer);
});
</script>

<style scoped>
.cb-shell {
  position: relative;
  display: grid;
  gap: 12px;
  min-width: 0;
}

.cb-drop-overlay {
  position: fixed;
  inset: 0;
  z-index: 2500;
  display: grid;
  place-items: center;
  background: rgba(15, 23, 42, 0.44);
  backdrop-filter: blur(4px);
  pointer-events: none;
}

.cb-drop-overlay-inner {
  display: grid;
  justify-items: center;
  gap: 8px;
  padding: 26px 38px;
  border-radius: 16px;
  border: 2px dashed #2563eb;
  background: rgba(255, 255, 255, 0.96);
  color: #16324f;
  box-shadow: 0 24px 60px rgba(15, 23, 42, 0.24);
}

.cb-drop-overlay-inner strong {
  font-size: 16px;
}

.cb-drop-overlay-inner span {
  font-size: 13px;
  color: #64748b;
}

/* Compact Top Bar */
.cb-topbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.cb-topbar-left,
.cb-topbar-right {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.cb-sync-pill {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 3px 10px;
  border-radius: 999px;
  font-size: 12px;
  font-weight: 600;
}

.cb-sync-pill.is-online {
  background: rgba(22, 163, 74, 0.11);
  color: #15803d;
}

.cb-sync-pill.is-offline {
  background: rgba(217, 119, 6, 0.12);
  color: #b45309;
}

.cb-sync-dot {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  background: currentColor;
}

.cb-device-btn {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  padding: 3px 9px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 999px;
  background: rgba(255, 255, 255, 0.85);
  color: #334155;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  transition: 140ms ease;
}

.cb-device-btn:hover {
  border-color: #2563eb;
  color: #1d4ed8;
}

.cb-count-hint {
  font-size: 12px;
  color: #64748b;
}

/* Streamlined Composer */
.cb-composer {
  display: grid;
  gap: 8px;
  padding: 12px 14px 10px;
  border-radius: 13px;
  border: 1px solid #d7e2ec;
  background: rgba(255, 255, 255, 0.96);
  box-shadow: 0 4px 16px rgba(15, 23, 42, 0.04);
  transition: border-color 140ms ease, box-shadow 140ms ease;
}

.cb-composer.is-focused {
  border-color: #3b82f6;
  box-shadow: 0 0 0 3px rgba(59, 130, 246, 0.12);
}

.cb-composer.is-burn-mode {
  border-color: rgba(234, 88, 12, 0.55);
  box-shadow: 0 0 0 3px rgba(234, 88, 12, 0.1);
}

.cb-input {
  width: 100%;
  min-height: 56px;
  max-height: 240px;
  padding: 2px 2px 4px;
  border: 0;
  background: transparent;
  color: #15232e;
  font-size: 14px;
  line-height: 1.55;
  resize: none;
  outline: none;
}

.cb-input::placeholder {
  color: #8a9bad;
}

.cb-progress-track {
  height: 3px;
  border-radius: 999px;
  background: #e2e8f0;
  overflow: hidden;
}

.cb-progress-bar {
  height: 100%;
  background: linear-gradient(90deg, #2563eb, #0ea5e9);
  transition: width 120ms ease;
}

.cb-composer-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
  padding-top: 8px;
  border-top: 1px solid rgba(48, 67, 86, 0.08);
}

.cb-composer-left {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}

.cb-tool-pill,
.cb-burn-pill {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  height: 28px;
  padding: 0 10px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 7px;
  background: #f8fafc;
  color: #334155;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  transition: 140ms ease;
}

.cb-tool-pill:hover:not(:disabled),
.cb-burn-pill:hover {
  border-color: rgba(37, 99, 235, 0.42);
  background: #eff6ff;
  color: #1d4ed8;
}

.cb-tool-pill:disabled {
  opacity: 0.6;
  cursor: wait;
}

.cb-burn-pill.is-active {
  border-color: rgba(234, 88, 12, 0.45);
  background: rgba(255, 237, 213, 0.85);
  color: #c2410c;
}

.cb-bar-divider {
  width: 1px;
  height: 16px;
  background: rgba(48, 67, 86, 0.14);
  margin: 0 2px;
}

.cb-ttl-select {
  width: 96px;
}

.cb-send-btn {
  padding: 0 14px;
}

.cb-send-kbd {
  margin-left: 5px;
  padding: 0 4px;
  border-radius: 4px;
  background: rgba(255, 255, 255, 0.2);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 10.5px;
  font-weight: 600;
}

/* Filter Row */
.cb-filter-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.cb-filter-pills {
  display: flex;
  align-items: center;
  gap: 5px;
  flex-wrap: wrap;
}

.cb-filter-pill {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 4px 11px;
  border: 1px solid transparent;
  border-radius: 999px;
  background: rgba(255, 255, 255, 0.72);
  color: #526577;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
  transition: 130ms ease;
}

.cb-filter-pill:hover {
  background: #ffffff;
  color: #1d4ed8;
}

.cb-filter-pill.is-active {
  background: #2563eb;
  color: #ffffff;
}

.cb-filter-pill em {
  font-style: normal;
  font-size: 11px;
  opacity: 0.75;
}

.cb-search-box {
  width: min(230px, 100%);
}

/* Empty State */
.cb-empty {
  display: grid;
  justify-items: center;
  gap: 8px;
  padding: 44px 20px;
  border-radius: 13px;
  border: 1px dashed #cddae6;
  background: rgba(255, 255, 255, 0.72);
  color: #5b6d7e;
  text-align: center;
}

.cb-empty-icon {
  color: #94a3b8;
}

.cb-empty strong {
  font-size: 15px;
  color: #1e293b;
}

.cb-empty p {
  margin: 0;
  max-width: 440px;
  font-size: 13px;
  line-height: 1.6;
}

/* Feed Cards */
.cb-feed {
  display: grid;
  gap: 10px;
}

.cb-item {
  border-radius: 12px;
  border: 1px solid #dfe7ee;
  background: rgba(255, 255, 255, 0.96);
  box-shadow: 0 2px 8px rgba(15, 23, 42, 0.03);
  transition: border-color 150ms ease, box-shadow 150ms ease, transform 150ms ease;
}

.cb-item:hover {
  border-color: #c2d4e6;
}

.cb-item.is-pinned {
  border-color: rgba(217, 119, 6, 0.4);
  background: linear-gradient(180deg, rgba(255, 251, 235, 0.5) 0%, rgba(255, 255, 255, 0.98) 44px);
}

.cb-item.is-burn {
  border-color: rgba(234, 88, 12, 0.36);
}

.cb-item.is-copied {
  border-color: #16a34a;
  box-shadow: 0 0 0 3px rgba(22, 163, 74, 0.14);
}

.cb-item-main {
  display: grid;
  gap: 8px;
  padding: 12px 14px 10px;
}

/* Text / URL / Short Snippet */
.cb-text-wrap {
  display: grid;
  gap: 6px;
}

.cb-url-row {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 8px 11px;
  border-radius: 8px;
  background: #f0f7ff;
  color: #1d4ed8;
  font-size: 13.5px;
  font-weight: 500;
  word-break: break-all;
  cursor: pointer;
}

.cb-url-row:hover {
  background: #e5f1ff;
}

.cb-url-icon {
  flex: 0 0 auto;
}

.cb-short-text {
  padding: 8px 12px;
  border-radius: 8px;
  background: #f6f9fc;
  color: #111f2b;
  font-family: "SFMono-Regular", ui-monospace, Menlo, Consolas, monospace;
  font-size: 17px;
  font-weight: 700;
  letter-spacing: 0.02em;
  word-break: break-all;
  cursor: pointer;
}

.cb-short-text:hover {
  background: #edf4fa;
}

.cb-text-block {
  margin: 0;
  padding: 9px 11px;
  border-radius: 8px;
  background: #f6f9fc;
  color: #15232e;
  font-family: "SFMono-Regular", ui-monospace, Menlo, Consolas, monospace;
  font-size: 13px;
  line-height: 1.58;
  white-space: pre-wrap;
  word-break: break-word;
  cursor: pointer;
}

.cb-text-block:hover {
  background: #eef4fa;
}

.cb-text-block.is-collapsed {
  max-height: 154px;
  overflow: hidden;
  mask-image: linear-gradient(180deg, #000 72%, transparent);
  -webkit-mask-image: linear-gradient(180deg, #000 72%, transparent);
}

.cb-expand-link {
  justify-self: start;
  padding: 0;
  border: 0;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.cb-expand-link:hover {
  text-decoration: underline;
}

/* Burn-after-read Panel */
.cb-burn-panel {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  flex-wrap: wrap;
  padding: 10px 12px;
  border-radius: 9px;
  border: 1px dashed rgba(234, 88, 12, 0.4);
  background: rgba(255, 247, 237, 0.85);
}

.cb-burn-lead {
  display: flex;
  align-items: center;
  gap: 10px;
  min-width: 0;
}

.cb-burn-badge-icon {
  width: 34px;
  height: 34px;
  display: grid;
  place-items: center;
  flex: 0 0 auto;
  border-radius: 9px;
  background: rgba(234, 88, 12, 0.14);
  color: #ea580c;
}

.cb-burn-text strong {
  display: block;
  font-size: 13.5px;
  color: #9a3412;
  word-break: break-all;
}

.cb-burn-text small {
  display: block;
  font-size: 12px;
  color: #c2410c;
  opacity: 0.85;
}

/* Image & File */
.cb-image-row {
  display: flex;
  align-items: center;
  gap: 12px;
  flex-wrap: wrap;
}

.cb-thumb-btn {
  padding: 0;
  border: 1px solid #dbe4ee;
  border-radius: 9px;
  overflow: hidden;
  background: #f8fafc;
  cursor: zoom-in;
  max-width: 220px;
  max-height: 148px;
}

.cb-thumb-img {
  display: block;
  max-width: 220px;
  max-height: 148px;
  object-fit: contain;
}

.cb-file-row {
  display: flex;
  align-items: center;
  gap: 11px;
  padding: 9px 11px;
  border-radius: 9px;
  background: #f6f9fc;
  cursor: pointer;
  transition: background 130ms ease;
}

.cb-file-row:hover {
  background: #ecf3fa;
}

.cb-ext-badge {
  min-width: 42px;
  height: 34px;
  padding: 0 7px;
  display: inline-grid;
  place-items: center;
  flex: 0 0 auto;
  border-radius: 8px;
  background: #2563eb;
  color: #ffffff;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 10.5px;
  font-weight: 700;
}

.cb-file-info {
  min-width: 0;
  display: grid;
  gap: 2px;
}

.cb-file-info strong {
  font-size: 13.5px;
  color: #172632;
  word-break: break-all;
}

.cb-file-info small {
  font-size: 12px;
  color: #64748b;
}

/* Footer Meta + Ergonomic Action Bar */
.cb-item-footer {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
  padding-top: 2px;
}

.cb-item-meta {
  display: flex;
  align-items: center;
  gap: 5px;
  flex-wrap: wrap;
  font-size: 11.5px;
  color: #748596;
}

.cb-meta-sep {
  opacity: 0.45;
}

.cb-pill {
  padding: 0 6px;
  border-radius: 4px;
  font-size: 10.5px;
  font-weight: 700;
  line-height: 1.65;
}

.cb-pill--new {
  background: rgba(37, 99, 235, 0.12);
  color: #1d4ed8;
}

.cb-pill--pin {
  background: rgba(217, 119, 6, 0.14);
  color: #b45309;
}

.cb-pill--burn {
  background: rgba(234, 88, 12, 0.13);
  color: #c2410c;
}

.cb-item-actions {
  display: flex;
  align-items: center;
  gap: 4px;
}

.cb-act-primary {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  height: 27px;
  padding: 0 10px;
  border: 1px solid rgba(37, 99, 235, 0.24);
  border-radius: 7px;
  background: rgba(37, 99, 235, 0.08);
  color: #1d4ed8;
  font-size: 12px;
  font-weight: 700;
  cursor: pointer;
  transition: 140ms ease;
}

.cb-act-primary:hover {
  background: #2563eb;
  border-color: #2563eb;
  color: #ffffff;
}

.cb-act-primary.is-done {
  border-color: #16a34a;
  background: #16a34a;
  color: #ffffff;
}

.cb-act-icon {
  width: 27px;
  height: 27px;
  padding: 0;
  display: inline-grid;
  place-items: center;
  border: 1px solid transparent;
  border-radius: 7px;
  background: transparent;
  color: #64748b;
  text-decoration: none;
  cursor: pointer;
  transition: 130ms ease;
}

.cb-act-icon:hover {
  background: #eef3f8;
  color: #1e293b;
}

.cb-act-icon.is-pinned {
  color: #d97706;
}

.cb-act-icon.is-danger:hover {
  background: rgba(239, 68, 68, 0.1);
  color: #dc2626;
}

.cb-act-gap {
  width: 6px;
}

/* Feed list transition */
.cb-feed-enter-active,
.cb-feed-leave-active {
  transition: opacity 160ms ease, transform 160ms ease;
}

.cb-feed-enter-from {
  opacity: 0;
  transform: translateY(-6px);
}

.cb-feed-leave-to {
  opacity: 0;
  transform: scale(0.98);
}

/* Modals */
.cb-qr-modal,
.cb-device-modal {
  width: min(380px, 92vw);
}

.cb-burned-modal {
  width: min(560px, 94vw);
}

.cb-preview-modal {
  width: min(860px, 95vw);
}

.cb-qr-body {
  display: grid;
  justify-items: center;
  gap: 12px;
}

.cb-qr-img {
  width: 220px;
  height: 220px;
  border-radius: 10px;
  border: 1px solid #e2e8f0;
}

.cb-qr-text {
  margin: 0;
  max-width: 100%;
  font-size: 12px;
  color: #475569;
  word-break: break-all;
  text-align: center;
}

.cb-burned-content,
.cb-preview-body,
.cb-device-form {
  display: grid;
  gap: 12px;
}

.cb-burned-footer,
.cb-device-actions,
.cb-preview-actions {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 8px;
}

.cb-burned-footer {
  justify-content: space-between;
  flex-wrap: wrap;
}

.cb-preview-img {
  max-width: 100%;
  max-height: 70dvh;
  margin: 0 auto;
  border-radius: 8px;
  object-fit: contain;
}

@media (max-width: 640px) {
  .cb-bar-divider,
  .cb-send-kbd {
    display: none;
  }

  .cb-composer-bar {
    gap: 8px;
  }

  .cb-send-btn {
    width: 100%;
  }

  .cb-search-box {
    width: 100%;
  }

  .cb-act-primary {
    min-height: 36px;
    height: 36px;
    padding: 0 12px;
  }

  .cb-act-icon {
    width: 36px;
    height: 36px;
  }
}
</style>
