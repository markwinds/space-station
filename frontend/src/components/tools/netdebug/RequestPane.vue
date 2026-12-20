<template>
  <div class="nd-req-pane">
    <!-- Top URL & Action Bar -->
    <div class="nd-url-bar">
      <div class="nd-url-composite">
        <select
          class="nd-method-select"
          :value="draft.method"
          :style="{ color: methodColor(draft.method) }"
          aria-label="HTTP 方法"
          @change="handleMethodChange(($event.target as HTMLSelectElement).value)"
        >
          <option
            v-for="m in methodOptions"
            :key="m"
            :value="m"
            :style="{ color: methodColor(m) }"
          >
            {{ m }}
          </option>
        </select>

        <input
          type="text"
          class="nd-url-input"
          :value="draft.url"
          placeholder="输入请求地址，如 https://api.example.com/v1/users（支持 {{变量}} 或直接粘贴 cURL）"
          spellcheck="false"
          @input="handleUrlInput(($event.target as HTMLInputElement).value)"
          @paste="handleUrlPaste"
          @keydown.enter.exact.prevent="emit('send')"
        />

        <button
          v-if="draft.url"
          type="button"
          class="nd-url-clear-btn"
          title="清空地址"
          aria-label="清空地址"
          @click="handleUrlInput('')"
        >
          ×
        </button>
      </div>

      <button
        v-if="!sending"
        type="button"
        class="nd-send-btn"
        :disabled="!draft.url.trim()"
        title="发送请求 (Ctrl/Cmd + Enter)"
        @click="emit('send')"
      >
        发送
      </button>
      <button
        v-else
        type="button"
        class="nd-send-btn nd-send-btn--cancel"
        title="取消当前请求"
        @click="emit('cancel')"
      >
        <span class="nd-spinner" />
        取消
      </button>

      <button
        type="button"
        class="nd-save-btn"
        :class="{ 'is-dirty': dirty }"
        title="保存请求 (Ctrl/Cmd + S)"
        @click="emit('save')"
      >
        保存<span v-if="dirty" class="nd-dirty-dot" />
      </button>
    </div>

    <!-- Live Resolved Variable Preview Bar (only shown when URL contains {{...}}) -->
    <div v-if="urlHasVars" class="nd-var-preview">
      <span class="nd-var-preview-label">解析预览</span>
      <code class="nd-var-preview-url">{{ resolvedUrlPreview }}</code>
      <span v-if="unresolvedUrlVars.length > 0" class="nd-var-warning">
        未定义变量：{{ unresolvedUrlVars.join(", ") }}
      </span>
    </div>

    <!-- Request Sub-Tabs -->
    <div class="nd-subtabs">
      <button
        type="button"
        class="nd-subtab"
        :class="{ active: activeTab === 'params' }"
        @click="activeTab = 'params'"
      >
        Params
        <span v-if="activeParamCount > 0" class="nd-badge">{{ activeParamCount }}</span>
      </button>
      <button
        type="button"
        class="nd-subtab"
        :class="{ active: activeTab === 'headers' }"
        @click="activeTab = 'headers'"
      >
        Headers
        <span v-if="activeHeaderCount > 0" class="nd-badge">{{ activeHeaderCount }}</span>
      </button>
      <button
        type="button"
        class="nd-subtab"
        :class="{ active: activeTab === 'auth' }"
        @click="activeTab = 'auth'"
      >
        Auth
        <span v-if="draft.auth.type !== 'none'" class="nd-dot nd-dot--ok" />
      </button>
      <button
        type="button"
        class="nd-subtab"
        :class="{ active: activeTab === 'body' }"
        @click="activeTab = 'body'"
      >
        Body
        <span v-if="draft.body.mode !== 'none'" class="nd-dot nd-dot--ok" />
      </button>
      <button
        type="button"
        class="nd-subtab"
        :class="{ active: activeTab === 'settings' }"
        @click="activeTab = 'settings'"
      >
        设置
        <span v-if="hasCustomSettings" class="nd-dot nd-dot--warn" />
      </button>
    </div>

    <!-- Tab Panels -->
    <div class="nd-req-body">
      <!-- Params -->
      <KeyValueTable
        v-if="activeTab === 'params'"
        :model-value="draft.params"
        key-label="参数名"
        value-label="参数值"
        key-placeholder="例如 page"
        value-placeholder="例如 1 或 {{page}}"
        hint="与上方 URL 查询参数实时双向同步"
        bulk-separator="="
        @update:model-value="handleParamsUpdate"
      />

      <!-- Headers -->
      <KeyValueTable
        v-else-if="activeTab === 'headers'"
        :model-value="draft.headers"
        key-label="Header"
        value-label="Value"
        key-placeholder="例如 Content-Type"
        value-placeholder="例如 application/json"
        hint="可自由覆盖 Cookie、User-Agent、Origin、Host 等受限请求头"
        bulk-separator=": "
        :suggestions="COMMON_HEADERS"
        @update:model-value="updateDraft({ headers: $event })"
      />

      <!-- Auth -->
      <div v-else-if="activeTab === 'auth'" class="nd-auth-panel">
        <div class="nd-auth-row">
          <label class="nd-field-label">鉴权方式</label>
          <div class="nd-pill-group">
            <button
              v-for="opt in authOptions"
              :key="opt.value"
              type="button"
              class="nd-pill-btn"
              :class="{ active: draft.auth.type === opt.value }"
              @click="updateAuth({ type: opt.value })"
            >
              {{ opt.label }}
            </button>
          </div>
        </div>

        <div v-if="draft.auth.type === 'none'" class="nd-empty-box">
          当前请求未启用自动鉴权，如需手动携带可在 Headers 中直接添加。
        </div>

        <div v-else-if="draft.auth.type === 'bearer'" class="nd-auth-fields">
          <div class="nd-field-item">
            <label class="nd-field-label">Bearer Token</label>
            <div class="nd-secret-input-wrap">
              <input
                :type="showSecret ? 'text' : 'password'"
                class="nd-text-input"
                :value="draft.auth.token || ''"
                placeholder="输入 Token，支持 {{token}}"
                spellcheck="false"
                @input="updateAuth({ token: ($event.target as HTMLInputElement).value })"
              />
              <button type="button" class="nd-eye-btn" @click="showSecret = !showSecret">
                {{ showSecret ? "隐藏" : "显示" }}
              </button>
            </div>
            <p class="nd-field-help">发送时自动注入 <code>Authorization: Bearer &lt;token&gt;</code> 请求头。</p>
          </div>
        </div>

        <div v-else-if="draft.auth.type === 'basic'" class="nd-auth-fields">
          <div class="nd-field-item">
            <label class="nd-field-label">用户名 (Username)</label>
            <input
              type="text"
              class="nd-text-input"
              :value="draft.auth.username || ''"
              placeholder="输入用户名，支持 {{username}}"
              spellcheck="false"
              @input="updateAuth({ username: ($event.target as HTMLInputElement).value })"
            />
          </div>
          <div class="nd-field-item">
            <label class="nd-field-label">密码 (Password)</label>
            <div class="nd-secret-input-wrap">
              <input
                :type="showSecret ? 'text' : 'password'"
                class="nd-text-input"
                :value="draft.auth.password || ''"
                placeholder="输入密码，支持 {{password}}"
                spellcheck="false"
                @input="updateAuth({ password: ($event.target as HTMLInputElement).value })"
              />
              <button type="button" class="nd-eye-btn" @click="showSecret = !showSecret">
                {{ showSecret ? "隐藏" : "显示" }}
              </button>
            </div>
          </div>
          <p class="nd-field-help">发送时自动 Base64 编码并注入 <code>Authorization: Basic ...</code>。</p>
        </div>

        <div v-else-if="draft.auth.type === 'apikey'" class="nd-auth-fields">
          <div class="nd-field-grid">
            <div class="nd-field-item">
              <label class="nd-field-label">Key 名称</label>
              <input
                type="text"
                class="nd-text-input"
                :value="draft.auth.apiKeyName || ''"
                placeholder="例如 X-API-Key"
                spellcheck="false"
                @input="updateAuth({ apiKeyName: ($event.target as HTMLInputElement).value })"
              />
            </div>
            <div class="nd-field-item">
              <label class="nd-field-label">添加位置</label>
              <select
                class="nd-select-input"
                :value="draft.auth.apiKeyIn || 'header'"
                @change="updateAuth({ apiKeyIn: ($event.target as HTMLSelectElement).value as 'header' | 'query' })"
              >
                <option value="header">Header 请求头</option>
                <option value="query">Query 查询参数</option>
              </select>
            </div>
          </div>
          <div class="nd-field-item">
            <label class="nd-field-label">Key 值</label>
            <div class="nd-secret-input-wrap">
              <input
                :type="showSecret ? 'text' : 'password'"
                class="nd-text-input"
                :value="draft.auth.apiKeyValue || ''"
                placeholder="输入密钥值，支持 {{apiKey}}"
                spellcheck="false"
                @input="updateAuth({ apiKeyValue: ($event.target as HTMLInputElement).value })"
              />
              <button type="button" class="nd-eye-btn" @click="showSecret = !showSecret">
                {{ showSecret ? "隐藏" : "显示" }}
              </button>
            </div>
          </div>
        </div>
      </div>

      <!-- Body -->
      <div v-else-if="activeTab === 'body'" class="nd-body-panel">
        <div class="nd-body-toolbar">
          <div class="nd-pill-group">
            <button
              v-for="mode in bodyModeOptions"
              :key="mode.value"
              type="button"
              class="nd-pill-btn"
              :class="{ active: draft.body.mode === mode.value }"
              @click="updateBody({ mode: mode.value })"
            >
              {{ mode.label }}
            </button>
          </div>

          <div v-if="draft.body.mode === 'raw'" class="nd-raw-controls">
            <select
              class="nd-mini-select"
              :value="draft.body.rawType"
              aria-label="Raw 格式"
              @change="updateBody({ rawType: ($event.target as HTMLSelectElement).value as NetDebugRawType })"
            >
              <option value="json">JSON</option>
              <option value="text">Text</option>
              <option value="xml">XML</option>
              <option value="html">HTML</option>
              <option value="javascript">JavaScript</option>
            </select>
            <template v-if="draft.body.rawType === 'json'">
              <button type="button" class="nd-text-btn" @click="formatRawJson(false)">格式化</button>
              <button type="button" class="nd-text-btn" @click="formatRawJson(true)">压缩</button>
              <span v-if="jsonLintStatus" class="nd-json-lint" :class="jsonLintStatus.ok ? 'is-ok' : 'is-err'">
                {{ jsonLintStatus.text }}
              </span>
            </template>
          </div>
        </div>

        <div v-if="draft.body.mode === 'none'" class="nd-empty-box">
          该请求不携带请求体（Body）。
        </div>

        <div v-else-if="draft.body.mode === 'raw'" class="nd-body-editor-fill">
          <MonacoCodeEditor
            :model-value="draft.body.raw"
            :language="draft.body.rawType"
            @update:model-value="updateBody({ raw: $event })"
            @submit="emit('send')"
          />
        </div>

        <div v-else-if="draft.body.mode === 'urlencoded'" class="nd-body-editor-fill">
          <KeyValueTable
            :model-value="draft.body.urlencoded"
            key-label="字段名"
            value-label="字段值"
            key-placeholder="例如 grant_type"
            value-placeholder="例如 client_credentials"
            hint="将以 application/x-www-form-urlencoded 编码发送"
            bulk-separator="="
            @update:model-value="updateBody({ urlencoded: $event })"
          />
        </div>

        <div v-else-if="draft.body.mode === 'formdata'" class="nd-body-editor-fill">
          <div class="nd-formdata-scroll">
            <table class="nd-kv-table">
              <thead>
                <tr>
                  <th style="width: 34px; text-align: center">✓</th>
                  <th style="width: 28%">字段名</th>
                  <th style="width: 96px">类型</th>
                  <th>值 / 文件</th>
                  <th style="width: 34px" />
                </tr>
              </thead>
              <tbody>
                <tr
                  v-for="(row, idx) in displayFormRows"
                  :key="row.id"
                  :class="{ 'is-disabled': !row.enabled && idx < draft.body.formdata.length, 'is-ghost': idx === draft.body.formdata.length }"
                >
                  <td style="text-align: center">
                    <input
                      v-if="idx < draft.body.formdata.length"
                      type="checkbox"
                      :checked="row.enabled"
                      @change="updateFormRow(idx, { enabled: ($event.target as HTMLInputElement).checked })"
                    />
                  </td>
                  <td>
                    <input
                      type="text"
                      class="nd-kv-input"
                      :value="row.key"
                      placeholder="字段名"
                      spellcheck="false"
                      @input="handleFormCellInput(idx, 'key', ($event.target as HTMLInputElement).value)"
                    />
                  </td>
                  <td>
                    <select
                      class="nd-form-type-select"
                      :value="row.type"
                      @change="handleFormTypeChange(idx, ($event.target as HTMLSelectElement).value as 'text' | 'file')"
                    >
                      <option value="text">Text</option>
                      <option value="file">File</option>
                    </select>
                  </td>
                  <td>
                    <input
                      v-if="row.type === 'text'"
                      type="text"
                      class="nd-kv-input"
                      :value="row.value"
                      placeholder="字段值，支持 {{变量}}"
                      spellcheck="false"
                      @input="handleFormCellInput(idx, 'value', ($event.target as HTMLInputElement).value)"
                    />
                    <div v-else class="nd-file-cell">
                      <label class="nd-file-pick-btn">
                        选择文件
                        <input
                          type="file"
                          style="display: none"
                          @change="handleFormFilePick(idx, row.id, $event)"
                        />
                      </label>
                      <span v-if="attachedFiles[row.id]" class="nd-file-name">
                        {{ attachedFiles[row.id].name }} ({{ formatBytes(attachedFiles[row.id].size) }})
                      </span>
                      <span v-else-if="row.fileName" class="nd-file-name nd-file-name--stale">
                        {{ row.fileName }}（需重新选择文件）
                      </span>
                      <span v-else class="nd-file-placeholder">未选择文件</span>
                      <button
                        v-if="attachedFiles[row.id]"
                        type="button"
                        class="nd-row-del-btn"
                        title="清除文件"
                        @click="clearFormFile(idx, row.id)"
                      >
                        ×
                      </button>
                    </div>
                  </td>
                  <td style="text-align: center">
                    <button
                      v-if="idx < draft.body.formdata.length"
                      type="button"
                      class="nd-row-del-btn"
                      title="删除此行"
                      @click="removeFormRow(idx, row.id)"
                    >
                      ×
                    </button>
                  </td>
                </tr>
              </tbody>
            </table>
          </div>
        </div>

        <div v-else-if="draft.body.mode === 'binary'" class="nd-binary-box">
          <div class="nd-binary-card">
            <template v-if="attachedFiles['__binary__']">
              <div class="nd-binary-info">
                <strong>{{ attachedFiles['__binary__'].name }}</strong>
                <span>
                  {{ formatBytes(attachedFiles['__binary__'].size) }} ·
                  {{ attachedFiles['__binary__'].type || "application/octet-stream" }}
                </span>
              </div>
              <div class="nd-binary-actions">
                <label class="nd-file-pick-btn">
                  更换文件
                  <input type="file" style="display: none" @change="handleBinaryPick" />
                </label>
                <button type="button" class="nd-text-btn nd-text-btn--danger" @click="clearBinaryFile">
                  移除
                </button>
              </div>
            </template>
            <template v-else>
              <p class="nd-binary-empty">选择一个本地文件作为原始二进制请求体发送（上限 12MB）</p>
              <label class="nd-file-pick-btn nd-file-pick-btn--primary">
                选择文件
                <input type="file" style="display: none" @change="handleBinaryPick" />
              </label>
            </template>
          </div>
        </div>
      </div>

      <!-- Settings -->
      <div v-else-if="activeTab === 'settings'" class="nd-settings-panel">
        <div class="nd-settings-grid">
          <div class="nd-setting-item">
            <div class="nd-setting-meta">
              <strong>请求超时 (毫秒)</strong>
              <span>范围 1,000 ~ 300,000 ms，默认 30,000 ms</span>
            </div>
            <input
              type="number"
              class="nd-num-input"
              :min="1000"
              :max="300000"
              :step="1000"
              :value="timeoutDraft"
              @input="handleTimeoutInput(($event.target as HTMLInputElement).value)"
              @blur="commitTimeout"
              @change="commitTimeout"
            />
          </div>

          <div class="nd-setting-item">
            <div class="nd-setting-meta">
              <strong>校验 TLS / SSL 证书</strong>
              <span>调试本地或内网自签 HTTPS 服务时可关闭</span>
            </div>
            <label class="nd-switch">
              <input
                type="checkbox"
                :checked="draft.settings.verifyTls"
                @change="updateSettings({ verifyTls: ($event.target as HTMLInputElement).checked })"
              />
              <span>{{ draft.settings.verifyTls ? "已开启" : "已跳过校验" }}</span>
            </label>
          </div>

          <div class="nd-setting-item">
            <div class="nd-setting-meta">
              <strong>自动跟随重定向 (3xx)</strong>
              <span>开启后自动跟随 Location 跳转并记录重定向链路</span>
            </div>
            <div class="nd-redirect-controls">
              <label class="nd-switch">
                <input
                  type="checkbox"
                  :checked="draft.settings.followRedirects"
                  @change="updateSettings({ followRedirects: ($event.target as HTMLInputElement).checked })"
                />
                <span>{{ draft.settings.followRedirects ? "跟随" : "不跟随" }}</span>
              </label>
              <input
                v-if="draft.settings.followRedirects"
                type="number"
                class="nd-num-input nd-num-input--sm"
                :min="1"
                :max="50"
                :value="maxRedirectsDraft"
                title="最大重定向次数"
                @input="handleMaxRedirectsInput(($event.target as HTMLInputElement).value)"
                @blur="commitMaxRedirects"
                @change="commitMaxRedirects"
              />
            </div>
          </div>

          <div class="nd-setting-item nd-setting-item--full">
            <div class="nd-setting-meta">
              <strong>自定义代理 (Proxy)</strong>
              <span>留空则直连；支持 http://、https://、socks5://、socks5h:// 以及 <span v-pre>{{变量}}</span></span>
            </div>
            <input
              type="text"
              class="nd-text-input"
              :value="draft.settings.proxy"
              placeholder="例如 http://127.0.0.1:7890 或 socks5h://127.0.0.1:1080"
              spellcheck="false"
              @input="updateSettings({ proxy: ($event.target as HTMLInputElement).value })"
            />
          </div>
        </div>
      </div>
    </div>
  </div>
