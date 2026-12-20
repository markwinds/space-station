<template>
  <div class="nd-resp-pane">
    <!-- Loading State -->
    <div v-if="sending" class="nd-resp-state">
      <div class="nd-loading-ring" />
      <p class="nd-resp-state-title">正在请求目标服务…</p>
      <p class="nd-resp-state-sub">已等待 {{ (elapsedMs / 1000).toFixed(1) }} 秒</p>
      <button type="button" class="nd-cancel-pill" @click="emit('cancel')">取消请求</button>
    </div>

    <!-- Empty Idle State -->
    <div v-else-if="!response" class="nd-resp-state">
      <div class="nd-empty-icon">⇄</div>
      <p class="nd-resp-state-title">输入 URL 并点击「发送」开始调试</p>
      <div class="nd-shortcut-hints">
        <span><kbd>Ctrl / ⌘</kbd> + <kbd>Enter</kbd> 发送请求</span>
        <span><kbd>Ctrl / ⌘</kbd> + <kbd>S</kbd> 保存请求</span>
        <span>支持在地址栏直接粘贴 <code>curl</code> 命令</span>
      </div>
    </div>

    <!-- Result / Error View -->
    <template v-else>
      <!-- Summary Status Header -->
      <div class="nd-resp-header">
        <div class="nd-resp-metrics">
          <template v-if="response.ok || response.statusCode > 0">
            <span
              class="nd-status-pill"
              :style="{
                color: statusColor(response.statusCode),
                background: `${statusColor(response.statusCode)}14`,
              }"
            >
              {{ response.statusCode }} {{ response.statusText }}
            </span>
          </template>
          <span v-else class="nd-status-pill nd-status-pill--err">
            {{ response.cancelled ? "已取消" : "请求失败" }}
          </span>

          <button
            type="button"
            class="nd-metric-chip"
            title="点击查看各阶段耗时详情"
            @click="activeTab = 'timing'"
          >
            耗时 <strong>{{ formatDuration(response.timing?.totalMs || 0) }}</strong>
          </button>

          <span class="nd-metric-chip">
            大小 <strong>{{ formatBytes(response.bodyBytes || 0) }}</strong>
          </span>

          <span v-if="response.httpVersion" class="nd-metric-chip nd-metric-chip--muted">
            {{ response.httpVersion }}
          </span>

          <span v-if="response.remoteIp" class="nd-metric-chip nd-metric-chip--muted">
            {{ response.remoteIp }}{{ response.remotePort ? `:${response.remotePort}` : "" }}
          </span>

          <span v-if="response.redirectCount > 0" class="nd-metric-chip nd-metric-chip--info">
            重定向 {{ response.redirectCount }} 次
          </span>
        </div>

        <div class="nd-resp-actions">
          <button
            v-if="!response.isBinary && response.body"
            type="button"
            class="nd-icon-btn"
            :class="{ active: wordWrap }"
            title="切换自动换行"
            @click="wordWrap = !wordWrap"
          >
            换行
          </button>
          <button
            v-if="response.body"
            type="button"
            class="nd-icon-btn"
            title="复制响应正文"
            @click="copyBody"
          >
            复制
          </button>
          <button
            v-if="response.body"
            type="button"
            class="nd-icon-btn"
            title="下载响应内容为文件"
            @click="downloadBody"
          >
            下载
          </button>
        </div>
      </div>

      <!-- Error Banner (if failed) -->
      <div v-if="!response.ok && response.error" class="nd-error-banner">
        <div>
          <strong>{{ response.cancelled ? "请求已取消" : "请求发生错误" }}：</strong>
          <span>{{ response.error }}</span>
        </div>
        <button type="button" class="nd-retry-btn" @click="emit('retry')">重试</button>
      </div>

      <!-- Truncation Warning -->
      <div v-if="response.truncated" class="nd-warn-banner">
        响应体超过展示上限（已接收 {{ formatBytes(response.totalReceivedBytes) }}），当前仅展示前
        {{ formatBytes(response.bodyBytes) }}。
      </div>

      <!-- Response Sub-Tabs -->
      <div class="nd-subtabs">
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: activeTab === 'body' }"
          @click="activeTab = 'body'"
        >
          Body
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: activeTab === 'headers' }"
          @click="activeTab = 'headers'"
        >
          Headers
          <span v-if="response.headers.length > 0" class="nd-badge">{{ response.headers.length }}</span>
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: activeTab === 'cookies' }"
          @click="activeTab = 'cookies'"
        >
          Cookies
          <span v-if="response.cookies.length > 0" class="nd-badge">{{ response.cookies.length }}</span>
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: activeTab === 'timing' }"
          @click="activeTab = 'timing'"
        >
          耗时与网络
        </button>
        <button
          type="button"
          class="nd-subtab"
          :class="{ active: activeTab === 'actual' }"
          @click="activeTab = 'actual'"
        >
          实际请求
        </button>
      </div>

      <!-- Response Content Area -->
      <div class="nd-resp-content">
        <!-- BODY TAB -->
        <div v-if="activeTab === 'body'" class="nd-body-tab">
          <div class="nd-body-mode-bar">
            <div class="nd-pill-group">
              <button
                type="button"
                class="nd-pill-btn"
                :class="{ active: bodyView === 'pretty' }"
                @click="bodyView = 'pretty'"
              >
                Pretty
              </button>
              <button
                type="button"
                class="nd-pill-btn"
                :class="{ active: bodyView === 'raw' }"
                @click="bodyView = 'raw'"
              >
                Raw
              </button>
              <button
                v-if="canPreview"
                type="button"
                class="nd-pill-btn"
                :class="{ active: bodyView === 'preview' }"
                @click="bodyView = 'preview'"
              >
                Preview
              </button>
            </div>
            <span class="nd-ct-badge">{{ detectedFormatLabel }}</span>
          </div>

          <!-- Empty Body -->
          <div v-if="!response.body" class="nd-empty-box">
            响应正文为空（{{ response.statusCode || "无内容" }}）
          </div>

          <!-- Image Preview -->
          <div v-else-if="isImageResponse && (bodyView === 'preview' || response.isBinary)" class="nd-image-preview">
            <img :src="imageDataUrl" alt="响应图片预览" />
          </div>

          <!-- Binary Non-image Fallback -->
          <div v-else-if="response.isBinary" class="nd-empty-box nd-binary-resp">
            <p>检测到二进制响应（{{ response.contentType || "application/octet-stream" }}，{{ formatBytes(response.bodyBytes) }}）</p>
            <button type="button" class="nd-mini-primary" @click="downloadBody">下载文件到本地</button>
          </div>

          <!-- HTML Preview -->
          <iframe
            v-else-if="bodyView === 'preview' && isHtmlResponse"
            class="nd-html-preview"
            sandbox=""
            :srcdoc="response.body"
            title="HTML 响应预览"
          />

          <!-- Pretty / Raw Monaco Viewer -->
          <div v-else class="nd-monaco-fill">
            <MonacoCodeEditor
              :model-value="bodyView === 'pretty' ? prettyBody : response.body"
              :language="bodyView === 'pretty' ? detectedLanguage : 'plaintext'"
              :read-only="true"
              :word-wrap="wordWrap"
            />
          </div>
        </div>

        <!-- HEADERS TAB -->
        <div v-else-if="activeTab === 'headers'" class="nd-table-tab">
          <div class="nd-filter-row">
            <input
              v-model="headerFilter"
              type="text"
              class="nd-filter-input"
              placeholder="过滤响应头…"
            />
          </div>
          <div class="nd-table-scroll">
            <table class="nd-info-table">
              <thead>
                <tr>
                  <th style="width: 34%">Header</th>
                  <th>Value</th>
                  <th style="width: 56px" />
                </tr>
              </thead>
              <tbody>
                <tr v-for="(h, i) in filteredHeaders" :key="`${h.key}-${i}`">
                  <td class="mono bold">{{ h.key }}</td>
                  <td class="mono break-all">{{ h.value }}</td>
                  <td>
                    <button type="button" class="nd-copy-mini" @click="copyText(`${h.key}: ${h.value}`)">
                      复制
                    </button>
                  </td>
                </tr>
                <tr v-if="filteredHeaders.length === 0">
                  <td colspan="3" class="nd-table-empty">无匹配的响应头</td>
                </tr>
              </tbody>
            </table>
          </div>
        </div>

        <!-- COOKIES TAB -->
        <div v-else-if="activeTab === 'cookies'" class="nd-table-tab">
          <div v-if="response.cookies.length === 0" class="nd-empty-box">
            响应中未包含 Set-Cookie 头。
          </div>
          <div v-else class="nd-table-scroll">
            <table class="nd-info-table">
              <thead>
                <tr>
                  <th>Name</th>
                  <th>Value</th>
                  <th>Domain</th>
                  <th>Path</th>
                  <th>Expires / Max-Age</th>
                  <th>属性</th>
                </tr>
              </thead>
              <tbody>
                <tr v-for="(c, i) in response.cookies" :key="`${c.name}-${i}`">
                  <td class="mono bold">{{ c.name }}</td>
                  <td class="mono break-all">{{ c.value }}</td>
                  <td class="mono">{{ c.domain || "-" }}</td>
                  <td class="mono">{{ c.path || "/" }}</td>
                  <td class="mono">{{ c.maxAge ? `Max-Age=${c.maxAge}` : c.expires || "Session" }}</td>
                  <td>
                    <span v-if="c.httpOnly" class="nd-flag">HttpOnly</span>
                    <span v-if="c.secure" class="nd-flag">Secure</span>
                    <span v-if="c.sameSite" class="nd-flag">SameSite={{ c.sameSite }}</span>
                  </td>
                </tr>
              </tbody>
            </table>
          </div>
        </div>

        <!-- TIMING & NETWORK TAB -->
        <div v-else-if="activeTab === 'timing'" class="nd-timing-tab">
          <div class="nd-card-section">
            <h4>各阶段耗时分解（总计 {{ formatDuration(response.timing.totalMs) }}）</h4>
            <div class="nd-waterfall">
              <div v-for="phase in timingPhases" :key="phase.label" class="nd-wf-row">
                <span class="nd-wf-label">{{ phase.label }}</span>
                <div class="nd-wf-track">
                  <div
                    class="nd-wf-bar"
                    :style="{
                      left: `${phase.offsetPct}%`,
                      width: `${Math.max(phase.widthPct, phase.ms > 0 ? 1.5 : 0)}%`,
                      background: phase.color,
                    }"
                  />
                </div>
                <span class="nd-wf-ms">{{ phase.ms.toFixed(2) }} ms</span>
              </div>
            </div>
          </div>

          <div class="nd-card-section">
            <h4>连接与传输信息</h4>
            <div class="nd-meta-grid">
              <div><span>最终 URL</span><code class="break-all">{{ response.effectiveUrl || "-" }}</code></div>
              <div><span>协议版本</span><code>{{ response.httpVersion || "-" }}</code></div>
              <div><span>目标地址</span><code>{{ response.remoteIp ? `${response.remoteIp}:${response.remotePort}` : "-" }}</code></div>
              <div><span>本机出口</span><code>{{ response.localIp || "-" }}</code></div>
              <div><span>响应头大小</span><code>{{ formatBytes(response.headerSize || 0) }}</code></div>
              <div><span>下载 / 上传</span><code>{{ formatBytes(response.sizeDownload || 0) }} / {{ formatBytes(response.sizeUpload || 0) }}</code></div>
            </div>
          </div>

          <div v-if="response.redirects.length > 0" class="nd-card-section">
            <h4>重定向链路（{{ response.redirects.length }} 跳）</h4>
            <div class="nd-redirect-list">
              <div v-for="(hop, idx) in response.redirects" :key="idx" class="nd-redirect-row">
                <span class="nd-status-mini">{{ hop.statusCode }} {{ hop.statusText }}</span>
                <span class="nd-redirect-arrow">→</span>
                <code class="break-all">{{ hop.location || "(无 Location)" }}</code>
              </div>
            </div>
          </div>
        </div>

        <!-- ACTUAL REQUEST TAB -->
        <div v-else-if="activeTab === 'actual'" class="nd-timing-tab">
          <template v-if="response.actualRequest">
            <div class="nd-card-section">
              <h4>实际发出的请求（已完成变量替换与鉴权注入）</h4>
              <div class="nd-actual-line">
                <span class="nd-method-pill" :style="{ color: methodColor(response.actualRequest.method) }">
                  {{ response.actualRequest.method }}
                </span>
                <code class="break-all">{{ response.actualRequest.url }}</code>
              </div>
            </div>

            <div class="nd-card-section">
              <h4>请求头（{{ response.actualRequest.headers.length }}）</h4>
              <table class="nd-info-table">
                <tbody>
                  <tr v-for="(h, i) in response.actualRequest.headers" :key="i">
                    <td class="mono bold" style="width: 34%">{{ h.key }}</td>
                    <td class="mono break-all">{{ h.value }}</td>
                  </tr>
                </tbody>
              </table>
            </div>

            <div v-if="response.actualRequest.bodyPreview" class="nd-card-section">
              <h4>请求体预览</h4>
              <pre class="nd-actual-pre">{{ response.actualRequest.bodyPreview }}</pre>
            </div>
          </template>
          <div v-else class="nd-empty-box">暂无实际请求快照。</div>
        </div>
      </div>
    </template>
  </div>
