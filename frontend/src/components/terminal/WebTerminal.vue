<template>
  <div
    class="web-terminal__root"
    :style="{ backgroundColor: effectiveTheme.background, '--terminal-gutter-foreground': effectiveTheme.foreground }"
  >
    <div
      v-if="gutterVisible"
      ref="gutterElement"
      class="web-terminal__gutter"
      :style="{ fontFamily: props.fontFamily, fontSize: `${props.fontSize}px` }"
      :aria-hidden="props.showLineNumbers ? undefined : 'true'"
      :aria-label="props.showLineNumbers ? '终端行号' : undefined"
    >
      <div class="web-terminal__gutter-rows" :style="{ transform: `translateY(${gutterOffsetTop}px)` }">
        <div
          v-for="row in gutterRows"
          :key="row.key"
          class="web-terminal__gutter-row"
          :class="{
            'web-terminal__gutter-row--wrapped': row.wrapped,
            'web-terminal__gutter-row--selected': isGutterLineSelected(row.number),
          }"
          :style="{ height: `${gutterRowHeight}px`, lineHeight: `${gutterRowHeight}px` }"
        >
          <button
            v-if="props.showLineNumbers && row.visible"
            class="web-terminal__line-number"
            type="button"
            :aria-label="`选择第 ${row.number} 行`"
            :title="`选择第 ${row.number} 行；拖动或 Shift+单击选择多行`"
            @pointerdown="beginGutterLineSelection($event, row.number)"
            @keydown.enter.prevent="selectGutterLineFromKeyboard($event, row.number)"
            @keydown.space.prevent="selectGutterLineFromKeyboard($event, row.number)"
          >{{ row.number }}</button>
          <span v-else-if="props.showLineNumbers" class="web-terminal__line-number" />
          <span v-if="props.showLineTimestamps" class="web-terminal__line-time">{{ row.visible ? row.timestamp : "" }}</span>
        </div>
      </div>
    </div>
    <div ref="mountElement" class="web-terminal__mount" />
    <div
      v-if="gotoLineOpen"
      class="web-terminal__goto-line-backdrop"
      @pointerdown.self="closeGotoLine"
    >
      <form class="web-terminal__goto-line" role="dialog" aria-label="跳转或选择指定行" @submit.prevent="submitGotoLine">
        <label :for="gotoLineInputId">跳转或选择行</label>
        <input
          :id="gotoLineInputId"
          ref="gotoLineInput"
          v-model="gotoLineValue"
          type="text"
          inputmode="text"
          autocomplete="off"
          placeholder="例如 120 或 120-180"
          @input="gotoLineError = ''"
          @keydown.esc.prevent.stop="closeGotoLine"
        />
        <span class="web-terminal__goto-line-range">共 {{ gotoLineMax }} 行</span>
        <span v-if="gotoLineError" class="web-terminal__goto-line-error">{{ gotoLineError }}</span>
        <div class="web-terminal__goto-line-actions">
          <button type="button" @click="closeGotoLine">取消</button>
          <button type="button" @click="selectAndCopyGotoLine">选择并复制</button>
          <button type="submit" class="primary">跳转/选择</button>
        </div>
      </form>
    </div>
    <div
      v-if="mobileSelectionToolbar"
      class="web-terminal__selection-toolbar"
      :style="{ left: `${mobileSelectionToolbar.left}px`, top: `${mobileSelectionToolbar.top}px` }"
      role="toolbar"
      aria-label="终端文本选择"
      @pointerdown.stop
      @touchstart.stop
    >
      <button type="button" @click="copyMobileSelection">{{ mobileCopyLabel }}</button>
      <button v-if="props.aiEnabled" type="button" class="web-terminal__selection-ai" @click="askAiFromMobileSelection">问 AI</button>
      <button type="button" @click="clearMobileSelection">取消</button>
    </div>
    <div
      v-if="showDesktopSelectionAi"
      class="web-terminal__selection-ai-pill"
      role="toolbar"
      aria-label="选中文本 AI 快捷操作"
      @pointerdown.stop
      @mousedown.prevent
    >
      <span class="web-terminal__selection-ai-count">✨ {{ selectedLineCount }} 行</span>
      <button
        v-for="action in selectionAiActions"
        :key="action.label"
        type="button"
        @click="triggerDesktopSelectionAi(action.prompt)"
      >
        {{ action.label }}
      </button>
      <button type="button" class="web-terminal__selection-ai-dismiss" title="隐藏" aria-label="隐藏" @click="selectionAiDismissed = true">×</button>
    </div>
  </div>
