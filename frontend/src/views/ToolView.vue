<template>
  <section class="tool-view" :class="viewClass">
    <header v-if="!hideHeader" class="tool-header">
      <div class="tool-header-leading">
        <router-link class="tool-back-link" to="/" aria-label="返回工作台">
          <n-icon size="16"><ChevronBackOutline /></n-icon>
          <span>工作台</span>
        </router-link>
        <div>
          <p class="eyebrow">{{ tool?.category }}</p>
          <h2>{{ tool?.title }}</h2>
        </div>
      </div>
    </header>

    <component :is="component" />
  </section>
</template>

<script setup lang="ts">
import { ChevronBackOutline } from "@vicons/ionicons5";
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
</script>
