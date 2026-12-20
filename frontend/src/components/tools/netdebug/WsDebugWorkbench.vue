<template>
  <div
    ref="splitRef"
    class="nd-rt-split"
    :class="[
      isMobile ? 'is-stacked' : splitLayout === 'horizontal' ? 'is-horizontal' : 'is-vertical',
      { 'is-resizing': resizing },
    ]"
  >
    <!-- Upper / Left Pane: Connection & Composer -->
    <div class="nd-rt-pane" :style="firstPaneStyle">
      <div class="nd-ws-top">
        <div class="nd-url-composite">
          <span class="nd-proto-badge nd-proto-badge--ws">WS</span>
          <input
            type="text"
            class="nd-url-input"
            :value="draft.url"
            :disabled="connState === 'connected' || connState === 'connecting'"
            placeholder="输入 WebSocket 地址，如 wss://echo.websocket.events 或 ws://127.0.0.1:8080/ws"
            spellcheck="false"
            @input="handleUrlInput(($event.target as HTMLInputElement).value)"
            @keydown.enter.exact.prevent="connState === 'disconnected' ? connect() : undefined"
          />
        </div>

        <button
          v-if="connState === 'disconnected'"
          type="button"
          class="nd-conn-btn nd-conn-btn--connect"
          :disabled="!draft.url.trim()"
          @click="connect"
        >
          连接
        </button>
        <button
          v-else-if="connState === 'connecting'"
          type="button"
          class="nd-conn-btn nd-conn-btn--disconnect"
          @click="disconnect"
        >
          <span class="nd-spinner" />
          取消
        </button>
        <button
          v-else
          type="button"
          class="nd-conn-btn nd-conn-btn--disconnect"
          @click="disconnect"
        >
          断开
        </button>

        <button
          type="button"
          class="nd-save-btn"
          :class="{ 'is-dirty': dirty }"
          title="保存 (Ctrl/Cmd + S)"
          @click="emit('save')"
        >
          保存<span v-if="dirty" class="nd-dirty-dot" />
        </button>
      </div>

      <!-- Variable Preview -->
      <div v-if="urlHasVars" class="nd-var-preview">
        <span class="nd-var-preview-label">解析预览</span>
        <code class="nd-var-preview-url">{{ resolvedUrlPreview }}</code>
      </div>

      <!-- Sub-tabs -->
      <div class="nd-subtabs">
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: configTab === 'message' }"
          @click="configTab = 'message'"
        >
          消息发送
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: configTab === 'params' }"
          @click="configTab = 'params'"
        >
          Params
          <span v-if="activeParamCount > 0" class="nd-badge">{{ activeParamCount }}</span>
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: configTab === 'headers' }"
          @click="configTab = 'headers'"
        >
          Headers
          <span v-if="activeHeaderCount > 0" class="nd-badge">{{ activeHeaderCount }}</span>
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: configTab === 'auth' }"
          @click="configTab = 'auth'"
        >
          Auth
          <span v-if="draft.auth.type !== 'none'" class="nd-dot nd-dot--ok" />
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: configTab === 'settings' }"
          @click="configTab = 'settings'"
        >
          设置
          <span v-if="hasCustomSettings" class="nd-dot nd-dot--warn" />
        </button>
      </div>

      <div class="nd-rt-body">
        <!-- Message Composer -->
        <div v-if="configTab === 'message'" class="nd-composer">
          <div class="nd-composer-bar">
            <div class="nd-pill-group">
              <button
                v-for="fmt in (['json', 'text', 'hex'] as const)"
                :key="fmt"
                type="button"
                class="nd-pill-btn"
                :class="{ active: wsOpts.sendFormat === fmt }"
                @click="updateWsOpts({ sendFormat: fmt })"
              >
                {{ fmt === "json" ? "JSON" : fmt === "text" ? "Text" : "Hex (二进制)" }}
              </button>
            </div>

            <div class="nd-composer-actions">
              <button
                v-if="wsOpts.sendFormat === 'json'"
                type="button"
                class="nd-text-btn"
                @click="formatDraftJson"
              >
                格式化 JSON
              </button>
              <button
                type="button"
                class="nd-mini-btn"
                :disabled="connState !== 'connected'"
                title="发送 WebSocket Ping 控制帧"
                @click="sendPingNow"
              >
                Ping
              </button>
              <button
                type="button"
                class="nd-send-msg-btn"
                :disabled="connState !== 'connected'"
                title="发送消息 (Ctrl/Cmd + Enter)"
                @click="sendMessage"
              >
                发送消息
              </button>
            </div>
          </div>

          <div class="nd-composer-editor">
            <MonacoCodeEditor
              v-if="wsOpts.sendFormat !== 'hex'"
              :model-value="wsOpts.draftMessage"
              :language="wsOpts.sendFormat === 'json' ? 'json' : 'plaintext'"
              @update:model-value="updateWsOpts({ draftMessage: $event })"
              @submit="sendMessage"
            />
            <textarea
              v-else
              class="nd-hex-textarea"
              :value="wsOpts.draftMessage"
              placeholder="输入十六进制字节，例如 48 65 6C 6C 6F 或 0x01 0x02 0xFF"
              spellcheck="false"
              @input="updateWsOpts({ draftMessage: ($event.target as HTMLTextAreaElement).value })"
              @keydown.ctrl.enter.prevent="sendMessage"
              @keydown.meta.enter.prevent="sendMessage"
            />
          </div>
        </div>

        <!-- Params -->
        <KeyValueTable
          v-else-if="configTab === 'params'"
          :model-value="draft.params"
          key-label="参数名"
          value-label="参数值"
          hint="握手 URL 查询参数，与地址栏双向同步"
          bulk-separator="="
          @update:model-value="handleParamsUpdate"
        />

        <!-- Headers -->
        <KeyValueTable
          v-else-if="configTab === 'headers'"
          :model-value="draft.headers"
          key-label="Header"
          value-label="Value"
          hint="后端代连可自由发送 Cookie、Authorization、Origin 等自定义握手头"
          bulk-separator=": "
          :suggestions="COMMON_HEADERS"
          @update:model-value="updateDraft({ headers: $event })"
        />

        <!-- Auth -->
        <div v-else-if="configTab === 'auth'" class="nd-auth-panel">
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
              placeholder="支持 {{token}}"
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

        <!-- Settings -->
        <div v-else-if="configTab === 'settings'" class="nd-settings-grid">
          <div class="nd-setting-card">
            <strong>Subprotocols (Sec-WebSocket-Protocol)</strong>
            <span>多个子协议可用逗号分隔，例如 graphql-ws, chat</span>
            <input
              type="text"
              class="nd-finput"
              :value="wsOpts.subprotocols"
              placeholder="可选"
              @input="updateWsOpts({ subprotocols: ($event.target as HTMLInputElement).value })"
            />
          </div>
          <div class="nd-setting-card">
            <strong>校验 TLS 证书</strong>
            <span>调试自签 wss:// 服务时可关闭</span>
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
            <span>支持 http://、socks5h:// 以及 <span v-pre>{{变量}}</span></span>
            <input
              type="text"
              class="nd-finput"
              :value="draft.settings.proxy"
              placeholder="留空直连"
              @input="updateDraft({ settings: { ...draft.settings, proxy: ($event.target as HTMLInputElement).value } })"
            />
          </div>
          <div class="nd-setting-card">
            <strong>自动定时 Ping 心跳</strong>
            <span>连接后自动按间隔发送 Ping 保活</span>
            <div class="nd-inline-row">
              <label class="nd-switch">
                <input
                  type="checkbox"
                  :checked="wsOpts.autoPing"
                  @change="updateWsOpts({ autoPing: ($event.target as HTMLInputElement).checked })"
                />
                <span>启用</span>
              </label>
              <input
                type="number"
                class="nd-finput"
                style="width: 110px"
                :min="1000"
                :step="1000"
                :value="pingIntervalDraft"
                @input="handlePingIntervalInput(($event.target as HTMLInputElement).value)"
                @blur="commitPingInterval"
                @change="commitPingInterval"
              />
              <span style="font-size: 12px; color: #64748b">ms</span>
            </div>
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
      @dblclick="splitRatio = 44"
    >
      <span class="nd-splitter-handle" />
    </div>

    <!-- Lower / Right Pane: Realtime Stream -->
    <div class="nd-rt-pane" :style="secondPaneStyle">
      <div class="nd-stream-header">
        <div class="nd-stream-status">
          <span class="nd-status-dot" :class="`is-${connState}`" />
          <strong>
            {{
              connState === "connected"
                ? `已连接 ${uptimeText}`
                : connState === "connecting"
                  ? "连接中…"
                  : "未连接"
            }}
          </strong>
          <span v-if="remoteEndpoint" class="nd-meta-muted">{{ remoteEndpoint }}</span>
          <span class="nd-meta-muted">↓ {{ stats.inCount }} ({{ formatBytes(stats.inBytes) }})</span>
          <span class="nd-meta-muted">↑ {{ stats.outCount }} ({{ formatBytes(stats.outBytes) }})</span>
        </div>

        <div class="nd-stream-actions">
          <button
            type="button"
            class="nd-mini-btn"
            :class="{ active: streamView === 'messages' }"
            @click="streamView = 'messages'"
          >
            消息流 ({{ messages.length }})
          </button>
          <button
            type="button"
            class="nd-mini-btn"
            :class="{ active: streamView === 'handshake' }"
            @click="streamView = 'handshake'"
          >
            握手头 ({{ handshakeHeaders.length }})
          </button>
          <button type="button" class="nd-mini-btn" :disabled="messages.length === 0" @click="exportLogs">
            导出
          </button>
          <button type="button" class="nd-mini-btn" :disabled="messages.length === 0" @click="clearMessages">
            清空
          </button>
        </div>
      </div>

      <!-- Handshake Headers View -->
      <div v-if="streamView === 'handshake'" class="nd-handshake-scroll">
        <div v-if="handshakeHeaders.length === 0" class="nd-empty-box">
          建立连接后将在此展示 HTTP 101 握手响应头。
        </div>
        <table v-else class="nd-info-table">
          <thead>
            <tr>
              <th style="width: 34%">Header</th>
              <th>Value</th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="(h, idx) in handshakeHeaders" :key="idx">
              <td class="mono bold">{{ h.key }}</td>
              <td class="mono break-all">{{ h.value }}</td>
            </tr>
          </tbody>
        </table>
      </div>

      <!-- Messages Timeline View -->
      <template v-else>
        <div class="nd-filter-bar">
          <div class="nd-pill-group">
            <button
              v-for="f in dirFilters"
              :key="f.value"
              type="button"
              class="nd-pill-btn"
              :class="{ active: dirFilter === f.value }"
              @click="dirFilter = f.value"
            >
              {{ f.label }}
            </button>
          </div>
          <input v-model="searchText" type="text" class="nd-search-sm" placeholder="搜索消息内容…" />
          <label class="nd-auto-scroll">
            <input v-model="autoScroll" type="checkbox" />
            <span>自动滚动</span>
          </label>
        </div>

        <div ref="msgListRef" class="nd-msg-list">
          <div v-if="filteredMessages.length === 0" class="nd-empty-box">
            {{ messages.length === 0 ? "点击「连接」建立 WebSocket 会话，收发消息将实时显示在这里。" : "无匹配的消息记录" }}
          </div>

          <div
            v-for="item in filteredMessages"
            :key="item.id"
            class="nd-msg-item"
            :class="[`is-${item.direction}`, { 'is-expanded': expandedId === item.id }]"
          >
            <div class="nd-msg-row" @click="toggleExpand(item.id)">
              <span class="nd-dir-icon" :class="`is-${item.direction}`">
                {{ item.direction === "in" ? "↓" : item.direction === "out" ? "↑" : "•" }}
              </span>
              <span class="nd-frame-tag">{{ item.frameType.toUpperCase() }}</span>
              <span class="nd-msg-preview">{{ item.preview }}</span>
              <span v-if="item.size > 0" class="nd-msg-size">{{ formatBytes(item.size) }}</span>
              <span class="nd-msg-time">{{ formatShortClock(item.timestamp) }}</span>
            </div>

            <!-- Expanded Inspector -->
            <div v-if="expandedId === item.id" class="nd-msg-detail">
              <div class="nd-detail-bar">
                <div class="nd-pill-group">
                  <button
                    type="button"
                    class="nd-pill-btn"
                    :class="{ active: inspectMode === 'pretty' }"
                    @click="inspectMode = 'pretty'"
                  >
                    Pretty
                  </button>
                  <button
                    type="button"
                    class="nd-pill-btn"
                    :class="{ active: inspectMode === 'raw' }"
                    @click="inspectMode = 'raw'"
                  >
                    Raw
                  </button>
                  <button
                    v-if="item.base64"
                    type="button"
                    class="nd-pill-btn"
                    :class="{ active: inspectMode === 'hex' }"
                    @click="inspectMode = 'hex'"
                  >
                    Hex Dump
                  </button>
                </div>
                <button type="button" class="nd-text-btn" @click="copyMessage(item)">复制内容</button>
              </div>
              <pre class="nd-detail-pre">{{ renderDetailText(item) }}</pre>
            </div>
          </div>
        </div>
      </template>
    </div>
  </div>