</template>

<script setup lang="ts">
import "@xterm/xterm/css/xterm.css";
import { FitAddon } from "@xterm/addon-fit";
import { WebLinksAddon } from "@xterm/addon-web-links";
import { WebglAddon } from "@xterm/addon-webgl";
import { Terminal, type ITheme } from "@xterm/xterm";
import { computed, nextTick, onBeforeUnmount, onMounted, ref, useId, watch } from "vue";
import { translateText } from "@/i18n";
import type {
  TerminalRenderer,
  WebTerminalHandle,
  WebTerminalReadyEvent,
  WebTerminalResizeEvent,
  WebTerminalSearchResult,
} from "./WebTerminal.types";
import { useTerminalGutter } from "./useTerminalGutter";
import { useTerminalSearch } from "./useTerminalSearch";
import { useTerminalTouch } from "./useTerminalTouch";

const props = withDefaults(defineProps<{
  scrollback?: number;
  fontSize?: number;
  lineHeight?: number;
  letterSpacing?: number;
  fontFamily?: string;
  restoreBuffer?: string;
  background?: string;
  foreground?: string;
  cursor?: string;
  selectionBackground?: string;
  theme?: ITheme;
  searchHighlightLimit?: number;
  autofocus?: boolean;
  enableWebgl?: boolean;
  showLineNumbers?: boolean;
  showLineTimestamps?: boolean;
  copyOnSelect?: boolean;
  visible?: boolean;
  aiEnabled?: boolean;
  aiMode?: "ssh" | "serial";
}>(), {
  scrollback: 50000,
  fontSize: 13,
  lineHeight: 1,
  letterSpacing: 0,
  fontFamily: '"DejaVu Sans Mono", "Courier New", Courier, monospace',
  restoreBuffer: "",
  background: "#101418",
  foreground: "#d8dee9",
  cursor: "#8fbcbb",
  selectionBackground: "#b34713",
  searchHighlightLimit: 1000,
  autofocus: true,
  enableWebgl: true,
  showLineNumbers: false,
  showLineTimestamps: false,
  copyOnSelect: false,
  visible: true,
  aiEnabled: false,
  aiMode: "ssh",
});

const emit = defineEmits<{
  ready: [event: WebTerminalReadyEvent];
  data: [data: string];
  resize: [event: WebTerminalResizeEvent];
  renderer: [renderer: TerminalRenderer];
  searchResults: [event: WebTerminalSearchResult];
  userSelectionStart: [];
  copyError: [];
  askAi: [payload: { selection: string; prompt?: string }];
}>();

const mountElement = ref<HTMLElement>();
const gutterElement = ref<HTMLElement>();
const gotoLineInputId = useId();

const effectiveTheme = computed<ITheme>(() => {
  const theme = props.theme ?? {
    background: props.background,
    foreground: props.foreground,
    cursor: props.cursor,
    cursorAccent: props.background,
    selectionBackground: props.selectionBackground,
    selectionForeground: "#ffffff",
  };
  return {
    ...theme,
    selectionInactiveBackground: theme.selectionInactiveBackground ?? theme.selectionBackground,
  };
});

let terminal: Terminal | undefined;
let fitAddon: FitAddon | undefined;
let webglAddon: WebglAddon | undefined;
let webglContextLost = false;
let resizeObserver: ResizeObserver | undefined;
let fitFrame = 0;
let fitStabilizeFrame = 0;
let appearanceFrame = 0;
let reportedColumns = 0;
let reportedRows = 0;
let outputActivityCount = 0;
let lastOutputAt = 0;

// xterm counts wrapped screen rows, so preserve text capacity across narrow viewports.
const scrollbackReferenceColumns = 120;

function getTerminal() {
  return terminal;
}

function getElement() {
  return mountElement.value;
}

function focus() {
  if (document.hasFocus()) terminal?.focus();
}

let clearLineSelectionHook: (resetAnchor: boolean) => void = () => {};

