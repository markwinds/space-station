<template>
  <aside class="nd-sidebar" :class="{ 'is-drawer': isMobile }">
    <!-- Header -->
    <div class="nd-sidebar-top">
      <button type="button" class="nd-home-logo" title="返回工作台" aria-label="返回工作台" @click="emit('go-home')">
        <img src="/pwa-icon-192.png" alt="Space Station" />
      </button>
      <div class="nd-brand-meta">
        <strong class="nd-brand-title">网络调试</strong>
        <small>{{ requests.length }} 个接口</small>
      </div>
      <button
        v-if="!isMobile"
        type="button"
        class="nd-collapse-btn"
        title="收起侧栏"
        aria-label="收起侧栏"
        @click="emit('collapse')"
      >
        <SidebarToggleIcon />
      </button>
      <button v-else type="button" class="nd-close-drawer" aria-label="关闭侧栏" @click="emit('collapse')">
        ×
      </button>
    </div>

    <!-- Primary Actions -->
    <div class="nd-sidebar-actions">
      <n-dropdown
        trigger="click"
        :options="newProtocolOptions"
        @select="handleNewProtocol('', $event)"
      >
        <button type="button" class="nd-act-primary">+ 新建 ▾</button>
      </n-dropdown>
      <button type="button" class="nd-act-secondary" title="导入 cURL 或 Postman 集合" @click="emit('open-import')">
        导入
      </button>
      <button type="button" class="nd-act-secondary" title="新建目录" @click="emit('create-folder', '')">
        + 目录
      </button>
    </div>

    <!-- Mode Switcher -->
    <div class="nd-sidebar-tabs">
      <button
        type="button"
        class="nd-stab"
        :class="{ active: mode === 'collections' }"
        @click="mode = 'collections'"
      >
        集合 <span class="nd-stab-cnt">{{ requests.length }}</span>
      </button>
      <button
        type="button"
        class="nd-stab"
        :class="{ active: mode === 'history' }"
        @click="mode = 'history'"
      >
        历史 <span class="nd-stab-cnt">{{ history.length }}</span>
      </button>
    </div>

    <!-- Search -->
    <div class="nd-sidebar-search">
      <input
        v-model="searchQuery"
        type="text"
        class="nd-search-input"
        :placeholder="mode === 'collections' ? '搜索接口名称或 URL…' : '搜索历史记录…'"
      />
      <button v-if="searchQuery" type="button" class="nd-search-clear" @click="searchQuery = ''">×</button>
    </div>

    <!-- Content List -->
    <div class="nd-sidebar-scroll">
      <!-- COLLECTIONS TREE -->
      <template v-if="mode === 'collections'">
        <div v-if="loading" class="nd-empty-hint">加载中…</div>
        <div v-else-if="visibleTreeRows.length === 0" class="nd-empty-hint">
          <template v-if="searchQuery.trim()">没有找到匹配的接口</template>
          <template v-else>
            暂无保存的接口。<br />点击上方「+ 新建」或「导入」开始。
          </template>
        </div>
        <div v-else class="nd-tree-list">
          <template v-for="row in visibleTreeRows" :key="row.key">
            <!-- Folder Row -->
            <div
              v-if="row.kind === 'folder'"
              class="nd-tree-row nd-tree-row--folder"
              :style="{ paddingLeft: `${10 + row.depth * 14}px` }"
              @click="toggleFolder(row.folder.id)"
            >
              <span class="nd-chevron" :class="{ open: isFolderExpanded(row.folder.id) }">▸</span>
              <span class="nd-folder-icon">📁</span>
              <span class="nd-row-label">{{ row.folder.name }}</span>
              <span class="nd-folder-count">{{ row.count }}</span>
              <div class="nd-row-menu" @click.stop>
                <n-dropdown
                  trigger="click"
                  :options="folderMenuOptions()"
                  @select="handleFolderAction(row.folder, $event)"
                >
                  <button type="button" class="nd-more-btn" aria-label="目录操作">···</button>
                </n-dropdown>
              </div>
            </div>

            <!-- Request Row -->
            <div
              v-else
              class="nd-tree-row nd-tree-row--req"
              :class="{ active: activeSavedRequestId === row.request.id }"
              :style="{ paddingLeft: `${12 + row.depth * 14}px` }"
              :title="`${row.request.method} ${row.request.url}`"
              @click="emit('open-request', row.request)"
            >
              <span class="nd-method-tag" :style="{ color: methodColor(row.request.method, row.request.protocol) }">
                {{ displayProtocolBadge(row.request.method, row.request.protocol) }}
              </span>
              <span class="nd-row-label">{{ row.request.name }}</span>
              <div class="nd-row-menu" @click.stop>
                <n-dropdown
                  trigger="click"
                  :options="requestMenuOptions()"
                  @select="handleRequestAction(row.request, $event)"
                >
                  <button type="button" class="nd-more-btn" aria-label="接口操作">···</button>
                </n-dropdown>
              </div>
            </div>
          </template>
        </div>
      </template>

      <!-- HISTORY LIST -->
      <template v-else>
        <div v-if="history.length > 0" class="nd-history-bar">
          <span>最近 {{ filteredHistory.length }} 条</span>
          <button type="button" class="nd-clear-history-btn" @click="emit('clear-history')">清空历史</button>
        </div>

        <div v-if="filteredHistory.length === 0" class="nd-empty-hint">
          {{ searchQuery.trim() ? "没有匹配的历史记录" : "发送请求后将自动记录在这里" }}
        </div>

        <div v-else class="nd-history-list">
          <div
            v-for="item in filteredHistory"
            :key="item.id"
            class="nd-history-row"
            @click="emit('open-history', item)"
          >
            <div class="nd-history-top">
              <span class="nd-method-tag" :style="{ color: methodColor(item.method) }">
                {{ shortMethod(item.method) }}
              </span>
              <span
                v-if="item.statusCode > 0"
                class="nd-hist-status"
                :style="{ color: statusColor(item.statusCode) }"
              >
                {{ item.statusCode }}
              </span>
              <span v-else class="nd-hist-status nd-hist-status--err">ERR</span>
              <span class="nd-hist-time">{{ formatRelativeTime(item.createdAt) }}</span>
              <div class="nd-hist-actions" @click.stop>
                <button
                  type="button"
                  class="nd-hist-btn"
                  title="保存到集合"
                  @click="emit('save-history-item', item)"
                >
                  收藏
                </button>
                <button
                  type="button"
                  class="nd-hist-btn nd-hist-btn--del"
                  title="删除记录"
                  @click="emit('delete-history-item', item.id)"
                >
                  ×
                </button>
              </div>
            </div>
            <div class="nd-history-url" :title="item.url">{{ item.url || "(空地址)" }}</div>
            <div class="nd-history-meta">
              <span>{{ formatDuration(item.durationMs) }}</span>
              <span v-if="item.responseSize > 0">{{ formatBytes(item.responseSize) }}</span>
              <span v-if="item.error" class="nd-hist-err-text">{{ item.error }}</span>
            </div>
          </div>
        </div>
      </template>
    </div>
  </aside>
