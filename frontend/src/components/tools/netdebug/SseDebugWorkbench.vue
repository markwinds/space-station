<template>
  <div
    ref="splitRef"
    class="nd-rt-split"
    :class="[
      isMobile ? 'is-stacked' : splitLayout === 'horizontal' ? 'is-horizontal' : 'is-vertical',
      { 'is-resizing': resizing },
    ]"
  >
    <!-- Upper / Left: SSE Request Builder -->
    <div class="nd-rt-pane" :style="firstPaneStyle">
      <div class="nd-sse-top">
        <div class="nd-url-composite">
          <span class="nd-proto-badge nd-proto-badge--sse">SSE</span>
          <select
            class="nd-method-select"
            :value="draft.method"
            :disabled="connState !== 'disconnected'"
            @change="updateDraft({ method: ($event.target as HTMLSelectElement).value })"
          >
            <option value="GET">GET</option>
            <option value="POST">POST</option>
            <option value="PUT">PUT</option>
          </select>
          <input
            type="text"
            class="nd-url-input"
            :value="draft.url"
            :disabled="connState !== 'disconnected'"
            placeholder="输入 SSE 流式接口地址，如 https://api.openai.com/v1/chat/completions"
            spellcheck="false"
            @input="handleUrlInput(($event.target as HTMLInputElement).value)"
            @keydown.enter.exact.prevent="connState === 'disconnected' ? connect() : undefined"
          />
        </div>

        <button
          v-if="connState === 'disconnected'"
          type="button"
          class="nd-conn-btn nd-conn-btn--sse"
          :disabled="!draft.url.trim()"
          @click="connect"
        >
          连接流
        </button>
        <button v-else type="button" class="nd-conn-btn nd-conn-btn--stop" @click="disconnect">
          停止
        </button>

        <button type="button" class="nd-save-btn" :class="{ 'is-dirty': dirty }" @click="emit('save')">
          保存<span v-if="dirty" class="nd-dirty-dot" />
        </button>
      </div>

      <div v-if="urlHasVars" class="nd-var-preview">
        <span class="nd-var-preview-label">解析预览</span>
        <code class="nd-var-preview-url">{{ resolvedUrlPreview }}</code>
      </div>

      <div class="nd-subtabs">
        <button type="button" class="nd-subtab" :class="{ active: reqTab === 'params' }" @click="reqTab = 'params'">
          Params <span v-if="activeParamCount > 0" class="nd-badge">{{ activeParamCount }}</span>
        </button>
        <button type="button" class="nd-subtab" :class="{ active: reqTab === 'headers' }" @click="reqTab = 'headers'">
          Headers <span v-if="activeHeaderCount > 0" class="nd-badge">{{ activeHeaderCount }}</span>
        </button>
        <button type="button" class="nd-subtab" :class="{ active: reqTab === 'auth' }" @click="reqTab = 'auth'">
          Auth <span v-if="draft.auth.type !== 'none'" class="nd-dot nd-dot--ok" />
        </button>
        <button type="button" class="nd-subtab" :class="{ active: reqTab === 'body' }" @click="reqTab = 'body'">
          Body <span v-if="draft.body.mode !== 'none'" class="nd-dot nd-dot--ok" />
        </button>
        <button type="button" class="nd-subtab" :class="{ active: reqTab === 'settings' }" @click="reqTab = 'settings'">
          设置
        </button>
      </div>

      <div class="nd-rt-body">
        <KeyValueTable
          v-if="reqTab === 'params'"
          :model-value="draft.params"
          key-label="参数名"
          value-label="参数值"
          hint="查询参数与 URL 实时同步"
          bulk-separator="="
          @update:model-value="handleParamsUpdate"
        />

        <KeyValueTable
          v-else-if="reqTab === 'headers'"
          :model-value="draft.headers"
          key-label="Header"
          value-label="Value"
          hint="默认自动附加 Accept: text/event-stream"
          bulk-separator=": "
          :suggestions="COMMON_HEADERS"
          @update:model-value="updateDraft({ headers: $event })"
        />

        <div v-else-if="reqTab === 'auth'" class="nd-auth-panel">
          <div class="nd-pill-group">
            <button
              v-for="opt in authOptions"
              :key="opt.value"
              type="button"
              class="nd-pill-btn"
              :class="{ active: draft.auth.type === opt.value }"
              @click="updateDraft({ auth: { ...draft.auth, type: opt.value } })"
            >
              {{ opt.label }}
            </button>
          </div>
          <div v-if="draft.auth.type === 'bearer'" class="nd-field-stack">
            <label>Bearer Token</label>
            <input
              type="text"
              class="nd-finput"
              :value="draft.auth.token || ''"
              placeholder="支持 {{apiKey}}"
              @input="updateDraft({ auth: { ...draft.auth, token: ($event.target as HTMLInputElement).value } })"
            />
          </div>
          <div v-else-if="draft.auth.type === 'basic'" class="nd-field-stack">
            <label>用户名</label>
            <input
              type="text"
              class="nd-finput"
              :value="draft.auth.username || ''"
              @input="updateDraft({ auth: { ...draft.auth, username: ($event.target as HTMLInputElement).value } })"
            />
            <label>密码</label>
            <input
              type="password"
              class="nd-finput"
              :value="draft.auth.password || ''"
              @input="updateDraft({ auth: { ...draft.auth, password: ($event.target as HTMLInputElement).value } })"
            />
          </div>
          <div v-else-if="draft.auth.type === 'apikey'" class="nd-field-stack">
            <label>Key 名称</label>
            <input
              type="text"
              class="nd-finput"
              :value="draft.auth.apiKeyName || ''"
              @input="updateDraft({ auth: { ...draft.auth, apiKeyName: ($event.target as HTMLInputElement).value } })"
            />
            <label>Key 值</label>
            <input
              type="text"
              class="nd-finput"
              :value="draft.auth.apiKeyValue || ''"
              @input="updateDraft({ auth: { ...draft.auth, apiKeyValue: ($event.target as HTMLInputElement).value } })"
            />
            <label>位置</label>
            <select
              class="nd-finput"
              :value="draft.auth.apiKeyIn || 'header'"
              @change="updateDraft({ auth: { ...draft.auth, apiKeyIn: ($event.target as HTMLSelectElement).value as 'header' | 'query' } })"
            >
              <option value="header">Header</option>
              <option value="query">Query</option>
            </select>
          </div>
        </div>

        <div v-else-if="reqTab === 'body'" class="nd-body-col">
          <div class="nd-body-bar">
            <div class="nd-pill-group">
              <button
                type="button"
                class="nd-pill-btn"
                :class="{ active: draft.body.mode === 'none' }"
                @click="updateDraft({ body: { ...draft.body, mode: 'none' } })"
              >
                none
              </button>
              <button
                type="button"
                class="nd-pill-btn"
                :class="{ active: draft.body.mode === 'raw' }"
                @click="updateDraft({ body: { ...draft.body, mode: 'raw', rawType: 'json' } })"
              >
                raw (JSON / Text)
              </button>
              <button
                type="button"
                class="nd-pill-btn"
                :class="{ active: draft.body.mode === 'urlencoded' }"
                @click="updateDraft({ body: { ...draft.body, mode: 'urlencoded' } })"
              >
                urlencoded
              </button>
            </div>
            <button
              v-if="draft.body.mode === 'raw'"
              type="button"
              class="nd-text-btn"
              @click="formatBodyJson"
            >
              格式化 JSON
            </button>
          </div>

          <div v-if="draft.body.mode === 'none'" class="nd-empty-box">
            GET 订阅一般无需 Body；调试 POST 流式接口（如 AI Chat Stream）可切换到 raw JSON。
          </div>
          <div v-else-if="draft.body.mode === 'raw'" class="nd-editor-fill">
            <MonacoCodeEditor
              :model-value="draft.body.raw"
              language="json"
              @update:model-value="updateDraft({ body: { ...draft.body, raw: $event } })"
              @submit="connect"
            />
          </div>
          <div v-else class="nd-editor-fill">
            <KeyValueTable
              :model-value="draft.body.urlencoded"
              bulk-separator="="
              @update:model-value="updateDraft({ body: { ...draft.body, urlencoded: $event } })"
            />
          </div>
        </div>

        <div v-else class="nd-settings-grid">
          <div class="nd-setting-card">
            <strong>校验 TLS 证书</strong>
            <label class="nd-switch">
              <input
                type="checkbox"
                :checked="draft.settings.verifyTls"
                @change="updateDraft({ settings: { ...draft.settings, verifyTls: ($event.target as HTMLInputElement).checked } })"
              />
              <span>{{ draft.settings.verifyTls ? "已开启" : "已跳过校验" }}</span>
            </label>
          </div>
          <div class="nd-setting-card">
            <strong>自定义代理</strong>
            <input
              type="text"
              class="nd-finput"
              :value="draft.settings.proxy"
              placeholder="例如 http://127.0.0.1:7890"
              @input="updateDraft({ settings: { ...draft.settings, proxy: ($event.target as HTMLInputElement).value } })"
            />
          </div>
        </div>
      </div>
    </div>

    <!-- Splitter -->
    <div
      v-if="!isMobile"
      class="nd-splitter"
      title="拖拽调整比例，双击重置"
      @pointerdown="startResize"
      @dblclick="splitRatio = 42"
    >
      <span class="nd-splitter-handle" />
    </div>

    <!-- Lower / Right: Live SSE Event Stream -->
    <div class="nd-rt-pane" :style="secondPaneStyle">
      <div class="nd-stream-header">
        <div class="nd-stream-status">
          <span class="nd-status-dot" :class="`is-${connState}`" />
          <strong>
            {{ connState === "connected" ? "流式接收中" : connState === "connecting" ? "连接中…" : "已停止" }}
          </strong>
          <span
            v-if="statusCode > 0"
            class="nd-status-pill"
            :style="{ color: statusColor(statusCode), background: `${statusColor(statusCode)}14` }"
          >
            {{ statusCode }} {{ statusText }}
          </span>
          <span class="nd-meta-muted">{{ events.length }} 条事件</span>
          <span class="nd-meta-muted">{{ formatBytes(totalBytes) }}</span>
        </div>

        <div class="nd-stream-actions">
          <button type="button" class="nd-mini-btn" :class="{ active: viewMode === 'events' }" @click="viewMode = 'events'">
            事件流
          </button>
          <button type="button" class="nd-mini-btn" :class="{ active: viewMode === 'merged' }" @click="viewMode = 'merged'">
            聚合文本
          </button>
          <button type="button" class="nd-mini-btn" :class="{ active: viewMode === 'headers' }" @click="viewMode = 'headers'">
            响应头 ({{ respHeaders.length }})
          </button>
          <button type="button" class="nd-mini-btn" :disabled="events.length === 0" @click="clearEvents">
            清空
          </button>
        </div>
      </div>

      <!-- Merged Text View (awesome for LLM / streaming text!) -->
      <div v-if="viewMode === 'merged'" class="nd-merged-wrap">
        <div class="nd-merged-bar">
          <span style="font-size: 12px; color: #64748b">
            自动拼接事件流中的文本内容（自动识别常见 AI 流式 JSON 中的 delta / content 字段）
          </span>
          <button type="button" class="nd-text-btn" :disabled="!mergedText" @click="copyMerged">复制全文</button>
        </div>
        <pre class="nd-merged-pre">{{ mergedText || "暂无可拼接文本。" }}</pre>
      </div>

      <!-- Response Headers View -->
      <div v-else-if="viewMode === 'headers'" class="nd-handshake-scroll">
        <div v-if="respHeaders.length === 0" class="nd-empty-box">连接后将显示响应头。</div>
        <table v-else class="nd-info-table">
          <thead>
            <tr>
              <th style="width: 34%">Header</th>
              <th>Value</th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="(h, i) in respHeaders" :key="i">
              <td class="mono bold">{{ h.key }}</td>
              <td class="mono break-all">{{ h.value }}</td>
            </tr>
          </tbody>
        </table>
      </div>

      <!-- Event Stream List -->
      <template v-else>
        <div class="nd-filter-bar">
          <input v-model="searchText" type="text" class="nd-search-sm" placeholder="过滤 event 或 data…" />
          <label class="nd-auto-scroll">
            <input v-model="autoScroll" type="checkbox" />
            <span>自动滚动</span>
          </label>
        </div>

        <div ref="eventListRef" class="nd-msg-list">
          <div v-if="filteredEvents.length === 0" class="nd-empty-box">
            {{ events.length === 0 ? "点击「连接流」开始实时接收 SSE 事件。" : "无匹配事件" }}
          </div>

          <div
            v-for="ev in filteredEvents"
            :key="ev.seq"
            class="nd-msg-item"
            :class="{ 'is-err': ev.kind === 'err', 'is-sys': ev.kind === 'sys' }"
          >
            <div class="nd-msg-row" @click="expandedSeq = expandedSeq === ev.seq ? null : ev.seq">
              <span class="nd-sse-tag" :class="`is-${ev.kind}`">{{ ev.event }}</span>
              <span v-if="ev.id" class="nd-sse-id">#{{ ev.id }}</span>
              <span class="nd-msg-preview">{{ ev.preview }}</span>
              <span class="nd-msg-time">{{ formatShortClock(ev.timestamp) }}</span>
            </div>
            <div v-if="expandedSeq === ev.seq" class="nd-msg-detail">
              <div class="nd-detail-bar">
                <span class="nd-meta-muted">{{ formatBytes(ev.size) }}</span>
                <button type="button" class="nd-text-btn" @click="copyEvent(ev)">复制</button>
              </div>
              <pre class="nd-detail-pre">{{ tryFormatJson(ev.data).formatted }}</pre>
            </div>
          </div>
        </div>
      </template>
    </div>
  </div>
