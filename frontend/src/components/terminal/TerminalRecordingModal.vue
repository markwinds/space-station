<template>
  <n-modal
    :show="show"
    preset="card"
    :title="title"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
    @after-leave="emit('after-leave')"
  >
    <div class="terminal-recording-options">
      <n-checkbox v-model:checked="draft.stripAnsi">过滤 ANSI 颜色和终端控制字符（推荐）</n-checkbox>
      <n-checkbox v-model:checked="draft.timestamps">为每行添加时间戳</n-checkbox>
      <p>录制内容仅缓存在当前浏览器标签内，停止后下载为日志文件。</p>
    </div>
    <template #footer>
      <div class="terminal-dialog-actions">
        <n-button @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" @click="confirm">开始录制</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NCheckbox, NModal } from "naive-ui";
import { reactive, watch } from "vue";
import type { RecordingOptions } from "./terminalRecording";

const props = withDefaults(defineProps<{
  show: boolean;
  title?: string;
}>(), {
  title: "开始会话录制",
});

const emit = defineEmits<{
  "update:show": [value: boolean];
  start: [options: RecordingOptions];
  "after-leave": [];
}>();

const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };
const draft = reactive<RecordingOptions>({ stripAnsi: true, timestamps: false });

watch(() => props.show, (visible) => {
  if (visible) {
    draft.stripAnsi = true;
    draft.timestamps = false;
  }
});

function confirm() {
  (document.activeElement as HTMLElement | null)?.blur();
  emit("start", { stripAnsi: draft.stripAnsi, timestamps: draft.timestamps });
}
</script>

<style scoped>
.terminal-recording-options {
  display: grid;
  gap: 12px;
}

.terminal-recording-options p {
  margin: 4px 0 0;
  color: #687783;
  font-size: 12px;
}

.terminal-dialog-actions {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 10px;
}

:global(.terminal-dialog) {
  --terminal-dialog-width: min(560px, calc(100vw - 32px));
}

@media (max-width: 760px) {
  :global(.terminal-dialog) {
    --terminal-dialog-width: 100vw;
    max-width: 100vw;
    max-height: 100dvh;
    margin: 0;
    border-radius: 0;
  }
}
</style>