</template>

<script setup lang="ts">
import { NDropdown, type DropdownOption } from "naive-ui";
import { computed, ref } from "vue";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import {
  displayProtocolBadge,
  formatBytes,
  formatDuration,
  methodColor,
  statusColor,
  type NetDebugCollection,
  type NetDebugHistoryItem,
  type NetDebugProtocol,
  type NetDebugSavedRequest,
} from "./types";

const props = defineProps<{
  collections: NetDebugCollection[];
  requests: NetDebugSavedRequest[];
  history: NetDebugHistoryItem[];
  activeSavedRequestId: string | null;
  loading: boolean;
  isMobile: boolean;
}>();

const emit = defineEmits<{
  (e: "go-home"): void;
  (e: "collapse"): void;
  (e: "new-request", payload: { collectionId: string; protocol: NetDebugProtocol }): void;
  (e: "open-import"): void;
  (e: "create-folder", parentId: string): void;
  (e: "rename-folder", folder: NetDebugCollection): void;
  (e: "delete-folder", folder: NetDebugCollection): void;
  (e: "open-request", req: NetDebugSavedRequest): void;
  (e: "duplicate-request", req: NetDebugSavedRequest): void;
  (e: "rename-request", req: NetDebugSavedRequest): void;
  (e: "delete-request", req: NetDebugSavedRequest): void;
  (e: "open-history", item: NetDebugHistoryItem): void;
  (e: "save-history-item", item: NetDebugHistoryItem): void;
  (e: "delete-history-item", id: string): void;
  (e: "clear-history"): void;
}>();

const mode = ref<"collections" | "history">("collections");
const searchQuery = ref("");
const collapsedFolders = ref<Record<string, boolean>>({});