</template>

<script setup lang="ts">
import { computed, ref, watch } from "vue";
import { useMessage } from "naive-ui";
import KeyValueTable from "./KeyValueTable.vue";
import MonacoCodeEditor from "./MonacoCodeEditor.vue";
import {
  applyParamsToUrl,
  COMMON_HEADERS,
  createEmptyFormField,
  formatBytes,
  HTTP_METHODS,
  methodColor,
  parseParamsFromUrl,
  substitutePreview,
  type NetDebugAuth,
  type NetDebugBody,
  type NetDebugBodyMode,
  type NetDebugFormField,
  type NetDebugKeyValue,
  type NetDebugRawType,
  type NetDebugRequestDraft,
  type NetDebugSettings,
} from "./types";

const props = defineProps<{
  draft: NetDebugRequestDraft;
  dirty: boolean;
  sending: boolean;
  resolvedVars: Record<string, string>;
  attachedFiles: Record<string, File>;
}>();

const emit = defineEmits<{
  (e: "update:draft", value: NetDebugRequestDraft): void;
  (e: "update:file", payload: { key: string; file: File | null }): void;
  (e: "send"): void;
  (e: "cancel"): void;
  (e: "save"): void;
  (e: "paste-curl", text: string): void;
}>();

const message = useMessage();
const activeTab = ref<"params" | "headers" | "auth" | "body" | "settings">("params");
const showSecret = ref(false);
const ghostFormRow = ref<NetDebugFormField>(createEmptyFormField());
const timeoutDraft = ref(String(props.draft.settings.timeoutMs));
const maxRedirectsDraft = ref(String(props.draft.settings.maxRedirects));