</template>

<script setup lang="ts">
import { computed, onBeforeUnmount, ref, watch } from "vue";
import { useMessage } from "naive-ui";
import { writeClipboard } from "@/utils/clipboard";
import MonacoCodeEditor from "./MonacoCodeEditor.vue";
import { formatBytes, formatDuration, methodColor, statusColor, type NetDebugResponse } from "./types";

const props = defineProps<{
  response: NetDebugResponse | null;
  sending: boolean;
}>();

const emit = defineEmits<{
  (e: "cancel"): void;
  (e: "retry"): void;
}>();

const message = useMessage();
const activeTab = ref<"body" | "headers" | "cookies" | "timing" | "actual">("body");
const bodyView = ref<"pretty" | "raw" | "preview">("pretty");
const wordWrap = ref(true);
const headerFilter = ref("");
const elapsedMs = ref(0);
let timerId: number | null = null;

watch(
  () => props.sending,
  (isSending) => {
    if (timerId !== null) {
      window.clearInterval(timerId);
      timerId = null;
    }
    if (isSending) {
      const start = performance.now();
      elapsedMs.value = 0;
      timerId = window.setInterval(() => {
        elapsedMs.value = performance.now() - start;
      }, 100);
    }
  },
  { immediate: true },
);

watch(
  () => props.response,
  (resp) => {
    if (!resp) return;
    if (resp.contentType.toLowerCase().startsWith("image/")) {
      bodyView.value = "preview";
    } else if (bodyView.value === "preview" && !resp.contentType.toLowerCase().includes("html")) {
      bodyView.value = "pretty";
    }
  },
);

