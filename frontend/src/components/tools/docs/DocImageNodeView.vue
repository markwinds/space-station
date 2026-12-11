<template>
  <node-view-wrapper
    class="doc-image-node"
    :class="[
      `is-align-${alignMode}`,
      { 'is-selected': selected, 'is-drawio': isDrawio },
    ]"
    contenteditable="false"
  >
    <div class="doc-image-frame" :style="frameStyle" @dblclick.prevent="handleEdit">
      <img
        :src="node.attrs.src"
        :alt="node.attrs.alt || ''"
        :title="isDrawio ? '双击使用 Draw.io 编辑图表' : '双击编辑图片标注'"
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
    </div>
  </node-view-wrapper>
</template>

<script setup lang="ts">
import { NodeViewWrapper, nodeViewProps } from "@tiptap/vue-3";
import { computed, inject } from "vue";
import { docImageActionsKey, isDrawioUrl } from "./docEditorTypes";

type ImageAlign = "left" | "center" | "right";

const props = defineProps(nodeViewProps);
const actions = inject(docImageActionsKey, null);

const isDrawio = computed(() => isDrawioUrl(String(props.node.attrs.src || "")));
const widthPreset = computed(() => String(props.node.attrs.width || ""));
const alignMode = computed<ImageAlign>(() => {
  const raw = String(props.node.attrs.align || "left");
  if (raw === "center" || raw === "right") return raw;
  return "left";
});
const frameStyle = computed(() => (widthPreset.value ? { width: widthPreset.value } : undefined));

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
.doc-image-node.is-selected .doc-image-frame {
  border-color: #2c7a7b;
  box-shadow: 0 0 0 3px rgba(44, 122, 123, 0.14);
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
.doc-image-node.is-selected .doc-image-toolbar {
  opacity: 1;
  transform: translateY(0);
  pointer-events: auto;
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
  background: rgba(121, 168, 165, 0.3);
  color: #b7eae7;
}

.doc-image-toolbar button.primary {
  background: #2c7a7b;
  color: #ffffff;
}

.doc-image-toolbar button.primary:hover {
  background: #246768;
}

.doc-image-toolbar button.danger {
  color: #f3a1a7;
}

.doc-image-toolbar button.danger:hover {
  background: rgba(224, 108, 117, 0.25);
  color: #ffd4d8;
}
</style>