const terminalSearch = useTerminalSearch({
  getTerminal,
  effectiveTheme,
  getSearchHighlightLimit: () => props.searchHighlightLimit,
  isVisible: () => props.visible,
  onSearchResults: (event) => emit("searchResults", event),
  onUserSelectionStart: () => emit("userSelectionStart"),
  onClearLineSelection: (resetAnchor) => clearLineSelectionHook(resetAnchor),
});

const terminalTouch = useTerminalTouch({
  getTerminal,
  mountElement,
  beginUserSelection: terminalSearch.beginUserSelection,
  finishUserSelection: terminalSearch.finishUserSelection,
  allowSearchSelection: terminalSearch.allowSearchSelection,
  captureUserSelection: terminalSearch.captureUserSelection,
  setUserSelectionEventActive: terminalSearch.setUserSelectionEventActive,
  isUserSelectionPointerActive: terminalSearch.isUserSelectionPointerActive,
});

const terminalGutter = useTerminalGutter({
  getTerminal,
  mountElement,
  gutterElement,
  getShowLineNumbers: () => props.showLineNumbers,
  getShowLineTimestamps: () => props.showLineTimestamps,
  getCopyOnSelect: () => props.copyOnSelect,
  getFontSize: () => props.fontSize,
  getLineHeight: () => props.lineHeight,
  isVisible: () => props.visible,
  beginUserSelection: terminalSearch.beginUserSelection,
  finishUserSelection: terminalSearch.finishUserSelection,
  captureUserSelection: terminalSearch.captureUserSelection,
  setUserSelectionEventActive: terminalSearch.setUserSelectionEventActive,
  hideMobileSelectionToolbar: terminalTouch.hideMobileSelectionToolbar,
  showMobileSelectionToolbarAt: terminalTouch.showMobileSelectionToolbarAt,
  focusTerminal: focus,
  onCopyError: () => emit("copyError"),
});

clearLineSelectionHook = terminalGutter.clearLineSelection;

const {
  gutterVisible,
  gutterRows,
  gutterOffsetTop,
  gutterRowHeight,
  gotoLineOpen,
  gotoLineValue,
  gotoLineMax,
  gotoLineError,
  gotoLineInput,
  isGutterLineSelected,
  beginGutterLineSelection,
  selectGutterLineFromKeyboard,
  openGotoLine,
  closeGotoLine,
  submitGotoLine,
  selectAndCopyGotoLine,
} = terminalGutter;

const {
  mobileSelectionToolbar,
  mobileCopyLabel,
  clearMobileSelection,
  copyMobileSelection,
} = terminalTouch;

const selectedText = ref("");
const selectionAiDismissed = ref(false);

const selectedLineCount = computed(() => {
  if (!selectedText.value) return 0;
  return selectedText.value.split(/\r?\n/).length;
});

const showDesktopSelectionAi = computed(
  () => props.aiEnabled && selectedText.value.length > 0 && !mobileSelectionToolbar.value && !selectionAiDismissed.value,
);

const selectionAiActions = computed(() =>
  props.aiMode === "serial"
    ? [
        { label: "分析日志", prompt: "请分析我选中的串口日志内容，指出关键状态或异常原因。" },
        { label: "解析 HEX", prompt: "请解析我选中的十六进制报文，拆分字段并验证校验和。" },
        { label: "问 AI", prompt: undefined },
      ]
    : [
        { label: "解释", prompt: "请用简洁的语言解释我选中的终端内容。" },
        { label: "诊断报错", prompt: "请诊断我选中的报错或日志输出，给出根因和修复命令。" },
        { label: "问 AI", prompt: undefined },
      ],
);

function syncSelectedText() {
  const next = (terminal?.getSelection() ?? "").trim();
  if (next !== selectedText.value) {
    selectedText.value = next;
    selectionAiDismissed.value = false;
  }
}

function triggerDesktopSelectionAi(prompt?: string) {
  const selection = (terminal?.getSelection() ?? selectedText.value).trim();
  if (!selection) return;
  selectionAiDismissed.value = true;
  emit("askAi", { selection, prompt });
}

function askAiFromMobileSelection() {
  const selection = (terminal?.getSelection() ?? "").trim();
  if (!selection) return;
  emit("askAi", { selection });
  clearMobileSelection();
}

