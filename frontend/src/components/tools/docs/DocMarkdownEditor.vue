<template>
  <div class="doc-editor-shell">
    <div class="doc-toolbar">
      <div class="doc-toolbar-group">
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('heading', { level: 1 }) }"
          :disabled="sourceMode"
          title="一级标题 (# )"
          @click="editor?.chain().focus().toggleHeading({ level: 1 }).run()"
        >H1</button>
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('heading', { level: 2 }) }"
          :disabled="sourceMode"
          title="二级标题 (## )"
          @click="editor?.chain().focus().toggleHeading({ level: 2 }).run()"
        >H2</button>
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('heading', { level: 3 }) }"
          :disabled="sourceMode"
          title="三级标题 (### )"
          @click="editor?.chain().focus().toggleHeading({ level: 3 }).run()"
        >H3</button>
      </div>

      <span class="doc-tb-sep" />

      <div class="doc-toolbar-group">
        <button
          type="button"
          class="doc-tb-btn doc-tb-bold"
          :class="{ active: !sourceMode && editor?.isActive('bold') }"
          :disabled="sourceMode"
          title="加粗 (⌘B)"
          @click="editor?.chain().focus().toggleBold().run()"
        >B</button>
        <button
          type="button"
          class="doc-tb-btn doc-tb-italic"
          :class="{ active: !sourceMode && editor?.isActive('italic') }"
          :disabled="sourceMode"
          title="斜体 (⌘I)"
          @click="editor?.chain().focus().toggleItalic().run()"
        >I</button>
        <button
          type="button"
          class="doc-tb-btn doc-tb-underline"
          :class="{ active: !sourceMode && editor?.isActive('underline') }"
          :disabled="sourceMode"
          title="下划线 (⌘U)"
          @click="editor?.chain().focus().toggleUnderline().run()"
        >U</button>
        <button
          type="button"
          class="doc-tb-btn doc-tb-strike"
          :class="{ active: !sourceMode && editor?.isActive('strike') }"
          :disabled="sourceMode"
          title="删除线"
          @click="editor?.chain().focus().toggleStrike().run()"
        >S</button>
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('code') }"
          :disabled="sourceMode"
          title="行内代码"
          @click="editor?.chain().focus().toggleCode().run()"
        >&lt;/&gt;</button>

        <!-- Text Color Picker -->
        <n-popover trigger="click" placement="bottom-start" :disabled="sourceMode" :show-arrow="false">
          <template #trigger>
            <button
              type="button"
              class="doc-tb-btn doc-tb-color"
              :class="{ active: !sourceMode && Boolean(activeTextColor) }"
              :disabled="sourceMode"
              title="字体颜色"
            >
              <span>A</span>
              <span class="doc-color-bar" :style="{ background: activeTextColor || '#23313d' }" />
            </button>
          </template>
          <div class="doc-palette-panel">
            <div class="doc-palette-head">
              <span>字体颜色</span>
              <button type="button" class="doc-palette-reset" @click="clearTextColor">默认</button>
            </div>
            <div class="doc-palette-grid">
              <button
                v-for="color in textColorPresets"
                :key="color"
                type="button"
                class="doc-palette-swatch"
                :class="{ active: activeTextColor === color }"
                :style="{ background: color }"
                :title="color"
                @click="applyTextColor(color)"
              />
            </div>
            <label class="doc-palette-custom">
              <span>自定义</span>
              <input type="color" :value="activeTextColor || '#23313d'" @input="handleCustomTextColor" />
            </label>
          </div>
        </n-popover>

        <!-- Background Color Picker -->
        <n-popover trigger="click" placement="bottom-start" :disabled="sourceMode" :show-arrow="false">
          <template #trigger>
            <button
              type="button"
              class="doc-tb-btn doc-tb-color"
              :class="{ active: !sourceMode && Boolean(activeBgColor) }"
              :disabled="sourceMode"
              title="背景色 / 高亮"
            >
              <span>背</span>
              <span class="doc-color-bar" :style="{ background: activeBgColor || '#fef08a' }" />
            </button>
          </template>
          <div class="doc-palette-panel">
            <div class="doc-palette-head">
              <span>文字背景色</span>
              <button type="button" class="doc-palette-reset" @click="clearBgColor">无背景</button>
            </div>
            <div class="doc-palette-grid">
              <button
                v-for="color in bgColorPresets"
                :key="color"
                type="button"
                class="doc-palette-swatch"
                :class="{ active: activeBgColor === color }"
                :style="{ background: color }"
                :title="color"
                @click="applyBgColor(color)"
              />
            </div>
            <label class="doc-palette-custom">
              <span>自定义</span>
              <input type="color" :value="activeBgColor || '#fef08a'" @input="handleCustomBgColor" />
            </label>
          </div>
        </n-popover>

        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('link') }"
          :disabled="sourceMode"
          title="插入或编辑链接"
          @click="toggleLink"
        >链接</button>
      </div>

      <span class="doc-tb-sep" />

      <div class="doc-toolbar-group">
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('bulletList') }"
          :disabled="sourceMode"
          title="无序列表 (- )"
          @click="editor?.chain().focus().toggleBulletList().run()"
        >列表</button>
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('orderedList') }"
          :disabled="sourceMode"
          title="有序列表 (1. )"
          @click="editor?.chain().focus().toggleOrderedList().run()"
        >编号</button>
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('taskList') }"
          :disabled="sourceMode"
          title="待办清单 (- [ ] )"
          @click="editor?.chain().focus().toggleTaskList().run()"
        >任务</button>
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('blockquote') }"
          :disabled="sourceMode"
          title="引用 (> )"
          @click="editor?.chain().focus().toggleBlockquote().run()"
        >引用</button>
        <button
          type="button"
          class="doc-tb-btn"
          :class="{ active: !sourceMode && editor?.isActive('codeBlock') }"
          :disabled="sourceMode"
          title="插入代码块 (```)"
          @click="editor?.chain().focus().toggleCodeBlock().run()"
        >代码块</button>
        <button
          type="button"
          class="doc-tb-btn"
          :disabled="sourceMode"
          title="插入 3×3 表格"
          @click="editor?.chain().focus().insertTable({ rows: 3, cols: 3, withHeaderRow: true }).run()"
        >表格</button>
        <button
          type="button"
          class="doc-tb-btn"
          :disabled="sourceMode"
          title="分割线 (---)"
          @click="editor?.chain().focus().setHorizontalRule().run()"
        >分割线</button>
      </div>

      <template v-if="!sourceMode && editor?.isActive('table')">
        <span class="doc-tb-sep" />
        <div class="doc-toolbar-group doc-toolbar-table">
          <button type="button" class="doc-tb-btn" title="下方加一行" @click="editor?.chain().focus().addRowAfter().run()">+行</button>
          <button type="button" class="doc-tb-btn" title="右侧加一列" @click="editor?.chain().focus().addColumnAfter().run()">+列</button>
          <button type="button" class="doc-tb-btn" title="删除当前行" @click="editor?.chain().focus().deleteRow().run()">删行</button>
          <button type="button" class="doc-tb-btn" title="删除当前列" @click="editor?.chain().focus().deleteColumn().run()">删列</button>
          <button type="button" class="doc-tb-btn doc-tb-danger" title="删除表格" @click="editor?.chain().focus().deleteTable().run()">删表</button>
        </div>
      </template>

      <span class="doc-tb-sep" />

      <div class="doc-toolbar-group">
        <button
          type="button"
          class="doc-tb-btn"
          :disabled="uploadingImage"
          title="插入本地图片（也支持直接粘贴/拖拽）"
          @click="triggerImagePicker"
        >{{ uploadingImage ? "上传中…" : "插图" }}</button>
        <button
          type="button"
          class="doc-tb-btn doc-tb-accent"
          title="使用离线 Draw.io 绘制架构图/流程图"
          @click="emit('open-drawio')"
        >Draw.io 图表</button>
      </div>

      <span class="doc-tb-sep" />

      <div class="doc-toolbar-group">
        <button
          type="button"
          class="doc-tb-btn"
          :disabled="sourceMode || !editor?.can().undo()"
          title="撤销 (⌘Z)"
          @click="editor?.chain().focus().undo().run()"
        >撤销</button>
        <button
          type="button"
          class="doc-tb-btn"
          :disabled="sourceMode || !editor?.can().redo()"
          title="重做 (⇧⌘Z)"
          @click="editor?.chain().focus().redo().run()"
        >重做</button>
      </div>

      <div class="doc-toolbar-right">
        <div class="doc-mode-switch">
          <button type="button" :class="{ active: !sourceMode }" @click="setSourceMode(false)">实时编辑</button>
          <button type="button" :class="{ active: sourceMode }" @click="setSourceMode(true)">源码</button>
        </div>
      </div>

      <input
        ref="fileInputRef"
        type="file"
        accept="image/*"
        multiple
        style="display: none"
        @change="handleFileInputChange"
      />
    </div>

    <div
      ref="scrollContainerRef"
      class="doc-editor-scroll"
      :class="{ 'is-dragging': draggingImage }"
      @dragenter.prevent="handleDragEnter"
      @dragover.prevent="handleDragOver"
      @dragleave="handleDragLeave"
      @drop.prevent="handleContainerDrop"
    >
      <div v-if="sourceMode" class="doc-source-wrap">
        <textarea
          ref="sourceTextareaRef"
          v-model="sourceText"
          class="doc-source-textarea"
          spellcheck="false"
          placeholder="直接编写 Markdown 源码…"
          @input="handleSourceInput"
        />
      </div>
      <div v-else class="doc-canvas-paper">
        <editor-content v-if="editor" :editor="editor" class="doc-prosemirror-host" />
      </div>
    </div>

    <n-modal
      v-model:show="linkDialog.show"
      preset="card"
      title="编辑链接"
      style="width: min(420px, 92vw)"
    >
      <n-input
        v-model:value="linkDialog.url"
        placeholder="https://example.com"
        autofocus
        clearable
        @keydown.enter.prevent="confirmLinkDialog"
      />
      <template #footer>
        <div class="doc-link-dialog-footer">
          <n-button v-if="linkDialog.hasExisting" size="small" type="error" secondary @click="removeLinkFromDialog">
            取消链接
          </n-button>
          <div class="doc-link-dialog-right">
            <n-button size="small" @click="linkDialog.show = false">取消</n-button>
            <n-button size="small" type="primary" @click="confirmLinkDialog">确定</n-button>
          </div>
        </div>
      </template>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import CodeBlockLowlight from "@tiptap/extension-code-block-lowlight";
