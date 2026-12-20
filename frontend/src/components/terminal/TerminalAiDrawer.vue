<template>
  <template v-if="open">
    <div class="terminal-ai-drawer-backdrop" aria-hidden="true" @click="emit('close')" />
    <aside class="terminal-ai-drawer" aria-label="AI 终端助手">
      <header class="terminal-ai-drawer__header">
        <div class="terminal-ai-drawer__title-group">
          <n-icon size="16" class="terminal-ai-drawer__sparkle"><SparklesOutline /></n-icon>
          <span class="terminal-ai-drawer__title">AI 助手</span>
          <span v-if="targetLabel" class="terminal-ai-drawer__target" :title="`当前绑定终端：${targetLabel}`">
            {{ targetLabel }}
          </span>
        </div>
        <div class="terminal-ai-drawer__header-actions">
          <n-tooltip trigger="hover" placement="bottom">
            <template #trigger>
              <n-button
                quaternary
                circle
                size="tiny"
                :disabled="messages.length === 0 || streaming"
                aria-label="清空对话"
                @click="clearConversation"
              >
                <template #icon><n-icon><TrashOutline /></n-icon></template>
              </n-button>
            </template>
            清空对话
          </n-tooltip>
          <n-tooltip trigger="hover" placement="bottom">
            <template #trigger>
              <n-button quaternary circle size="tiny" aria-label="新建 AI 模型" @click="openQuickAddProfile">
                <template #icon><n-icon><AddOutline /></n-icon></template>
              </n-button>
            </template>
            新建 AI 模型
          </n-tooltip>
          <n-dropdown
            trigger="click"
            placement="bottom-end"
            :options="modelMenuOptions"
            @select="handleModelMenuSelect"
          >
            <n-button quaternary circle size="tiny" aria-label="模型配置与管理" title="模型配置与管理">
              <template #icon><n-icon><SettingsOutline /></n-icon></template>
            </n-button>
          </n-dropdown>
          <n-button quaternary circle size="tiny" aria-label="关闭 AI 助手" @click="emit('close')">
            <template #icon><n-icon><CloseOutline /></n-icon></template>
          </n-button>
        </div>
      </header>

    <div class="terminal-ai-drawer__toolbar">
      <div class="terminal-ai-drawer__profile-row">
        <n-select
          v-model:value="selectedProfileId"
          size="tiny"
          :options="profileOptions"
          :loading="loadingProfiles"
          placeholder="未配置 AI 模型"
          :disabled="profiles.length === 0 || streaming"
          class="terminal-ai-drawer__profile-select"
        />
        <n-tooltip trigger="hover" placement="bottom">
          <template #trigger>
            <n-button size="tiny" secondary circle aria-label="刷新模型列表" :loading="loadingProfiles" @click="loadProfiles">
              <template #icon><n-icon><RefreshOutline /></n-icon></template>
            </n-button>
          </template>
          刷新模型配置
        </n-tooltip>
      </div>

      <div class="terminal-ai-drawer__context-row">
        <n-select
          v-model:value="contextMode"
          size="tiny"
          :options="contextModeOptions"
          class="terminal-ai-drawer__context-select"
          @update:value="refreshContextPreview"
        />
        <button
          type="button"
          class="terminal-ai-chip"
          :class="{ active: redactEnabled }"
          title="发送终端输出前自动对密码、Token、私钥进行打码"
          @click="toggleRedact"
        >
          {{ redactEnabled ? "脱敏: 开" : "脱敏: 关" }}
        </button>
        <button
          type="button"
          class="terminal-ai-chip"
          :class="{ active: previewOpen }"
          :title="contextSummaryTitle"
          @click="togglePreview"
        >
          {{ contextBadgeText }}
        </button>
      </div>

      <div v-if="previewOpen" class="terminal-ai-drawer__preview">
        <div class="terminal-ai-drawer__preview-head">
          <span>
            {{ contextSnapshot.source === "selection" ? "当前选区" : contextSnapshot.source === "tail" ? "终端最近输出" : "未附带终端输出" }}
            <template v-if="contextSnapshot.lineCount > 0">
              · {{ contextSnapshot.lineCount }} 行（{{ contextSnapshot.charCount }} 字符）
            </template>
            <template v-if="contextSnapshot.redactedCount > 0">
              · 已脱敏 {{ contextSnapshot.redactedCount }} 处
            </template>
          </span>
          <button type="button" class="terminal-ai-link" @click="refreshContextPreview">刷新抓取</button>
        </div>
        <pre v-if="contextSnapshot.text" class="terminal-ai-drawer__preview-code">{{ contextSnapshot.text }}</pre>
        <div v-else class="terminal-ai-drawer__preview-empty">
          当前没有可附带的终端内容。可在终端中拖选报错片段，或切换抓取最近输出行数。
        </div>
      </div>
    </div>

    <div ref="messagesContainer" class="terminal-ai-drawer__messages" @scroll="handleMessagesScroll">
      <div v-if="!loadingProfiles && profiles.length === 0" class="terminal-ai-empty-setup">
        <div class="terminal-ai-empty-setup__icon">
          <n-icon size="24"><SparklesOutline /></n-icon>
        </div>
        <h4>配置第一个 AI 模型</h4>
        <p>支持 OpenAI、DeepSeek、通义千问以及本地 Ollama 等 OpenAI 兼容接口，API Key 加密保存在服务端。</p>
        <div class="terminal-ai-empty-setup__actions">
          <n-button type="primary" size="small" @click="openQuickAddProfile">立即添加模型</n-button>
          <n-button secondary size="small" @click="goToRuntimeSettings">打开运行配置</n-button>
        </div>
      </div>

      <div v-else-if="messages.length === 0" class="terminal-ai-welcome">
        <p class="terminal-ai-welcome__desc">
          {{ mode === "serial"
            ? "可分析串口启动日志、解析 HEX 报文、排查通信异常或生成设备调试指令。"
            : "可自然语言生成命令、诊断报错堆栈或总结当前终端输出，支持一键填入或执行。" }}
        </p>
        <div class="terminal-ai-quick-list">
          <button
            v-for="item in quickPrompts"
            :key="item.label"
            type="button"
            class="terminal-ai-quick-card"
            :disabled="streaming"
            @click="sendMessage(item.prompt)"
          >
            <span class="terminal-ai-quick-card__title">{{ item.label }}</span>
            <span class="terminal-ai-quick-card__sub">{{ item.prompt }}</span>
          </button>
        </div>
      </div>

      <template v-else>
        <div
          v-for="msg in messages"
          :key="msg.id"
          class="terminal-ai-msg"
          :class="`is-${msg.role}`"
        >
          <div class="terminal-ai-msg__meta">
            <span>{{ msg.role === "user" ? "你" : msg.model || "AI" }}</span>
            <span v-if="msg.contextBadge" class="terminal-ai-msg__ctx">{{ msg.contextBadge }}</span>
          </div>

          <div v-if="msg.role === 'user'" class="terminal-ai-msg__user-bubble">
            {{ msg.content }}
          </div>

          <div v-else class="terminal-ai-msg__assistant-body">
            <details v-if="msg.reasoning" class="terminal-ai-reasoning">
              <summary>思考过程（{{ msg.reasoning.length }} 字）</summary>
              <pre>{{ msg.reasoning }}</pre>
            </details>

            <template v-for="(segment, idx) in parseAssistantContent(msg.content)" :key="idx">
              <div
                v-if="segment.type === 'text'"
                class="terminal-ai-prose"
                v-html="segment.html"
              />
              <div
                v-else
                class="terminal-ai-cmd-card"
                :class="{ 'is-danger': Boolean(segment.dangerReason) }"
              >
                <div class="terminal-ai-cmd-card__head">
                  <span class="terminal-ai-cmd-card__lang">{{ segment.language }}</span>
                  <span v-if="segment.dangerReason" class="terminal-ai-cmd-card__danger">
                    <n-icon size="13"><WarningOutline /></n-icon>
                    高危：{{ segment.dangerReason }}
                  </span>
                </div>
                <pre class="terminal-ai-cmd-card__code">{{ segment.code }}</pre>
                <div class="terminal-ai-cmd-card__actions">
                  <button type="button" class="terminal-ai-cmd-btn" @click="copyCode(segment.code)">
                    复制
                  </button>
                  <template v-if="segment.isCommand">
                    <button type="button" class="terminal-ai-cmd-btn" @click="emit('insertCommand', segment.code)">
                      填入
                    </button>
                    <n-popconfirm
                      v-if="segment.dangerReason"
                      positive-text="确认执行"
                      negative-text="取消"
                      @positive-click="emit('runCommand', segment.code)"
                    >
                      <template #trigger>
                        <button
                          type="button"
                          class="terminal-ai-cmd-btn is-danger-run"
                          :disabled="!canRun"
                          :title="canRun ? '高危命令，点击二次确认后执行' : '当前终端未连接'"
                        >
                          执行 ↵
                        </button>
                      </template>
                      检测到高危操作（{{ segment.dangerReason }}），确认直接发送到终端执行？
                    </n-popconfirm>
                    <button
                      v-else
                      type="button"
                      class="terminal-ai-cmd-btn is-primary"
                      :disabled="!canRun"
                      :title="canRun ? '直接发送到当前终端执行' : '当前终端未连接'"
                      @click="emit('runCommand', segment.code)"
                    >
                      执行 ↵
                    </button>
                    <template v-if="executeCommand">
                      <n-popconfirm
                        v-if="segment.dangerReason"
                        positive-text="确认执行并回传"
                        negative-text="取消"
                        @positive-click="startRunAndObserve(segment.code)"
                      >
                        <template #trigger>
                          <button
                            type="button"
                            class="terminal-ai-cmd-btn is-danger-run"
                            :disabled="!canRun || streaming || Boolean(observing)"
                            :title="canRun ? '高危命令，二次确认后执行并自动把输出发回 AI' : '当前终端未连接'"
                          >
                            执行并回传 ↻
                          </button>
                        </template>
                        检测到高危操作（{{ segment.dangerReason }}），确认执行并将终端输出回传给 AI？
                      </n-popconfirm>
                      <button
                        v-else
                        type="button"
                        class="terminal-ai-cmd-btn is-observe"
                        :disabled="!canRun || streaming || Boolean(observing)"
                        :title="canRun ? '发送到终端执行，等待输出稳定后自动发回 AI 继续分析' : '当前终端未连接'"
                        @click="startRunAndObserve(segment.code)"
                      >
                        执行并回传 ↻
                      </button>
                    </template>
                    <button type="button" class="terminal-ai-cmd-btn" @click="emit('saveSnippet', segment.code)">
                      存片段
                    </button>
                  </template>
                </div>
              </div>
            </template>

            <div v-if="msg.streaming && !msg.content && !msg.reasoning" class="terminal-ai-typing">
              <n-spin size="small" />
              <span>正在思考…</span>
            </div>
            <div v-if="msg.error" class="terminal-ai-error">
              <n-icon size="14"><AlertCircleOutline /></n-icon>
              <span>{{ msg.error }}</span>
            </div>
          </div>
        </div>
      </template>
    </div>

    <div v-if="observing" class="terminal-ai-observe-banner" role="status">
      <div class="terminal-ai-observe-banner__info">
        <n-spin size="small" />
        <div class="terminal-ai-observe-banner__text">
          <strong>执行并监听输出中…</strong>
          <span>
            <code>{{ observing.previewCommand }}</code>
            · {{ observing.elapsedSec }}s
            <template v-if="observing.capturedLines > 0"> · 已捕获 {{ observing.capturedLines }} 行</template>
          </span>
        </div>
      </div>
      <div class="terminal-ai-observe-banner__actions">
        <button type="button" class="terminal-ai-cmd-btn is-primary" @click="finishRunAndObserveNow">
          立即回传
        </button>
        <button type="button" class="terminal-ai-cmd-btn" @click="cancelRunAndObserve">
          取消
        </button>
      </div>
    </div>

    <footer class="terminal-ai-drawer__composer">
      <n-input
        v-model:value="draft"
        type="textarea"
        size="small"
        :autosize="{ minRows: 2, maxRows: 5 }"
        :disabled="profiles.length === 0"
        :placeholder="profiles.length === 0 ? '请先添加 AI 模型配置' : '输入问题或想要的命令，Enter 发送，Shift+Enter 换行'"
        @keydown="handleInputKeydown"
      />
      <div class="terminal-ai-drawer__composer-bar">
        <span class="terminal-ai-drawer__composer-hint">
          {{ streaming ? "正在流式生成…" : "发送时自动按上方策略抓取最新终端上下文" }}
        </span>
        <n-button v-if="streaming" size="tiny" type="error" secondary @click="stopStreaming">
          <template #icon><n-icon><StopOutline /></n-icon></template>
          停止
        </n-button>
        <n-button
          v-else
          size="tiny"
          type="primary"
          :disabled="!draft.trim() || profiles.length === 0"
          @click="sendMessage()"
        >
          <template #icon><n-icon><PaperPlaneOutline /></n-icon></template>
          发送
        </n-button>
      </div>
    </footer>

    <ai-profile-editor-modal
      v-model:show="profileModalOpen"
      :editing-profile="editingProfile"
      dark
      @saved="handleProfileSaved"
    />
    </aside>
  </template>