</template>

<script setup lang="ts">
import { useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, ref } from "vue";
import { writeClipboard } from "@/utils/clipboard";
import KeyValueTable from "./KeyValueTable.vue";
import MonacoCodeEditor from "./MonacoCodeEditor.vue";
import { formatShortClock, RealtimeDebugClient, tryFormatJson, type RealtimeBridgeEvent } from "./realtimeClient";
import {
  applyParamsToUrl,
  COMMON_HEADERS,
  formatBytes,
  parseParamsFromUrl,
  statusColor,
  substitutePreview,
  type NetDebugAuth,
  type NetDebugHeaderItem,
  type NetDebugKeyValue,
  type NetDebugRequestDraft,
} from "./types";

interface SseRow {
  seq: number;
  kind: "event" | "sys" | "err";
  event: string;
  id: string;
  data: string;
  preview: string;
  size: number;
  timestamp: string;
}

const props = defineProps<{
  draft: NetDebugRequestDraft;
  dirty: boolean;
  activeEnvId: string;
  resolvedVars: Record<string, string>;
  splitLayout: "vertical" | "horizontal";
  isMobile: boolean;
}>();

const emit = defineEmits<{
  (e: "update:draft", v: NetDebugRequestDraft): void;
  (e: "save"): void;
  (e: "status-change", connected: boolean): void;
}>();