import Highlight from "@tiptap/extension-highlight";
import Image from "@tiptap/extension-image";
import Placeholder from "@tiptap/extension-placeholder";
import { Table, TableCell, TableHeader, TableRow } from "@tiptap/extension-table";
import TaskItem from "@tiptap/extension-task-item";
import TaskList from "@tiptap/extension-task-list";
import { BackgroundColor, Color, TextStyle } from "@tiptap/extension-text-style";
import { Markdown } from "@tiptap/markdown";
import StarterKit from "@tiptap/starter-kit";
import { EditorContent, VueNodeViewRenderer, useEditor } from "@tiptap/vue-3";
import { common, createLowlight } from "lowlight";
import { NButton, NInput, NModal, NPopover, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, provide, reactive, ref, watch } from "vue";
import { uploadDocAsset } from "@/api";
import DocCodeBlockNodeView from "./DocCodeBlockNodeView.vue";
import DocImageNodeView from "./DocImageNodeView.vue";
import {
  docImageActionsKey,
  extensionFromImageFile,
  stripQueryAndHash,
  type DocImageEditRequest,
  type DocOutlineItem,
} from "./docEditorTypes";

const props = withDefaults(
  defineProps<{
    modelValue: string;
    docId: string;
    editable?: boolean;
  }>(),
  {
    editable: true,
  },
);