watch(
  () => props.draft.settings.timeoutMs,
  (val) => {
    if (String(val) !== timeoutDraft.value && timeoutDraft.value.trim() !== "") {
      timeoutDraft.value = String(val);
    }
  },
);

watch(
  () => props.draft.settings.maxRedirects,
  (val) => {
    if (String(val) !== maxRedirectsDraft.value && maxRedirectsDraft.value.trim() !== "") {
      maxRedirectsDraft.value = String(val);
    }
  },
);

function handleTimeoutInput(raw: string) {
  timeoutDraft.value = raw;
  const trimmed = raw.trim();
  if (!trimmed) return;
  const n = Number(trimmed);
  if (Number.isFinite(n) && n >= 1000 && n <= 300000) {
    updateSettings({ timeoutMs: Math.round(n) });
  }
}

function commitTimeout() {
  const n = Number(timeoutDraft.value.trim());
  const clamped = Number.isFinite(n) && n > 0 ? Math.min(300000, Math.max(1000, Math.round(n))) : 30000;
  timeoutDraft.value = String(clamped);
  if (clamped !== props.draft.settings.timeoutMs) {
    updateSettings({ timeoutMs: clamped });
  }
}

function handleMaxRedirectsInput(raw: string) {
  maxRedirectsDraft.value = raw;
  const trimmed = raw.trim();
  if (!trimmed) return;
  const n = Number(trimmed);
  if (Number.isFinite(n) && n >= 1 && n <= 50) {
    updateSettings({ maxRedirects: Math.round(n) });
  }
}