</template>

<script setup lang="ts">
import {
  AddOutline,
  AlertCircleOutline,
  CloseOutline,
  PaperPlaneOutline,
  RefreshOutline,
  SettingsOutline,
  SparklesOutline,
  StopOutline,
  TrashOutline,
  WarningOutline,
} from "@vicons/ionicons5";
import { NButton, NDropdown, NIcon, NInput, NPopconfirm, NSelect, NSpin, NTooltip, useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, ref, watch } from "vue";
import { useRouter } from "vue-router";
import {
  fetchAiProfiles,
  streamAiChat,
  type AiChatMessagePayload,
  type AiProfile,
} from "@/api";
import AiProfileEditorModal from "@/components/settings/AiProfileEditorModal.vue";
import { writeClipboard } from "@/utils/clipboard";
import type { WebTerminalHandle } from "./WebTerminal.types";
import {
  buildRunAndObserveMessage,
  extractTerminalContext,
  extractTerminalOutputDelta,
  parseAssistantContent,
  quickPromptsForMode,
  redactSensitiveText,
  toTerminalContextPayload,
  type TerminalAiContextMode,
  type TerminalAiExtractedContext,
  type TerminalAiMode,
  type TerminalAiSnapshotMeta,
} from "./terminalAi";

interface ChatMessageItem {
  id: string;
  role: "user" | "assistant";
  content: string;
  reasoning?: string;
  model?: string;
  contextBadge?: string;
  streaming?: boolean;
  error?: string;
}

