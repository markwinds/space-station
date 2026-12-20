<template>
  <div class="fmt-workspace" :class="{ 'is-mobile': isMobile }">
    <div
      v-if="isMobile && showSidebar"
      class="fmt-mobile-backdrop"
      @click="showSidebar = false"
    />

    <!-- Left Sidebar (unified with NetDebug & NetworkScan) -->
    <aside v-show="showSidebar" class="fmt-sidebar" :class="{ 'is-drawer': isMobile }">
      <div class="fmt-sidebar-top">
        <button type="button" class="fmt-home-logo" title="返回工作台" aria-label="返回工作台" @click="goHome">
          <img src="/pwa-icon-192.png" alt="Space Station" />
        </button>
        <div class="fmt-brand-meta">
          <strong class="fmt-brand-title">代码格式化</strong>
          <small>{{ currentLangMeta.label }} · {{ mode === "pretty" ? "美化" : "压缩" }}</small>
        </div>
        <button
          v-if="!isMobile"
          type="button"
          class="fmt-collapse-btn"
          title="收起侧栏"
          aria-label="收起侧栏"
          @click="showSidebar = false"
        >
          <SidebarToggleIcon />
        </button>
        <button v-else type="button" class="fmt-close-drawer" aria-label="关闭侧栏" @click="showSidebar = false">
          ×
        </button>
      </div>

      <div class="fmt-sidebar-scroll">
        <!-- Format Language Selector -->
        <div class="fmt-side-section">
          <div class="fmt-side-heading">
            <span>格式类型</span>
            <button
              type="button"
              class="fmt-side-link"
              :disabled="!sourceInput.trim()"
              title="根据输入内容自动识别格式"
              @click="autoDetectLanguage"
            >
              自动识别
            </button>
          </div>
          <div class="fmt-side-list">
            <button
              v-for="item in FORMAT_LANGUAGES"
              :key="item.id"
              type="button"
              class="fmt-side-item"
              :class="{ active: language === item.id }"
              @click="selectLanguage(item.id)"
            >
              <span class="fmt-lang-badge" :style="{ color: item.color }">{{ item.badge }}</span>
              <span class="fmt-lang-label">{{ item.label }}</span>
              <span class="fmt-lang-ext">.{{ item.ext }}</span>
            </button>
          </div>
        </div>

        <!-- Contextual Transform / Utility Actions -->
        <div class="fmt-side-section">
          <div class="fmt-side-heading">
            <span>快捷工具</span>
          </div>
          <div class="fmt-action-grid">
            <template v-if="language === 'json'">
              <button type="button" class="fmt-tool-btn" :disabled="!sourceInput.trim()" @click="handleRepairJson">
                宽松修复
              </button>
              <button type="button" class="fmt-tool-btn" :disabled="!sourceInput.trim()" @click="handleEscapeJson">
                转义字符串
              </button>
              <button type="button" class="fmt-tool-btn" :disabled="!sourceInput.trim()" @click="handleUnescapeJson">
                去除转义
              </button>
              <button type="button" class="fmt-tool-btn fmt-tool-btn--accent" :disabled="!sourceInput.trim()" @click="convertJsonToXml">
                转为 XML
              </button>
              <button type="button" class="fmt-tool-btn fmt-tool-btn--accent" :disabled="!sourceInput.trim()" @click="convertJsonToYaml">
                转为 YAML
              </button>
            </template>

            <template v-else-if="language === 'xml'">
              <button type="button" class="fmt-tool-btn fmt-tool-btn--accent" :disabled="!sourceInput.trim()" @click="convertXmlToJson">
                转为 JSON
              </button>
            </template>

            <template v-else-if="language === 'yaml'">
              <button type="button" class="fmt-tool-btn fmt-tool-btn--accent" :disabled="!sourceInput.trim()" @click="convertYamlToJson">
                转为 JSON
              </button>
            </template>

            <button type="button" class="fmt-tool-btn" @click="loadExample">
              载入示例
            </button>
            <label class="fmt-tool-btn fmt-tool-btn--file">
              导入文件
              <input
                type="file"
                accept=".json,.xml,.html,.htm,.sql,.css,.yaml,.yml,.txt"
                style="display: none"
                @change="handleFileImport"
              />
            </label>
          </div>
        </div>

        <!-- Format Options -->
        <div class="fmt-side-section">
          <div class="fmt-side-heading">
            <span>格式选项</span>
          </div>
          <div class="fmt-options-card">
            <label class="fmt-opt-row">
              <span>缩进风格</span>
              <select v-model="indentStyle" class="fmt-side-select">
                <option value="2">2 空格</option>
                <option value="4">4 空格</option>
                <option value="tab" :disabled="language === 'yaml'">Tab 制表符</option>
              </select>
            </label>

            <label v-if="language === 'sql'" class="fmt-opt-row">
              <span>关键字大小写</span>
              <select v-model="sqlKeywordCase" class="fmt-side-select">
                <option value="upper">全大写</option>
                <option value="lower">全小写</option>
                <option value="preserve">保持原样</option>
              </select>
            </label>

            <label v-if="language === 'json'" class="fmt-opt-check">
              <input v-model="sortJsonKeys" type="checkbox" />
              <span>键名按字母排序</span>
            </label>

            <label class="fmt-opt-check">
              <input v-model="autoFormat" type="checkbox" />
              <span>输入时自动实时格式化</span>
            </label>

            <label class="fmt-opt-check">
              <input v-model="wordWrap" type="checkbox" />
              <span>编辑器自动换行</span>
            </label>
          </div>
        </div>
      </div>
    </aside>

    <!-- Main Right Workbench -->
    <div class="fmt-main">
      <!-- Top Bar (44px, #f1f5f9) -->
      <header class="fmt-topbar">
        <router-link to="/" class="fmt-top-icon-btn fmt-top-home-btn" title="返回工作台" aria-label="返回工作台">
          <n-icon size="16"><ChevronBackOutline /></n-icon>
        </router-link>
        <button
          v-if="!showSidebar"
          type="button"
          class="fmt-top-icon-btn"
          title="展开侧栏"
          aria-label="展开侧栏"
          @click="showSidebar = true"
        >
          <SidebarToggleIcon />
        </button>

        <!-- Mode Tabs -->
        <div class="fmt-mode-tabs" role="tablist">
          <button
            type="button"
            class="fmt-mtab"
            :class="{ active: mode === 'pretty' }"
            @click="setMode('pretty')"
          >
            美化格式化
          </button>
          <button
            type="button"
            class="fmt-mtab"
            :class="{ active: mode === 'minify' }"
            @click="setMode('minify')"
          >
            {{ language === "yaml" ? "压缩为 JSON" : "压缩单行" }}
          </button>
        </div>

        <!-- Right Controls -->
        <div class="fmt-top-controls">
          <button
            v-if="!autoFormat"
            type="button"
            class="fmt-top-btn fmt-top-btn--primary"
            :disabled="!sourceInput.trim()"
            title="立即执行 (Ctrl/Cmd + Enter)"
            @click="runFormatNow"
          >
            执行
          </button>
          <button
            type="button"
            class="fmt-top-btn"
            :disabled="!outputText"
            title="将输出结果回填到左侧输入区，便于连续处理"
            @click="applyOutputToInput"
          >
            结果→输入
          </button>
          <button
            v-if="!isMobile"
            type="button"
            class="fmt-top-btn"
            :title="splitLayout === 'horizontal' ? '切换为上下分栏' : '切换为左右分栏'"
            @click="toggleSplitLayout"
          >
            {{ splitLayout === "horizontal" ? "左右" : "上下" }}
          </button>
          <button
            type="button"
            class="fmt-top-btn fmt-top-btn--primary"
            :disabled="!outputText"
            title="复制结果"
            @click="copyOutput"
          >
            复制结果
          </button>
          <button
            type="button"
            class="fmt-top-btn"
            :disabled="!outputText"
            title="下载结果文件"
            @click="downloadOutput"
          >
            下载
          </button>
          <button
            type="button"
            class="fmt-top-btn fmt-top-btn--danger"
            :disabled="!sourceInput && !outputText"
            @click="confirmClearAll"
          >
            清空
          </button>
          <button type="button" class="ss-cmdp-trigger" title="快速搜索工具 (⌘K)" aria-label="快速搜索工具" @click="openCommandPalette">
            <n-icon size="14"><SearchOutline /></n-icon>
            <kbd>⌘K</kbd>
          </button>
        </div>
      </header>

      <!-- Slim Status & Stats Strip -->
      <div class="fmt-status-strip">
        <div class="fmt-status-left">
          <span
            class="fmt-status-dot"
            :class="!sourceInput.trim() ? '' : parseError ? 'is-err' : 'is-ok'"
          />
          <strong class="fmt-status-text">{{ statusText }}</strong>
          <span class="fmt-lang-pill" :style="{ color: currentLangMeta.color, background: `${currentLangMeta.color}14` }">
            {{ currentLangMeta.label }}
          </span>
          <span v-if="statsText" class="fmt-meta-chip">{{ statsText }}</span>
        </div>

        <div class="fmt-status-right">
          <span v-if="sourceInput">输入 <strong>{{ formatByteSize(sourceBytes) }}</strong> ({{ sourceLines }} 行)</span>
          <span v-if="outputText">
            输出 <strong>{{ formatByteSize(outputBytes) }}</strong> ({{ outputLines }} 行)
            <em v-if="sizeDeltaLabel" class="fmt-delta">{{ sizeDeltaLabel }}</em>
          </span>
        </div>
      </div>

      <!-- Error Diagnostic Banner -->
      <div v-if="parseError" class="fmt-error-banner">
        <span><strong>语法错误：</strong>{{ parseError }}</span>
        <button
          v-if="language === 'json'"
          type="button"
          class="fmt-repair-inline"
          @click="handleRepairJson"
        >
          尝试宽松修复
        </button>
      </div>

      <!-- Dual-Pane Resizable Monaco Workbench -->
      <div
        ref="splitRef"
        class="fmt-split-area"
        :class="[
          isMobile ? 'is-stacked' : splitLayout === 'horizontal' ? 'is-horizontal' : 'is-vertical',
          { 'is-resizing': resizing },
        ]"
        @dragover.prevent
        @drop.prevent="handleFileDrop"
      >
        <!-- Source Input Editor -->
        <div class="fmt-pane" :style="firstPaneStyle">
          <div class="fmt-pane-head">
            <span class="fmt-pane-title">输入 · {{ currentLangMeta.label }}</span>
            <span class="fmt-pane-hint">支持直接粘贴或拖入本地文件</span>
          </div>
          <div class="fmt-editor-wrap">
            <MonacoCodeEditor
              v-model="sourceInput"
              :language="currentLangMeta.monacoLang"
              :word-wrap="wordWrap"
              @submit="runFormatNow"
            />
          </div>
        </div>

        <!-- Draggable Splitter -->
        <div
          v-if="!isMobile"
          class="fmt-splitter"
          title="拖拽调整比例，双击重置 50%"
          @pointerdown="startResize"
          @dblclick="splitRatio = 50"
        >
          <span class="fmt-splitter-handle" />
        </div>

        <!-- Output Result Editor -->
        <div class="fmt-pane" :style="secondPaneStyle">
          <div class="fmt-pane-head">
            <span class="fmt-pane-title">
              输出 · {{ outputLangOverride ? languageLabel(outputLangOverride) : currentLangMeta.label }}
              <small v-if="outputActionLabel">({{ outputActionLabel }})</small>
            </span>
            <button
              v-if="outputLangOverride"
              type="button"
              class="fmt-switch-lang-btn"
              @click="adoptConvertedOutput"
            >
              切为 {{ languageLabel(outputLangOverride) }} 继续编辑 →
            </button>
          </div>
          <div class="fmt-editor-wrap">
            <MonacoCodeEditor
              :model-value="outputText"
              :language="outputMonacoLang"
              :read-only="true"
              :word-wrap="wordWrap"
            />
          </div>
        </div>
      </div>
    </div>
  </div>
