<template>
  <div
    ref="splitRef"
    class="nd-rt-split"
    :class="[
      isMobile ? 'is-stacked' : splitLayout === 'horizontal' ? 'is-horizontal' : 'is-vertical',
      { 'is-resizing': resizing },
    ]"
  >
    <!-- Upper / Left: Target & Payload Composer -->
    <div class="nd-rt-pane" :style="firstPaneStyle">
      <div class="nd-sock-top">
        <div class="nd-url-composite">
          <select
            class="nd-transport-select"
            :value="sockOpts.transport"
            :style="{ color: methodColor(sockOpts.transport.toUpperCase(), 'socket') }"
            :disabled="connState !== 'disconnected'"
            @change="handleTransportChange(($event.target as HTMLSelectElement).value as SocketTransport)"
          >
            <option value="tcp">TCP</option>
            <option value="tls">TLS</option>
            <option value="udp">UDP</option>
          </select>

          <input
            type="text"
            class="nd-host-input"
            :value="sockOpts.host"
            :disabled="connState !== 'disconnected'"
            placeholder="主机 IP 或域名，支持 {{host}}"
            spellcheck="false"
            @input="updateSockOpts({ host: ($event.target as HTMLInputElement).value })"
            @keydown.enter.exact.prevent="connState === 'disconnected' ? connect() : undefined"
          />

          <span class="nd-colon">:</span>

          <input
            type="number"
            class="nd-port-input"
            :value="portDraft"
            :min="1"
            :max="65535"
            :disabled="connState !== 'disconnected'"
            placeholder="端口"
            @input="handlePortInput(($event.target as HTMLInputElement).value)"
            @blur="commitPort"
            @change="commitPort"
            @keydown.enter.exact.prevent="connState === 'disconnected' ? connect() : undefined"
          />
        </div>

        <button
          v-if="connState === 'disconnected'"
          type="button"
          class="nd-conn-btn nd-conn-btn--sock"
          :disabled="!sockOpts.host.trim() || sockOpts.port <= 0"
          @click="connect"
        >
          {{ sockOpts.transport === "udp" ? "打开会话" : "连接" }}
        </button>
        <button v-else type="button" class="nd-conn-btn nd-conn-btn--stop" @click="disconnect">
          断开
        </button>

        <button type="button" class="nd-save-btn" :class="{ 'is-dirty': dirty }" @click="emit('save')">
          保存<span v-if="dirty" class="nd-dirty-dot" />
        </button>
      </div>

      <!-- Composer Controls -->
      <div class="nd-subtabs">
        <button type="button" class="nd-subtab" :class="{ active: panelTab === 'send' }" @click="panelTab = 'send'">
          数据发送
        </button>
        <button type="button" class="nd-subtab" :class="{ active: panelTab === 'settings' }" @click="panelTab = 'settings'">
          连接设置
        </button>
      </div>

      <div class="nd-rt-body">
        <div v-if="panelTab === 'send'" class="nd-composer">
          <div class="nd-composer-bar">
            <div class="nd-pill-group">
              <button
                type="button"
                class="nd-pill-btn"
                :class="{ active: sockOpts.sendFormat === 'text' }"
                @click="updateSockOpts({ sendFormat: 'text' })"
              >
                UTF-8 文本
              </button>
              <button
                type="button"
                class="nd-pill-btn"
                :class="{ active: sockOpts.sendFormat === 'hex' }"
                @click="updateSockOpts({ sendFormat: 'hex' })"
              >
                Hex 十六进制
              </button>
            </div>

            <div class="nd-composer-actions">
              <select
                v-if="sockOpts.sendFormat === 'text'"
                class="nd-mini-select"
                :value="sockOpts.lineEnding"
                title="自动追加行尾"
                @change="updateSockOpts({ lineEnding: ($event.target as HTMLSelectElement).value as 'none' | 'lf' | 'crlf' })"
              >
                <option value="none">不加换行</option>
                <option value="lf">末尾加 \n (LF)</option>
                <option value="crlf">末尾加 \r\n (CRLF)</option>
              </select>

              <label class="nd-loop-toggle" title="按设定间隔定时发送">
                <input
                  type="checkbox"
                  :checked="sockOpts.autoSend"
                  @change="updateSockOpts({ autoSend: ($event.target as HTMLInputElement).checked })"
                />
                <span>循环发送</span>
              </label>
              <input
                v-if="sockOpts.autoSend"
                type="number"
                class="nd-mini-num"
                :min="200"
                :step="500"
                :value="autoSendIntervalDraft"
                title="循环发送间隔 (ms)"
                @input="handleAutoSendIntervalInput(($event.target as HTMLInputElement).value)"
                @blur="commitAutoSendInterval"
                @change="commitAutoSendInterval"
              />

              <button
                type="button"
                class="nd-send-msg-btn"
                :disabled="connState !== 'connected'"
                title="发送报文 (Ctrl/Cmd + Enter)"
                @click="sendNow"
              >
                发送
              </button>
            </div>
          </div>

          <textarea
            class="nd-sock-textarea"
            :value="sockOpts.draftMessage"
            :placeholder="
              sockOpts.sendFormat === 'hex'
                ? '输入十六进制字节，例如 47 45 54 20 2F 20 48 54 54 50 2F 31 2E 31 0D 0A 0D 0A'
                : '输入要发送的原始文本报文，支持 {{变量}}（例如 PING 或 GET / HTTP/1.1）'
            "
            spellcheck="false"
            @input="updateSockOpts({ draftMessage: ($event.target as HTMLTextAreaElement).value })"
            @keydown.ctrl.enter.prevent="sendNow"
            @keydown.meta.enter.prevent="sendNow"
          />
        </div>

        <div v-else class="nd-settings-grid">
          <div class="nd-setting-card">
            <strong>连接超时 (毫秒)</strong>
            <input
              type="number"
              class="nd-finput"
              :min="1000"
              :max="120000"
              :step="1000"
              :value="timeoutDraft"
              @input="handleTimeoutInput(($event.target as HTMLInputElement).value)"
              @blur="commitTimeout"
              @change="commitTimeout"
            />
          </div>
          <div v-if="sockOpts.transport === 'tls'" class="nd-setting-card">
            <strong>校验 TLS 服务端证书</strong>
            <span>调试自签证书 TLS 服务时可关闭</span>
            <label class="nd-switch">
              <input
                type="checkbox"
                :checked="draft.settings.verifyTls"
                @change="updateDraft({ settings: { ...draft.settings, verifyTls: ($event.target as HTMLInputElement).checked } })"
              />
              <span>{{ draft.settings.verifyTls ? "已开启" : "已跳过校验" }}</span>
            </label>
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
      @dblclick="splitRatio = 40"
    >
      <span class="nd-splitter-handle" />
    </div>

    <!-- Lower / Right: Realtime Socket Stream -->
    <div class="nd-rt-pane" :style="secondPaneStyle">
      <div class="nd-stream-header">
        <div class="nd-stream-status">
          <span class="nd-status-dot" :class="`is-${connState}`" />
          <strong>
            {{
              connState === "connected"
                ? sockOpts.transport === "udp"
                  ? "UDP 就绪"
                  : "已连接"
                : connState === "connecting"
                  ? "连接中…"
                  : "未连接"
            }}
          </strong>
          <span v-if="peerInfo" class="nd-meta-muted">{{ peerInfo }}</span>
          <span v-if="tlsBadge" class="nd-tls-chip">{{ tlsBadge }}</span>
          <span class="nd-meta-muted">RX {{ formatBytes(stats.inBytes) }}</span>
          <span class="nd-meta-muted">TX {{ formatBytes(stats.outBytes) }}</span>
        </div>

        <div class="nd-stream-actions">
          <div class="nd-pill-group">
            <button type="button" class="nd-pill-btn" :class="{ active: displayMode === 'text' }" @click="displayMode = 'text'">
              UTF-8
            </button>
            <button type="button" class="nd-pill-btn" :class="{ active: displayMode === 'hex' }" @click="displayMode = 'hex'">
              Hex
            </button>
            <button type="button" class="nd-pill-btn" :class="{ active: displayMode === 'hexdump' }" @click="displayMode = 'hexdump'">
              Hex Dump
            </button>
          </div>
          <label class="nd-auto-scroll">
            <input v-model="autoScroll" type="checkbox" />
            <span>自动滚动</span>
          </label>
          <button type="button" class="nd-mini-btn" :disabled="packets.length === 0" @click="exportLogs">导出</button>
          <button type="button" class="nd-mini-btn" :disabled="packets.length === 0" @click="clearPackets">清空</button>
        </div>
      </div>

      <div ref="logListRef" class="nd-msg-list">
        <div v-if="packets.length === 0" class="nd-empty-box">
          建立 {{ sockOpts.transport.toUpperCase() }} 连接后，收发的原始报文将实时展示在这里。
        </div>

        <div
          v-for="pkt in packets"
          :key="pkt.id"
          class="nd-pkt-card"
          :class="`is-${pkt.direction}`"
        >
          <div class="nd-pkt-head">
            <span class="nd-pkt-dir" :class="`is-${pkt.direction}`">
              {{ pkt.direction === "in" ? "↓ 接收" : pkt.direction === "out" ? "↑ 发送" : pkt.direction === "err" ? "✕ 错误" : "• 系统" }}
            </span>
            <span v-if="pkt.peer" class="nd-meta-muted">{{ pkt.peer }}</span>
            <span v-if="pkt.size > 0" class="nd-meta-muted">{{ formatBytes(pkt.size) }}</span>
            <span class="nd-msg-time">{{ formatShortClock(pkt.timestamp) }}</span>
            <button type="button" class="nd-text-btn" @click="copyPacket(pkt)">复制</button>
          </div>
          <pre class="nd-pkt-body">{{ renderPacketBody(pkt) }}</pre>
        </div>
      </div>
    </div>
  </div>