function commitMaxRedirects() {
  const n = Number(maxRedirectsDraft.value.trim());
  const clamped = Number.isFinite(n) && n > 0 ? Math.min(50, Math.max(1, Math.round(n))) : 10;
  maxRedirectsDraft.value = String(clamped);
  if (clamped !== props.draft.settings.maxRedirects) {
    updateSettings({ maxRedirects: clamped });
  }
}

const methodOptions = computed(() => {
  const m = props.draft.method.toUpperCase();
  return HTTP_METHODS.includes(m) ? HTTP_METHODS : [m, ...HTTP_METHODS];
});

const authOptions: Array<{ value: NetDebugAuth["type"]; label: string }> = [
  { value: "none", label: "无鉴权" },
  { value: "bearer", label: "Bearer Token" },
  { value: "basic", label: "Basic Auth" },
  { value: "apikey", label: "API Key" },
];

const bodyModeOptions: Array<{ value: NetDebugBodyMode; label: string }> = [
  { value: "none", label: "none" },
  { value: "raw", label: "raw" },
  { value: "urlencoded", label: "x-www-form-urlencoded" },
  { value: "formdata", label: "form-data" },
  { value: "binary", label: "binary" },
];

const activeParamCount = computed(() => props.draft.params.filter((p) => p.enabled && (p.key || p.value)).length);
const activeHeaderCount = computed(() => props.draft.headers.filter((h) => h.enabled && h.key.trim()).length);