</template>

<script setup lang="ts">
import { useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, reactive, ref, watch } from "vue";
import { writeClipboard } from "@/utils/clipboard";
import KeyValueTable from "./KeyValueTable.vue";
import MonacoCodeEditor from "./MonacoCodeEditor.vue";
import {
  base64ToHexDump,
  formatShortClock,
  RealtimeDebugClient,
  tryFormatJson,
  type RealtimeBridgeEvent,
} from "./realtimeClient";
import {
  applyParamsToUrl,
  COMMON_HEADERS,
  createDefaultWsOptions,
  formatBytes,
  parseParamsFromUrl,
  substitutePreview,
  type NetDebugAuth,
  type NetDebugHeaderItem,
  type NetDebugKeyValue,
  type NetDebugRequestDraft,
  type NetDebugWsOptions,
} from "./types";

interface WsLogEntry {
  id: number;
  direction: "in" | "out" | "sys" | "err";
  frameType: string;
  text: string;
  base64: string;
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
const splitRatio = ref(44);
const resizing = ref(false);

const configTab = ref<"message" | "params" | "headers" | "auth" | "settings">("message");
const streamView = ref<"messages" | "handshake">("messages");
const connState = ref<"disconnected" | "connecting" | "connected">("disconnected");
const remoteEndpoint = ref("");
const handshakeHeaders = ref<NetDebugHeaderItem[]>([]);
const messages = ref<WsLogEntry[]>([]);
const expandedId = ref<number | null>(null);
const inspectMode = ref<"pretty" | "raw" | "hex">("pretty");
const dirFilter = ref<"all" | "in" | "out" | "sys">("all");
const searchText = ref("");
const autoScroll = ref(true);
const msgListRef = ref<HTMLElement | null>(null);

const stats = reactive({ inCount: 0, inBytes: 0, outCount: 0, outBytes: 0 });
const connectedSince = ref<number | null>(null);
const uptimeSec = ref(0);
let uptimeTimer: number | null = null;
let pingTimer: number | null = null;
let seq = 1;

const wsOpts = computed<NetDebugWsOptions>(() => ({
  ...createDefaultWsOptions(),
  ...(props.draft.wsOptions || {}),
}));
const pingIntervalDraft = ref(String(wsOpts.value.pingIntervalMs));

watch(
  () => wsOpts.value.pingIntervalMs,
  (val) => {
    if (String(val) !== pingIntervalDraft.value && pingIntervalDraft.value.trim() !== "") {
      pingIntervalDraft.value = String(val);
    }
  },
);

function handlePingIntervalInput(raw: string) {
  pingIntervalDraft.value = raw;
  const trimmed = raw.trim();
  if (!trimmed) return;
  const n = Number(trimmed);
  if (Number.isFinite(n) && n >= 1000) {
    updateWsOpts({ pingIntervalMs: Math.round(n) });
  }
}

function commitPingInterval() {
  const n = Number(pingIntervalDraft.value.trim());
  const clamped = Number.isFinite(n) && n > 0 ? Math.max(1000, Math.round(n)) : 15000;
  pingIntervalDraft.value = String(clamped);
  if (clamped !== wsOpts.value.pingIntervalMs) {
    updateWsOpts({ pingIntervalMs: clamped });
  }
}

const authOptions: Array<{ value: NetDebugAuth["type"]; label: string }> = [
  { value: "none", label: "无鉴权" },
  { value: "bearer", label: "Bearer Token" },
  { value: "basic", label: "Basic Auth" },
  { value: "apikey", label: "API Key" },
];

const dirFilters = [
  { value: "all" as const, label: "全部" },
  { value: "in" as const, label: "↓ 收到" },
  { value: "out" as const, label: "↑ 发出" },
  { value: "sys" as const, label: "系统" },
];

const activeParamCount = computed(() => props.draft.params.filter((p) => p.enabled && (p.key || p.value)).length);
const activeHeaderCount = computed(() => props.draft.headers.filter((h) => h.enabled && h.key.trim()).length);
const hasCustomSettings = computed(
  () => !props.draft.settings.verifyTls || Boolean(props.draft.settings.proxy.trim()) || Boolean(wsOpts.value.subprotocols.trim()) || wsOpts.value.autoPing,
);
const urlHasVars = computed(() => /\{\{[^}]+\}\}/.test(props.draft.url));
const resolvedUrlPreview = computed(() => substitutePreview(props.draft.url, props.resolvedVars));

