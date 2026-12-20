<template>
  <div class="nd-workspace" :class="{ 'is-mobile': isMobile }">
    <div
      v-if="isMobile && showSidebar"
      class="nd-mobile-backdrop"
      @click="showSidebar = false"
    />

    <!-- Left Sidebar -->
    <NetDebugSidebar
      v-show="showSidebar"
      :collections="collections"
      :requests="savedRequests"
      :history="historyItems"
      :active-saved-request-id="activeTab?.savedRequestId ?? null"
      :loading="loadingWorkspace"
      :is-mobile="isMobile"
      @go-home="goHome"
      @collapse="showSidebar = false"
      @new-request="handleNewRequest"
      @open-import="showImportModal = true"
      @create-folder="openCreateFolder"
      @rename-folder="openRenameFolder"
      @delete-folder="confirmDeleteFolder"
      @open-request="openSavedRequest"
      @duplicate-request="duplicateSavedRequest"
      @rename-request="openRenameSavedRequest"
      @delete-request="confirmDeleteSavedRequest"
      @open-history="openHistoryItem"
      @save-history-item="openSaveHistoryItem"
      @delete-history-item="handleDeleteHistoryItem"
      @clear-history="confirmClearHistory"
    />

    <!-- Main Workbench -->
    <div class="nd-main">
      <!-- Top Bar: Sidebar Toggle + Multi-Tabs + Environment + Tools -->
      <header class="nd-topbar">
        <button
          v-if="!showSidebar"
          type="button"
          class="nd-top-icon-btn"
          title="展开侧栏"
          aria-label="展开侧栏"
          @click="showSidebar = true"
        >
          <SidebarToggleIcon />
        </button>

        <button
          v-if="!showSidebar || isMobile"
          type="button"
          class="nd-top-icon-btn"
          title="返回工作台"
          aria-label="返回工作台"
          @click="goHome"
        >
          <svg viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
            <path d="M3 10.5 12 3l9 7.5" />
            <path d="M5 9.5V20a1 1 0 0 0 1 1h4.5v-6h3v6H18a1 1 0 0 0 1-1V9.5" />
          </svg>
        </button>

        <button
          v-if="!showSidebar || isMobile"
          type="button"
          class="ss-cmdp-trigger nd-cmdp-btn"
          title="快速搜索与切换工具 (⌘K)"
          aria-label="打开命令面板"
          @click="openCommandPalette"
        >
          <svg viewBox="0 0 24 24" width="14" height="14" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
            <circle cx="11" cy="11" r="7" />
            <path d="m20 20-3.5-3.5" />
          </svg>
          <kbd>⌘K</kbd>
        </button>

        <!-- Tabs Strip -->
        <div class="nd-tabs-strip" role="tablist">
          <div
            v-for="tab in tabs"
            :key="tab.tabId"
            role="tab"
            class="nd-tab-item"
            :class="{ active: tab.tabId === activeTabId }"
            :title="`${tab.draft.method} ${tab.draft.url || tab.draft.name}`"
            @click="activeTabId = tab.tabId"
            @auxclick.middle.prevent="closeTab(tab.tabId)"
          >
            <span class="nd-tab-method" :style="{ color: methodColor(tab.draft.method, tab.draft.protocol) }">
              {{ displayProtocolBadge(tab.draft.method, tab.draft.protocol) }}
            </span>
            <span v-if="liveConnectedTabs[tab.tabId]" class="nd-tab-live-dot" title="实时连接进行中" />
            <span class="nd-tab-title">{{ tab.draft.name || "新建请求" }}</span>
            <span v-if="tab.dirty" class="nd-tab-dirty" title="有未保存的更改" />
            <button
              type="button"
              class="nd-tab-close"
              title="关闭标签页"
              aria-label="关闭标签页"
              @click.stop="closeTab(tab.tabId)"
            >
              ×
            </button>
          </div>

          <n-dropdown
            trigger="click"
            :options="newTabProtocolOptions"
            @select="handleNewProtocolTab($event)"
          >
            <button
              type="button"
              class="nd-tab-add"
              title="新建协议标签页 (HTTP / WebSocket / SSE / TCP·UDP)"
              aria-label="新建协议标签页"
            >
              +
            </button>
          </n-dropdown>
        </div>

        <!-- Right Controls -->
        <div class="nd-top-controls">
          <n-dropdown
            trigger="click"
            placement="bottom-end"
            :options="envDropdownOptions"
            @select="handleEnvDropdownSelect"
          >
            <button
              type="button"
              class="nd-top-btn nd-env-trigger"
              :class="{ 'has-active-env': activeEnvId !== 'global' }"
              title="切换运行环境或管理环境变量"
            >
              <span class="nd-env-trigger-label">{{ activeEnvDisplayName }}</span>
              <span v-if="activeVarCount > 0" class="nd-top-badge">{{ activeVarCount }}</span>
              <span class="nd-env-caret">▾</span>
            </button>
          </n-dropdown>

          <button
            v-if="!isMobile"
            type="button"
            class="nd-top-btn"
            :title="splitLayout === 'vertical' ? '切换为左右分栏' : '切换为上下分栏'"
            @click="toggleLayout"
          >
            {{ splitLayout === "vertical" ? "上下" : "左右" }}
          </button>

          <button
            v-if="activeTab?.draft.protocol === 'http' || activeTab?.draft.protocol === 'sse'"
            type="button"
            class="nd-top-btn"
            title="生成 cURL / Fetch / Axios / Python 代码"
            @click="showCodeModal = true"
          >
            代码
          </button>

          <button
            type="button"
            class="nd-top-btn"
            title="导出全部集合与环境为 JSON 备份"
            @click="exportWorkspace"
          >
            导出
          </button>
        </div>
      </header>

      <!-- Multi-Tab Kept-Alive Workbench Area (keeps WS/SSE/TCP/UDP alive when switching tabs!) -->
      <div class="nd-tab-panels-host">
        <div
          v-for="tab in tabs"
          :key="tab.tabId"
          v-show="tab.tabId === activeTabId"
          class="nd-tab-panel-slot"
        >
          <!-- HTTP / HTTPS Workbench -->
          <div
            v-if="tab.draft.protocol === 'http'"
            :ref="(el) => setSplitContainerRef(tab.tabId, el as HTMLElement | null)"
            class="nd-split-area"
            :class="[
              isMobile ? 'is-stacked' : splitLayout === 'horizontal' ? 'is-horizontal' : 'is-vertical',
              { 'is-resizing': resizing },
            ]"
          >
            <div class="nd-pane nd-pane--req" :style="reqPaneStyle">
              <RequestPane
                :draft="tab.draft"
                :dirty="tab.dirty"
                :sending="tab.sending"
                :resolved-vars="resolvedVars"
                :attached-files="tab.attachedFiles"
                @update:draft="handleDraftUpdateForTab(tab.tabId, $event)"
                @update:file="handleFileUpdateForTab(tab.tabId, $event)"
                @send="sendRequestForTab(tab)"
                @cancel="cancelRequestForTab(tab)"
                @save="handleSaveTab(tab)"
                @paste-curl="handleUrlPasteCurlForTab(tab, $event)"
              />
            </div>

            <div
              v-if="!isMobile"
              class="nd-splitter"
              title="拖拽调整比例，双击重置 50%"
              @pointerdown="startResize(tab.tabId, $event)"
              @dblclick="splitRatio = 50"
            >
              <span class="nd-splitter-handle" />
            </div>

            <div class="nd-pane nd-pane--resp" :style="respPaneStyle">
              <ResponsePane
                :response="tab.response"
                :sending="tab.sending"
                @cancel="cancelRequestForTab(tab)"
                @retry="sendRequestForTab(tab)"
              />
            </div>
          </div>

          <!-- WebSocket Workbench -->
          <WsDebugWorkbench
            v-else-if="tab.draft.protocol === 'ws'"
            :ref="(el) => setRealtimePaneRef(tab.tabId, el)"
            :draft="tab.draft"
            :dirty="tab.dirty"
            :active-env-id="activeEnvId"
            :resolved-vars="resolvedVars"
            :split-layout="splitLayout"
            :is-mobile="isMobile"
            @update:draft="handleDraftUpdateForTab(tab.tabId, $event)"
            @save="handleSaveTab(tab)"
            @status-change="setTabLiveStatus(tab.tabId, $event)"
          />

          <!-- SSE Workbench -->
          <SseDebugWorkbench
            v-else-if="tab.draft.protocol === 'sse'"
            :ref="(el) => setRealtimePaneRef(tab.tabId, el)"
            :draft="tab.draft"
            :dirty="tab.dirty"
            :active-env-id="activeEnvId"
            :resolved-vars="resolvedVars"
            :split-layout="splitLayout"
            :is-mobile="isMobile"
            @update:draft="handleDraftUpdateForTab(tab.tabId, $event)"
            @save="handleSaveTab(tab)"
            @status-change="setTabLiveStatus(tab.tabId, $event)"
          />

          <!-- TCP / TLS / UDP Socket Workbench -->
          <SocketDebugWorkbench
            v-else
            :ref="(el) => setRealtimePaneRef(tab.tabId, el)"
            :draft="tab.draft"
            :dirty="tab.dirty"
            :active-env-id="activeEnvId"
            :split-layout="splitLayout"
            :is-mobile="isMobile"
            @update:draft="handleDraftUpdateForTab(tab.tabId, $event)"
            @save="handleSaveTab(tab)"
            @status-change="setTabLiveStatus(tab.tabId, $event)"
          />
        </div>
      </div>
    </div>

    <!-- All Modals -->
    <NetDebugModals
      v-model:show-import="showImportModal"
      v-model:show-code="showCodeModal"
      v-model:show-env="showEnvModal"
      :env-modal-create-mode="envModalCreateMode"
      v-model:show-save-request="showSaveRequestModal"
      v-model:show-folder-modal="showFolderModal"
      :save-request-title="saveRequestModalTitle"
      :save-request-initial-name="saveRequestInitialName"
      :save-request-initial-collection-id="saveRequestInitialCollectionId"
      :folder-modal-editing="Boolean(editingFolder)"
      :folder-modal-initial-name="editingFolder?.name || ''"
      :collections="collections"
      :environments="environments"
      :active-env-id="activeEnvId"
      :current-draft="activeTab?.draft ?? null"
      :resolved-vars="resolvedVars"
      @import-curl="handleImportedCurl"
      @import-bundle="handleImportedBundle"
      @save-env="handleSaveEnv"
      @delete-env="confirmDeleteEnv"
      @confirm-save-request="handleConfirmSaveRequest"
      @confirm-folder="handleConfirmFolder"
    />
  </div>