function scrollbackForColumns(columns: number) {
  const safeColumns = Math.max(20, Math.trunc(columns));
  const multiplier = Math.min(3, Math.max(1, scrollbackReferenceColumns / safeColumns));
  return Math.min(500000, Math.ceil(props.scrollback * multiplier));
}

function preserveScrollbackForColumns(columns: number) {
  if (!terminal) return;
  const requiredScrollback = scrollbackForColumns(columns);
  if ((terminal.options.scrollback ?? 0) < requiredScrollback) {
    terminal.options.scrollback = requiredScrollback;
  }
}

function reportSize() {
  if (!terminal) return;
  if (terminal.cols === reportedColumns && terminal.rows === reportedRows) return;
  reportedColumns = terminal.cols;
  reportedRows = terminal.rows;
  emit("resize", { columns: terminal.cols, rows: terminal.rows });
}

function fitNow() {
  if (!terminal || !fitAddon) return;
  const proposedColumns = fitAddon.proposeDimensions()?.cols;
  if (proposedColumns) preserveScrollbackForColumns(proposedColumns);
  fitAddon.fit();
  preserveScrollbackForColumns(terminal.cols);
  reportSize();
  terminalGutter.scheduleGutterUpdate();
}

function fit() {
  if (fitFrame) return;
  fitFrame = window.requestAnimationFrame(() => {
    fitFrame = 0;
    fitNow();
    window.cancelAnimationFrame(fitStabilizeFrame);
    fitStabilizeFrame = window.requestAnimationFrame(() => {
      fitNow();
      terminal?.refresh(0, Math.max(0, terminal.rows - 1));
    });
  });
}

function write(data: string | Uint8Array, callback?: () => void) {
  if (!terminal) {
    callback?.();
    return;
  }
  terminal.write(typeof data === "string" ? translateText(data) : data, callback);
}

function writeln(data: string) {
  terminal?.writeln(translateText(data));
}

function clear() {
  if (!terminal) return;
  terminal.clear();
  terminalGutter.clearLineTimestamps();
  if (props.showLineTimestamps) terminalGutter.addLineTimestamp(terminal);
  terminalGutter.scheduleGutterUpdate();
}

function attachWebglRenderer() {
  if (!terminal || !props.enableWebgl || !props.visible || webglContextLost) {
    detachWebglRenderer();
    return;
  }
  if (webglAddon) return;
  try {
    const addon = new WebglAddon();
    addon.onContextLoss(() => {
      webglContextLost = true;
      addon.dispose();
      if (webglAddon === addon) webglAddon = undefined;
      emit("renderer", "canvas");
    });
    terminal.loadAddon(addon);
    webglAddon = addon;
    emit("renderer", "webgl");
  } catch {
    webglAddon = undefined;
    emit("renderer", "canvas");
  }
}

function detachWebglRenderer() {
  if (webglAddon) {
    try {
      webglAddon.dispose();
    } catch {
      // Ignore disposal errors when switching visibility or unmounting.
    }
    webglAddon = undefined;
  }
  emit("renderer", "canvas");
}

function setAppearance(options: { fontFamily?: string; fontSize?: number; lineHeight?: number; letterSpacing?: number; theme?: ITheme }) {
  if (!terminal) return;
  if (options.fontFamily !== undefined) terminal.options.fontFamily = options.fontFamily;
  if (options.fontSize !== undefined) terminal.options.fontSize = options.fontSize;
  if (options.lineHeight !== undefined) terminal.options.lineHeight = options.lineHeight;
  if (options.letterSpacing !== undefined) terminal.options.letterSpacing = options.letterSpacing;
  if (options.theme !== undefined) {
    terminal.options.theme = {
      ...options.theme,
      selectionInactiveBackground: options.theme.selectionInactiveBackground ?? options.theme.selectionBackground,
    };
  }
  window.cancelAnimationFrame(appearanceFrame);
  appearanceFrame = window.requestAnimationFrame(() => {
    terminal?.refresh(0, Math.max(0, terminal.rows - 1));
    fit();
  });
}