onBeforeUnmount(() => {
  if (timerId !== null) window.clearInterval(timerId);
});

const contentTypeLower = computed(() => (props.response?.contentType || "").toLowerCase());
const isImageResponse = computed(() => contentTypeLower.value.startsWith("image/"));
const isHtmlResponse = computed(() => contentTypeLower.value.includes("html"));
const canPreview = computed(() => isImageResponse.value || isHtmlResponse.value);

const detectedLanguage = computed(() => {
  const ct = contentTypeLower.value;
  if (ct.includes("json")) return "json";
  if (ct.includes("html")) return "html";
  if (ct.includes("xml")) return "xml";
  if (ct.includes("javascript")) return "javascript";
  if (ct.includes("css")) return "css";
  const trimmed = (props.response?.body || "").trim();
  if (!props.response?.isBinary && (trimmed.startsWith("{") || trimmed.startsWith("["))) {
    try {
      JSON.parse(trimmed);
      return "json";
    } catch {
      // not json
    }
  }
  return "plaintext";
});

const detectedFormatLabel = computed(() => {
  if (isImageResponse.value) return props.response?.contentType.split(";")[0] || "Image";
  if (props.response?.isBinary) return props.response?.contentType.split(";")[0] || "Binary";
  const map: Record<string, string> = {
    json: "JSON",
    html: "HTML",
    xml: "XML",
    javascript: "JavaScript",
    css: "CSS",
    plaintext: "Text",
  };
  return map[detectedLanguage.value] || "Text";
});