</template>

<script setup lang="ts">
import { NDropdown, useDialog, useMessage, type DropdownOption } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import { useRoute, useRouter } from "vue-router";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import {
  cancelNetDebugRequest,
  clearNetDebugHistory,
  deleteNetDebugCollection,
  deleteNetDebugEnvironment,
  deleteNetDebugHistoryItem,
  deleteNetDebugRequest,
  fetchNetDebugHistory,
  fetchNetDebugWorkspace,
  importNetDebugWorkspace,
  saveNetDebugCollection,
  saveNetDebugEnvironment,
  saveNetDebugRequest,
  sendNetDebugRequest,
} from "@/api";
import { parseCurlCommand } from "./netdebug/curlParser";
import NetDebugModals from "./netdebug/NetDebugModals.vue";
import NetDebugSidebar from "./netdebug/NetDebugSidebar.vue";
import { buildExportBundle, type ParsedImportBundle } from "./netdebug/postmanImport";
import RequestPane from "./netdebug/RequestPane.vue";
import ResponsePane from "./netdebug/ResponsePane.vue";
import SocketDebugWorkbench from "./netdebug/SocketDebugWorkbench.vue";
import SseDebugWorkbench from "./netdebug/SseDebugWorkbench.vue";
import WsDebugWorkbench from "./netdebug/WsDebugWorkbench.vue";
import {
  cloneRequestDraft,
  createDefaultSocketOptions,
  createEmptyRequestDraft,
  displayProtocolBadge,
  methodColor,
  normalizeRequestDraft,
  parseParamsFromUrl,
  resolveEnvVariables,
  type NetDebugCollection,
  type NetDebugEnvironment,
  type NetDebugHistoryItem,
  type NetDebugProtocol,
  type NetDebugRequestDraft,
  type NetDebugResponse,
  type NetDebugSavedRequest,
  type NetDebugTab,
  type SocketTransport,
} from "./netdebug/types";

const ENV_STORAGE_KEY = "space-station:net-debug:active-env";
const LAYOUT_STORAGE_KEY = "space-station:net-debug:layout";