const hasCustomSettings = computed(() => {
  const s = props.draft.settings;
  return !s.verifyTls || !s.followRedirects || Boolean(s.proxy.trim()) || s.timeoutMs !== 30000;
});

const urlHasVars = computed(() => /\{\{[^}]+\}\}/.test(props.draft.url));
const resolvedUrlPreview = computed(() => substitutePreview(props.draft.url, props.resolvedVars));
const unresolvedUrlVars = computed(() => {
  const matches = props.draft.url.match(/\{\{\s*([^}]+?)\s*\}\}/g);
  if (!matches) return [];
  const builtins = new Set(["$timestamp", "$isoTimestamp", "$uuid", "$randomInt"]);
  const missing: string[] = [];
  for (const m of matches) {
    const key = m.slice(2, -2).trim();
    if (!builtins.has(key) && !(key in props.resolvedVars) && !missing.includes(key)) {
      missing.push(key);
    }
  }
  return missing;
});

const jsonLintStatus = computed(() => {
  if (props.draft.body.mode !== "raw" || props.draft.body.rawType !== "json") return null;
  const text = props.draft.body.raw.trim();
  if (!text) return null;
  // Temporarily replace {{var}} with placeholder for validation
  const sanitized = text.replace(/\{\{[^}]+\}\}/g, "0");
  try {
    JSON.parse(sanitized);
    return { ok: true, text: "JSON 有效" };
  } catch (err) {
    return { ok: false, text: "JSON 格式有误" };
  }
});

const displayFormRows = computed(() => [...props.draft.body.formdata, ghostFormRow.value]);

function updateDraft(patch: Partial<NetDebugRequestDraft>) {
  emit("update:draft", { ...props.draft, ...patch });
}

function updateAuth(patch: Partial<NetDebugAuth>) {
  updateDraft({ auth: { ...props.draft.auth, ...patch } });
}

function updateBody(patch: Partial<NetDebugBody>) {
  updateDraft({ body: { ...props.draft.body, ...patch } });
}