const message = useMessage();
const splitRef = ref<HTMLElement | null>(null);
const splitRatio = ref(42);
const resizing = ref(false);

const reqTab = ref<"params" | "headers" | "auth" | "body" | "settings">("params");
const viewMode = ref<"events" | "merged" | "headers">("events");
const connState = ref<"disconnected" | "connecting" | "connected">("disconnected");
const statusCode = ref(0);
const statusText = ref("");
const respHeaders = ref<NetDebugHeaderItem[]>([]);
const events = ref<SseRow[]>([]);
const totalBytes = ref(0);
const expandedSeq = ref<number | null>(null);
const searchText = ref("");
const autoScroll = ref(true);
const eventListRef = ref<HTMLElement | null>(null);
let nextSeq = 1;

const authOptions: Array<{ value: NetDebugAuth["type"]; label: string }> = [
  { value: "none", label: "无鉴权" },
  { value: "bearer", label: "Bearer Token" },
  { value: "basic", label: "Basic Auth" },
  { value: "apikey", label: "API Key" },
];

const activeParamCount = computed(() => props.draft.params.filter((p) => p.enabled && (p.key || p.value)).length);
const activeHeaderCount = computed(() => props.draft.headers.filter((h) => h.enabled && h.key.trim()).length);
const urlHasVars = computed(() => /\{\{[^}]+\}\}/.test(props.draft.url));
const resolvedUrlPreview = computed(() => substitutePreview(props.draft.url, props.resolvedVars));
const firstPaneStyle = computed(() => (props.isMobile ? undefined : { flexBasis: `${splitRatio.value}%` }));
const secondPaneStyle = computed(() => (props.isMobile ? undefined : { flexBasis: `${100 - splitRatio.value}%` }));