const emit = defineEmits<{
  "update:modelValue": [value: string];
  "outline-change": [items: DocOutlineItem[]];
  "open-drawio": [];
  "edit-image": [request: DocImageEditRequest];
}>();

const message = useMessage();
const lowlight = createLowlight(common);

const textColorPresets = [
  "#1f2937",
  "#64748b",
  "#dc2626",
  "#ea580c",
  "#d97706",
  "#16a34a",
  "#0d9488",
  "#2563eb",
  "#7c3aed",
  "#db2777",
];

const bgColorPresets = [
  "#fef08a",
  "#fed7aa",
  "#fecaca",
  "#fbcfe8",
  "#e9d5ff",
  "#bfdbfe",
  "#bae6fd",
  "#bbf7d0",
  "#99f6e4",
  "#e2e8f0",
];

function escapeAttr(value: string): string {
  return value.replace(/&/g, "&amp;").replace(/"/g, "&quot;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

const MarkdownTextStyle = TextStyle.extend({
  renderMarkdown(node, h) {
    const styles: string[] = [];
    const color = node.attrs?.color;
    const backgroundColor = node.attrs?.backgroundColor;
    if (typeof color === "string" && color.trim()) styles.push(`color: ${color.trim()}`);
    if (typeof backgroundColor === "string" && backgroundColor.trim()) {
      styles.push(`background-color: ${backgroundColor.trim()}`);
    }
    const inner = h.renderChildren(node);
    return styles.length > 0 ? `<span style="${escapeAttr(styles.join("; "))}">${inner}</span>` : inner;
  },
});

const MarkdownHighlight = Highlight.extend({
  renderMarkdown(node, h) {
    const inner = h.renderChildren(node);
    const color = node.attrs?.color;
    if (typeof color === "string" && color.trim()) {
      const safe = escapeAttr(color.trim());
      return `<mark data-color="${safe}" style="background-color: ${safe}">${inner}</mark>`;
    }
    return `==${inner}==`;
  },
});

const EnhancedCodeBlock = CodeBlockLowlight.extend({
  addNodeView() {
    return VueNodeViewRenderer(DocCodeBlockNodeView);
  },
});

const EditableImage = Image.extend({
  addAttributes() {
    return {
      ...this.parent?.(),
      width: {
        default: null,
        parseHTML: (element) =>
          element.getAttribute("data-width") || element.getAttribute("width") || element.style?.width || null,
        renderHTML: (attributes) =>
          attributes.width ? { "data-width": String(attributes.width), width: String(attributes.width) } : {},
      },
      align: {
        default: "left",
        parseHTML: (element) => {
          const direct = element.getAttribute("data-align") || element.parentElement?.getAttribute("align");
          if (direct === "center" || direct === "right") return direct;
          return "left";
        },
        renderHTML: (attributes) => {
          const align = String(attributes.align || "left");
          return align !== "left" ? { "data-align": align } : {};
        },
      },
    };
  },
  addNodeView() {
    return VueNodeViewRenderer(DocImageNodeView);
  },
  renderMarkdown(node) {
    const rawSrc = String(node.attrs?.src ?? "");
    const cleanSrc = rawSrc.startsWith("/api/tools/docs/assets/") ? stripQueryAndHash(rawSrc) : rawSrc;
    const alt = String(node.attrs?.alt ?? "");
    const title = String(node.attrs?.title ?? "");
    const width = node.attrs?.width ? String(node.attrs.width) : "";
    const align = String(node.attrs?.align || "left");

    if (align === "left" && !width) {
      return title ? `![${alt}](${cleanSrc} "${title}")` : `![${alt}](${cleanSrc})`;
    }

    const attrs = [`src="${escapeAttr(cleanSrc)}"`, `alt="${escapeAttr(alt)}"`];
    if (title) attrs.push(`title="${escapeAttr(title)}"`);
    if (width) {
      attrs.push(`width="${escapeAttr(width)}"`);
      attrs.push(`data-width="${escapeAttr(width)}"`);
    }
    if (align !== "left") {
      attrs.push(`data-align="${escapeAttr(align)}"`);
    }
    const imgTag = `<img ${attrs.join(" ")} />`;
    return align !== "left" ? `<div align="${escapeAttr(align)}">${imgTag}</div>` : imgTag;
  },
});

provide(docImageActionsKey, {
  openEdit: (request: DocImageEditRequest) => {
    emit("edit-image", request);
  },
});

const fileInputRef = ref<HTMLInputElement | null>(null);
const scrollContainerRef = ref<HTMLElement | null>(null);
const sourceTextareaRef = ref<HTMLTextAreaElement | null>(null);
const sourceMode = ref(false);
const sourceText = ref(props.modelValue);
const uploadingImage = ref(false);
const draggingImage = ref(false);
let dragDepth = 0;

let lastEmittedMarkdown = props.modelValue;
let suppressUpdate = false;

function extractOutlineFromMarkdown(md: string): DocOutlineItem[] {
  const items: DocOutlineItem[] = [];
  const lines = md.split(/\r?\n/);
  let inFence = false;
  let index = 0;
  for (let i = 0; i < lines.length; i += 1) {
    const line = lines[i];
    if (/^\s*```/.test(line)) {
      inFence = !inFence;
      continue;
    }
    if (inFence) continue;
    const match = line.match(/^(#{1,4})\s+(.+?)\s*#*$/);
    if (match) {
      index += 1;
      items.push({
        id: `src-h-${index}`,
        level: match[1].length,
        text: match[2].trim(),
        pos: i,
      });
    }
  }
  return items;
}

function extractOutlineFromEditor(): DocOutlineItem[] {
  const instance = editor.value;
  if (!instance) return [];
  const items: DocOutlineItem[] = [];
  let index = 0;
  instance.state.doc.descendants((node, pos) => {
    if (node.type.name === "heading") {
      const level = Number(node.attrs.level || 1);
      const text = node.textContent.trim();
      if (text && level <= 4) {
        index += 1;
        items.push({ id: `h-${index}-${pos}`, level, text, pos });
      }
    }
  });
  return items;
}

async function uploadAndInsertFiles(files: File[]) {
  const imageFiles = files.filter((f) => f.type.startsWith("image/") || /\.(png|jpe?g|webp|gif|svg)$/i.test(f.name));
  if (imageFiles.length === 0) return;
  uploadingImage.value = true;
  try {
    for (const file of imageFiles) {
      const ext = extensionFromImageFile(file);
      const uploaded = await uploadDocAsset(ext, file);
      const alt = file.name.replace(/\.[^.]+$/, "") || "图片";
      insertImage(uploaded.url, alt);
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "图片上传失败");
  } finally {
    uploadingImage.value = false;
  }
}

const editor = useEditor({
  content: props.modelValue,
  contentType: "markdown",
  editable: props.editable,
  extensions: [
    StarterKit.configure({
      codeBlock: false,
      link: {
        openOnClick: false,
        autolink: true,
        HTMLAttributes: {
          rel: "noopener noreferrer",
          target: "_blank",
        },
      },
    }),
    MarkdownTextStyle,
    Color,
    BackgroundColor,
    EnhancedCodeBlock.configure({
      lowlight,
      defaultLanguage: "plaintext",
    }),
    TaskList,
    TaskItem.configure({
      nested: true,
    }),
    Table.configure({
      resizable: true,
    }),
    TableRow,
    TableHeader,
    TableCell,
    MarkdownHighlight.configure({
      multicolor: true,
    }),
    Placeholder.configure({
      placeholder: "开始写作… 支持 Markdown 快捷键（# 标题、- 列表、``` 代码块），可直接粘贴或拖拽图片，点击上方「Draw.io 图表」插入可编辑流程图",
    }),
    EditableImage.configure({
      inline: false,
      allowBase64: false,
    }),
    Markdown.configure({
      markedOptions: {
        gfm: true,
        breaks: true,
      },
    }),
  ],
  editorProps: {
    attributes: {
      class: "doc-tiptap-content",
      spellcheck: "false",
    },
    handlePaste(_view, event) {
      const items = event.clipboardData?.items;
      if (!items) return false;
      const files: File[] = [];
      for (const item of Array.from(items)) {
        if (item.kind === "file" && item.type.startsWith("image/")) {
          const file = item.getAsFile();
          if (file) files.push(file);
        }
      }
      if (files.length === 0) return false;
      event.preventDefault();
      void uploadAndInsertFiles(files);
      return true;
    },
    handleDrop(_view, event) {
      const files = Array.from(event.dataTransfer?.files || []).filter(
        (f) => f.type.startsWith("image/") || /\.(png|jpe?g|webp|gif|svg)$/i.test(f.name),
      );
      if (files.length === 0) return false;
      event.preventDefault();
      dragDepth = 0;
      draggingImage.value = false;
      void uploadAndInsertFiles(files);
      return true;
    },
  },
  onCreate() {
    emit("outline-change", extractOutlineFromEditor());
  },
  onUpdate({ editor: instance }) {
    if (suppressUpdate) return;
    const md = instance.getMarkdown();
    lastEmittedMarkdown = md;
    sourceText.value = md;
    emit("update:modelValue", md);
    emit("outline-change", extractOutlineFromEditor());
  },
});

