<template>
  <div class="serial-composer">
    <n-select
      :value="sendMode"
      class="serial-send-mode"
      :options="sendModeOptions"
      size="small"
      @update:value="emit('update:sendMode', $event)"
    />
    <n-input
      :value="command"
      class="serial-command"
      size="small"
      type="textarea"
      :autosize="{ minRows: 1, maxRows: 3 }"
      :placeholder="sendMode === 'hex' ? 'HEX 如 48 65 6C 6C 6F（Enter 发送）' : '输入发送内容（Enter 发送，Shift+Enter 换行）'"
      @update:value="emit('update:command', $event)"
      @keydown="handleKeydown"
    />
    <n-select
      v-if="sendMode === 'text'"
      :value="lineEnding"
      class="serial-line-ending"
      :options="lineEndingOptions"
      size="small"
      @update:value="emit('update:lineEnding', $event)"
    />
    <n-dropdown
      trigger="click"
      :options="historyOptions"
      :disabled="history.length === 0"
      @select="handleHistorySelect"
    >
      <n-button class="serial-history-btn" secondary size="small" :disabled="history.length === 0" title="发送历史">历史</n-button>
    </n-dropdown>
    <div class="serial-repeat-box" title="按固定周期重复发送当前内容">
      <n-checkbox
        :checked="repeatEnabled"
        :disabled="!canWrite || !command.trim()"
        @update:checked="emit('update:repeatEnabled', $event)"
      >定时</n-checkbox>
      <n-input-number
        :value="repeatIntervalMs"
        class="serial-repeat-ms"
        size="tiny"
        :min="50"
        :max="60000"
        :step="100"
        :show-button="false"
        :disabled="repeatEnabled"
        @update:value="handleIntervalChange"
      >
        <template #suffix>ms</template>
      </n-input-number>
    </div>
    <n-button type="primary" size="small" :disabled="!canWrite || !command.trim()" @click="emit('send')">发送</n-button>
  </div>
</template>

<script setup lang="ts">
import { NButton, NCheckbox, NDropdown, NInput, NInputNumber, NSelect } from "naive-ui";
import { computed } from "vue";
import { lineEndingOptions, sendModeOptions, type LineEnding, type SendMode } from "./serialTypes";

const props = defineProps<{
  sendMode: SendMode;
  command: string;
  lineEnding: LineEnding;
  history: string[];
  repeatEnabled: boolean;
  repeatIntervalMs: number;
  canWrite: boolean;
}>();

const emit = defineEmits<{
  "update:sendMode": [value: SendMode];
  "update:command": [value: string];
  "update:lineEnding": [value: LineEnding];
  "update:repeatEnabled": [value: boolean];
  "update:repeatIntervalMs": [value: number];
  send: [];
}>();

const historyOptions = computed(() =>
  props.history.map((item, index) => ({
    key: String(index),
    label: item.replace(/\s+/g, " ").slice(0, 64),
  })),
);

function handleHistorySelect(key: string | number) {
  const selected = props.history[Number(key)];
  if (selected !== undefined) emit("update:command", selected);
}

function handleIntervalChange(value: number | null) {
  const safe = Math.max(50, Math.min(60000, Math.trunc(Number(value) || 1000)));
  emit("update:repeatIntervalMs", safe);
}

function handleKeydown(event: KeyboardEvent) {
  if (event.isComposing) return;
  if (event.key === "Enter" && !event.shiftKey) {
    event.preventDefault();
    if (props.canWrite && props.command.trim()) emit("send");
  }
}
</script>

<style scoped>
.serial-composer {
  display: flex;
  align-items: center;
  gap: 7px;
}

.serial-send-mode {
  width: 78px;
  flex: 0 0 auto;
}

.serial-command {
  min-width: 120px;
  flex: 1;
}

.serial-command :deep(textarea) {
  font-family: "SFMono-Regular", Consolas, monospace;
}

.serial-line-ending {
  width: 90px;
  flex: 0 0 auto;
}

.serial-history-btn {
  flex: 0 0 auto;
}

.serial-repeat-box {
  padding: 0 7px;
  height: 28px;
  flex: 0 0 auto;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  border: 1px solid #30414c;
  border-radius: 6px;
  background: #121a20;
}

.serial-repeat-ms {
  width: 74px;
}

.serial-repeat-ms :deep(.n-input) {
  --n-height: 22px;
}

@media (max-width: 760px) {
  .serial-composer {
    flex-wrap: wrap;
  }

  .serial-command {
    order: -1;
    flex-basis: 100%;
  }

  .serial-send-mode,
  .serial-line-ending {
    flex: 1;
  }

  .serial-repeat-box {
    flex: 1;
    justify-content: space-between;
  }
}
</style>