const prettyBody = computed(() => {
  const body = props.response?.body || "";
  if (!body || props.response?.isBinary) return body;
  if (detectedLanguage.value === "json") {
    try {
      return JSON.stringify(JSON.parse(body), null, 2);
    } catch {
      return body;
    }
  }
  return body;
});

const imageDataUrl = computed(() => {
  if (!props.response || !isImageResponse.value) return "";
  const mime = props.response.contentType.split(";")[0] || "image/png";
  if (props.response.bodyEncoding === "base64") {
    return `data:${mime};base64,${props.response.body}`;
  }
  return `data:${mime};charset=utf-8,${encodeURIComponent(props.response.body)}`;
});

const filteredHeaders = computed(() => {
  const list = props.response?.headers || [];
  const q = headerFilter.value.trim().toLowerCase();
  if (!q) return list;
  return list.filter((h) => h.key.toLowerCase().includes(q) || h.value.toLowerCase().includes(q));
});

const timingPhases = computed(() => {
  const t = props.response?.timing;
  if (!t) return [];
  const total = Math.max(t.totalMs, t.dnsMs + t.tcpMs + t.tlsMs + t.waitMs + t.downloadMs, 0.01);
  const raw = [
    { label: "DNS 解析", ms: t.dnsMs, color: "#0ea5e9" },
    { label: "TCP 连接", ms: t.tcpMs, color: "#f59e0b" },
    { label: "TLS 握手", ms: t.tlsMs, color: "#8b5cf6" },
    { label: "首字节等待 (TTFB)", ms: t.waitMs, color: "#10b981" },
    { label: "内容下载", ms: t.downloadMs, color: "#2563eb" },
  ];
  let acc = 0;
  return raw.map((item) => {
    const offsetPct = (acc / total) * 100;
    const widthPct = (item.ms / total) * 100;
    acc += item.ms;
    return { ...item, offsetPct: Math.min(offsetPct, 98), widthPct: Math.min(widthPct, 100 - offsetPct) };
  });
});