const activeTextColor = computed(() => String(editor.value?.getAttributes("textStyle").color || ""));
const activeBgColor = computed(() => {
  const bg = String(editor.value?.getAttributes("textStyle").backgroundColor || "");
  if (bg) return bg;
  if (editor.value?.isActive("highlight")) {
    return String(editor.value?.getAttributes("highlight").color || "#fef08a");
  }
  return "";
});

function applyTextColor(color: string) {
  editor.value?.chain().focus().setColor(color).run();
}

function clearTextColor() {
  editor.value?.chain().focus().unsetColor().run();
}

function handleCustomTextColor(event: Event) {
  const value = (event.target as HTMLInputElement).value;
  if (value) applyTextColor(value);
}

function applyBgColor(color: string) {
  editor.value?.chain().focus().unsetHighlight().setBackgroundColor(color).run();
}

function clearBgColor() {
  editor.value?.chain().focus().unsetBackgroundColor().unsetHighlight().run();
}

function handleCustomBgColor(event: Event) {
  const value = (event.target as HTMLInputElement).value;
  if (value) applyBgColor(value);
}

function loadMarkdownIntoEditor(markdown: string) {
  const instance = editor.value;
  lastEmittedMarkdown = markdown;
  sourceText.value = markdown;
  if (!instance) {
    emit("outline-change", extractOutlineFromMarkdown(markdown));
    return;
  }
  suppressUpdate = true;
  try {
    instance.commands.setContent(markdown || "", { contentType: "markdown", emitUpdate: false });
  } finally {
    suppressUpdate = false;
  }
  emit("outline-change", extractOutlineFromEditor());
}

