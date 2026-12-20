import type { Terminal } from "@xterm/xterm";
import { ref, type Ref } from "vue";
import { writeClipboard } from "@/utils/clipboard";

export interface UseTerminalTouchOptions {
  getTerminal: () => Terminal | undefined;
  mountElement: Ref<HTMLElement | undefined>;
  beginUserSelection: (instance: Terminal, resetLineAnchor?: boolean) => void;
  finishUserSelection: () => void;
  allowSearchSelection: () => void;
  captureUserSelection: (instance: Terminal) => void;
  setUserSelectionEventActive: (active: boolean) => void;
  isUserSelectionPointerActive: () => boolean;
}

function targetsTerminalScreen(event: PointerEvent | MouseEvent, element: HTMLElement) {
  const screen = element.querySelector<HTMLElement>(".xterm-screen");
  const target = event.target;
  return Boolean(screen && target instanceof Node && screen.contains(target));
}

export function useTerminalTouch(options: UseTerminalTouchOptions) {
  const mobileSelectionToolbar = ref<{ left: number; top: number }>();
  const mobileCopyLabel = ref("复制");
  let mobileCopyLabelTimer = 0;
  let touchCleanup: (() => void) | undefined;
  let focusBoundaryCleanup: (() => void) | undefined;

  function hideMobileSelectionToolbar() {
    mobileSelectionToolbar.value = undefined;
  }

  function showMobileSelectionToolbarAt(clientX: number, clientY: number) {
    const element = options.mountElement.value;
    if (!element) return;
    const bounds = element.getBoundingClientRect();
    const rootBounds = element.parentElement?.getBoundingClientRect() ?? bounds;
    const halfMargin = Math.min(96, Math.max(58, rootBounds.width / 2 - 8));
    const left = Math.max(halfMargin, Math.min(rootBounds.width - halfMargin, clientX - rootBounds.left));
    const pointY = clientY - bounds.top;
    const top = pointY >= 58 ? pointY - 48 : Math.min(bounds.height - 40, pointY + 24);
    mobileSelectionToolbar.value = { left, top: Math.max(8, top) };
  }

  function clearMobileSelection() {
    window.clearTimeout(mobileCopyLabelTimer);
    mobileCopyLabel.value = "复制";
    mobileSelectionToolbar.value = undefined;
    options.allowSearchSelection();
    options.getTerminal()?.clearSelection();
  }

  async function copyMobileSelection() {
    const selection = options.getTerminal()?.getSelection() ?? "";
    if (!selection) {
      clearMobileSelection();
      return;
    }
    const copied = await writeClipboard(selection);
    mobileCopyLabel.value = copied ? "已复制" : "复制失败";
    window.clearTimeout(mobileCopyLabelTimer);
    mobileCopyLabelTimer = window.setTimeout(() => {
      mobileCopyLabel.value = "复制";
    }, 1200);
  }

  function setupTouchScrolling(element: HTMLElement, instance: Terminal) {
    const longPressDelay = 480;
    let startY: number | null = null;
    let startX: number | null = null;
    let lastY: number | null = null;
    let lastX: number | null = null;
    let lastMoveAt = 0;
    let remainder = 0;
    let velocityY = 0;
    let scrolling = false;
    let selecting = false;
    let selectionStart = 0;
    let selectionEnd = 0;
    let longPressTimer = 0;
    let momentumFrame = 0;

    const cancelMomentum = () => {
      window.cancelAnimationFrame(momentumFrame);
      momentumFrame = 0;
      velocityY = 0;
    };
    const cancelLongPress = () => {
      window.clearTimeout(longPressTimer);
      longPressTimer = 0;
    };
    const bufferCellFromPoint = (clientX: number, clientY: number) => {
      const screen = element.querySelector<HTMLElement>(".xterm-screen");
      const bounds = screen?.getBoundingClientRect() ?? element.getBoundingClientRect();
      if (bounds.width <= 0 || bounds.height <= 0) return undefined;
      const column = Math.max(0, Math.min(instance.cols - 1, Math.floor((clientX - bounds.left) / bounds.width * instance.cols)));
      const viewportRow = Math.max(0, Math.min(instance.rows - 1, Math.floor((clientY - bounds.top) / bounds.height * instance.rows)));
      return { column, row: instance.buffer.active.viewportY + viewportRow };
    };
    const hasTextAt = (row: number, column: number) => {
      const line = instance.buffer.active.getLine(row);
      let textColumn = column;
      let cell = line?.getCell(textColumn);
      while (textColumn > 0 && cell?.getWidth() === 0) {
        textColumn -= 1;
        cell = line?.getCell(textColumn);
      }
      return Boolean(cell?.getChars().trim());
    };
    const wordRangeAt = (clientX: number, clientY: number) => {
      const position = bufferCellFromPoint(clientX, clientY);
      if (!position) return undefined;
      let column = position.column;
      const line = instance.buffer.active.getLine(position.row);
      while (column > 0 && line?.getCell(column)?.getWidth() === 0) column -= 1;
      let firstColumn = column;
      let lastColumn = column;
      if (hasTextAt(position.row, column)) {
        while (firstColumn > 0 && hasTextAt(position.row, firstColumn - 1)) firstColumn -= 1;
        while (lastColumn + 1 < instance.cols && hasTextAt(position.row, lastColumn + 1)) lastColumn += 1;
      }
      const rowOffset = position.row * instance.cols;
      return { start: rowOffset + firstColumn, end: rowOffset + lastColumn };
    };
    const selectRange = (start: number, end: number) => {
      const first = Math.min(start, end);
      const last = Math.max(start, end);
      options.setUserSelectionEventActive(true);
      try {
        instance.select(first % instance.cols, Math.floor(first / instance.cols), last - first + 1);
        options.captureUserSelection(instance);
      } finally {
        options.setUserSelectionEventActive(false);
      }
    };
    const beginSelection = (clientX: number, clientY: number) => {
      const range = wordRangeAt(clientX, clientY);
      if (!range) return;
      selecting = true;
      scrolling = false;
      velocityY = 0;
      selectionStart = range.start;
      selectionEnd = range.end;
      selectRange(selectionStart, selectionEnd);
      showMobileSelectionToolbarAt(clientX, clientY);
    };
    const extendSelection = (clientX: number, clientY: number) => {
      const position = bufferCellFromPoint(clientX, clientY);
      if (!position) return;
      const current = position.row * instance.cols + position.column;
      selectRange(current < selectionStart ? selectionEnd : selectionStart, current);
      mobileSelectionToolbar.value = undefined;
    };
    const scrollPixels = (pixels: number) => {
      remainder += pixels;
      const lineHeight = Math.max(12, element.clientHeight / Math.max(1, instance.rows));
      const lines = Math.trunc(remainder / lineHeight);
      if (lines === 0) return true;
      const previousViewportY = instance.buffer.active.viewportY;
      instance.scrollLines(lines);
      remainder -= lines * lineHeight;
      if (instance.buffer.active.viewportY !== previousViewportY) return true;
      remainder = 0;
      return false;
    };
    const startMomentum = () => {
      if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
        remainder = 0;
        velocityY = 0;
        return;
      }
      velocityY = Math.max(-2.4, Math.min(2.4, velocityY));
      if (Math.abs(velocityY) < 0.04) {
        remainder = 0;
        velocityY = 0;
        return;
      }
      let previousFrameAt = performance.now();
      const step = (now: number) => {
        const elapsed = Math.min(34, Math.max(1, now - previousFrameAt));
        previousFrameAt = now;
        const moved = scrollPixels(velocityY * elapsed);
        const speed = Math.max(0, Math.abs(velocityY) - 0.0035 * elapsed);
        velocityY = Math.sign(velocityY) * speed;
        if (!moved || speed < 0.02) {
          momentumFrame = 0;
          remainder = 0;
          velocityY = 0;
          return;
        }
        momentumFrame = window.requestAnimationFrame(step);
      };
      momentumFrame = window.requestAnimationFrame(step);
    };
    const touchStart = (event: TouchEvent) => {
      cancelMomentum();
      cancelLongPress();
      if (mobileSelectionToolbar.value) clearMobileSelection();
      const touch = event.touches.length === 1 ? event.touches[0] : undefined;
      startX = touch?.clientX ?? null;
      startY = touch?.clientY ?? null;
      lastX = startX;
      lastY = startY;
      lastMoveAt = performance.now();
      remainder = 0;
      scrolling = false;
      selecting = false;
      if (touch && (window.matchMedia("(max-width: 760px)").matches || window.matchMedia("(pointer: coarse)").matches)) {
        const touchX = touch.clientX;
        const touchY = touch.clientY;
        longPressTimer = window.setTimeout(() => beginSelection(touchX, touchY), longPressDelay);
      }
    };
    const touchMove = (event: TouchEvent) => {
      if (lastY === null || lastX === null || event.touches.length !== 1) return;
      const currentX = event.touches[0].clientX;
      const currentY = event.touches[0].clientY;
      if (selecting) {
        lastX = currentX;
        lastY = currentY;
        extendSelection(currentX, currentY);
        event.preventDefault();
        return;
      }
      const now = performance.now();
      const deltaY = lastY - currentY;
      const elapsed = Math.min(64, Math.max(1, now - lastMoveAt));
      lastX = currentX;
      lastY = currentY;
      lastMoveAt = now;
      if (!scrolling) {
        const distance = startX === null || startY === null ? 0 : Math.hypot(currentX - startX, currentY - startY);
        if (distance < 6) return;
        cancelLongPress();
        scrolling = true;
      }
      const sampledVelocity = deltaY / elapsed;
      velocityY = velocityY !== 0 && Math.sign(sampledVelocity) === Math.sign(velocityY)
        ? velocityY * 0.65 + sampledVelocity * 0.35
        : sampledVelocity;
      scrollPixels(deltaY);
      event.preventDefault();
    };
    const resetTouch = () => {
      cancelMomentum();
      cancelLongPress();
      if (selecting) clearMobileSelection();
      startX = null;
      startY = null;
      lastX = null;
      lastY = null;
      lastMoveAt = 0;
      remainder = 0;
      scrolling = false;
      selecting = false;
    };
    const touchEnd = () => {
      cancelLongPress();
      if (selecting) {
        if (lastX !== null && lastY !== null) showMobileSelectionToolbarAt(lastX, lastY);
        startX = null;
        startY = null;
        lastX = null;
        lastY = null;
        selecting = false;
        return;
      }
      if (!scrolling) {
        instance.focus();
        resetTouch();
        return;
      }
      const continueScrolling = performance.now() - lastMoveAt < 100;
      startX = null;
      startY = null;
      lastX = null;
      lastY = null;
      scrolling = false;
      if (continueScrolling) startMomentum();
      else resetTouch();
    };
    const markUserSelectionEvent = () => {
      options.setUserSelectionEventActive(true);
      window.queueMicrotask(() => { options.setUserSelectionEventActive(false); });
    };
    const pointerDown = (event: PointerEvent) => {
      if (event.button !== 0 || !targetsTerminalScreen(event, element)) return;
      markUserSelectionEvent();
      options.beginUserSelection(instance);
      if (event.pointerType !== "touch") instance.focus();
    };
    const pointerMove = (event: PointerEvent) => {
      if (event.pointerType === "touch" && options.isUserSelectionPointerActive()) markUserSelectionEvent();
    };
    const pointerUp = (event: PointerEvent) => {
      if (event.pointerType === "touch") options.finishUserSelection();
    };
    const pointerCancel = () => options.finishUserSelection();
    const mouseDown = (event: MouseEvent) => {
      if (event.button !== 0) {
        instance.focus();
        return;
      }
      if (!targetsTerminalScreen(event, element)) return;
      markUserSelectionEvent();
      if (!options.isUserSelectionPointerActive()) options.beginUserSelection(instance);
      instance.focus();
    };
    const mouseMove = () => {
      if (options.isUserSelectionPointerActive()) markUserSelectionEvent();
    };
    const mouseUp = () => {
      if (!options.isUserSelectionPointerActive()) return;
      markUserSelectionEvent();
      window.queueMicrotask(options.finishUserSelection);
    };

    element.addEventListener("pointerdown", pointerDown, { passive: true, capture: true });
    element.addEventListener("pointermove", pointerMove, { passive: true, capture: true });
    document.addEventListener("pointerup", pointerUp, true);
    document.addEventListener("pointercancel", pointerCancel, true);
    element.addEventListener("mousedown", mouseDown, { passive: true, capture: true });
    document.addEventListener("mousemove", mouseMove, true);
    document.addEventListener("mouseup", mouseUp, true);
    element.addEventListener("touchstart", touchStart, { passive: true, capture: true });
    element.addEventListener("touchmove", touchMove, { passive: false, capture: true });
    element.addEventListener("touchend", touchEnd, { passive: true, capture: true });
    element.addEventListener("touchcancel", resetTouch, { passive: true, capture: true });

    touchCleanup = () => {
      cancelMomentum();
      cancelLongPress();
      element.removeEventListener("pointerdown", pointerDown, true);
      element.removeEventListener("pointermove", pointerMove, true);
      document.removeEventListener("pointerup", pointerUp, true);
      document.removeEventListener("pointercancel", pointerCancel, true);
      element.removeEventListener("mousedown", mouseDown, true);
      document.removeEventListener("mousemove", mouseMove, true);
      document.removeEventListener("mouseup", mouseUp, true);
      element.removeEventListener("touchstart", touchStart, true);
      element.removeEventListener("touchmove", touchMove, true);
      element.removeEventListener("touchend", touchEnd, true);
      element.removeEventListener("touchcancel", resetTouch, true);
    };
  }

  function setupFocusBoundary(element: HTMLElement, instance: Terminal) {
    const preserveFocusSelector = [
      ".terminal-special-keys",
      ".terminal-special-key-bar",
      ".terminal-command-panel",
      ".serial-composer",
      ".serial-composer-bar",
      ".web-terminal__selection-toolbar",
      ".web-terminal__selection-ai-pill",
      ".terminal-ai-inline",
    ].join(", ");
    const blurWhenPointerLeavesTerminal = (event: PointerEvent) => {
      const target = event.target;
      if (target instanceof Element && target.closest(preserveFocusSelector)) return;
      if (target instanceof Node && !element.contains(target)) instance.blur();
    };
    const blurWhenBrowserLosesFocus = () => instance.blur();
    const blurWhenPageIsHidden = () => {
      if (document.visibilityState !== "visible") instance.blur();
    };
    document.addEventListener("pointerdown", blurWhenPointerLeavesTerminal, true);
    window.addEventListener("blur", blurWhenBrowserLosesFocus);
    document.addEventListener("visibilitychange", blurWhenPageIsHidden);
    focusBoundaryCleanup = () => {
      document.removeEventListener("pointerdown", blurWhenPointerLeavesTerminal, true);
      window.removeEventListener("blur", blurWhenBrowserLosesFocus);
      document.removeEventListener("visibilitychange", blurWhenPageIsHidden);
    };
  }

  function attach(element: HTMLElement, instance: Terminal) {
    setupTouchScrolling(element, instance);
    setupFocusBoundary(element, instance);
  }

  function dispose() {
    window.clearTimeout(mobileCopyLabelTimer);
    touchCleanup?.();
    focusBoundaryCleanup?.();
    touchCleanup = undefined;
    focusBoundaryCleanup = undefined;
  }

  return {
    mobileSelectionToolbar,
    mobileCopyLabel,
    hideMobileSelectionToolbar,
    showMobileSelectionToolbarAt,
    clearMobileSelection,
    copyMobileSelection,
    attach,
    dispose,
  };
}
