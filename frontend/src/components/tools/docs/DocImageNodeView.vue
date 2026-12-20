<template>
  <node-view-wrapper
    ref="wrapperRef"
    class="doc-image-node"
    :class="[
      `is-align-${alignMode}`,
      { 'is-selected': selected, 'is-revealed': touchRevealed, 'is-drawio': isDrawio, 'is-resizing': resizing },
    ]"
    contenteditable="false"
  >
    <div ref="frameRef" class="doc-image-frame" :style="frameStyle" @click="handleFrameClick" @dblclick.prevent="handleEdit">
      <img
        :src="node.attrs.src"
        :alt="node.attrs.alt || ''"
        :title="isDrawio ? '双击使用 Draw.io 编辑图表' : '双击进入全屏标注编辑'"
        draggable="false"
      />
      <div class="doc-image-toolbar">
        <button type="button" class="primary" @click.stop="handleEdit">
          {{ isDrawio ? "Draw.io 编辑" : "标注编辑" }}
        </button>
        <span class="doc-image-sep" />
        <button type="button" :class="{ active: alignMode === 'left' }" title="左对齐" @click.stop="setAlign('left')">左</button>
        <button type="button" :class="{ active: alignMode === 'center' }" title="居中" @click.stop="setAlign('center')">中</button>
        <button type="button" :class="{ active: alignMode === 'right' }" title="右对齐" @click.stop="setAlign('right')">右</button>
        <span class="doc-image-sep" />
        <button type="button" :class="{ active: widthPreset === '50%' }" @click.stop="setWidth('50%')">50%</button>
        <button type="button" :class="{ active: widthPreset === '75%' }" @click.stop="setWidth('75%')">75%</button>
        <button type="button" :class="{ active: !widthPreset || widthPreset === '100%' }" @click.stop="setWidth('')">原宽</button>
        <button type="button" class="danger" @click.stop="deleteNode()">删除</button>
      </div>

      <button
        type="button"
        class="doc-image-resize-bar doc-image-resize-bar--left"
        title="拖拽调整图片宽度"
        aria-label="拖拽左侧调整图片宽度"
        @pointerdown.stop.prevent="startResize($event, 'left')"
      />
      <button
        type="button"
        class="doc-image-resize-bar doc-image-resize-bar--right"
        title="拖拽调整图片宽度"
        aria-label="拖拽右侧调整图片宽度"
        @pointerdown.stop.prevent="startResize($event, 'right')"
      />
      <button
        type="button"
        class="doc-image-resize-corner"
        title="拖拽角标自由缩放宽度"
        aria-label="拖拽角标自由缩放宽度"
        @pointerdown.stop.prevent="startResize($event, alignMode === 'right' ? 'left' : 'right')"
      />

      <div v-if="resizing && resizeBadgeText" class="doc-image-resize-badge">
        {{ resizeBadgeText }}
      </div>
    </div>
  </node-view-wrapper>
</template>