const route = useRoute();
const router = useRouter();
const message = useMessage();
const dialog = useDialog();

const isMobile = ref(typeof window !== "undefined" && window.matchMedia("(max-width: 820px)").matches);
const showSidebar = ref(!isMobile.value);
const splitLayout = ref<"vertical" | "horizontal">(
  (localStorage.getItem(LAYOUT_STORAGE_KEY) as "vertical" | "horizontal") || "vertical",
);
const splitRatio = ref(48);
const resizing = ref(false);
const splitContainers = new Map<string, HTMLElement>();
const realtimePaneRefs = new Map<string, { triggerPrimaryAction?: () => void }>();
const liveConnectedTabs = reactive<Record<string, boolean>>({});

const newTabProtocolOptions: DropdownOption[] = [
  { label: "HTTP / HTTPS 请求", key: "http" },
  { label: "WebSocket (WS / WSS)", key: "ws" },
  { label: "SSE 事件流 (EventStream)", key: "sse" },
  { label: "TCP / TLS / UDP Socket", key: "socket" },
];

function setSplitContainerRef(tabId: string, el: HTMLElement | null) {
  if (el) splitContainers.set(tabId, el);
  else splitContainers.delete(tabId);
}

function setRealtimePaneRef(tabId: string, el: any) {
  if (el) realtimePaneRefs.set(tabId, el);
  else realtimePaneRefs.delete(tabId);
}

function setTabLiveStatus(tabId: string, connected: boolean) {
  liveConnectedTabs[tabId] = connected;
}

// Workspace state
const loadingWorkspace = ref(true);
const collections = ref<NetDebugCollection[]>([]);
const savedRequests = ref<NetDebugSavedRequest[]>([]);
const environments = ref<NetDebugEnvironment[]>([]);
const historyItems = ref<NetDebugHistoryItem[]>([]);
const activeEnvId = ref<string>(localStorage.getItem(ENV_STORAGE_KEY) || "global");

// Multi-tab workbench state
function createBlankTab(collectionId = "", protocol: NetDebugProtocol = "http"): NetDebugTab {
  return {
    tabId: `tab_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 7)}`,
    savedRequestId: null,
    draft: createEmptyRequestDraft({ collectionId, protocol }),
    dirty: false,
    sending: false,
    activeRequestId: null,
    response: null,
    attachedFiles: {},
  };
}

const initialTab = createBlankTab();
const tabs = ref<NetDebugTab[]>([initialTab]);
const activeTabId = ref<string>(initialTab.tabId);

// Modals state
const showImportModal = ref(false);
const showCodeModal = ref(false);
const showEnvModal = ref(false);
const envModalCreateMode = ref(false);

const showSaveRequestModal = ref(false);
const saveRequestModalTitle = ref("保存请求到集合");
const saveRequestInitialName = ref("");
const saveRequestInitialCollectionId = ref("");
const saveRequestContext = ref<
  | { kind: "tab"; tabId: string }
  | { kind: "rename"; request: NetDebugSavedRequest }
  | { kind: "history"; item: NetDebugHistoryItem }
  | null
>(null);

const showFolderModal = ref(false);
const editingFolder = ref<NetDebugCollection | null>(null);
const creatingFolderParentId = ref("");

const activeTab = computed(() => tabs.value.find((t) => t.tabId === activeTabId.value) || tabs.value[0] || null);
const customEnvironments = computed(() => environments.value.filter((e) => !e.isGlobal));
const resolvedVars = computed(() => resolveEnvVariables(environments.value, activeEnvId.value));
const activeVarCount = computed(() => Object.keys(resolvedVars.value).length);

const activeEnvDisplayName = computed(() => {
  if (activeEnvId.value === "global") return "无环境";
  const match = customEnvironments.value.find((e) => e.id === activeEnvId.value);
  return match ? match.name : "无环境";
});

const envDropdownOptions = computed<DropdownOption[]>(() => {
  const items: DropdownOption[] = [
    {
      label: activeEnvId.value === "global" ? "✓ 无环境" : "无环境",
      key: "env:global",
    },
  ];
  for (const env of customEnvironments.value) {
    items.push({
      label: activeEnvId.value === env.id ? `✓ ${env.name}` : env.name,
      key: `env:${env.id}`,
    });
  }
  items.push({ type: "divider", key: "env-div" });
  items.push({ label: "＋ 新建环境…", key: "action:create-env" });
  items.push({ label: "管理全局变量与环境…", key: "action:manage-env" });
  return items;
});

function handleEnvDropdownSelect(key: string) {
  if (key === "action:create-env") {
    envModalCreateMode.value = true;
    showEnvModal.value = true;
    return;
  }
  if (key === "action:manage-env") {
    envModalCreateMode.value = false;
    showEnvModal.value = true;
    return;
  }
  if (key.startsWith("env:")) {
    activeEnvId.value = key.slice(4);
  }
}

const reqPaneStyle = computed(() => {
  if (isMobile.value) return undefined;
  return { flexBasis: `${splitRatio.value}%` };
});

const respPaneStyle = computed(() => {
  if (isMobile.value) return undefined;
  return { flexBasis: `${100 - splitRatio.value}%` };
});

watch(activeEnvId, (val) => {
  localStorage.setItem(ENV_STORAGE_KEY, val);
});

watch(splitLayout, (val) => {
  localStorage.setItem(LAYOUT_STORAGE_KEY, val);
});

let mobileMql: MediaQueryList | null = null;
const onMobileChange = (e: MediaQueryListEvent) => {
  isMobile.value = e.matches;
  if (!e.matches) showSidebar.value = true;
};

function handleGlobalKeydown(event: KeyboardEvent) {
  const isMod = event.metaKey || event.ctrlKey;
  if (!isMod) return;

  if (event.key === "Enter") {
    event.preventDefault();
    const tab = activeTab.value;
    if (!tab) return;
    if (tab.draft.protocol === "http") {
      if (tab.sending) cancelRequestForTab(tab);
      else sendRequestForTab(tab);
    } else {
      realtimePaneRefs.get(tab.tabId)?.triggerPrimaryAction?.();
    }
  } else if (event.key.toLowerCase() === "s") {
    event.preventDefault();
    if (activeTab.value) handleSaveTab(activeTab.value);
  }
}

