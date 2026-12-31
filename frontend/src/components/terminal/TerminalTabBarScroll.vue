<template>
  <div class="terminal-tab-strip" :class="{ 'is-overflow': hasOverflow }">
    <button
      v-if="hasOverflow"
      type="button"
      class="terminal-tab-nav terminal-tab-nav--left"
      :disabled="!canScrollLeft"
      aria-label="向左滚动标签页"
      title="向左滚动标签页"
      @click="scrollByStep(-1)"
    >
      <n-icon :size="14"><ChevronBackOutline /></n-icon>
    </button>

    <div
      class="terminal-tab-viewport"
      :class="{
        'has-fade-left': hasOverflow && canScrollLeft,
        'has-fade-right': hasOverflow && canScrollRight,
      }"
    >
      <div
        ref="listRef"
        class="terminal-tab-scroller"
        :class="listClass"
        @scroll="updateScrollState"
        @wheel="handleWheel"
        @dragover.prevent="handleDragOver"
      >
        <slot />
      </div>
    </div>

    <button
      v-if="hasOverflow"
      type="button"
      class="terminal-tab-nav terminal-tab-nav--right"
      :disabled="!canScrollRight"
      aria-label="向右滚动标签页"
      title="向右滚动标签页"
      @click="scrollByStep(1)"
    >
      <n-icon :size="14"><ChevronForwardOutline /></n-icon>
    </button>

    <n-popover
      v-if="showPicker"
      v-model:show="pickerOpen"
      trigger="click"
      placement="bottom-end"
      :show-arrow="false"
      raw
      @update:show="handlePickerToggle"
    >
      <template #trigger>
        <button
          type="button"
          class="terminal-tab-picker-btn"
          :class="{ 'is-open': pickerOpen }"
          aria-label="查看全部已打开标签页"
          :title="`全部标签页（${items.length}）`"
        >
          <span class="terminal-tab-picker-count">{{ items.length }}</span>
          <n-icon :size="13"><ChevronDownOutline /></n-icon>
        </button>
      </template>

      <div class="terminal-tab-picker-panel" @keydown.esc="pickerOpen = false">
        <div v-if="items.length >= 5" class="terminal-tab-picker-search">
          <n-icon :size="14" class="terminal-tab-picker-search-icon"><SearchOutline /></n-icon>
          <input
            ref="searchInputRef"
            v-model="keyword"
            type="text"
            class="terminal-tab-picker-input"
            placeholder="搜索已打开终端…"
            @keydown.enter.prevent="selectFirstFiltered"
          />
        </div>
        <div class="terminal-tab-picker-list">
          <button
            v-for="item in filteredItems"
            :key="item.id"
            type="button"
            class="terminal-tab-picker-item"
            :class="{ active: item.id === activeId }"
            @click="selectFromPicker(item.id)"
          >
            <span class="terminal-tab-picker-dot" :class="item.status || 'closed'" />
            <span v-if="item.pinned" class="terminal-tab-picker-pin" aria-label="已固定">●</span>
            <span class="terminal-tab-picker-text">
              <span class="terminal-tab-picker-title">{{ item.title }}</span>
              <span v-if="item.subtitle" class="terminal-tab-picker-subtitle">{{ item.subtitle }}</span>
            </span>
            <span
              class="terminal-tab-picker-close"
              role="button"
              tabindex="0"
              aria-label="关闭标签页"
              title="关闭标签页"
              @click.stop="emit('close', item.id)"
              @keydown.enter.stop.prevent="emit('close', item.id)"
              @keydown.space.stop.prevent="emit('close', item.id)"
            >
              <n-icon :size="13"><CloseOutline /></n-icon>
            </span>
          </button>
          <div v-if="!filteredItems.length" class="terminal-tab-picker-empty">没有匹配的终端标签</div>
        </div>
      </div>
    </n-popover>
  </div>
</template>

