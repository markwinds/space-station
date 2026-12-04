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
      :placeholder="sendMode === 'hex' ? '例如：48 65 6C 6C 6F' : '输入要发送的内容'"
      @update:value="emit('update:command', $event)"
      @keyup.ctrl.enter="emit('send')"
      @keyup.meta.enter="emit('send')"
    />
    <n-select
      v-if="sendMode === 'text'"
      :value="lineEnding"
      class="serial-line-ending"
      :options="lineEndingOptions"
      size="small"
      @update:value="emit('update:lineEnding', $event)"
    />
    <n-button type="primary" size="small" :disabled="!canWrite" @click="emit('send')">发送</n-button>
  </div>
</template>

<script setup lang="ts">
import { NButton, NInput, NSelect } from "naive-ui";
import { lineEndingOptions, sendModeOptions, type LineEnding, type SendMode } from "./serialTypes";

defineProps<{
  sendMode: SendMode;
  command: string;
  lineEnding: LineEnding;
  canWrite: boolean;
}>();

const emit = defineEmits<{
  "update:sendMode": [value: SendMode];
  "update:command": [value: string];
  "update:lineEnding": [value: LineEnding];
  send: [];
}>();
</script>

<style scoped>
.serial-composer {
  padding: 10px 12px;
  display: flex;
  align-items: center;
  gap: 8px;
  border-top: 1px solid #2c3942;
  background: #151d23;
}

.serial-send-mode {
  width: 84px;
  flex: 0 0 auto;
}

.serial-command {
  min-width: 100px;
  flex: 1;
}

.serial-line-ending {
  width: 100px;
  flex: 0 0 auto;
}

@media (max-width: 760px) {
  .serial-composer {
    padding-bottom: max(10px, env(safe-area-inset-bottom));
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
}
</style>