function getBufferText() {
  const instance = terminal;
  if (!instance) return "";
  const buffer = instance.buffer.normal;
  const cursorLine = Math.max(0, buffer.baseY + buffer.cursorY);
  let lastLine = Math.min(buffer.length - 1, cursorLine);
  for (let row = buffer.length - 1; row > lastLine; row -= 1) {
    const line = buffer.getLine(row);
    if (line?.isWrapped || line?.translateToString(true)) {
      lastLine = row;
      break;
    }
  }

  let result = "";
  for (let row = 0; row <= lastLine; row += 1) {
    const line = buffer.getLine(row);
    if (!line) continue;
    const nextLine = row < lastLine ? buffer.getLine(row + 1) : undefined;
    const nextWraps = nextLine?.isWrapped === true;
    let value = line.translateToString(!nextWraps);
    const lastCell = line.getCell(line.length - 1);
    if (nextWraps && lastCell?.getCode() === 0 && lastCell.getWidth() === 1 && nextLine?.getCell(0)?.getWidth() === 2) {
      value = value.slice(0, -1);
    }
    result += value;
    if (row < lastLine && !nextWraps) result += "\n";
  }
  return result.replace(/\n+$/u, "");
}

function getOutputActivity() {
  return { count: outputActivityCount, lastAt: lastOutputAt };
}

const terminalHandle: WebTerminalHandle = {
  write,
  writeln,
  clear,
  fit,
  focus,
  search: terminalSearch.search,
  jumpToSearchIndex: terminalSearch.jumpToSearchIndex,
  openGotoLine,
  getBufferText,
  getOutputActivity,
  clearSearch: terminalSearch.clearSearch,
  setAppearance,
  getTerminal,
  getElement,
};

onMounted(() => {
  const element = mountElement.value;
  if (!element) return;
  terminal = new Terminal({
    cursorBlink: true,
    fontFamily: props.fontFamily,
    fontSize: props.fontSize,
    lineHeight: props.lineHeight,
    letterSpacing: props.letterSpacing,
    scrollback: props.scrollback,
    scrollOnUserInput: true,
    allowProposedApi: true,
    theme: effectiveTheme.value,
  });
  fitAddon = new FitAddon();
  terminal.loadAddon(fitAddon);
  terminal.loadAddon(new WebLinksAddon());
  terminalSearch.attachToTerminal(terminal);
  terminal.open(element);
  if (props.showLineTimestamps) terminalGutter.addLineTimestamp(terminal);

  terminal.onSelectionChange(() => {
    terminalSearch.preserveUserSelection(terminal!);
    terminalGutter.updateSelectedLineRange(terminal!);
    syncSelectedText();
  });
  terminal.onLineFeed(() => {
    terminalGutter.addLineTimestamp(terminal);
    terminalGutter.scheduleGutterUpdate();
  });
  terminal.onRender(terminalGutter.scheduleGutterUpdate);
  terminal.onScroll(() => {
    terminalGutter.scheduleGutterUpdate();
    terminalSearch.onScroll();
  });
  terminal.onResize(() => {
    terminalSearch.clearProtectedSelection();
    terminalGutter.markTimestampOrderDirty();
    terminalGutter.scheduleGutterUpdate();
  });
  terminal.buffer.onBufferChange(() => {
    terminalGutter.clearLineTimestamps(["alternate"]);
    terminalGutter.addLineTimestamp(terminal);
    terminalGutter.scheduleGutterUpdate();
  });
  attachWebglRenderer();
  if (props.restoreBuffer) terminal.write(props.restoreBuffer);
  terminal.onData((data) => emit("data", data));
  terminal.onWriteParsed(() => {
    outputActivityCount += 1;
    lastOutputAt = Date.now();
    terminalSearch.onWriteParsed();
  });
  terminalTouch.attach(element, terminal);
  resizeObserver = new ResizeObserver(fit);
  resizeObserver.observe(element);
  fit();
  if (props.autofocus && document.hasFocus()) terminal.focus();
  emit("ready", { terminal, element, handle: terminalHandle });
});

watch(() => props.showLineTimestamps, async (enabled) => {
  if (terminal) {
    if (enabled) terminalGutter.addLineTimestamp(terminal);
    else terminalGutter.clearLineTimestamps();
  }
  if (!gutterVisible.value) gutterRows.value = [];
  await nextTick();
  fit();
  terminalGutter.scheduleGutterUpdate();
});

watch(effectiveTheme, (theme) => setAppearance({ theme }));