const filteredEvents = computed(() => {
  const q = searchText.value.trim().toLowerCase();
  if (!q) return events.value;
  return events.value.filter(
    (e) => e.event.toLowerCase().includes(q) || e.data.toLowerCase().includes(q) || e.id.toLowerCase().includes(q),
  );
});

const mergedText = computed(() => {
  const parts: string[] = [];
  for (const ev of events.value) {
    if (ev.kind !== "event" || !ev.data || ev.data === "[DONE]") continue;
    try {
      const parsed = JSON.parse(ev.data);
      if (typeof parsed?.choices?.[0]?.delta?.content === "string") {
        parts.push(parsed.choices[0].delta.content);
        continue;
      }
      if (typeof parsed?.delta?.text === "string") {
        parts.push(parsed.delta.text);
        continue;
      }
      if (typeof parsed?.content === "string") {
        parts.push(parsed.content);
        continue;
      }
      if (typeof parsed?.text === "string") {
        parts.push(parsed.text);
        continue;
      }
    } catch {
      // Plain text event
    }
    parts.push(ev.data);
  }
  return parts.join("");
});

function pushRow(row: Omit<SseRow, "seq" | "preview">) {
  const one = row.data.replace(/\s+/g, " ").trim();
  events.value.push({
    ...row,
    seq: nextSeq++,
    preview: one.length > 180 ? `${one.slice(0, 180)}…` : one || "(空)",
  });
  if (events.value.length > 3000) {
    events.value.splice(0, events.value.length - 3000);
  }
  if (autoScroll.value) {
    nextTick(() => {
      if (eventListRef.value) eventListRef.value.scrollTop = eventListRef.value.scrollHeight;
    });
  }
}