<script setup lang="ts">
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import {
  ChevronBackOutline,
  ChevronDownOutline,
  ChevronForwardOutline,
  CloseOutline,
  SearchOutline,
} from "@vicons/ionicons5";
import { NIcon, NPopover } from "naive-ui";

export interface TerminalTabPickerItem {
  id: string;
  title: string;
  subtitle?: string;
  status?: string;
  pinned?: boolean;
}

const props = withDefaults(
  defineProps<{
    items: TerminalTabPickerItem[];
    activeId: string;
    listClass?: string;
  }>(),
  {
    listClass: "",
  },
);

const emit = defineEmits<{
  select: [id: string];
  close: [id: string];
}>();

const listRef = ref<HTMLElement | null>(null);
const searchInputRef = ref<HTMLInputElement | null>(null);
const hasOverflow = ref(false);
const canScrollLeft = ref(false);
const canScrollRight = ref(false);
const pickerOpen = ref(false);
const keyword = ref("");

let resizeObserver: ResizeObserver | null = null;
let mutationObserver: MutationObserver | null = null;

const showPicker = computed(() => hasOverflow.value || props.items.length >= 2);

const filteredItems = computed(() => {
  const query = keyword.value.trim().toLowerCase();
  if (!query) return props.items;
  return props.items.filter((item) => {
    const title = item.title.toLowerCase();
    const subtitle = (item.subtitle || "").toLowerCase();
    return title.includes(query) || subtitle.includes(query);
  });
});

function updateScrollState() {
  const el = listRef.value;
  if (!el) {
    hasOverflow.value = false;
    canScrollLeft.value = false;
    canScrollRight.value = false;
    return;
  }
  const maxScroll = el.scrollWidth - el.clientWidth;
  hasOverflow.value = maxScroll > 2;
  canScrollLeft.value = el.scrollLeft > 2;
  canScrollRight.value = el.scrollLeft < maxScroll - 2;
}

function scrollByStep(direction: -1 | 1) {
  const el = listRef.value;
  if (!el) return;
  const step = Math.max(160, Math.round(el.clientWidth * 0.65));
  el.scrollBy({ left: direction * step, behavior: "smooth" });
}

function handleWheel(event: WheelEvent) {
  const el = listRef.value;
  if (!el || el.scrollWidth <= el.clientWidth) return;
  if (Math.abs(event.deltaX) >= Math.abs(event.deltaY)) return;
  event.preventDefault();
  el.scrollLeft += event.deltaY;
  updateScrollState();
}

function handleDragOver(event: DragEvent) {
  const el = listRef.value;
  if (!el || el.scrollWidth <= el.clientWidth) return;
  const bounds = el.getBoundingClientRect();
  const edgeSize = Math.min(48, bounds.width / 4);
  if (event.clientX < bounds.left + edgeSize) el.scrollLeft -= 18;
  else if (event.clientX > bounds.right - edgeSize) el.scrollLeft += 18;
}

