import type { IMarker, Terminal } from "@xterm/xterm";
import { computed, nextTick, ref, type Ref } from "vue";
import { writeClipboard } from "@/utils/clipboard";

export type TerminalBufferType = "normal" | "alternate";

interface LineTimestamp {
  marker: IMarker;
  value: string;
}

export interface GutterRowItem {
  key: string;
  number: number;
  timestamp: string;
  wrapped: boolean;
  visible: boolean;
}

export interface UseTerminalGutterOptions {
  getTerminal: () => Terminal | undefined;
  mountElement: Ref<HTMLElement | undefined>;
  gutterElement: Ref<HTMLElement | undefined>;
  getShowLineNumbers: () => boolean;
  getShowLineTimestamps: () => boolean;
  getCopyOnSelect: () => boolean;
  getFontSize: () => number;
  getLineHeight: () => number;
  isVisible: () => boolean;
  beginUserSelection: (instance: Terminal, resetLineAnchor?: boolean) => void;
  finishUserSelection: () => void;
  captureUserSelection: (instance: Terminal) => void;
  setUserSelectionEventActive: (active: boolean) => void;
  hideMobileSelectionToolbar: () => void;
  showMobileSelectionToolbarAt: (clientX: number, clientY: number) => void;
  focusTerminal: () => void;
  onCopyError: () => void;
}

function formatLineTimestamp(value = new Date()) {
  const pad = (part: number) => String(part).padStart(2, "0");
  return `${pad(value.getHours())}:${pad(value.getMinutes())}:${pad(value.getSeconds())}`;
}