function applyIncomingRouteQuery() {
  const q = route.query;
  const protoParam = typeof q.protocol === "string" ? q.protocol : "";
  const urlParam = typeof q.url === "string" ? q.url : "";
  const hostParam = typeof q.host === "string" ? q.host : "";
  const portParam = typeof q.port === "string" ? Number(q.port) : 0;
  if (!protoParam && !urlParam && !hostParam) return;

  const protocol: NetDebugProtocol =
    protoParam === "ws" || protoParam === "sse" || protoParam === "socket" ? protoParam : "http";

  let draft: NetDebugRequestDraft;
  if (protocol === "socket") {
    const tr: SocketTransport = q.transport === "tls" || q.transport === "udp" ? q.transport : "tcp";
    const port = Number.isInteger(portParam) && portParam > 0 && portParam <= 65535 ? portParam : tr === "tls" ? 443 : 80;
    const host = hostParam || "127.0.0.1";
    draft = createEmptyRequestDraft({
      protocol: "socket",
      method: tr.toUpperCase(),
      url: `${tr}://${host}:${port}`,
      name: typeof q.name === "string" && q.name ? q.name : `${tr.toUpperCase()} ${host}:${port}`,
      socketOptions: {
        ...createDefaultSocketOptions(tr),
        host,
        port,
      },
    });
    if (tr === "tls") draft.settings.verifyTls = false;
  } else {
    const method =
      protocol === "ws"
        ? "WS"
        : typeof q.method === "string" && q.method.trim()
          ? q.method.trim().toUpperCase()
          : "GET";
    draft = createEmptyRequestDraft({
      protocol,
      method,
      url: urlParam,
      params: parseParamsFromUrl(urlParam),
      name: typeof q.name === "string" && q.name ? q.name : `${displayProtocolBadge(method, protocol)} ${extractShortTitle(urlParam)}`,
    });
    if (urlParam.startsWith("https://") || urlParam.startsWith("wss://")) {
      // Allow easy local/LAN self-signed debugging when jumping from Network Scan
      if (q.insecure === "1") draft.settings.verifyTls = false;
    }
  }

  const tab: NetDebugTab = {
    tabId: `tab_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 7)}`,
    savedRequestId: null,
    draft,
    dirty: false,
    sending: false,
    activeRequestId: null,
    response: null,
    attachedFiles: {},
  };

  if (isSoleUntouchedBlankTab()) {
    tabs.value = [tab];
  } else {
    tabs.value.push(tab);
  }
  activeTabId.value = tab.tabId;
  router.replace({ path: route.path });
}

onMounted(() => {
  mobileMql = window.matchMedia("(max-width: 820px)");
  isMobile.value = mobileMql.matches;
  showSidebar.value = !mobileMql.matches;
  mobileMql.addEventListener("change", onMobileChange);
  window.addEventListener("keydown", handleGlobalKeydown);
  loadInitialData();
  applyIncomingRouteQuery();
});

watch(
  () => route.query,
  () => {
    applyIncomingRouteQuery();
  },
);

onBeforeUnmount(() => {
  mobileMql?.removeEventListener("change", onMobileChange);
  window.removeEventListener("keydown", handleGlobalKeydown);
});

async function loadInitialData() {
  loadingWorkspace.value = true;
  try {
    const [ws, hist] = await Promise.all([fetchNetDebugWorkspace(), fetchNetDebugHistory(100)]);
    collections.value = ws.collections || [];
    savedRequests.value = (ws.requests || []).map((r) => ({
      ...normalizeRequestDraft(r),
      id: r.id,
      collectionId: r.collectionId || "",
    }));
    environments.value = ws.environments || [];
    historyItems.value = hist.items || [];

    // Reset activeEnvId if stored env no longer exists
    if (activeEnvId.value !== "global" && !environments.value.some((e) => e.id === activeEnvId.value)) {
      activeEnvId.value = "global";
    }
  } catch (err) {
    message.error(err instanceof Error ? err.message : "加载网络调试工作区失败");
  } finally {
    loadingWorkspace.value = false;
  }
}

async function refreshHistory() {
  try {
    const hist = await fetchNetDebugHistory(100);
    historyItems.value = hist.items || [];
  } catch {
    // Non-blocking
  }
}

function goHome() {
  router.push("/");
}

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

function toggleLayout() {
  splitLayout.value = splitLayout.value === "vertical" ? "horizontal" : "vertical";
}

function shortMethod(method: string): string {
  const m = method.toUpperCase();
  if (m === "DELETE") return "DEL";
  if (m === "OPTIONS") return "OPT";
  if (m === "PATCH") return "PAT";
  return m.slice(0, 4);
}

function isSoleUntouchedBlankTab(): boolean {
  if (tabs.value.length !== 1) return false;
  const t = tabs.value[0];
  return t.draft.protocol === "http" && !t.savedRequestId && !t.dirty && !t.draft.url.trim() && !t.response;
}

function handleNewRequest(payload: { collectionId: string; protocol: NetDebugProtocol }) {
  const tab = createBlankTab(payload.collectionId, payload.protocol);
  if (payload.protocol !== "http" && isSoleUntouchedBlankTab()) {
    tabs.value = [tab];
  } else {
    tabs.value.push(tab);
  }
  activeTabId.value = tab.tabId;
  if (isMobile.value) showSidebar.value = false;
}

function handleNewProtocolTab(protocol: string) {
  handleNewRequest({ collectionId: "", protocol: protocol as NetDebugProtocol });
}

function openSavedRequest(req: NetDebugSavedRequest) {
  const existing = tabs.value.find((t) => t.savedRequestId === req.id);
  if (existing) {
    activeTabId.value = existing.tabId;
    if (isMobile.value) showSidebar.value = false;
    return;
  }
  const tab: NetDebugTab = {
    tabId: `tab_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 7)}`,
    savedRequestId: req.id,
    draft: cloneRequestDraft(req),
    dirty: false,
    sending: false,
    activeRequestId: null,
    response: null,
    attachedFiles: {},
  };
  if (isSoleUntouchedBlankTab()) {
    tabs.value = [tab];
  } else {
    tabs.value.push(tab);
  }
  activeTabId.value = tab.tabId;
  if (isMobile.value) showSidebar.value = false;
}