function scrollActiveIntoView(behavior: ScrollBehavior = "smooth") {
  const el = listRef.value;
  const id = props.activeId;
  if (!el || !id) return;
  const escaped = typeof CSS !== "undefined" && typeof CSS.escape === "function" ? CSS.escape(id) : id.replace(/"/g, '\\"');
  const target = el.querySelector<HTMLElement>(`[data-tab-id="${escaped}"]`);
  if (!target) return;

  const containerRect = el.getBoundingClientRect();
  const targetRect = target.getBoundingClientRect();
  if (containerRect.width <= 0 || targetRect.width <= 0) return;

  const margin = 16;
  const leftDelta = targetRect.left - containerRect.left;
  const rightDelta = targetRect.right - containerRect.right;

  if (leftDelta < 0) {
    el.scrollTo({ left: Math.max(0, el.scrollLeft + leftDelta - margin), behavior });
  } else if (rightDelta > 0) {
    el.scrollTo({ left: el.scrollLeft + rightDelta + margin, behavior });
  }
}

function handlePickerToggle(open: boolean) {
  if (!open) {
    keyword.value = "";
    return;
  }
  void nextTick(() => {
    searchInputRef.value?.focus();
  });
}

function selectFromPicker(id: string) {
  pickerOpen.value = false;
  emit("select", id);
  void nextTick(() => {
    updateScrollState();
    scrollActiveIntoView("smooth");
  });
}

function selectFirstFiltered() {
  const first = filteredItems.value[0];
  if (first) selectFromPicker(first.id);
}

watch(
  () => props.activeId,
  () => {
    void nextTick(() => {
      updateScrollState();
      scrollActiveIntoView("smooth");
    });
  },
);

watch(
  () => props.items.map((item) => item.id).join("\0"),
  () => {
    void nextTick(() => {
      updateScrollState();
      scrollActiveIntoView("smooth");
    });
  },
);

onMounted(() => {
  const el = listRef.value;
  if (!el) return;
  updateScrollState();
  scrollActiveIntoView("auto");

  if (typeof ResizeObserver !== "undefined") {
    resizeObserver = new ResizeObserver(() => {
      updateScrollState();
    });
    resizeObserver.observe(el);
  }
  if (typeof MutationObserver !== "undefined") {
    mutationObserver = new MutationObserver(() => {
      updateScrollState();
    });
    mutationObserver.observe(el, { childList: true, subtree: false });
  }
});

onBeforeUnmount(() => {
  resizeObserver?.disconnect();
  mutationObserver?.disconnect();
});
</script>

<style scoped>
.terminal-tab-strip {
  min-width: 0;
  flex: 1 1 0;
  display: flex;
  align-items: stretch;
  overflow: hidden;
}

.terminal-tab-viewport {
  position: relative;
  min-width: 0;
  flex: 1 1 0;
  display: flex;
  align-items: stretch;
  overflow: hidden;
}

.terminal-tab-viewport::before,
.terminal-tab-viewport::after {
  content: "";
  position: absolute;
  top: 0;
  bottom: 0;
  width: 22px;
  pointer-events: none;
  opacity: 0;
  transition: opacity 0.16s ease;
  z-index: 2;
}

.terminal-tab-viewport::before {
  left: 0;
  background: linear-gradient(to right, #151a1f, rgba(21, 26, 31, 0));
}

.terminal-tab-viewport::after {
  right: 0;
  background: linear-gradient(to left, #151a1f, rgba(21, 26, 31, 0));
}

.terminal-tab-viewport.has-fade-left::before,
.terminal-tab-viewport.has-fade-right::after {
  opacity: 1;
}

.terminal-tab-scroller {
  min-width: 0;
  flex: 1 1 0;
  display: flex;
  align-items: stretch;
  overflow-x: auto;
  overscroll-behavior-x: contain;
  scrollbar-width: none;
}

.terminal-tab-scroller::-webkit-scrollbar {
  display: none;
}

.terminal-tab-nav {
  flex: 0 0 auto;
  width: 24px;
  padding: 0;
  border: 0;
  background: #151a1f;
  color: #9eacb6;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  cursor: pointer;
  transition: background-color 0.14s ease, color 0.14s ease;
}

.terminal-tab-nav--left {
  border-right: 1px solid #26313a;
}

.terminal-tab-nav--right {
  border-left: 1px solid #26313a;
}

.terminal-tab-nav:not(:disabled):hover {
  background: #232f38;
  color: #f4f9fb;
}

.terminal-tab-nav:disabled {
  color: #4c5a64;
  cursor: default;
}

.terminal-tab-picker-btn {
  flex: 0 0 auto;
  min-width: 38px;
  padding: 0 8px;
  gap: 3px;
  border: 0;
  border-left: 1px solid #26313a;
  border-right: 1px solid #26313a;
  background: #151a1f;
  color: #9eacb6;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  transition: background-color 0.14s ease, color 0.14s ease;
}

.terminal-tab-picker-btn:hover,
.terminal-tab-picker-btn.is-open {
  background: #232f38;
  color: #f4f9fb;
}

.terminal-tab-picker-count {
  font-variant-numeric: tabular-nums;
}

.terminal-tab-picker-panel {
  width: 280px;
  max-width: min(320px, calc(100vw - 24px));
  background: #182026;
  border: 1px solid #32414c;
  border-radius: 10px;
  box-shadow: 0 12px 32px rgba(0, 0, 0, 0.45);
  overflow: hidden;
  color: #e4edf2;
  color-scheme: dark;
}

.terminal-tab-picker-search {
  display: flex;
  align-items: center;
  gap: 6px;
  padding: 8px 10px;
  border-bottom: 1px solid #27333d;
  background: #141b20;
}

.terminal-tab-picker-search-icon {
  color: #7e8f9b;
  flex: 0 0 auto;
}

.terminal-tab-picker-input {
  width: 100%;
  min-width: 0;
  border: 0;
  outline: none;
  background: transparent;
  color: #e4edf2;
  font-size: 13px;
}

.terminal-tab-picker-input::placeholder {
  color: #6f808c;
}

.terminal-tab-picker-list {
  max-height: 340px;
  overflow-y: auto;
  padding: 4px;
  scrollbar-width: thin;
  scrollbar-color: #3a4b57 transparent;
}

.terminal-tab-picker-list::-webkit-scrollbar {
  width: 6px;
}

.terminal-tab-picker-list::-webkit-scrollbar-track {
  background: transparent;
}

.terminal-tab-picker-list::-webkit-scrollbar-thumb {
  background: #3a4b57;
  border-radius: 999px;
}

.terminal-tab-picker-list::-webkit-scrollbar-thumb:hover {
  background: #526877;
}

.terminal-tab-picker-item {
  width: 100%;
  padding: 7px 8px;
  border: 0;
  border-radius: 6px;
  background: transparent;
  color: #c8d4dc;
  display: flex;
  align-items: center;
  gap: 8px;
  text-align: left;
  cursor: pointer;
}

.terminal-tab-picker-item:hover {
  background: #23303a;
  color: #ffffff;
}

.terminal-tab-picker-item.active {
  background: #2a3a44;
  color: #f4f9fb;
}

.terminal-tab-picker-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  flex: 0 0 auto;
  background: #6c7a86;
}

.terminal-tab-picker-dot.connected,
.terminal-tab-picker-dot.open {
  background: #52c48c;
}

.terminal-tab-picker-dot.connecting,
.terminal-tab-picker-dot.reconnecting {
  background: #e5b567;
}

.terminal-tab-picker-dot.error {
  background: #e06c75;
}

.terminal-tab-picker-pin {
  font-size: 9px;
  color: #9bc7c4;
  flex: 0 0 auto;
}

.terminal-tab-picker-text {
  min-width: 0;
  flex: 1 1 0;
  display: flex;
  flex-direction: column;
  gap: 1px;
}

.terminal-tab-picker-title {
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  font-size: 13px;
  line-height: 1.3;
}

.terminal-tab-picker-subtitle {
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  font-size: 11px;
  color: #8495a2;
}

.terminal-tab-picker-close {
  width: 22px;
  height: 22px;
  border-radius: 5px;
  flex: 0 0 auto;
  display: inline-grid;
  place-items: center;
  color: #7e8f9b;
}

.terminal-tab-picker-close:hover {
  background: rgba(255, 255, 255, 0.14);
  color: #ffffff;
}

.terminal-tab-picker-empty {
  padding: 16px 8px;
  text-align: center;
  font-size: 12px;
  color: #7e8f9b;
}

@media (max-width: 900px) {
  .terminal-tab-nav,
  .terminal-tab-picker-btn {
    display: none;
  }

  .terminal-tab-viewport::before,
  .terminal-tab-viewport::after {
    display: none;
  }
}
</style>