watch(
  () => props.docId,
  () => {
    loadMarkdownIntoEditor(props.modelValue);
    if (scrollContainerRef.value) scrollContainerRef.value.scrollTop = 0;
  },
);

watch(
  () => props.modelValue,
  (nextValue) => {
    if (nextValue === lastEmittedMarkdown) return;
    loadMarkdownIntoEditor(nextValue);
  },
);

watch(
  () => props.editable,
  (val) => {
    editor.value?.setEditable(val);
  },
);

function setSourceMode(enabled: boolean) {
  if (sourceMode.value === enabled) return;
  if (enabled) {
    const md = editor.value ? editor.value.getMarkdown() : sourceText.value;
    sourceText.value = md;
    sourceMode.value = true;
    emit("outline-change", extractOutlineFromMarkdown(md));
  } else {
    sourceMode.value = false;
    loadMarkdownIntoEditor(sourceText.value);
  }
}

function handleSourceInput() {
  lastEmittedMarkdown = sourceText.value;
  emit("update:modelValue", sourceText.value);
  emit("outline-change", extractOutlineFromMarkdown(sourceText.value));
}

function triggerImagePicker() {
  fileInputRef.value?.click();
}

function handleFileInputChange(event: Event) {
  const input = event.target as HTMLInputElement;
  const files = Array.from(input.files || []);
  input.value = "";
  if (files.length > 0) void uploadAndInsertFiles(files);
}

function handleDragEnter(event: DragEvent) {
  if (event.dataTransfer?.types.includes("Files")) {
    dragDepth += 1;
    draggingImage.value = true;
  }
}

function handleDragOver(event: DragEvent) {
  if (event.dataTransfer?.types.includes("Files")) {
    draggingImage.value = true;
  }
}

function handleDragLeave() {
  if (dragDepth > 0) dragDepth -= 1;
  if (dragDepth === 0) {
    draggingImage.value = false;
  }
}

function handleContainerDrop(event: DragEvent) {
  dragDepth = 0;
  draggingImage.value = false;
  const files = Array.from(event.dataTransfer?.files || []).filter(
    (f) => f.type.startsWith("image/") || /\.(png|jpe?g|webp|gif|svg)$/i.test(f.name),
  );
  if (files.length > 0) {
    void uploadAndInsertFiles(files);
  }
}

const linkDialog = reactive({
  show: false,
  url: "",
  hasExisting: false,
});

function toggleLink() {
  const instance = editor.value;
  if (!instance) return;
  const previous = String(instance.getAttributes("link").href || "");
  linkDialog.url = previous || "https://";
  linkDialog.hasExisting = Boolean(previous);
  linkDialog.show = true;
}

function confirmLinkDialog() {
  const instance = editor.value;
  linkDialog.show = false;
  if (!instance) return;
  const trimmed = linkDialog.url.trim();
  if (!trimmed) {
    instance.chain().focus().extendMarkRange("link").unsetLink().run();
    return;
  }
  instance.chain().focus().extendMarkRange("link").setLink({ href: trimmed }).run();
}

function removeLinkFromDialog() {
  const instance = editor.value;
  linkDialog.show = false;
  if (!instance) return;
  instance.chain().focus().extendMarkRange("link").unsetLink().run();
}