</template>

<script setup lang="ts">
import { useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, reactive, ref, watch } from "vue";
import { writeClipboard } from "@/utils/clipboard";
import {
  base64ToHexDump,
  base64ToHexInline,
  formatShortClock,
  RealtimeDebugClient,
  type RealtimeBridgeEvent,
} from "./realtimeClient";
import {
  createDefaultSocketOptions,
  formatBytes,
  methodColor,
  type NetDebugRequestDraft,
  type NetDebugSocketOptions,
  type SocketTransport,
} from "./types";

interface SocketPacket {
  id: number;
  direction: "in" | "out" | "sys" | "err";
  text: string;
  base64: string;
  size: number;
  peer: string;
  timestamp: string;
}

const props = defineProps<{
  draft: NetDebugRequestDraft;
  dirty: boolean;
  activeEnvId: string;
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
const splitRatio = ref(40);
const resizing = ref(false);

const panelTab = ref<"send" | "settings">("send");
const connState = ref<"disconnected" | "connecting" | "connected">("disconnected");
const displayMode = ref<"text" | "hex" | "hexdump">("text");
const peerInfo = ref("");
const tlsBadge = ref("");
const packets = ref<SocketPacket[]>([]);
const autoScroll = ref(true);
const logListRef = ref<HTMLElement | null>(null);
const stats = reactive({ inBytes: 0, outBytes: 0 });
let seq = 1;
let autoSendTimer: number | null = null;

const sockOpts = computed<NetDebugSocketOptions>(() => ({
  ...createDefaultSocketOptions(),
  ...(props.draft.socketOptions || {}),
}));

const portDraft = ref(sockOpts.value.port > 0 ? String(sockOpts.value.port) : "");
const autoSendIntervalDraft = ref(String(sockOpts.value.autoSendIntervalMs));
const timeoutDraft = ref(String(props.draft.settings.timeoutMs));

watch(
  () => sockOpts.value.port,
  (val) => {
    const next = val > 0 ? String(val) : "";
    if (next !== portDraft.value && portDraft.value.trim() !== "") {
      portDraft.value = next;
    }
  },
);

watch(
  () => sockOpts.value.autoSendIntervalMs,
  (val) => {
    if (String(val) !== autoSendIntervalDraft.value && autoSendIntervalDraft.value.trim() !== "") {
      autoSendIntervalDraft.value = String(val);
    }
  },
);

watch(
  () => props.draft.settings.timeoutMs,
  (val) => {
    if (String(val) !== timeoutDraft.value && timeoutDraft.value.trim() !== "") {
      timeoutDraft.value = String(val);
    }
  },
);

function handlePortInput(raw: string) {
  portDraft.value = raw;
  const trimmed = raw.trim();
  if (!trimmed) {
    updateSockOpts({ port: 0 });
    return;
  }
  const n = Number(trimmed);
  if (Number.isFinite(n) && n >= 1 && n <= 65535) {
    updateSockOpts({ port: Math.round(n) });
  }
}

function commitPort() {
  const trimmed = portDraft.value.trim();
  if (!trimmed) {
    portDraft.value = "";
    updateSockOpts({ port: 0 });
    return;
  }
  const n = Number(trimmed);
  const clamped = Number.isFinite(n) && n > 0 ? Math.min(65535, Math.max(1, Math.round(n))) : 0;
  portDraft.value = clamped > 0 ? String(clamped) : "";
  if (clamped !== sockOpts.value.port) {
    updateSockOpts({ port: clamped });
  }
}

function handleAutoSendIntervalInput(raw: string) {
  autoSendIntervalDraft.value = raw;
  const trimmed = raw.trim();
  if (!trimmed) return;
  const n = Number(trimmed);
  if (Number.isFinite(n) && n >= 200) {
    updateSockOpts({ autoSendIntervalMs: Math.round(n) });
  }
}

function commitAutoSendInterval() {
  const n = Number(autoSendIntervalDraft.value.trim());
  const clamped = Number.isFinite(n) && n > 0 ? Math.max(200, Math.round(n)) : 2000;
  autoSendIntervalDraft.value = String(clamped);
  if (clamped !== sockOpts.value.autoSendIntervalMs) {
    updateSockOpts({ autoSendIntervalMs: clamped });
  }
}

function handleTimeoutInput(raw: string) {
  timeoutDraft.value = raw;
  const trimmed = raw.trim();
  if (!trimmed) return;
  const n = Number(trimmed);
  if (Number.isFinite(n) && n >= 1000 && n <= 120000) {
    updateDraft({ settings: { ...props.draft.settings, timeoutMs: Math.round(n) } });
  }
}

function commitTimeout() {
  const n = Number(timeoutDraft.value.trim());
  const clamped = Number.isFinite(n) && n > 0 ? Math.min(120000, Math.max(1000, Math.round(n))) : 10000;
  timeoutDraft.value = String(clamped);
  if (clamped !== props.draft.settings.timeoutMs) {
    updateDraft({ settings: { ...props.draft.settings, timeoutMs: clamped } });
  }
}

const firstPaneStyle = computed(() => (props.isMobile ? undefined : { flexBasis: `${splitRatio.value}%` }));
const secondPaneStyle = computed(() => (props.isMobile ? undefined : { flexBasis: `${100 - splitRatio.value}%` }));

function stopAutoSend() {
  if (autoSendTimer !== null) {
    window.clearInterval(autoSendTimer);
    autoSendTimer = null;
  }
}

function syncAutoSendTimer() {
  stopAutoSend();
  if (connState.value === "connected" && sockOpts.value.autoSend) {
    const ms = Math.max(200, sockOpts.value.autoSendIntervalMs || 2000);
    autoSendTimer = window.setInterval(() => {
      if (connState.value === "connected" && sockOpts.value.draftMessage) {
        sendNow();
      }
    }, ms);
  }
}

function pushPacket(pkt: Omit<SocketPacket, "id">) {
  packets.value.push({ ...pkt, id: seq++ });
  if (packets.value.length > 2000) packets.value.splice(0, packets.value.length - 2000);
  if (autoScroll.value) {
    nextTick(() => {
      if (logListRef.value) logListRef.value.scrollTop = logListRef.value.scrollHeight;
    });
  }
}

const client = new RealtimeDebugClient(
  (ev: RealtimeBridgeEvent) => {
    const ts = ev.timestamp || new Date().toISOString();
    if (ev.type === "connected") {
      connState.value = "connected";
      emit("status-change", true);
      peerInfo.value = ev.peer || `${sockOpts.value.host}:${sockOpts.value.port}`;
      tlsBadge.value = ev.tls?.version ? `${ev.tls.version}${ev.tls.cipher ? ` · ${ev.tls.cipher}` : ""}` : "";
      syncAutoSendTimer();
      pushPacket({
        direction: "sys",
        text: `已建立 ${sockOpts.value.transport.toUpperCase()} 会话 → ${peerInfo.value}${ev.tls?.subject ? `\n证书: ${ev.tls.subject}` : ""}`,
        base64: "",
        size: 0,
        peer: "",
        timestamp: ts,
      });
    } else if (ev.type === "message") {
      const dir = ev.direction === "out" ? "out" : "in";
      const size = ev.size || 0;
      if (dir === "in") stats.inBytes += size;
      else stats.outBytes += size;
      pushPacket({
        direction: dir,
        text: ev.text || "",
        base64: ev.base64 || "",
        size,
        peer: ev.peer || "",
        timestamp: ts,
      });
    } else if (ev.type === "error") {
      if (connState.value === "connecting") {
        connState.value = "disconnected";
        emit("status-change", false);
        stopAutoSend();
      }
      pushPacket({ direction: "err", text: ev.message || "Socket 错误", base64: "", size: 0, peer: "", timestamp: ts });
    } else if (ev.type === "closed") {
      connState.value = "disconnected";
      emit("status-change", false);
      stopAutoSend();
      pushPacket({ direction: "sys", text: ev.reason || "连接已关闭", base64: "", size: 0, peer: "", timestamp: ts });
    }
  },
  () => {
    if (connState.value !== "disconnected") {
      connState.value = "disconnected";
      emit("status-change", false);
      stopAutoSend();
    }
  },
);

watch(() => [sockOpts.value.autoSend, sockOpts.value.autoSendIntervalMs], syncAutoSendTimer);

onBeforeUnmount(() => {
  stopAutoSend();
  client.dispose();
});

function updateDraft(patch: Partial<NetDebugRequestDraft>) {
  emit("update:draft", { ...props.draft, ...patch });
}

function updateSockOpts(patch: Partial<NetDebugSocketOptions>) {
  const next = { ...sockOpts.value, ...patch };
  updateDraft({
    socketOptions: next,
    method: next.transport.toUpperCase(),
    url: `${next.transport}://${next.host}:${next.port}`,
  });
}

function handleTransportChange(tr: SocketTransport) {
  updateSockOpts({ transport: tr });
}

function connect() {
  if (!sockOpts.value.host.trim() || sockOpts.value.port <= 0) {
    message.warning("请输入有效的主机与端口");
    return;
  }
  connState.value = "connecting";
  peerInfo.value = "";
  tlsBadge.value = "";
  client.connect({
    mode: sockOpts.value.transport,
    environmentId: props.activeEnvId,
    config: {
      host: sockOpts.value.host,
      port: sockOpts.value.port,
      settings: props.draft.settings,
    },
  });
}

function disconnect() {
  stopAutoSend();
  client.disconnect(sockOpts.value.transport);
}

function sendNow() {
  if (connState.value !== "connected") {
    message.warning("请先建立连接");
    return;
  }
  client.sendData({
    format: sockOpts.value.sendFormat,
    data: sockOpts.value.draftMessage || "",
    lineEnding: sockOpts.value.sendFormat === "text" ? sockOpts.value.lineEnding : "none",
  });
}

function renderPacketBody(pkt: SocketPacket): string {
  if (pkt.direction === "sys" || pkt.direction === "err" || !pkt.base64) return pkt.text;
  if (displayMode.value === "hex") return base64ToHexInline(pkt.base64);
  if (displayMode.value === "hexdump") return base64ToHexDump(pkt.base64);
  return pkt.text;
}

async function copyPacket(pkt: SocketPacket) {
  const ok = await writeClipboard(renderPacketBody(pkt));
  if (ok) message.success("已复制");
  else message.error("复制失败，请手动复制");
}

function clearPackets() {
  packets.value = [];
  stats.inBytes = 0;
  stats.outBytes = 0;
}

function exportLogs() {
  const lines = packets.value.map(
    (p) => `[${p.timestamp}] [${p.direction.toUpperCase()}] (${p.size}B)\n${renderPacketBody(p)}\n`,
  );
  const blob = new Blob([lines.join("\n")], { type: "text/plain;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = `${sockOpts.value.transport}-log-${Date.now()}.txt`;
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

defineExpose({ triggerPrimaryAction: () => (connState.value === "connected" ? sendNow() : connect()) });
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
  min-height: 340px;
}

.nd-sock-top {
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
  border-color: #0369a1;
  box-shadow: 0 0 0 3px rgba(3, 105, 161, 0.12);
}

.nd-transport-select {
  height: 100%;
  border: none;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  background: transparent;
  padding: 0 10px;
  font-size: 13px;
  font-weight: 800;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  outline: none;
}

.nd-host-input {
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

.nd-colon {
  color: #94a3b8;
  font-weight: 700;
}

.nd-port-input {
  width: 92px;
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

.nd-conn-btn--sock {
  background: #0369a1;
}

.nd-conn-btn--sock:hover:not(:disabled) {
  background: #075985;
}

.nd-conn-btn--sock:disabled {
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
  background: #0369a1;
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
}

.nd-subtab.active {
  color: #0369a1;
  font-weight: 600;
}

.nd-subtab.active::after {
  content: "";
  position: absolute;
  left: 8px;
  right: 8px;
  bottom: 0;
  height: 2px;
  background: #0369a1;
}

.nd-rt-body {
  flex: 1;
  min-height: 0;
  padding: 10px 14px;
  display: flex;
  flex-direction: column;
  overflow: auto;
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
}

.nd-composer-actions {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.nd-mini-select,
.nd-mini-num {
  height: 28px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  border-radius: 6px;
  padding: 0 7px;
  font-size: 12px;
  background: #ffffff;
  outline: none;
}

.nd-mini-num {
  width: 78px;
}

.nd-loop-toggle {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  font-size: 12px;
  color: #475569;
  cursor: pointer;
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

.nd-sock-textarea {
  flex: 1;
  min-height: 96px;
  width: 100%;
  resize: none;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  padding: 10px 12px;
  font-size: 13px;
  line-height: 1.5;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  outline: none;
}

.nd-sock-textarea:focus {
  border-color: #0369a1;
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
  gap: 6px;
  font-size: 13px;
}

.nd-setting-card span {
  font-size: 12px;
  color: #64748b;
}

.nd-finput {
  height: 34px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 6px;
  padding: 0 10px;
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

.nd-tls-chip {
  font-size: 11px;
  padding: 2px 7px;
  border-radius: 4px;
  background: #e0f2fe;
  color: #0369a1;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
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

.nd-text-btn {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  cursor: pointer;
}

.nd-msg-list {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  padding: 8px 12px 14px;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-pkt-card {
  border: 1px solid rgba(48, 67, 86, 0.12);
  border-radius: 7px;
  background: #ffffff;
  overflow: hidden;
}

.nd-pkt-card.is-in {
  border-left: 3px solid #16a34a;
}

.nd-pkt-card.is-out {
  border-left: 3px solid #2563eb;
}

.nd-pkt-card.is-err {
  border-color: #fecaca;
  border-left: 3px solid #dc2626;
  background: #fef2f2;
}

.nd-pkt-card.is-sys {
  background: #f8fafc;
}

.nd-pkt-head {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 5px 10px;
  background: rgba(15, 23, 42, 0.02);
  border-bottom: 1px solid rgba(48, 67, 86, 0.06);
  font-size: 12px;
}

.nd-pkt-dir {
  font-weight: 700;
}

.nd-pkt-dir.is-in {
  color: #16a34a;
}

.nd-pkt-dir.is-out {
  color: #2563eb;
}

.nd-pkt-dir.is-err {
  color: #dc2626;
}

.nd-pkt-dir.is-sys {
  color: #64748b;
}

.nd-msg-time {
  margin-left: auto;
  font-size: 11px;
  color: #94a3b8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-pkt-body {
  margin: 0;
  padding: 8px 10px;
  font-size: 12.5px;
  line-height: 1.5;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  white-space: pre-wrap;
  word-break: break-all;
  max-height: 260px;
  overflow: auto;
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
}

.nd-auto-scroll {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  font-size: 12px;
  color: #64748b;
  cursor: pointer;
  white-space: nowrap;
}

@media (max-width: 760px) {
  .nd-sock-top {
    flex-wrap: wrap;
    padding: 8px 10px;
  }

  .nd-url-composite {
    flex: 1 1 100%;
  }

  .nd-port-input {
    width: 72px;
    padding: 0 6px;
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

  .nd-pkt-head {
    flex-wrap: wrap;
    gap: 6px;
  }
}
</style>