watch(() => props.showLineNumbers, async () => {
  if (!props.showLineNumbers) gotoLineOpen.value = false;
  if (!gutterVisible.value) gutterRows.value = [];
  await nextTick();
  fit();
  terminalGutter.scheduleGutterUpdate();
});

watch(() => props.enableWebgl, () => {
  attachWebglRenderer();
});

watch(() => props.visible, async (visible) => {
  terminalSearch.onVisibilityChange(visible);
  if (!visible) {
    detachWebglRenderer();
    return;
  }
  await nextTick();
  attachWebglRenderer();
  fitNow();
  terminal?.refresh(0, Math.max(0, terminal.rows - 1));
  terminalGutter.scheduleGutterUpdate();
});

onBeforeUnmount(() => {
  window.cancelAnimationFrame(fitFrame);
  window.cancelAnimationFrame(fitStabilizeFrame);
  window.cancelAnimationFrame(appearanceFrame);
  resizeObserver?.disconnect();
  terminalSearch.dispose();
  terminalTouch.dispose();
  terminalGutter.dispose();
  webglAddon?.dispose();
  terminal?.dispose();
  terminal = undefined;
});

defineExpose(terminalHandle);
</script>

<style scoped>
.web-terminal__root {
  position: relative;
  display: flex;
  width: 100%;
  height: 100%;
  min-width: 0;
  min-height: 0;
  overflow: hidden;
}
.web-terminal__gutter {
  box-sizing: border-box;
  flex: 0 0 auto;
  height: 100%;
  padding: 0 6px;
  overflow: hidden;
  color: var(--terminal-gutter-foreground, #d8dee9);
  background: rgba(0, 0, 0, 0.12);
  border-right: 1px solid rgba(132, 151, 164, 0.18);
  font-variant-numeric: tabular-nums;
  white-space: nowrap;
  user-select: none;
}
.web-terminal__gutter-rows { will-change: transform; }
.web-terminal__gutter-row {
  display: flex;
  align-items: center;
  gap: 1ch;
  overflow: hidden;
}
.web-terminal__gutter-row--wrapped { font-style: italic; }
.web-terminal__gutter-row--selected { background: color-mix(in srgb, var(--terminal-gutter-foreground, #d8dee9) 22%, transparent); }
.web-terminal__line-number {
  box-sizing: content-box;
  width: 6ch;
  height: 100%;
  padding: 0;
  display: inline-block;
  color: inherit;
  background: transparent;
  border: 0;
  font: inherit;
  line-height: inherit;
  text-align: right;
  cursor: default;
  touch-action: none;
}
.web-terminal__line-number:focus-visible { color: #ffffff; outline: 1px solid #8fc8c4; outline-offset: -1px; }
.web-terminal__line-time { display: inline-block; width: 8ch; text-align: left; }
.web-terminal__mount { flex: 1 1 auto; width: 0; height: 100%; min-width: 0; min-height: 0; }
.web-terminal__mount :deep(.xterm) {
  box-sizing: border-box;
  height: 100%;
  padding: 4px 5px 5px;
  background-color: inherit;
}
.web-terminal__mount :deep(.xterm) { touch-action: pan-y; }
.web-terminal__mount :deep(.xterm-viewport) {
  background-color: inherit !important;
  overflow-y: auto !important;
  overscroll-behavior-y: contain;
  touch-action: pan-y;
  -webkit-overflow-scrolling: touch;
}
.web-terminal__goto-line-backdrop {
  position: absolute;
  z-index: 10;
  inset: 0;
  display: grid;
  place-items: start center;
  padding-top: min(18%, 96px);
  background: rgba(5, 10, 14, 0.32);
}
.web-terminal__goto-line {
  box-sizing: border-box;
  width: min(390px, calc(100% - 28px));
  padding: 16px;
  display: grid;
  grid-template-columns: 1fr auto;
  gap: 8px 12px;
  color: #dce7ec;
  background: rgba(31, 42, 50, 0.98);
  border: 1px solid #526773;
  border-radius: 9px;
  box-shadow: 0 12px 36px rgba(0, 0, 0, 0.48);
}
.web-terminal__goto-line label { grid-column: 1 / -1; font-size: 14px; font-weight: 700; }
.web-terminal__goto-line input {
  box-sizing: border-box;
  min-width: 0;
  height: 34px;
  padding: 0 9px;
  color: #ecf5f7;
  background: #111a20;
  border: 1px solid #607783;
  border-radius: 5px;
  font: 13px/1 monospace;
  outline: none;
}
.web-terminal__goto-line input:focus { border-color: #8fc8c4; box-shadow: 0 0 0 2px rgba(143, 200, 196, 0.2); }
.web-terminal__goto-line-range { align-self: center; color: #9aadb7; font-size: 12px; white-space: nowrap; }
.web-terminal__goto-line-error { grid-column: 1 / -1; color: #ffad9f; font-size: 12px; }
.web-terminal__goto-line-actions { grid-column: 1 / -1; display: flex; justify-content: flex-end; gap: 8px; }
.web-terminal__goto-line button {
  min-width: 58px;
  height: 30px;
  color: #d9e3e7;
  background: #344650;
  border: 1px solid #536873;
  border-radius: 5px;
  cursor: pointer;
}
.web-terminal__goto-line button.primary { color: #102027; background: #91c5c1; border-color: #91c5c1; font-weight: 700; }
.web-terminal__selection-toolbar {
  position: absolute;
  z-index: 8;
  display: flex;
  gap: 1px;
  overflow: hidden;
  transform: translateX(-50%);
  border: 1px solid rgba(255, 255, 255, 0.16);
  border-radius: 9px;
  background: rgba(32, 38, 44, 0.96);
  box-shadow: 0 6px 20px rgba(0, 0, 0, 0.36);
  backdrop-filter: blur(10px);
}
.web-terminal__selection-toolbar button {
  min-width: 58px;
  height: 36px;
  padding: 0 12px;
  border: 0;
  color: #f4f6f8;
  background: transparent;
  font: 500 13px/1 system-ui, sans-serif;
}
.web-terminal__selection-toolbar button + button { border-left: 1px solid rgba(255, 255, 255, 0.12); }
.web-terminal__selection-toolbar button:hover,
.web-terminal__selection-toolbar button:focus { color: #ffffff; background: rgba(255, 255, 255, 0.14); outline: none; }
.web-terminal__selection-toolbar button:focus-visible { box-shadow: inset 0 0 0 2px #9bc7c4; }
.web-terminal__selection-toolbar button:active { color: #ffffff; background: rgba(255, 255, 255, 0.22); }
.web-terminal__selection-toolbar .web-terminal__selection-ai { color: #a7e4df; font-weight: 600; }
.web-terminal__selection-ai-pill {
  position: absolute;
  z-index: 9;
  right: 12px;
  bottom: 10px;
  max-width: calc(100% - 24px);
  display: inline-flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 2px;
  padding: 3px 4px 3px 8px;
  border-radius: 12px;
  border: 1px solid rgba(143, 191, 188, 0.45);
  background: rgba(20, 31, 38, 0.94);
  box-shadow: 0 6px 20px rgba(0, 0, 0, 0.42);
  backdrop-filter: blur(8px);
}
.web-terminal__selection-ai-count {
  padding-right: 4px;
  color: #a9dfdb;
  font: 600 11px/1 system-ui, sans-serif;
  white-space: nowrap;
}
.web-terminal__selection-ai-pill button {
  height: 24px;
  padding: 0 8px;
  border: 0;
  border-radius: 999px;
  background: transparent;
  color: #e2edf2;
  font: 500 11.5px/1 system-ui, sans-serif;
  cursor: pointer;
  white-space: nowrap;
}
.web-terminal__selection-ai-pill button:hover {
  background: rgba(143, 191, 188, 0.22);
  color: #ffffff;
}
.web-terminal__selection-ai-pill .web-terminal__selection-ai-dismiss {
  width: 22px;
  padding: 0;
  color: #8ea3b0;
  font-size: 14px;
}
.web-terminal__selection-ai-pill .web-terminal__selection-ai-dismiss:hover {
  color: #ffffff;
}

@media (max-width: 760px), (pointer: coarse) {
  .web-terminal__mount :deep(.xterm),
  .web-terminal__mount :deep(.xterm-viewport),
  .web-terminal__mount :deep(.xterm-screen) {
    touch-action: none;
    -webkit-touch-callout: none;
  }

  .web-terminal__goto-line input {
    font-size: 16px;
  }
}
</style>
