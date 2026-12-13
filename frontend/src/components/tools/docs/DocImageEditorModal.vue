<template>
  <Teleport to="body">
    <div v-if="show" class="doc-img-workspace-overlay" role="dialog" aria-modal="true" aria-label="图片标注编辑">
      <ImageAnnotationEditor
        ref="editorRef"
        title="图片标注编辑"
        empty-subtitle="文档图片全屏工作区"
        default-tool="arrow"
        :active="show && !leaveConfirmOpen"
        @status-change="documentStatus = $event"
        @save-shortcut="saveImage"
        @escape-idle="requestClose"
      >
        <template #brand>
          <button type="button" class="doc-img-back-btn" :disabled="saving" title="返回文档 (Esc)" @click="requestClose">
            <n-icon><ChevronBackOutline /></n-icon>
            <span>返回文档</span>
          </button>
          <div class="doc-img-brand-meta">
            <strong>图片标注编辑</strong>
            <small>{{ documentStatus }}</small>
          </div>
        </template>

        <template #export-actions="{ canReset, copyImage, resetToOriginal }">
          <button type="button" :disabled="!canReset || saving" title="还原为打开前的原图" @click="resetToOriginal()">
            <n-icon><RefreshOutline /></n-icon>
            <span>还原原图</span>
          </button>
          <button type="button" :disabled="saving" title="复制图片到剪贴板" @click="copyImage()">
            <n-icon><CopyOutline /></n-icon>
            <span>复制</span>
          </button>
          <button
            class="primary-action"
            type="button"
            :disabled="saving || !loaded"
            title="保存并回写到文档 (⌘/Ctrl+S)"
            @click="saveImage"
          >
            <n-icon><CheckmarkOutline /></n-icon>
            <span>{{ saving ? "保存中…" : "保存并返回" }}</span>
          </button>
        </template>

        <template #empty>
          <div class="doc-img-empty-state">
            <div v-if="loading" class="doc-img-state-card">
              <strong>正在加载图片…</strong>
              <p>正在准备全屏标注画布</p>
            </div>
            <div v-else-if="loadError" class="doc-img-state-card is-error">
              <strong>图片加载失败</strong>
              <p>{{ loadError }}</p>
              <div class="doc-img-state-actions">
                <button type="button" @click="loadImage">重试</button>
                <button type="button" @click="forceClose">返回文档</button>
              </div>
            </div>
          </div>
        </template>
      </ImageAnnotationEditor>
    </div>
  </Teleport>

  <n-modal
    v-model:show="leaveConfirmOpen"
    preset="card"
    title="有未保存的图片修改"
    style="width: min(420px, 92vw)"
    :mask-closable="false"
  >
    <p class="doc-img-leave-text">
      当前图片有尚未保存的标注或裁剪改动，返回文档前是否保存？
    </p>
    <template #footer>
      <div class="doc-img-leave-actions">
        <n-button size="small" @click="leaveConfirmOpen = false">继续编辑</n-button>
        <n-button size="small" type="error" secondary @click="discardAndClose">不保存返回</n-button>
        <n-button size="small" type="primary" :loading="saving" @click="saveAndCloseFromConfirm">保存并返回</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { CheckmarkOutline, ChevronBackOutline, CopyOutline, RefreshOutline } from "@vicons/ionicons5";
import { NButton, NIcon, NModal, useMessage } from "naive-ui";
import { nextTick, ref, watch } from "vue";
import { updateDocAsset, uploadDocAsset } from "@/api";
import ImageAnnotationEditor from "@/components/image/ImageAnnotationEditor.vue";
import { withCacheBust } from "./docEditorTypes";

const props = defineProps<{
  show: boolean;
  imageUrl: string;
  existingFilename?: string;
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  saved: [payload: { filename: string; url: string }];
}>();

const message = useMessage();
const editorRef = ref<InstanceType<typeof ImageAnnotationEditor> | null>(null);
const documentStatus = ref("文档图片全屏工作区");
const loading = ref(false);
const loaded = ref(false);
const loadError = ref("");
const saving = ref(false);
const leaveConfirmOpen = ref(false);