const STORAGE_PROFILE_KEY = "space-station:terminal-ai-profile-id";
const STORAGE_REDACT_KEY = "space-station:terminal-ai-redact";
const STORAGE_CONTEXT_MODE_KEY = "space-station:terminal-ai-context-mode";

const contextModeOptions: Array<{ label: string; value: TerminalAiContextMode }> = [
  { label: "自动（选区/最近100行）", value: "auto" },
  { label: "仅当前选区", value: "selection" },
  { label: "最近 50 行", value: "tail50" },
  { label: "最近 100 行", value: "tail100" },
  { label: "最近 200 行", value: "tail200" },
  { label: "不附带输出", value: "none" },
];

const props = withDefaults(
  defineProps<{
    open: boolean;
    mode: TerminalAiMode;
    targetLabel?: string;
    canRun?: boolean;
    getTerminalHandle: () => WebTerminalHandle | undefined;
    getTerminalMeta: () => TerminalAiSnapshotMeta;
    executeCommand?: (command: string) => Promise<boolean> | boolean;
  }>(),
  {
    targetLabel: "",
    canRun: false,
  },
);

const emit = defineEmits<{
  close: [];
  insertCommand: [command: string];
  runCommand: [command: string];
  saveSnippet: [command: string];
}>();

const router = useRouter();
const message = useMessage();

const profiles = ref<AiProfile[]>([]);
const loadingProfiles = ref(false);
const selectedProfileId = ref<string | null>(localStorage.getItem(STORAGE_PROFILE_KEY) || null);
const contextMode = ref<TerminalAiContextMode>(
  (localStorage.getItem(STORAGE_CONTEXT_MODE_KEY) as TerminalAiContextMode) || "auto",
);
const redactEnabled = ref<boolean>(localStorage.getItem(STORAGE_REDACT_KEY) !== "false");
const previewOpen = ref(false);
const profileModalOpen = ref(false);
const editingProfile = ref<AiProfile | null>(null);