function insertImage(url: string, alt = "图片") {
  if (sourceMode.value) {
    const textarea = sourceTextareaRef.value;
    const snippet = `\n![${alt}](${stripQueryAndHash(url)})\n`;
    if (textarea) {
      const start = textarea.selectionStart ?? sourceText.value.length;
      const end = textarea.selectionEnd ?? sourceText.value.length;
      sourceText.value = `${sourceText.value.slice(0, start)}${snippet}${sourceText.value.slice(end)}`;
    } else {
      sourceText.value = `${sourceText.value}${snippet}`;
    }
    handleSourceInput();
    return;
  }
  editor.value?.chain().focus().setImage({ src: url, alt }).run();
}

function scrollToPos(pos: number) {
  if (sourceMode.value) {
    const textarea = sourceTextareaRef.value;
    if (!textarea) return;
    const lines = sourceText.value.split(/\r?\n/);
    const offset = lines.slice(0, Math.max(0, pos)).join("\n").length;
    textarea.focus();
    textarea.setSelectionRange(offset, offset);
    return;
  }
  const instance = editor.value;
  if (!instance) return;
  try {
    instance.chain().focus().setTextSelection(Math.min(pos + 1, instance.state.doc.content.size)).run();
    const domAt = instance.view.domAtPos(Math.min(pos + 1, instance.state.doc.content.size));
    const el = domAt.node instanceof HTMLElement ? domAt.node : domAt.node.parentElement;
    el?.scrollIntoView({ behavior: "smooth", block: "center" });
  } catch {
    // Ignore out-of-range positions after rapid edits
  }
}

function getMarkdown(): string {
  if (sourceMode.value) return sourceText.value;
  return editor.value ? editor.value.getMarkdown() : props.modelValue;
}

function getHtml(): string {
  const instance = editor.value;
  if (!instance) return "";
  if (sourceMode.value) {
    loadMarkdownIntoEditor(sourceText.value);
  }
  return instance.getHTML();
}

function focus() {
  if (sourceMode.value) {
    sourceTextareaRef.value?.focus();
  } else {
    editor.value?.commands.focus();
  }
}

onBeforeUnmount(() => {
  editor.value?.destroy();
});

defineExpose({
  insertImage,
  scrollToPos,
  getMarkdown,
  getHtml,
  focus,
});
</script>

<style scoped>
.doc-editor-shell {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  background: #ffffff;
}

.doc-toolbar {
  padding: 6px 14px;
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 6px;
  border-bottom: 1px solid #e6edf2;
  background: #f9fbfc;
  user-select: none;
}

.doc-toolbar-group {
  display: inline-flex;
  align-items: center;
  gap: 2px;
}

.doc-tb-sep {
  width: 1px;
  height: 18px;
  margin: 0 2px;
  background: #dde5ec;
}

.doc-tb-btn {
  height: 27px;
  padding: 0 8px;
  border: 1px solid transparent;
  border-radius: 6px;
  background: transparent;
  color: #364957;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  transition: background 0.12s ease, color 0.12s ease, border-color 0.12s ease;
}

.doc-tb-btn:hover:not(:disabled) {
  background: #eaf1f5;
  color: #16242f;
}

.doc-tb-btn:disabled {
  opacity: 0.42;
  cursor: not-allowed;
}

.doc-tb-btn.active {
  background: #e1f2f0;
  border-color: #b7deda;
  color: #185c5d;
}

.doc-tb-bold {
  font-weight: 800;
}

.doc-tb-italic {
  font-style: italic;
  font-family: Georgia, serif;
}

.doc-tb-underline {
  text-decoration: underline;
}

.doc-tb-strike {
  text-decoration: line-through;
}

.doc-tb-color {
  display: inline-flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 1px;
  line-height: 1;
  padding: 2px 7px;
}

.doc-color-bar {
  width: 14px;
  height: 3px;
  border-radius: 999px;
  border: 1px solid rgba(15, 23, 42, 0.16);
}

.doc-palette-panel {
  width: 196px;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.doc-palette-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  font-size: 12px;
  font-weight: 600;
  color: #364957;
}

.doc-palette-reset {
  border: 0;
  background: transparent;
  color: #2c7a7b;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
  padding: 0 2px;
}

.doc-palette-grid {
  display: grid;
  grid-template-columns: repeat(5, 1fr);
  gap: 6px;
}

.doc-palette-swatch {
  width: 26px;
  height: 22px;
  border: 1px solid rgba(15, 23, 42, 0.18);
  border-radius: 5px;
  cursor: pointer;
  transition: transform 0.1s ease;
}

.doc-palette-swatch:hover {
  transform: scale(1.08);
}

.doc-palette-swatch.active {
  box-shadow: 0 0 0 2px #2c7a7b;
}

.doc-palette-custom {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding-top: 6px;
  border-top: 1px solid #edf2f6;
  font-size: 12px;
  color: #5b6e7c;
  cursor: pointer;
}

.doc-palette-custom input[type="color"] {
  width: 28px;
  height: 22px;
  padding: 0;
  border: 1px solid #d5dfe6;
  border-radius: 4px;
  background: transparent;
  cursor: pointer;
}

.doc-tb-accent {
  background: #e7f4f3;
  border-color: #bfe0dd;
  color: #1c6263;
}

.doc-tb-accent:hover:not(:disabled) {
  background: #d5ecea;
  color: #124c4d;
}

.doc-tb-danger {
  color: #c53030;
}

.doc-tb-danger:hover:not(:disabled) {
  background: #fdecec;
  color: #9b2c2c;
}

