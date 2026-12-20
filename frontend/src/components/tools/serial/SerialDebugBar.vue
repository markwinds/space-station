<template>
  <div class="serial-debug-bar" role="toolbar" aria-label="串口调试工具栏">
    <div v-if="supportsSerialParams" class="serial-debug-group">
      <n-select
        class="serial-debug-baud"
        size="tiny"
        filterable
        tag
        :value="session.settings.baudRate"
        :options="baudOptions"
        :disabled="session.reconnecting"
        title="快捷切换波特率（将自动重连当前串口）"
        @update:value="handleBaudUpdate"
      />
      <span class="serial-debug-frame" title="数据位 / 校验位 / 停止位">{{ frameSummary }}</span>
    </div>

    <div class="serial-debug-segmented" role="group" aria-label="接收显示格式">
      <button
        type="button"
        :class="{ active: view.receiveMode === 'text' }"
        :aria-pressed="view.receiveMode === 'text'"
        title="以 ASCII / UTF-8 文本显示接收数据"
        @click="emit('set-receive-mode', 'text')"
      >ASCII</button>
      <button
        type="button"
        :class="{ active: view.receiveMode === 'hex' }"
        :aria-pressed="view.receiveMode === 'hex'"
        title="以十六进制字节流显示接收数据"
        @click="emit('set-receive-mode', 'hex')"
      >HEX</button>
    </div>

    <button
      type="button"
      class="serial-debug-chip"
      :class="{ 'is-warning': view.paused }"
      :aria-pressed="view.paused"
      :title="view.paused ? '恢复实时滚屏并输出缓存数据' : '暂停屏幕滚动（后台继续接收与录制）'"
      @click="emit('toggle-pause')"
    >
      <n-icon size="13"><component :is="view.paused ? PlayOutline : PauseOutline" /></n-icon>
      <span>{{ view.paused ? `继续${pausedBytesLabel}` : "暂停" }}</span>
    </button>

    <button
      type="button"
      class="serial-debug-chip"
      title="清空当前终端屏幕"
      @click="emit('clear')"
    >
      <n-icon size="13"><TrashOutline /></n-icon>
      <span>清屏</span>
    </button>

    <div v-if="supportsHardwareSignals" class="serial-debug-group serial-debug-signals" role="group" aria-label="串口硬件信号线">
      <button
        type="button"
        class="serial-debug-signal"
        :class="{ active: session.dtr }"
        :disabled="session.status !== 'open'"
        :aria-pressed="session.dtr"
        title="切换 DTR (Data Terminal Ready) 电平"
        @click="emit('toggle-signal', 'dtr')"
      >DTR</button>
      <button
        type="button"
        class="serial-debug-signal"
        :class="{ active: session.rts }"
        :disabled="session.status !== 'open'"
        :aria-pressed="session.rts"
        title="切换 RTS (Request To Send) 电平"
        @click="emit('toggle-signal', 'rts')"
      >RTS</button>
      <button
        type="button"
        class="serial-debug-signal"
        :disabled="session.status !== 'open'"
        title="发送 250ms BREAK 信号脉冲"
        @click="emit('send-break')"
      >BRK</button>
    </div>

    <span class="serial-debug-spacer" />

    <button
      type="button"
      class="serial-debug-stats"
      title="实时收发统计；点击清零"
      @click="emit('reset-stats')"
    >
      <span>RX <b>{{ formatByteCount(session.rxBytes) }}</b></span>
      <span class="serial-debug-stats-sep">·</span>
      <span>TX <b>{{ formatByteCount(session.txBytes) }}</b></span>
    </button>
  </div>
</template>

<script setup lang="ts">
import { PauseOutline, PlayOutline, TrashOutline } from "@vicons/ionicons5";
import { NIcon, NSelect } from "naive-ui";
import { computed } from "vue";
import {
  baudOptions,
  formatByteCount,
  formatSerialFrameSummary,
  type ReceiveMode,
  type SerialSession,
  type SerialView,
} from "./serialTypes";

const props = defineProps<{
  session: SerialSession;
  view: SerialView;
}>();

const emit = defineEmits<{
  "change-baud": [baudRate: number];
  "set-receive-mode": [mode: ReceiveMode];
  "toggle-pause": [];
  clear: [];
  "toggle-signal": [signal: "dtr" | "rts"];
  "send-break": [];
  "reset-stats": [];
}>();

const supportsSerialParams = computed(() => props.session.location === "server" || props.session.location === "browser");
const supportsHardwareSignals = computed(() => props.session.location === "server" || props.session.location === "browser");
const frameSummary = computed(() => formatSerialFrameSummary(props.session.settings));
const pausedBytesLabel = computed(() => {
  const bytes = props.view.pauseBufferedBytes;
  return bytes > 0 ? ` (+${formatByteCount(bytes)})` : "";
});

