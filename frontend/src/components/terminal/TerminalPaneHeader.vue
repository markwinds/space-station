<template>
  <div
    class="terminal-pane-header"
    :class="{ focused }"
    @click="emit('focus')"
    @dblclick="emit('maximize')"
  >
    <span class="terminal-pane-header__accent" aria-hidden="true" />
    <span class="terminal-pane-header__dot" :class="status" />
    <strong class="terminal-pane-header__title">{{ title }}</strong>
    <span v-if="badge" class="terminal-pane-header__badge">{{ badge }}</span>
    <span class="terminal-pane-header__spacer" />
    <button
      class="terminal-pane-header__btn"
      type="button"
      title="最大化此窗格（退出分屏）"
      aria-label="最大化此窗格"
      @click.stop="emit('maximize')"
    >
      <n-icon size="13"><ExpandOutline /></n-icon>
    </button>
    <button
      class="terminal-pane-header__btn terminal-pane-header__btn--close"
      type="button"
      title="关闭此分屏窗格（保留标签）"
      aria-label="关闭此分屏窗格"
      @click.stop="emit('close-pane')"
    >
      <n-icon size="14"><CloseOutline /></n-icon>
    </button>
  </div>
</template>

<script setup lang="ts">
import { CloseOutline, ExpandOutline } from "@vicons/ionicons5";
import { NIcon } from "naive-ui";

defineProps<{
  title: string;
  badge?: string;
  status?: string;
  focused: boolean;
}>();

const emit = defineEmits<{
  focus: [];
  maximize: [];
  "close-pane": [];
}>();
</script>

<style scoped>
.terminal-pane-header {
  height: 26px;
  min-width: 0;
  padding: 0 6px 0 8px;
  display: flex;
  align-items: center;
  gap: 6px;
  border-bottom: 1px solid #26333c;
  background: #141c21;
  color: #95a7b3;
  font-size: 11px;
  user-select: none;
  cursor: pointer;
}

.terminal-pane-header.focused {
  background: #1b2830;
  color: #eaf3f6;
}

.terminal-pane-header__accent {
  width: 3px;
  height: 12px;
  flex: none;
  border-radius: 999px;
  background: var(--terminal-pane-color, #56b8c8);
  opacity: 0.65;
}

.terminal-pane-header.focused .terminal-pane-header__accent {
  opacity: 1;
}

.terminal-pane-header__dot {
  width: 6px;
  height: 6px;
  flex: none;
  border-radius: 50%;
  background: #7d8b95;
}

.terminal-pane-header__dot.connected,
.terminal-pane-header__dot.open {
  background: #58c284;
}

.terminal-pane-header__dot.connecting,
.terminal-pane-header__dot.reconnecting,
.terminal-pane-header__dot.authenticating {
  background: #e1b256;
}

.terminal-pane-header__dot.error {
  background: #e26c75;
}

.terminal-pane-header__title {
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  font-weight: 600;
}

.terminal-pane-header__badge {
  flex: none;
  padding: 0 5px;
  border: 1px solid #354652;
  border-radius: 999px;
  background: #1d2931;
  color: #8eb7b5;
  font: 600 10px/1.4 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
}

.terminal-pane-header__spacer {
  flex: 1;
}

.terminal-pane-header__btn {
  width: 20px;
  height: 20px;
  padding: 0;
  flex: none;
  display: grid;
  place-items: center;
  border: 0;
  border-radius: 4px;
  background: transparent;
  color: #8ca0ac;
  cursor: pointer;
}

.terminal-pane-header__btn:hover {
  background: #2b3c46;
  color: #ffffff;
}

.terminal-pane-header__btn--close:hover {
  background: #5a2a2f;
  color: #ffd5d8;
}
</style>