const uptimeText = computed(() => {
  const s = uptimeSec.value;
  const mm = String(Math.floor(s / 60)).padStart(2, "0");
  const ss = String(s % 60).padStart(2, "0");
  return `${mm}:${ss}`;
});

const firstPaneStyle = computed(() => (props.isMobile ? undefined : { flexBasis: `${splitRatio.value}%` }));
const secondPaneStyle = computed(() => (props.isMobile ? undefined : { flexBasis: `${100 - splitRatio.value}%` }));

const filteredMessages = computed(() => {
  const q = searchText.value.trim().toLowerCase();
  return messages.value.filter((m) => {
    if (dirFilter.value === "in" && m.direction !== "in") return false;
    if (dirFilter.value === "out" && m.direction !== "out") return false;
    if (dirFilter.value === "sys" && m.direction !== "sys" && m.direction !== "err") return false;
    if (q && !m.text.toLowerCase().includes(q) && !m.frameType.toLowerCase().includes(q)) return false;
    return true;
  });
});

function pushLog(entry: Omit<WsLogEntry, "id" | "preview">) {
  const singleLine = entry.text.replace(/\s+/g, " ").trim();
  const preview = singleLine.length > 160 ? `${singleLine.slice(0, 160)}…` : singleLine || `(${entry.size} 字节)`;
  messages.value.push({ ...entry, id: seq++, preview });
  if (messages.value.length > 2000) {
    messages.value.splice(0, messages.value.length - 2000);
  }
  if (autoScroll.value) {
    nextTick(() => {
      if (msgListRef.value) msgListRef.value.scrollTop = msgListRef.value.scrollHeight;
    });
  }
}