.doc-toolbar-right {
  margin-left: auto;
  display: inline-flex;
  align-items: center;
}

.doc-mode-switch {
  display: inline-flex;
  padding: 2px;
  border: 1px solid #d9e3ea;
  border-radius: 7px;
  background: #eef3f6;
}

.doc-mode-switch button {
  height: 23px;
  padding: 0 9px;
  border: 0;
  border-radius: 5px;
  background: transparent;
  color: #546876;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.doc-mode-switch button.active {
  background: #ffffff;
  color: #18303d;
  box-shadow: 0 1px 2px rgba(15, 23, 42, 0.08);
}

.doc-editor-scroll {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  background: #ffffff;
  position: relative;
}

.doc-editor-scroll.is-dragging::after {
  content: var(--i18n-drop-image, "松开即可上传并插入图片");
  position: sticky;
  bottom: 18px;
  left: 50%;
  transform: translateX(-50%);
  display: inline-block;
  padding: 8px 16px;
  border-radius: 999px;
  background: rgba(24, 92, 93, 0.92);
  color: #ffffff;
  font-size: 13px;
  font-weight: 600;
  pointer-events: none;
}

.doc-canvas-paper {
  max-width: 860px;
  margin: 0 auto;
  padding: 24px 40px 120px;
}

.doc-source-wrap {
  max-width: 920px;
  height: 100%;
  margin: 0 auto;
  padding: 20px 32px;
  box-sizing: border-box;
}

.doc-source-textarea {
  width: 100%;
  height: 100%;
  min-height: 460px;
  border: 1px solid #e2e8ee;
  border-radius: 8px;
  padding: 16px 18px;
  resize: none;
  outline: none;
  background: #fbfcfd;
  color: #1e2d38;
  font-family: "JetBrains Mono", "SFMono-Regular", Menlo, Monaco, Consolas, monospace;
  font-size: 13.5px;
  line-height: 1.7;
  box-sizing: border-box;
}

.doc-source-textarea:focus {
  border-color: #2c7a7b;
  background: #ffffff;
}

/* Typora-like ProseMirror typography */
.doc-prosemirror-host :deep(.doc-tiptap-content) {
  outline: none;
  min-height: 520px;
  color: #23313d;
  font-size: 15.5px;
  line-height: 1.78;
  word-break: break-word;
}

.doc-prosemirror-host :deep(.doc-tiptap-content p.is-editor-empty:first-child::before) {
  content: attr(data-placeholder);
  float: left;
  color: #9aa9b5;
  pointer-events: none;
  height: 0;
}

.doc-prosemirror-host :deep(.doc-tiptap-content h1) {
  margin: 1.2em 0 0.55em;
  padding-bottom: 0.25em;
  border-bottom: 1px solid #ebf0f4;
  font-size: 1.85em;
  font-weight: 700;
  line-height: 1.3;
  color: #12202b;
}

.doc-prosemirror-host :deep(.doc-tiptap-content h2) {
  margin: 1.15em 0 0.5em;
  padding-bottom: 0.2em;
  border-bottom: 1px solid #f0f4f7;
  font-size: 1.45em;
  font-weight: 700;
  line-height: 1.35;
  color: #162835;
}

.doc-prosemirror-host :deep(.doc-tiptap-content h3) {
  margin: 1em 0 0.4em;
  font-size: 1.2em;
  font-weight: 700;
  line-height: 1.4;
  color: #1d3140;
}

.doc-prosemirror-host :deep(.doc-tiptap-content h4) {
  margin: 0.9em 0 0.35em;
  font-size: 1.05em;
  font-weight: 700;
  color: #273c4b;
}

.doc-prosemirror-host :deep(.doc-tiptap-content p) {
  margin: 0.55em 0;
}

.doc-prosemirror-host :deep(.doc-tiptap-content a) {
  color: #1e7173;
  text-decoration: underline;
  text-underline-offset: 2px;
}

.doc-prosemirror-host :deep(.doc-tiptap-content mark) {
  background: #fef08a;
  color: inherit;
  padding: 0 2px;
  border-radius: 3px;
}

.doc-prosemirror-host :deep(.doc-tiptap-content code) {
  padding: 1px 5px;
  border-radius: 4px;
  background: #f1f5f8;
  color: #c53030;
  font-family: "JetBrains Mono", "SFMono-Regular", Menlo, Consolas, monospace;
  font-size: 0.88em;
}

.doc-prosemirror-host :deep(.doc-tiptap-content pre) {
  margin: 14px 0;
  padding: 14px 16px;
  border-radius: 8px;
  border: 1px solid #e2e9ef;
  background: #f6f9fb;
  overflow-x: auto;
  line-height: 1.6;
}

.doc-prosemirror-host :deep(.doc-tiptap-content pre code) {
  padding: 0;
  background: transparent;
  color: #22303c;
  font-size: 13px;
}

.doc-prosemirror-host :deep(.doc-tiptap-content blockquote) {
  margin: 12px 0;
  padding: 6px 14px;
  border-left: 3px solid #2c7a7b;
  background: #f6faf9;
  border-radius: 0 6px 6px 0;
  color: #4a5e6d;
}

