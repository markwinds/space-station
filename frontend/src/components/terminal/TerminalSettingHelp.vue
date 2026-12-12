<template>
  <n-tooltip :trigger="tooltipTrigger" placement="top">
    <template #trigger>
      <button class="terminal-setting-help" type="button" :aria-label="text">
        <n-icon size="14"><HelpCircleOutline /></n-icon>
      </button>
    </template>
    {{ text }}
  </n-tooltip>
</template>

<script setup lang="ts">
import { HelpCircleOutline } from "@vicons/ionicons5";
import { NIcon, NTooltip } from "naive-ui";

defineProps<{ text: string }>();
const tooltipTrigger = typeof window !== "undefined" && window.matchMedia("(hover: none)").matches ? "click" : "hover";
</script>

<style scoped>
.terminal-setting-help {
  width: 22px;
  height: 22px;
  padding: 0;
  display: inline-grid;
  place-items: center;
  border: 0;
  border-radius: 50%;
  background: transparent;
  color: #77858e;
  vertical-align: -4px;
  cursor: help;
}
.terminal-setting-help:hover,
.terminal-setting-help:focus-visible { background: #263741; color: #9bc7c4; outline: none; }
</style>