function openHistoryItem(item: NetDebugHistoryItem) {
  const draft = normalizeRequestDraft({
    ...item.request,
    method: item.method,
    url: item.url,
    name: `${item.method} ${extractShortTitle(item.url)}`,
  });
  const resp =
    item.response && typeof item.response === "object" && Object.keys(item.response).length > 0
      ? ({
          ok: Boolean(item.response.ok),
          statusCode: item.response.statusCode ?? item.statusCode,
          statusText: item.response.statusText || "",
          httpVersion: item.response.httpVersion || "",
          contentType: item.response.contentType || "",
          headers: Array.isArray(item.response.headers) ? item.response.headers : [],
          cookies: Array.isArray(item.response.cookies) ? item.response.cookies : [],
          redirects: Array.isArray(item.response.redirects) ? item.response.redirects : [],
          body: typeof item.response.body === "string" ? item.response.body : "",
          bodyEncoding: item.response.bodyEncoding === "base64" ? "base64" : "utf8",
          isBinary: Boolean(item.response.isBinary),
          truncated: Boolean(item.response.truncated),
          bodyBytes: item.response.bodyBytes ?? item.responseSize,
          totalReceivedBytes: item.response.totalReceivedBytes ?? item.responseSize,
          sizeDownload: item.response.sizeDownload ?? item.responseSize,
          sizeUpload: item.response.sizeUpload ?? 0,
          headerSize: item.response.headerSize ?? 0,
          effectiveUrl: item.response.effectiveUrl || item.url,
          remoteIp: item.response.remoteIp || "",
          remotePort: item.response.remotePort || 0,
          localIp: item.response.localIp || "",
          redirectCount: item.response.redirectCount || 0,
          timing: item.response.timing || {
            dnsMs: 0,
            tcpMs: 0,
            tlsMs: 0,
            waitMs: 0,
            downloadMs: 0,
            totalMs: item.durationMs,
          },
          actualRequest: item.response.actualRequest,
          error: item.response.error || item.error,
          timestamp: item.createdAt,
        } as NetDebugResponse)
      : null;

  const tab: NetDebugTab = {
    tabId: `tab_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 7)}`,
    savedRequestId: null,
    draft,
    dirty: false,
    sending: false,
    activeRequestId: null,
    response: resp,
    attachedFiles: {},
  };

  if (isSoleUntouchedBlankTab()) {
    tabs.value = [tab];
  } else {
    tabs.value.push(tab);
  }
  activeTabId.value = tab.tabId;
  if (isMobile.value) showSidebar.value = false;
}

function closeTab(tabId: string) {
  const idx = tabs.value.findIndex((t) => t.tabId === tabId);
  if (idx < 0) return;
  const tab = tabs.value[idx];

  const doClose = () => {
    if (tab.sending && tab.activeRequestId) {
      cancelNetDebugRequest(tab.activeRequestId).catch(() => {});
    }
    delete liveConnectedTabs[tab.tabId];
    tabs.value.splice(idx, 1);
    if (tabs.value.length === 0) {
      const fresh = createBlankTab();
      tabs.value.push(fresh);
      activeTabId.value = fresh.tabId;
    } else if (activeTabId.value === tabId) {
      activeTabId.value = tabs.value[Math.max(0, idx - 1)].tabId;
    }
  };

  if (tab.dirty || liveConnectedTabs[tab.tabId]) {
    const reason = liveConnectedTabs[tab.tabId]
      ? "当前标签页仍保持实时连接，关闭将断开连接"
      : "有尚未保存的修改";
    dialog.warning({
      title: "关闭标签页",
      content: `「${tab.draft.name || "新建请求"}」${reason}，确定要关闭吗？`,
      positiveText: "确认关闭",
      negativeText: "取消",
      onPositiveClick: doClose,
    });
  } else {
    doClose();
  }
}

function handleDraftUpdateForTab(tabId: string, nextDraft: NetDebugRequestDraft) {
  const tab = tabs.value.find((t) => t.tabId === tabId);
  if (!tab) return;
  tab.draft = nextDraft;
  tab.dirty = true;
}

function handleFileUpdateForTab(tabId: string, payload: { key: string; file: File | null }) {
  const tab = tabs.value.find((t) => t.tabId === tabId);
  if (!tab) return;
  const next = { ...tab.attachedFiles };
  if (payload.file) {
    next[payload.key] = payload.file;
  } else {
    delete next[payload.key];
  }
  tab.attachedFiles = next;
  tab.dirty = true;
}

async function sendRequestForTab(tab: NetDebugTab) {
  if (!tab || tab.sending) return;
  if (!tab.draft.url.trim()) {
    message.warning("请先输入请求 URL");
    return;
  }

  const reqId = `req_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 8)}`;
  tab.sending = true;
  tab.activeRequestId = reqId;

  try {
    const resp = await sendNetDebugRequest(
      {
        ...tab.draft,
        requestId: reqId,
        environmentId: activeEnvId.value,
        saveHistory: true,
      },
      tab.attachedFiles,
    );
    tab.response = resp;
    refreshHistory();
  } catch (err: any) {
    const serverErr = err?.response?.data?.error || err?.response?.data?.message;
    tab.response = {
      ok: false,
      error: serverErr || (err instanceof Error ? err.message : "网络请求失败"),
      statusCode: 0,
      statusText: "",
      httpVersion: "",
      contentType: "",
      headers: [],
      cookies: [],
      redirects: [],
      body: "",
      bodyEncoding: "utf8",
      isBinary: false,
      truncated: false,
      bodyBytes: 0,
      totalReceivedBytes: 0,
      sizeDownload: 0,
      sizeUpload: 0,
      headerSize: 0,
      effectiveUrl: tab.draft.url,
      remoteIp: "",
      remotePort: 0,
      localIp: "",
      redirectCount: 0,
      timing: { dnsMs: 0, tcpMs: 0, tlsMs: 0, waitMs: 0, downloadMs: 0, totalMs: 0 },
    };
  } finally {
    tab.sending = false;
    tab.activeRequestId = null;
  }
}

async function cancelRequestForTab(tab: NetDebugTab) {
  if (!tab || !tab.sending || !tab.activeRequestId) return;
  try {
    await cancelNetDebugRequest(tab.activeRequestId);
  } catch {
    // Ignore
  }
}

function extractShortTitle(url: string): string {
  const trimmed = url.trim();
  if (!trimmed) return "新建请求";
  try {
    const u = new URL(trimmed.includes("://") ? trimmed : `http://${trimmed}`);
    const segs = u.pathname.split("/").filter(Boolean);
    return segs.length > 0 ? `/${segs.slice(-2).join("/")}` : u.host;
  } catch {
    return trimmed.slice(0, 32);
  }
}

