<template>
  <node-view-wrapper class="doc-code-block">
    <div class="doc-code-header" contenteditable="false">
      <select
        class="doc-code-lang"
        :value="selectedLanguage"
        aria-label="代码语言"
        @change="handleLanguageChange"
      >
        <option v-for="lang in languages" :key="lang.value" :value="lang.value">
          {{ lang.label }}
        </option>
      </select>
      <button type="button" class="doc-code-copy" @click="copyCode">
        {{ copyState === "copied" ? "已复制 ✓" : copyState === "failed" ? "复制失败" : "复制" }}
      </button>
    </div>
    <pre><code :class="selectedLanguage ? `language-${selectedLanguage}` : ''"><node-view-content /></code></pre>
  </node-view-wrapper>
</template>

<script setup lang="ts">
import { NodeViewContent, NodeViewWrapper, nodeViewProps } from "@tiptap/vue-3";
import { computed, onBeforeUnmount, ref } from "vue";
import { writeClipboard } from "@/utils/clipboard";

const props = defineProps(nodeViewProps);
const copyState = ref<"idle" | "copied" | "failed">("idle");
let copyTimer: number | undefined;

const languages = [
  { value: "plaintext", label: "纯文本" },
  { value: "bash", label: "Bash / Shell" },
  { value: "c", label: "C" },
  { value: "cpp", label: "C++" },
  { value: "cmake", label: "CMake" },
  { value: "css", label: "CSS" },
  { value: "diff", label: "Diff" },
  { value: "go", label: "Go" },
  { value: "xml", label: "HTML / XML" },
  { value: "ini", label: "INI / TOML" },
  { value: "java", label: "Java" },
  { value: "javascript", label: "JavaScript" },
  { value: "json", label: "JSON" },
  { value: "lua", label: "Lua" },
  { value: "makefile", label: "Makefile" },
  { value: "markdown", label: "Markdown" },
  { value: "python", label: "Python" },
  { value: "rust", label: "Rust" },
  { value: "sql", label: "SQL" },
  { value: "typescript", label: "TypeScript" },
  { value: "yaml", label: "YAML" },
];

const selectedLanguage = computed(() => {
  const raw = String(props.node.attrs.language || "").toLowerCase();
  if (!raw || raw === "text") return "plaintext";
  if (raw === "sh" || raw === "shell" || raw === "zsh") return "bash";
  if (raw === "js") return "javascript";
  if (raw === "ts") return "typescript";
  if (raw === "py") return "python";
  if (raw === "yml") return "yaml";
  if (raw === "html") return "xml";
  if (languages.some((l) => l.value === raw)) return raw;
  return "plaintext";
});

function handleLanguageChange(event: Event) {
  const target = event.target as HTMLSelectElement;
  props.updateAttributes({ language: target.value });
}

async function copyCode() {
  const text = props.node.textContent || "";
  const ok = await writeClipboard(text);
  copyState.value = ok ? "copied" : "failed";
  if (copyTimer !== undefined) window.clearTimeout(copyTimer);
  copyTimer = window.setTimeout(() => {
    copyState.value = "idle";
    copyTimer = undefined;
  }, 1600);
}

onBeforeUnmount(() => {
  if (copyTimer !== undefined) {
    window.clearTimeout(copyTimer);
    copyTimer = undefined;
  }
});
</script>

<style scoped>
.doc-code-block {
  margin: 14px 0;
  border-radius: 8px;
  border: 1px solid #e2e9ef;
  background: #f6f9fb;
  overflow: hidden;
}

.doc-code-header {
  height: 32px;
  padding: 0 10px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  border-bottom: 1px solid #e7eef3;
  background: #eff4f8;
  user-select: none;
}

.doc-code-lang {
  height: 22px;
  padding: 0 6px;
  border: 1px solid transparent;
  border-radius: 4px;
  background: transparent;
  color: #4b6070;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
  outline: none;
}

.doc-code-lang:hover,
.doc-code-lang:focus {
  border-color: #d2dde6;
  background: #ffffff;
  color: #1f3240;
}

.doc-code-copy {
  height: 22px;
  padding: 0 8px;
  border: 1px solid #d5e0e8;
  border-radius: 4px;
  background: #ffffff;
  color: #425766;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
}

.doc-code-copy:hover {
  border-color: var(--ss-primary, #2563eb);
  color: #1d4ed8;
}

.doc-code-block pre {
  margin: 0 !important;
  padding: 12px 16px !important;
  border: 0 !important;
  border-radius: 0 !important;
  background: transparent !important;
  overflow-x: auto;
  line-height: 1.62;
}

.doc-code-block pre code {
  display: block;
  padding: 0 !important;
  background: transparent !important;
  color: #22303c !important;
  font-family: "JetBrains Mono", "SFMono-Regular", Menlo, Monaco, Consolas, monospace;
  font-size: 13px;
}
</style>