const messages = ref<ChatMessageItem[]>([]);
const draft = ref("");
const streaming = ref(false);
const messagesContainer = ref<HTMLElement | null>(null);
const pinnedSelectionOverride = ref("");
let autoStickBottom = true;
let activeAbortController: AbortController | null = null;

interface ObservingSession {
  command: string;
  previewCommand: string;
  handle: WebTerminalHandle;
  beforeText: string;
  startActivityCount: number;
  startedAt: number;
  elapsedSec: number;
  capturedLines: number;
}
const observing = ref<ObservingSession | null>(null);
let observeTimer: number | null = null;

const contextSnapshot = ref<TerminalAiExtractedContext>({
  source: "none",
  text: "",
  lineCount: 0,
  charCount: 0,
  redactedCount: 0,
  meta: {},
});

const quickPrompts = computed(() => quickPromptsForMode(props.mode));

const profileOptions = computed(() =>
  profiles.value.map((p) => ({
    label: p.isDefault ? `${p.name} (${p.model}) · 默认` : `${p.name} (${p.model})`,
    value: p.id,
  })),
);

const activeProfile = computed(() => {
  if (!profiles.value.length) return null;
  return (
    profiles.value.find((p) => p.id === selectedProfileId.value) ??
    profiles.value.find((p) => p.isDefault) ??
    profiles.value[0]
  );
});

const contextBadgeText = computed(() => {
  if (contextMode.value === "none") return "无上下文";
  if (contextSnapshot.value.source === "selection") return `选区 ${contextSnapshot.value.lineCount} 行`;
  if (contextSnapshot.value.source === "tail") return `输出 ${contextSnapshot.value.lineCount} 行`;
  return "预览上下文";
});

const contextSummaryTitle = computed(() => {
  if (contextMode.value === "none") return "点击预览（当前不附带终端输出）";
  return "点击预览将发送给 AI 的终端上下文";
});

function createMessageId(): string {
  return `${Date.now()}-${Math.random().toString(16).slice(2, 8)}`;
}

async function loadProfiles() {
  loadingProfiles.value = true;
  try {
    const list = await fetchAiProfiles();
    profiles.value = list;
    const exists = list.some((item) => item.id === selectedProfileId.value);
    if (!exists) {
      const def = list.find((item) => item.isDefault) ?? list[0] ?? null;
      selectedProfileId.value = def ? def.id : null;
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "读取 AI 模型配置失败");
  } finally {
    loadingProfiles.value = false;
  }
}

function refreshContextPreview() {
  const extracted = extractTerminalContext(
    props.getTerminalHandle(),
    contextMode.value,
    redactEnabled.value,
    props.getTerminalMeta(),
  );
  if (extracted.source === "none" && contextMode.value === "selection" && pinnedSelectionOverride.value) {
    const raw = pinnedSelectionOverride.value;
    const redacted = redactEnabled.value ? redactSensitiveText(raw) : { text: raw, count: 0 };
    contextSnapshot.value = {
      source: "selection",
      text: redacted.text,
      lineCount: redacted.text.split(/\r?\n/).length,
      charCount: redacted.text.length,
      redactedCount: redacted.count,
      meta: props.getTerminalMeta(),
    };
    return;
  }
  if (extracted.source === "selection" && extracted.text) {
    pinnedSelectionOverride.value = "";
  }
  contextSnapshot.value = extracted;
}

function toggleRedact() {
  redactEnabled.value = !redactEnabled.value;
  localStorage.setItem(STORAGE_REDACT_KEY, String(redactEnabled.value));
  refreshContextPreview();
}

function togglePreview() {
  previewOpen.value = !previewOpen.value;
  if (previewOpen.value) refreshContextPreview();
}

const modelMenuOptions = computed(() => [
  ...(activeProfile.value
    ? [{ label: `编辑当前模型（${activeProfile.value.name}）`, key: "edit" }]
    : []),
  { label: "新建 AI 模型", key: "create" },
  { label: "前往运行配置管理全部模型", key: "manage" },
]);

function handleModelMenuSelect(key: string) {
  if (key === "edit") {
    openModelConfig();
  } else if (key === "create") {
    openQuickAddProfile();
  } else if (key === "manage") {
    goToRuntimeSettings();
  }
}

function handleDrawerKeydown(event: KeyboardEvent) {
  if (event.key !== "Escape" || !props.open || profileModalOpen.value) return;
  if (event.defaultPrevented) return;
  event.preventDefault();
  emit("close");
}

function openQuickAddProfile() {
  editingProfile.value = null;
  profileModalOpen.value = true;
}

function openModelConfig() {
  editingProfile.value = activeProfile.value;
  profileModalOpen.value = true;
}

function goToRuntimeSettings() {
  void router.push("/settings/runtime");
}

function handleProfileSaved(payload: { profile: AiProfile; profiles: AiProfile[] }) {
  profiles.value = payload.profiles;
  selectedProfileId.value = payload.profile.id;
}

function handleMessagesScroll() {
  const el = messagesContainer.value;
  if (!el) return;
  autoStickBottom = el.scrollHeight - el.scrollTop - el.clientHeight < 48;
}

function scrollToBottom(force = false) {
  if (!force && !autoStickBottom) return;
  void nextTick(() => {
    const el = messagesContainer.value;
    if (el) el.scrollTop = el.scrollHeight;
  });
}

function stopStreaming() {
  activeAbortController?.abort();
  activeAbortController = null;
}

function clearConversation() {
  cancelRunAndObserve();
  stopStreaming();
  messages.value = [];
}

function clearObserveTimer() {
  if (observeTimer !== null) {
    window.clearInterval(observeTimer);
    observeTimer = null;
  }
}

function cancelRunAndObserve() {
  clearObserveTimer();
  observing.value = null;
}