function stopPingTimer() {
  if (pingTimer !== null) {
    window.clearInterval(pingTimer);
    pingTimer = null;
  }
}

function syncPingTimer() {
  stopPingTimer();
  if (connState.value === "connected" && wsOpts.value.autoPing && wsOpts.value.pingIntervalMs >= 1000) {
    pingTimer = window.setInterval(() => {
      if (connState.value === "connected") {
        client.sendPing(wsOpts.value.pingPayload || "");
      }
    }, wsOpts.value.pingIntervalMs);
  }
}

function stopTimers() {
  if (uptimeTimer !== null) {
    window.clearInterval(uptimeTimer);
    uptimeTimer = null;
  }
  stopPingTimer();
}

function startTimers() {
  stopTimers();
  connectedSince.value = Date.now();
  uptimeSec.value = 0;
  uptimeTimer = window.setInterval(() => {
    if (connectedSince.value) uptimeSec.value = Math.floor((Date.now() - connectedSince.value) / 1000);
  }, 1000);
  syncPingTimer();
}

const client = new RealtimeDebugClient(
  (ev: RealtimeBridgeEvent) => {
    const ts = ev.timestamp || new Date().toISOString();
    if (ev.type === "connected") {
      connState.value = "connected";
      emit("status-change", true);
      handshakeHeaders.value = ev.headers || [];
      remoteEndpoint.value = ev.remoteIp ? `${ev.remoteIp}${ev.remotePort ? `:${ev.remotePort}` : ""}` : "";
      configTab.value = "message";
      startTimers();
      pushLog({
        direction: "sys",
        frameType: "open",
        text: `已连接到 ${ev.url || props.draft.url} (${ev.statusCode || 101} ${ev.statusText || "Switching Protocols"})`,
        base64: "",
        size: 0,
        timestamp: ts,
      });
    } else if (ev.type === "message") {
      const dir = ev.direction === "out" ? "out" : "in";
      const size = ev.size || 0;
      if (dir === "in") {
        stats.inCount++;
        stats.inBytes += size;
      } else {
        stats.outCount++;
        stats.outBytes += size;
      }
      pushLog({
        direction: dir,
        frameType: ev.frameType || "text",
        text: ev.text || "",
        base64: ev.base64 || "",
        size,
        timestamp: ts,
      });
    } else if (ev.type === "error") {
      if (connState.value === "connecting") {
        connState.value = "disconnected";
        emit("status-change", false);
        stopTimers();
      }
      if (ev.headers && ev.headers.length > 0) handshakeHeaders.value = ev.headers;
      pushLog({
        direction: "err",
        frameType: "error",
        text: ev.message || "发生错误",
        base64: "",
        size: 0,
        timestamp: ts,
      });
    } else if (ev.type === "closed") {
      connState.value = "disconnected";
      emit("status-change", false);
      stopTimers();
      pushLog({
        direction: "sys",
        frameType: "close",
        text: ev.code ? `连接已关闭 (Code ${ev.code}: ${ev.reason || ""})` : ev.reason || "连接已关闭",
        base64: "",
        size: 0,
        timestamp: ts,
      });
    }
  },
  () => {
    if (connState.value !== "disconnected") {
      connState.value = "disconnected";
      emit("status-change", false);
      stopTimers();
    }
  },
);