type TreeRow =
  | { kind: "folder"; key: string; depth: number; folder: NetDebugCollection; count: number }
  | { kind: "request"; key: string; depth: number; request: NetDebugSavedRequest };

function isFolderExpanded(id: string): boolean {
  if (searchQuery.value.trim()) return true;
  return !collapsedFolders.value[id];
}

function toggleFolder(id: string) {
  collapsedFolders.value[id] = !collapsedFolders.value[id];
}

function shortMethod(method: string): string {
  const m = method.toUpperCase();
  if (m === "DELETE") return "DEL";
  if (m === "OPTIONS") return "OPT";
  if (m === "PATCH") return "PAT";
  return m.slice(0, 4);
}

const visibleTreeRows = computed<TreeRow[]>(() => {
  const q = searchQuery.value.trim().toLowerCase();
  const childrenMap = new Map<string, NetDebugCollection[]>();
  const reqMap = new Map<string, NetDebugSavedRequest[]>();
  const validFolderIds = new Set(props.collections.map((c) => c.id));

  for (const col of props.collections) {
    const pid = validFolderIds.has(col.parentId) ? col.parentId : "";
    const list = childrenMap.get(pid) || [];
    list.push(col);
    childrenMap.set(pid, list);
  }

  for (const req of props.requests) {
    if (q) {
      const hit =
        req.name.toLowerCase().includes(q) ||
        req.url.toLowerCase().includes(q) ||
        req.method.toLowerCase().includes(q);
      if (!hit) continue;
    }
    const cid = validFolderIds.has(req.collectionId) ? req.collectionId : "";
    const list = reqMap.get(cid) || [];
    list.push(req);
    reqMap.set(cid, list);
  }

  const countSubtree = (folderId: string): number => {
    let total = (reqMap.get(folderId) || []).length;
    for (const child of childrenMap.get(folderId) || []) {
      total += countSubtree(child.id);
    }
    return total;
  };

  const rows: TreeRow[] = [];

  const walk = (parentId: string, depth: number) => {
    const folders = childrenMap.get(parentId) || [];
    for (const folder of folders) {
      const subCount = countSubtree(folder.id);
      if (q && subCount === 0 && !folder.name.toLowerCase().includes(q)) continue;
      rows.push({ kind: "folder", key: `f-${folder.id}`, depth, folder, count: subCount });
      if (isFolderExpanded(folder.id)) {
        walk(folder.id, depth + 1);
      }
    }
    const reqs = reqMap.get(parentId) || [];
    for (const req of reqs) {
      rows.push({ kind: "request", key: `r-${req.id}`, depth, request: req });
    }
  };

  walk("", 0);
  return rows;
});

const filteredHistory = computed(() => {
  const q = searchQuery.value.trim().toLowerCase();
  if (!q) return props.history;
  return props.history.filter(
    (item) =>
      item.url.toLowerCase().includes(q) ||
      item.method.toLowerCase().includes(q) ||
      String(item.statusCode).includes(q),
  );
});

const newProtocolOptions: DropdownOption[] = [
  { label: "HTTP / HTTPS 请求", key: "http" },
  { label: "WebSocket (WS / WSS)", key: "ws" },
  { label: "SSE 事件流 (EventStream)", key: "sse" },
  { label: "TCP / TLS / UDP Socket", key: "socket" },
];

function handleNewProtocol(collectionId: string, protocol: string) {
  emit("new-request", { collectionId, protocol: protocol as NetDebugProtocol });
}

function folderMenuOptions(): DropdownOption[] {
  return [
    { label: "新建 HTTP 请求", key: "new-http" },
    { label: "新建 WebSocket", key: "new-ws" },
    { label: "新建 SSE 流", key: "new-sse" },
    { label: "新建 TCP/UDP Socket", key: "new-socket" },
    { type: "divider", key: "d0" },
    { label: "新建子目录", key: "new-sub" },
    { label: "重命名目录", key: "rename" },
    { type: "divider", key: "d1" },
    { label: "删除目录", key: "delete" },
  ];
}

function requestMenuOptions(): DropdownOption[] {
  return [
    { label: "复制副本", key: "duplicate" },
    { label: "重命名 / 移动", key: "rename" },
    { type: "divider", key: "d1" },
    { label: "删除接口", key: "delete" },
  ];
}

