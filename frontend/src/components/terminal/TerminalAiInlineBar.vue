<template>
  <div v-if="open" class="terminal-ai-inline" role="region" aria-label="AI 快捷命令生成">
    <form class="terminal-ai-inline__form" @submit.prevent="generate">
      <n-icon size="15" class="terminal-ai-inline__icon"><SparklesOutline /></n-icon>
      <input
        ref="inputRef"
        v-model="prompt"
        type="text"
        class="terminal-ai-inline__input"
        autocomplete="off"
        :placeholder="placeholderText"
        :disabled="streaming"
        @keydown.esc.prevent.stop="handleClose"
      />
      <span v-if="activeProfileLabel" class="terminal-ai-inline__model" :title="activeProfileLabel">
        {{ activeProfileLabel }}
      </span>
      <n-button v-if="streaming" size="tiny" type="error" secondary @click="stopStreaming">
        停止
      </n-button>
      <n-button v-else size="tiny" type="primary" attr-type="submit" :disabled="!prompt.trim() || !activeProfile">
        生成
      </n-button>
      <button type="button" class="terminal-ai-inline__close" title="关闭 (Esc)" aria-label="关闭" @click="handleClose">
        <n-icon size="14"><CloseOutline /></n-icon>
      </button>
    </form>

    <div v-if="!loadingProfiles && profiles.length === 0" class="terminal-ai-inline__notice">
      <span>尚未配置 AI 模型，请先添加模型后使用快捷生成。</span>
      <button type="button" class="terminal-ai-inline__link" @click="emit('openDrawer')">打开 AI 助手配置</button>
    </div>

    <div v-else-if="errorText" class="terminal-ai-inline__notice is-error">
      <n-icon size="14"><AlertCircleOutline /></n-icon>
      <span>{{ errorText }}</span>
    </div>

    <div v-else-if="generatedCommand || rawReply || streaming" class="terminal-ai-inline__result">
      <div v-if="generatedCommand" class="terminal-ai-inline__cmd-row" :class="{ 'is-danger': Boolean(dangerReason) }">
        <code class="terminal-ai-inline__code">{{ generatedCommand }}</code>
        <div class="terminal-ai-inline__actions">
          <span v-if="dangerReason" class="terminal-ai-inline__danger">
            <n-icon size="13"><WarningOutline /></n-icon>
            {{ dangerReason }}
          </span>
          <button type="button" class="terminal-ai-inline__btn" @click="copyGenerated">复制</button>
          <button type="button" class="terminal-ai-inline__btn" @click="handleInsert">填入</button>
          <n-popconfirm
            v-if="dangerReason"
            positive-text="确认执行"
            negative-text="取消"
            @positive-click="handleRun"
          >
            <template #trigger>
              <button type="button" class="terminal-ai-inline__btn is-danger-run" :disabled="!canRun">
                执行 ↵
              </button>
            </template>
            高危操作（{{ dangerReason }}），确认直接执行？
          </n-popconfirm>
          <button v-else type="button" class="terminal-ai-inline__btn is-primary" :disabled="!canRun" @click="handleRun">
            执行 ↵
          </button>
          <button type="button" class="terminal-ai-inline__btn" @click="handleSaveSnippet">存片段</button>
          <button type="button" class="terminal-ai-inline__btn" title="转到右侧 AI 抽屉继续多轮追问" @click="handleContinueInDrawer">
            继续聊
          </button>
        </div>
      </div>
      <div v-else-if="streaming" class="terminal-ai-inline__streaming">
        <n-spin size="small" />
        <span>正在生成命令…</span>
      </div>
      <div v-if="explanationText" class="terminal-ai-inline__explain">
        {{ explanationText }}
      </div>
    </div>
  </div>
</template>

<script setup lang="ts">
import { AlertCircleOutline, CloseOutline, SparklesOutline, WarningOutline } from "@vicons/ionicons5";
import { NButton, NIcon, NPopconfirm, NSpin, useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, ref, watch } from "vue";
import { fetchAiProfiles, streamAiChat, type AiProfile } from "@/api";
import { writeClipboard } from "@/utils/clipboard";
import type { WebTerminalHandle } from "./WebTerminal.types";
import {
  detectDangerousCommand,
  extractTerminalContext,
  parseAssistantContent,
  toTerminalContextPayload,
  type TerminalAiMode,
  type TerminalAiSnapshotMeta,
} from "./terminalAi";

const STORAGE_PROFILE_KEY = "space-station:terminal-ai-profile-id";
const STORAGE_REDACT_KEY = "space-station:terminal-ai-redact";

const props = withDefaults(
  defineProps<{
    open: boolean;
    mode: TerminalAiMode;
    canRun?: boolean;
    getTerminalHandle: () => WebTerminalHandle | undefined;
    getTerminalMeta: () => TerminalAiSnapshotMeta;
  }>(),
  { canRun: false },
);