.doc-prosemirror-host :deep(.doc-tiptap-content ul),
.doc-prosemirror-host :deep(.doc-tiptap-content ol) {
  margin: 0.55em 0;
  padding-left: 1.55em;
}

.doc-prosemirror-host :deep(.doc-tiptap-content li > p) {
  margin: 0.2em 0;
}

.doc-prosemirror-host :deep(.doc-tiptap-content ul[data-type="taskList"]) {
  list-style: none;
  padding-left: 0;
}

.doc-prosemirror-host :deep(.doc-tiptap-content ul[data-type="taskList"] li) {
  display: flex;
  align-items: flex-start;
  gap: 8px;
  margin: 4px 0;
}

.doc-prosemirror-host :deep(.doc-tiptap-content ul[data-type="taskList"] li > label) {
  flex: 0 0 auto;
  margin-top: 4px;
  user-select: none;
}

.doc-prosemirror-host :deep(.doc-tiptap-content ul[data-type="taskList"] li > label input[type="checkbox"]) {
  width: 15px;
  height: 15px;
  accent-color: #2c7a7b;
  cursor: pointer;
}

.doc-prosemirror-host :deep(.doc-tiptap-content ul[data-type="taskList"] li[data-checked="true"] > div) {
  color: #7d8f9c;
  text-decoration: line-through;
}

.doc-prosemirror-host :deep(.doc-tiptap-content hr) {
  margin: 22px 0;
  border: 0;
  border-top: 1px solid #e1e8ee;
}

.doc-prosemirror-host :deep(.doc-tiptap-content table) {
  width: 100%;
  margin: 14px 0;
  border-collapse: collapse;
  table-layout: fixed;
  overflow: hidden;
  border-radius: 6px;
}

.doc-prosemirror-host :deep(.doc-tiptap-content th),
.doc-prosemirror-host :deep(.doc-tiptap-content td) {
  min-width: 64px;
  padding: 7px 10px;
  border: 1px solid #dbe4eb;
  vertical-align: top;
  box-sizing: border-box;
}

.doc-prosemirror-host :deep(.doc-tiptap-content th) {
  background: #f3f7fa;
  font-weight: 700;
  color: #1c2e3a;
  text-align: left;
}

.doc-prosemirror-host :deep(.doc-tiptap-content .selectedCell) {
  background: rgba(44, 122, 123, 0.1);
}

/* Highlight.js token palette */
.doc-prosemirror-host :deep(.hljs-comment),
.doc-prosemirror-host :deep(.hljs-quote) {
  color: #7a8a99;
  font-style: italic;
}

.doc-prosemirror-host :deep(.hljs-keyword),
.doc-prosemirror-host :deep(.hljs-selector-tag),
.doc-prosemirror-host :deep(.hljs-literal) {
  color: #8b3a8b;
  font-weight: 600;
}

.doc-prosemirror-host :deep(.hljs-string),
.doc-prosemirror-host :deep(.hljs-attr) {
  color: #20734d;
}

.doc-prosemirror-host :deep(.hljs-number),
.doc-prosemirror-host :deep(.hljs-built_in) {
  color: #b45309;
}

.doc-prosemirror-host :deep(.hljs-title),
.doc-prosemirror-host :deep(.hljs-function) {
  color: #1d5fa7;
}

.doc-link-dialog-footer {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.doc-link-dialog-right {
  margin-left: auto;
  display: flex;
  gap: 8px;
}

@media (max-width: 760px) {
  .doc-toolbar {
    padding: 6px 8px;
    flex-wrap: nowrap;
    overflow-x: auto;
    scrollbar-width: none;
    gap: 4px;
  }

  .doc-toolbar::-webkit-scrollbar {
    display: none;
  }

  .doc-toolbar-group,
  .doc-toolbar-right,
  .doc-tb-sep {
    flex: 0 0 auto;
  }

  .doc-tb-btn {
    height: 31px;
    padding: 0 9px;
    font-size: 12.5px;
    white-space: nowrap;
  }

  .doc-mode-switch button {
    height: 26px;
    padding: 0 8px;
    white-space: nowrap;
  }

  .doc-canvas-paper {
    padding: 16px 16px calc(96px + env(safe-area-inset-bottom, 0px));
  }

  .doc-source-wrap {
    padding: 12px 12px calc(16px + env(safe-area-inset-bottom, 0px));
  }

  .doc-source-textarea {
    min-height: 320px;
    padding: 12px;
    font-size: 15px;
  }

  .doc-prosemirror-host :deep(.doc-tiptap-content) {
    min-height: 360px;
    font-size: 15.5px;
    line-height: 1.72;
  }

  .doc-prosemirror-host :deep(.doc-tiptap-content h1) {
    font-size: 1.55em;
  }

  .doc-prosemirror-host :deep(.doc-tiptap-content h2) {
    font-size: 1.32em;
  }

  .doc-prosemirror-host :deep(.doc-tiptap-content h3) {
    font-size: 1.14em;
  }

  .doc-prosemirror-host :deep(.doc-tiptap-content table) {
    display: block;
    overflow-x: auto;
    table-layout: auto;
  }

  .doc-prosemirror-host :deep(.doc-tiptap-content th),
  .doc-prosemirror-host :deep(.doc-tiptap-content td) {
    min-width: 84px;
    padding: 6px 8px;
    font-size: 13.5px;
  }
}
</style>
