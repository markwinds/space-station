<template>
  <n-modal
    :show="show"
    preset="card"
    :title="existingFilename ? '编辑 Draw.io 图表' : '新建 Draw.io 图表'"
    :mask-closable="false"
    :style="modalStyle"
    content-style="padding: 0; display: flex; flex-direction: column; flex: 1; min-height: 0;"
    @update:show="handleCloseRequest"
  >
    <template #header-extra>
      <div class="drawio-header-actions">
        <span class="drawio-offline-tag">离线引擎</span>
        <n-button size="small" type="primary" :loading="saving" :disabled="!ready" @click="triggerSave">
          保存并插入
        </n-button>
      </div>
    </template>
    <div class="drawio-stage">
      <div v-if="!ready" class="drawio-loading">正在加载离线 Draw.io 编辑器…</div>
      <iframe
        v-if="show"
        ref="iframeRef"
        class="drawio-iframe"
        :src="drawioUrl"
        title="Draw.io 离线图表编辑器"
      />
    </div>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NModal, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { updateDocAsset, uploadDocAsset } from "@/api";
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
const closeAfterSave = ref(true);

const modalStyle = {
  width: "min(1380px, 96vw)",
  height: "min(880px, 92vh)",
  display: "flex",
  flexDirection: "column",
};

const drawioUrl = computed(() => {
  const base = `${window.location.origin}/web/drawio/index.html`;
  const params = new URLSearchParams({
    embed: "1",
    proto: "json",
    spin: "1",
    offline: "1",
    ui: "min",
    lang: "zh",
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

function triggerSave() {
  if (!ready.value || saving.value) return;
  saving.value = true;
  closeAfterSave.value = true;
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
    let filename = props.existingFilename || "";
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
    emit("saved", { filename, url });
    message.success("图表已保存");
    if (closeAfterSave.value) {
      emit("update:show", false);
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
    postToDrawio({ action: "load", xml, autosave: 0 });
    ready.value = true;
  } else if (msg.event === "save") {
    saving.value = true;
    closeAfterSave.value = Boolean(msg.exit);
    postToDrawio({ action: "export", format: "xmlsvg", spin: "正在保存图表…" });
  } else if (msg.event === "export" && typeof msg.data === "string") {
    await handleExportData(msg.data);
  } else if (msg.event === "exit") {
    emit("update:show", false);
  }
}

function handleCloseRequest(visible: boolean) {
  if (!visible) emit("update:show", false);
}

watch(
  () => props.show,
  (visible) => {
    if (!visible) {
      ready.value = false;
      saving.value = false;
    }
  },
);

onMounted(() => window.addEventListener("message", handleMessage));
onBeforeUnmount(() => window.removeEventListener("message", handleMessage));
</script>

<style scoped>
.drawio-header-actions {
  display: flex;
  align-items: center;
  gap: 10px;
}

.drawio-offline-tag {
  padding: 2px 8px;
  border-radius: 999px;
  background: #e6f4f1;
  color: #1e6b66;
  font-size: 11px;
  font-weight: 700;
}

.drawio-stage {
  position: relative;
  flex: 1;
  min-height: 0;
  width: 100%;
  height: 100%;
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
  position: relative;
  z-index: 1;
  display: block;
  width: 100%;
  height: 100%;
  border: 0;
  background: transparent;
}
</style>
