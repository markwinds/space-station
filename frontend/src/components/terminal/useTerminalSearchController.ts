import { useMessage } from "naive-ui";
import { nextTick, ref, watch } from "vue";
import type { WebTerminalHandle, WebTerminalSearchResult } from "./WebTerminal.types";

export interface SearchableTerminalPane {
  id: string;
  terminalView?: WebTerminalHandle;
  searchResultIndex: number;
  searchResultCount: number;
  searchResultLimited: boolean;
}

export interface UseTerminalSearchControllerOptions<T extends SearchableTerminalPane> {
  getActivePane: () => T | undefined;
  getAllPanes: () => T[];
  isTerminalVisible?: () => boolean;
  isLineNumbersEnabled: () => boolean;
  searchHighlightLimit?: number;
  clearQueryOnClose?: boolean;
  onFocusActive?: (pane: T) => void;
}

export function useTerminalSearchController<T extends SearchableTerminalPane>(
  options: UseTerminalSearchControllerOptions<T>,
) {
  const message = useMessage();
  const highlightLimit = options.searchHighlightLimit ?? 1000;
  const showSearch = ref(false);
  const searchQuery = ref("");
  const searchCaseSensitive = ref(false);
  const searchWholeWord = ref(false);
  const searchRegex = ref(false);
  const searchTargetIndex = ref<number | null>(null);
  const searchIndexEditing = ref(false);
  const searchInput = ref<{ focus: () => void } | null>(null);
  let searchInputTimer: number | undefined;

  function cancelPendingSearch() {
    if (!searchInputTimer) return;
    window.clearTimeout(searchInputTimer);
    searchInputTimer = undefined;
  }

  function resetSearchResults(pane?: T) {
    if (!pane) return;
    pane.searchResultIndex = -1;
    pane.searchResultCount = 0;
    pane.searchResultLimited = false;
    if (pane.id === options.getActivePane()?.id) searchTargetIndex.value = null;
  }

  function updateSearchResults(pane: T, event: WebTerminalSearchResult) {
    pane.searchResultIndex = event.resultIndex;
    pane.searchResultCount = event.resultCount;
    pane.searchResultLimited = event.limited;
    if (pane.id === options.getActivePane()?.id && !searchIndexEditing.value) {
      searchTargetIndex.value = event.resultIndex >= 0 ? event.resultIndex + 1 : null;
    }
  }

  function searchTerminal(previous: boolean, incremental = false) {
    cancelPendingSearch();
    const pane = options.getActivePane();
    if (!pane || !searchQuery.value) return;
    pane.terminalView?.search(
      searchQuery.value,
      previous,
      incremental,
      searchCaseSensitive.value,
      searchWholeWord.value,
      searchRegex.value,
    );
  }

  function openSearch() {
    showSearch.value = true;
    const active = options.getActivePane();
    searchTargetIndex.value = active && active.searchResultIndex >= 0 ? active.searchResultIndex + 1 : null;
    nextTick(() => {
      searchInput.value?.focus();
      if (searchQuery.value) searchTerminal(true, true);
    });
  }

  function closeSearch() {
    cancelPendingSearch();
    showSearch.value = false;
    if (options.clearQueryOnClose) searchQuery.value = "";
    options.getAllPanes().forEach((pane) => {
      pane.terminalView?.clearSearch();
      resetSearchResults(pane);
    });
    const active = options.getActivePane();
    if (active) {
      if (options.onFocusActive) options.onFocusActive(active);
      else active.terminalView?.focus();
    }
  }

  function toggleSearch() {
    if (showSearch.value) closeSearch();
    else openSearch();
  }

  function jumpToSearchIndex() {
    const pane = options.getActivePane();
    const target = Math.trunc(Number(searchTargetIndex.value));
    if (!pane || !Number.isFinite(target) || target < 1 || target > pane.searchResultCount) {
      message.warning(pane?.searchResultCount ? `请输入 1 到 ${pane.searchResultCount} 之间的序号` : "当前没有搜索结果");
      return;
    }
    if (!pane.terminalView?.jumpToSearchIndex(target - 1)) {
      message.warning("搜索索引尚未准备完成，请稍后重试");
    }
  }

  function searchCountText(pane: T) {
    const current = pane.searchResultIndex >= 0 ? String(pane.searchResultIndex + 1) : pane.searchResultCount ? "?" : "0";
    const total = pane.searchResultLimited ? `${highlightLimit}+` : String(pane.searchResultCount);
    return `${current}/${total}`;
  }

  function syncActivePaneSearch(pane?: T) {
    if (!showSearch.value || !pane) return;
    searchTargetIndex.value = pane.searchResultIndex >= 0 ? pane.searchResultIndex + 1 : null;
    if (searchQuery.value) nextTick(() => searchTerminal(true, true));
  }

  function handleTerminalShortcut(event: KeyboardEvent): boolean {
    if (event.key === "Escape" && showSearch.value) {
      event.preventDefault();
      event.stopPropagation();
      closeSearch();
      return true;
    }
    const active = options.getActivePane();
    if (!active || (options.isTerminalVisible && !options.isTerminalVisible())) return false;
    const key = event.key.toLowerCase();
    const isMetaShortcut = event.metaKey && !event.ctrlKey && !event.altKey;
    const isCtrlShiftShortcut = event.ctrlKey && event.shiftKey && !event.altKey && !event.metaKey;
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "f") {
      event.preventDefault();
      event.stopPropagation();
      toggleSearch();
      return true;
    }
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "g" && options.isLineNumbersEnabled()) {
      event.preventDefault();
      event.stopPropagation();
      active.terminalView?.openGotoLine();
      return true;
    }
    return false;
  }

  watch([searchQuery, searchCaseSensitive, searchWholeWord, searchRegex], ([value]) => {
    if (!showSearch.value) return;
    cancelPendingSearch();
    const active = options.getActivePane();
    if (!value) {
      active?.terminalView?.clearSearch();
      resetSearchResults(active);
      return;
    }
    searchInputTimer = window.setTimeout(() => searchTerminal(true, true), 200);
  });

  function disposeSearch() {
    cancelPendingSearch();
  }

  return {
    showSearch,
    searchQuery,
    searchCaseSensitive,
    searchWholeWord,
    searchRegex,
    searchTargetIndex,
    searchIndexEditing,
    searchInput,
    highlightLimit,
    openSearch,
    closeSearch,
    toggleSearch,
    searchTerminal,
    cancelPendingSearch,
    resetSearchResults,
    updateSearchResults,
    jumpToSearchIndex,
    searchCountText,
    syncActivePaneSearch,
    handleTerminalShortcut,
    disposeSearch,
  };
}