</template>

<script setup lang="ts">
import { ChevronBackOutline, SearchOutline } from "@vicons/ionicons5";
import { NIcon, useDialog, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { RouterLink, useRouter } from "vue-router";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import MonacoCodeEditor from "@/components/tools/netdebug/MonacoCodeEditor.vue";
import { writeClipboard } from "@/utils/clipboard";
import {
  detectFormatLanguage,
  escapeJsonString,
  FORMAT_EXAMPLES,
  FORMAT_LANGUAGES,
  formatCode,
  jsonToXml,
  jsonToYaml,
  repairRelaxedJson,
  unescapeJsonString,
  xmlToJson,
  yamlToJson,
  type FormatLanguage,
  type IndentStyle,
  type SqlKeywordCase,
} from "./formatter/formatters";

const PREFS_KEY = "space-station:formatter:prefs:v1";

const router = useRouter();
const message = useMessage();
const dialog = useDialog();

function loadPrefs() {
  try {
    const raw = localStorage.getItem(PREFS_KEY);
    return raw ? (JSON.parse(raw) as Record<string, unknown>) : null;
  } catch {
    return null;
  }
}
const saved = loadPrefs();

const isMobile = ref(typeof window !== "undefined" && window.matchMedia("(max-width: 820px)").matches);
const showSidebar = ref(!isMobile.value);
const splitLayout = ref<"horizontal" | "vertical">(
  saved?.splitLayout === "vertical" ? "vertical" : "horizontal",
);
const splitRatio = ref(50);
const resizing = ref(false);
const splitRef = ref<HTMLElement | null>(null);

const language = ref<FormatLanguage>(
  FORMAT_LANGUAGES.some((l) => l.id === saved?.language) ? (saved?.language as FormatLanguage) : "json",
);
const mode = ref<"pretty" | "minify">("pretty");
const initialIndent: IndentStyle =
  saved?.indentStyle === "4" || saved?.indentStyle === "tab" ? (saved.indentStyle as IndentStyle) : "2";
const indentStyle = ref<IndentStyle>(language.value === "yaml" && initialIndent === "tab" ? "2" : initialIndent);
const sqlKeywordCase = ref<SqlKeywordCase>(
  saved?.sqlKeywordCase === "lower" || saved?.sqlKeywordCase === "preserve"
    ? (saved.sqlKeywordCase as SqlKeywordCase)
    : "upper",
);
const sortJsonKeys = ref(Boolean(saved?.sortJsonKeys));
const autoFormat = ref(typeof saved?.autoFormat === "boolean" ? saved.autoFormat : true);
const wordWrap = ref(typeof saved?.wordWrap === "boolean" ? saved.wordWrap : true);

const sourceInput = ref("");
const outputText = ref("");
const parseError = ref("");
const statsText = ref("");
const outputActionLabel = ref("");
const outputLangOverride = ref<FormatLanguage | null>(null);

const currentLangMeta = computed(
  () => FORMAT_LANGUAGES.find((l) => l.id === language.value) || FORMAT_LANGUAGES[0],
);

const outputMonacoLang = computed(() => {
  const target = outputLangOverride.value || language.value;
  return FORMAT_LANGUAGES.find((l) => l.id === target)?.monacoLang || "plaintext";
});

const statusText = computed(() => {
  if (!sourceInput.value.trim()) return "等待输入";
  if (parseError.value) return "格式错误";
  if (outputActionLabel.value) return outputActionLabel.value;
  return mode.value === "pretty" ? "语法有效 · 已美化" : "语法有效 · 已压缩";
});

const sourceBytes = computed(() => new Blob([sourceInput.value]).size);
const outputBytes = computed(() => new Blob([outputText.value]).size);
const sourceLines = computed(() => (sourceInput.value ? sourceInput.value.split("\n").length : 0));
const outputLines = computed(() => (outputText.value ? outputText.value.split("\n").length : 0));
const sizeDeltaLabel = computed(() => {
  if (!sourceBytes.value || !outputBytes.value) return "";
  const pct = Math.round(((outputBytes.value - sourceBytes.value) / sourceBytes.value) * 100);
  if (pct === 0) return "";
  return pct > 0 ? `+${pct}%` : `${pct}%`;
});

const firstPaneStyle = computed(() => (isMobile.value ? undefined : { flexBasis: `${splitRatio.value}%` }));
const secondPaneStyle = computed(() => (isMobile.value ? undefined : { flexBasis: `${100 - splitRatio.value}%` }));

watch([language, indentStyle, sqlKeywordCase, sortJsonKeys, autoFormat, wordWrap, splitLayout], () => {
  try {
    localStorage.setItem(
      PREFS_KEY,
      JSON.stringify({
        language: language.value,
        indentStyle: indentStyle.value,
        sqlKeywordCase: sqlKeywordCase.value,
        sortJsonKeys: sortJsonKeys.value,
        autoFormat: autoFormat.value,
        wordWrap: wordWrap.value,
        splitLayout: splitLayout.value,
      }),
    );
  } catch {
    // ignore
  }
});

let formatDebounceTimer = 0;

watch(
  [sourceInput, language, mode, indentStyle, sqlKeywordCase, sortJsonKeys],
  () => {
    window.clearTimeout(formatDebounceTimer);
    if (!sourceInput.value.trim()) {
      outputText.value = "";
      parseError.value = "";
      statsText.value = "";
      outputActionLabel.value = "";
      outputLangOverride.value = null;
      return;
    }
    if (autoFormat.value) {
      formatDebounceTimer = window.setTimeout(() => {
        formatDebounceTimer = 0;
        runFormatNow();
      }, 200);
    }
  },
);

function languageLabel(id: FormatLanguage): string {
  return FORMAT_LANGUAGES.find((l) => l.id === id)?.label || id.toUpperCase();
}

function goHome() {
  router.push("/");
}

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

function selectLanguage(id: FormatLanguage) {
  language.value = id;
  if (id === "yaml" && indentStyle.value === "tab") indentStyle.value = "2";
  outputLangOverride.value = null;
  outputActionLabel.value = "";
  if (isMobile.value) showSidebar.value = false;
}

function setMode(next: "pretty" | "minify") {
  mode.value = next;
  runFormatNow();
}

function toggleSplitLayout() {
  splitLayout.value = splitLayout.value === "horizontal" ? "vertical" : "horizontal";
}

function runFormatNow() {
  window.clearTimeout(formatDebounceTimer);
  formatDebounceTimer = 0;
  outputLangOverride.value = null;
  outputActionLabel.value = "";
  const res = formatCode(language.value, sourceInput.value, mode.value, {
    indent: indentStyle.value,
    sortJsonKeys: sortJsonKeys.value,
    sqlKeywordCase: sqlKeywordCase.value,
  });
  if (res.ok) {
    outputText.value = res.output;
    parseError.value = "";
    statsText.value = res.stats || "";
  } else {
    outputText.value = "";
    parseError.value = res.error || "格式化失败";
    statsText.value = "";
  }
}

function autoDetectLanguage() {
  const detected = detectFormatLanguage(sourceInput.value);
  if (!detected) {
    message.info("未能明确识别格式，请手动选择");
    return;
  }
  language.value = detected;
  runFormatNow();
  message.success(`已识别为 ${languageLabel(detected)}`);
}

// JSON utilities & cross-format conversions
function handleRepairJson() {
  try {
    const repaired = repairRelaxedJson(sourceInput.value);
    JSON.parse(repaired);
    sourceInput.value = repaired;
    mode.value = "pretty";
    runFormatNow();
    message.success("已清理注释 / 单引号 / 尾逗号并格式化");
  } catch (err) {
    message.error(err instanceof Error ? `修复后仍有语法问题：${err.message}` : "无法自动修复此 JSON");
  }
}

function handleEscapeJson() {
  if (!sourceInput.value) return;
  outputLangOverride.value = null;
  outputActionLabel.value = "已转义";
  parseError.value = "";
  outputText.value = escapeJsonString(sourceInput.value);
  message.success("已生成转义后的 JSON 字符串");
}

function handleUnescapeJson() {
  try {
    const unescaped = unescapeJsonString(sourceInput.value);
    outputLangOverride.value = null;
    outputActionLabel.value = "已去除转义";
    parseError.value = "";
    outputText.value = unescaped;
    message.success("已去除转义（可点击「结果→输入」继续格式化）");
  } catch {
    message.error("当前内容不是有效的转义字符串");
  }
}

function convertJsonToXml() {
  const res = jsonToXml(sourceInput.value, indentStyle.value);
  if (res.ok) {
    outputText.value = res.output;
    parseError.value = "";
    outputLangOverride.value = "xml";
    outputActionLabel.value = "JSON → XML";
    message.success("已转换为 XML");
  } else {
    parseError.value = res.error || "转换失败";
  }
}

function convertJsonToYaml() {
  const res = jsonToYaml(sourceInput.value, indentStyle.value);
  if (res.ok) {
    outputText.value = res.output;
    parseError.value = "";
    outputLangOverride.value = "yaml";
    outputActionLabel.value = "JSON → YAML";
    message.success("已转换为 YAML");
  } else {
    parseError.value = res.error || "转换失败";
  }
}

function convertXmlToJson() {
  const res = xmlToJson(sourceInput.value, indentStyle.value);
  if (res.ok) {
    outputText.value = res.output;
    parseError.value = "";
    outputLangOverride.value = "json";
    outputActionLabel.value = "XML → JSON";
    message.success("已转换为 JSON");
  } else {
    parseError.value = res.error || "转换失败";
  }
}

function convertYamlToJson() {
  const res = yamlToJson(sourceInput.value, indentStyle.value);
  if (res.ok) {
    outputText.value = res.output;
    parseError.value = "";
    outputLangOverride.value = "json";
    outputActionLabel.value = "YAML → JSON";
    message.success("已转换为 JSON");
  } else {
    parseError.value = res.error || "转换失败";
  }
}

function adoptConvertedOutput() {
  if (!outputText.value || !outputLangOverride.value) return;
  const nextLang = outputLangOverride.value;
  const nextContent = outputText.value;
  language.value = nextLang;
  outputLangOverride.value = null;
  outputActionLabel.value = "";
  sourceInput.value = nextContent;
  runFormatNow();
}

function applyOutputToInput() {
  if (!outputText.value) return;
  if (outputLangOverride.value) {
    adoptConvertedOutput();
    return;
  }
  sourceInput.value = outputText.value;
  message.success("已将输出内容回填到输入区");
}

function loadExample() {
  sourceInput.value = FORMAT_EXAMPLES[language.value];
  mode.value = "pretty";
  runFormatNow();
  if (isMobile.value) showSidebar.value = false;
}

function readImportedFile(file: File) {
  const ext = file.name.split(".").pop()?.toLowerCase() || "";
  const extMap: Record<string, FormatLanguage> = {
    json: "json",
    xml: "xml",
    svg: "xml",
    html: "html",
    htm: "html",
    sql: "sql",
    css: "css",
    yaml: "yaml",
    yml: "yaml",
  };
  const reader = new FileReader();
  reader.onload = () => {
    const content = String(reader.result || "");
    if (extMap[ext]) language.value = extMap[ext];
    else {
      const detected = detectFormatLanguage(content);
      if (detected) language.value = detected;
    }
    sourceInput.value = content;
    runFormatNow();
    message.success(`已载入文件 ${file.name}`);
  };
  reader.readAsText(file);
}

function handleFileImport(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (file) readImportedFile(file);
}

function handleFileDrop(event: DragEvent) {
  const file = event.dataTransfer?.files?.[0];
  if (file) readImportedFile(file);
}

async function copyOutput() {
  if (!outputText.value) return;
  if (await writeClipboard(outputText.value)) {
    message.success("已复制到剪贴板");
  } else {
    message.error("复制失败");
  }
}

function downloadOutput() {
  if (!outputText.value) return;
  const targetLang = outputLangOverride.value || language.value;
  const meta = FORMAT_LANGUAGES.find((l) => l.id === targetLang) || currentLangMeta.value;
  const blob = new Blob([outputText.value], { type: `${meta.mime};charset=utf-8` });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = `formatted-${Date.now()}.${meta.ext}`;
  a.click();
  window.setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function confirmClearAll() {
  if (sourceInput.value.length > 200) {
    dialog.warning({
      title: "清空内容",
      content: `当前输入区包含 ${sourceInput.value.length} 个字符，确定要清空全部输入和输出吗？`,
      positiveText: "清空",
      negativeText: "取消",
      onPositiveClick: () => {
        clearAll();
      },
    });
    return;
  }
  clearAll();
}

function clearAll() {
  window.clearTimeout(formatDebounceTimer);
  formatDebounceTimer = 0;
  sourceInput.value = "";
  outputText.value = "";
  parseError.value = "";
  statsText.value = "";
  outputActionLabel.value = "";
  outputLangOverride.value = null;
}

function formatByteSize(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

let cleanupResizeListeners: (() => void) | null = null;

function startResize(event: PointerEvent) {
  const container = splitRef.value;
  if (!container) return;
  event.preventDefault();
  cleanupResizeListeners?.();
  resizing.value = true;
  const rect = container.getBoundingClientRect();
  const horizontal = splitLayout.value === "horizontal";
  const onMove = (e: PointerEvent) => {
    const pct = horizontal ? ((e.clientX - rect.left) / rect.width) * 100 : ((e.clientY - rect.top) / rect.height) * 100;
    splitRatio.value = Math.min(78, Math.max(22, pct));
  };
  const onUp = () => {
    resizing.value = false;
    window.removeEventListener("pointermove", onMove);
    window.removeEventListener("pointerup", onUp);
    window.removeEventListener("pointercancel", onUp);
    cleanupResizeListeners = null;
  };
  cleanupResizeListeners = onUp;
  window.addEventListener("pointermove", onMove);
  window.addEventListener("pointerup", onUp);
  window.addEventListener("pointercancel", onUp);
}

let mobileMql: MediaQueryList | null = null;
const onMobileChange = (e: MediaQueryListEvent) => {
  isMobile.value = e.matches;
  if (!e.matches) showSidebar.value = true;
};

function handleGlobalKeydown(e: KeyboardEvent) {
  const isMod = e.metaKey || e.ctrlKey;
  if (!isMod) return;
  if (e.key === "Enter") {
    if (document.querySelector(".n-modal-mask, .n-dialog, .cmdp-backdrop, .cmdp-modal")) return;
    e.preventDefault();
    runFormatNow();
  }
}

onMounted(() => {
  mobileMql = window.matchMedia("(max-width: 820px)");
  isMobile.value = mobileMql.matches;
  showSidebar.value = !mobileMql.matches;
  mobileMql.addEventListener("change", onMobileChange);
  window.addEventListener("keydown", handleGlobalKeydown);
});

onBeforeUnmount(() => {
  window.clearTimeout(formatDebounceTimer);
  cleanupResizeListeners?.();
  mobileMql?.removeEventListener("change", onMobileChange);
  window.removeEventListener("keydown", handleGlobalKeydown);
});
</script>

<style scoped>
/* Unified Workbench Shell (matches NetDebugTool & NetworkScanTool) */
.fmt-workspace {
  display: flex;
  width: 100%;
  height: 100dvh;
  overflow: hidden;
  background: #ffffff;
  color: #1e293b;
}

.fmt-mobile-backdrop {
  position: fixed;
  inset: 0;
  z-index: 35;
  background: rgba(15, 23, 42, 0.35);
}

/* Left Sidebar */
.fmt-sidebar {
  width: 272px;
  flex-shrink: 0;
  display: flex;
  flex-direction: column;
  height: 100%;
  background: #f8fafc;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  user-select: none;
}

.fmt-sidebar.is-drawer {
  position: fixed;
  top: 0;
  left: 0;
  bottom: 0;
  z-index: 40;
  width: min(84vw, 300px);
  box-shadow: 0 12px 36px rgba(15, 23, 42, 0.18);
}

.fmt-sidebar-top {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: calc(10px + env(safe-area-inset-top, 0px)) 12px 10px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
}

.fmt-home-logo {
  width: 32px;
  height: 32px;
  padding: 0;
  border: none;
  background: transparent;
  border-radius: 8px;
  overflow: hidden;
  cursor: pointer;
  flex-shrink: 0;
}

.fmt-home-logo img {
  width: 100%;
  height: 100%;
  display: block;
}

.fmt-brand-meta {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  line-height: 1.25;
}

.fmt-brand-title {
  font-size: 14px;
  font-weight: 700;
  color: #0f172a;
}

.fmt-brand-meta small {
  font-size: 11.5px;
  color: #64748b;
}

.fmt-collapse-btn,
.fmt-close-drawer {
  width: 28px;
  height: 28px;
  border: none;
  background: transparent;
  color: #64748b;
  border-radius: 6px;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  font-size: 18px;
}

.fmt-collapse-btn:hover,
.fmt-close-drawer:hover {
  background: rgba(15, 23, 42, 0.06);
  color: #0f172a;
}

.fmt-sidebar-scroll {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  padding: 10px 10px calc(16px + env(safe-area-inset-bottom, 0px));
  display: flex;
  flex-direction: column;
  gap: 16px;
}

.fmt-side-section {
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.fmt-side-heading {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 0 4px;
  font-size: 11.5px;
  font-weight: 700;
  color: #64748b;
  letter-spacing: 0.02em;
}

.fmt-side-link {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 11.5px;
  font-weight: 500;
  cursor: pointer;
  padding: 0 2px;
}

.fmt-side-link:disabled {
  opacity: 0.4;
  cursor: not-allowed;
}

.fmt-side-list {
  display: flex;
  flex-direction: column;
  gap: 2px;
}

.fmt-side-item {
  width: 100%;
  border: 1px solid transparent;
  background: transparent;
  border-radius: 7px;
  padding: 7px 9px;
  display: flex;
  align-items: center;
  gap: 8px;
  cursor: pointer;
  color: #334155;
  font-size: 13px;
}

.fmt-side-item:hover {
  background: rgba(15, 23, 42, 0.05);
}

.fmt-side-item.active {
  background: rgba(37, 99, 235, 0.1);
  border-color: rgba(37, 99, 235, 0.2);
  color: #1d4ed8;
  font-weight: 600;
}

.fmt-lang-badge {
  width: 38px;
  font-size: 10.5px;
  font-weight: 800;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  text-align: left;
  flex-shrink: 0;
}

.fmt-lang-label {
  flex: 1;
  text-align: left;
}

.fmt-lang-ext {
  font-size: 11px;
  color: #94a3b8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.fmt-action-grid {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 6px;
}

.fmt-tool-btn {
  height: 30px;
  padding: 0 8px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  white-space: nowrap;
}

.fmt-tool-btn:hover:not(:disabled) {
  background: #f1f5f9;
  border-color: rgba(48, 67, 86, 0.28);
}

.fmt-tool-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.fmt-tool-btn--accent {
  border-color: rgba(37, 99, 235, 0.3);
  color: #1d4ed8;
  background: #eff6ff;
}

.fmt-tool-btn--accent:hover:not(:disabled) {
  background: #dbeafe;
}

.fmt-options-card {
  display: flex;
  flex-direction: column;
  gap: 9px;
  padding: 9px 10px;
  border-radius: 8px;
  background: #ffffff;
  border: 1px solid rgba(48, 67, 86, 0.1);
}

.fmt-opt-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  font-size: 12px;
  color: #475569;
}

.fmt-side-select {
  width: 112px;
  height: 28px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  border-radius: 6px;
  padding: 0 7px;
  font-size: 12px;
  color: #0f172a;
  background: #ffffff;
  outline: none;
}

.fmt-opt-check {
  display: flex;
  align-items: center;
  gap: 7px;
  font-size: 12px;
  color: #334155;
  cursor: pointer;
}

.fmt-opt-check input {
  accent-color: #2563eb;
}

/* Main Area */
.fmt-main {
  flex: 1;
  min-width: 0;
  height: 100%;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.fmt-topbar {
  min-height: calc(44px + env(safe-area-inset-top, 0px));
  display: flex;
  align-items: center;
  gap: 8px;
  padding: env(safe-area-inset-top, 0px) 10px 0;
  background: #f1f5f9;
  border-bottom: 1px solid rgba(48, 67, 86, 0.14);
  flex-shrink: 0;
}

.fmt-top-icon-btn {
  width: 30px;
  height: 30px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  background: #ffffff;
  color: #475569;
  border-radius: 6px;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  flex-shrink: 0;
  text-decoration: none;
}

.fmt-top-icon-btn:hover {
  border-color: rgba(37, 99, 235, 0.35);
  color: #1d4ed8;
}

.fmt-mode-tabs {
  height: 100%;
  display: flex;
  align-items: flex-end;
  gap: 3px;
}

.fmt-mtab {
  height: 35px;
  padding: 0 14px;
  border-radius: 7px 7px 0 0;
  border: 1px solid transparent;
  border-bottom: none;
  background: rgba(255, 255, 255, 0.55);
  color: #64748b;
  font-size: 12.5px;
  font-weight: 500;
  cursor: pointer;
  white-space: nowrap;
}

.fmt-mtab.active {
  background: #ffffff;
  color: #0f172a;
  font-weight: 600;
  border-color: rgba(48, 67, 86, 0.14);
  position: relative;
}

.fmt-mtab.active::after {
  content: "";
  position: absolute;
  left: 0;
  right: 0;
  bottom: -1px;
  height: 2px;
  background: #ffffff;
}

.fmt-top-controls {
  margin-left: auto;
  display: flex;
  align-items: center;
  gap: 6px;
  overflow-x: auto;
}

.fmt-top-btn {
  height: 28px;
  padding: 0 10px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
  white-space: nowrap;
}

.fmt-top-btn:hover:not(:disabled) {
  background: #f8fafc;
}

.fmt-top-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.fmt-top-btn--primary {
  background: #2563eb;
  border-color: #2563eb;
  color: #ffffff;
}

.fmt-top-btn--primary:hover:not(:disabled) {
  background: #1d4ed8;
}

.fmt-top-btn--danger {
  color: #dc2626;
}

/* Status Strip */
.fmt-status-strip {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 7px 14px;
  background: #fafcfd;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
  flex-wrap: wrap;
  flex-shrink: 0;
}

.fmt-status-left,
.fmt-status-right {
  display: flex;
  align-items: center;
  gap: 10px;
  font-size: 12px;
  color: #64748b;
  flex-wrap: wrap;
}

.fmt-status-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #94a3b8;
}

.fmt-status-dot.is-ok {
  background: #16a34a;
}

.fmt-status-dot.is-err {
  background: #dc2626;
}

.fmt-status-text {
  color: #0f172a;
  font-size: 12.5px;
}

.fmt-lang-pill {
  font-size: 11px;
  font-weight: 700;
  padding: 1px 7px;
  border-radius: 4px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.fmt-meta-chip {
  color: #64748b;
}

.fmt-status-right strong {
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.fmt-delta {
  font-style: normal;
  margin-left: 4px;
  color: #2563eb;
  font-weight: 600;
}

.fmt-error-banner {
  padding: 7px 14px;
  background: #fef2f2;
  border-bottom: 1px solid #fecaca;
  color: #991b1b;
  font-size: 12.5px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-shrink: 0;
}

.fmt-repair-inline {
  border: 1px solid #fca5a5;
  background: #ffffff;
  color: #b91c1c;
  font-size: 12px;
  padding: 2px 10px;
  border-radius: 5px;
  cursor: pointer;
  flex-shrink: 0;
}

/* Split Editor Area */
.fmt-split-area {
  flex: 1;
  min-height: 0;
  display: flex;
  overflow: hidden;
}

.fmt-split-area.is-horizontal {
  flex-direction: row;
}

.fmt-split-area.is-vertical {
  flex-direction: column;
}

.fmt-split-area.is-stacked {
  flex-direction: column;
  overflow-y: auto;
  -webkit-overflow-scrolling: touch;
  padding-bottom: env(safe-area-inset-bottom, 0px);
}

.fmt-split-area.is-resizing {
  user-select: none;
}

.fmt-pane {
  min-width: 0;
  min-height: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
  padding: 8px 10px 10px;
}

.fmt-split-area.is-stacked .fmt-pane {
  flex: 0 0 auto;
  height: 46dvh;
  min-height: 260px;
}

.fmt-pane-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 0 2px 6px;
  flex-shrink: 0;
}

.fmt-pane-title {
  font-size: 12px;
  font-weight: 700;
  color: #475569;
}

.fmt-pane-title small {
  font-weight: 500;
  color: #2563eb;
  margin-left: 4px;
}

.fmt-pane-hint {
  font-size: 11.5px;
  color: #94a3b8;
}

.fmt-switch-lang-btn {
  border: none;
  background: #eff6ff;
  color: #1d4ed8;
  font-size: 11.5px;
  font-weight: 600;
  padding: 2px 8px;
  border-radius: 5px;
  cursor: pointer;
}

.fmt-switch-lang-btn:hover {
  background: #dbeafe;
}

.fmt-editor-wrap {
  flex: 1;
  min-height: 0;
}

.fmt-splitter {
  flex-shrink: 0;
  display: flex;
  align-items: center;
  justify-content: center;
  background: #f1f5f9;
  transition: background 0.15s;
}

.fmt-splitter:hover {
  background: rgba(37, 99, 235, 0.18);
}

.fmt-split-area.is-horizontal > .fmt-splitter {
  width: 7px;
  cursor: col-resize;
  border-left: 1px solid rgba(48, 67, 86, 0.12);
  border-right: 1px solid rgba(48, 67, 86, 0.12);
}

.fmt-split-area.is-vertical > .fmt-splitter {
  height: 7px;
  cursor: row-resize;
  border-top: 1px solid rgba(48, 67, 86, 0.12);
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.fmt-splitter-handle {
  border-radius: 999px;
  background: rgba(100, 116, 139, 0.4);
}

.fmt-split-area.is-horizontal > .fmt-splitter > .fmt-splitter-handle {
  width: 3px;
  height: 36px;
}

.fmt-split-area.is-vertical > .fmt-splitter > .fmt-splitter-handle {
  width: 36px;
  height: 3px;
}

@media (max-width: 760px) {
  .fmt-topbar {
    min-height: calc(48px + env(safe-area-inset-top, 0px));
    padding: calc(6px + env(safe-area-inset-top, 0px)) 8px 6px;
    flex-wrap: wrap;
    row-gap: 6px;
  }

  .fmt-top-icon-btn {
    width: 36px;
    height: 36px;
  }

  .fmt-mode-tabs {
    height: auto;
    align-items: center;
  }

  .fmt-mtab {
    height: 36px;
    padding: 0 12px;
    border-radius: 7px;
    border: 1px solid rgba(48, 67, 86, 0.14);
  }

  .fmt-mtab.active::after {
    display: none;
  }

  .fmt-top-controls {
    width: 100%;
    margin-left: 0;
    padding-bottom: 2px;
    scrollbar-width: none;
  }

  .fmt-top-controls::-webkit-scrollbar {
    display: none;
  }

  .fmt-top-btn {
    height: 36px;
    padding: 0 12px;
    font-size: 12.5px;
    flex-shrink: 0;
  }

  .fmt-status-strip {
    padding: 6px 10px;
    gap: 6px;
  }

  .fmt-pane {
    padding: 8px;
  }

  .fmt-split-area.is-stacked .fmt-pane {
    height: 44dvh;
    min-height: 220px;
  }

  .fmt-pane-hint {
    display: none;
  }
}

@media (max-width: 640px) {
  .fmt-side-item {
    min-height: 40px;
    padding: 8px 10px;
  }

  .fmt-tool-btn {
    height: 36px;
    font-size: 12.5px;
  }

  .fmt-close-drawer {
    width: 36px;
    height: 36px;
  }

  .fmt-split-area.is-stacked .fmt-pane {
    height: 42dvh;
    min-height: 200px;
  }
}
</style>