function handleBaudUpdate(value: string | number) {
  const numeric = Math.trunc(Number(value));
  if (!Number.isFinite(numeric) || numeric < 300 || numeric > 4000000) return;
  if (numeric !== props.session.settings.baudRate) emit("change-baud", numeric);
}
</script>

<style scoped>
.serial-debug-bar {
  min-height: 34px;
  padding: 4px 10px;
  display: flex;
  align-items: center;
  gap: 7px;
  overflow-x: auto;
  overscroll-behavior-x: contain;
  scrollbar-width: none;
  border-bottom: 1px solid #26343d;
  background: #121a20;
  color: #b4c4ce;
  font-size: 11px;
}

.serial-debug-bar::-webkit-scrollbar {
  display: none;
}

.serial-debug-group {
  flex: none;
  display: inline-flex;
  align-items: center;
  gap: 5px;
}

.serial-debug-baud {
  width: 96px;
}

.serial-debug-baud :deep(.n-base-selection) {
  min-height: 24px;
  --n-height: 24px;
  font: 600 11px/1 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
}

.serial-debug-frame {
  padding: 2px 6px;
  border: 1px solid #2c3b46;
  border-radius: 4px;
  background: #182229;
  color: #8ea5b2;
  font: 600 10px/1.3 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
}

.serial-debug-segmented {
  flex: none;
  padding: 2px;
  display: inline-flex;
  gap: 2px;
  border: 1px solid #2e3e48;
  border-radius: 6px;
  background: #0d1318;
}

.serial-debug-segmented button {
  height: 20px;
  padding: 0 7px;
  border: 0;
  border-radius: 4px;
  background: transparent;
  color: #889aa6;
  font: 700 10px/1 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  cursor: pointer;
}

.serial-debug-segmented button:hover {
  color: #e4edf2;
}

.serial-debug-segmented button.active {
  background: #2f4b4d;
  color: #effbfb;
}

.serial-debug-chip {
  height: 24px;
  padding: 0 8px;
  flex: none;
  display: inline-flex;
  align-items: center;
  gap: 4px;
  border: 1px solid #354752;
  border-radius: 5px;
  background: #1c272f;
  color: #d4e0e7;
  font-size: 11px;
  white-space: nowrap;
  cursor: pointer;
}

.serial-debug-chip:hover {
  border-color: #6b9a97;
  background: #263640;
  color: #ffffff;
}

.serial-debug-chip.is-warning {
  border-color: #9e7a34;
  background: rgba(213, 164, 77, 0.2);
  color: #f3d287;
}

.serial-debug-signals {
  padding-left: 6px;
  border-left: 1px solid #283640;
}

.serial-debug-signal {
  height: 24px;
  padding: 0 7px;
  border: 1px solid #33444f;
  border-radius: 5px;
  background: #172128;
  color: #9ab0bc;
  font: 700 10px/1 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  cursor: pointer;
}

.serial-debug-signal:hover:not(:disabled) {
  border-color: #79a8a5;
  color: #ffffff;
}

.serial-debug-signal.active {
  border-color: #54a879;
  background: rgba(88, 185, 130, 0.22);
  color: #8ce3b1;
}

.serial-debug-signal:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.serial-debug-spacer {
  flex: 1;
}

.serial-debug-stats {
  height: 24px;
  padding: 0 8px;
  flex: none;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  border: 1px solid #2b3a44;
  border-radius: 5px;
  background: #151e24;
  color: #8da2ae;
  font: 11px/1 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  font-variant-numeric: tabular-nums;
  cursor: pointer;
}

.serial-debug-stats b {
  color: #d6e4eb;
  font-weight: 600;
}

.serial-debug-stats:hover {
  border-color: #526a77;
  color: #dce8ee;
}

.serial-debug-stats-sep {
  opacity: 0.5;
}

@media (max-width: 760px) {
  .serial-debug-bar {
    min-height: 40px;
    padding: 5px 18px 5px 10px;
    gap: 8px;
    -webkit-mask-image: linear-gradient(to right, #000 0, #000 calc(100% - 18px), transparent 100%);
    mask-image: linear-gradient(to right, #000 0, #000 calc(100% - 18px), transparent 100%);
  }

  .serial-debug-baud {
    width: 104px;
  }

  .serial-debug-baud :deep(.n-base-selection) {
    min-height: 30px;
    --n-height: 30px;
    font-size: 12px;
  }

  .serial-debug-segmented button {
    height: 26px;
    padding: 0 9px;
    font-size: 11px;
  }

  .serial-debug-chip,
  .serial-debug-signal,
  .serial-debug-stats {
    height: 30px;
    padding: 0 10px;
    font-size: 12px;
  }
}
</style>
