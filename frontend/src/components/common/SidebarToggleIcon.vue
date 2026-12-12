<template>
  <svg
    class="sidebar-toggle-icon"
    viewBox="0 0 18 18"
    fill="none"
    stroke="currentColor"
    stroke-width="1.5"
    stroke-linecap="round"
    stroke-linejoin="round"
    aria-hidden="true"
  >
    <rect x="2.25" y="3" width="13.5" height="12" rx="2.2" />
    <line x1="6.75" y1="3" x2="6.75" y2="15" />
    <rect
      v-if="!collapsed"
      x="3"
      y="3.75"
      width="3.2"
      height="10.5"
      rx="1"
      fill="currentColor"
      stroke="none"
      opacity="0.22"
    />
  </svg>
</template>

<script setup lang="ts">
withDefaults(
  defineProps<{
    collapsed?: boolean;
  }>(),
  { collapsed: false },
);
</script>

<style scoped>
.sidebar-toggle-icon {
  width: 1em;
  height: 1em;
  display: block;
}
</style>