async function loadImage() {
  if (!props.imageUrl) return;
  loading.value = true;
  loaded.value = false;
  loadError.value = "";
  leaveConfirmOpen.value = false;
  await nextTick();
  editorRef.value?.clearImage();
  try {
    await editorRef.value?.loadFromUrl(withCacheBust(props.imageUrl), true);
    loaded.value = true;
  } catch (error) {
    loadError.value = error instanceof Error ? error.message : "图片加载失败";
  } finally {
    loading.value = false;
  }
}

function forceClose() {
  leaveConfirmOpen.value = false;
  emit("update:show", false);
}

function requestClose() {
  if (saving.value) return;
  const dirty = Boolean(editorRef.value?.isDirty);
  if (!dirty) {
    forceClose();
    return;
  }
  leaveConfirmOpen.value = true;
}

function discardAndClose() {
  forceClose();
}

async function saveAndCloseFromConfirm() {
  leaveConfirmOpen.value = false;
  await saveImage();
}

async function saveImage() {
  if (!editorRef.value || !loaded.value || saving.value) return;
  saving.value = true;
  try {
    const blob = await editorRef.value.exportBlob();
    const canOverwritePng = Boolean(props.existingFilename && /\.png$/i.test(props.existingFilename));
    if (canOverwritePng && props.existingFilename) {
      const updated = await updateDocAsset(props.existingFilename, blob);
      emit("saved", { filename: updated.filename, url: withCacheBust(updated.url) });
    } else {
      const created = await uploadDocAsset("png", blob);
      emit("saved", { filename: created.filename, url: withCacheBust(created.url) });
    }
    message.success("图片已保存");
    forceClose();
  } catch (error) {
    message.error(error instanceof Error ? error.message : "图片保存失败");
  } finally {
    saving.value = false;
  }
}

watch(
  () => props.show,
  (visible) => {
    if (visible) {
      void loadImage();
    } else {
      loaded.value = false;
      loadError.value = "";
      leaveConfirmOpen.value = false;
      editorRef.value?.clearImage();
    }
  },
);
</script>

<style scoped>
.doc-img-workspace-overlay {
  position: fixed;
  inset: 0;
  z-index: 1500;
  width: 100vw;
  height: 100dvh;
  padding-top: env(safe-area-inset-top, 0px);
  padding-bottom: env(safe-area-inset-bottom, 0px);
  background: #ffffff;
  box-sizing: border-box;
}

@media (display-mode: standalone) {
  .doc-img-workspace-overlay {
    padding-top: 0;
  }

  .doc-img-workspace-overlay :deep(.shot-toolbar) {
    z-index: 1505;
  }
}

:global(html.is-pwa-standalone) .doc-img-workspace-overlay {
  padding-top: 0;
}

:global(html.is-pwa-standalone) .doc-img-workspace-overlay :deep(.shot-toolbar) {
  z-index: 1505;
}

.doc-img-back-btn {
  flex: 0 0 auto;
}

.doc-img-brand-meta {
  min-width: 0;
  display: grid;
  gap: 1px;
}

.doc-img-brand-meta strong {
  font-size: 14px;
}

.doc-img-brand-meta small {
  overflow: hidden;
  color: #73818b;
  font-size: 10px;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.doc-img-empty-state {
  flex: 1 1 auto;
  display: grid;
  place-items: center;
  padding: 24px;
}

.doc-img-state-card {
  width: min(420px, 92vw);
  padding: 28px 24px;
  display: grid;
  justify-items: center;
  gap: 10px;
  text-align: center;
  border: 1px solid rgba(34, 53, 67, 0.14);
  border-radius: 12px;
  background: #ffffff;
  box-shadow: 0 12px 32px rgba(24, 39, 51, 0.08);
}

.doc-img-state-card strong {
  font-size: 16px;
  color: #172632;
}

.doc-img-state-card.is-error strong {
  color: #c53030;
}

.doc-img-state-card p {
  margin: 0;
  color: #5b6d7a;
  font-size: 13px;
  line-height: 1.6;
}

.doc-img-state-actions {
  margin-top: 6px;
  display: flex;
  gap: 8px;
}

.doc-img-leave-text {
  margin: 0;
  color: #465a69;
  font-size: 13px;
  line-height: 1.6;
}

.doc-img-leave-actions {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

@media (max-width: 1050px) {
  .doc-img-brand-meta {
    display: none;
  }
}
</style>