function updateSettings(patch: Partial<NetDebugSettings>) {
  updateDraft({ settings: { ...props.draft.settings, ...patch } });
}

function handleMethodChange(nextMethod: string) {
  updateDraft({ method: nextMethod });
}

function handleUrlInput(nextUrl: string) {
  const parsedEnabled = parseParamsFromUrl(nextUrl);
  // Keep disabled params from current table so user doesn't lose disabled drafts while editing URL
  const disabledExisting = props.draft.params.filter((p) => !p.enabled);
  const nextParams = [...parsedEnabled, ...disabledExisting];
  updateDraft({ url: nextUrl, params: nextParams });
}

function handleParamsUpdate(nextParams: NetDebugKeyValue[]) {
  const nextUrl = applyParamsToUrl(props.draft.url, nextParams);
  updateDraft({ url: nextUrl, params: nextParams });
}

function handleUrlPaste(event: ClipboardEvent) {
  const pasted = event.clipboardData?.getData("text") || "";
  if (/^\s*curl(?:\.exe)?\s+/i.test(pasted)) {
    event.preventDefault();
    emit("paste-curl", pasted);
  }
}

function formatRawJson(minify: boolean) {
  const raw = props.draft.body.raw.trim();
  if (!raw) return;
  try {
    const parsed = JSON.parse(raw);
    updateBody({ raw: minify ? JSON.stringify(parsed) : JSON.stringify(parsed, null, 2) });
  } catch (err) {
    message.error("当前内容不是合法 JSON（若含 {{变量}} 请确保加引号后再格式化）");
  }
}

function updateFormRow(idx: number, patch: Partial<NetDebugFormField>) {
  const next = props.draft.body.formdata.map((row, i) => (i === idx ? { ...row, ...patch } : row));
  updateBody({ formdata: next });
}

function handleFormCellInput(idx: number, field: "key" | "value", val: string) {
  if (idx === props.draft.body.formdata.length) {
    if (!val) return;
    const created: NetDebugFormField = { ...ghostFormRow.value, enabled: true, [field]: val };
    ghostFormRow.value = createEmptyFormField();
    updateBody({ formdata: [...props.draft.body.formdata, created] });
    return;
  }
  updateFormRow(idx, { [field]: val });
}

function handleFormTypeChange(idx: number, nextType: "text" | "file") {
  if (idx === props.draft.body.formdata.length) {
    const created: NetDebugFormField = { ...ghostFormRow.value, enabled: true, type: nextType };
    ghostFormRow.value = createEmptyFormField();
    updateBody({ formdata: [...props.draft.body.formdata, created] });
    return;
  }
  updateFormRow(idx, { type: nextType });
}

function handleFormFilePick(idx: number, rowId: string, event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  if (file.size > 12 * 1024 * 1024) {
    message.error("单个上传文件不能超过 12 MB");
    return;
  }
  if (idx === props.draft.body.formdata.length) {
    const created: NetDebugFormField = {
      ...ghostFormRow.value,
      enabled: true,
      type: "file",
      key: ghostFormRow.value.key || "file",
      fileName: file.name,
      contentType: file.type || "application/octet-stream",
    };
    ghostFormRow.value = createEmptyFormField();
    emit("update:file", { key: created.id, file });
    updateBody({ formdata: [...props.draft.body.formdata, created] });
    return;
  }
  emit("update:file", { key: rowId, file });
  updateFormRow(idx, { fileName: file.name, contentType: file.type || "application/octet-stream" });
}

function clearFormFile(idx: number, rowId: string) {
  emit("update:file", { key: rowId, file: null });
  updateFormRow(idx, { fileName: undefined, contentType: undefined });
}

function removeFormRow(idx: number, rowId: string) {
  emit("update:file", { key: rowId, file: null });
  updateBody({ formdata: props.draft.body.formdata.filter((_, i) => i !== idx) });
}

function handleBinaryPick(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  if (file.size > 12 * 1024 * 1024) {
    message.error("二进制文件不能超过 12 MB");
    return;
  }
  emit("update:file", { key: "__binary__", file });
  updateBody({ binaryFileName: file.name, binaryContentType: file.type || "application/octet-stream" });
}

function clearBinaryFile() {
  emit("update:file", { key: "__binary__", file: null });
  updateBody({ binaryFileName: undefined, binaryContentType: undefined });
}
</script>

<style scoped>
.nd-req-pane {
  display: flex;
  flex-direction: column;
  height: 100%;
  min-height: 0;
  background: #ffffff;
}

.nd-url-bar {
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
  transition: border-color 0.15s, background 0.15s, box-shadow 0.15s;
}

.nd-url-composite:focus-within {
  background: #ffffff;
  border-color: #2563eb;
  box-shadow: 0 0 0 3px rgba(37, 99, 235, 0.12);
}

.nd-method-select {
  height: 100%;
  border: none;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  background: transparent;
  padding: 0 10px 0 12px;
  font-size: 13px;
  font-weight: 700;
  cursor: pointer;
  outline: none;
  flex-shrink: 0;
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
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  outline: none;
}

.nd-url-input::placeholder {
  font-family: inherit;
  color: #94a3b8;
  font-size: 13px;
}