function handleFolderAction(folder: NetDebugCollection, action: string) {
  if (action === "new-http") emit("new-request", { collectionId: folder.id, protocol: "http" });
  else if (action === "new-ws") emit("new-request", { collectionId: folder.id, protocol: "ws" });
  else if (action === "new-sse") emit("new-request", { collectionId: folder.id, protocol: "sse" });
  else if (action === "new-socket") emit("new-request", { collectionId: folder.id, protocol: "socket" });
  else if (action === "new-sub") emit("create-folder", folder.id);
  else if (action === "rename") emit("rename-folder", folder);
  else if (action === "delete") emit("delete-folder", folder);
}

function handleRequestAction(req: NetDebugSavedRequest, action: string) {
  if (action === "duplicate") emit("duplicate-request", req);
  else if (action === "rename") emit("rename-request", req);
  else if (action === "delete") emit("delete-request", req);
}

function formatRelativeTime(iso: string): string {
  if (!iso) return "";
  const ts = Date.parse(iso);
  if (!Number.isFinite(ts)) return "";
  const diffSec = Math.max(0, Math.floor((Date.now() - ts) / 1000));
  if (diffSec < 60) return "刚刚";
  if (diffSec < 3600) return `${Math.floor(diffSec / 60)} 分钟前`;
  if (diffSec < 86400) return `${Math.floor(diffSec / 3600)} 小时前`;
  const d = new Date(ts);
  return `${d.getMonth() + 1}/${d.getDate()} ${String(d.getHours()).padStart(2, "0")}:${String(d.getMinutes()).padStart(2, "0")}`;
}
</script>

<style scoped>
.nd-sidebar {
  width: 272px;
  flex-shrink: 0;
  display: flex;
  flex-direction: column;
  height: 100%;
  background: #f8fafc;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  user-select: none;
}

.nd-sidebar.is-drawer {
  position: fixed;
  top: 0;
  left: 0;
  bottom: 0;
  z-index: 40;
  width: min(84vw, 300px);
  box-shadow: 0 12px 36px rgba(15, 23, 42, 0.18);
}

.nd-sidebar-top {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: calc(10px + env(safe-area-inset-top, 0px)) 12px 10px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
}

