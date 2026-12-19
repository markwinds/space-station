<template>
  <section class="tool-view" :class="viewClass">
    <header v-if="!hideHeader" class="tool-header">
      <div class="tool-header-leading">
        <router-link class="tool-back-link" to="/" aria-label="返回工作台">
          <n-icon size="16"><ChevronBackOutline /></n-icon>
          <span>工作台</span>
        </router-link>
        <h2>{{ tool?.title }}</h2>
      </div>
      <div class="tool-header-actions">
        <button
          type="button"
          class="tool-header-btn"
          aria-label="打开命令面板"
          title="快捷搜索 (⌘K / Ctrl+K)"
          @click="openPalette"
        >
          <n-icon size="15"><SearchOutline /></n-icon>
          <kbd class="tool-header-kbd" data-i18n-ignore="true">{{ shortcutHint }}</kbd>
        </button>
      </div>
    </header>

    <component :is="component" />
  </section>
</template>

<script setup lang="ts">
import { ChevronBackOutline, SearchOutline } from "@vicons/ionicons5";
import { NIcon } from "naive-ui";
import { computed, type Component } from "vue";
import { RouterLink } from "vue-router";
import type { ToolDefinition } from "@/tools";

const props = defineProps<{
  tool?: ToolDefinition;
  component: Component;
  hideHeader?: boolean;
}>();
const viewClass = computed(() => ({
  "tool-view--fullscreen": props.hideHeader,
  "tool-view--habits": props.tool?.id === "habits",
}));
const isMac =
  typeof navigator !== "undefined" && /Mac|iPhone|iPad|iPod/i.test(navigator.platform || navigator.userAgent);
const shortcutHint = isMac ? "⌘K" : "Ctrl K";

function openPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}
</script>
