<template>
  <section class="plugin-ai">
    <header class="plugin-ai__head">
      <div class="plugin-ai__title">
        <n-icon size="16" class="plugin-ai__icon"><SparklesOutline /></n-icon>
        <strong>AI 插件开发助手</strong>
        <span class="plugin-ai__sub">已内置 QuickJS <code>space.*</code> API 与防回显规范</span>
      </div>
      <div class="plugin-ai__controls">
        <n-select
          v-model:value="selectedProfileId"
          size="tiny"
          :options="profileOptions"
          :loading="loadingProfiles"
          placeholder="未配置 AI 模型"
          :disabled="profiles.length === 0 || streaming"
          class="plugin-ai__select"
        />
        <n-button size="tiny" secondary @click="profileModalOpen = true">配置模型</n-button>
      </div>
    </header>

    <div class="plugin-ai__examples">
      <button
        v-for="example in examples"
        :key="example.label"
        type="button"
        class="plugin-ai__chip"
        :disabled="streaming"
        @click="prompt = example.prompt"
      >
        {{ example.label }}
      </button>
    </div>

    <div class="plugin-ai__input-row">
      <n-input
        v-model:value="prompt"
        type="textarea"
        size="small"
        :autosize="{ minRows: 2, maxRows: 5 }"
        :disabled="streaming"
        placeholder="描述要实现的自动化逻辑，或直接粘贴一段终端交互日志让 AI 生成/修改插件（Ctrl/Cmd+Enter 生成）"
        @keydown="handleKeydown"
      />
      <div class="plugin-ai__bar">
        <n-checkbox v-model:checked="includeCurrentDraft" size="small">
          附带当前编辑中的清单与源码
        </n-checkbox>
        <div class="plugin-ai__bar-actions">
          <n-button v-if="streaming" size="small" type="error" secondary @click="stopStreaming">停止</n-button>
          <n-button
            v-else
            size="small"
            type="primary"
            :disabled="!prompt.trim()"
            @click="generate"
          >
            <template #icon><n-icon><SparklesOutline /></n-icon></template>
            生成插件代码
          </n-button>
        </div>
      </div>
    </div>

    <div v-if="errorText" class="plugin-ai__error">
      <n-icon size="15"><AlertCircleOutline /></n-icon>
      <span>{{ errorText }}</span>
    </div>

    <div v-if="replyText || streaming" class="plugin-ai__output">
      <div class="plugin-ai__output-head">
        <span>
          <template v-if="streaming">正在生成插件代码…</template>
          <template v-else>
            已生成结果
            <template v-if="extractedJs"> · 含 index.js</template>
            <template v-if="extractedManifest"> · 含清单配置</template>
            <template v-if="detectedHosts.length"> · 检测到主机 {{ detectedHosts.join(", ") }}</template>
          </template>
        </span>
        <div v-if="!streaming && (extractedJs || extractedManifest)" class="plugin-ai__apply-btns">
          <n-button v-if="extractedJs && extractedManifest" size="tiny" type="primary" @click="applyAll">
            一键应用（源码 + 清单）
          </n-button>
          <n-button v-if="extractedJs" size="tiny" secondary @click="applyJsOnly">
            应用 index.js
          </n-button>
          <n-button v-if="extractedManifest" size="tiny" secondary @click="applyManifestOnly">
            应用清单
          </n-button>
        </div>
      </div>

      <div v-if="summaryProse" class="plugin-ai__prose" v-html="summaryProse" />
      <pre v-if="extractedJs" class="plugin-ai__code terminal-dark-scroll">{{ extractedJs }}</pre>
      <pre v-else-if="replyText" class="plugin-ai__code terminal-dark-scroll">{{ replyText }}</pre>
    </div>

    <ai-profile-editor-modal
      v-model:show="profileModalOpen"
      :editing-profile="activeProfile"
      @saved="handleProfileSaved"
    />
  </section>
</template>