async function handleSaveTab(tab: NetDebugTab) {
  if (!tab) return;

  if (tab.savedRequestId) {
    try {
      const { request } = await saveNetDebugRequest({
        ...tab.draft,
        id: tab.savedRequestId,
      });
      const normalized: NetDebugSavedRequest = {
        ...normalizeRequestDraft(request),
        id: request.id,
        collectionId: request.collectionId || "",
      };
      const idx = savedRequests.value.findIndex((r) => r.id === normalized.id);
      if (idx >= 0) savedRequests.value[idx] = normalized;
      else savedRequests.value.push(normalized);
      tab.draft = cloneRequestDraft(normalized);
      tab.dirty = false;
      message.success("接口已保存");
    } catch (err) {
      message.error(err instanceof Error ? err.message : "保存失败");
    }
    return;
  }

  saveRequestModalTitle.value = "保存配置到集合";
  const defaultTitles = new Set(["新建请求", "新建 WebSocket", "新建 SSE 流", "新建 TCP 连接", "新建 TLS 连接", "新建 UDP 连接"]);
  saveRequestInitialName.value =
    tab.draft.name && !defaultTitles.has(tab.draft.name)
      ? tab.draft.name
      : `${displayProtocolBadge(tab.draft.method, tab.draft.protocol)} ${extractShortTitle(tab.draft.url)}`;
  saveRequestInitialCollectionId.value = tab.draft.collectionId || "";
  saveRequestContext.value = { kind: "tab", tabId: tab.tabId };
  showSaveRequestModal.value = true;
}

function openRenameSavedRequest(req: NetDebugSavedRequest) {
  saveRequestModalTitle.value = "重命名 / 移动接口";
  saveRequestInitialName.value = req.name;
  saveRequestInitialCollectionId.value = req.collectionId || "";
  saveRequestContext.value = { kind: "rename", request: req };
  showSaveRequestModal.value = true;
}

function openSaveHistoryItem(item: NetDebugHistoryItem) {
  saveRequestModalTitle.value = "保存历史记录到集合";
  saveRequestInitialName.value = `${item.method} ${extractShortTitle(item.url)}`;
  saveRequestInitialCollectionId.value = "";
  saveRequestContext.value = { kind: "history", item };
  showSaveRequestModal.value = true;
}

async function handleConfirmSaveRequest(payload: { name: string; collectionId: string }) {
  const ctx = saveRequestContext.value;
  if (!ctx) return;

  try {
    let draftToSave: NetDebugRequestDraft;
    if (ctx.kind === "tab") {
      const tab = tabs.value.find((t) => t.tabId === ctx.tabId);
      if (!tab) return;
      draftToSave = { ...tab.draft, name: payload.name, collectionId: payload.collectionId };
    } else if (ctx.kind === "rename") {
      draftToSave = { ...ctx.request, id: ctx.request.id, name: payload.name, collectionId: payload.collectionId };
    } else {
      draftToSave = normalizeRequestDraft({
        ...ctx.item.request,
        method: ctx.item.method,
        url: ctx.item.url,
        name: payload.name,
        collectionId: payload.collectionId,
      });
    }

    const { request } = await saveNetDebugRequest(draftToSave);
    const normalized: NetDebugSavedRequest = {
      ...normalizeRequestDraft(request),
      id: request.id,
      collectionId: request.collectionId || "",
    };

    const idx = savedRequests.value.findIndex((r) => r.id === normalized.id);
    if (idx >= 0) savedRequests.value[idx] = normalized;
    else savedRequests.value.push(normalized);

    if (ctx.kind === "tab") {
      const tab = tabs.value.find((t) => t.tabId === ctx.tabId);
      if (tab) {
        tab.savedRequestId = normalized.id;
        tab.draft = cloneRequestDraft(normalized);
        tab.dirty = false;
      }
    } else if (ctx.kind === "rename") {
      const openTab = tabs.value.find((t) => t.savedRequestId === normalized.id);
      if (openTab) {
        openTab.draft.name = normalized.name;
        openTab.draft.collectionId = normalized.collectionId;
      }
    }

    showSaveRequestModal.value = false;
    message.success("已保存到集合");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存失败");
  }
}

async function duplicateSavedRequest(req: NetDebugSavedRequest) {
  try {
    const copy = cloneRequestDraft(req);
    delete copy.id;
    copy.name = `${req.name} (副本)`;
    const { request } = await saveNetDebugRequest(copy);
    const normalized: NetDebugSavedRequest = {
      ...normalizeRequestDraft(request),
      id: request.id,
      collectionId: request.collectionId || "",
    };
    savedRequests.value.push(normalized);
    openSavedRequest(normalized);
    message.success("已创建接口副本");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "复制失败");
  }
}

function confirmDeleteSavedRequest(req: NetDebugSavedRequest) {
  dialog.warning({
    title: "删除接口",
    content: `确定要删除接口「${req.name}」吗？`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        await deleteNetDebugRequest(req.id);
        savedRequests.value = savedRequests.value.filter((r) => r.id !== req.id);
        for (const t of tabs.value) {
          if (t.savedRequestId === req.id) {
            t.savedRequestId = null;
            t.dirty = true;
          }
        }
        message.success("接口已删除");
      } catch (err) {
        message.error(err instanceof Error ? err.message : "删除失败");
      }
    },
  });
}

// Folder CRUD
function openCreateFolder(parentId: string) {
  editingFolder.value = null;
  creatingFolderParentId.value = parentId;
  showFolderModal.value = true;
}

function openRenameFolder(folder: NetDebugCollection) {
  editingFolder.value = folder;
  creatingFolderParentId.value = folder.parentId;
  showFolderModal.value = true;
}

async function handleConfirmFolder(name: string) {
  try {
    const { collection } = await saveNetDebugCollection({
      id: editingFolder.value?.id,
      parentId: editingFolder.value ? editingFolder.value.parentId : creatingFolderParentId.value,
      name,
    });
    const idx = collections.value.findIndex((c) => c.id === collection.id);
    if (idx >= 0) collections.value[idx] = collection;
    else collections.value.push(collection);
    showFolderModal.value = false;
    message.success(editingFolder.value ? "目录已重命名" : "目录已创建");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "目录操作失败");
  }
}

