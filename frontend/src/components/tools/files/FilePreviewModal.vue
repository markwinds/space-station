<template>
  <n-modal
    :show="show"
    preset="card"
    class="file-preview-modal"
    :bordered="false"
    :closable="false"
    :mask-closable="false"
    @mask-click="requestClose"
  >
    <template #header>
      <div class="preview-header">
        <div class="preview-title-group">
          <strong class="preview-name" :title="item?.path">{{ item?.name ?? "" }}</strong>
          <small class="preview-meta">
            {{ item ? formatSize(item.size) : "" }}
            <template v-if="item?.modifiedAt"> · {{ formatTime(item.modifiedAt) }}</template>
            <template v-if="editing && isDirty"> · 未保存</template>
          </small>
        </div>

        <div class="preview-actions">
          <div v-if="canPrev || canNext" class="preview-nav-group">
            <button type="button" class="preview-btn icon" :disabled="!canPrev" title="上一个文件 (←)" @click="emitNavigate(-1)">
              <n-icon size="16"><ChevronBackOutline /></n-icon>
            </button>
            <button type="button" class="preview-btn icon" :disabled="!canNext" title="下一个文件 (→)" @click="emitNavigate(1)">
              <n-icon size="16"><ChevronForwardOutline /></n-icon>
            </button>
          </div>

          <template v-if="previewKind === 'image'">
            <button type="button" class="preview-btn" title="缩小" @click="zoom = Math.max(25, zoom - 25)">−</button>
            <button type="button" class="preview-btn" title="重置缩放" @click="zoom = 100">{{ zoom }}%</button>
            <button type="button" class="preview-btn" title="放大" @click="zoom = Math.min(400, zoom + 25)">＋</button>
          </template>

          <template v-if="previewKind === 'text' && !loading && !error && !textBinary">
            <button
              v-if="!editing"
              type="button"
              class="preview-btn"
              title="切换自动换行"
              :class="{ active: wordWrap }"
              @click="wordWrap = !wordWrap"
            >
              换行
            </button>
            <button v-if="!editing" type="button" class="preview-btn" title="复制全文" @click="copyText">
              复制
            </button>
            <button
              v-if="!editing && !textTruncated"
              type="button"
              class="preview-btn primary"
              @click="startEditing"
            >
              编辑
            </button>
            <template v-if="editing">
              <button type="button" class="preview-btn" :disabled="saving" @click="cancelEditing">取消编辑</button>
              <button type="button" class="preview-btn primary" :disabled="saving || !isDirty" @click="saveText">
                {{ saving ? "保存中…" : "保存" }}
              </button>
            </template>
          </template>

          <button type="button" class="preview-btn" title="用系统默认应用打开" @click="item && emit('open-system', item)">
            系统打开
          </button>
          <button type="button" class="preview-btn" title="下载" @click="item && emit('download', item)">
            下载
          </button>
          <button type="button" class="preview-btn icon" title="关闭 (Esc)" @click="requestClose">
            <n-icon size="18"><CloseOutline /></n-icon>
          </button>
        </div>
      </div>
    </template>

    <div class="preview-body">
      <div v-if="loading" class="preview-center">
        <n-spin size="medium" />
        <span>正在加载预览…</span>
      </div>

      <div v-else-if="error" class="preview-center error">
        <n-icon size="32"><AlertCircleOutline /></n-icon>
        <strong>无法预览此文件</strong>
        <span>{{ error }}</span>
      </div>

      <div v-else-if="previewKind === 'image' && item" class="preview-image-stage" @dblclick="zoom = zoom === 100 ? 200 : 100">
        <img
          :src="previewUrl"
          :alt="item.name"
          :style="imageZoomStyle"
          @load="onImageLoad"
        />
      </div>

      <div v-else-if="previewKind === 'video' && item" class="preview-media-stage">
        <video :key="item.path" :src="previewUrl" controls playsinline />
      </div>

      <div v-else-if="previewKind === 'audio' && item" class="preview-audio-stage">
        <div class="preview-audio-card">
          <n-icon size="42"><MusicalNotesOutline /></n-icon>
          <strong>{{ item.name }}</strong>
          <small>{{ formatSize(item.size) }}</small>
          <audio :key="item.path" :src="previewUrl" controls />
        </div>
      </div>

      <iframe v-else-if="previewKind === 'pdf' && item" :key="item.path" class="preview-pdf-frame" :src="previewUrl" />

      <div v-else-if="textBinary && item" class="preview-center">
        <n-icon size="36"><DocumentOutline /></n-icon>
        <strong>二进制文件不支持文本预览</strong>
        <span>{{ item.name }} · {{ formatSize(item.size) }}</span>
        <div class="preview-binary-actions">
          <n-button size="small" secondary @click="emit('open-system', item)">用系统应用打开</n-button>
          <n-button size="small" type="primary" @click="emit('download', item)">下载文件</n-button>
        </div>
      </div>

      <div v-else class="preview-text-stage">
        <div v-if="textTruncated" class="preview-truncated-banner">
          文件较大，当前仅显示前 2 MB 内容（只读预览）。
        </div>
        <textarea
          v-if="editing"
          ref="editorRef"
          v-model="draftContent"
          class="preview-textarea"
          spellcheck="false"
        />
        <div v-else class="preview-code-scroll" :class="{ wrap: wordWrap }">
          <pre class="preview-code"><code>{{ originalContent }}</code></pre>
        </div>
      </div>
    </div>
  </n-modal>
