<template>
  <div class="terminal-action-bar">
    <n-tooltip v-if="ai" trigger="hover" placement="bottom">
      <template #trigger>
        <n-button
          class="terminal-action-bar__icon terminal-action-bar__ai"
          :class="{ 'is-active': aiOpen }"
          secondary
          circle
          size="tiny"
          :aria-pressed="aiOpen"
          aria-label="AI 终端助手"
          @click="emit('ai')"
        >
          <template #icon><n-icon><SparklesOutline /></n-icon></template>
        </n-button>
      </template>
      {{ aiOpen ? "关闭 AI 终端助手" : "打开 AI 终端助手" }}
    </n-tooltip>
    <n-tooltip v-if="search" trigger="hover" placement="bottom">
      <template #trigger>
        <n-button class="terminal-action-bar__icon" secondary circle size="tiny" aria-label="搜索终端" @click="emit('search')">
          <template #icon><n-icon><SearchOutline /></n-icon></template>
        </n-button>
      </template>
      搜索终端 · Ctrl+Shift+F / ⌘F
    </n-tooltip>
    <n-tooltip v-if="snippets" trigger="hover" placement="bottom">
      <template #trigger>
        <n-button class="terminal-action-bar__icon" secondary circle size="tiny" aria-label="命令片段" @click="emit('snippets')">
          <template #icon><n-icon><CodeSlashOutline /></n-icon></template>
        </n-button>
      </template>
      命令片段
    </n-tooltip>
    <n-tooltip v-if="recordingEnabled" trigger="hover" placement="bottom">
      <template #trigger>
        <n-button
          class="terminal-action-bar__recording"
          :class="{ 'terminal-action-bar__icon': !recording }"
          secondary
          :circle="!recording"
          size="tiny"
          :type="recording ? 'error' : 'default'"
          :aria-label="recording ? '停止终端录制' : '开始终端录制'"
          @click="emit('recording')"
        >
          <template #icon><n-icon><component :is="recording ? StopOutline : RadioButtonOnOutline" /></n-icon></template>
          <template v-if="recording">停止</template>
        </n-button>
      </template>
      {{ recording ? "停止终端录制并下载" : "开始终端录制" }}
    </n-tooltip>
    <n-dropdown v-if="moreOptions.length" trigger="click" :options="moreOptions" @select="handleMoreSelect">
      <n-button class="terminal-action-bar__icon" secondary circle size="tiny" title="更多终端操作" aria-label="更多终端操作">
        <template #icon><n-icon><EllipsisHorizontalOutline /></n-icon></template>
      </n-button>
    </n-dropdown>
  </div>
</template>

<script setup lang="ts">
import {
  CodeSlashOutline,
  EllipsisHorizontalOutline,
  RadioButtonOnOutline,
  SearchOutline,
  SparklesOutline,
  StopOutline,
} from "@vicons/ionicons5";
import { NButton, NDropdown, NIcon, NTooltip, type DropdownOption } from "naive-ui";
import { computed } from "vue";
import type { TerminalRenderer } from "./WebTerminal.types";

const props = withDefaults(defineProps<{
  ai?: boolean;
  aiOpen?: boolean;
  search?: boolean;
  snippets?: boolean;
  download?: boolean;
  clearable?: boolean;
  recordingEnabled?: boolean;
  recording?: boolean;
  settings?: boolean;
  renderer?: TerminalRenderer;
}>(), {
  ai: false,
  aiOpen: false,
  search: true,
  snippets: true,
  download: false,
  clearable: false,
  recordingEnabled: true,
  recording: false,
  settings: false,
  renderer: undefined,
});

const emit = defineEmits<{
  ai: [];
  search: [];
  snippets: [];
  download: [];
  clear: [];
  recording: [];
  settings: [];
}>();

const moreOptions = computed<DropdownOption[]>(() => {
  const options: DropdownOption[] = [];
  if (props.clearable) options.push({ label: "清空终端屏幕", key: "clear" });
  if (props.download) options.push({ label: "下载当前 Shell 日志", key: "download" });
  if (props.settings) options.push({ label: "终端外观与行为设置", key: "settings" });
  if (props.renderer) {
    if (options.length) options.push({ type: "divider", key: "renderer-divider" });
    options.push({
      label: `渲染引擎：${props.renderer === "webgl" ? "GPU (WebGL)" : "Canvas"}`,
      key: "renderer",
      disabled: true,
    });
  }
  return options;
});

function handleMoreSelect(key: string | number) {
  if (key === "clear") emit("clear");
  else if (key === "download") emit("download");
  else if (key === "settings") emit("settings");
}
</script>

<style scoped>
.terminal-action-bar { display: flex; align-items: center; gap: 5px; }
.terminal-action-bar :deep(.n-button) { color: #d8e1e6; background: #293842; border-color: #465965; }
.terminal-action-bar :deep(.n-button:not(.n-button--disabled):hover) { color: #102027; background: #8fbfbc; border-color: #8fbfbc; }
.terminal-action-bar :deep(.n-button:not(.n-button--disabled):focus) { color: #ffffff; background: #34434e; border-color: #78909d; }
.terminal-action-bar :deep(.n-button:not(.n-button--disabled):active) { color: #102027; background: #78aaa7; border-color: #9bc7c4; }
.terminal-action-bar :deep(.n-button:focus-visible) { box-shadow: 0 0 0 2px #101418, 0 0 0 4px #9bc7c4; }
.terminal-action-bar :deep(.n-button.n-button--disabled) { color: #8999a3; background: #202b32; border-color: #394852; opacity: 1; }
.terminal-action-bar :deep(.terminal-action-bar__icon) { width: 28px; min-width: 28px; height: 28px; padding: 0; }
.terminal-action-bar :deep(.terminal-action-bar__ai.is-active) { color: #102027; background: #8fbfbc; border-color: #8fbfbc; }
.terminal-action-bar :deep(.terminal-action-bar__recording.n-button--error-type) { color: #ffd8d5; background: #71352f; border-color: #a65349; }
.terminal-action-bar :deep(.terminal-action-bar__recording.n-button--error-type:hover),
.terminal-action-bar :deep(.terminal-action-bar__recording.n-button--error-type:focus) { color: #fff; background: #a8443a; border-color: #c25a4f; }
.terminal-action-bar :deep(.terminal-action-bar__recording.n-button--error-type:active) { color: #fff; background: #8f352d; border-color: #d06a5f; }
@media (max-width: 760px) {
  .terminal-action-bar { max-width: 100%; overflow-x: auto; scrollbar-width: none; }
  .terminal-action-bar::-webkit-scrollbar { display: none; }
}
</style>