const client = new RealtimeDebugClient(
  (ev: RealtimeBridgeEvent) => {
    const ts = ev.timestamp || new Date().toISOString();
    if (ev.type === "connected") {
      connState.value = "connected";
      emit("status-change", true);
      statusCode.value = ev.statusCode || 200;
      statusText.value = ev.statusText || "OK";
      respHeaders.value = ev.headers || [];
      pushRow({
        kind: "sys",
        event: "OPEN",
        id: "",
        data: `已连接 ${ev.url || props.draft.url} (${statusCode.value} ${statusText.value})`,
        size: 0,
        timestamp: ts,
      });
    } else if (ev.type === "sse_event") {
      const sz = ev.size || (ev.data || "").length;
      totalBytes.value += sz;
      pushRow({
        kind: "event",
        event: ev.event || "message",
        id: ev.id || "",
        data: ev.data || "",
        size: sz,
        timestamp: ts,
      });
    } else if (ev.type === "error") {
      connState.value = "disconnected";
      emit("status-change", false);
      pushRow({ kind: "err", event: "ERROR", id: "", data: ev.message || "流式请求失败", size: 0, timestamp: ts });
    } else if (ev.type === "closed") {
      connState.value = "disconnected";
      emit("status-change", false);
      pushRow({ kind: "sys", event: "CLOSE", id: "", data: ev.reason || "事件流结束", size: 0, timestamp: ts });
    }
  },
  () => {
    if (connState.value !== "disconnected") {
      connState.value = "disconnected";
      emit("status-change", false);
    }
  },
);

onBeforeUnmount(() => client.dispose());

function updateDraft(patch: Partial<NetDebugRequestDraft>) {
  emit("update:draft", { ...props.draft, ...patch });
}

function handleUrlInput(nextUrl: string) {
  const parsed = parseParamsFromUrl(nextUrl);
  const disabled = props.draft.params.filter((p) => !p.enabled);
  updateDraft({ url: nextUrl, params: [...parsed, ...disabled] });
}

function handleParamsUpdate(nextParams: NetDebugKeyValue[]) {
  updateDraft({ url: applyParamsToUrl(props.draft.url, nextParams), params: nextParams });
}

function connect() {
  if (!props.draft.url.trim()) {
    message.warning("请先输入 SSE 接口地址");
    return;
  }
  connState.value = "connecting";
  statusCode.value = 0;
  statusText.value = "";
  respHeaders.value = [];
  client.connect({
    mode: "sse",
    environmentId: props.activeEnvId,
    config: props.draft,
  });
}

