<template>
  <Teleport to="body">
    <div v-if="show" class="drawio-workspace-overlay" role="dialog" aria-modal="true" aria-label="Draw.io 图表编辑器">
      <header class="drawio-workspace-header">
        <div class="drawio-header-left">
          <button type="button" class="drawio-back-btn" :disabled="saving" @click="handleCloseRequest">
            <n-icon><ChevronBackOutline /></n-icon>
            <span>返回文档</span>
          </button>
          <strong class="drawio-title">{{ existingFilename ? "编辑 Draw.io 图表" : "新建 Draw.io 图表" }}</strong>
          <span class="drawio-offline-tag">离线引擎</span>
          <span v-if="dirty" class="drawio-dirty-tag">未保存</span>
        </div>
        <div class="drawio-header-actions">
          <n-button size="small" secondary :loading="saving && !closeAfterSave" :disabled="!ready || saving" @click="triggerSave(false)">
            仅保存
          </n-button>
          <n-button size="small" type="primary" :loading="saving && closeAfterSave" :disabled="!ready || saving" @click="triggerSave(true)">
            保存并返回
          </n-button>
        </div>
      </header>

      <div class="drawio-stage">
        <div v-if="!ready" class="drawio-loading">正在加载离线 Draw.io 编辑器…</div>
        <iframe
          ref="iframeRef"
          class="drawio-iframe"
          :src="drawioUrl"
          title="Draw.io 离线图表编辑器"
        />
      </div>
    </div>
  </Teleport>

  <n-modal
    v-model:show="leaveConfirmOpen"
    preset="card"
    title="有未保存的图表修改"
    style="width: min(420px, 92vw)"
    :mask-closable="false"
  >
    <p class="drawio-leave-text">
      当前 Draw.io 图表有尚未保存的改动，返回文档前是否保存？
    </p>
    <template #footer>
      <div class="drawio-leave-actions">
        <n-button size="small" @click="leaveConfirmOpen = false">继续编辑</n-button>
        <n-button size="small" type="error" secondary @click="discardAndClose">不保存返回</n-button>
        <n-button size="small" type="primary" :loading="saving" @click="saveAndCloseFromConfirm">保存并返回</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { ChevronBackOutline } from "@vicons/ionicons5";