function confirmDeleteFolder(folder: NetDebugCollection) {
  dialog.warning({
    title: "删除目录",
    content: `删除目录「${folder.name}」将同时删除其下所有子目录和接口，确定继续吗？`,
    positiveText: "确认删除",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        await deleteNetDebugCollection(folder.id);
        const ws = await fetchNetDebugWorkspace();
        collections.value = ws.collections || [];
        savedRequests.value = (ws.requests || []).map((r) => ({
          ...normalizeRequestDraft(r),
          id: r.id,
          collectionId: r.collectionId || "",
        }));
        const remainingIds = new Set(savedRequests.value.map((r) => r.id));
        for (const t of tabs.value) {
          if (t.savedRequestId && !remainingIds.has(t.savedRequestId)) {
            t.savedRequestId = null;
            t.dirty = true;
          }
        }
        message.success("目录已删除");
      } catch (err) {
        message.error(err instanceof Error ? err.message : "删除目录失败");
      }
    },
  });
}

// History actions
async function handleDeleteHistoryItem(id: string) {
  try {
    await deleteNetDebugHistoryItem(id);
    historyItems.value = historyItems.value.filter((h) => h.id !== id);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除历史失败");
  }
}

function confirmClearHistory() {
  dialog.warning({
    title: "清空历史记录",
    content: "确定要清空全部请求历史记录吗？",
    positiveText: "清空",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        await clearNetDebugHistory();
        historyItems.value = [];
        message.success("历史记录已清空");
      } catch (err) {
        message.error(err instanceof Error ? err.message : "清空失败");
      }
    },
  });
}

// Environment actions
async function handleSaveEnv(env: NetDebugEnvironment, done: () => void) {
  try {
    const { environment } = await saveNetDebugEnvironment(env);
    const idx = environments.value.findIndex((e) => e.id === environment.id);
    if (idx >= 0) environments.value[idx] = environment;
    else environments.value.push(environment);
    if (!env.id && !environment.isGlobal) {
      activeEnvId.value = environment.id;
    }
    message.success("环境变量已保存");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存环境失败");
  } finally {
    done();
  }
}

function confirmDeleteEnv(env: NetDebugEnvironment) {
  dialog.warning({
    title: "删除环境",
    content: `确定要删除环境「${env.name}」吗？`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        await deleteNetDebugEnvironment(env.id);
        environments.value = environments.value.filter((e) => e.id !== env.id);
        if (activeEnvId.value === env.id) activeEnvId.value = "global";
        message.success("环境已删除");
      } catch (err) {
        message.error(err instanceof Error ? err.message : "删除环境失败");
      }
    },
  });
}

// Import / Export / Paste cURL
function handleUrlPasteCurlForTab(tab: NetDebugTab, text: string) {
  try {
    const parsed = parseCurlCommand(text);
    tab.draft = {
      ...parsed,
      id: tab.draft.id,
      collectionId: tab.draft.collectionId,
      name: tab.savedRequestId ? tab.draft.name : parsed.name,
    };
    tab.dirty = true;
    message.success("已自动解析 cURL 命令并填充到当前请求");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "cURL 解析失败");
  }
}

function handleImportedCurl(draft: NetDebugRequestDraft) {
  const tab: NetDebugTab = {
    tabId: `tab_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 7)}`,
    savedRequestId: null,
    draft,
    dirty: true,
    sending: false,
    activeRequestId: null,
    response: null,
    attachedFiles: {},
  };
  if (isSoleUntouchedBlankTab()) {
    tabs.value = [tab];
  } else {
    tabs.value.push(tab);
  }
  activeTabId.value = tab.tabId;
  message.success("已从 cURL 导入请求");
}

async function handleImportedBundle(bundle: ParsedImportBundle) {
  try {
    const ws = await importNetDebugWorkspace(bundle);
    collections.value = ws.collections || [];
    savedRequests.value = (ws.requests || []).map((r) => ({
      ...normalizeRequestDraft(r),
      id: r.id,
      collectionId: r.collectionId || "",
    }));
    environments.value = ws.environments || [];
    const summary = ws.imported;
    message.success(
      `导入完成：${summary?.collections || 0} 个目录、${summary?.requests || 0} 个接口、${summary?.environments || 0} 个环境`,
    );
  } catch (err) {
    message.error(err instanceof Error ? err.message : "导入失败");
  }
}