export function useTerminalGutter(options: UseTerminalGutterOptions) {
  const gutterVisible = computed(() => options.getShowLineNumbers() || options.getShowLineTimestamps());
  const gutterRows = ref<GutterRowItem[]>([]);
  const gutterOffsetTop = ref(0);
  const gutterRowHeight = ref(0);
  const selectedLineStart = ref<number>();
  const selectedLineEnd = ref<number>();
  const gotoLineOpen = ref(false);
  const gotoLineValue = ref("");
  const gotoLineMax = ref(1);
  const gotoLineError = ref("");
  const gotoLineInput = ref<HTMLInputElement>();

  let gutterFrame = 0;
  let lineSelectionMode = false;
  let lineSelectionAnchor: number | undefined;
  let gutterSelectionAnchor: number | undefined;
  let gutterSelectionPointerId: number | undefined;
  let gutterSelectionPointerType = "";

  const lineTimestamps: Record<TerminalBufferType, LineTimestamp[]> = { normal: [], alternate: [] };
  const timestampOrderDirty: Record<TerminalBufferType, boolean> = { normal: false, alternate: false };

  function addLineTimestamp(instance = options.getTerminal()) {
    if (!instance || !options.getShowLineTimestamps()) return;
    const type = instance.buffer.active.type as TerminalBufferType;
    const entries = lineTimestamps[type];
    while (entries.length > 0 && entries[entries.length - 1].marker.isDisposed) entries.pop();
    const previous = entries[entries.length - 1];
    const targetLine = instance.buffer.active.baseY + instance.buffer.active.cursorY;
    const formatted = formatLineTimestamp();

    if (previous && !previous.marker.isDisposed) {
      const prevLine = previous.marker.line;
      if (prevLine === targetLine) {
        previous.value = formatted;
        return;
      }
      // Common streaming case: monotonic line growth -> O(1) append without scanning.
      if (targetLine > prevLine && !timestampOrderDirty[type]) {
        const marker = instance.registerMarker(0);
        if (marker.line < prevLine) timestampOrderDirty[type] = true;
        entries.push({ marker, value: formatted });
        return;
      }
      // Cursor moved upward on a sorted list -> O(log N) binary search.
      if (!timestampOrderDirty[type]) {
        let low = 0;
        let high = entries.length - 1;
        while (low <= high) {
          const mid = (low + high) >> 1;
          const candidate = entries[mid];
          if (candidate.marker.isDisposed || candidate.marker.line < 0) {
            timestampOrderDirty[type] = true;
            break;
          }
          if (candidate.marker.line === targetLine) {
            candidate.value = formatted;
            return;
          }
          if (candidate.marker.line < targetLine) low = mid + 1;
          else high = mid - 1;
        }
      }
    }

    const marker = instance.registerMarker(0);
    if (previous && !previous.marker.isDisposed && marker.line < previous.marker.line) {
      timestampOrderDirty[type] = true;
    }
    entries.push({ marker, value: formatted });
  }

  function clearLineTimestamps(types: readonly TerminalBufferType[] = ["normal", "alternate"]) {
    for (const type of types) {
      lineTimestamps[type].forEach(({ marker }) => marker.dispose());
      lineTimestamps[type] = [];
      timestampOrderDirty[type] = false;
    }
  }

  function markTimestampOrderDirty() {
    timestampOrderDirty.normal = true;
    timestampOrderDirty.alternate = true;
  }

  function activeLineTimestamps(type: TerminalBufferType) {
    const entries = lineTimestamps[type];
    let disposedHead = 0;
    while (disposedHead < entries.length && entries[disposedHead].marker.isDisposed) {
      disposedHead += 1;
    }
    if (disposedHead > 0) entries.splice(0, disposedHead);
    if (timestampOrderDirty[type]) {
      const valid = entries
        .filter(({ marker }) => !marker.isDisposed && marker.line >= 0)
        .sort((left, right) => left.marker.line - right.marker.line);
      const deduped: LineTimestamp[] = [];
      for (const item of valid) {
        const last = deduped[deduped.length - 1];
        if (last && last.marker.line === item.marker.line) {
          last.marker.dispose();
          deduped[deduped.length - 1] = item;
        } else {
          deduped.push(item);
        }
      }
      lineTimestamps[type] = deduped;
      timestampOrderDirty[type] = false;
    }
    return lineTimestamps[type];
  }

  function timestampForBufferRow(entries: LineTimestamp[], row: number, wrapped: boolean, type: TerminalBufferType) {
    let low = 0;
    let high = entries.length - 1;
    let found: LineTimestamp | undefined;
    while (low <= high) {
      const middle = (low + high) >> 1;
      const candidate = entries[middle];
      if (candidate.marker.isDisposed || candidate.marker.line < 0) {
        timestampOrderDirty[type] = true;
        low = middle + 1;
        continue;
      }
      if (candidate.marker.line <= row) {
        found = candidate;
        low = middle + 1;
      } else high = middle - 1;
    }
    if (!found || (found.marker.line !== row && !wrapped)) return "--:--:--";
    return found.value;
  }

  function updateGutter() {
    gutterFrame = 0;
    const instance = options.getTerminal();
    const element = options.mountElement.value;
    if (!instance || !element || !gutterVisible.value) {
      gutterRows.value = [];
      return;
    }
    const screen = element.querySelector<HTMLElement>(".xterm-screen");
    const screenBounds = screen?.getBoundingClientRect();
    const elementBounds = element.getBoundingClientRect();
    const measuredHeight = screenBounds?.height ?? 0;
    gutterOffsetTop.value = Math.max(0, (screenBounds?.top ?? elementBounds.top) - elementBounds.top);
    gutterRowHeight.value = measuredHeight > 0
      ? measuredHeight / Math.max(1, instance.rows)
      : options.getFontSize() * options.getLineHeight();

    const buffer = instance.buffer.active;
    const bufferType = buffer.type as TerminalBufferType;
    const showTimestamps = options.getShowLineTimestamps();
    const timestamps = showTimestamps ? activeLineTimestamps(bufferType) : [];
    const lastCursorRow = buffer.baseY + buffer.cursorY;
    const rows: GutterRowItem[] = [];
    for (let viewportRow = 0; viewportRow < instance.rows; viewportRow += 1) {
      const bufferRow = buffer.viewportY + viewportRow;
      const line = buffer.getLine(bufferRow);
      const wrapped = line?.isWrapped === true;
      const visible = bufferRow <= lastCursorRow || wrapped || Boolean(line?.translateToString(true));
      rows.push({
        key: `${buffer.type}:${bufferRow}`,
        number: bufferRow + 1,
        timestamp: showTimestamps ? timestampForBufferRow(timestamps, bufferRow, wrapped, bufferType) : "",
        wrapped,
        visible,
      });
    }
    gutterRows.value = rows;
  }

  function scheduleGutterUpdate() {
    if (gutterFrame || !gutterVisible.value || !options.isVisible()) return;
    gutterFrame = window.requestAnimationFrame(updateGutter);
  }

  function lastNumberedLine(instance: Terminal) {
    const buffer = instance.buffer.active;
    const cursorLine = buffer.baseY + buffer.cursorY;
    for (let row = buffer.length - 1; row > cursorLine; row -= 1) {
      const line = buffer.getLine(row);
      if (line?.isWrapped || line?.translateToString(true)) return row + 1;
    }
    return Math.max(1, cursorLine + 1);
  }

  function isGutterLineSelected(line: number) {
    return lineSelectionMode
      && selectedLineStart.value !== undefined
      && selectedLineEnd.value !== undefined
      && line >= Math.min(selectedLineStart.value, selectedLineEnd.value)
      && line <= Math.max(selectedLineStart.value, selectedLineEnd.value);
  }

  function clearLineSelection(resetAnchor = true) {
    lineSelectionMode = false;
    if (resetAnchor) lineSelectionAnchor = undefined;
    selectedLineStart.value = undefined;
    selectedLineEnd.value = undefined;
  }

  function updateSelectedLineRange(instance: Terminal) {
    if (!lineSelectionMode) return;
    const range = instance.getSelectionPosition();
    if (!range) {
      selectedLineStart.value = undefined;
      selectedLineEnd.value = undefined;
      return;
    }
    selectedLineStart.value = range.start.y + 1;
    selectedLineEnd.value = range.end.y + 1;
  }

  function applyLineSelection(startLine: number, endLine: number, scroll = true, begin = true) {
    const instance = options.getTerminal();
    if (!instance) return false;
    const max = lastNumberedLine(instance);
    const start = Math.max(1, Math.min(max, Math.trunc(startLine)));
    const end = Math.max(1, Math.min(max, Math.trunc(endLine)));
    const first = Math.min(start, end);
    const last = Math.max(start, end);
    if (begin) options.beginUserSelection(instance, false);
    lineSelectionMode = true;
    selectedLineStart.value = first;
    selectedLineEnd.value = last;
    options.setUserSelectionEventActive(true);
    try {
      instance.selectLines(first - 1, last - 1);
      options.captureUserSelection(instance);
    } finally {
      options.setUserSelectionEventActive(false);
    }
    if (scroll) {
      const target = last - first + 1 > instance.rows
        ? first - 1
        : Math.floor((first + last) / 2) - 1 - Math.floor(instance.rows / 2);
      instance.scrollToLine(Math.max(0, target));
      scheduleGutterUpdate();
    }
    return true;
  }

  async function copyCurrentSelection() {
    const selection = options.getTerminal()?.getSelection() ?? "";
    if (!selection) return undefined;
    return writeClipboard(selection);
  }

  function gutterLineFromPoint(clientY: number) {
    const instance = options.getTerminal();
    const gutter = options.gutterElement.value;
    if (!instance || !gutter || gutterRowHeight.value <= 0) return undefined;
    const bounds = gutter.getBoundingClientRect();
    const viewportRow = Math.max(0, Math.min(
      instance.rows - 1,
      Math.floor((clientY - bounds.top - gutterOffsetTop.value) / gutterRowHeight.value),
    ));
    return Math.min(lastNumberedLine(instance), instance.buffer.active.viewportY + viewportRow + 1);
  }

  function moveGutterLineSelection(event: PointerEvent) {
    if (gutterSelectionPointerId === undefined || event.pointerId !== gutterSelectionPointerId || gutterSelectionAnchor === undefined) return;
    event.preventDefault();
    const line = gutterLineFromPoint(event.clientY);
    if (line !== undefined) applyLineSelection(gutterSelectionAnchor, line, false, false);
  }

  function finishGutterLineSelection(event: PointerEvent, canceled = false) {
    if (gutterSelectionPointerId === undefined || event.pointerId !== gutterSelectionPointerId) return;
    document.removeEventListener("pointermove", moveGutterLineSelection, true);
    document.removeEventListener("pointerup", finishGutterLineSelection, true);
    document.removeEventListener("pointercancel", cancelGutterLineSelection, true);
    gutterSelectionPointerId = undefined;
    gutterSelectionAnchor = undefined;
    options.finishUserSelection();
    if (!canceled && gutterSelectionPointerType === "touch" && !options.getCopyOnSelect()) {
      options.showMobileSelectionToolbarAt(event.clientX, event.clientY);
    }
    gutterSelectionPointerType = "";
    if (!canceled && options.getCopyOnSelect()) {
      void copyCurrentSelection().then((success) => { if (success === false) options.onCopyError(); });
    }
    options.getTerminal()?.focus();
  }

  function cancelGutterLineSelection(event: PointerEvent) {
    finishGutterLineSelection(event, true);
  }

  function beginGutterLineSelection(event: PointerEvent, line: number) {
    if (event.button !== 0 || gutterSelectionPointerId !== undefined || !options.getTerminal()) return;
    event.preventDefault();
    event.stopPropagation();
    options.hideMobileSelectionToolbar();
    const anchor = event.shiftKey && lineSelectionAnchor !== undefined ? lineSelectionAnchor : line;
    if (!event.shiftKey) lineSelectionAnchor = line;
    gutterSelectionAnchor = anchor;
    gutterSelectionPointerId = event.pointerId;
    gutterSelectionPointerType = event.pointerType;
    applyLineSelection(anchor, line, false);
    document.addEventListener("pointermove", moveGutterLineSelection, { passive: false, capture: true });
    document.addEventListener("pointerup", finishGutterLineSelection, true);
    document.addEventListener("pointercancel", cancelGutterLineSelection, true);
  }

  function selectGutterLineFromKeyboard(event: KeyboardEvent, line: number) {
    const anchor = event.shiftKey && lineSelectionAnchor !== undefined ? lineSelectionAnchor : line;
    if (!event.shiftKey) lineSelectionAnchor = line;
    applyLineSelection(anchor, line);
    options.finishUserSelection();
    if (options.getCopyOnSelect()) {
      void copyCurrentSelection().then((success) => { if (success === false) options.onCopyError(); });
    }
    options.getTerminal()?.focus();
  }

  function parseGotoLineValue(instance: Terminal) {
    gotoLineMax.value = lastNumberedLine(instance);
    const match = gotoLineValue.value.match(/^\s*(\d+)\s*(?:[-–—:]\s*(\d+)\s*)?$/u);
    if (!match) {
      gotoLineError.value = "请输入单个行号或范围，例如 120-180";
      return undefined;
    }
    const start = Number(match[1]);
    const end = match[2] ? Number(match[2]) : start;
    if (start < 1 || start > gotoLineMax.value || end < 1 || end > gotoLineMax.value) {
      gotoLineError.value = `请输入 1 到 ${gotoLineMax.value} 之间的行号`;
      return undefined;
    }
    return { start, end, range: match[2] !== undefined };
  }

  function openGotoLine() {
    const instance = options.getTerminal();
    if (!instance || !options.getShowLineNumbers()) return false;
    gotoLineMax.value = lastNumberedLine(instance);
    gotoLineValue.value = "";
    gotoLineError.value = "";
    gotoLineOpen.value = true;
    void nextTick(() => gotoLineInput.value?.focus());
    return true;
  }

  function closeGotoLine() {
    gotoLineOpen.value = false;
    gotoLineError.value = "";
    void nextTick(options.focusTerminal);
  }

  function submitGotoLine() {
    const instance = options.getTerminal();
    if (!instance) return;
    const target = parseGotoLineValue(instance);
    if (!target) {
      gotoLineInput.value?.focus();
      return;
    }
    if (target.range) {
      lineSelectionAnchor = target.start;
      applyLineSelection(target.start, target.end);
      options.finishUserSelection();
    } else {
      instance.scrollToLine(Math.max(0, target.start - 1 - Math.floor(instance.rows / 2)));
      scheduleGutterUpdate();
    }
    gotoLineOpen.value = false;
    gotoLineError.value = "";
    void nextTick(options.focusTerminal);
  }

  async function selectAndCopyGotoLine() {
    const instance = options.getTerminal();
    if (!instance) return;
    const target = parseGotoLineValue(instance);
    if (!target) {
      gotoLineInput.value?.focus();
      return;
    }
    lineSelectionAnchor = target.start;
    applyLineSelection(target.start, target.end);
    options.finishUserSelection();
    const copied = await copyCurrentSelection();
    if (copied === undefined) {
      gotoLineError.value = "所选行没有可复制的文本";
      gotoLineInput.value?.focus();
      return;
    }
    if (!copied) {
      gotoLineError.value = "复制失败，请检查浏览器剪贴板权限";
      gotoLineInput.value?.focus();
      options.onCopyError();
      return;
    }
    gotoLineOpen.value = false;
    gotoLineError.value = "";
    void nextTick(options.focusTerminal);
  }

  function dispose() {
    window.cancelAnimationFrame(gutterFrame);
    document.removeEventListener("pointermove", moveGutterLineSelection, true);
    document.removeEventListener("pointerup", finishGutterLineSelection, true);
    document.removeEventListener("pointercancel", cancelGutterLineSelection, true);
    clearLineTimestamps();
  }

  return {
    gutterVisible,
    gutterRows,
    gutterOffsetTop,
    gutterRowHeight,
    gotoLineOpen,
    gotoLineValue,
    gotoLineMax,
    gotoLineError,
    gotoLineInput,
    addLineTimestamp,
    clearLineTimestamps,
    markTimestampOrderDirty,
    scheduleGutterUpdate,
    isGutterLineSelected,
    clearLineSelection,
    updateSelectedLineRange,
    beginGutterLineSelection,
    selectGutterLineFromKeyboard,
    openGotoLine,
    closeGotoLine,
    submitGotoLine,
    selectAndCopyGotoLine,
    dispose,
  };
}
