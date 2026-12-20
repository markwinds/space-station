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
      :class="{ 'is-empty': !command }"
      size="small"
      type="textarea"
      :autosize="{ minRows: 1, maxRows: 3 }"
      :input-props="{ enterkeyhint: 'send' }"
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
        class="serial-repeat-checkbox"
        :checked="repeatEnabled"
        :disabled="!canWrite || (!repeatEnabled && !command.trim())"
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
  --n-padding-vertical: 5px;
  --n-line-height-textarea: 22px;
}

.serial-command :deep(textarea),
.serial-command :deep(.n-input__textarea-mirror) {
  font-family: "SFMono-Regular", Consolas, monospace;
}

.serial-command.is-empty :deep(.n-input__textarea-mirror) {
  height: 32px !important;
  min-height: 32px !important;
  max-height: 32px !important;
  overflow: hidden !important;
}

.serial-line-ending {
  width: 90px;
  flex: 0 0 auto;
}

.serial-history-btn {
  flex: 0 0 auto;
}

.serial-repeat-box {
  box-sizing: border-box;
  padding: 0 6px 0 8px;
  height: 32px;
  flex: 0 0 auto;
  display: inline-flex;
  align-items: center;
  gap: 6px;
  border: 1px solid #30414c;
  border-radius: 6px;
  background: #121a20;
}

.serial-repeat-checkbox {
  flex: 0 0 auto;
  align-items: center;
  line-height: 1;
  --n-label-padding: 0 0 0 6px;
}

.serial-repeat-checkbox :deep(.n-checkbox-box-wrapper) {
  display: inline-flex;
  align-items: center;
  height: 16px;
}

.serial-repeat-checkbox :deep(.n-checkbox__label) {
  line-height: 1;
  white-space: nowrap;
}

.serial-repeat-ms {
  width: 88px;
  flex: 0 0 auto;
}

.serial-repeat-ms :deep(.n-input) {
  min-height: 22px !important;
  height: 22px;
  --n-height: 22px;
  --n-padding-left: 6px;
  --n-padding-right: 6px;
}

.serial-repeat-ms :deep(.n-input__input-el) {
  height: 22px;
  line-height: 22px;
}

.serial-repeat-ms :deep(.n-input__suffix) {
  margin-left: 3px;
  color: #8ea0ac;
  font-size: 11px;
}

@media (max-width: 760px) {
  .serial-composer {
    flex-wrap: wrap;
  }

  .serial-command {
    order: -1;
    flex-basis: 100%;
  }

  .serial-command :deep(textarea) {
    font-size: 16px;
  }

  .serial-send-mode,
  .serial-line-ending {
    flex: 1;
  }

  .serial-repeat-box {
    flex: 1;
    height: 36px;
    justify-content: space-between;
  }

  .serial-repeat-ms {
    width: 100px;
  }

  .serial-repeat-ms :deep(.n-input) {
    min-height: 32px !important;
    height: 32px;
    --n-height: 32px;
  }

  .serial-repeat-ms :deep(.n-input__input-el) {
    height: 32px;
    line-height: 32px;
    font-size: 16px;
  }
}
</style>