</template>

<script setup lang="ts">
import {
  AlertCircleOutline,
  ChevronBackOutline,
  ChevronForwardOutline,
  CloseOutline,
  DocumentOutline,
  MusicalNotesOutline,
} from "@vicons/ionicons5";
import { NButton, NIcon, NModal, NSpin, useDialog, useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { localFilePreviewUrl, readLocalFileContent, writeLocalFileContent, type LocalFileItem } from "@/api";
import { appLocale } from "@/i18n";
import { writeClipboard } from "@/utils/clipboard";

const props = defineProps<{
  show: boolean;
  item: LocalFileItem | null;
  canPrev: boolean;
  canNext: boolean;
}>();

const emit = defineEmits<{
  (e: "update:show", value: boolean): void;
  (e: "saved", payload: { path: string; size: number; modifiedAt: number }): void;
  (e: "navigate", offset: -1 | 1): void;
  (e: "download", item: LocalFileItem): void;
  (e: "open-system", item: LocalFileItem): void;
}>();

const message = useMessage();
const dialog = useDialog();

const loading = ref(false);
const error = ref("");
const zoom = ref(100);
const imageNaturalWidth = ref(0);
const wordWrap = ref(true);
const originalContent = ref("");
const draftContent = ref("");
const textBinary = ref(false);
const textTruncated = ref(false);
const editing = ref(false);
const saving = ref(false);
const editorRef = ref<HTMLTextAreaElement | null>(null);
let loadSeq = 0;

const IMAGE_EXTS = new Set(["png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "ico", "avif"]);
const VIDEO_EXTS = new Set(["mp4", "webm", "mov", "m4v", "ogv"]);
const AUDIO_EXTS = new Set(["mp3", "wav", "ogg", "m4a", "flac", "aac"]);

const extension = computed(() => {
  const name = props.item?.name ?? "";
  const dot = name.lastIndexOf(".");
  return dot > 0 ? name.slice(dot + 1).toLowerCase() : "";
});

const previewKind = computed<"image" | "video" | "audio" | "pdf" | "text">(() => {
  const ext = extension.value;
  if (IMAGE_EXTS.has(ext)) return "image";
  if (VIDEO_EXTS.has(ext)) return "video";
  if (AUDIO_EXTS.has(ext)) return "audio";
  if (ext === "pdf") return "pdf";
  return "text";
});

const previewUrl = computed(() => (props.item ? localFilePreviewUrl(props.item.path) : ""));
const isDirty = computed(() => editing.value && draftContent.value !== originalContent.value);
const imageZoomStyle = computed(() => {
  if (zoom.value === 100) return undefined;
  if (imageNaturalWidth.value > 0) {
    return {
      width: `${Math.max(40, Math.round((imageNaturalWidth.value * zoom.value) / 100))}px`,
      maxWidth: "none",
      maxHeight: "none",
    };
  }
  return {
    transform: `scale(${zoom.value / 100})`,
    transformOrigin: "center center",
    maxWidth: "none",
    maxHeight: "none",
  };
});

function onImageLoad(event: Event) {
  const img = event.target as HTMLImageElement | null;
  imageNaturalWidth.value = img?.naturalWidth ?? 0;
}

async function loadPreview() {
  const item = props.item;
  zoom.value = 100;
  imageNaturalWidth.value = 0;
  editing.value = false;
  error.value = "";
  textBinary.value = false;
  textTruncated.value = false;
  originalContent.value = "";
  draftContent.value = "";
  if (!props.show || !item || previewKind.value !== "text") {
    loading.value = false;
    return;
  }
  const seq = ++loadSeq;
  loading.value = true;
  try {
    const res = await readLocalFileContent(item.path);
    if (seq !== loadSeq) return;
    textBinary.value = res.binary;
    textTruncated.value = res.truncated;
    originalContent.value = res.content;
    draftContent.value = res.content;
  } catch (err) {
    if (seq !== loadSeq) return;
    error.value = err instanceof Error ? err.message : "读取文件失败";
  } finally {
    if (seq === loadSeq) loading.value = false;
  }
}

watch(
  () => [props.show, props.item?.path],
  () => {
    void loadPreview();
  },
  { immediate: true },
);

function startEditing() {
  draftContent.value = originalContent.value;
  editing.value = true;
  void nextTick(() => editorRef.value?.focus());
}

function cancelEditing() {
  if (isDirty.value) {
    dialog.warning({
      title: "放弃未保存的修改",
      content: "当前文本修改尚未保存，确定放弃吗？",
      positiveText: "放弃修改",
      negativeText: "继续编辑",
      onPositiveClick: () => {
        draftContent.value = originalContent.value;
        editing.value = false;
      },
    });
    return;
  }
  editing.value = false;
}

async function saveText() {
  if (!props.item || saving.value) return;
  saving.value = true;
  try {
    const result = await writeLocalFileContent(props.item.path, draftContent.value);
    originalContent.value = draftContent.value;
    editing.value = false;
    message.success("文件已保存");
    emit("saved", { path: props.item.path, size: result.size, modifiedAt: result.modifiedAt });
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存文件失败");
  } finally {
    saving.value = false;
  }
}

async function copyText() {
  if (await writeClipboard(originalContent.value)) {
    message.success("已复制文件内容");
  } else {
    message.error("无法写入剪贴板");
  }
}

function confirmDiscardIfDirty(onProceed: () => void) {
  if (!isDirty.value) {
    onProceed();
    return;
  }
  dialog.warning({
    title: "有未保存的修改",
    content: "离开前尚未保存文本修改，确定不保存直接离开吗？",
    positiveText: "不保存离开",
    negativeText: "继续编辑",
    onPositiveClick: () => {
      editing.value = false;
      onProceed();
    },
  });
}

function requestClose() {
  confirmDiscardIfDirty(() => emit("update:show", false));
}

function emitNavigate(offset: -1 | 1) {
  if (offset < 0 && !props.canPrev) return;
  if (offset > 0 && !props.canNext) return;
  confirmDiscardIfDirty(() => emit("navigate", offset));
}

function handleKeydown(event: KeyboardEvent) {
  if (!props.show) return;
  if (document.querySelector(".n-dialog")) return;
  if (editing.value) {
    if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === "s") {
      event.preventDefault();
      event.stopPropagation();
      if (isDirty.value) void saveText();
    } else if (event.key === "Escape") {
      event.preventDefault();
      event.stopPropagation();
      cancelEditing();
    }
    return;
  }
  if (event.key === "Escape") {
    event.preventDefault();
    event.stopPropagation();
    requestClose();
  } else if (event.key === " ") {
    const target = event.target as HTMLElement | null;
    const isInteractive = Boolean(
      target &&
      (["VIDEO", "AUDIO", "BUTTON", "INPUT", "TEXTAREA", "SELECT", "A"].includes(target.tagName) ||
        target.isContentEditable ||
        target.closest("video, audio, button, input, textarea, select, a")),
    );
    if (isInteractive || previewKind.value === "video" || previewKind.value === "audio") return;
    event.preventDefault();
    event.stopPropagation();
    requestClose();
  } else if (event.key === "ArrowLeft" && props.canPrev) {
    event.preventDefault();
    event.stopPropagation();
    emitNavigate(-1);
  } else if (event.key === "ArrowRight" && props.canNext) {
    event.preventDefault();
    event.stopPropagation();
    emitNavigate(1);
  }
}

onMounted(() => window.addEventListener("keydown", handleKeydown, true));
onBeforeUnmount(() => window.removeEventListener("keydown", handleKeydown, true));

function formatSize(size: number) {
  if (!size) return "0 B";
  const units = ["B", "KB", "MB", "GB", "TB"];
  const unit = Math.min(Math.floor(Math.log(size) / Math.log(1024)), units.length - 1);
  return `${(size / 1024 ** unit).toLocaleString(undefined, { maximumFractionDigits: unit ? 1 : 0 })} ${units[unit]}`;
}

function formatTime(timestamp: number) {
  return timestamp
    ? new Intl.DateTimeFormat(appLocale.value, { year: "2-digit", month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit" }).format(timestamp)
    : "";
}
</script>

<style scoped>
:global(.file-preview-modal) {
  width: min(980px, 94vw) !important;
  height: min(84dvh, 760px);
  display: flex;
  flex-direction: column;
}

:global(.file-preview-modal .n-card-header) {
  padding: 12px 16px !important;
  border-bottom: 1px solid #e5ecf1;
}

:global(.file-preview-modal .n-card__content) {
  flex: 1;
  min-height: 0;
  padding: 0 !important;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.preview-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  min-width: 0;
}

.preview-title-group {
  min-width: 0;
  flex: 1;
  display: grid;
  gap: 2px;
}

.preview-name {
  font-size: 14px;
  font-weight: 700;
  color: #16242f;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.preview-meta {
  font-size: 11px;
  color: #778793;
}

.preview-actions {
  display: flex;
  align-items: center;
  gap: 6px;
  flex: 0 0 auto;
  flex-wrap: wrap;
}

.preview-nav-group {
  display: inline-flex;
  gap: 2px;
  margin-right: 4px;
}

.preview-btn {
  height: 28px;
  padding: 0 9px;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 4px;
  border: 1px solid #d5e0e8;
  border-radius: 6px;
  background: #f8fafc;
  color: #324654;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.preview-btn.icon {
  width: 28px;
  padding: 0;
}

.preview-btn:hover:not(:disabled) {
  background: #eaf1f6;
  color: #152530;
}

.preview-btn:disabled {
  opacity: 0.4;
  cursor: default;
}

.preview-btn.active {
  border-color: #9dc6df;
  background: #e3f0f8;
  color: #1a547a;
}

.preview-btn.primary {
  border-color: #2d6ea3;
  background: #2d6ea3;
  color: #ffffff;
}

.preview-btn.primary:hover:not(:disabled) {
  background: #245b88;
  color: #ffffff;
}

.preview-body {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  background: #f5f7f9;
  overflow: hidden;
}

.preview-center {
  flex: 1;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 10px;
  padding: 24px;
  color: #6b7b86;
  text-align: center;
}

.preview-center.error {
  color: #b44b4b;
}

.preview-binary-actions {
  margin-top: 6px;
  display: flex;
  gap: 8px;
}

.preview-image-stage {
  flex: 1;
  min-height: 0;
  overflow: auto;
  display: grid;
  place-items: center;
  padding: 20px;
  background-image:
    linear-gradient(45deg, #eaeef2 25%, transparent 25%),
    linear-gradient(-45deg, #eaeef2 25%, transparent 25%),
    linear-gradient(45deg, transparent 75%, #eaeef2 75%),
    linear-gradient(-45deg, transparent 75%, #eaeef2 75%);
  background-size: 18px 18px;
  background-position: 0 0, 0 9px, 9px -9px, -9px 0;
}

.preview-image-stage img {
  max-width: 100%;
  max-height: 100%;
  object-fit: contain;
  border-radius: 6px;
  box-shadow: 0 8px 28px rgba(15, 23, 42, 0.14);
}

.preview-media-stage {
  flex: 1;
  min-height: 0;
  display: grid;
  place-items: center;
  padding: 16px;
  background: #10161c;
}

.preview-media-stage video {
  max-width: 100%;
  max-height: 100%;
  border-radius: 6px;
}

.preview-audio-stage {
  flex: 1;
  display: grid;
  place-items: center;
  padding: 24px;
}

.preview-audio-card {
  width: min(440px, 100%);
  padding: 28px 24px;
  border-radius: 12px;
  border: 1px solid #dfe7ed;
  background: #ffffff;
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 10px;
  color: #2d6ea3;
  box-shadow: 0 10px 30px rgba(20, 35, 48, 0.08);
}

.preview-audio-card strong {
  color: #16242f;
  font-size: 14px;
  word-break: break-all;
  text-align: center;
}

.preview-audio-card small {
  color: #7c8c97;
  font-size: 12px;
}

.preview-audio-card audio {
  width: 100%;
  margin-top: 8px;
}

.preview-pdf-frame {
  flex: 1;
  width: 100%;
  height: 100%;
  border: 0;
  background: #ffffff;
}

.preview-text-stage {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  background: #ffffff;
}

.preview-truncated-banner {
  padding: 6px 14px;
  background: #fef6e4;
  border-bottom: 1px solid #f2dfa8;
  color: #8f6216;
  font-size: 12px;
  font-weight: 600;
}

.preview-code-scroll {
  flex: 1;
  min-height: 0;
  overflow: auto;
  padding: 14px 16px;
}

.preview-code {
  margin: 0;
  font-family: "SFMono-Regular", Consolas, "Liberation Mono", Menlo, monospace;
  font-size: 12.5px;
  line-height: 1.65;
  color: #1e2d38;
  white-space: pre;
}

.preview-code-scroll.wrap .preview-code {
  white-space: pre-wrap;
  word-break: break-word;
}

.preview-textarea {
  flex: 1;
  min-height: 0;
  width: 100%;
  padding: 14px 16px;
  border: 0;
  outline: none;
  resize: none;
  background: #fbfcfd;
  color: #16242f;
  font-family: "SFMono-Regular", Consolas, "Liberation Mono", Menlo, monospace;
  font-size: 12.5px;
  line-height: 1.65;
  box-sizing: border-box;
}

@media (max-width: 720px) {
  :global(.file-preview-modal) {
    width: 96vw !important;
    height: 88dvh;
  }

  .preview-header {
    flex-direction: column;
    align-items: stretch;
    gap: 8px;
  }

  .preview-actions {
    justify-content: flex-end;
  }
}
</style>
