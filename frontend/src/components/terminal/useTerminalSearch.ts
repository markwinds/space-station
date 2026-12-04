import { SearchAddon } from "@xterm/addon-search";
import type { IDisposable, IMarker, ITheme, Terminal } from "@xterm/xterm";
import type { ComputedRef } from "vue";
import type { WebTerminalSearchResult } from "./WebTerminal.types";

type SearchAddonInternals = SearchAddon & {
  _highlightTimeout?: { clear: () => void };
  _updateMatches?: () => void;
};

type SearchWorkerResponse =
  | { type: "result"; id: number; count: number }
  | { type: "location"; id: number; index: number; row: number; offset: number; length: number }
  | { type: "window"; id: number; locations: Array<[index: number, row: number, offset: number, length: number]> };

const darkSearchDecorations = {
  matchBackground: "#3e3507",
  matchBorder: "#f0d86b",
  matchOverviewRuler: "#d6bd4e",
  activeMatchBackground: "#a84412",
  activeMatchBorder: "#ffd3a8",
  activeMatchColorOverviewRuler: "#dd6b2f",
};

const lightSearchDecorations = {
  matchBackground: "#f6dc72",
  matchBorder: "#8a6700",
  matchOverviewRuler: "#a97900",
  activeMatchBackground: "#f0a35d",
  activeMatchBorder: "#8f3d00",
  activeMatchColorOverviewRuler: "#b84d00",
};

// Leave enough time for xterm's second click to turn an empty first-click
// selection into a word selection before restoring the active search match.
const searchSelectionRestoreDelay = 600;