async function startRunAndObserve(command: string) {
  if (!props.executeCommand || streaming.value || observing.value) return;
  const handle = props.getTerminalHandle();
  if (!handle) {
    message.warning("当前终端未就绪");
    return;
  }
  const beforeText = handle.getBufferText();
  const startActivityCount = handle.getOutputActivity().count;
  const sent = await props.executeCommand(command);
  if (!sent) return;

  const firstLine = command.split(/\r?\n/).find((line) => line.trim())?.trim() ?? command.trim();
  const previewCommand = firstLine.length > 32 ? `${firstLine.slice(0, 32)}…` : firstLine;
  const startedAt = Date.now();
  observing.value = {
    command,
    previewCommand,
    handle,
    beforeText,
    startActivityCount,
    startedAt,
    elapsedSec: 0,
    capturedLines: 0,
  };

  const idleSettleMs = props.mode === "serial" ? 1600 : 1400;
  const noOutputTimeoutMs = 3500;
  const maxWaitMs = 15000;

  clearObserveTimer();
  observeTimer = window.setInterval(() => {
    const current = observing.value;
    if (!current) {
      clearObserveTimer();
      return;
    }
    const now = Date.now();
    const elapsedMs = now - current.startedAt;
    current.elapsedSec = Math.max(0, Math.floor(elapsedMs / 1000));

    const activity = current.handle.getOutputActivity();
    const hasNewActivity = activity.count > current.startActivityCount;
    if (hasNewActivity) {
      const deltaPreview = extractTerminalOutputDelta(current.beforeText, current.handle.getBufferText(), 4000);
      current.capturedLines = deltaPreview ? deltaPreview.split(/\r?\n/).length : 0;
    }

    const idleEnough = hasNewActivity && elapsedMs >= 800 && now - activity.lastAt >= idleSettleMs;
    const quietTimeout = !hasNewActivity && elapsedMs >= noOutputTimeoutMs;
    const hitMaxWait = elapsedMs >= maxWaitMs;
    if (idleEnough || quietTimeout || hitMaxWait) {
      void finishRunAndObserveNow();
    }
  }, 200);
}

async function finishRunAndObserveNow() {
  const current = observing.value;
  if (!current) return;
  clearObserveTimer();
  observing.value = null;

  const rawDelta = extractTerminalOutputDelta(current.beforeText, current.handle.getBufferText(), 12000);
  let finalDelta = rawDelta;
  let redactedCount = 0;
  if (redactEnabled.value && rawDelta) {
    const redacted = redactSensitiveText(rawDelta);
    finalDelta = redacted.text;
    redactedCount = redacted.count;
  }

  const lineCount = finalDelta ? finalDelta.split(/\r?\n/).length : 0;
  let badge = lineCount > 0 ? `已回传执行结果 · ${lineCount} 行` : "已执行（无新增输出）";
  if (redactedCount > 0) badge += `（已脱敏 ${redactedCount} 处）`;

  const followUp = buildRunAndObserveMessage(current.command, finalDelta, props.mode);
  await sendMessage(followUp, { skipExtraContext: true, customContextBadge: badge });
}

async function copyCode(code: string) {
  const ok = await writeClipboard(code);
  if (ok) message.success("已复制命令");
  else message.warning("复制失败，请检查剪贴板权限");
}

function handleInputKeydown(event: KeyboardEvent) {
  if (event.isComposing) return;
  if (event.key === "Enter" && !event.shiftKey) {
    event.preventDefault();
    void sendMessage();
  }
}

async function sendMessage(
  presetPrompt?: string,
  options?: { skipExtraContext?: boolean; customContextBadge?: string },
) {
  if (streaming.value) return;
  const text = (presetPrompt ?? draft.value).trim();
  if (!text) return;

  const profile = activeProfile.value;
  if (!profile) {
    message.warning("请先配置一个 AI 模型");
    return;
  }

  let contextPayload = undefined;
  let contextBadge = options?.customContextBadge ?? "";
  if (options?.skipExtraContext) {
    const metaOnly = props.getTerminalMeta();
    contextPayload = toTerminalContextPayload({
      source: "none",
      text: "",
      lineCount: 0,
      charCount: 0,
      redactedCount: 0,
      meta: metaOnly,
    });
  } else {
    refreshContextPreview();
    const extracted = contextSnapshot.value;
    contextPayload = toTerminalContextPayload(extracted);

    if (extracted.source === "selection") {
      contextBadge = `附带选区 ${extracted.lineCount} 行`;
    } else if (extracted.source === "tail") {
      contextBadge = `附带最近 ${extracted.lineCount} 行`;
    }
    if (contextBadge && extracted.redactedCount > 0) {
      contextBadge += `（已脱敏 ${extracted.redactedCount} 处）`;
    }
  }

  if (!presetPrompt) draft.value = "";
  previewOpen.value = false;

  const history: AiChatMessagePayload[] = messages.value
    .filter((item) => !item.error && item.content.trim().length > 0)
    .map((item) => ({ role: item.role, content: item.content }));
  history.push({ role: "user", content: text });

  messages.value.push({
    id: createMessageId(),
    role: "user",
    content: text,
    contextBadge,
  });

  const assistantMsg: ChatMessageItem = {
    id: createMessageId(),
    role: "assistant",
    content: "",
    reasoning: "",
    model: profile.model,
    streaming: true,
  };
  messages.value.push(assistantMsg);
  const assistantIndex = messages.value.length - 1;
  autoStickBottom = true;
  scrollToBottom(true);

  const controller = new AbortController();
  activeAbortController = controller;
  streaming.value = true;

  try {
    await streamAiChat(
      {
        profileId: profile.id,
        mode: props.mode,
        messages: history,
        terminalContext: contextPayload,
      },
      {
        onDelta(delta) {
          const target = messages.value[assistantIndex];
          if (!target) return;
          if (delta.content) target.content += delta.content;
          if (delta.reasoning) target.reasoning = (target.reasoning ?? "") + delta.reasoning;
          scrollToBottom();
        },
        onError(errMsg) {
          const target = messages.value[assistantIndex];
          if (target) target.error = errMsg;
        },
        onDone() {
          const target = messages.value[assistantIndex];
          if (target) target.streaming = false;
        },
      },
      controller.signal,
    );
  } catch (error) {
    const target = messages.value[assistantIndex];
    if (target) {
      if (error instanceof DOMException && error.name === "AbortError") {
        if (!target.content) target.content = "（已停止生成）";
      } else {
        target.error = error instanceof Error ? error.message : "AI 请求失败";
      }
    }
  } finally {
    const target = messages.value[assistantIndex];
    if (target) target.streaming = false;
    if (activeAbortController === controller) activeAbortController = null;
    streaming.value = false;
    scrollToBottom();
  }
}