watch(
  () => [wsOpts.value.autoPing, wsOpts.value.pingIntervalMs],
  () => {
    if (connState.value === "connected") syncPingTimer();
  },
);

onBeforeUnmount(() => {
  stopTimers();
  client.dispose();
});

function updateDraft(patch: Partial<NetDebugRequestDraft>) {
  emit("update:draft", { ...props.draft, ...patch });
}

function updateWsOpts(patch: Partial<NetDebugWsOptions>) {
  updateDraft({ wsOptions: { ...wsOpts.value, ...patch } });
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
    message.warning("请先输入 WebSocket 地址");
    return;
  }
  connState.value = "connecting";
  handshakeHeaders.value = [];
  remoteEndpoint.value = "";
  client.connect({
    mode: "websocket",
    environmentId: props.activeEnvId,
    config: {
      url: props.draft.url,
      params: props.draft.params,
      headers: props.draft.headers,
      auth: props.draft.auth,
      subprotocols: wsOpts.value.subprotocols,
      settings: props.draft.settings,
    },
  });
}

function disconnect() {
  client.disconnect("websocket");
}

function sendMessage() {
  if (connState.value !== "connected") {
    message.warning("请先建立 WebSocket 连接");
    return;
  }
  const fmt = wsOpts.value.sendFormat === "hex" ? "hex" : "text";
  client.sendData({ format: fmt, data: wsOpts.value.draftMessage || "" });
}