.nd-url-clear-btn {
  border: none;
  background: transparent;
  color: #94a3b8;
  font-size: 16px;
  width: 28px;
  height: 28px;
  margin-right: 4px;
  border-radius: 50%;
  cursor: pointer;
}

.nd-url-clear-btn:hover {
  background: rgba(15, 23, 42, 0.06);
  color: #475569;
}

.nd-send-btn {
  height: 38px;
  min-width: 82px;
  padding: 0 18px;
  border: none;
  border-radius: 8px;
  background: #2563eb;
  color: #ffffff;
  font-size: 13.5px;
  font-weight: 600;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 6px;
  flex-shrink: 0;
  transition: background 0.15s;
}

.nd-send-btn:hover:not(:disabled) {
  background: #1d4ed8;
}

.nd-send-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.nd-send-btn--cancel {
  background: #dc2626;
}

.nd-send-btn--cancel:hover {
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
  position: relative;
  height: 38px;
  padding: 0 14px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 8px;
  background: #ffffff;
  color: #334155;
  font-size: 13px;
  font-weight: 500;
  cursor: pointer;
  flex-shrink: 0;
  display: inline-flex;
  align-items: center;
  gap: 5px;
}

.nd-save-btn:hover {
  background: #f8fafc;
  border-color: rgba(48, 67, 86, 0.32);
}

.nd-save-btn.is-dirty {
  border-color: rgba(37, 99, 235, 0.45);
  color: #1d4ed8;
}

.nd-dirty-dot {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: #2563eb;
}

.nd-var-preview {
  margin: 0 14px 6px;
  padding: 5px 10px;
  border-radius: 6px;
  background: #f1f5f9;
  font-size: 12px;
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
  flex-shrink: 0;
}

.nd-var-preview-label {
  color: #64748b;
  font-weight: 600;
}

.nd-var-preview-url {
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  word-break: break-all;
}

.nd-var-warning {
  color: #b45309;
  background: #fef3c7;
  padding: 1px 6px;
  border-radius: 4px;
  font-weight: 500;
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

.nd-req-body {
  flex: 1;
  min-height: 0;
  padding: 10px 14px 12px;
  overflow: auto;
  display: flex;
  flex-direction: column;
}

.nd-auth-panel {
  display: flex;
  flex-direction: column;
  gap: 14px;
  max-width: 640px;
}

.nd-auth-row {
  display: flex;
  align-items: center;
  gap: 12px;
  flex-wrap: wrap;
}

.nd-pill-group {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 3px;
  background: #f1f5f9;
  border-radius: 7px;
  flex-wrap: wrap;
}

.nd-pill-btn {
  border: none;
  background: transparent;
  color: #475569;
  font-size: 12px;
  font-weight: 500;
  padding: 4px 10px;
  border-radius: 5px;
  cursor: pointer;
}

.nd-pill-btn.active {
  background: #ffffff;
  color: #0f172a;
  font-weight: 600;
  box-shadow: 0 1px 2px rgba(15, 23, 42, 0.08);
}

.nd-auth-fields {
  display: flex;
  flex-direction: column;
  gap: 12px;
}

.nd-field-grid {
  display: grid;
  grid-template-columns: 1fr 180px;
  gap: 12px;
}

.nd-field-item {
  display: flex;
  flex-direction: column;
  gap: 5px;
}

.nd-field-label {
  font-size: 12.5px;
  font-weight: 600;
  color: #334155;
}

.nd-field-help {
  margin: 0;
  font-size: 12px;
  color: #64748b;
}

.nd-field-help code {
  background: #f1f5f9;
  padding: 1px 5px;
  border-radius: 4px;
  font-size: 11.5px;
}

.nd-text-input,
.nd-select-input {
  height: 34px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  border-radius: 6px;
  padding: 0 10px;
  font-size: 13px;
  color: #0f172a;
  background: #ffffff;
  outline: none;
  width: 100%;
}

.nd-text-input:focus,
.nd-select-input:focus {
  border-color: #2563eb;
}

.nd-secret-input-wrap {
  display: flex;
  align-items: center;
  gap: 6px;
}

.nd-eye-btn {
  height: 34px;
  padding: 0 10px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  border-radius: 6px;
  background: #f8fafc;
  color: #475569;
  font-size: 12px;
  cursor: pointer;
  flex-shrink: 0;
}

.nd-empty-box {
  flex: 1;
  display: flex;
  align-items: center;
  justify-content: center;
  color: #94a3b8;
  font-size: 13px;
  border: 1px dashed rgba(48, 67, 86, 0.16);
  border-radius: 8px;
  padding: 24px;
  text-align: center;
}

.nd-body-panel {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-body-toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
  flex-shrink: 0;
}

.nd-raw-controls {
  display: flex;
  align-items: center;
  gap: 8px;
}

.nd-mini-select {
  height: 28px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  border-radius: 6px;
  padding: 0 8px;
  font-size: 12px;
  color: #334155;
  background: #ffffff;
  outline: none;
}

.nd-text-btn {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  cursor: pointer;
  padding: 2px 6px;
  border-radius: 4px;
}

.nd-text-btn:hover {
  background: rgba(37, 99, 235, 0.08);
}

.nd-text-btn--danger {
  color: #dc2626;
}

.nd-json-lint {
  font-size: 11.5px;
  padding: 2px 7px;
  border-radius: 4px;
  font-weight: 500;
}

.nd-json-lint.is-ok {
  background: #dcfce7;
  color: #15803d;
}

.nd-json-lint.is-err {
  background: #fee2e2;
  color: #b91c1c;
}

.nd-body-editor-fill {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
}

.nd-formdata-scroll {
  flex: 1;
  min-height: 0;
  overflow: auto;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 6px;
}

.nd-kv-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 13px;
}