watch(selectedProfileId, (val) => {
  if (val) localStorage.setItem(STORAGE_PROFILE_KEY, val);
});

watch(contextMode, (val) => {
  localStorage.setItem(STORAGE_CONTEXT_MODE_KEY, val);
});

watch(
  () => props.open,
  (isOpen) => {
    if (isOpen) {
      window.addEventListener("keydown", handleDrawerKeydown);
      void loadProfiles();
      refreshContextPreview();
    } else {
      window.removeEventListener("keydown", handleDrawerKeydown);
    }
  },
  { immediate: true },
);

watch(
  () => props.targetLabel,
  () => {
    if (props.open) refreshContextPreview();
  },
);

onBeforeUnmount(() => {
  window.removeEventListener("keydown", handleDrawerKeydown);
  cancelRunAndObserve();
  stopStreaming();
});

async function askWithSelection(selection: string, prompt?: string) {
  const trimmed = selection.trim();
  if (!trimmed) return;
  pinnedSelectionOverride.value = trimmed;
  contextMode.value = "selection";
  refreshContextPreview();
  if (profiles.value.length === 0) {
    await loadProfiles();
  }
  if (prompt && profiles.value.length > 0 && !streaming.value) {
    await sendMessage(prompt);
  } else {
    previewOpen.value = true;
  }
}

function continueFromInline(payload: { prompt: string; reply: string; model?: string }) {
  if (payload.prompt.trim()) {
    messages.value.push({
      id: createMessageId(),
      role: "user",
      content: payload.prompt.trim(),
    });
  }
  if (payload.reply.trim()) {
    messages.value.push({
      id: createMessageId(),
      role: "assistant",
      content: payload.reply.trim(),
      model: payload.model || activeProfile.value?.model,
    });
  }
  autoStickBottom = true;
  scrollToBottom(true);
}

async function askPrompt(prompt: string) {
  const trimmed = prompt.trim();
  if (!trimmed) return;
  if (profiles.value.length === 0) {
    await loadProfiles();
  }
  if (profiles.value.length > 0 && !streaming.value) {
    await sendMessage(trimmed, { skipExtraContext: true, customContextBadge: "附带设备监测快照" });
  } else {
    draft.value = trimmed;
  }
}

defineExpose({
  askPrompt,
  askWithSelection,
  continueFromInline,
});
</script>

