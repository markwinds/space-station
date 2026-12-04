<template>
  <n-tooltip :disabled="canSplit || isSplit" trigger="hover" placement="bottom">
    <template #trigger>
      <span class="terminal-split-trigger">
        <n-dropdown trigger="click" :options="options" @select="emit('select', $event)">
          <n-button
            class="terminal-split-button"
            secondary
            circle
            size="tiny"
            :title="canSplit || isSplit ? `${splitLabel}；点击打开分屏菜单` : undefined"
            :aria-label="splitLabel"
            :disabled="!canSplit && !isSplit"
          >
            <template #icon><n-icon><GridOutline /></n-icon></template>
          </n-button>
        </n-dropdown>
      </span>
    </template>
    请先再打开一个终端标签，再使用分屏
  </n-tooltip>
</template>

<script setup lang="ts">
import { GridOutline } from "@vicons/ionicons5";
import { NButton, NDropdown, NIcon, NTooltip, type DropdownOption } from "naive-ui";

defineProps<{
  canSplit: boolean;
  isSplit: boolean;
  splitLabel: string;
  options: DropdownOption[];
}>();

const emit = defineEmits<{
  select: [key: string | number];
}>();
</script>

<style scoped>
.terminal-split-trigger {
  display: inline-flex;
  align-items: center;
}
</style>