const emit = defineEmits<{
  close: [];
  openDrawer: [];
  insertCommand: [command: string];
  runCommand: [command: string];
  saveSnippet: [command: string];
  continueInDrawer: [payload: { prompt: string; reply: string; model?: string }];
}>();

const message = useMessage();
const inputRef = ref<HTMLInputElement | null>(null);
const profiles = ref<AiProfile[]>([]);
const loadingProfiles = ref(false);
const prompt = ref("");
const lastPrompt = ref("");
const rawReply = ref("");
const errorText = ref("");
const streaming = ref(false);
let abortController: AbortController | null = null;

const placeholderText = computed(() =>
  props.mode === "serial"
    ? "描述想发送的 AT / 调试命令或 HEX 帧，Enter 生成，Esc 关闭"
    : "用自然语言描述想执行的命令（如：查 8080 端口占用），Enter 生成，Esc 关闭",
);

const activeProfile = computed<AiProfile | null>(() => {
  if (!profiles.value.length) return null;
  const savedId = localStorage.getItem(STORAGE_PROFILE_KEY);
  return (
    profiles.value.find((item) => item.id === savedId) ??
    profiles.value.find((item) => item.isDefault) ??
    profiles.value[0]
  );
});

const activeProfileLabel = computed(() => activeProfile.value?.model ?? "");

const parsedSegments = computed(() => parseAssistantContent(rawReply.value));

const generatedCommand = computed(() => {
  const codeBlock = parsedSegments.value.find((seg) => seg.type === "code");
  if (codeBlock && codeBlock.type === "code") return codeBlock.code.trim();
  if (!streaming.value && rawReply.value.trim()) {
    const firstLine = rawReply.value.trim().split(/\r?\n/)[0]?.replace(/^`|`$/g, "").trim() ?? "";
    if (firstLine && !firstLine.includes("```")) return firstLine;
  }
  return "";
});

const dangerReason = computed(() => (generatedCommand.value ? detectDangerousCommand(generatedCommand.value) : ""));

const explanationText = computed(() => {
  const withoutCode = rawReply.value.replace(/```[\s\S]*?(?:```|$)/g, "").trim();
  return withoutCode.replace(/\s+/g, " ");
});

async function loadProfiles() {
  loadingProfiles.value = true;
  try {
    profiles.value = await fetchAiProfiles();
  } catch {
    // ignore; error will surface on submit
  } finally {
    loadingProfiles.value = false;
  }
}

function stopStreaming() {
  abortController?.abort();
  abortController = null;
}

function handleClose() {
  stopStreaming();
  emit("close");
}

async function generate() {
  if (streaming.value) return;
  const text = prompt.value.trim();
  if (!text) return;
  const profile = activeProfile.value;
  if (!profile) {
    errorText.value = "请先配置一个 AI 模型";
    return;
  }

  lastPrompt.value = text;
  rawReply.value = "";
  errorText.value = "";
  streaming.value = true;

  const redact = localStorage.getItem(STORAGE_REDACT_KEY) !== "false";
  const extracted = extractTerminalContext(props.getTerminalHandle(), "auto", redact, props.getTerminalMeta());
  // Keep inline prompt context snappy (tail 50 lines if not selection).
  const compactExtracted =
    extracted.source === "tail"
      ? extractTerminalContext(props.getTerminalHandle(), "tail50", redact, props.getTerminalMeta())
      : extracted;

  const controller = new AbortController();
  abortController = controller;

  try {
    await streamAiChat(
      {
        profileId: profile.id,
        mode: props.mode === "serial" ? "serial-inline" : "ssh-inline",
        messages: [{ role: "user", content: text }],
        terminalContext: toTerminalContextPayload(compactExtracted),
      },
      {
        onDelta(delta) {
          if (delta.content) rawReply.value += delta.content;
        },
        onError(msg) {
          errorText.value = msg;
        },
      },
      controller.signal,
    );
  } catch (error) {
    if (!(error instanceof DOMException && error.name === "AbortError")) {
      errorText.value = error instanceof Error ? error.message : "命令生成失败";
    }
  } finally {
    if (abortController === controller) abortController = null;
    streaming.value = false;
  }
}

async function copyGenerated() {
  if (!generatedCommand.value) return;
  const ok = await writeClipboard(generatedCommand.value);
  if (ok) message.success("已复制命令");
}

function handleInsert() {
  if (!generatedCommand.value) return;
  emit("insertCommand", generatedCommand.value);
  handleClose();
}

function handleRun() {
  if (!generatedCommand.value) return;
  emit("runCommand", generatedCommand.value);
  handleClose();
}

function handleSaveSnippet() {
  if (!generatedCommand.value) return;
  emit("saveSnippet", generatedCommand.value);
}