function sendPingNow() {
  if (connState.value !== "connected") return;
  client.sendPing(wsOpts.value.pingPayload || "");
}

function formatDraftJson() {
  const res = tryFormatJson(wsOpts.value.draftMessage);
  if (res.ok) {
    updateWsOpts({ draftMessage: res.formatted });
  } else {
    message.error("当前内容不是合法 JSON");
  }
}

function toggleExpand(id: number) {
  expandedId.value = expandedId.value === id ? null : id;
}

function renderDetailText(item: WsLogEntry): string {
  if (inspectMode.value === "hex" && item.base64) {
    return base64ToHexDump(item.base64);
  }
  if (inspectMode.value === "pretty") {
    return tryFormatJson(item.text).formatted;
  }
  return item.text;
}

async function copyMessage(item: WsLogEntry) {
  const ok = await writeClipboard(renderDetailText(item));
  if (ok) message.success("已复制");
  else message.error("复制失败，请手动复制");
}

function clearMessages() {
  messages.value = [];
  expandedId.value = null;
  stats.inCount = 0;
  stats.inBytes = 0;
  stats.outCount = 0;
  stats.outBytes = 0;
}

function exportLogs() {
  const lines = messages.value.map(
    (m) => `[${m.timestamp}] [${m.direction.toUpperCase()}/${m.frameType.toUpperCase()}] (${m.size}B)\n${m.text}\n`,
  );
  const blob = new Blob([lines.join("\n")], { type: "text/plain;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = `ws-log-${Date.now()}.txt`;
  a.click();
  URL.revokeObjectURL(url);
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

defineExpose({ triggerPrimaryAction: () => (connState.value === "connected" ? sendMessage() : connect()) });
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

.nd-ws-top {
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
  border-color: #9333ea;
  box-shadow: 0 0 0 3px rgba(147, 51, 234, 0.12);
}

.nd-proto-badge {
  padding: 0 12px;
  height: 100%;
  display: inline-flex;
  align-items: center;
  font-size: 12.5px;
  font-weight: 800;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-proto-badge--ws {
  color: #9333ea;
}

.nd-url-input {
  flex: 1;
  min-width: 0;
  height: 100%;
  border: none;
  background: transparent;
  padding: 0 10px;
  font-size: 13.5px;
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  outline: none;
}

.nd-url-input:disabled {
  color: #64748b;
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
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 6px;
  flex-shrink: 0;
}

.nd-conn-btn--connect {
  background: #9333ea;
}

.nd-conn-btn--connect:hover:not(:disabled) {
  background: #7e22ce;
}

.nd-conn-btn--connect:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.nd-conn-btn--disconnect {
  background: #dc2626;
}

.nd-conn-btn--disconnect:hover {
  background: #b91c1c;
}

.nd-spinner {
  width: 12px;
  height: 12px;
  border: 2px solid rgba(255, 255, 255, 0.35);
  border-top-color: #ffffff;
  border-radius: 50%;
  animation: nd-spin 0.7s linear infinite;
}

@keyframes nd-spin {
  to {
    transform: rotate(360deg);
  }
}

.nd-save-btn {
  height: 38px;
  padding: 0 14px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 8px;
  background: #ffffff;
  color: #334155;
  font-size: 13px;
  font-weight: 500;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  flex-shrink: 0;
}

.nd-save-btn.is-dirty {
  border-color: rgba(147, 51, 234, 0.45);
  color: #7e22ce;
}

.nd-dirty-dot {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: #9333ea;
}

.nd-var-preview {
  margin: 0 14px 6px;
  padding: 4px 10px;
  border-radius: 6px;
  background: #f1f5f9;
  font-size: 12px;
  display: flex;
  gap: 8px;
  flex-shrink: 0;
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
  align-items: center;
  gap: 2px;
  padding: 0 14px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
  flex-shrink: 0;
  overflow-x: auto;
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
  white-space: nowrap;
}

.nd-subtab.active {
  color: #7e22ce;
  font-weight: 600;
}

.nd-subtab.active::after {
  content: "";
  position: absolute;
  left: 8px;
  right: 8px;
  bottom: 0;
  height: 2px;
  background: #9333ea;
}

.nd-badge {
  font-size: 11px;
  padding: 1px 6px;
  border-radius: 10px;
  background: rgba(147, 51, 234, 0.12);
  color: #7e22ce;
  font-weight: 600;
}

.nd-dot {
  width: 6px;
  height: 6px;
  border-radius: 50%;
}

.nd-dot--ok {
  background: #16a34a;
}

.nd-dot--warn {
  background: #f59e0b;
}

.nd-rt-body {
  flex: 1;
  min-height: 0;
  padding: 10px 14px;
  overflow: auto;
  display: flex;
  flex-direction: column;
}

.nd-composer {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-composer-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
  flex-shrink: 0;
}

.nd-composer-actions {
  display: flex;
  align-items: center;
  gap: 8px;
}

.nd-composer-editor {
  flex: 1;
  min-height: 110px;
  display: flex;
  flex-direction: column;
}

.nd-hex-textarea {
  flex: 1;
  width: 100%;
  resize: none;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  padding: 10px;
  font-size: 13px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  outline: none;
}

.nd-send-msg-btn {
  height: 30px;
  padding: 0 14px;
  border: none;
  border-radius: 6px;
  background: #2563eb;
  color: #ffffff;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
}

.nd-send-msg-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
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
  font-weight: 500;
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

.nd-mini-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.nd-mini-btn.active {
  border-color: #9333ea;
  color: #7e22ce;
  background: #faf5ff;
}

.nd-text-btn {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  cursor: pointer;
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
  color: #334155;
}

.nd-finput {
  height: 34px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 6px;
  padding: 0 10px;
  font-size: 13px;
  background: #ffffff;
  outline: none;
}

.nd-settings-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(240px, 1fr));
  gap: 10px;
  max-width: 760px;
}

.nd-setting-card {
  border: 1px solid rgba(48, 67, 86, 0.12);
  border-radius: 8px;
  padding: 10px 12px;
  background: #fafcfd;
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.nd-setting-card strong {
  font-size: 13px;
}

.nd-setting-card span {
  font-size: 12px;
  color: #64748b;
}

.nd-switch {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  font-size: 12.5px;
  cursor: pointer;
}

.nd-inline-row {
  display: flex;
  align-items: center;
  gap: 8px;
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
  flex-shrink: 0;
}

.nd-stream-status {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12.5px;
  flex-wrap: wrap;
}

.nd-status-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #94a3b8;
}

.nd-status-dot.is-connected {
  background: #16a34a;
  box-shadow: 0 0 0 3px rgba(22, 163, 74, 0.2);
}

.nd-status-dot.is-connecting {
  background: #f59e0b;
}

.nd-meta-muted {
  color: #64748b;
  font-size: 12px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-stream-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}

.nd-filter-bar {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 7px 14px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
  flex-wrap: wrap;
  flex-shrink: 0;
}

.nd-search-sm {
  height: 28px;
  width: 200px;
  max-width: 100%;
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
  cursor: pointer;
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
  overflow: hidden;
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

.nd-msg-row:hover {
  background: rgba(37, 99, 235, 0.03);
}

.nd-dir-icon {
  font-weight: 800;
  width: 14px;
  text-align: center;
  flex-shrink: 0;
}

.nd-dir-icon.is-in {
  color: #16a34a;
}

.nd-dir-icon.is-out {
  color: #2563eb;
}

.nd-dir-icon.is-err {
  color: #dc2626;
}

.nd-dir-icon.is-sys {
  color: #64748b;
}

.nd-frame-tag {
  font-size: 10.5px;
  font-weight: 700;
  padding: 1px 5px;
  border-radius: 4px;
  background: #f1f5f9;
  color: #475569;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.nd-msg-preview {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #0f172a;
}

.nd-msg-size,
.nd-msg-time {
  font-size: 11px;
  color: #94a3b8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.nd-msg-detail {
  border-top: 1px solid rgba(48, 67, 86, 0.08);
  padding: 8px 10px;
  background: #fafcfd;
}

.nd-detail-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  margin-bottom: 6px;
}

.nd-detail-pre {
  margin: 0;
  padding: 8px 10px;
  border-radius: 5px;
  background: #ffffff;
  border: 1px solid rgba(48, 67, 86, 0.1);
  font-size: 12px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  white-space: pre-wrap;
  word-break: break-all;
  max-height: 280px;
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

.nd-info-table th {
  background: #f8fafc;
  color: #475569;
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
  text-align: center;
  padding: 20px;
}

@media (max-width: 760px) {
  .nd-ws-top {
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

  .nd-composer-actions {
    flex-wrap: wrap;
  }

  .nd-stream-header {
    padding: 8px 10px;
  }

  .nd-stream-actions {
    flex-wrap: wrap;
    width: 100%;
  }

  .nd-filter-bar {
    padding: 7px 10px;
  }

  .nd-search-sm {
    flex: 1 1 160px;
    width: auto;
  }

  .nd-auto-scroll {
    margin-left: 0;
  }
}
</style>