function exportWorkspace() {
  const json = buildExportBundle(collections.value, savedRequests.value, environments.value);
  const blob = new Blob([json], { type: "application/json;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  const stamp = new Date().toISOString().slice(0, 10);
  a.href = url;
  a.download = `space-station-net-debug-${stamp}.json`;
  a.click();
  URL.revokeObjectURL(url);
  message.success("已导出工作区 JSON 备份");
}

// Smooth Draggable Splitter
function startResize(tabId: string, event: PointerEvent) {
  const container = splitContainers.get(tabId);
  if (!container) return;
  event.preventDefault();
  resizing.value = true;
  const rect = container.getBoundingClientRect();
  const horizontal = splitLayout.value === "horizontal";

  const onMove = (e: PointerEvent) => {
    const pct = horizontal
      ? ((e.clientX - rect.left) / rect.width) * 100
      : ((e.clientY - rect.top) / rect.height) * 100;
    splitRatio.value = Math.min(78, Math.max(22, pct));
  };

  const onUp = () => {
    resizing.value = false;
    window.removeEventListener("pointermove", onMove);
    window.removeEventListener("pointerup", onUp);
  };

  window.addEventListener("pointermove", onMove);
  window.addEventListener("pointerup", onUp);
}
</script>

<style scoped>
.nd-workspace {
  display: flex;
  width: 100%;
  height: 100dvh;
  overflow: hidden;
  background: #ffffff;
  color: #1e293b;
}

.nd-mobile-backdrop {
  position: fixed;
  inset: 0;
  z-index: 35;
  background: rgba(15, 23, 42, 0.35);
}

.nd-main {
  flex: 1;
  min-width: 0;
  height: 100%;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.nd-topbar {
  height: calc(44px + env(safe-area-inset-top, 0px));
  display: flex;
  align-items: center;
  gap: 8px;
  padding: env(safe-area-inset-top, 0px) 10px 0;
  background: #f1f5f9;
  border-bottom: 1px solid rgba(48, 67, 86, 0.14);
  flex-shrink: 0;
  min-width: 0;
}

.nd-cmdp-btn {
  height: 30px;
}

.nd-top-icon-btn {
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
}

.nd-top-icon-btn:hover {
  background: #f8fafc;
  color: #0f172a;
}

.nd-tabs-strip {
  flex: 1;
  min-width: 0;
  height: 100%;
  display: flex;
  align-items: flex-end;
  gap: 3px;
  overflow-x: auto;
  scrollbar-width: none;
}

.nd-tabs-strip::-webkit-scrollbar {
  display: none;
}

.nd-tab-item {
  height: 36px;
  max-width: 200px;
  min-width: 112px;
  padding: 0 8px 0 10px;
  border-radius: 7px 7px 0 0;
  border: 1px solid transparent;
  border-bottom: none;
  background: rgba(255, 255, 255, 0.55);
  color: #64748b;
  display: inline-flex;
  align-items: center;
  gap: 6px;
  cursor: pointer;
  flex-shrink: 0;
  user-select: none;
  font-size: 12.5px;
}

.nd-tab-item:hover {
  background: rgba(255, 255, 255, 0.85);
  color: #334155;
}

.nd-tab-item.active {
  background: #ffffff;
  color: #0f172a;
  font-weight: 600;
  border-color: rgba(48, 67, 86, 0.14);
  position: relative;
}

.nd-tab-item.active::after {
  content: "";
  position: absolute;
  left: 0;
  right: 0;
  bottom: -1px;
  height: 2px;
  background: #ffffff;
}

.nd-tab-method {
  font-size: 10.5px;
  font-weight: 700;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.nd-tab-title {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.nd-tab-dirty {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: #2563eb;
  flex-shrink: 0;
}

.nd-tab-live-dot {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  background: #16a34a;
  box-shadow: 0 0 0 2px rgba(22, 163, 74, 0.25);
  flex-shrink: 0;
}

.nd-tab-panels-host {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.nd-tab-panel-slot {
  flex: 1;
  min-height: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

.nd-tab-close {
  width: 18px;
  height: 18px;
  border: none;
  background: transparent;
  color: #94a3b8;
  font-size: 14px;
  line-height: 1;
  border-radius: 4px;
  cursor: pointer;
  flex-shrink: 0;
}

.nd-tab-close:hover {
  background: rgba(15, 23, 42, 0.08);
  color: #0f172a;
}

.nd-tab-add {
  width: 28px;
  height: 28px;
  margin-bottom: 4px;
  margin-left: 2px;
  border: none;
  background: transparent;
  color: #475569;
  font-size: 18px;
  line-height: 1;
  border-radius: 6px;
  cursor: pointer;
  flex-shrink: 0;
}

.nd-tab-add:hover {
  background: rgba(15, 23, 42, 0.08);
  color: #0f172a;
}

.nd-top-controls {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-shrink: 0;
}

.nd-env-trigger {
  max-width: 170px;
}

.nd-env-trigger.has-active-env {
  border-color: rgba(37, 99, 235, 0.4);
  background: #eff6ff;
  color: #1d4ed8;
}

.nd-env-trigger-label {
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.nd-env-caret {
  font-size: 11px;
  color: #94a3b8;
}

.nd-top-btn {
  height: 28px;
  padding: 0 9px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  gap: 4px;
  white-space: nowrap;
}

.nd-top-btn:hover {
  background: #f8fafc;
  border-color: rgba(48, 67, 86, 0.28);
}

.nd-top-badge {
  font-size: 10.5px;
  background: rgba(37, 99, 235, 0.12);
  color: #2563eb;
  padding: 0 5px;
  border-radius: 8px;
  font-weight: 600;
}

.nd-split-area {
  flex: 1;
  min-height: 0;
  display: flex;
  overflow: hidden;
}

.nd-split-area.is-vertical {
  flex-direction: column;
}

.nd-split-area.is-horizontal {
  flex-direction: row;
}

.nd-split-area.is-stacked {
  flex-direction: column;
  overflow-y: auto;
}

.nd-split-area.is-resizing {
  user-select: none;
}

.nd-pane {
  min-width: 0;
  min-height: 0;
  flex-grow: 0;
  flex-shrink: 0;
  overflow: hidden;
}

.nd-split-area.is-stacked .nd-pane {
  flex: 0 0 auto;
  min-height: 360px;
}

.nd-split-area.is-stacked .nd-pane--resp {
  border-top: 4px solid #e2e8f0;
  min-height: 420px;
}

.nd-splitter {
  flex-shrink: 0;
  display: flex;
  align-items: center;
  justify-content: center;
  background: #f1f5f9;
  transition: background 0.15s;
}

.nd-splitter:hover {
  background: rgba(37, 99, 235, 0.18);
}

.nd-split-area.is-vertical > .nd-splitter {
  height: 7px;
  cursor: row-resize;
  border-top: 1px solid rgba(48, 67, 86, 0.12);
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-split-area.is-horizontal > .nd-splitter {
  width: 7px;
  cursor: col-resize;
  border-left: 1px solid rgba(48, 67, 86, 0.12);
  border-right: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-splitter-handle {
  border-radius: 999px;
  background: rgba(100, 116, 139, 0.4);
}

.nd-split-area.is-vertical > .nd-splitter > .nd-splitter-handle {
  width: 36px;
  height: 3px;
}

.nd-split-area.is-horizontal > .nd-splitter > .nd-splitter-handle {
  width: 3px;
  height: 36px;
}

@media (max-width: 820px) {
  .nd-topbar {
    gap: 5px;
    padding: env(safe-area-inset-top, 0px) 6px 0;
  }

  .nd-top-icon-btn {
    width: 32px;
    height: 32px;
  }

  .nd-cmdp-btn {
    min-width: 32px;
    height: 32px;
    padding: 0 6px;
  }

  .nd-cmdp-btn kbd {
    display: none;
  }

  .nd-tab-item {
    min-width: 84px;
    max-width: 144px;
    padding: 0 6px 0 8px;
  }

  .nd-top-controls {
    gap: 4px;
    min-width: 0;
  }

  .nd-top-btn {
    padding: 0 7px;
    font-size: 11.5px;
  }

  .nd-env-trigger {
    max-width: 94px;
  }

  .nd-top-controls .nd-top-btn:last-child {
    display: none;
  }
}

@media (max-width: 440px) {
  .nd-env-trigger {
    max-width: 78px;
  }

  .nd-top-badge {
    display: none;
  }
}
</style>