function disconnect() {
  client.disconnect("sse");
}

function formatBodyJson() {
  const res = tryFormatJson(props.draft.body.raw);
  if (res.ok) updateDraft({ body: { ...props.draft.body, raw: res.formatted } });
  else message.error("当前内容不是合法 JSON");
}

function clearEvents() {
  events.value = [];
  totalBytes.value = 0;
  expandedSeq.value = null;
}

async function copyEvent(ev: SseRow) {
  const ok = await writeClipboard(tryFormatJson(ev.data).formatted);
  if (ok) message.success("已复制");
  else message.error("复制失败，请手动复制");
}

async function copyMerged() {
  const ok = await writeClipboard(mergedText.value);
  if (ok) message.success("已复制聚合文本");
  else message.error("复制失败，请手动复制");
}

function startResize(event: PointerEvent) {
  const container = splitRef.value;
  if (!container) return;
  event.preventDefault();
  resizing.value = true;
  const rect = container.getBoundingClientRect();
  const horizontal = props.splitLayout === "horizontal";
  const onMove = (e: PointerEvent) => {
    const pct = horizontal ? ((e.clientX - rect.left) / rect.width) * 100 : ((e.clientY - rect.top) / rect.height) * 100;
    splitRatio.value = Math.min(76, Math.max(24, pct));
  };
  const onUp = () => {
    resizing.value = false;
    window.removeEventListener("pointermove", onMove);
    window.removeEventListener("pointerup", onUp);
  };
  window.addEventListener("pointermove", onMove);
  window.addEventListener("pointerup", onUp);
}

defineExpose({ triggerPrimaryAction: () => (connState.value === "disconnected" ? connect() : disconnect()) });
</script>

<style scoped>
.nd-rt-split {
  flex: 1;
  min-height: 0;
  display: flex;
  overflow: hidden;
  background: #ffffff;
}

.nd-rt-split.is-vertical {
  flex-direction: column;
}

.nd-rt-split.is-horizontal {
  flex-direction: row;
}

.nd-rt-split.is-stacked {
  flex-direction: column;
  overflow-y: auto;
}

.nd-rt-split.is-resizing {
  user-select: none;
}

.nd-rt-pane {
  min-width: 0;
  min-height: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.nd-rt-split.is-stacked .nd-rt-pane {
  flex: 0 0 auto;
  min-height: 360px;
}

.nd-sse-top {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 10px 14px 8px;
  flex-shrink: 0;
}

.nd-url-composite {
  flex: 1;
  min-width: 0;
  display: flex;
  align-items: center;
  height: 38px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 8px;
  background: #f8fafc;
}

.nd-url-composite:focus-within {
  background: #ffffff;
  border-color: #0d9488;
  box-shadow: 0 0 0 3px rgba(13, 148, 136, 0.12);
}

.nd-proto-badge--sse {
  padding: 0 10px;
  height: 100%;
  display: inline-flex;
  align-items: center;
  font-size: 12px;
  font-weight: 800;
  color: #0d9488;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-method-select {
  height: 100%;
  border: none;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  background: transparent;
  padding: 0 8px;
  font-size: 12.5px;
  font-weight: 700;
  color: #334155;
  outline: none;
}

.nd-url-input {
  flex: 1;
  min-width: 0;
  height: 100%;
  border: none;
  background: transparent;
  padding: 0 10px;
  font-size: 13.5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  outline: none;
}

.nd-conn-btn {
  height: 38px;
  min-width: 82px;
  padding: 0 16px;
  border: none;
  border-radius: 8px;
  color: #ffffff;
  font-size: 13.5px;
  font-weight: 600;
  cursor: pointer;
  flex-shrink: 0;
}

.nd-conn-btn--sse {
  background: #0d9488;
}

.nd-conn-btn--sse:hover:not(:disabled) {
  background: #0f766e;
}

.nd-conn-btn--sse:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.nd-conn-btn--stop {
  background: #dc2626;
}

.nd-save-btn {
  height: 38px;
  padding: 0 14px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 8px;
  background: #ffffff;
  color: #334155;
  font-size: 13px;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  gap: 5px;
}

.nd-dirty-dot {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: #0d9488;
}

.nd-var-preview {
  margin: 0 14px 6px;
  padding: 4px 10px;
  border-radius: 6px;
  background: #f1f5f9;
  font-size: 12px;
  display: flex;
  gap: 8px;
}

.nd-var-preview-label {
  color: #64748b;
  font-weight: 600;
}

.nd-var-preview-url {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  word-break: break-all;
}

.nd-subtabs {
  display: flex;
  gap: 2px;
  padding: 0 14px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
  flex-shrink: 0;
}

.nd-subtab {
  position: relative;
  border: none;
  background: transparent;
  padding: 8px 12px;
  font-size: 13px;
  font-weight: 500;
  color: #64748b;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  gap: 6px;
}

.nd-subtab.active {
  color: #0d9488;
  font-weight: 600;
}

.nd-subtab.active::after {
  content: "";
  position: absolute;
  left: 8px;
  right: 8px;
  bottom: 0;
  height: 2px;
  background: #0d9488;
}

.nd-badge {
  font-size: 11px;
  padding: 1px 6px;
  border-radius: 10px;
  background: rgba(13, 148, 136, 0.12);
  color: #0f766e;
  font-weight: 600;
}

.nd-dot--ok {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: #16a34a;
}

.nd-rt-body {
  flex: 1;
  min-height: 0;
  padding: 10px 14px;
  overflow: auto;
  display: flex;
  flex-direction: column;
}

.nd-body-col {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-body-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
}

.nd-editor-fill {
  flex: 1;
  min-height: 110px;
  display: flex;
  flex-direction: column;
}

.nd-auth-panel {
  display: flex;
  flex-direction: column;
  gap: 12px;
  max-width: 520px;
}

.nd-field-stack {
  display: flex;
  flex-direction: column;
  gap: 6px;
  font-size: 12.5px;
}

.nd-finput {
  height: 34px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 6px;
  padding: 0 10px;
  font-size: 13px;
  outline: none;
}

.nd-settings-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(220px, 1fr));
  gap: 10px;
  max-width: 640px;
}