function handleContinueInDrawer() {
  emit("continueInDrawer", {
    prompt: lastPrompt.value || prompt.value.trim(),
    reply: rawReply.value,
    model: activeProfile.value?.model,
  });
  handleClose();
}

watch(
  () => props.open,
  (visible) => {
    if (visible) {
      void loadProfiles();
      void nextTick(() => {
        inputRef.value?.focus();
        inputRef.value?.select();
      });
    } else {
      stopStreaming();
    }
  },
  { immediate: true },
);

onBeforeUnmount(() => {
  stopStreaming();
});
</script>

<style scoped>
.terminal-ai-inline {
  flex: 0 0 auto;
  padding: 7px 10px;
  display: flex;
  flex-direction: column;
  gap: 6px;
  background: #141d23;
  border-top: 1px solid #35505c;
  color: #dce6eb;
}
.terminal-ai-inline__form {
  display: flex;
  align-items: center;
  gap: 7px;
}
.terminal-ai-inline__icon {
  color: #8fbfbc;
  flex: 0 0 auto;
}
.terminal-ai-inline__input {
  flex: 1 1 auto;
  min-width: 0;
  height: 28px;
  padding: 0 9px;
  border-radius: 6px;
  border: 1px solid #3b4f5c;
  background: #0e1419;
  color: #eef6f9;
  font-size: 12.5px;
  outline: none;
}
.terminal-ai-inline__input:focus {
  border-color: #8fbfbc;
  box-shadow: 0 0 0 2px rgba(143, 191, 188, 0.18);
}
.terminal-ai-inline__model {
  max-width: 150px;
  padding: 2px 7px;
  border-radius: 999px;
  background: #1d2a32;
  border: 1px solid #324550;
  color: #98b9b6;
  font-size: 11px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.terminal-ai-inline__close {
  width: 24px;
  height: 24px;
  padding: 0;
  border: 0;
  border-radius: 5px;
  background: transparent;
  color: #93a6b2;
  display: grid;
  place-items: center;
  cursor: pointer;
}
.terminal-ai-inline__close:hover {
  background: #25343e;
  color: #ffffff;
}
.terminal-ai-inline__notice {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12px;
  color: #9eb3bf;
}
.terminal-ai-inline__notice.is-error {
  color: #ffb0ba;
}
.terminal-ai-inline__link {
  border: 0;
  padding: 0;
  background: transparent;
  color: #8fbfbc;
  font-size: 12px;
  cursor: pointer;
  text-decoration: underline;
}
.terminal-ai-inline__result {
  display: flex;
  flex-direction: column;
  gap: 4px;
}
.terminal-ai-inline__cmd-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 6px 9px;
  border-radius: 7px;
  border: 1px solid #314652;
  background: #0d1317;
}
.terminal-ai-inline__cmd-row.is-danger {
  border-color: #9e4540;
}
.terminal-ai-inline__code {
  flex: 1 1 220px;
  min-width: 0;
  font: 12px/1.45 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #eaf5f7;
  white-space: pre-wrap;
  word-break: break-all;
}
.terminal-ai-inline__actions {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 5px;
}
.terminal-ai-inline__danger {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  font-size: 11px;
  font-weight: 600;
  color: #ffaba4;
}
.terminal-ai-inline__btn {
  height: 24px;
  padding: 0 8px;
  border-radius: 5px;
  border: 1px solid #3b4e5a;
  background: #212e37;
  color: #d8e5ec;
  font-size: 11px;
  cursor: pointer;
}
.terminal-ai-inline__btn:hover:not(:disabled) {
  border-color: #8fbfbc;
  color: #ffffff;
}
.terminal-ai-inline__btn.is-primary {
  background: #2b5957;
  border-color: #5b9e9a;
  color: #e9ffff;
}
.terminal-ai-inline__btn.is-danger-run {
  background: #5a2623;
  border-color: #a64a45;
  color: #ffd9d6;
}
.terminal-ai-inline__btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}
.terminal-ai-inline__streaming {
  display: flex;
  align-items: center;
  gap: 7px;
  font-size: 12px;
  color: #95adba;
}
.terminal-ai-inline__explain {
  font-size: 11.5px;
  color: #9bb1bd;
  line-height: 1.45;
  padding: 0 2px;
}
@media (max-width: 760px), (pointer: coarse) {
  .terminal-ai-inline__input {
    height: 36px;
    font-size: 16px;
  }
  .terminal-ai-inline__close {
    width: 34px;
    height: 34px;
  }
  .terminal-ai-inline__btn {
    min-height: 32px;
    height: auto;
    padding: 4px 10px;
    font-size: 12px;
  }
}
@media (max-width: 640px) {
  .terminal-ai-inline__model {
    display: none;
  }
}
</style>
