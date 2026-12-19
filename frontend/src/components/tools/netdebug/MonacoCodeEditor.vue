<template>
  <div ref="containerRef" class="nd-monaco-host" />
</template>

<script setup lang="ts">
import "monaco-editor/esm/vs/editor/contrib/find/browser/findController.js";
import "monaco-editor/esm/vs/editor/contrib/folding/browser/folding.js";
import "monaco-editor/esm/vs/editor/contrib/bracketMatching/browser/bracketMatching.js";
import "monaco-editor/esm/vs/editor/contrib/clipboard/browser/clipboard.js";
import "monaco-editor/esm/vs/language/json/monaco.contribution.js";
import "monaco-editor/esm/vs/basic-languages/xml/xml.contribution.js";
import "monaco-editor/esm/vs/basic-languages/html/html.contribution.js";
import "monaco-editor/esm/vs/basic-languages/javascript/javascript.contribution.js";
import "monaco-editor/esm/vs/basic-languages/css/css.contribution.js";
import "monaco-editor/esm/vs/basic-languages/sql/sql.contribution.js";
import "monaco-editor/esm/vs/basic-languages/yaml/yaml.contribution.js";
import EditorWorker from "monaco-editor/esm/vs/editor/editor.worker?worker";
import JsonWorker from "monaco-editor/esm/vs/language/json/json.worker?worker";
import * as monaco from "monaco-editor/esm/vs/editor/editor.api";
import { onBeforeUnmount, onMounted, ref, watch } from "vue";

if (typeof window !== "undefined") {
  const prev = window.MonacoEnvironment;
  window.MonacoEnvironment = {
    ...prev,
    getWorker(_moduleId: string, label: string) {
      if (label === "json") {
        return new JsonWorker();
      }
      return new EditorWorker();
    },
  };
}

const props = withDefaults(
  defineProps<{
    modelValue: string;
    language?: string;
    readOnly?: boolean;
    wordWrap?: boolean;
    placeholder?: string;
  }>(),
  {
    language: "json",
    readOnly: false,
    wordWrap: true,
    placeholder: "",
  },
);

const emit = defineEmits<{
  (e: "update:modelValue", value: string): void;
  (e: "submit"): void;
}>();

const containerRef = ref<HTMLElement | null>(null);
let editor: monaco.editor.IStandaloneCodeEditor | null = null;
let model: monaco.editor.ITextModel | null = null;
let suppressChange = false;
let resizeObserver: ResizeObserver | null = null;

function mapLanguage(lang: string): string {
  const lower = lang.toLowerCase();
  if (lower === "json" || lower.includes("json")) return "json";
  if (lower === "xml" || lower.includes("xml")) return "xml";
  if (lower === "html" || lower.includes("html")) return "html";
  if (lower === "javascript" || lower === "js" || lower.includes("javascript")) return "javascript";
  if (lower === "css" || lower.includes("css")) return "css";
  if (lower === "sql" || lower.includes("sql")) return "sql";
  if (lower === "yaml" || lower === "yml" || lower.includes("yaml")) return "yaml";
  return "plaintext";
}

onMounted(() => {
  if (!containerRef.value) return;

  model = monaco.editor.createModel(props.modelValue || "", mapLanguage(props.language));
  editor = monaco.editor.create(containerRef.value, {
    model,
    theme: "vs",
    readOnly: props.readOnly,
    automaticLayout: false,
    minimap: { enabled: false },
    scrollBeyondLastLine: false,
    fontSize: 13,
    lineHeight: 20,
    tabSize: 2,
    fontFamily: '"JetBrains Mono", "SF Mono", ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace',
    wordWrap: props.wordWrap ? "on" : "off",
    folding: true,
    renderLineHighlight: props.readOnly ? "none" : "line",
    padding: { top: 8, bottom: 8 },
    overviewRulerBorder: false,
    scrollbar: {
      verticalScrollbarSize: 8,
      horizontalScrollbarSize: 8,
    },
  });

  editor.onDidChangeModelContent(() => {
    if (suppressChange || !model) return;
    emit("update:modelValue", model.getValue());
  });

  editor.addCommand(monaco.KeyMod.CtrlCmd | monaco.KeyCode.Enter, () => {
    emit("submit");
  });

  resizeObserver = new ResizeObserver(() => {
    editor?.layout();
  });
  resizeObserver.observe(containerRef.value);
});

watch(
  () => props.modelValue,
  (nextVal) => {
    if (!model) return;
    const normalized = nextVal ?? "";
    if (model.getValue() === normalized) return;
    suppressChange = true;
    model.setValue(normalized);
    suppressChange = false;
  },
);

watch(
  () => props.language,
  (nextLang) => {
    if (!model) return;
    monaco.editor.setModelLanguage(model, mapLanguage(nextLang || "plaintext"));
  },
);

watch(
  () => props.readOnly,
  (ro) => {
    editor?.updateOptions({ readOnly: ro, renderLineHighlight: ro ? "none" : "line" });
  },
);

watch(
  () => props.wordWrap,
  (wrap) => {
    editor?.updateOptions({ wordWrap: wrap ? "on" : "off" });
  },
);

onBeforeUnmount(() => {
  resizeObserver?.disconnect();
  resizeObserver = null;
  editor?.dispose();
  editor = null;
  model?.dispose();
  model = null;
});
</script>

<style scoped>
.nd-monaco-host {
  width: 100%;
  height: 100%;
  min-height: 140px;
  overflow: hidden;
  border-radius: 6px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  background: #ffffff;
}
</style>