<script setup lang="ts">
import { AlertCircleOutline, SparklesOutline } from "@vicons/ionicons5";
import { NButton, NCheckbox, NIcon, NInput, NSelect, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { fetchAiProfiles, streamAiChat, type AiProfile } from "@/api";
import AiProfileEditorModal from "@/components/settings/AiProfileEditorModal.vue";
import { parseAssistantContent } from "@/components/terminal/terminalAi";

export interface PluginAiManifestPatch {
  id?: string;
  name?: string;
  transports?: Array<"serial" | "ssh" | "browser-serial">;
  targets?: string[];
  allowedHosts?: string[];
  memoryLimitMiB?: number;
  executionTimeoutMs?: number;
  maxConcurrentRequests?: number;
  maxResponseBytes?: number;
}

const STORAGE_PROFILE_KEY = "space-station:terminal-ai-profile-id";

const examples = [
  {
    label: "自动触发 Webhook 告警",
    prompt: "当串口或 SSH 输出中出现 `Kernel panic` 或 `Out of memory` 时，向 `https://hooks.example.com/alert` 发送 JSON POST 告警（包含 sessionId、target 和匹配行），并做 30 秒/会话防重复处理。",
  },
  {
    label: "自定义标记查接口并回写",
    prompt: "监听 `@@LOOKUP:<请求ID>:<关键字>@@` 标记，带防回显去重，调用 `https://api.example.com/v1/lookup?q=<关键字>` 并把返回结果写入终端。",
  },
  {
    label: "设备启动自动登录/应答",
    prompt: "当串口输出出现 `login:` 时自动输入 `root\\r\\n`，出现 `Password:` 时输入预设密码占位符，注意用状态机防止死循环重复发送。",
  },
];

const props = defineProps<{
  currentManifestJson: string;
  currentSource: string;
  editingExisting: boolean;
}>();

const emit = defineEmits<{
  apply: [payload: { manifest?: PluginAiManifestPatch; source?: string; detectedHosts?: string[] }];
}>();

const message = useMessage();
const profiles = ref<AiProfile[]>([]);
const loadingProfiles = ref(false);
const selectedProfileId = ref<string | null>(localStorage.getItem(STORAGE_PROFILE_KEY) || null);
const profileModalOpen = ref(false);

const prompt = ref("");
const includeCurrentDraft = ref(true);
const replyText = ref("");
const errorText = ref("");
const streaming = ref(false);
let abortController: AbortController | null = null;

const profileOptions = computed(() =>
  profiles.value.map((p) => ({
    label: p.isDefault ? `${p.name} (${p.model}) · 默认` : `${p.name} (${p.model})`,
    value: p.id,
  })),
);

const activeProfile = computed<AiProfile | null>(() => {
  if (!profiles.value.length) return null;
  return (
    profiles.value.find((p) => p.id === selectedProfileId.value) ??
    profiles.value.find((p) => p.isDefault) ??
    profiles.value[0]
  );
});

const parsedSegments = computed(() => parseAssistantContent(replyText.value));

const extractedJs = computed(() => {
  const jsBlock = parsedSegments.value.find(
    (seg) => seg.type === "code" && ["js", "javascript", "ts", "mjs"].includes(seg.language.toLowerCase()),
  );
  if (jsBlock && jsBlock.type === "code") return jsBlock.code;
  const fallback = parsedSegments.value.find((seg) => seg.type === "code" && seg.language.toLowerCase() !== "json");
  return fallback && fallback.type === "code" ? fallback.code : "";
});

const extractedManifest = computed<PluginAiManifestPatch | null>(() => {
  const jsonBlock = parsedSegments.value.find(
    (seg) => seg.type === "code" && seg.language.toLowerCase() === "json",
  );
  if (!jsonBlock || jsonBlock.type !== "code") return null;
  try {
    const parsed = JSON.parse(jsonBlock.code) as Record<string, unknown>;
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return null;
    const patch: PluginAiManifestPatch = {};
    if (typeof parsed.id === "string" && parsed.id.trim()) patch.id = parsed.id.trim();
    if (typeof parsed.name === "string" && parsed.name.trim()) patch.name = parsed.name.trim();
    if (Array.isArray(parsed.transports)) {
      const valid = parsed.transports.filter(
        (item): item is "serial" | "ssh" | "browser-serial" =>
          item === "serial" || item === "ssh" || item === "browser-serial",
      );
      if (valid.length) patch.transports = valid;
    }
    if (Array.isArray(parsed.targets)) {
      const valid = parsed.targets.filter((item): item is string => typeof item === "string" && item.trim().length > 0);
      if (valid.length) patch.targets = valid;
    }
    if (Array.isArray(parsed.allowedHosts)) {
      patch.allowedHosts = parsed.allowedHosts.filter(
        (item): item is string => typeof item === "string" && item.trim().length > 0,
      );
    }
    if (typeof parsed.memoryLimitMiB === "number") patch.memoryLimitMiB = parsed.memoryLimitMiB;
    if (typeof parsed.executionTimeoutMs === "number") patch.executionTimeoutMs = parsed.executionTimeoutMs;
    if (typeof parsed.maxConcurrentRequests === "number") patch.maxConcurrentRequests = parsed.maxConcurrentRequests;
    if (typeof parsed.maxResponseBytes === "number") patch.maxResponseBytes = parsed.maxResponseBytes;
    return Object.keys(patch).length > 0 ? patch : null;
  } catch {
    return null;
  }
});

const detectedHosts = computed<string[]>(() => {
  const code = extractedJs.value;
  if (!code) return [];
  const hosts = new Set<string>();
  const urlRegex = /https?:\/\/([a-zA-Z0-9.-]+)(?::\d+)?/g;
  let match: RegExpExecArray | null;
  while ((match = urlRegex.exec(code)) !== null) {
    const host = match[1]?.toLowerCase();
    if (host) hosts.add(host);
  }
  return Array.from(hosts);
});

const summaryProse = computed(() =>
  parsedSegments.value
    .filter((seg) => seg.type === "text")
    .map((seg) => (seg.type === "text" ? seg.html : ""))
    .join(""),
);

async function loadProfiles() {
  loadingProfiles.value = true;
  try {
    const list = await fetchAiProfiles();
    profiles.value = list;
    if (!list.some((item) => item.id === selectedProfileId.value)) {
      selectedProfileId.value = (list.find((item) => item.isDefault) ?? list[0])?.id ?? null;
    }
  } catch {
    // ignore
  } finally {
    loadingProfiles.value = false;
  }
}

function handleProfileSaved(payload: { profile: AiProfile; profiles: AiProfile[] }) {
  profiles.value = payload.profiles;
  selectedProfileId.value = payload.profile.id;
}

function stopStreaming() {
  abortController?.abort();
  abortController = null;
}

function handleKeydown(event: KeyboardEvent) {
  if ((event.metaKey || event.ctrlKey) && event.key === "Enter") {
    event.preventDefault();
    void generate();
  }
}

async function generate() {
  if (streaming.value) return;
  const text = prompt.value.trim();
  if (!text) return;
  const profile = activeProfile.value;
  if (!profile) {
    message.warning("请先配置一个 AI 模型");
    profileModalOpen.value = true;
    return;
  }

  replyText.value = "";
  errorText.value = "";
  streaming.value = true;

  let contextText = "";
  if (includeCurrentDraft.value) {
    contextText = `当前插件配置 (manifest.json):\n${props.currentManifestJson}\n\n当前源码 (index.js):\n${props.currentSource}`;
  }

  const controller = new AbortController();
  abortController = controller;

  try {
    await streamAiChat(
      {
        profileId: profile.id,
        mode: "terminal-plugin",
        messages: [
          {
            role: "user",
            content: props.editingExisting
              ? `请基于当前插件实现以下修改需求：\n${text}`
              : `请编写一个新的 Space Station 终端插件满足以下需求：\n${text}`,
          },
        ],
        terminalContext: contextText
          ? { source: "selection", title: "终端插件编辑器", text: contextText }
          : undefined,
      },
      {
        onDelta(delta) {
          if (delta.content) replyText.value += delta.content;
        },
        onError(msg) {
          errorText.value = msg;
        },
      },
      controller.signal,
    );
  } catch (error) {
    if (!(error instanceof DOMException && error.name === "AbortError")) {
      errorText.value = error instanceof Error ? error.message : "生成插件失败";
    }
  } finally {
    if (abortController === controller) abortController = null;
    streaming.value = false;
  }
}

function applyAll() {
  emit("apply", {
    manifest: extractedManifest.value ?? undefined,
    source: extractedJs.value || undefined,
    detectedHosts: detectedHosts.value,
  });
}

function applyJsOnly() {
  if (!extractedJs.value) return;
  emit("apply", { source: extractedJs.value, detectedHosts: detectedHosts.value });
}

function applyManifestOnly() {
  if (!extractedManifest.value) return;
  emit("apply", { manifest: extractedManifest.value, detectedHosts: detectedHosts.value });
}

watch(selectedProfileId, (val) => {
  if (val) localStorage.setItem(STORAGE_PROFILE_KEY, val);
});

onMounted(() => {
  void loadProfiles();
});

onBeforeUnmount(() => {
  stopStreaming();
});
</script>

<style scoped>
.plugin-ai {
  margin-bottom: 14px;
  padding: 12px 14px;
  border-radius: 10px;
  border: 1px solid rgba(37, 99, 235, 0.24);
  background: rgba(37, 99, 235, 0.04);
  display: flex;
  flex-direction: column;
  gap: 10px;
}
.plugin-ai__head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}
.plugin-ai__title {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}
.plugin-ai__icon {
  color: #2563eb;
}
.plugin-ai__sub {
  font-size: 11.5px;
  color: #64748b;
}
.plugin-ai__sub code {
  padding: 1px 4px;
  border-radius: 4px;
  background: rgba(37, 99, 235, 0.1);
  color: #1d4ed8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11px;
}
.plugin-ai__controls {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}
.plugin-ai__select {
  width: 220px;
}
.plugin-ai__examples {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}
.plugin-ai__chip {
  min-height: 30px;
  padding: 4px 10px;
  display: inline-flex;
  align-items: center;
  border-radius: 999px;
  border: 1px solid rgba(37, 99, 235, 0.28);
  background: #ffffff;
  color: #1d4ed8;
  font-size: 11.5px;
  cursor: pointer;
}
.plugin-ai__chip:hover:not(:disabled) {
  background: rgba(37, 99, 235, 0.1);
}
.plugin-ai__input-row {
  display: flex;
  flex-direction: column;
  gap: 8px;
}
.plugin-ai__bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}
.plugin-ai__bar-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}
.plugin-ai__error {
  display: flex;
  align-items: center;
  gap: 6px;
  padding: 7px 10px;
  border-radius: 7px;
  background: #fff0ed;
  color: #b42318;
  font-size: 12px;
}
.plugin-ai__output {
  display: flex;
  flex-direction: column;
  gap: 8px;
  padding-top: 8px;
  border-top: 1px solid rgba(37, 99, 235, 0.16);
}
.plugin-ai__output-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
  font-size: 12px;
  color: #334155;
}
.plugin-ai__apply-btns {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}
.plugin-ai__prose {
  font-size: 12.5px;
  line-height: 1.55;
  color: #334155;
}
.plugin-ai__prose :deep(p) {
  margin: 0 0 4px;
}
.plugin-ai__prose :deep(ul) {
  margin: 4px 0;
  padding-left: 18px;
}
.plugin-ai__prose :deep(code) {
  padding: 1px 4px;
  border-radius: 4px;
  background: rgba(15, 23, 42, 0.08);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11.5px;
}
.plugin-ai__code {
  margin: 0;
  max-height: 240px;
  overflow: auto;
  padding: 10px 12px;
  border-radius: 8px;
  background: #0f1720;
  color: #e2edf2;
  font: 11.5px/1.5 ui-monospace, SFMono-Regular, Menlo, monospace;
  white-space: pre;
}
@media (max-width: 640px) {
  .plugin-ai__select {
    width: 170px;
  }
}
</style>