<style scoped>
.terminal-ai-drawer-backdrop {
  display: none;
}
.terminal-ai-drawer {
  flex: 0 0 390px;
  width: 390px;
  max-width: 44vw;
  min-width: 300px;
  height: 100%;
  min-height: 0;
  display: flex;
  flex-direction: column;
  background: #12181d;
  color: #dce6eb;
  border-left: 1px solid #2b3842;
  overflow: hidden;
  z-index: 20;
}
.terminal-ai-drawer__header {
  flex: 0 0 auto;
  height: 40px;
  padding: 0 10px 0 12px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  background: #171e23;
  border-bottom: 1px solid #28353f;
}
.terminal-ai-drawer__title-group {
  min-width: 0;
  display: flex;
  align-items: center;
  gap: 6px;
}
.terminal-ai-drawer__sparkle {
  color: #8fbfbc;
  flex: 0 0 auto;
}
.terminal-ai-drawer__title {
  font-size: 13px;
  font-weight: 600;
  color: #eef5f8;
  white-space: nowrap;
}
.terminal-ai-drawer__target {
  max-width: 140px;
  padding: 1px 7px;
  border-radius: 999px;
  background: #1f2b33;
  border: 1px solid #354752;
  color: #a8c7c4;
  font-size: 11px;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.terminal-ai-drawer__header-actions {
  display: flex;
  align-items: center;
  gap: 2px;
}
.terminal-ai-drawer__toolbar {
  flex: 0 0 auto;
  padding: 8px 10px;
  display: flex;
  flex-direction: column;
  gap: 6px;
  background: #151c21;
  border-bottom: 1px solid #26333d;
}
.terminal-ai-drawer__profile-row {
  display: flex;
  align-items: center;
  gap: 6px;
}
.terminal-ai-drawer__profile-select {
  flex: 1 1 auto;
  min-width: 0;
}
.terminal-ai-drawer__context-row {
  display: flex;
  align-items: center;
  gap: 5px;
  flex-wrap: wrap;
}
.terminal-ai-drawer__context-select {
  flex: 1 1 140px;
  min-width: 120px;
}
.terminal-ai-chip {
  height: 24px;
  padding: 0 8px;
  border-radius: 6px;
  border: 1px solid #344450;
  background: #1d272f;
  color: #b7c8d1;
  font-size: 11px;
  cursor: pointer;
  white-space: nowrap;
}
.terminal-ai-chip:hover {
  border-color: #6ca4a0;
  color: #edf7f6;
}
.terminal-ai-chip.active {
  border-color: #5b9995;
  background: #233c3d;
  color: #b7ece8;
}
.terminal-ai-drawer__preview {
  margin-top: 2px;
  padding: 7px 8px;
  border-radius: 7px;
  background: #0d1216;
  border: 1px solid #2b3a44;
  display: flex;
  flex-direction: column;
  gap: 5px;
}
.terminal-ai-drawer__preview-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  font-size: 11px;
  color: #9bb0bc;
}
.terminal-ai-link {
  border: 0;
  padding: 0;
  background: transparent;
  color: #8fbfbc;
  font-size: 11px;
  cursor: pointer;
}
.terminal-ai-link:hover {
  text-decoration: underline;
}
.terminal-ai-drawer__preview-code {
  margin: 0;
  max-height: 120px;
  overflow: auto;
  font: 11px/1.45 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #c8d6de;
  white-space: pre-wrap;
  word-break: break-all;
}
.terminal-ai-drawer__preview-empty {
  font-size: 11px;
  color: #879ba7;
  line-height: 1.45;
}
.terminal-ai-drawer__messages {
  flex: 1 1 auto;
  min-height: 0;
  overflow-y: auto;
  padding: 12px 10px;
  display: flex;
  flex-direction: column;
  gap: 12px;
}
.terminal-ai-empty-setup {
  margin: auto 0;
  padding: 18px 14px;
  border-radius: 10px;
  background: #172026;
  border: 1px dashed #354754;
  text-align: center;
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 8px;
}
.terminal-ai-empty-setup__icon {
  width: 42px;
  height: 42px;
  border-radius: 12px;
  display: grid;
  place-items: center;
  background: rgba(143, 191, 188, 0.14);
  color: #8fbfbc;
}
.terminal-ai-empty-setup h4 {
  margin: 0;
  font-size: 14px;
  color: #eef5f8;
}
.terminal-ai-empty-setup p {
  margin: 0;
  font-size: 12px;
  color: #9cb0bc;
  line-height: 1.5;
}
.terminal-ai-empty-setup__actions {
  margin-top: 4px;
  display: flex;
  gap: 8px;
}
.terminal-ai-welcome {
  display: flex;
  flex-direction: column;
  gap: 10px;
}
.terminal-ai-welcome__desc {
  margin: 0;
  font-size: 12px;
  color: #9bb0bc;
  line-height: 1.55;
}
.terminal-ai-quick-list {
  display: flex;
  flex-direction: column;
  gap: 7px;
}
.terminal-ai-quick-card {
  width: 100%;
  text-align: left;
  padding: 9px 10px;
  border-radius: 8px;
  border: 1px solid #2b3a44;
  background: #172026;
  color: #dce6eb;
  cursor: pointer;
  display: flex;
  flex-direction: column;
  gap: 3px;
  transition: border-color 0.15s ease, background 0.15s ease;
}
.terminal-ai-quick-card:hover:not(:disabled) {
  border-color: #6ea9a5;
  background: #1d2b32;
}
.terminal-ai-quick-card__title {
  font-size: 12px;
  font-weight: 600;
  color: #b7ece8;
}
.terminal-ai-quick-card__sub {
  font-size: 11px;
  color: #8fa4b0;
  line-height: 1.4;
}
.terminal-ai-msg {
  display: flex;
  flex-direction: column;
  gap: 4px;
}
.terminal-ai-msg__meta {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 6px;
  font-size: 11px;
  color: #899eab;
}
.terminal-ai-msg__ctx {
  padding: 1px 6px;
  border-radius: 999px;
  background: #1c2931;
  color: #9bc7c4;
  font-size: 10px;
}
.terminal-ai-msg__user-bubble {
  padding: 8px 10px;
  border-radius: 9px;
  background: #21343d;
  border: 1px solid #35505c;
  color: #eef6f9;
  font-size: 12.5px;
  line-height: 1.55;
  white-space: pre-wrap;
  word-break: break-word;
}
.terminal-ai-msg__assistant-body {
  padding: 9px 10px;
  border-radius: 9px;
  background: #161f25;
  border: 1px solid #27353f;
  display: flex;
  flex-direction: column;
  gap: 8px;
}
.terminal-ai-reasoning {
  border-radius: 6px;
  background: #10171c;
  border: 1px solid #25333d;
  padding: 5px 8px;
  font-size: 11px;
  color: #92a7b4;
}
.terminal-ai-reasoning summary {
  cursor: pointer;
  user-select: none;
}
.terminal-ai-reasoning pre {
  margin: 6px 0 0;
  white-space: pre-wrap;
  word-break: break-word;
  font: 11px/1.45 ui-monospace, SFMono-Regular, Menlo, monospace;
}
.terminal-ai-prose {
  font-size: 12.5px;
  line-height: 1.6;
  color: #d9e4ea;
  word-break: break-word;
}
.terminal-ai-prose :deep(p) {
  margin: 0 0 6px;
}
.terminal-ai-prose :deep(p:last-child) {
  margin-bottom: 0;
}
.terminal-ai-prose :deep(ul) {
  margin: 4px 0 6px;
  padding-left: 18px;
}
.terminal-ai-prose :deep(li) {
  margin: 2px 0;
}
.terminal-ai-prose :deep(h3),
.terminal-ai-prose :deep(h4),
.terminal-ai-prose :deep(h5),
.terminal-ai-prose :deep(h6) {
  margin: 6px 0 4px;
  font-size: 12.5px;
  color: #f0f6f8;
}
.terminal-ai-prose :deep(code) {
  padding: 1px 4px;
  border-radius: 4px;
  background: #233039;
  color: #b8ece8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11.5px;
}
.terminal-ai-cmd-card {
  border-radius: 8px;
  overflow: hidden;
  border: 1px solid #30424e;
  background: #0d1317;
}
.terminal-ai-cmd-card.is-danger {
  border-color: #9e4540;
}
.terminal-ai-cmd-card__head {
  padding: 4px 8px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  background: #172128;
  border-bottom: 1px solid #25333d;
  font-size: 11px;
}
.terminal-ai-cmd-card__lang {
  color: #8ea5b3;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.terminal-ai-cmd-card__danger {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  color: #ffaba4;
  font-weight: 600;
}
.terminal-ai-cmd-card__code {
  margin: 0;
  padding: 8px 10px;
  overflow-x: auto;
  font: 12px/1.5 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #e6f2f5;
  white-space: pre;
}
.terminal-ai-cmd-card__actions {
  padding: 5px 7px;
  display: flex;
  flex-wrap: wrap;
  gap: 5px;
  border-top: 1px solid #1e2b34;
  background: #121a20;
}
.terminal-ai-cmd-btn {
  height: 24px;
  padding: 0 8px;
  border-radius: 5px;
  border: 1px solid #3b4e5a;
  background: #222f38;
  color: #d8e5ec;
  font-size: 11px;
  cursor: pointer;
}
.terminal-ai-cmd-btn:hover:not(:disabled) {
  border-color: #8fbfbc;
  color: #ffffff;
}
.terminal-ai-cmd-btn.is-primary {
  background: #2b5957;
  border-color: #5b9e9a;
  color: #e9ffff;
}
.terminal-ai-cmd-btn.is-primary:hover:not(:disabled) {
  background: #35706d;
}
.terminal-ai-cmd-btn.is-observe {
  background: #1f3d4f;
  border-color: #4f8aa8;
  color: #dff4ff;
}
.terminal-ai-cmd-btn.is-observe:hover:not(:disabled) {
  background: #285168;
  border-color: #7cc0e0;
}
.terminal-ai-cmd-btn.is-danger-run {
  background: #5a2623;
  border-color: #a64a45;
  color: #ffd9d6;
}
.terminal-ai-cmd-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}
.terminal-ai-typing {
  display: flex;
  align-items: center;
  gap: 7px;
  font-size: 12px;
  color: #9ab2bf;
}
.terminal-ai-error {
  display: flex;
  align-items: flex-start;
  gap: 6px;
  padding: 6px 8px;
  border-radius: 6px;
  background: rgba(208, 48, 80, 0.14);
  border: 1px solid rgba(208, 48, 80, 0.35);
  color: #ffb1bb;
  font-size: 12px;
  line-height: 1.45;
}
.terminal-ai-observe-banner {
  flex: 0 0 auto;
  padding: 8px 10px;
  display: flex;
  flex-direction: column;
  gap: 7px;
  background: #14232d;
  border-top: 1px solid #35586c;
}
.terminal-ai-observe-banner__info {
  display: flex;
  align-items: flex-start;
  gap: 8px;
}
.terminal-ai-observe-banner__text {
  min-width: 0;
  display: flex;
  flex-direction: column;
  gap: 2px;
  font-size: 11.5px;
  color: #a9c5d4;
}
.terminal-ai-observe-banner__text strong {
  color: #e4f4fb;
  font-size: 12px;
}
.terminal-ai-observe-banner__text code {
  padding: 1px 4px;
  border-radius: 4px;
  background: #0d161c;
  color: #b7ece8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.terminal-ai-observe-banner__actions {
  display: flex;
  justify-content: flex-end;
  gap: 6px;
}
.terminal-ai-drawer__composer {
  flex: 0 0 auto;
  padding: 8px 10px;
  display: flex;
  flex-direction: column;
  gap: 6px;
  background: #171e23;
  border-top: 1px solid #2b3842;
}
.terminal-ai-drawer__composer-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}
.terminal-ai-drawer__composer-hint {
  font-size: 11px;
  color: #8398a5;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
@media (max-width: 900px) {
  .terminal-ai-drawer-backdrop {
    display: block;
    position: fixed;
    inset: 0;
    z-index: 59;
    background: rgba(6, 10, 14, 0.56);
    backdrop-filter: blur(2px);
  }
  .terminal-ai-drawer {
    position: fixed;
    top: var(--terminal-visual-top, 0px);
    right: 0;
    bottom: auto;
    left: auto;
    height: var(--terminal-visual-height, 100dvh);
    width: min(100vw, 420px);
    max-width: 100vw;
    min-width: 0;
    z-index: 60;
    box-shadow: -8px 0 28px rgba(0, 0, 0, 0.55);
  }
  .terminal-ai-drawer__header {
    height: calc(44px + env(safe-area-inset-top, 0px));
    padding: env(safe-area-inset-top, 0px) 10px 0 12px;
  }
  .terminal-ai-drawer__header-actions :deep(.n-button) {
    width: 32px;
    height: 32px;
  }
  .terminal-ai-chip {
    min-height: 32px;
    height: auto;
    padding: 4px 10px;
    font-size: 12px;
  }
  .terminal-ai-cmd-btn {
    min-height: 32px;
    height: auto;
    padding: 4px 10px;
    font-size: 12px;
  }
  .terminal-ai-drawer__composer {
    padding-bottom: calc(8px + env(safe-area-inset-bottom, 0px));
  }
  .terminal-ai-drawer__composer :deep(textarea) {
    font-size: 16px;
  }
}
</style>