.nd-kv-table th {
  position: sticky;
  top: 0;
  background: #f8fafc;
  color: #475569;
  font-size: 12px;
  font-weight: 600;
  text-align: left;
  padding: 6px 8px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-kv-table td {
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
  padding: 0;
}

.nd-kv-table tr.is-disabled td {
  opacity: 0.5;
}

.nd-kv-input {
  width: 100%;
  border: none;
  outline: none;
  background: transparent;
  padding: 7px 8px;
  font-size: 13px;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
}

.nd-form-type-select {
  width: 100%;
  border: none;
  background: transparent;
  padding: 6px 8px;
  font-size: 12.5px;
  color: #334155;
  outline: none;
}

.nd-file-cell {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 4px 8px;
}

.nd-file-pick-btn {
  display: inline-flex;
  align-items: center;
  padding: 3px 10px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 5px;
  background: #f8fafc;
  color: #334155;
  font-size: 12px;
  cursor: pointer;
  flex-shrink: 0;
}

.nd-file-pick-btn:hover {
  background: #eef2f6;
}

.nd-file-pick-btn--primary {
  background: #2563eb;
  border-color: #2563eb;
  color: #ffffff;
  padding: 6px 14px;
}

.nd-file-pick-btn--primary:hover {
  background: #1d4ed8;
}

.nd-file-name {
  font-size: 12px;
  color: #0f172a;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.nd-file-name--stale {
  color: #b45309;
}

.nd-file-placeholder {
  font-size: 12px;
  color: #94a3b8;
}

.nd-row-del-btn {
  width: 24px;
  height: 24px;
  border: none;
  background: transparent;
  color: #94a3b8;
  font-size: 16px;
  border-radius: 4px;
  cursor: pointer;
}

.nd-row-del-btn:hover {
  color: #dc2626;
  background: rgba(220, 38, 38, 0.08);
}

.nd-binary-box {
  flex: 1;
  display: flex;
  align-items: center;
  justify-content: center;
}

.nd-binary-card {
  width: 100%;
  max-width: 480px;
  padding: 24px;
  border: 1px dashed rgba(48, 67, 86, 0.24);
  border-radius: 10px;
  background: #f8fafc;
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 12px;
  text-align: center;
}

.nd-binary-info {
  display: flex;
  flex-direction: column;
  gap: 4px;
  font-size: 13px;
}

.nd-binary-info span {
  font-size: 12px;
  color: #64748b;
}

.nd-binary-actions {
  display: flex;
  align-items: center;
  gap: 10px;
}

.nd-binary-empty {
  margin: 0;
  font-size: 13px;
  color: #64748b;
}

.nd-settings-panel {
  max-width: 720px;
}

.nd-settings-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(260px, 1fr));
  gap: 12px;
}

.nd-setting-item {
  border: 1px solid rgba(48, 67, 86, 0.12);
  border-radius: 8px;
  padding: 12px;
  background: #fafcfd;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.nd-setting-item--full {
  grid-column: 1 / -1;
}

.nd-setting-meta {
  display: flex;
  flex-direction: column;
  gap: 2px;
}

.nd-setting-meta strong {
  font-size: 13px;
  color: #1e293b;
}

.nd-setting-meta span {
  font-size: 12px;
  color: #64748b;
}

.nd-num-input {
  height: 32px;
  width: 140px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 6px;
  padding: 0 8px;
  font-size: 13px;
  background: #ffffff;
}

.nd-num-input--sm {
  width: 76px;
}

.nd-redirect-controls {
  display: flex;
  align-items: center;
  gap: 12px;
}

.nd-switch {
  display: inline-flex;
  align-items: center;
  gap: 8px;
  font-size: 13px;
  color: #334155;
  cursor: pointer;
}

.nd-switch input {
  width: 15px;
  height: 15px;
  accent-color: #2563eb;
}

@media (max-width: 720px) {
  .nd-url-bar {
    flex-wrap: wrap;
    padding: 8px 10px;
  }

  .nd-url-composite {
    flex: 1 1 100%;
  }

  .nd-send-btn,
  .nd-save-btn {
    flex: 1;
  }

  .nd-field-grid {
    grid-template-columns: 1fr;
  }

  .nd-formdata-scroll {
    -webkit-overflow-scrolling: touch;
  }

  .nd-formdata-scroll .nd-kv-table {
    min-width: 500px;
  }

  .nd-file-cell {
    flex-wrap: wrap;
    gap: 6px;
  }

  .nd-row-del-btn {
    width: 32px;
    height: 32px;
  }
}
</style>