.nd-setting-card {
  border: 1px solid rgba(48, 67, 86, 0.12);
  border-radius: 8px;
  padding: 10px 12px;
  background: #fafcfd;
  display: flex;
  flex-direction: column;
  gap: 8px;
  font-size: 13px;
}

.nd-switch {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  font-size: 12.5px;
}

.nd-pill-group {
  display: inline-flex;
  gap: 3px;
  padding: 3px;
  background: #f1f5f9;
  border-radius: 7px;
}

.nd-pill-btn {
  border: none;
  background: transparent;
  color: #475569;
  font-size: 12px;
  padding: 3px 9px;
  border-radius: 5px;
  cursor: pointer;
}

.nd-pill-btn.active {
  background: #ffffff;
  color: #0f172a;
  font-weight: 600;
  box-shadow: 0 1px 2px rgba(15, 23, 42, 0.08);
}

.nd-splitter {
  flex-shrink: 0;
  display: flex;
  align-items: center;
  justify-content: center;
  background: #f1f5f9;
}

.nd-rt-split.is-vertical > .nd-splitter {
  height: 7px;
  cursor: row-resize;
  border-top: 1px solid rgba(48, 67, 86, 0.12);
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-rt-split.is-horizontal > .nd-splitter {
  width: 7px;
  cursor: col-resize;
  border-left: 1px solid rgba(48, 67, 86, 0.12);
  border-right: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-splitter-handle {
  border-radius: 999px;
  background: rgba(100, 116, 139, 0.4);
}

.nd-rt-split.is-vertical > .nd-splitter > .nd-splitter-handle {
  width: 36px;
  height: 3px;
}

.nd-rt-split.is-horizontal > .nd-splitter > .nd-splitter-handle {
  width: 3px;
  height: 36px;
}

.nd-stream-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 8px 14px;
  background: #fafcfd;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
  flex-wrap: wrap;
}

.nd-stream-status {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12.5px;
}

.nd-status-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #94a3b8;
}

.nd-status-dot.is-connected {
  background: #0d9488;
  box-shadow: 0 0 0 3px rgba(13, 148, 136, 0.22);
}

.nd-status-dot.is-connecting {
  background: #f59e0b;
}