function relativeLuminance(color: string | undefined) {
  const match = color?.match(/^#([\da-f]{6})$/i);
  if (!match) return 1;
  const channels = match[1].match(/../g)?.map((value) => {
    const channel = Number.parseInt(value, 16) / 255;
    return channel <= 0.04045 ? channel / 12.92 : ((channel + 0.055) / 1.055) ** 2.4;
  });
  return channels ? 0.2126 * channels[0] + 0.7152 * channels[1] + 0.0722 * channels[2] : 1;
}

function disposeDecorations(items: IDisposable[]) {
  items.splice(0).forEach((item) => item.dispose());
}

function nextMainThreadSlice() {
  return new Promise<void>((resolve) => window.setTimeout(resolve, 0));
}

export interface UseTerminalSearchOptions {
  getTerminal: () => Terminal | undefined;
  effectiveTheme: ComputedRef<ITheme>;
  getSearchHighlightLimit: () => number;
  isVisible: () => boolean;
  onSearchResults: (event: WebTerminalSearchResult) => void;
  onUserSelectionStart: () => void;
  onClearLineSelection: (resetAnchor: boolean) => void;
}

export function useTerminalSearch(options: UseTerminalSearchOptions) {
  let searchAddon: SearchAddon | undefined;
  let searchWorker: Worker | undefined;
  let searchCountTimer = 0;
  let searchCountRequestId = 0;
  let currentSearchTerm = "";
  let currentSearchCaseSensitive = false;
  let currentSearchWholeWord = false;
  let currentSearchRegex = false;
  let currentSearchIndex = -1;
  let exactSearchCount: number | undefined;
  let addonSearchIndex = -1;
  let addonSearchCount = 0;
  let pendingSearchAction: "reset" | "next" | "previous" | undefined;
  let searchSnapshotReadyId = 0;
  let pendingJumpIndex: number | undefined;
  const jumpDecorations: IDisposable[] = [];
  const nearbyDecorations: IDisposable[] = [];
  let protectUserSelection = false;
  let userSelectionPointerActive = false;
  let userSelectionEventActive = false;
  let restoringUserSelection = false;
  let searchSelectionRestoreTimer = 0;
  let protectedSelection: { startX: number; startMarker: IMarker; endX: number; endMarker: IMarker } | undefined;

  function searchDecorations() {
    const textColor = options.effectiveTheme.value.selectionForeground ?? options.effectiveTheme.value.foreground;
    return relativeLuminance(textColor) < 0.35 ? lightSearchDecorations : darkSearchDecorations;
  }

  function bufferColumnFromStringOffset(row: number, stringOffset: number) {
    const line = options.getTerminal()?.buffer.active.getLine(row);
    if (!line) return -1;
    let consumed = 0;
    for (let column = 0; column < line.length; column += 1) {
      const cell = line.getCell(column);
      if (!cell || cell.getWidth() === 0) continue;
      const charsLength = cell.getCode() === 0 ? 1 : Math.max(1, cell.getChars().length);
      if (consumed + charsLength > stringOffset) return column;
      consumed += charsLength;
    }
    return Math.min(line.length - 1, consumed === stringOffset ? line.length : -1);
  }

  function matchBufferSize(row: number, column: number, textLength: number) {
    const instance = options.getTerminal();
    if (!instance) return 1;
    let currentRow = row;
    let currentColumn = column;
    let remaining = Math.max(1, textLength);
    const start = row * instance.cols + column;
    while (currentRow < instance.buffer.active.length) {
      const line = instance.buffer.active.getLine(currentRow);
      if (!line) break;
      const nextLine = instance.buffer.active.getLine(currentRow + 1);
      const nextWraps = nextLine?.isWrapped === true;
      while (currentColumn < line.length) {
        const cell = line.getCell(currentColumn);
        if (!cell) break;
        const width = cell.getWidth();
        if (width === 0) {
          currentColumn += 1;
          continue;
        }
        if (
          nextWraps
          && currentColumn === line.length - 1
          && cell.getCode() === 0
          && width === 1
          && nextLine?.getCell(0)?.getWidth() === 2
        ) {
          currentColumn += 1;
          continue;
        }
        remaining -= cell.getCode() === 0 ? 1 : Math.max(1, cell.getChars().length);
        currentColumn += Math.max(1, width);
        if (remaining <= 0) return Math.max(1, currentRow * instance.cols + currentColumn - start);
      }
      currentRow += 1;
      currentColumn = 0;
    }
    return Math.max(1, textLength);
  }

  function decorateMatch(row: number, stringOffset: number, textLength: number, active: boolean, target: IDisposable[]) {
    const instance = options.getTerminal();
    if (!instance || !currentSearchTerm) return;
    const column = bufferColumnFromStringOffset(row, stringOffset);
    if (column < 0 || column >= instance.cols) return;
    const size = matchBufferSize(row, column, textLength);
    const decorations = searchDecorations();
    let remaining = size;
    let decorationRow = row;
    let decorationColumn = column;
    while (remaining > 0) {
      const availableWidth = instance.cols - decorationColumn;
      if (availableWidth <= 0) break;
      const width = Math.min(remaining, availableWidth);
      const marker = instance.registerMarker(decorationRow - instance.buffer.active.baseY - instance.buffer.active.cursorY);
      const decoration = instance.registerDecoration({
        marker,
        x: decorationColumn,
        width,
        backgroundColor: active ? decorations.activeMatchBackground : decorations.matchBackground,
        layer: "top",
      });
      target.push(marker);
      if (decoration) target.push(decoration);
      remaining -= width;
      decorationRow += 1;
      decorationColumn = 0;
    }
    if (active) {
      instance.select(column, row, size);
      instance.scrollToLine(Math.max(0, row - Math.floor(instance.rows / 2)));
      instance.focus();
    }
  }

  function clearProtectedSelection() {
    protectedSelection?.startMarker.dispose();
    protectedSelection?.endMarker.dispose();
    protectedSelection = undefined;
  }

  function captureUserSelection(instance = options.getTerminal()) {
    clearProtectedSelection();
    const range = instance?.getSelectionPosition();
    if (!instance || !range) return;
    const cursorLine = instance.buffer.active.baseY + instance.buffer.active.cursorY;
    const startMarker = instance.registerMarker(range.start.y - cursorLine);
    const endMarker = instance.registerMarker(range.end.y - cursorLine);
    if (startMarker.isDisposed || endMarker.isDisposed || startMarker.line < 0 || endMarker.line < 0) {
      startMarker.dispose();
      endMarker.dispose();
      return;
    }
    protectedSelection = { startX: range.start.x, startMarker, endX: range.end.x, endMarker };
  }

  function cancelAutomaticSearchRefresh() {
    // SearchAddon 0.16 refreshes matches 200ms after every parsed write. That
    // refresh calls terminal.select(), so a continuously writing terminal can
    // steal an in-progress or finished mouse selection.
    const addon = searchAddon as SearchAddonInternals | undefined;
    addon?._highlightTimeout?.clear();
  }

  function isViewportAtBottom(instance = options.getTerminal()) {
    if (!instance) return true;
    const buffer = instance.buffer.active;
    return buffer.viewportY >= buffer.baseY;
  }

  function guardAutomaticSearchRefresh(addon: SearchAddon) {
    const internals = addon as SearchAddonInternals;
    const updateMatches = internals._updateMatches?.bind(addon);
    if (!updateMatches) return;
    internals._updateMatches = () => {
      if (protectUserSelection || !isViewportAtBottom()) {
        internals._highlightTimeout?.clear();
        return;
      }
      updateMatches();
    };
  }

  function cancelSearchSelectionRestore() {
    window.clearTimeout(searchSelectionRestoreTimer);
    searchSelectionRestoreTimer = 0;
  }

  function beginUserSelection(instance: Terminal, resetLineAnchor = true) {
    cancelSearchSelectionRestore();
    protectUserSelection = true;
    userSelectionPointerActive = true;
    pendingJumpIndex = undefined;
    cancelAutomaticSearchRefresh();
    searchAddon?.clearActiveDecoration();
    disposeDecorations(jumpDecorations);
    disposeDecorations(nearbyDecorations);
    clearProtectedSelection();
    options.onClearLineSelection(resetLineAnchor);
    instance.clearSelection();
    options.onUserSelectionStart();
  }

  function finishUserSelection() {
    if (!userSelectionPointerActive) return;
    userSelectionPointerActive = false;
    userSelectionEventActive = false;
    captureUserSelection();
    const hasSelection = protectedSelection
      && !protectedSelection.startMarker.isDisposed
      && !protectedSelection.endMarker.isDisposed
      && (protectedSelection.startX !== protectedSelection.endX
        || protectedSelection.startMarker.line !== protectedSelection.endMarker.line);
    if (!hasSelection && currentSearchTerm) {
      const restoreIndex = currentSearchIndex;
      const restoreTerm = currentSearchTerm;
      searchSelectionRestoreTimer = window.setTimeout(() => {
        searchSelectionRestoreTimer = 0;
        if (userSelectionPointerActive || currentSearchTerm !== restoreTerm || options.getTerminal()?.hasSelection()) return;
        allowSearchSelection();
        if (restoreIndex < 0 || !jumpToSearchIndex(restoreIndex)) {
          search(
            restoreTerm,
            true,
            false,
            currentSearchCaseSensitive,
            currentSearchWholeWord,
            currentSearchRegex,
          );
        }
      }, searchSelectionRestoreDelay);
    }
  }

  function allowSearchSelection() {
    cancelSearchSelectionRestore();
    protectUserSelection = false;
    userSelectionPointerActive = false;
    userSelectionEventActive = false;
    clearProtectedSelection();
    options.onClearLineSelection(true);
  }

  function preserveUserSelection(instance: Terminal) {
    if (!protectUserSelection || restoringUserSelection) return;
    if (userSelectionPointerActive || userSelectionEventActive) {
      captureUserSelection(instance);
      return;
    }
    const current = instance.getSelectionPosition();
    const expected = protectedSelection;
    if (expected && (expected.startMarker.isDisposed || expected.endMarker.isDisposed || expected.startMarker.line < 0 || expected.endMarker.line < 0)) {
      allowSearchSelection();
      return;
    }
    const expectedStartY = expected?.startMarker.line ?? -1;
    const expectedEndY = expected?.endMarker.line ?? -1;
    const unchanged = current && expected
      ? current.start.x === expected.startX
        && current.start.y === expectedStartY
        && current.end.x === expected.endX
        && current.end.y === expectedEndY
      : !current && !expected;
    if (unchanged) return;
    restoringUserSelection = true;
    if (expected) {
      const length = (expectedEndY - expectedStartY) * instance.cols + expected.endX - expected.startX;
      instance.select(expected.startX, expectedStartY, Math.max(1, length));
    } else instance.clearSelection();
    restoringUserSelection = false;
  }

  function requestNearbyHighlights() {
    const limit = options.getSearchHighlightLimit();
    if (!searchWorker || searchSnapshotReadyId !== searchCountRequestId || currentSearchIndex < limit) {
      disposeDecorations(nearbyDecorations);
      return;
    }
    const start = Math.max(limit, currentSearchIndex - 100);
    const end = Math.min(exactSearchCount ?? currentSearchIndex + 101, currentSearchIndex + 101);
    searchWorker.postMessage({ type: "window", id: searchCountRequestId, start, end });
  }

  function emitSearchResult() {
    const count = exactSearchCount ?? addonSearchCount;
    if (count <= 0) currentSearchIndex = -1;
    else if (currentSearchIndex < 0 && addonSearchIndex >= 0) currentSearchIndex = addonSearchIndex;
    options.onSearchResults({
      resultIndex: currentSearchIndex,
      resultCount: count,
      limited: exactSearchCount === undefined && addonSearchCount >= options.getSearchHighlightLimit(),
    });
  }

  function ensureSearchWorker() {
    if (searchWorker) return searchWorker;
    const worker = new Worker(new URL("./terminalSearch.worker.ts", import.meta.url), { type: "module" });
    worker.onmessage = (event: MessageEvent<SearchWorkerResponse>) => {
      const response = event.data;
      if (response.id !== searchCountRequestId) return;
      if (response.type === "result") {
        searchSnapshotReadyId = response.id;
        exactSearchCount = response.count;
        if (exactSearchCount <= 0) currentSearchIndex = -1;
        else if (currentSearchIndex < 0) currentSearchIndex = Math.max(0, addonSearchIndex);
        else currentSearchIndex %= exactSearchCount;
        emitSearchResult();
        if (pendingJumpIndex !== undefined) {
          if (exactSearchCount <= 0 || pendingJumpIndex >= exactSearchCount) {
            pendingJumpIndex = undefined;
            requestNearbyHighlights();
          } else {
            searchWorker?.postMessage({ type: "locate", id: response.id, index: pendingJumpIndex });
          }
        } else requestNearbyHighlights();
        return;
      }
      if (response.type === "location") {
        if (pendingJumpIndex === undefined || response.index !== pendingJumpIndex) return;
        pendingJumpIndex = undefined;
        currentSearchIndex = response.index;
        searchAddon?.clearActiveDecoration();
        disposeDecorations(jumpDecorations);
        decorateMatch(response.row, response.offset, response.length, true, jumpDecorations);
        emitSearchResult();
        requestNearbyHighlights();
        return;
      }
      disposeDecorations(nearbyDecorations);
      for (const [index, row, offset, length] of response.locations) {
        if (index !== currentSearchIndex) decorateMatch(row, offset, length, false, nearbyDecorations);
      }
    };
    searchWorker = worker;
    return worker;
  }

  async function buildSearchSnapshot(requestId: number, term: string) {
    const instance = options.getTerminal();
    if (!instance || !options.isVisible() || requestId !== searchCountRequestId || term !== currentSearchTerm) return;
    const worker = ensureSearchWorker();
    worker.postMessage({
      type: "start",
      id: requestId,
      query: term,
      caseSensitive: currentSearchCaseSensitive,
      wholeWord: currentSearchWholeWord,
      regex: currentSearchRegex,
    });
    const buffer = instance.buffer.active;
    let segments: Array<[row: number, text: string, wrapsToNext: boolean]> = [];
    let sliceStartedAt = performance.now();
    for (let row = 0; row < buffer.length; row += 1) {
      if (!options.isVisible() || requestId !== searchCountRequestId || term !== currentSearchTerm) return;
      const line = buffer.getLine(row);
      if (line) {
        const nextLine = buffer.getLine(row + 1);
        const nextWraps = nextLine?.isWrapped === true;
        let value = line.translateToString(!nextWraps);
        // Match SearchAddon's handling of a wide character wrapping at the last column.
        const lastCell = line.getCell(line.length - 1);
        if (nextWraps && lastCell?.getCode() === 0 && lastCell.getWidth() === 1 && nextLine?.getCell(0)?.getWidth() === 2) {
          value = value.slice(0, -1);
        }
        segments.push([row, value, nextWraps]);
      }
      if (segments.length >= 512 || performance.now() - sliceStartedAt >= 4) {
        if (segments.length) worker.postMessage({ type: "chunk", id: requestId, segments });
        segments = [];
        await nextMainThreadSlice();
        sliceStartedAt = performance.now();
      }
    }
    if (segments.length) worker.postMessage({ type: "chunk", id: requestId, segments });
    if (requestId === searchCountRequestId && term === currentSearchTerm) {
      worker.postMessage({ type: "finish", id: requestId });
    }
  }

  function scheduleExactSearchCount(term: string, delay = 0, resetKnownCount = false) {
    window.clearTimeout(searchCountTimer);
    const requestId = ++searchCountRequestId;
    searchSnapshotReadyId = 0;
    if (resetKnownCount) exactSearchCount = undefined;
    searchCountTimer = window.setTimeout(() => {
      void buildSearchSnapshot(requestId, term);
    }, delay);
  }

  function search(
    term: string,
    previous = false,
    incremental = false,
    caseSensitive = false,
    wholeWord = false,
    regex = false,
  ) {
    if (!searchAddon || !term || userSelectionPointerActive) return false;
    allowSearchSelection();
    const queryChanged = term !== currentSearchTerm;
    const optionsChanged = caseSensitive !== currentSearchCaseSensitive
      || wholeWord !== currentSearchWholeWord
      || regex !== currentSearchRegex;
    const termChanged = queryChanged || optionsChanged;
    if (!termChanged && incremental) return addonSearchCount > 0;
    if (termChanged) {
      disposeDecorations(jumpDecorations);
      disposeDecorations(nearbyDecorations);
      if (optionsChanged) searchAddon.clearDecorations();
      currentSearchTerm = term;
      currentSearchCaseSensitive = caseSensitive;
      currentSearchWholeWord = wholeWord;
      currentSearchRegex = regex;
      currentSearchIndex = -1;
      addonSearchIndex = -1;
      addonSearchCount = 0;
      options.getTerminal()?.clearSelection();
      pendingSearchAction = "reset";
      scheduleExactSearchCount(term, 0, true);
    } else {
      disposeDecorations(jumpDecorations);
      pendingSearchAction = previous ? "previous" : "next";
    }
    const searchOpts = {
      caseSensitive,
      wholeWord,
      regex,
      incremental: optionsChanged ? false : incremental,
      decorations: searchDecorations(),
    };
    let found = false;
    try {
      found = previous ? searchAddon.findPrevious(term, searchOpts) : searchAddon.findNext(term, searchOpts);
    } catch {
      searchAddon.clearDecorations();
      addonSearchIndex = -1;
      addonSearchCount = 0;
      currentSearchIndex = -1;
      emitSearchResult();
    }
    pendingSearchAction = undefined;
    return found;
  }

  function jumpToSearchIndex(index: number) {
    const target = Math.trunc(index);
    const limit = options.getSearchHighlightLimit();
    const count = exactSearchCount ?? (addonSearchCount < limit ? addonSearchCount : undefined);
    if (userSelectionPointerActive || !currentSearchTerm || !Number.isFinite(target) || target < 0 || (count !== undefined && target >= count)) return false;
    allowSearchSelection();
    pendingJumpIndex = target;
    const worker = ensureSearchWorker();
    if (searchSnapshotReadyId === searchCountRequestId) {
      worker.postMessage({ type: "locate", id: searchCountRequestId, index: target });
    } else {
      scheduleExactSearchCount(currentSearchTerm, 0);
    }
    return true;
  }

  function clearSearch() {
    cancelSearchSelectionRestore();
    window.clearTimeout(searchCountTimer);
    searchCountRequestId += 1;
    currentSearchTerm = "";
    currentSearchCaseSensitive = false;
    currentSearchWholeWord = false;
    currentSearchRegex = false;
    currentSearchIndex = -1;
    exactSearchCount = undefined;
    addonSearchIndex = -1;
    addonSearchCount = 0;
    pendingSearchAction = undefined;
    pendingJumpIndex = undefined;
    searchSnapshotReadyId = 0;
    disposeDecorations(jumpDecorations);
    disposeDecorations(nearbyDecorations);
    searchAddon?.clearDecorations();
  }

  function attachToTerminal(instance: Terminal) {
    const limit = options.getSearchHighlightLimit();
    const addon = new SearchAddon({ highlightLimit: limit });
    guardAutomaticSearchRefresh(addon);
    instance.loadAddon(addon);
    addon.onDidChangeResults(({ resultIndex, resultCount }) => {
      addonSearchIndex = resultIndex;
      addonSearchCount = resultCount;
      const currentLimit = options.getSearchHighlightLimit();
      if (resultCount < currentLimit && pendingJumpIndex === undefined) {
        window.clearTimeout(searchCountTimer);
        searchCountRequestId += 1;
        exactSearchCount = resultCount;
      }
      if (pendingSearchAction === "reset") {
        currentSearchIndex = resultCount > 0 ? Math.max(0, resultIndex) : -1;
      } else if (pendingSearchAction === "next" || pendingSearchAction === "previous") {
        const knownCount = exactSearchCount ?? (resultCount < currentLimit ? resultCount : undefined);
        if (currentSearchIndex < 0) currentSearchIndex = resultIndex >= 0 ? resultIndex : 0;
        else if (knownCount && knownCount > 0) {
          const delta = pendingSearchAction === "previous" ? -1 : 1;
          currentSearchIndex = (currentSearchIndex + delta + knownCount) % knownCount;
        } else if (resultIndex >= 0) currentSearchIndex = resultIndex;
        else currentSearchIndex = Math.max(0, currentSearchIndex + (pendingSearchAction === "previous" ? -1 : 1));
      } else if (resultIndex >= 0) currentSearchIndex = resultIndex;
      emitSearchResult();
      requestNearbyHighlights();
    });
    searchAddon = addon;
  }

  function onWriteParsed() {
    const instance = options.getTerminal();
    if (protectUserSelection) cancelAutomaticSearchRefresh();
    if (instance && protectUserSelection && !userSelectionPointerActive) preserveUserSelection(instance);
    if (currentSearchTerm && options.isVisible()) scheduleExactSearchCount(currentSearchTerm, 400);
  }

  function onScroll() {
    if (!isViewportAtBottom()) cancelAutomaticSearchRefresh();
  }

  function onVisibilityChange(visible: boolean) {
    if (!visible) {
      window.clearTimeout(searchCountTimer);
      return;
    }
    if (currentSearchTerm) scheduleExactSearchCount(currentSearchTerm, 120);
  }

  function setUserSelectionEventActive(active: boolean) {
    userSelectionEventActive = active;
  }

  function isUserSelectionPointerActive() {
    return userSelectionPointerActive;
  }

  function dispose() {
    window.clearTimeout(searchCountTimer);
    cancelSearchSelectionRestore();
    searchCountRequestId += 1;
    searchWorker?.terminate();
    searchWorker = undefined;
    disposeDecorations(jumpDecorations);
    disposeDecorations(nearbyDecorations);
    clearProtectedSelection();
    searchAddon = undefined;
  }

  return {
    attachToTerminal,
    search,
    jumpToSearchIndex,
    clearSearch,
    beginUserSelection,
    finishUserSelection,
    allowSearchSelection,
    preserveUserSelection,
    captureUserSelection,
    clearProtectedSelection,
    setUserSelectionEventActive,
    isUserSelectionPointerActive,
    onWriteParsed,
    onScroll,
    onVisibilityChange,
    dispose,
  };
}