async function copyText(text: string) {
  const ok = await writeClipboard(text);
  if (ok) message.success("已复制到剪贴板");
  else message.error("复制失败，请手动复制");
}

async function copyBody() {
  if (!props.response?.body) return;
  const text = !props.response.isBinary && bodyView.value === "pretty" ? prettyBody.value : props.response.body;
  await copyText(text);
}

function downloadBody() {
  if (!props.response?.body) return;
  const mime = props.response.contentType.split(";")[0] || "application/octet-stream";
  let blob: Blob;
  if (props.response.bodyEncoding === "base64") {
    const raw = atob(props.response.body);
    const bytes = new Uint8Array(raw.length);
    for (let i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
    blob = new Blob([bytes], { type: mime });
  } else {
    blob = new Blob([props.response.body], { type: mime });
  }

  let ext = "txt";
  if (mime.includes("json")) ext = "json";
  else if (mime.includes("html")) ext = "html";
  else if (mime.includes("xml")) ext = "xml";
  else if (mime.includes("png")) ext = "png";
  else if (mime.includes("jpeg") || mime.includes("jpg")) ext = "jpg";
  else if (mime.includes("gif")) ext = "gif";
  else if (mime.includes("webp")) ext = "webp";
  else if (mime.includes("pdf")) ext = "pdf";
  else if (props.response.isBinary) ext = "bin";

  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = `response-${Date.now()}.${ext}`;
  a.click();
  URL.revokeObjectURL(url);
}
</script>

<style scoped>
.nd-resp-pane {
  display: flex;
  flex-direction: column;
  height: 100%;
  min-height: 0;
  background: #ffffff;
}

.nd-resp-state {
  flex: 1;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 10px;
  padding: 24px;
  color: #64748b;
  text-align: center;
}

.nd-empty-icon {
  width: 44px;
  height: 44px;
  border-radius: 12px;
  background: #f1f5f9;
  color: #64748b;
  display: flex;
  align-items: center;
  justify-content: center;
  font-size: 20px;
}

.nd-resp-state-title {
  margin: 0;
  font-size: 14px;
  font-weight: 600;
  color: #334155;
}

.nd-resp-state-sub {
  margin: 0;
  font-size: 12.5px;
  color: #64748b;
}

.nd-shortcut-hints {
  display: flex;
  flex-wrap: wrap;
  justify-content: center;
  gap: 10px 16px;
  margin-top: 6px;
  font-size: 12px;
  color: #64748b;
}

.nd-shortcut-hints kbd {
  background: #f1f5f9;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 4px;
  padding: 1px 5px;
  font-size: 11px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-shortcut-hints code {
  background: #f1f5f9;
  padding: 1px 5px;
  border-radius: 4px;
}

.nd-loading-ring {
  width: 32px;
  height: 32px;
  border: 3px solid rgba(37, 99, 235, 0.16);
  border-top-color: #2563eb;
  border-radius: 50%;
  animation: nd-resp-spin 0.75s linear infinite;
}

@keyframes nd-resp-spin {
  to {
    transform: rotate(360deg);
  }
}

.nd-cancel-pill {
  margin-top: 6px;
  border: 1px solid rgba(220, 38, 38, 0.3);
  background: #fef2f2;
  color: #dc2626;
  padding: 5px 14px;
  border-radius: 999px;
  font-size: 12.5px;
  font-weight: 500;
  cursor: pointer;
}

.nd-cancel-pill:hover {
  background: #fee2e2;
}

.nd-resp-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 8px 14px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
  background: #fafcfd;
  flex-wrap: wrap;
  flex-shrink: 0;
}

.nd-resp-metrics {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.nd-status-pill {
  padding: 3px 9px;
  border-radius: 6px;
  font-size: 12.5px;
  font-weight: 700;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-status-pill--err {
  background: #fee2e2;
  color: #dc2626;
}

.nd-metric-chip {
  border: none;
  background: transparent;
  padding: 2px 4px;
  font-size: 12px;
  color: #64748b;
  display: inline-flex;
  align-items: center;
  gap: 4px;
}

button.nd-metric-chip {
  cursor: pointer;
  border-radius: 4px;
}

button.nd-metric-chip:hover {
  background: rgba(37, 99, 235, 0.08);
}

.nd-metric-chip strong {
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-metric-chip--muted {
  color: #94a3b8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-metric-chip--info {
  background: #eff6ff;
  color: #2563eb;
  padding: 2px 7px;
  border-radius: 4px;
  font-weight: 500;
}

.nd-resp-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}

.nd-icon-btn {
  border: 1px solid rgba(48, 67, 86, 0.16);
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  padding: 3px 9px;
  border-radius: 5px;
  cursor: pointer;
}

.nd-icon-btn:hover {
  background: #f1f5f9;
}

.nd-icon-btn.active {
  border-color: #2563eb;
  color: #2563eb;
  background: #eff6ff;
}

.nd-error-banner {
  margin: 8px 14px 0;
  padding: 8px 12px;
  border-radius: 6px;
  background: #fef2f2;
  border: 1px solid #fecaca;
  color: #991b1b;
  font-size: 12.5px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-shrink: 0;
}

.nd-retry-btn {
  border: 1px solid #fca5a5;
  background: #ffffff;
  color: #b91c1c;
  font-size: 12px;
  padding: 3px 10px;
  border-radius: 5px;
  cursor: pointer;
  flex-shrink: 0;
}

.nd-warn-banner {
  margin: 8px 14px 0;
  padding: 6px 12px;
  border-radius: 6px;
  background: #fffbeb;
  border: 1px solid #fde68a;
  color: #92400e;
  font-size: 12px;
  flex-shrink: 0;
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

.nd-subtab:hover {
  color: #1e293b;
}

.nd-subtab.active {
  color: #2563eb;
  font-weight: 600;
}

.nd-subtab.active::after {
  content: "";
  position: absolute;
  left: 8px;
  right: 8px;
  bottom: 0;
  height: 2px;
  background: #2563eb;
  border-radius: 2px 2px 0 0;
}

.nd-badge {
  font-size: 11px;
  line-height: 1;
  padding: 2px 6px;
  border-radius: 10px;
  background: rgba(37, 99, 235, 0.1);
  color: #2563eb;
  font-weight: 600;
}

.nd-resp-content {
  flex: 1;
  min-height: 0;
  padding: 10px 14px 12px;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.nd-body-tab {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-body-mode-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  flex-shrink: 0;
}

.nd-pill-group {
  display: inline-flex;
  align-items: center;
  gap: 4px;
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
  padding: 3px 10px;
  border-radius: 5px;
  cursor: pointer;
}

.nd-pill-btn.active {
  background: #ffffff;
  color: #0f172a;
  font-weight: 600;
  box-shadow: 0 1px 2px rgba(15, 23, 42, 0.08);
}

.nd-ct-badge {
  font-size: 11.5px;
  font-weight: 600;
  color: #475569;
  background: #f1f5f9;
  padding: 2px 8px;
  border-radius: 4px;
}

.nd-monaco-fill {
  flex: 1;
  min-height: 0;
}

.nd-html-preview {
  flex: 1;
  min-height: 0;
  width: 100%;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 6px;
  background: #ffffff;
}

.nd-image-preview {
  flex: 1;
  min-height: 0;
  overflow: auto;
  display: flex;
  align-items: center;
  justify-content: center;
  padding: 16px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 6px;
  background: repeating-conic-gradient(#f1f5f9 0% 25%, #ffffff 0% 50%) 50% / 16px 16px;
}

.nd-image-preview img {
  max-width: 100%;
  max-height: 100%;
  object-fit: contain;
  border-radius: 4px;
  box-shadow: 0 2px 10px rgba(15, 23, 42, 0.08);
}

.nd-empty-box {
  flex: 1;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 10px;
  color: #94a3b8;
  font-size: 13px;
  border: 1px dashed rgba(48, 67, 86, 0.16);
  border-radius: 8px;
  padding: 24px;
}

.nd-mini-primary {
  border: none;
  background: #2563eb;
  color: #ffffff;
  font-size: 12.5px;
  padding: 6px 14px;
  border-radius: 6px;
  cursor: pointer;
}

.nd-table-tab {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-filter-row {
  flex-shrink: 0;
}

.nd-filter-input {
  width: 240px;
  max-width: 100%;
  height: 30px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  border-radius: 6px;
  padding: 0 10px;
  font-size: 12.5px;
  outline: none;
}

.nd-filter-input:focus {
  border-color: #2563eb;
}

.nd-table-scroll {
  flex: 1;
  min-height: 0;
  overflow: auto;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 6px;
}

.nd-info-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 12.5px;
}

.nd-info-table th {
  position: sticky;
  top: 0;
  background: #f8fafc;
  color: #475569;
  font-weight: 600;
  text-align: left;
  padding: 7px 10px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-info-table td {
  padding: 7px 10px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
  color: #1e293b;
  vertical-align: top;
}

.nd-info-table tr:hover td {
  background: rgba(37, 99, 235, 0.025);
}

.mono {
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
}

.bold {
  font-weight: 600;
}

.break-all {
  word-break: break-all;
}

.nd-copy-mini {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  cursor: pointer;
  padding: 2px 4px;
}

.nd-table-empty {
  text-align: center;
  color: #94a3b8;
  padding: 24px !important;
}

.nd-flag {
  display: inline-block;
  font-size: 11px;
  background: #f1f5f9;
  color: #475569;
  padding: 1px 6px;
  border-radius: 4px;
  margin-right: 4px;
}

.nd-timing-tab {
  flex: 1;
  min-height: 0;
  overflow: auto;
  display: flex;
  flex-direction: column;
  gap: 14px;
}

.nd-card-section {
  border: 1px solid rgba(48, 67, 86, 0.12);
  border-radius: 8px;
  padding: 12px 14px;
  background: #fafcfd;
}

.nd-card-section h4 {
  margin: 0 0 10px;
  font-size: 13px;
  font-weight: 600;
  color: #1e293b;
}

.nd-waterfall {
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-wf-row {
  display: grid;
  grid-template-columns: 140px 1fr 76px;
  align-items: center;
  gap: 10px;
  font-size: 12.5px;
}

.nd-wf-label {
  color: #475569;
}

.nd-wf-track {
  position: relative;
  height: 12px;
  background: #e2e8f0;
  border-radius: 6px;
  overflow: hidden;
}

.nd-wf-bar {
  position: absolute;
  top: 0;
  bottom: 0;
  border-radius: 6px;
  min-width: 2px;
}

.nd-wf-ms {
  text-align: right;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #0f172a;
  font-weight: 500;
}

.nd-meta-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(220px, 1fr));
  gap: 10px;
  font-size: 12.5px;
}

.nd-meta-grid > div {
  display: flex;
  flex-direction: column;
  gap: 2px;
}

.nd-meta-grid span {
  font-size: 11.5px;
  color: #64748b;
}

.nd-meta-grid code {
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-redirect-list {
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.nd-redirect-row {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12.5px;
}

.nd-status-mini {
  background: #dbeafe;
  color: #1d4ed8;
  font-weight: 600;
  padding: 2px 7px;
  border-radius: 4px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.nd-redirect-arrow {
  color: #94a3b8;
}

.nd-actual-line {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 13px;
}

.nd-method-pill {
  font-weight: 700;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.nd-actual-pre {
  margin: 0;
  padding: 10px;
  border-radius: 6px;
  background: #ffffff;
  border: 1px solid rgba(48, 67, 86, 0.12);
  font-size: 12.5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  white-space: pre-wrap;
  word-break: break-all;
  max-height: 240px;
  overflow: auto;
}

@media (max-width: 640px) {
  .nd-resp-header {
    padding: 8px 10px;
    gap: 8px;
  }

  .nd-resp-actions {
    flex-wrap: wrap;
    width: 100%;
  }

  .nd-icon-btn {
    min-height: 32px;
    padding: 0 10px;
  }

  .nd-resp-content {
    padding: 10px;
  }

  .nd-body-mode-bar {
    flex-wrap: wrap;
    gap: 6px;
  }

  .nd-filter-input {
    width: 100%;
  }

  .nd-table-scroll {
    -webkit-overflow-scrolling: touch;
  }

  .nd-info-table {
    min-width: 360px;
  }

  .nd-wf-row {
    grid-template-columns: 1fr auto;
    gap: 4px 8px;
  }

  .nd-wf-track {
    grid-column: 1 / -1;
    order: 3;
  }

  .nd-redirect-row,
  .nd-actual-line {
    flex-wrap: wrap;
  }
}
</style>