import { NButton, NIcon, NModal, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { updateDocAsset, uploadDocAsset } from "@/api";
import { currentLocaleOption } from "@/i18n";
import { withCacheBust } from "./docEditorTypes";

const EMPTY_DIAGRAM_XML =
  '<mxfile><diagram id="page-1" name="Page-1"><mxGraphModel dx="1000" dy="600" grid="1" gridSize="10" guides="1" tooltips="1" connect="1" arrows="1" fold="1" page="1" pageScale="1" pageWidth="827" pageHeight="1169"><root><mxCell id="0"/><mxCell id="1" parent="0"/></root></mxGraphModel></diagram></mxfile>';

const props = defineProps<{
  show: boolean;
  existingFilename?: string;
  existingUrl?: string;
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  saved: [payload: { filename: string; url: string }];
}>();

const message = useMessage();
const iframeRef = ref<HTMLIFrameElement | null>(null);
const ready = ref(false);
const saving = ref(false);
const dirty = ref(false);
const leaveConfirmOpen = ref(false);
const closeAfterSave = ref(true);
const currentFilename = ref("");

const drawioUrl = computed(() => {
  const base = `${window.location.origin}/web/drawio/index.html`;
  const uiTheme = window.innerWidth <= 900 ? "min" : "kennedy";
  const params = new URLSearchParams({
    embed: "1",
    proto: "json",
    spin: "1",
    offline: "1",
    ui: uiTheme,
    lang: currentLocaleOption.value.drawioLang,
    math: "0",
    configure: "1",
    saveAndExit: "1",
    noExitBtn: "0",
  });
  return `${base}?${params.toString()}`;
});

function postToDrawio(payload: Record<string, unknown>) {
  iframeRef.value?.contentWindow?.postMessage(JSON.stringify(payload), window.location.origin);
}

async function loadInitialXml(): Promise<string> {
  if (!props.existingUrl) return EMPTY_DIAGRAM_XML;
  try {
    const response = await fetch(withCacheBust(props.existingUrl), { cache: "no-store" });
    if (!response.ok) return EMPTY_DIAGRAM_XML;
    const text = await response.text();
    if (text.trim().startsWith("<svg") || text.trim().startsWith("<?xml") || text.includes("<mxfile")) {
      return text;
    }
  } catch {
    // Fallback to blank diagram if fetch fails
  }
  return EMPTY_DIAGRAM_XML;
}

function decodeSvgExport(dataUri: string): string {
  const prefix = "data:image/svg+xml;base64,";
  if (dataUri.startsWith(prefix)) {
    const binary = atob(dataUri.slice(prefix.length));
    const bytes = new Uint8Array(binary.length);
    for (let i = 0; i < binary.length; i += 1) bytes[i] = binary.charCodeAt(i);
    return new TextDecoder("utf-8").decode(bytes);
  }
  if (dataUri.startsWith("data:image/svg+xml,")) {
    return decodeURIComponent(dataUri.slice("data:image/svg+xml,".length));
  }
  return dataUri;
}

function triggerSave(shouldClose = true) {
  if (!ready.value || saving.value) return;
  saving.value = true;
  closeAfterSave.value = shouldClose;
  postToDrawio({
    action: "export",
    format: "xmlsvg",
    spin: "正在保存图表…",
  });
}

async function handleExportData(data: string) {
  try {
    const svgText = decodeSvgExport(data);
    if (!svgText.trim()) throw new Error("导出的图表数据为空");
    let filename = currentFilename.value || props.existingFilename || "";
    let url = "";
    if (filename) {
      const updated = await updateDocAsset(filename, svgText);
      filename = updated.filename;
      url = withCacheBust(updated.url);
    } else {
      const created = await uploadDocAsset("drawio.svg", svgText);
      filename = created.filename;
      url = withCacheBust(created.url);
    }
    currentFilename.value = filename;
    dirty.value = false;
    postToDrawio({ action: "status", message: "已保存", modified: false });
    emit("saved", { filename, url });
    message.success("图表已保存");
    if (closeAfterSave.value) {
      forceClose();
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "图表保存失败");
  } finally {
    saving.value = false;
    postToDrawio({ action: "spinner", show: false });
  }
}

async function handleMessage(event: MessageEvent) {
  if (!props.show || event.origin !== window.location.origin) return;
  if (event.source !== iframeRef.value?.contentWindow) return;
  if (typeof event.data !== "string" || !event.data.startsWith("{")) return;

  let msg: Record<string, unknown>;
  try {
    msg = JSON.parse(event.data) as Record<string, unknown>;
  } catch {
    return;
  }

  if (msg.event === "configure") {
    postToDrawio({
      action: "configure",
      config: {
        defaultLibraries: "general;flowchart;basic;arrows2;uml;er",
        enabledLibraries: ["general", "misc", "advanced", "basic", "arrows2", "flowchart", "uml", "er"],
        defaultFonts: ["PingFang SC", "Microsoft YaHei", "Helvetica", "Arial", "Courier New"],
      },
    });
  } else if (msg.event === "init") {
    const xml = await loadInitialXml();
    postToDrawio({ action: "load", xml, autosave: 1 });
    ready.value = true;
    dirty.value = false;
  } else if (msg.event === "autosave") {
    if (ready.value && !saving.value) {
      dirty.value = true;
    }
  } else if (msg.event === "save") {
    saving.value = true;
    closeAfterSave.value = Boolean(msg.exit);
    postToDrawio({ action: "export", format: "xmlsvg", spin: "正在保存图表…" });
  } else if (msg.event === "export" && typeof msg.data === "string") {
    await handleExportData(msg.data);
  } else if (msg.event === "exit") {
    handleCloseRequest();
  }
}

function forceClose() {
  leaveConfirmOpen.value = false;
  emit("update:show", false);
}

function handleCloseRequest() {
  if (saving.value) return;
  if (!dirty.value) {
    forceClose();
    return;
  }
  leaveConfirmOpen.value = true;
}

function discardAndClose() {
  forceClose();
}

function saveAndCloseFromConfirm() {
  leaveConfirmOpen.value = false;
  triggerSave(true);
}

watch(
  () => props.show,
  (visible) => {
    if (visible) {
      currentFilename.value = props.existingFilename || "";
      dirty.value = false;
      leaveConfirmOpen.value = false;
    } else {
      ready.value = false;
      saving.value = false;
      dirty.value = false;
      leaveConfirmOpen.value = false;
      currentFilename.value = "";
    }
  },
);

function handleKeydown(event: KeyboardEvent) {
  if (!props.show || leaveConfirmOpen.value) return;
  if (event.key === "Escape") {
    event.preventDefault();
    handleCloseRequest();
  }
}

onMounted(() => {
  window.addEventListener("message", handleMessage);
  window.addEventListener("keydown", handleKeydown);
});
onBeforeUnmount(() => {
  window.removeEventListener("message", handleMessage);
  window.removeEventListener("keydown", handleKeydown);
});
</script>

<style scoped>
.drawio-workspace-overlay {
  position: fixed;
  inset: 0;
  z-index: 1500;
  width: 100vw;
  height: 100dvh;
  padding-bottom: env(safe-area-inset-bottom, 0px);
  display: flex;
  flex-direction: column;
  background: #ffffff;
  color: #172632;
  box-sizing: border-box;
}

.drawio-workspace-header {
  position: relative;
  z-index: 1505;
  flex: 0 0 auto;
  min-height: calc(48px + env(safe-area-inset-top, 0px));
  padding: calc(8px + env(safe-area-inset-top, 0px)) 14px 8px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  flex-wrap: wrap;
  gap: 8px 12px;
  border-bottom: 1px solid #dde5ec;
  background: #ffffff;
  box-shadow: 0 2px 10px rgba(24, 39, 51, 0.05);
  box-sizing: border-box;
}

.drawio-header-left {
  min-width: 0;
  display: flex;
  align-items: center;
  gap: 10px;
}

.drawio-back-btn {
  height: 30px;
  padding: 0 10px;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  border: 1px solid rgba(30, 48, 62, 0.16);
  border-radius: 7px;
  background: #ffffff;
  color: #273b49;
  font-size: 12px;
  font-weight: 700;
  cursor: pointer;
  white-space: nowrap;
  transition: 140ms ease;
}

.drawio-back-btn:hover:not(:disabled) {
  border-color: rgba(25, 64, 86, 0.36);
  background: #f5f9fb;
}

.drawio-back-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.drawio-title {
  overflow: hidden;
  font-size: 14px;
  color: #172632;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.drawio-header-actions {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-shrink: 0;
}

.drawio-offline-tag {
  padding: 2px 8px;
  border-radius: 999px;
  background: #e6f4f1;
  color: #1e6b66;
  font-size: 11px;
  font-weight: 700;
  white-space: nowrap;
}

.drawio-dirty-tag {
  padding: 2px 8px;
  border-radius: 999px;
  background: #fef3c7;
  color: #b45309;
  font-size: 11px;
  font-weight: 700;
  white-space: nowrap;
}

.drawio-stage {
  position: relative;
  flex: 1 1 auto;
  min-height: 0;
  width: 100%;
  background: #f5f7f9;
}

.drawio-loading {
  position: absolute;
  inset: 0;
  display: grid;
  place-items: center;
  color: #5b6d7a;
  font-size: 13px;
  pointer-events: none;
}

.drawio-iframe {
  position: absolute;
  inset: 0;
  z-index: 1;
  display: block;
  width: 100%;
  height: 100%;
  border: 0;
  background: #ffffff;
}

.drawio-leave-text {
  margin: 0;
  color: #465a69;
  font-size: 13px;
  line-height: 1.6;
}

.drawio-leave-actions {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

@media (max-width: 760px) {
  .drawio-workspace-header {
    padding: calc(6px + env(safe-area-inset-top, 0px)) 10px 6px;
    gap: 6px 8px;
  }

  .drawio-header-left {
    flex: 1 1 auto;
    gap: 6px;
  }

  .drawio-back-btn {
    height: 34px;
    padding: 0 8px;
  }

  .drawio-title {
    font-size: 13px;
  }

  .drawio-offline-tag {
    display: none;
  }

  .drawio-header-actions {
    gap: 6px;
  }

  .drawio-header-actions :deep(.n-button) {
    min-height: 34px;
  }
}
</style>