.nd-status-pill {
  padding: 2px 7px;
  border-radius: 5px;
  font-size: 12px;
  font-weight: 700;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-meta-muted {
  color: #64748b;
  font-size: 12px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-stream-actions {
  display: flex;
  gap: 6px;
}

.nd-mini-btn {
  height: 28px;
  padding: 0 9px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 5px;
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  cursor: pointer;
}

.nd-mini-btn.active {
  border-color: #0d9488;
  color: #0f766e;
  background: #f0fdfa;
}

.nd-text-btn {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  cursor: pointer;
}

.nd-filter-bar {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 7px 14px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
}

.nd-search-sm {
  height: 28px;
  width: 220px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  padding: 0 8px;
  font-size: 12px;
  outline: none;
}

.nd-auto-scroll {
  margin-left: auto;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  font-size: 12px;
  color: #64748b;
}

.nd-msg-list {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  padding: 6px 10px 12px;
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.nd-msg-item {
  border: 1px solid rgba(48, 67, 86, 0.1);
  border-radius: 6px;
  background: #ffffff;
}

.nd-msg-item.is-err {
  border-color: #fecaca;
  background: #fef2f2;
}

.nd-msg-item.is-sys {
  background: #f8fafc;
}

.nd-msg-row {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 6px 10px;
  cursor: pointer;
  font-size: 12.5px;
}

.nd-sse-tag {
  font-size: 11px;
  font-weight: 700;
  padding: 1px 6px;
  border-radius: 4px;
  background: #ccfbf1;
  color: #0f766e;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.nd-sse-tag.is-sys {
  background: #e2e8f0;
  color: #475569;
}

.nd-sse-tag.is-err {
  background: #fee2e2;
  color: #dc2626;
}

.nd-sse-id {
  font-size: 11px;
  color: #64748b;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-msg-preview {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-msg-time {
  font-size: 11px;
  color: #94a3b8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-msg-detail {
  border-top: 1px solid rgba(48, 67, 86, 0.08);
  padding: 8px 10px;
  background: #fafcfd;
}

.nd-detail-bar {
  display: flex;
  justify-content: space-between;
  margin-bottom: 6px;
}

.nd-detail-pre {
  margin: 0;
  padding: 8px;
  border-radius: 5px;
  background: #ffffff;
  border: 1px solid rgba(48, 67, 86, 0.1);
  font-size: 12px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  white-space: pre-wrap;
  word-break: break-all;
  max-height: 260px;
  overflow: auto;
}

.nd-merged-wrap {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  padding: 10px 14px;
  gap: 8px;
}

.nd-merged-bar {
  display: flex;
  justify-content: space-between;
  align-items: center;
}

.nd-merged-pre {
  flex: 1;
  margin: 0;
  padding: 12px;
  border-radius: 8px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  background: #fafcfd;
  font-size: 13px;
  line-height: 1.65;
  white-space: pre-wrap;
  word-break: break-word;
  overflow: auto;
}

.nd-handshake-scroll {
  flex: 1;
  overflow: auto;
  padding: 10px 14px;
}

.nd-info-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 12.5px;
}

.nd-info-table th,
.nd-info-table td {
  padding: 7px 10px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
  text-align: left;
}

.mono {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.bold {
  font-weight: 600;
}

.break-all {
  word-break: break-all;
}

.nd-empty-box {
  flex: 1;
  min-height: 120px;
  display: flex;
  align-items: center;
  justify-content: center;
  color: #94a3b8;
  font-size: 13px;
  padding: 20px;
  text-align: center;
}

@media (max-width: 760px) {
  .nd-sse-top {
    flex-wrap: wrap;
    padding: 8px 10px;
  }

  .nd-url-composite {
    flex: 1 1 100%;
  }

  .nd-conn-btn,
  .nd-save-btn {
    flex: 1;
  }

  .nd-stream-header {
    padding: 8px 10px;
  }

  .nd-stream-actions {
    flex-wrap: wrap;
    width: 100%;
  }

  .nd-filter-bar {
    flex-wrap: wrap;
    padding: 7px 10px;
  }

  .nd-search-sm {
    flex: 1 1 160px;
    width: auto;
  }

  .nd-auto-scroll {
    margin-left: 0;
  }

  .nd-merged-bar {
    flex-wrap: wrap;
    gap: 6px;
  }
}
</style>