<script setup lang="ts">
import { NodeViewWrapper, nodeViewProps } from "@tiptap/vue-3";
import { computed, inject, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { docImageActionsKey, isDrawioUrl } from "./docEditorTypes";

type ImageAlign = "left" | "center" | "right";
type ResizeEdge = "left" | "right";

const props = defineProps(nodeViewProps);
const actions = inject(docImageActionsKey, null);

const wrapperRef = ref<InstanceType<typeof NodeViewWrapper> | null>(null);
const frameRef = ref<HTMLElement | null>(null);
const resizing = ref(false);
const touchRevealed = ref(false);
const dragWidthPx = ref<number | null>(null);
const dragPercent = ref<number | null>(null);

let activeEdge: ResizeEdge = "right";
let startClientX = 0;
let startWidthPx = 0;
let maxWidthPx = 780;

const isDrawio = computed(() => isDrawioUrl(String(props.node.attrs.src || "")));
const widthPreset = computed(() => {
  const raw = String(props.node.attrs.width || "").trim();
  if (/^\d+(\.\d+)?$/.test(raw)) return `${raw}px`;
  return raw;
});
const alignMode = computed<ImageAlign>(() => {
  const raw = String(props.node.attrs.align || "left");
  if (raw === "center" || raw === "right") return raw;
  return "left";
});
const frameStyle = computed(() => {
  if (resizing.value && dragWidthPx.value !== null) {
    return { width: `${Math.round(dragWidthPx.value)}px` };
  }
  return widthPreset.value ? { width: widthPreset.value } : undefined;
});
const resizeBadgeText = computed(() => {
  if (dragWidthPx.value === null) return "";
  const px = Math.round(dragWidthPx.value);
  return dragPercent.value !== null ? `${px}px · ${dragPercent.value}%` : `${px}px`;
});

function setWidth(width: string) {
  props.updateAttributes({ width: width || null });
}

function setAlign(align: ImageAlign) {
  props.updateAttributes({ align });
}

function handleEdit() {
  const src = String(props.node.attrs.src || "");
  if (!src || !actions) return;
  actions.openEdit({
    src,
    alt: String(props.node.attrs.alt || ""),
    isDrawio: isDrawio.value,
    updateSrc: (nextUrl: string) => {
      props.updateAttributes({ src: nextUrl });
    },
  });
}

function startResize(event: PointerEvent, edge: ResizeEdge) {
  const frame = frameRef.value;
  if (!frame) return;
  const wrapperEl = (wrapperRef.value?.$el as HTMLElement | undefined) ?? frame.parentElement;
  const containerWidth = wrapperEl?.getBoundingClientRect().width || frame.getBoundingClientRect().width || 780;
  activeEdge = edge;
  startClientX = event.clientX;
  startWidthPx = frame.getBoundingClientRect().width;
  maxWidthPx = Math.max(120, containerWidth);
  dragWidthPx.value = startWidthPx;
  dragPercent.value = Math.min(100, Math.max(1, Math.round((startWidthPx / maxWidthPx) * 100)));
  resizing.value = true;
  window.addEventListener("pointermove", handleResizeMove);
  window.addEventListener("pointerup", finishResize);
  window.addEventListener("pointercancel", finishResize);
}

function handleResizeMove(event: PointerEvent) {
  if (!resizing.value) return;
  const rawDelta = event.clientX - startClientX;
  const signedDelta = activeEdge === "right" ? rawDelta : -rawDelta;
  const multiplier = alignMode.value === "center" ? 2 : 1;
  const nextPx = Math.min(maxWidthPx, Math.max(80, startWidthPx + signedDelta * multiplier));
  dragWidthPx.value = nextPx;
  dragPercent.value = Math.min(100, Math.max(1, Math.round((nextPx / maxWidthPx) * 100)));
}

function finishResize() {
  if (!resizing.value) return;
  cleanupResizeListeners();
  const finalPx = dragWidthPx.value;
  resizing.value = false;
  dragWidthPx.value = null;
  dragPercent.value = null;
  if (finalPx === null) return;
  const roundedPx = Math.round(finalPx);
  if (Math.abs(roundedPx - Math.round(startWidthPx)) < 2) return;
  props.updateAttributes({ width: `${roundedPx}px` });
}

function cleanupResizeListeners() {
  window.removeEventListener("pointermove", handleResizeMove);
  window.removeEventListener("pointerup", finishResize);
  window.removeEventListener("pointercancel", finishResize);
}

function handleFrameClick() {
  if (typeof props.getPos === "function") {
    const pos = props.getPos();
    if (typeof pos === "number") {
      props.editor?.commands.setNodeSelection(pos);
    }
  }
  touchRevealed.value = true;
}

function handleDocumentPointerDown(event: PointerEvent) {
  if (!touchRevealed.value) return;
  const target = event.target as Node | null;
  if (target && frameRef.value?.contains(target)) return;
  touchRevealed.value = false;
}

watch(
  () => props.selected,
  (sel) => {
    if (!sel) touchRevealed.value = false;
  },
);

onMounted(() => {
  document.addEventListener("pointerdown", handleDocumentPointerDown, true);
});

onBeforeUnmount(() => {
  document.removeEventListener("pointerdown", handleDocumentPointerDown, true);
  cleanupResizeListeners();
});
</script>

<style scoped>
.doc-image-node {
  margin: 14px 0;
  display: flex;
  justify-content: flex-start;
  user-select: none;
}

.doc-image-node.is-align-center {
  justify-content: center;
}

.doc-image-node.is-align-right {
  justify-content: flex-end;
}

.doc-image-frame {
  position: relative;
  display: inline-block;
  max-width: 100%;
  border-radius: 8px;
  border: 1px solid transparent;
  background: #ffffff;
  transition: border-color 0.15s ease, box-shadow 0.15s ease;
  cursor: pointer;
}

.doc-image-node.is-drawio .doc-image-frame {
  padding: 10px;
  border-color: #e6edf2;
  background: #ffffff;
}

.doc-image-frame:hover,
.doc-image-node.is-selected .doc-image-frame,
.doc-image-node.is-revealed .doc-image-frame,
.doc-image-node.is-resizing .doc-image-frame {
  border-color: var(--ss-primary, #2563eb);
  box-shadow: 0 0 0 3px rgba(37, 99, 235, 0.14);
}

.doc-image-frame img {
  display: block;
  width: 100%;
  max-width: 100%;
  height: auto;
  border-radius: 6px;
}

.doc-image-toolbar {
  position: absolute;
  right: 8px;
  top: 8px;
  z-index: 4;
  padding: 3px;
  display: flex;
  align-items: center;
  gap: 2px;
  border-radius: 7px;
  background: rgba(20, 29, 36, 0.92);
  box-shadow: 0 4px 14px rgba(0, 0, 0, 0.24);
  opacity: 0;
  transform: translateY(-2px);
  pointer-events: none;
  transition: opacity 0.15s ease, transform 0.15s ease;
}

.doc-image-frame:hover .doc-image-toolbar,
.doc-image-node.is-selected .doc-image-toolbar,
.doc-image-node.is-revealed .doc-image-toolbar {
  opacity: 1;
  transform: translateY(0);
  pointer-events: auto;
}

.doc-image-node.is-resizing .doc-image-toolbar {
  opacity: 0;
  pointer-events: none;
}

.doc-image-sep {
  width: 1px;
  height: 14px;
  margin: 0 2px;
  background: rgba(255, 255, 255, 0.2);
}

.doc-image-toolbar button {
  height: 24px;
  padding: 0 7px;
  border: 0;
  border-radius: 5px;
  background: transparent;
  color: #dce7ec;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  white-space: nowrap;
}

.doc-image-toolbar button:hover {
  background: rgba(255, 255, 255, 0.14);
  color: #ffffff;
}

.doc-image-toolbar button.active {
  background: rgba(59, 130, 246, 0.28);
  color: #bfdbfe;
}

.doc-image-toolbar button.primary {
  background: var(--ss-primary, #2563eb);
  color: #ffffff;
}

.doc-image-toolbar button.primary:hover {
  background: #1d4ed8;
}

.doc-image-toolbar button.danger {
  color: #f3a1a7;
}

.doc-image-toolbar button.danger:hover {
  background: rgba(224, 108, 117, 0.25);
  color: #ffd4d8;
}

.doc-image-resize-bar {
  position: absolute;
  top: 50%;
  z-index: 3;
  width: 6px;
  height: clamp(28px, 34%, 64px);
  padding: 0;
  border: 1.5px solid #ffffff;
  border-radius: 999px;
  background: var(--ss-primary, #2563eb);
  box-shadow: 0 2px 8px rgba(15, 23, 42, 0.28);
  transform: translateY(-50%);
  cursor: ew-resize;
  opacity: 0;
  transition: opacity 0.15s ease, transform 0.15s ease;
  touch-action: none;
}

.doc-image-resize-bar--left {
  left: -4px;
}

.doc-image-resize-bar--right {
  right: -4px;
}

.doc-image-resize-corner {
  position: absolute;
  right: -6px;
  bottom: -6px;
  z-index: 3;
  width: 13px;
  height: 13px;
  padding: 0;
  border: 2px solid #ffffff;
  border-radius: 4px;
  background: var(--ss-primary, #2563eb);
  box-shadow: 0 2px 8px rgba(15, 23, 42, 0.28);
  cursor: nwse-resize;
  opacity: 0;
  transition: opacity 0.15s ease, transform 0.15s ease;
  touch-action: none;
}

.doc-image-node.is-align-right .doc-image-resize-corner {
  right: auto;
  left: -6px;
  cursor: nesw-resize;
}

.doc-image-frame:hover .doc-image-resize-bar,
.doc-image-frame:hover .doc-image-resize-corner,
.doc-image-node.is-selected .doc-image-resize-bar,
.doc-image-node.is-selected .doc-image-resize-corner,
.doc-image-node.is-revealed .doc-image-resize-bar,
.doc-image-node.is-revealed .doc-image-resize-corner,
.doc-image-node.is-resizing .doc-image-resize-bar,
.doc-image-node.is-resizing .doc-image-resize-corner {
  opacity: 1;
}

.doc-image-resize-bar:hover,
.doc-image-resize-corner:hover {
  background: #1d4ed8;
}

.doc-image-resize-badge {
  position: absolute;
  right: 10px;
  bottom: 10px;
  z-index: 5;
  padding: 3px 8px;
  border-radius: 6px;
  background: rgba(15, 23, 42, 0.86);
  color: #ffffff;
  font: 600 11px/1.4 "SFMono-Regular", Consolas, monospace;
  font-variant-numeric: tabular-nums;
  pointer-events: none;
  box-shadow: 0 4px 12px rgba(0, 0, 0, 0.25);
}

@media (max-width: 760px), (hover: none) {
  .doc-image-toolbar {
    left: 6px;
    right: 6px;
    top: 6px;
    max-width: calc(100vw - 44px);
    padding: 4px;
    gap: 4px;
    overflow-x: auto;
    scrollbar-width: none;
  }

  .doc-image-toolbar::-webkit-scrollbar {
    display: none;
  }

  .doc-image-toolbar button {
    height: 34px;
    padding: 0 10px;
    font-size: 12.5px;
    flex: 0 0 auto;
  }

  .doc-image-resize-bar {
    width: 10px;
  }

  .doc-image-resize-corner {
    width: 24px;
    height: 24px;
    right: -10px;
    bottom: -10px;
  }

  .doc-image-node.is-align-right .doc-image-resize-corner {
    left: -10px;
  }
}
</style>
