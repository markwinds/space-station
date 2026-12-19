import { useMessage } from "naive-ui";
import { computed, nextTick, reactive, ref, watch } from "vue";
import type { SharedCommandSnippet } from "@/api";
import {
  persistCommandSnippets,
  useCommandSnippetReorder,
  useCommandSnippets,
  useSharedCommandSnippetLibrary,
  type CommandSnippet,
  type SnippetAction,
} from "@/utils/commandSnippets";
import type { WebTerminalHandle } from "./WebTerminal.types";

export interface UseTerminalSnippetsOptions {
  quickStorageKey: string;
  trimCommand?: boolean;
  getActiveTerminalHandle: () => WebTerminalHandle | undefined;
}

function createSnippetId(): string {
  return window.crypto?.randomUUID?.() || `${Date.now()}-${Math.random().toString(16).slice(2)}`;
}

export function snippetContentsMatch(
  left: Pick<CommandSnippet, "name" | "command" | "action">,
  right: Pick<CommandSnippet, "name" | "command" | "action">,
): boolean {
  return left.name === right.name && left.command === right.command && left.action === right.action;
}

export function useTerminalSnippets(options: UseTerminalSnippetsOptions) {
  const message = useMessage();
  const snippets = useCommandSnippets();
  const showSnippets = ref(false);
  const showQuickSnippets = ref(localStorage.getItem(options.quickStorageKey) !== "false");
  const snippetLibraryTab = ref<"local" | "shared">("local");
  const editingSnippetId = ref("");
  const sharedActionId = ref("");
  const snippetDraft = reactive<{ name: string; command: string; pinned: boolean; action: SnippetAction }>({
    name: "",
    command: "",
    pinned: true,
    action: "run",
  });

  const pinnedSnippets = computed(() => snippets.value.filter((snippet) => snippet.pinned !== false));

  const {
    librarySnippets,
    libraryLoading,
    refreshSharedSnippets,
    storeSharedSnippet,
    removeSharedSnippet,
  } = useSharedCommandSnippetLibrary();

  const reorder = useCommandSnippetReorder(snippets, ".terminal-snippet-row[data-snippet-id]");

  watch(showSnippets, (visible) => {
    if (visible) void loadSharedSnippetLibrary(true);
  });

  function persistSnippets() {
    persistCommandSnippets(snippets.value);
  }

  function localShareStatus(snippet: CommandSnippet) {
    const shared = librarySnippets.value.find((item) => item.id === snippet.id);
    if (!shared) return "存入共享";
    return snippetContentsMatch(snippet, shared) ? "已共享" : "更新共享";
  }

  function sharedImportStatus(snippet: SharedCommandSnippet) {
    const local = snippets.value.find((item) => item.id === snippet.id)
      ?? snippets.value.find((item) => snippetContentsMatch(item, snippet));
    if (!local) return "添加到本地";
    return snippetContentsMatch(local, snippet) ? "已在本地" : "更新本地";
  }

  async function loadSharedSnippetLibrary(force = false) {
    try {
      await refreshSharedSnippets(force);
    } catch (error) {
      message.error(error instanceof Error ? error.message : "共享片段读取失败");
    }
  }

  async function storeSnippetInLibrary(snippet: CommandSnippet) {
    const duplicate = librarySnippets.value.find((item) => item.id !== snippet.id && snippetContentsMatch(item, snippet));
    if (duplicate) {
      message.info(`共享库已有相同片段“${duplicate.name}”`);
      return;
    }
    const updating = librarySnippets.value.some((item) => item.id === snippet.id);
    sharedActionId.value = snippet.id;
    try {
      await storeSharedSnippet(snippet);
      message.success(updating ? "共享片段已更新" : "片段已存入共享库");
    } catch (error) {
      message.error(error instanceof Error ? error.message : "共享片段保存失败");
    } finally {
      sharedActionId.value = "";
    }
  }

  function addSharedSnippetToLocal(snippet: SharedCommandSnippet) {
    const localIndex = snippets.value.findIndex((item) => item.id === snippet.id);
    if (localIndex >= 0) {
      const local = snippets.value[localIndex];
      snippets.value[localIndex] = { ...snippet, pinned: local.pinned !== false };
      message.success("本地片段已更新");
    } else {
      const duplicate = snippets.value.find((item) => snippetContentsMatch(item, snippet));
      if (duplicate) {
        message.info(`本地已有相同片段“${duplicate.name}”`);
        return;
      }
      snippets.value.push({ ...snippet, pinned: true });
      message.success("已添加到本地片段");
    }
    persistSnippets();
  }

  async function deleteSnippetFromLibrary(id: string) {
    sharedActionId.value = id;
    try {
      await removeSharedSnippet(id);
      message.success("已从共享库删除；本地片段不受影响");
    } catch (error) {
      message.error(error instanceof Error ? error.message : "共享片段删除失败");
    } finally {
      sharedActionId.value = "";
    }
  }

  function cancelSnippetEdit() {
    editingSnippetId.value = "";
    Object.assign(snippetDraft, { name: "", command: "", pinned: true, action: "run" as SnippetAction });
  }

  function saveSnippet() {
    if (!snippetDraft.name.trim() || !snippetDraft.command.trim()) {
      message.warning("名称和命令不能为空");
      return;
    }
    const value: CommandSnippet = {
      id: editingSnippetId.value || createSnippetId(),
      name: snippetDraft.name.trim(),
      command: options.trimCommand ? snippetDraft.command.trim() : snippetDraft.command,
      pinned: snippetDraft.pinned,
      action: snippetDraft.action,
    };
    if (editingSnippetId.value) {
      snippets.value = snippets.value.map((snippet) => snippet.id === editingSnippetId.value ? value : snippet);
    } else {
      snippets.value.push(value);
    }
    cancelSnippetEdit();
    persistSnippets();
  }

  function editSnippet(snippet: CommandSnippet) {
    editingSnippetId.value = snippet.id;
    Object.assign(snippetDraft, {
      name: snippet.name,
      command: snippet.command,
      pinned: snippet.pinned !== false,
      action: snippet.action,
    });
  }

  function deleteSnippet(id: string) {
    snippets.value = snippets.value.filter((item) => item.id !== id);
    if (editingSnippetId.value === id) cancelSnippetEdit();
    persistSnippets();
  }

  function openSnippets() {
    showSnippets.value = true;
  }

  function quickSaveSnippet(command: string, name?: string) {
    const normalized = options.trimCommand ? command.trim() : command;
    if (!normalized.trim()) return;
    const existing = snippets.value.find((item) => item.command === normalized);
    if (existing) {
      message.info(`命令片段已存在：「${existing.name}」`);
      return;
    }
    const finalName = (name?.trim() || normalized.split(/\r?\n/)[0]?.trim() || "AI 命令").slice(0, 32);
    snippets.value.push({
      id: createSnippetId(),
      name: finalName,
      command: normalized,
      pinned: true,
      action: "insert",
    });
    persistSnippets();
    message.success(`已保存片段「${finalName}」`);
  }

  function toggleQuickSnippets() {
    showQuickSnippets.value = !showQuickSnippets.value;
    localStorage.setItem(options.quickStorageKey, String(showQuickSnippets.value));
    nextTick(() => {
      const handle = options.getActiveTerminalHandle();
      handle?.fit();
      handle?.focus();
    });
  }

  return {
    snippets,
    pinnedSnippets,
    showSnippets,
    showQuickSnippets,
    snippetLibraryTab,
    snippetDraft,
    editingSnippetId,
    sharedActionId,
    librarySnippets,
    libraryLoading,
    ...reorder,
    persistSnippets,
    localShareStatus,
    sharedImportStatus,
    loadSharedSnippetLibrary,
    storeSnippetInLibrary,
    addSharedSnippetToLocal,
    deleteSnippetFromLibrary,
    saveSnippet,
    editSnippet,
    cancelSnippetEdit,
    deleteSnippet,
    openSnippets,
    quickSaveSnippet,
    toggleQuickSnippets,
  };
}