.nd-home-logo {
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

.nd-home-logo img {
  width: 100%;
  height: 100%;
  display: block;
}

.nd-brand-meta {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  line-height: 1.25;
}

.nd-brand-title {
  font-size: 14px;
  font-weight: 700;
  color: #0f172a;
}

.nd-brand-meta small {
  font-size: 11.5px;
  color: #64748b;
}

.nd-collapse-btn,
.nd-close-drawer {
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

.nd-collapse-btn:hover,
.nd-close-drawer:hover {
  background: rgba(15, 23, 42, 0.06);
  color: #0f172a;
}

.nd-sidebar-actions {
  display: flex;
  gap: 6px;
  padding: 10px 10px 8px;
}

.nd-act-primary {
  flex: 1;
  height: 30px;
  border: none;
  border-radius: 6px;
  background: #2563eb;
  color: #ffffff;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
}

.nd-act-primary:hover {
  background: #1d4ed8;
}

.nd-act-secondary {
  height: 30px;
  padding: 0 9px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
}

.nd-act-secondary:hover {
  background: #f1f5f9;
}

.nd-sidebar-tabs {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 4px;
  margin: 0 10px 8px;
  padding: 3px;
  background: #e2e8f0;
  border-radius: 7px;
}

.nd-stab {
  border: none;
  background: transparent;
  border-radius: 5px;
  padding: 5px 8px;
  font-size: 12.5px;
  font-weight: 500;
  color: #475569;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 5px;
}

.nd-stab.active {
  background: #ffffff;
  color: #0f172a;
  font-weight: 600;
  box-shadow: 0 1px 2px rgba(15, 23, 42, 0.08);
}

.nd-stab-cnt {
  font-size: 11px;
  color: #64748b;
}

.nd-sidebar-search {
  position: relative;
  padding: 0 10px 8px;
}

.nd-search-input {
  width: 100%;
  height: 30px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  padding: 0 26px 0 9px;
  font-size: 12.5px;
  color: #0f172a;
  outline: none;
}

.nd-search-input:focus {
  border-color: #2563eb;
}

.nd-search-clear {
  position: absolute;
  right: 14px;
  top: 4px;
  border: none;
  background: transparent;
  color: #94a3b8;
  font-size: 15px;
  cursor: pointer;
}

.nd-sidebar-scroll {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  padding: 0 6px 12px;
}

.nd-empty-hint {
  padding: 28px 14px;
  text-align: center;
  font-size: 12.5px;
  color: #94a3b8;
  line-height: 1.6;
}

.nd-tree-list {
  display: flex;
  flex-direction: column;
  gap: 1px;
}

.nd-tree-row {
  display: flex;
  align-items: center;
  gap: 6px;
  height: 32px;
  padding-right: 6px;
  border-radius: 6px;
  cursor: pointer;
  font-size: 13px;
  color: #334155;
}

.nd-tree-row:hover {
  background: rgba(15, 23, 42, 0.05);
}

.nd-tree-row.active {
  background: rgba(37, 99, 235, 0.1);
  color: #1d4ed8;
  font-weight: 600;
}

.nd-chevron {
  font-size: 11px;
  color: #94a3b8;
  transition: transform 0.12s;
  width: 12px;
  text-align: center;
  flex-shrink: 0;
}

.nd-chevron.open {
  transform: rotate(90deg);
}

.nd-folder-icon {
  font-size: 13px;
  flex-shrink: 0;
}

.nd-folder-count {
  font-size: 11px;
  color: #94a3b8;
  flex-shrink: 0;
}

.nd-method-tag {
  font-size: 10.5px;
  font-weight: 700;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  width: 34px;
  flex-shrink: 0;
}

.nd-row-label {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.nd-row-menu {
  opacity: 0;
  flex-shrink: 0;
}

.nd-tree-row:hover .nd-row-menu,
.nd-tree-row.active .nd-row-menu {
  opacity: 1;
}

.nd-more-btn {
  border: none;
  background: transparent;
  color: #64748b;
  width: 22px;
  height: 22px;
  border-radius: 4px;
  cursor: pointer;
  font-weight: 700;
}

.nd-more-btn:hover {
  background: rgba(15, 23, 42, 0.08);
  color: #0f172a;
}

.nd-history-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 2px 6px 6px;
  font-size: 11.5px;
  color: #64748b;
}

.nd-clear-history-btn {
  border: none;
  background: transparent;
  color: #dc2626;
  font-size: 11.5px;
  cursor: pointer;
  padding: 2px 5px;
  border-radius: 4px;
}

.nd-clear-history-btn:hover {
  background: rgba(220, 38, 38, 0.08);
}

.nd-history-list {
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.nd-history-row {
  padding: 7px 8px;
  border-radius: 6px;
  border: 1px solid transparent;
  background: #ffffff;
  cursor: pointer;
  display: flex;
  flex-direction: column;
  gap: 3px;
}

.nd-history-row:hover {
  border-color: rgba(37, 99, 235, 0.25);
  background: #f8fbff;
}

.nd-history-top {
  display: flex;
  align-items: center;
  gap: 6px;
}

.nd-hist-status {
  font-size: 11px;
  font-weight: 700;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-hist-status--err {
  color: #dc2626;
}

.nd-hist-time {
  margin-left: auto;
  font-size: 11px;
  color: #94a3b8;
}

.nd-hist-actions {
  display: none;
  align-items: center;
  gap: 3px;
}

.nd-history-row:hover .nd-hist-time {
  display: none;
}

.nd-history-row:hover .nd-hist-actions {
  display: inline-flex;
  margin-left: auto;
}

.nd-hist-btn {
  border: none;
  background: rgba(37, 99, 235, 0.1);
  color: #2563eb;
  font-size: 11px;
  padding: 1px 6px;
  border-radius: 4px;
  cursor: pointer;
}

.nd-hist-btn--del {
  background: rgba(220, 38, 38, 0.08);
  color: #dc2626;
}

.nd-history-url {
  font-size: 12px;
  color: #1e293b;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.nd-history-meta {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 11px;
  color: #94a3b8;
}

.nd-hist-err-text {
  color: #dc2626;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

@media (hover: none) {
  .nd-tree-row {
    min-height: 36px;
    height: auto;
    padding-top: 2px;
    padding-bottom: 2px;
  }

  .nd-row-menu {
    opacity: 1;
  }

  .nd-more-btn {
    width: 34px;
    height: 34px;
    font-size: 14px;
  }

  .nd-history-row:hover .nd-hist-time {
    display: inline;
  }

  .nd-hist-actions {
    display: inline-flex;
    margin-left: 4px;
    gap: 4px;
  }

  .nd-hist-btn {
    min-height: 32px;
    min-width: 32px;
    padding: 0 8px;
    font-size: 12px;
  }
}
</style>
