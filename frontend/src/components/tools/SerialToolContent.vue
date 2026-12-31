<template>
  <div class="serial-app" :class="{ 'serial-app--session-open': activeView && !mobileSetup, 'serial-app--sidebar-collapsed': sidebarCollapsed }" :style="mobileViewportStyle">
    <serial-sidebar
      v-model:source="source"
      v-model:browser-port-id="browserPortId"
      v-model:shared-port-id="sharedPortId"
      v-model:server-port-id="serverPortId"
      v-model:selected-tcp-target-id="selectedTcpTargetId"
      :browser-supported="browserSupported"
      :browser-port-options="browserPortOptions"
      :browser-share-settings="browserShareSettings"
      :browser-share-status="browserShareStatus"
      :shared-port-options="sharedPortOptions"
      :shared-ports-count="sharedPorts.length"
      :loading-shared-ports="loadingSharedPorts"
      :server-port-options="serverPortOptions"
      :loading-server-ports="loadingServerPorts"
      :tcp-targets="tcpTargets"
      :loading-tcp-targets="loadingTcpTargets"
      :saving-tcp-targets="savingTcpTargets"
      :tcp-editor-open="tcpEditorOpen"
      :editing-tcp-target-id="editingTcpTargetId"
      :tcp-draft="tcpDraft"
      :settings="settings"
      :selected-port-available="selectedPortAvailable"
      :views="views"
      :session-status-for="(view) => sessionFor(view)?.status"
      @collapse="collapseSidebar"
      @return-terminal="mobileSetup = false"
      @refresh-browser-ports="refreshBrowserPorts"
      @request-browser-port="requestBrowserPort"
      @refresh-shared-ports="refreshSharedPorts"
      @refresh-server-ports="refreshServerPorts"
      @refresh-tcp-targets="refreshTcpTargets"
      @start-create-tcp="startCreateTcpTarget"
      @start-edit-tcp="startEditTcpTarget"
      @cancel-tcp-editor="cancelTcpEditor"
      @save-tcp-target="saveTcpTarget"
      @delete-tcp-target="deleteTcpTarget"
      @open-tcp-target="openTcpTarget"
      @open-selected-port="openSelectedPort"
      @activate-view="activateView"
      @close-view="closeView"
    />

    <main class="serial-workspace" :class="{ 'is-composer-open': showMobileCommandPanel && terminalSettings.showCommandComposer }">
      <header class="serial-tabs">
        <router-link class="serial-collapsed-home" to="/" aria-label="返回首页" title="返回首页">
          <img src="/pwa-icon-192.png" alt="Space Station" />
        </router-link>
        <n-button class="serial-sidebar-expand" quaternary size="small" title="展开串口侧栏" @click="expandSidebar">
          <template #icon><n-icon><SidebarToggleIcon collapsed /></n-icon></template>
          串口
        </n-button>
        <n-button class="serial-mobile-menu" secondary size="small" @click="mobileSetup = true">
          <template #icon><n-icon><SidebarToggleIcon collapsed /></n-icon></template>
          串口
        </n-button>
        <terminal-tab-bar-scroll
          :items="serialTabPickerItems"
          :active-id="activeViewId"
          list-class="serial-tab-list"
          @select="activateView"
          @close="closeView"
        >
          <button
            v-for="view in views"
            :key="view.id"
            type="button"
            :data-tab-id="view.id"
            class="serial-tab"
            :class="{
              active: view.id === activeViewId,
              dragging: draggedViewId === view.id,
              'split-pane-bound': terminalSplit.isSplit.value && terminalSplit.isPaneVisible(view.id),
            }"
            :style="terminalSplit.tabStyle(view.id)"
            draggable="true"
            :title="`${view.title} · 中键关闭`"
            @click="activateView(view.id)"
            @mousedown.middle.prevent
            @auxclick.middle.prevent="closeView(view.id)"
            @dragstart="handleViewDragStart($event, view.id)"
            @dragend="finishViewDrag"
          >
            <span class="serial-status-dot" :class="sessionFor(view)?.status" />
            <span>{{ view.title }}</span>
            <span
              class="serial-tab-close"
              role="button"
              tabindex="0"
              aria-label="关闭标签页"
              title="关闭标签页"
              @click.stop="closeView(view.id)"
              @keydown.enter.stop.prevent="closeView(view.id)"
              @keydown.space.stop.prevent="closeView(view.id)"
            >
              <n-icon :size="14"><CloseOutline /></n-icon>
            </span>
          </button>
        </terminal-tab-bar-scroll>
        <button
          type="button"
          class="ss-cmdp-trigger ss-cmdp-trigger--dark serial-cmdp-trigger serial-desktop-actions"
          aria-label="打开命令面板"
          title="全局搜索 / 切换工具"
          @click="openCommandPalette"
        >
          <n-icon :size="14"><SearchOutline /></n-icon>
          <kbd data-i18n-ignore="true">{{ paletteShortcutHint }}</kbd>
        </button>
        <div v-if="activeSession" class="serial-tab-actions">
          <span class="serial-location">{{ locationText(activeSession.location) }}</span>
          <button
            v-if="activeSession.status === 'error' || activeSession.status === 'closed'"
            type="button"
            class="serial-status-label is-clickable"
            :class="activeSession.status"
            title="点击重新连接当前串口"
            @click="reconnectActive"
          >
            ↻ {{ statusText(activeSession) }}
          </button>
          <span v-else class="serial-status-label" :class="activeSession.status">{{ statusText(activeSession) }}</span>
          <terminal-split-button
            class="serial-desktop-actions serial-split-trigger"
            :can-split="terminalSplit.canSplit.value"
            :is-split="terminalSplit.isSplit.value"
            :split-label="terminalSplit.splitLabel.value"
            :options="terminalSplitOptions"
            @select="handleTerminalSplitAction"
          />
          <terminal-action-bar
            class="serial-desktop-actions"
            ai
            :ai-open="showAiDrawer"
            clearable
            download
            :recording="Boolean(activeView?.recording)"
            :renderer="activeView?.renderer"
            settings
            @ai="toggleAiDrawer"
            @search="searchController.toggleSearch"
            @snippets="snippetsController.openSnippets"
            @clear="activeView && clearViewTerminal(activeView)"
            @download="activeView && downloadCurrentShell(activeView)"
            @recording="activeView && toggleRecording(activeView)"
            @settings="settingsController.openTerminalSettings"
          />
          <terminal-plugin-entry
            class="serial-desktop-actions"
            :transport="activePluginContext.transport"
            :target="activePluginContext.target"
            :unavailable-hint="activePluginContext.hint"
          />
          <n-dropdown v-if="mobileActionOptions.length" trigger="click" :options="mobileActionOptions" @select="handleMobileAction">
            <n-button class="serial-mobile-more" secondary size="tiny">更多</n-button>
          </n-dropdown>
        </div>
      </header>

      <serial-debug-bar
        v-if="activeSession && activeView"
        :session="activeSession"
        :view="activeView"
        @change-baud="changeSessionBaudRate(activeSession, $event)"
        @set-receive-mode="setViewReceiveMode(activeView, $event)"
        @toggle-pause="toggleViewPause(activeView)"
        @clear="clearViewTerminal(activeView)"
        @toggle-signal="toggleSessionSignal(activeSession, $event)"
        @send-break="sendSessionBreak(activeSession)"
        @reset-stats="resetSessionStats(activeSession)"
      />

      <terminal-search-bar
        v-if="activeView && searchController.showSearch.value"
        :ref="setSearchInputRef"
        v-model:query="searchController.searchQuery.value"
        v-model:target-index="searchController.searchTargetIndex.value"
        v-model:case-sensitive="searchController.searchCaseSensitive.value"
        v-model:whole-word="searchController.searchWholeWord.value"
        v-model:regex="searchController.searchRegex.value"
        class="serial-search-bar"
        :result-count="activeView.searchResultCount"
        :count-text="searchController.searchCountText(activeView)"
        @index-focus="searchController.searchIndexEditing.value = $event"
        @jump="searchController.jumpToSearchIndex"
        @previous="searchController.searchTerminal(true)"
        @next="searchController.searchTerminal(false)"
        @close="searchController.closeSearch"
      />

      <section v-if="views.length === 0" class="serial-empty">
        <div>›_</div>
        <h1>打开一个串口开始通信</h1>
        <p>每个串口对应一个终端标签，可以同时打开多个不同串口。</p>
        <n-button class="serial-empty-mobile" type="primary" @click="mobileSetup = true">选择串口</n-button>
      </section>

      <div v-show="views.length > 0" class="serial-workspace-stage">
      <div class="serial-terminal-column">
      <div
        ref="terminalSplitContainerRef"
        class="serial-terminal-split"
        :class="{
          'is-split': terminalSplit.isSplit.value,
          'is-resizing': terminalSplit.resizing.value,
        }"
      >
        <section
          v-for="view in views"
          :key="view.id"
          class="serial-terminal-section"
          :class="{
            focused: terminalSplit.isPaneFocused(view.id),
            'is-pane-hidden': !terminalSplit.isPaneVisible(view.id),
            'is-pane-drop-target': draggedViewId && paneDropTargetId === view.id,
            'split-pane-bound': terminalSplit.isSplit.value && terminalSplit.isPaneVisible(view.id),
          }"
          :aria-hidden="!terminalSplit.isPaneVisible(view.id)"
          :style="terminalSplit.paneStyle(view.id)"
          @pointerdown.capture="terminalSplit.focusPane(view.id)"
          @dragover.prevent="handlePaneDragOver($event, view.id)"
          @dragleave="handlePaneDragLeave($event, view.id)"
          @drop.prevent.stop="handlePaneDrop($event, view.id)"
        >
          <terminal-pane-header
            v-if="terminalSplit.isSplit.value"
            :title="view.title"
            :badge="paneBadgeFor(view)"
            :status="sessionFor(view)?.status"
            :focused="terminalSplit.isPaneFocused(view.id)"
            @focus="activateView(view.id)"
            @maximize="maximizeSplitPane(view.id)"
            @close-pane="closeSplitPane(view.id)"
          />
          <web-terminal
            class="serial-terminal"
            :scrollback="terminalSettings.scrollbackLines"
            :font-family="terminalSettings.fontFamily"
            :font-size="terminalSettings.fontSize"
            :line-height="terminalSettings.lineHeight"
            :letter-spacing="terminalSettings.letterSpacing"
            :theme="settingsController.currentTerminalTheme.value"
            :show-line-numbers="terminalSettings.showLineNumbers"
            :show-line-timestamps="terminalSettings.showLineTimestamps"
            :copy-on-select="terminalSettings.copyOnSelect"
            :visible="terminalSplit.isPaneVisible(view.id)"
            :search-highlight-limit="searchController.highlightLimit"
            ai-enabled
            ai-mode="serial"
            @ready="handleTerminalReady(view, $event)"
            @data="handleTerminalData(view, $event)"
            @renderer="view.renderer = $event"
            @search-results="searchController.updateSearchResults(view, $event)"
            @user-selection-start="searchController.cancelPendingSearch"
            @copy-error="settingsController.warnClipboardAccess('浏览器不允许复制终端选区，请检查站点剪贴板权限')"
            @ask-ai="handleSelectionAskAi(view, $event)"
          />
          <div v-if="sessionFor(view)?.error" class="serial-error">{{ sessionFor(view)?.error }}</div>
        </section>
        <div
          v-for="divider in terminalSplit.dividers.value"
          :key="divider.id"
          class="serial-terminal-divider"
          :class="[`is-${divider.direction}`, { active: terminalSplit.resizingBranchId.value === divider.id }]"
          :style="divider.style"
          role="separator"
          :aria-orientation="divider.direction === 'columns' ? 'vertical' : 'horizontal'"
          title="拖动调整分屏比例"
          @pointerdown="terminalSplit.startResize($event, divider.id)"
          @pointermove="terminalSplit.resize"
          @pointerup="finishTerminalSplitResize"
          @pointercancel="finishTerminalSplitResize"
        />
      </div>

      <terminal-special-key-bar
        v-if="activeView"
        :ctrl="activeView.ctrlModifier"
        :alt="activeView.altModifier"
        :disabled="!canWrite(activeView)"
        @key="sendSpecialKey(activeView, $event)"
        @modifier="toggleViewModifier(activeView, $event)"
        @focus="activeView.terminalView?.focus()"
      />
      <terminal-ai-inline-bar
        v-if="activeView"
        :open="showAiInline"
        mode="serial"
        :can-run="Boolean(activeView && canWrite(activeView))"
        :get-terminal-handle="() => activeView?.terminalView"
        :get-terminal-meta="getAiTerminalMeta"
        @close="closeAiInline"
        @open-drawer="openAiDrawerFromInline"
        @insert-command="insertAiCommand"
        @run-command="runAiCommand"
        @save-snippet="saveAiSnippet"
        @continue-in-drawer="continueInlineInDrawer"
      />
      <terminal-command-panel
        v-if="activeView"
        class="serial-shared-command-panel"
        :class="{ 'is-mobile-visible': showMobileCommandPanel }"
        :style="terminalSplit.tabStyle(activeView.id)"
        :show-quick="snippetsController.showQuickSnippets.value"
        :show-composer="terminalSettings.showCommandComposer"
        ai-inline
        :show-ai-inline="showAiInline"
        :snippets="snippetsController.pinnedSnippets.value"
        :target-label="terminalSplit.isSplit.value ? activeView.title : ''"
        label="发送框"
        @toggle-quick="snippetsController.toggleQuickSnippets"
        @toggle-composer="settingsController.toggleCommandComposer"
        @toggle-ai-inline="toggleAiInline"
        @use-snippet="useSnippet(activeView, $event)"
      >
        <template #composer>
          <serial-composer-bar
            v-model:send-mode="activeView.sendMode"
            v-model:command="activeView.command"
            v-model:line-ending="activeView.lineEnding"
            :history="activeView.commandHistory"
            :repeat-enabled="activeView.repeatEnabled"
            :repeat-interval-ms="activeView.repeatIntervalMs"
            :can-write="canWrite(activeView)"
            @update:repeat-enabled="setViewRepeatEnabled(activeView, $event)"
            @update:repeat-interval-ms="activeView.repeatIntervalMs = $event"
            @send="sendFromComposer(activeView)"
          />
        </template>
      </terminal-command-panel>
      </div>
      <terminal-ai-drawer
        ref="aiDrawerRef"
        :open="showAiDrawer && Boolean(activeView)"
        mode="serial"
        :target-label="activeView ? activeView.title : ''"
        :can-run="Boolean(activeView && canWrite(activeView))"
        :get-terminal-handle="() => activeView?.terminalView"
        :get-terminal-meta="getAiTerminalMeta"
        :execute-command="runAiCommand"
        @close="closeAiDrawer"
        @insert-command="insertAiCommand"
        @run-command="runAiCommand"
        @save-snippet="saveAiSnippet"
      />
      </div>
    </main>

    <terminal-snippets-modal
      v-model:show="snippetsController.showSnippets.value"
      :controller="snippetsController"
      name-placeholder="名称，例如：查询版本"
      command-placeholder="要发送的文本或 HEX"
      run-badge-label="发送"
      run-option-label="点击后立即发送"
      insert-option-label="插入发送框，可编辑后发送"
      @use="activeView && useSnippet(activeView, $event)"
    />

    <terminal-recording-modal
      v-model:show="showRecordingOptions"
      title="开始串口录制"
      @start="startRecording"
      @after-leave="focusRecordingTarget"
    />

    <terminal-settings-modal
      v-model:show="settingsController.showTerminalSettings.value"
      :draft="settingsController.terminalSettingsDraft"
      :clipboard-permission-state="settingsController.clipboardPermissionState.value"
      :clipboard-permission-label="settingsController.clipboardPermissionLabel.value"
      title="终端设置（SSH 与串口共用）"
      @reset-appearance="settingsController.resetTerminalAppearanceDraft"
      @request-clipboard="settingsController.requestClipboardAccess"
      @save="settingsController.saveTerminalSettings"
    />
  </div>
</template>

<script setup lang="ts">
import { CloseOutline, SearchOutline } from "@vicons/ionicons5";
import { NButton, NDropdown, NIcon, useDialog, useMessage } from "naive-ui";
import { computed, markRaw, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import { RouterLink } from "vue-router";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import {
  fetchBackendSerialPorts,
  fetchBrowserSerialShares,
  fetchTcpSerialTargets,
  saveTcpSerialTargets,
  type BackendSerialPort,
  type BrowserSerialShare,
  type TcpSerialTarget,
} from "@/api";
import { writeClipboard } from "@/utils/clipboard";
import type { CommandSnippet } from "@/utils/commandSnippets";
import TerminalActionBar from "../terminal/TerminalActionBar.vue";
import TerminalAiDrawer from "../terminal/TerminalAiDrawer.vue";
import TerminalAiInlineBar from "../terminal/TerminalAiInlineBar.vue";
import { buildSnippetNameFromCommand, type TerminalAiSnapshotMeta } from "../terminal/terminalAi";
import TerminalCommandPanel from "../terminal/TerminalCommandPanel.vue";
import TerminalPaneHeader from "../terminal/TerminalPaneHeader.vue";
import TerminalPluginEntry from "../terminal/TerminalPluginEntry.vue";
import TerminalRecordingModal from "../terminal/TerminalRecordingModal.vue";
import TerminalSearchBar from "../terminal/TerminalSearchBar.vue";
import TerminalSettingsModal from "../terminal/TerminalSettingsModal.vue";
import TerminalSnippetsModal from "../terminal/TerminalSnippetsModal.vue";
import TerminalSpecialKeyBar from "../terminal/TerminalSpecialKeyBar.vue";
import TerminalSplitButton from "../terminal/TerminalSplitButton.vue";
import TerminalTabBarScroll, { type TerminalTabPickerItem } from "../terminal/TerminalTabBarScroll.vue";
import WebTerminal from "../terminal/WebTerminal.vue";
import { attachTerminalClipboard } from "../terminal/terminalClipboard";
import {
  applyTerminalModifiers,
  buildSpecialKeySequence,
  type TerminalModifier,
  type TerminalSpecialKey,
} from "../terminal/terminalKeys";
import {
  appendTargetRecording,
  beginTargetRecording,
  createEmptyRecordingFields,
  downloadTextFile,
  finishTargetRecording,
  formatFilenameTimestamp,
  safeFilename,
  type RecordingOptions,
} from "../terminal/terminalRecording";
import { terminalSplitMenuOptions } from "../terminal/terminalSplitMenu";
import { useMobileVisualViewport } from "../terminal/useMobileVisualViewport";
import { describeTerminalClipboardError } from "../terminal/useTerminalClipboardPermission";
import { useTerminalSearchController } from "../terminal/useTerminalSearchController";
import { useTerminalSettings } from "../terminal/useTerminalSettings";
import { useTerminalSnippets } from "../terminal/useTerminalSnippets";
import { useTerminalSplit } from "../terminal/useTerminalSplit";
import type { WebTerminalReadyEvent } from "../terminal/WebTerminal.types";
import SerialComposerBar from "./serial/SerialComposerBar.vue";
import SerialDebugBar from "./serial/SerialDebugBar.vue";
import SerialSidebar from "./serial/SerialSidebar.vue";
import {
  BoundedByteRing,
  browserSerialBufferSize,
  createClientId,
  encodeSerialComposerPayload,
  errorMessage,
  formatHexOutput,
  formatSerialFrameSummary,
  formatTcpEndpoint,
  locationText,
  maximumConsecutiveSerialReadErrors,
  recoverableSerialReadErrors,
  serialHistoryBytes,
  serialPauseBufferBytes,
  serialReadErrorName,
  serialRelayMaximumBufferedBytes,
  serialRenderBatchBytes,
  serialRenderQueueBytes,
  settingsMatch,
  statusText,
  websocketUrl,
  type BrowserPortItem,
  type BrowserShareSettings,
  type BrowserShareStatus,
  type Location,
  type ReceiveMode,
  type SerialSession,
  type SerialSettings,
  type SerialView,
  type TcpTargetDraft,
} from "./serial/serialTypes";

const message = useMessage();
const dialog = useDialog();
const { mobileViewportStyle } = useMobileVisualViewport();
const isMac =
  typeof navigator !== "undefined" && /Mac|iPhone|iPad|iPod/i.test(navigator.platform || navigator.userAgent);
const paletteShortcutHint = isMac ? "⌘K" : "Ctrl K";

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

const source = ref<Location>("server");
const browserSupported = "serial" in navigator;
const browserPorts = ref<BrowserPortItem[]>([]);
const browserPortId = ref<string | null>(null);
const serverPorts = ref<BackendSerialPort[]>([]);
const serverPortId = ref<string | null>(null);
const loadingServerPorts = ref(false);
const sharedPorts = ref<BrowserSerialShare[]>([]);
const sharedPortId = ref<string | null>(null);
const loadingSharedPorts = ref(false);
const tcpTargets = ref<TcpSerialTarget[]>([]);
const selectedTcpTargetId = ref<string | null>(null);
const loadingTcpTargets = ref(false);
const savingTcpTargets = ref(false);
const tcpEditorOpen = ref(false);
const editingTcpTargetId = ref("");
const tcpDraft = reactive<TcpTargetDraft>({ name: "", host: "", port: 8899, note: "" });

const sessions = reactive(new Map<string, SerialSession>());
const views = reactive<SerialView[]>([]);
const activeViewId = ref("");
const serialTabPickerItems = computed<TerminalTabPickerItem[]>(() =>
  views.map((view) => {
    const session = sessionFor(view);
    return {
      id: view.id,
      title: view.title,
      subtitle: session ? locationText(session.location) : "",
      status: session?.status || "closed",
    };
  }),
);
const activeView = computed(() => views.find((view) => view.id === activeViewId.value));
const activeSession = computed(() => activeView.value ? sessions.get(activeView.value.sessionKey) : undefined);

const terminalSplit = useTerminalSplit(activeViewId, () => views.map((view) => view.id), "space-station:serial-terminal-split");
const terminalSplitContainerRef = terminalSplit.containerRef;
const terminalSplitOptions = computed(() => terminalSplitMenuOptions(terminalSplit.canSplit.value, terminalSplit.isSplit.value));

const draggedViewId = ref("");
const paneDropTargetId = ref("");
const mobileSetup = ref(false);
const showMobileCommandPanel = ref(false);
const sidebarCollapsed = ref(localStorage.getItem("space-station:serial-sidebar-collapsed") === "true");
const showRecordingOptions = ref(false);
const recordingTargetId = ref("");
const showAiDrawer = ref(false);
const showAiInline = ref(false);
const aiDrawerRef = ref<InstanceType<typeof TerminalAiDrawer> | null>(null);

const settingsController = useTerminalSettings({
  getTerminalHandles: () => views.map((view) => view.terminalView),
  getActiveTerminalHandle: () => activeView.value?.terminalView,
  saveSuccessMessage: "终端设置已同步应用到 SSH 与串口；回滚行数对新终端生效",
});
const terminalSettings = settingsController.terminalSettings;

const snippetsController = useTerminalSnippets({
  quickStorageKey: "serial-show-quick-snippets",
  trimCommand: false,
  getActiveTerminalHandle: () => activeView.value?.terminalView,
});

const searchController = useTerminalSearchController<SerialView>({
  getActivePane: () => activeView.value,
  getAllPanes: () => views,
  isLineNumbersEnabled: () => terminalSettings.showLineNumbers,
  clearQueryOnClose: true,
});

function setSearchInputRef(instance: unknown) {
  searchController.searchInput.value = (instance as { focus: () => void } | null) ?? null;
}

const browserIds = new WeakMap<SerialPort, string>();
let browserSequence = 0;
let sharedRefreshTimer: number | undefined;
let originalThemeColor: string | null = null;

function setThemeColor(color: string) {
  document.querySelectorAll('meta[name="theme-color"]').forEach((element) => element.remove());
  const meta = document.createElement("meta");
  meta.name = "theme-color";
  meta.content = color;
  document.head.appendChild(meta);
}
let shareSettingsTimer: number | undefined;
const sharedRefreshIntervalMs = 2000;

const storedBrowserShareSettings = (() => {
  try { return JSON.parse(localStorage.getItem("space-station:browser-serial-share") || "{}"); }
  catch { return {}; }
})();
const browserShareSettings = reactive<BrowserShareSettings>({
  enabled: storedBrowserShareSettings.enabled === true,
  name: String(storedBrowserShareSettings.name || "我的浏览器串口"),
  writeEnabled: storedBrowserShareSettings.writeEnabled === true,
});

const storedSettings = (() => {
  try { return JSON.parse(localStorage.getItem("space-station:serial-settings") || "{}"); }
  catch { return {}; }
})();
const settings = reactive<SerialSettings>({
  baudRate: Number(storedSettings.baudRate) || 115200,
  dataBits: storedSettings.dataBits === 7 ? 7 : 8,
  stopBits: storedSettings.stopBits === 2 ? 2 : 1,
  parity: ["even", "odd"].includes(storedSettings.parity) ? storedSettings.parity : "none",
  flowControl: storedSettings.flowControl === "hardware" ? "hardware" : "none",
});

const browserPortOptions = computed(() => browserPorts.value.map((item) => ({ label: item.label, value: item.id })));
const serverPortOptions = computed(() => serverPorts.value.map((item) => ({ label: item.name === item.path ? item.path : `${item.name} · ${item.path}`, value: item.id })));
const sharedPortOptions = computed(() => sharedPorts.value.map((item) => ({
  label: `${item.name} · ${item.portLabel}${item.writeEnabled ? " · 可写" : " · 只读"}`,
  value: item.id,
})));

const browserShareStatus = computed<BrowserShareStatus>(() => {
  const browserSessions = Array.from(sessions.values()).filter((session) => session.location === "browser" && session.status === "open" && !session.closing);
  const onlineCount = browserSessions.filter((session) => session.sharing).length;
  if (onlineCount > 0) return { kind: "online", text: `${onlineCount} 个串口已发布，其他客户端将在 2 秒内看到` };
  if (browserSessions.some((session) => session.relaySocket?.readyState === WebSocket.CONNECTING)) return { kind: "pending", text: "正在发布共享…" };
  if (browserSessions.length > 0) return { kind: "offline", text: "共享通道暂时离线，正在自动重连…" };
  return { kind: "pending", text: "请先打开浏览器串口，共享才会发布" };
});

const selectedTcpTarget = computed(() => tcpTargets.value.find((item) => item.id === selectedTcpTargetId.value));
const selectedPortAvailable = computed(() => source.value === "browser"
  ? Boolean(browserPortId.value)
  : source.value === "shared"
    ? Boolean(sharedPortId.value)
    : source.value === "tcp"
      ? Boolean(selectedTcpTarget.value)
      : Boolean(serverPortId.value));

const activePluginContext = computed(() => {
  const session = activeSession.value;
  if (!session) return { transport: undefined, target: undefined, hint: "当前没有打开终端。" };
  if (session.location === "server" || session.location === "tcp") return { transport: "serial", target: session.portId, hint: "" };
  if (session.location === "shared") return { transport: "browser-serial", target: session.pluginTarget || session.portId, hint: "" };
  if (session.shareId && session.bridgeConnected) {
    return { transport: "browser-serial", target: session.pluginTarget || session.shareId, hint: "" };
  }
  return { transport: undefined, target: undefined, hint: "后端插件通道正在连接；本地串口不受影响。" };
});

const mobileActionOptions = computed(() => {
  const view = activeView.value;
  const session = activeSession.value;
  if (!view || !session) return [];
  const options: Array<{ label: string; key: string; disabled?: boolean }> = [];
  if (session.status === "closed" || session.status === "error") options.push({ label: "重新连接", key: "reconnect" });
  options.push(
    { label: showAiDrawer.value ? "关闭 AI 助手" : "AI 终端助手", key: "ai" },
    { label: showMobileCommandPanel.value ? "隐藏底部发送框" : "显示底部发送框", key: "mobile-composer" },
    { label: "搜索终端", key: "search" },
    { label: "命令片段", key: "snippets" },
    { label: "清空终端屏幕", key: "clear" },
    { label: "下载当前 Shell 数据", key: "download-shell" },
    { label: view.recording ? "停止录制" : "开始录制", key: "recording" },
    { label: "终端设置", key: "settings" },
    { label: `位置：${locationText(session.location)}`, key: "location", disabled: true },
    { label: `状态：${statusText(session)}`, key: "status", disabled: true },
    { label: `渲染：${view.renderer === "webgl" ? "GPU" : "Canvas"}`, key: "renderer", disabled: true },
  );
  return options;
});

function collapseSidebar() {
  sidebarCollapsed.value = true;
  localStorage.setItem("space-station:serial-sidebar-collapsed", "true");
}

function expandSidebar() {
  sidebarCollapsed.value = false;
  localStorage.setItem("space-station:serial-sidebar-collapsed", "false");
}

function browserPortLabel(port: SerialPort, index: number) {
  const info = port.getInfo();
  const ids = info.usbVendorId === undefined ? "已授权设备" : `USB ${info.usbVendorId.toString(16).padStart(4, "0")}:${(info.usbProductId ?? 0).toString(16).padStart(4, "0")}`;
  return `${ids} · 串口 ${index + 1}`;
}

function browserPluginTarget(port: SerialPort, index: number) {
  const info = port.getInfo();
  if (info.usbVendorId !== undefined) {
    const vendor = info.usbVendorId.toString(16).padStart(4, "0");
    const product = (info.usbProductId ?? 0).toString(16).padStart(4, "0");
    return `browser-usb:${vendor}:${product}`;
  }
  return `browser-port:${index + 1}`;
}

function registerBrowserPorts(ports: SerialPort[]) {
  browserPorts.value = ports.map((port, index) => {
    let id = browserIds.get(port);
    if (!id) { id = `browser-${++browserSequence}`; browserIds.set(port, id); }
    return { id, label: browserPortLabel(port, index), pluginTarget: browserPluginTarget(port, index), port };
  });
  if (!browserPorts.value.some((item) => item.id === browserPortId.value)) browserPortId.value = browserPorts.value[0]?.id ?? null;
}

async function refreshBrowserPorts() {
  if (!navigator.serial) return;
  try { registerBrowserPorts(await navigator.serial.getPorts()); }
  catch (error) { message.error(errorMessage(error)); }
}

async function requestBrowserPort() {
  if (!navigator.serial) return;
  try {
    const selected = await navigator.serial.requestPort();
    const ports = await navigator.serial.getPorts();
    registerBrowserPorts(ports.includes(selected) ? ports : [...ports, selected]);
    browserPortId.value = browserIds.get(selected) ?? browserPortId.value;
  } catch (error) {
    if ((error as DOMException)?.name !== "NotFoundError") message.error(errorMessage(error));
  }
}

async function refreshServerPorts() {
  loadingServerPorts.value = true;
  try {
    const result = await fetchBackendSerialPorts();
    serverPorts.value = result.ports;
    if (!serverPorts.value.some((item) => item.id === serverPortId.value)) serverPortId.value = serverPorts.value[0]?.id ?? null;
  } catch (error) {
    message.error(`读取服务器串口失败：${errorMessage(error)}`);
  } finally {
    loadingServerPorts.value = false;
  }
}

async function refreshSharedPorts() {
  if (loadingSharedPorts.value) return;
  loadingSharedPorts.value = true;
  try {
    const result = await fetchBrowserSerialShares();
    const ownedShareIds = new Set(Array.from(sessions.values())
      .filter((session) => session.location === "browser" && session.shareId)
      .map((session) => session.shareId!));
    sharedPorts.value = result.shares.filter((item) => !ownedShareIds.has(item.id));
    if (!sharedPorts.value.some((item) => item.id === sharedPortId.value)) sharedPortId.value = sharedPorts.value[0]?.id ?? null;
  } catch (error) {
    message.error(`读取浏览器串口共享失败：${errorMessage(error)}`);
  } finally {
    loadingSharedPorts.value = false;
  }
}

function refreshSharedPortsWhenVisible() {
  if (source.value === "shared" && document.visibilityState === "visible") void refreshSharedPorts();
}

async function refreshTcpTargets() {
  loadingTcpTargets.value = true;
  try {
    const result = await fetchTcpSerialTargets();
    tcpTargets.value = Array.isArray(result.targets) ? result.targets : [];
    if (!tcpTargets.value.some((item) => item.id === selectedTcpTargetId.value)) {
      selectedTcpTargetId.value = tcpTargets.value[0]?.id ?? null;
    }
  } catch (error) {
    message.error(`读取 TCP 串口列表失败：${errorMessage(error)}`);
  } finally {
    loadingTcpTargets.value = false;
  }
}

function startCreateTcpTarget() {
  editingTcpTargetId.value = "";
  Object.assign(tcpDraft, { name: "", host: "", port: 8899, note: "" });
  tcpEditorOpen.value = true;
}

function startEditTcpTarget(target: TcpSerialTarget) {
  editingTcpTargetId.value = target.id;
  Object.assign(tcpDraft, { name: target.name, host: target.host, port: target.port, note: target.note ?? "" });
  tcpEditorOpen.value = true;
}

function cancelTcpEditor() {
  tcpEditorOpen.value = false;
  editingTcpTargetId.value = "";
}

async function saveTcpTarget(connectAfterSave: boolean) {
  const host = tcpDraft.host.trim();
  const port = Math.trunc(Number(tcpDraft.port));
  if (!host) {
    message.warning("请填写 TCP 透传模块的主机或 IP 地址。");
    return;
  }
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    message.warning("端口必须是 1 到 65535 之间的整数。");
    return;
  }
  const now = new Date().toISOString();
  const existing = editingTcpTargetId.value ? tcpTargets.value.find((item) => item.id === editingTcpTargetId.value) : undefined;
  const target: TcpSerialTarget = {
    id: existing?.id ?? createClientId(),
    name: tcpDraft.name.trim() || `${host}:${port}`,
    host,
    port,
    note: tcpDraft.note.trim(),
    createdAt: existing?.createdAt || now,
    updatedAt: now,
  };
  const nextList = existing
    ? tcpTargets.value.map((item) => (item.id === target.id ? target : item))
    : [...tcpTargets.value, target];
  savingTcpTargets.value = true;
  try {
    const result = await saveTcpSerialTargets(nextList);
    tcpTargets.value = result.targets;
    selectedTcpTargetId.value = target.id;
    cancelTcpEditor();
    message.success(existing ? "已更新 TCP 模块配置" : "已保存 TCP 模块配置");
    if (connectAfterSave) {
      const savedTarget = tcpTargets.value.find((item) => item.id === target.id) ?? target;
      await openTcpTarget(savedTarget);
    }
  } catch (error) {
    message.error(`保存 TCP 模块失败：${errorMessage(error)}`);
  } finally {
    savingTcpTargets.value = false;
  }
}

async function deleteTcpTarget(target: TcpSerialTarget) {
  savingTcpTargets.value = true;
  try {
    const nextList = tcpTargets.value.filter((item) => item.id !== target.id);
    const result = await saveTcpSerialTargets(nextList);
    tcpTargets.value = result.targets;
    if (selectedTcpTargetId.value === target.id) selectedTcpTargetId.value = tcpTargets.value[0]?.id ?? null;
    if (editingTcpTargetId.value === target.id) cancelTcpEditor();
    message.success("已删除 TCP 模块配置");
  } catch (error) {
    message.error(`删除 TCP 模块失败：${errorMessage(error)}`);
  } finally {
    savingTcpTargets.value = false;
  }
}

async function openTcpTarget(target: TcpSerialTarget) {
  const endpoint = formatTcpEndpoint(target.host, target.port);
  const key = `tcp:${endpoint}`;
  const existing = sessions.get(key);
  if (existing) {
    const existingView = views.find((view) => view.sessionKey === existing.key);
    if (existingView) activateView(existingView.id);
    return;
  }
  const session = reactive<SerialSession>({
    key,
    location: "tcp",
    portId: endpoint,
    name: target.name || `${target.host}:${target.port}`,
    tcpHost: target.host,
    tcpPort: target.port,
    settings: { ...settings },
    status: "connecting",
    error: "",
    closing: false,
    reconnecting: false,
    rxBytes: 0,
    txBytes: 0,
    dtr: true,
    rts: true,
    history: markRaw(new BoundedByteRing(serialHistoryBytes)),
    renderQueue: markRaw({ buffer: new BoundedByteRing(serialRenderQueueBytes), frame: 0, writing: false, droppedBytes: 0 }),
    socketOpened: false,
    viewers: 0,
    writeEnabled: true,
    bridgeConnected: false,
    sharing: false,
    relayBackpressured: false,
    readOnlyHintShown: false,
    writeChain: Promise.resolve(),
  });
  sessions.set(key, session);
  await addView(session);
  void startSession(session);
}

async function openSelectedPort() {
  if (source.value === "tcp") {
    if (selectedTcpTarget.value) await openTcpTarget(selectedTcpTarget.value);
    return;
  }
  const portId = source.value === "browser" ? browserPortId.value : source.value === "shared" ? sharedPortId.value : serverPortId.value;
  if (!portId) return;
  const key = `${source.value}:${portId}`;
  const existing = sessions.get(key);
  if (existing) {
    const existingView = views.find((view) => view.sessionKey === existing.key);
    if (existingView) activateView(existingView.id);
    if (existing.location !== "shared" && !settingsMatch(existing.settings, settings)) {
      message.warning(`已切换到现有终端；该串口使用 ${existing.settings.baudRate}-${existing.settings.dataBits}-${existing.settings.parity}，关闭后才能修改参数。`);
    }
    return;
  }

  const browserItem = browserPorts.value.find((item) => item.id === portId);
  const serverItem = serverPorts.value.find((item) => item.id === portId);
  const sharedItem = sharedPorts.value.find((item) => item.id === portId);
  const session = reactive<SerialSession>({
    key,
    location: source.value,
    portId,
    name: browserItem?.label ?? sharedItem?.name ?? serverItem?.name ?? portId,
    settings: { ...settings },
    status: "connecting",
    error: "",
    closing: false,
    reconnecting: false,
    rxBytes: 0,
    txBytes: 0,
    dtr: true,
    rts: true,
    history: markRaw(new BoundedByteRing(serialHistoryBytes)),
    renderQueue: markRaw({ buffer: new BoundedByteRing(serialRenderQueueBytes), frame: 0, writing: false, droppedBytes: 0 }),
    socketOpened: false,
    viewers: 0,
    writeEnabled: sharedItem?.writeEnabled ?? true,
    bridgeConnected: false,
    sharing: false,
    relayBackpressured: false,
    readOnlyHintShown: false,
    shareId: source.value === "browser" ? createClientId() : sharedItem?.id,
    pluginTarget: browserItem?.pluginTarget ?? sharedItem?.pluginTarget,
    browserPort: browserItem ? markRaw(browserItem.port) : undefined,
    writeChain: Promise.resolve(),
  });
  sessions.set(key, session);
  await addView(session);
  void startSession(session);
}

async function startSession(session: SerialSession) {
  session.status = "connecting";
  session.error = "";
  session.closing = false;
  try {
    if (session.location === "browser") await openBrowserSession(session);
    else if (session.location === "shared") openSharedSession(session);
    else openServerSession(session);
  } catch (error) {
    failSession(session, errorMessage(error));
  }
}

async function openBrowserSession(session: SerialSession) {
  if (!session.browserPort) throw new Error("浏览器串口授权已失效，请重新选择设备。");
  await session.browserPort.open({ ...session.settings, bufferSize: browserSerialBufferSize });
  if (session.closing) {
    await session.browserPort.close().catch(() => undefined);
    return;
  }
  session.status = "open";
  broadcastNotice(session, `\r\n\x1b[36m[已连接浏览器串口 ${session.name}]\x1b[0m\r\n`);
  if (session.shareId) openBrowserPluginBridge(session);
  const readTask = (async () => {
    let recoverableErrorCount = 0;
    let consecutiveErrorCount = 0;
    while (!session.closing && session.browserPort?.readable) {
      const reader = session.browserPort.readable.getReader();
      session.reader = markRaw(reader);
      try {
        while (!session.closing) {
          const { value, done } = await reader.read();
          if (done) break;
          if (value?.byteLength) {
            consecutiveErrorCount = 0;
            receiveData(session, value);
            const relaySocket = session.relaySocket;
            if (relaySocket?.readyState === WebSocket.OPEN) {
              if (relaySocket.bufferedAmount <= serialRelayMaximumBufferedBytes) {
                relaySocket.send(value);
                session.relayBackpressured = false;
              } else if (!session.relayBackpressured) {
                session.relayBackpressured = true;
                broadcastNotice(session, "\r\n\x1b[33m[共享通道发送积压，已暂停转发；本地串口显示不受影响]\x1b[0m\r\n");
              }
            }
          }
        }
      } catch (error) {
        if (session.closing) break;
        const errorName = serialReadErrorName(error);
        if (!recoverableSerialReadErrors.has(errorName)) throw error;
        recoverableErrorCount += 1;
        consecutiveErrorCount += 1;
        const detail = errorName === "BufferOverrunError"
          ? "接收缓冲区发生溢出，本次可能丢失了部分数据"
          : `串口发生可恢复读取错误：${errorMessage(error)}`;
        broadcastNotice(session, `\r\n\x1b[33m[${detail}；正在继续读取（第 ${recoverableErrorCount} 次）]\x1b[0m\r\n`);
        if (consecutiveErrorCount >= maximumConsecutiveSerialReadErrors) {
          throw new Error(`串口连续读取失败 ${consecutiveErrorCount} 次，已停止读取以避免页面失去响应。`);
        }
        const retryDelay = Math.min(2000, 50 * (2 ** Math.min(consecutiveErrorCount - 1, 6)));
        await new Promise<void>((resolve) => window.setTimeout(resolve, retryDelay));
      } finally {
        reader.releaseLock();
        if (session.reader === reader) session.reader = undefined;
      }
    }
  })();
  session.readTask = readTask;
  let readFailed = false;
  try {
    await readTask;
  } catch (error) {
    readFailed = true;
    throw error;
  } finally {
    if (session.readTask === readTask) session.readTask = undefined;
    if (readFailed || !session.closing) {
      closeBrowserPluginBridge(session);
      if (readFailed) await session.browserPort?.close().catch(() => undefined);
    }
  }
  if (!session.closing) {
    session.status = "closed";
    broadcastNotice(session, "\r\n\x1b[33m[串口读取已结束，按任意键重连]\x1b[0m\r\n");
  }
}

function openBrowserPluginBridge(session: SerialSession) {
  if (!session.shareId) return;
  if (session.relaySocket?.readyState === WebSocket.OPEN || session.relaySocket?.readyState === WebSocket.CONNECTING) return;
  window.clearTimeout(session.relayRetryTimer);
  session.relayRetryTimer = undefined;
  const socket = markRaw(new WebSocket(websocketUrl("/api/tools/serial/browser-share")));
  socket.binaryType = "arraybuffer";
  session.relaySocket = socket;
  socket.onopen = () => {
    if (session.relaySocket !== socket || session.closing) return;
    socket.send(JSON.stringify({
      type: "publish",
      shareId: session.shareId,
      name: browserShareSettings.name.trim() || session.name,
      portLabel: session.name,
      writeEnabled: browserShareSettings.writeEnabled,
      discoverable: browserShareSettings.enabled,
      pluginTarget: session.pluginTarget || session.shareId,
    }));
    window.clearInterval(session.relayKeepaliveTimer);
    session.relayKeepaliveTimer = window.setInterval(() => {
      if (session.relaySocket === socket && socket.readyState === WebSocket.OPEN) {
        socket.send(JSON.stringify({ type: "ping", at: Date.now() }));
      }
    }, 15000);
  };
  socket.onmessage = (event) => {
    if (session.relaySocket !== socket || session.closing) return;
    if (event.data instanceof ArrayBuffer) {
      void writeSession(session, new Uint8Array(event.data)).catch((error) => broadcastNotice(session, `\r\n\x1b[31m[插件或远程写入失败：${errorMessage(error)}]\x1b[0m\r\n`));
      return;
    }
    if (event.data instanceof Blob) {
      void event.data.arrayBuffer().then((data) => writeSession(session, new Uint8Array(data))).catch(() => undefined);
      return;
    }
    try {
      const payload = JSON.parse(String(event.data));
      if (payload.type === "published") {
        session.bridgeConnected = true;
        session.sharing = payload.discoverable === true;
        session.relayRetryAttempt = 0;
        if (session.sharing) broadcastNotice(session, `\r\n\x1b[36m[已共享为“${browserShareSettings.name.trim() || session.name}” · ${browserShareSettings.writeEnabled ? "允许远程写入" : "只读"}]\x1b[0m\r\n`);
      } else if (payload.type === "share-state") {
        const wasSharing = session.sharing;
        session.bridgeConnected = true;
        session.sharing = payload.discoverable === true;
        session.viewers = Number(payload.viewers) || 0;
        if (!wasSharing && session.sharing) {
          broadcastNotice(session, `\r\n\x1b[36m[已共享为“${browserShareSettings.name.trim() || session.name}” · ${browserShareSettings.writeEnabled ? "允许远程写入" : "只读"}]\x1b[0m\r\n`);
        } else if (wasSharing && !session.sharing) {
          broadcastNotice(session, "\r\n\x1b[33m[已停止客户端共享，后端插件继续运行]\x1b[0m\r\n");
        }
      } else if (payload.type === "error") {
        session.bridgeConnected = false;
        session.sharing = false;
        broadcastNotice(session, `\r\n\x1b[31m[后端插件通道失败：${payload.message || "未知错误"}；本地串口仍可使用]\x1b[0m\r\n`);
      }
    } catch { /* Ignore non-protocol text. */ }
  };
  socket.onerror = () => {
    if (session.relaySocket !== socket) return;
    session.bridgeConnected = false;
    session.sharing = false;
  };
  socket.onclose = () => {
    if (session.relaySocket !== socket) return;
    window.clearInterval(session.relayKeepaliveTimer);
    session.relayKeepaliveTimer = undefined;
    session.relaySocket = undefined;
    const wasSharing = session.sharing;
    session.bridgeConnected = false;
    if (wasSharing && !session.closing) broadcastNotice(session, "\r\n\x1b[33m[浏览器串口共享通道已断开，本地串口仍可使用]\x1b[0m\r\n");
    session.sharing = false;
    if (!session.closing && session.status === "open") {
      const attempt = (session.relayRetryAttempt ?? 0) + 1;
      session.relayRetryAttempt = attempt;
      const delay = Math.min(10000, 1000 * (2 ** Math.min(attempt - 1, 3)));
      session.relayRetryTimer = window.setTimeout(() => {
        session.relayRetryTimer = undefined;
        if (!session.closing && session.status === "open") openBrowserPluginBridge(session);
      }, delay);
    }
  };
}

function openSharedSession(session: SerialSession) {
  const socket = markRaw(new WebSocket(websocketUrl("/api/tools/serial/browser-share")));
  socket.binaryType = "arraybuffer";
  session.socket = socket;
  session.socketOpened = false;
  socket.onopen = () => {
    if (session.socket !== socket || session.closing) return;
    session.socketOpened = true;
    socket.send(JSON.stringify({ type: "subscribe", shareId: session.portId }));
    window.clearInterval(session.keepaliveTimer);
    session.keepaliveTimer = window.setInterval(() => {
      if (session.socket === socket && socket.readyState === WebSocket.OPEN) {
        socket.send(JSON.stringify({ type: "ping", at: Date.now() }));
      }
    }, 15000);
  };
  socket.onmessage = (event) => {
    if (session.socket !== socket || session.closing) return;
    if (event.data instanceof ArrayBuffer) { receiveData(session, new Uint8Array(event.data)); return; }
    if (event.data instanceof Blob) { void event.data.arrayBuffer().then((data) => { if (session.socket === socket && !session.closing) receiveData(session, new Uint8Array(data)); }); return; }
    try {
      const payload = JSON.parse(String(event.data));
      if (payload.type === "subscribed") {
        session.status = "open";
        session.writeEnabled = payload.writeEnabled === true;
        session.viewers = Number(payload.viewers) || 1;
        broadcastNotice(session, `\r\n\x1b[36m[已连接浏览器共享串口“${session.name}” · ${session.writeEnabled ? "可写" : "只读"}]\x1b[0m\r\n`);
      } else if (payload.type === "share-state") {
        session.viewers = Number(payload.viewers) || session.viewers;
        session.writeEnabled = payload.writeEnabled === true;
        if (session.writeEnabled) session.readOnlyHintShown = false;
      } else if (payload.type === "write-error") {
        message.warning(payload.message || "共享串口写入失败");
      } else if (payload.type === "unavailable") {
        failSession(session, payload.message || "浏览器串口共享已经离线");
      } else if (payload.type === "error") {
        failSession(session, payload.message || "浏览器串口共享连接失败");
      }
    } catch { /* Ignore non-protocol text. */ }
  };
  socket.onerror = () => {
    if (session.socket !== socket || session.closing) return;
    if (!session.error) failSession(session, session.socketOpened ? "浏览器串口共享连接异常中断。" : "浏览器串口共享 WebSocket 握手失败。");
  };
  socket.onclose = () => {
    if (session.socket !== socket) return;
    window.clearInterval(session.keepaliveTimer);
    session.keepaliveTimer = undefined;
    if (!session.closing && session.status !== "error") {
      session.status = "closed";
      broadcastNotice(session, "\r\n\x1b[33m[浏览器串口共享连接已关闭，按任意键重连]\x1b[0m\r\n");
    }
  };
}

function openServerSession(session: SerialSession, attempt = 0) {
  const socket = markRaw(new WebSocket(websocketUrl("/api/tools/serial/session")));
  let transportError = false;
  socket.binaryType = "arraybuffer";
  session.socket = socket;
  session.socketOpened = false;
  window.clearTimeout(session.retryTimer);
  session.retryTimer = undefined;
  socket.onopen = () => {
    if (session.socket !== socket || session.closing) return;
    session.socketOpened = true;
    if (session.location === "tcp") {
      socket.send(JSON.stringify({ type: "open-tcp", host: session.tcpHost, port: session.tcpPort }));
    } else {
      socket.send(JSON.stringify({
        type: "open",
        port: session.portId,
        options: {
          baudRate: session.settings.baudRate,
          dataBits: session.settings.dataBits,
          stopBits: session.settings.stopBits,
          parity: session.settings.parity,
          flowControl: session.settings.flowControl,
        },
      }));
    }
    window.clearInterval(session.keepaliveTimer);
    session.keepaliveTimer = window.setInterval(() => {
      if (session.socket === socket && socket.readyState === WebSocket.OPEN) {
        socket.send(JSON.stringify({ type: "ping", at: Date.now() }));
      }
    }, 15000);
  };
  socket.onmessage = (event) => {
    if (session.socket !== socket || session.closing) return;
    if (event.data instanceof ArrayBuffer) { receiveData(session, new Uint8Array(event.data)); return; }
    if (event.data instanceof Blob) { void event.data.arrayBuffer().then((data) => { if (session.socket === socket && !session.closing) receiveData(session, new Uint8Array(data)); }); return; }
    try {
      const payload = JSON.parse(String(event.data));
      const transportLabel = session.location === "tcp" ? "TCP 串口" : "服务器串口";
      if (payload.type === "opened") {
        session.status = "open";
        session.viewers = Number(payload.viewers) || 1;
        broadcastNotice(session, `\r\n\x1b[36m[已连接${transportLabel} ${session.name} · ${payload.viewers ?? 1} 个订阅]\x1b[0m\r\n`);
      } else if (payload.type === "state" && payload.status) {
        session.status = payload.status === "open" ? "open" : "closed";
        session.viewers = Number(payload.viewers) || session.viewers;
      } else if (payload.type === "error") {
        failSession(session, payload.message || `${transportLabel}连接失败`);
      }
    } catch { /* Ignore non-protocol text. */ }
  };
  socket.onerror = () => {
    if (session.socket !== socket || session.closing) return;
    transportError = true;
    if (session.socketOpened && !session.error) failSession(session, "串口 WebSocket 连接异常中断，请检查网络或后端日志。");
  };
  socket.onclose = (event) => {
    window.clearInterval(session.keepaliveTimer);
    session.keepaliveTimer = undefined;
    if (session.socket !== socket || session.closing) return;
    if (!session.socketOpened && attempt < 2) {
      session.status = "connecting";
      session.error = "";
      const delay = attempt === 0 ? 350 : 1000;
      session.retryTimer = window.setTimeout(() => {
        session.retryTimer = undefined;
        if (!session.closing) openServerSession(session, attempt + 1);
      }, delay);
      return;
    }
    if (!session.socketOpened) {
      failSession(session, `串口 WebSocket 握手失败（关闭代码 ${event.code}${transportError ? "，网络错误" : ""}），请检查访问地址、客户端证书或后端状态。`);
      return;
    }
    if (!session.closing && session.status !== "error") {
      session.status = "closed";
      const detail = event.reason ? `：${event.reason}` : event.code !== 1000 ? `（代码 ${event.code}）` : "";
      const transportLabel = session.location === "tcp" ? "TCP 串口" : "服务器串口";
      broadcastNotice(session, `\r\n\x1b[33m[${transportLabel}连接已关闭${detail}，按任意键重连]\x1b[0m\r\n`);
    }
  };
}

function failSession(session: SerialSession, reason: string) {
  session.status = "error";
  session.error = reason;
  stopRepeatForSession(session.key);
  broadcastNotice(session, `\r\n\x1b[31m[连接失败：${reason}]\x1b[0m\r\n\x1b[33m[按任意键重连]\x1b[0m\r\n`);
}

function receiveData(session: SerialSession, input: Uint8Array) {
  const data = input.slice();
  session.rxBytes += data.byteLength;
  session.history.append(data);
  views.filter((view) => view.sessionKey === session.key).forEach((view) => {
    if (appendTargetRecording(view, data, terminalSettings.recordingMaxMiB)) {
      message.warning(`录制缓冲区已达到 ${terminalSettings.recordingMaxMiB} MiB 上限`);
    }
  });
  enqueueTerminalData(session, data);
}

function enqueueTerminalData(session: SerialSession, data: Uint8Array) {
  if (!views.some((view) => view.sessionKey === session.key && view.terminalView)) return;
  const queue = session.renderQueue;
  queue.droppedBytes += queue.buffer.append(data);
  scheduleTerminalFlush(session);
}

function scheduleTerminalFlush(session: SerialSession) {
  const queue = session.renderQueue;
  if (queue.frame || queue.writing || !queue.buffer.byteLength) return;
  queue.frame = window.requestAnimationFrame(() => {
    queue.frame = 0;
    flushTerminalData(session);
  });
}

function writeBytesToView(view: SerialView, bytes: Uint8Array, onDone?: () => void) {
  const handle = view.terminalView;
  if (!handle) {
    onDone?.();
    return;
  }
  if (view.receiveMode === "hex") {
    const formatted = formatHexOutput(bytes, view.hexColumnCount);
    view.hexColumnCount = formatted.nextColumn;
    handle.write(formatted.text, onDone);
    return;
  }
  handle.write(bytes, onDone);
}

function flushTerminalData(session: SerialSession) {
  const queue = session.renderQueue;
  if (queue.writing || !queue.buffer.byteLength) return;
  const sessionViews = views.filter((view) => view.sessionKey === session.key && view.terminalView);
  if (!sessionViews.length) return;

  const rawBatch = queue.buffer.take(serialRenderBatchBytes);
  const dropped = queue.droppedBytes;
  queue.droppedBytes = 0;
  const dropNotice = dropped
    ? `\x1b[0m\r\n\x1b[33m[终端输出过快，已跳过 ${dropped} 字节以保持页面响应]\x1b[0m\r\n`
    : "";

  const liveViews: SerialView[] = [];
  for (const view of sessionViews) {
    if (view.paused) {
      view.pauseDroppedBytes += view.pauseBuffer.append(rawBatch);
      view.pauseBufferedBytes = view.pauseBuffer.byteLength;
    } else {
      liveViews.push(view);
    }
  }
  if (!liveViews.length) {
    scheduleTerminalFlush(session);
    return;
  }

  queue.writing = true;
  let pending = liveViews.length;
  const completed = () => {
    pending -= 1;
    if (pending > 0) return;
    queue.writing = false;
    scheduleTerminalFlush(session);
  };
  for (const view of liveViews) {
    if (dropNotice) view.terminalView?.write(dropNotice);
    writeBytesToView(view, rawBatch, completed);
  }
}

function broadcastNotice(session: SerialSession, text: string) {
  views.filter((view) => view.sessionKey === session.key).forEach((view) => view.terminalView?.write(text));
}

async function writeSession(session: SerialSession, data: Uint8Array) {
  if (session.status !== "open") throw new Error("串口尚未连接。");
  const task = session.writeChain.catch(() => undefined).then(async () => {
    if (session.status !== "open") throw new Error("串口尚未连接。");
    if (session.location === "server" || session.location === "shared" || session.location === "tcp") {
      if (session.socket?.readyState !== WebSocket.OPEN) throw new Error(session.location === "tcp" ? "TCP 串口连接已断开。" : "服务器串口连接已断开。");
      if (session.location === "shared" && !session.writeEnabled) throw new Error("该浏览器共享串口为只读，拥有者未允许远程写入。");
      session.socket.send(data);
      session.txBytes += data.byteLength;
      return;
    }
    if (!session.browserPort?.writable) throw new Error("浏览器串口不可写。");
    const writer = session.browserPort.writable.getWriter();
    try {
      await writer.write(data);
      session.txBytes += data.byteLength;
    } finally {
      writer.releaseLock();
    }
  });
  session.writeChain = task.catch(() => undefined);
  await task;
}

async function addView(session: SerialSession) {
  const view = reactive<SerialView>({
    id: createClientId(),
    sessionKey: session.key,
    title: session.name,
    command: "",
    commandHistory: [],
    sendMode: "text",
    receiveMode: "text",
    lineEnding: "none",
    paused: false,
    pauseBuffer: markRaw(new BoundedByteRing(serialPauseBufferBytes)),
    pauseDroppedBytes: 0,
    pauseBufferedBytes: 0,
    hexColumnCount: 0,
    repeatEnabled: false,
    repeatIntervalMs: 1000,
    ctrlModifier: false,
    altModifier: false,
    renderer: "canvas",
    searchResultIndex: -1,
    searchResultCount: 0,
    searchResultLimited: false,
    ...createEmptyRecordingFields(),
  });
  views.push(view);
  activeViewId.value = view.id;
  mobileSetup.value = false;
  await nextTick();
}

function handleTerminalReady(view: SerialView, event: WebTerminalReadyEvent) {
  const session = sessions.get(view.sessionKey);
  if (!session) return;
  view.terminalView = event.handle;
  event.terminal.attachCustomKeyEventHandler((keyboardEvent) => {
    if (keyboardEvent.key === "F12") return false;
    if (keyboardEvent.type !== "keydown") return true;
    const key = keyboardEvent.key.toLowerCase();
    const isMetaShortcut = keyboardEvent.metaKey && !keyboardEvent.ctrlKey && !keyboardEvent.altKey;
    const isCtrlShiftShortcut = keyboardEvent.ctrlKey && keyboardEvent.shiftKey && !keyboardEvent.altKey && !keyboardEvent.metaKey;
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "f") {
      if (!keyboardEvent.defaultPrevented) searchController.toggleSearch();
      keyboardEvent.preventDefault();
      return false;
    }
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "k") {
      if (!keyboardEvent.defaultPrevented) toggleAiInline();
      keyboardEvent.preventDefault();
      return false;
    }
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "g" && terminalSettings.showLineNumbers) {
      view.terminalView?.openGotoLine();
      keyboardEvent.preventDefault();
      return false;
    }
    if ((keyboardEvent.ctrlKey || keyboardEvent.metaKey) && key === "c" && event.terminal.hasSelection()) {
      keyboardEvent.preventDefault();
      const selection = event.terminal.getSelection();
      if (selection) {
        void writeClipboard(selection).then((success) => {
          if (!success) settingsController.warnClipboardAccess("浏览器不允许复制终端选区，请检查站点剪贴板权限");
        });
      }
      return false;
    }
    return true;
  });
  view.clipboardCleanup?.();
  view.clipboardCleanup = attachTerminalClipboard(event.terminal, event.element, {
    copyOnSelect: () => terminalSettings.copyOnSelect,
    pasteOnRightClick: () => terminalSettings.pasteOnRightClick,
    canPaste: () => session.status === "open",
    canReadClipboard: settingsController.canReadClipboardAutomatically,
    onCopyError: () => settingsController.warnClipboardAccess("浏览器不允许自动写入剪贴板，请检查站点权限"),
    onPasteUnavailable: () => settingsController.notifyClipboardFallbackHint("未获得自动读取权限，已保留浏览器原生右键菜单"),
    onPasteError: (error) => {
      settingsController.markClipboardReadFailed();
      message.error(`${describeTerminalClipboardError(error)}；下次右键将显示原生菜单`);
    },
  });
  const history = session.history.snapshot();
  if (history.byteLength) writeBytesToView(view, history);
  scheduleTerminalFlush(session);
}

function handleTerminalData(view: SerialView, data: string) {
  const session = sessions.get(view.sessionKey);
  if (!session) return;
  if (session.status === "closed" || session.status === "error") {
    void reconnectSession(session);
    return;
  }
  if (session.status !== "open") return;
  if (session.location === "shared" && !session.writeEnabled) {
    if (!session.readOnlyHintShown) {
      session.readOnlyHintShown = true;
      message.info("该浏览器串口共享为只读，拥有者需要开启“允许其他客户端写入”");
    }
    return;
  }
  const output = applyTerminalModifiers(view, data);
  void writeSession(session, new TextEncoder().encode(output)).catch((error) => message.error(errorMessage(error)));
}

function toggleViewModifier(view: SerialView, modifier: TerminalModifier) {
  if (modifier === "ctrl") view.ctrlModifier = !view.ctrlModifier;
  else view.altModifier = !view.altModifier;
  view.terminalView?.focus();
}

function sendSpecialKey(view: SerialView, key: TerminalSpecialKey) {
  const session = sessions.get(view.sessionKey);
  if (!session || !canWrite(view)) return;
  const data = buildSpecialKeySequence(view, key, view.terminalView?.getTerminal());
  if (data) void writeSession(session, new TextEncoder().encode(data)).catch((error) => message.error(errorMessage(error)));
  view.terminalView?.focus();
}

function activateView(viewId: string) {
  activeViewId.value = viewId;
  mobileSetup.value = false;
  const view = views.find((item) => item.id === viewId);
  focusTerminalAfterUi(view);
  searchController.syncActivePaneSearch(view);
}

function handleViewDragStart(event: DragEvent, viewId: string) {
  draggedViewId.value = viewId;
  paneDropTargetId.value = "";
  if (event.dataTransfer) {
    event.dataTransfer.effectAllowed = "move";
    event.dataTransfer.setData("text/plain", viewId);
  }
}

function handlePaneDragOver(event: DragEvent, targetId: string) {
  const sourceId = draggedViewId.value || event.dataTransfer?.getData("text/plain") || "";
  if (!sourceId || sourceId === targetId || !views.some((view) => view.id === sourceId)) return;
  if (event.dataTransfer) event.dataTransfer.dropEffect = "move";
  paneDropTargetId.value = targetId;
}

function handlePaneDragLeave(event: DragEvent, targetId: string) {
  const current = event.currentTarget as HTMLElement;
  if (event.relatedTarget instanceof Node && current.contains(event.relatedTarget)) return;
  if (paneDropTargetId.value === targetId) paneDropTargetId.value = "";
}

function handlePaneDrop(event: DragEvent, targetId: string) {
  const sourceId = draggedViewId.value || event.dataTransfer?.getData("text/plain") || "";
  if (terminalSplit.movePaneTo(sourceId, targetId)) {
    mobileSetup.value = false;
    nextTick(() => views.find((view) => view.id === sourceId)?.terminalView?.focus());
  }
  finishViewDrag();
}

function finishViewDrag() {
  draggedViewId.value = "";
  paneDropTargetId.value = "";
}

function handleTerminalSplitAction(key: string | number) {
  if (key === "close-pane") terminalSplit.closeFocusedPane();
  else if (key === "close-all") terminalSplit.closeSplit();
  else if (key === "columns" || key === "rows") terminalSplit.split(key);
  focusTerminalAfterUi();
}

function maximizeSplitPane(viewId: string) {
  terminalSplit.maximizePane(viewId);
  nextTick(() => {
    const view = views.find((item) => item.id === viewId);
    view?.terminalView?.fit();
    view?.terminalView?.focus();
  });
}

function closeSplitPane(viewId: string) {
  terminalSplit.closePane(viewId);
  nextTick(() => {
    activeView.value?.terminalView?.fit();
    activeView.value?.terminalView?.focus();
  });
}

function paneBadgeFor(view: SerialView) {
  const session = sessions.get(view.sessionKey);
  if (!session) return "";
  if (session.location === "tcp") return "TCP";
  if (session.location === "shared") return session.writeEnabled ? "共享" : "只读";
  return `${session.settings.baudRate} ${formatSerialFrameSummary(session.settings)}`;
}

function clearViewTerminal(view: SerialView) {
  view.hexColumnCount = 0;
  view.pauseBuffer.clear();
  view.pauseDroppedBytes = 0;
  view.pauseBufferedBytes = 0;
  view.terminalView?.clear();
  view.terminalView?.focus();
}

function setViewReceiveMode(view: SerialView, mode: ReceiveMode) {
  if (view.receiveMode === mode) return;
  view.receiveMode = mode;
  view.hexColumnCount = 0;
  view.terminalView?.write(mode === "hex" ? "\r\n\x1b[36m[接收模式：HEX]\x1b[0m\r\n" : "\r\n\x1b[36m[接收模式：ASCII]\x1b[0m\r\n");
  view.terminalView?.focus();
}

function toggleViewPause(view: SerialView) {
  view.paused = !view.paused;
  if (!view.paused) {
    if (view.pauseDroppedBytes > 0) {
      view.terminalView?.write(`\x1b[0m\r\n\x1b[33m[暂停期间缓存超出上限，已跳过 ${view.pauseDroppedBytes} 字节]\x1b[0m\r\n`);
      view.pauseDroppedBytes = 0;
    }
    const buffered = view.pauseBuffer.take(view.pauseBuffer.byteLength);
    view.pauseBufferedBytes = 0;
    if (buffered.byteLength > 0) writeBytesToView(view, buffered);
  }
  view.terminalView?.focus();
}

async function changeSessionBaudRate(session: SerialSession, baudRate: number) {
  session.settings = { ...session.settings, baudRate };
  settings.baudRate = baudRate;
  broadcastNotice(session, `\r\n\x1b[36m[正在切换波特率至 ${baudRate}…]\x1b[0m\r\n`);
  await reconnectSession(session, true);
}

async function toggleSessionSignal(session: SerialSession, signal: "dtr" | "rts") {
  if (session.status !== "open") return;
  const nextDtr = signal === "dtr" ? !session.dtr : session.dtr;
  const nextRts = signal === "rts" ? !session.rts : session.rts;
  try {
    if (session.location === "server") {
      if (session.socket?.readyState !== WebSocket.OPEN) throw new Error("服务器串口连接已断开。");
      session.socket.send(JSON.stringify({ type: "signals", dtr: nextDtr, rts: nextRts }));
    } else if (session.location === "browser") {
      if (!session.browserPort?.setSignals) throw new Error("当前浏览器不支持硬件信号控制。");
      await session.browserPort.setSignals({ dataTerminalReady: nextDtr, requestToSend: nextRts });
    } else {
      return;
    }
    session.dtr = nextDtr;
    session.rts = nextRts;
  } catch (error) {
    message.error(`设置 ${signal.toUpperCase()} 失败：${errorMessage(error)}`);
  }
}

async function sendSessionBreak(session: SerialSession) {
  if (session.status !== "open") return;
  try {
    if (session.location === "server") {
      if (session.socket?.readyState !== WebSocket.OPEN) throw new Error("服务器串口连接已断开。");
      session.socket.send(JSON.stringify({ type: "break", durationMs: 250 }));
    } else if (session.location === "browser") {
      if (!session.browserPort?.setSignals) throw new Error("当前浏览器不支持发送 BREAK 信号。");
      await session.browserPort.setSignals({ break: true });
      await new Promise<void>((resolve) => window.setTimeout(resolve, 250));
      if (!session.closing && session.status === "open") {
        await session.browserPort.setSignals({ break: false });
      }
    } else {
      return;
    }
    broadcastNotice(session, "\r\n\x1b[36m[已发送 BREAK 信号]\x1b[0m\r\n");
  } catch (error) {
    message.error(`发送 BREAK 失败：${errorMessage(error)}`);
  }
}

function resetSessionStats(session: SerialSession) {
  session.rxBytes = 0;
  session.txBytes = 0;
}

function stopViewRepeat(view: SerialView) {
  if (view.repeatTimer !== undefined) {
    window.clearInterval(view.repeatTimer);
    view.repeatTimer = undefined;
  }
  view.repeatEnabled = false;
}

function stopRepeatForSession(sessionKey: string) {
  views.filter((view) => view.sessionKey === sessionKey).forEach(stopViewRepeat);
}

function setViewRepeatEnabled(view: SerialView, enabled: boolean) {
  stopViewRepeat(view);
  if (!enabled) return;
  const session = sessions.get(view.sessionKey);
  if (!session || !canWrite(view) || !view.command.trim()) return;
  let payload: Uint8Array;
  try {
    payload = encodeSerialComposerPayload(view.command, view.sendMode, view.lineEnding);
  } catch (error) {
    message.error(errorMessage(error));
    return;
  }
  rememberCommand(view, view.command);
  const interval = Math.max(50, Math.min(60000, Math.trunc(Number(view.repeatIntervalMs) || 1000)));
  view.repeatIntervalMs = interval;
  view.repeatEnabled = true;
  const sendTick = () => {
    const liveSession = sessions.get(view.sessionKey);
    if (!view.repeatEnabled || !liveSession || !canWrite(view)) {
      stopViewRepeat(view);
      return;
    }
    void writeSession(liveSession, payload).catch((error) => {
      stopViewRepeat(view);
      message.error(`定时发送已停止：${errorMessage(error)}`);
    });
  };
  sendTick();
  view.repeatTimer = window.setInterval(sendTick, interval);
}

function rememberCommand(view: SerialView, command: string) {
  const normalized = command.trimEnd();
  if (!normalized) return;
  view.commandHistory = [normalized, ...view.commandHistory.filter((item) => item !== normalized)].slice(0, 30);
}

function finishTerminalSplitResize(event: PointerEvent) {
  terminalSplit.stopResize(event);
}

async function performCloseView(viewId: string) {
  const index = views.findIndex((view) => view.id === viewId);
  if (index < 0) return;
  const [view] = views.splice(index, 1);
  stopViewRepeat(view);
  view.pauseBuffer.clear();
  view.clipboardCleanup?.();
  if (activeViewId.value === viewId) activeViewId.value = views[Math.min(index, views.length - 1)]?.id ?? "";
  if (!views.some((candidate) => candidate.sessionKey === view.sessionKey)) {
    const session = sessions.get(view.sessionKey);
    if (session) {
      sessions.delete(view.sessionKey);
      await closeSession(session);
    }
  }
}

function closeView(viewId: string) {
  const view = views.find((item) => item.id === viewId);
  if (!view) return;
  const session = sessions.get(view.sessionKey);
  const reasons: string[] = [];
  if (view.recording) reasons.push("正在录制串口日志");
  if (view.repeatEnabled) reasons.push("正在定时循环发送");
  if (session && (session.status === "open" || session.status === "connecting")) reasons.push("串口仍处于连接状态");
  if (reasons.length > 0) {
    dialog.warning({
      title: `关闭串口「${view.title}」？`,
      content: `当前标签页${reasons.join("、")}，关闭后将中断连接并丢弃未下载的录制内容。确认关闭吗？`,
      positiveText: "确认关闭",
      negativeText: "取消",
      onPositiveClick: () => {
        void performCloseView(viewId);
      },
    });
    return;
  }
  void performCloseView(viewId);
}

async function closeSession(session: SerialSession) {
  stopRepeatForSession(session.key);
  session.closing = true;
  session.status = "closed";
  if (session.renderQueue.frame) {
    window.cancelAnimationFrame(session.renderQueue.frame);
    session.renderQueue.frame = 0;
  }
  session.renderQueue.writing = false;
  session.renderQueue.droppedBytes = 0;
  session.renderQueue.buffer.clear();
  session.history.clear();
  if (session.location === "server" || session.location === "shared" || session.location === "tcp") {
    window.clearInterval(session.keepaliveTimer);
    session.keepaliveTimer = undefined;
    window.clearTimeout(session.retryTimer);
    session.retryTimer = undefined;
    const socket = session.socket;
    if ((session.location === "server" || session.location === "tcp") && socket?.readyState === WebSocket.OPEN) {
      socket.send(JSON.stringify({ type: "close" }));
    }
    if (socket) {
      socket.onopen = null;
      socket.onmessage = null;
      socket.onerror = null;
      socket.onclose = null;
      socket.close();
    }
    session.socket = undefined;
    return;
  }
  closeBrowserPluginBridge(session);
  await session.reader?.cancel().catch(() => undefined);
  await session.readTask?.catch(() => undefined);
  await session.browserPort?.close().catch(() => undefined);
}

function closeBrowserPluginBridge(session: SerialSession) {
  window.clearInterval(session.relayKeepaliveTimer);
  session.relayKeepaliveTimer = undefined;
  window.clearTimeout(session.relayRetryTimer);
  session.relayRetryTimer = undefined;
  session.relayRetryAttempt = 0;
  const relay = session.relaySocket;
  if (relay) {
    relay.onopen = null;
    relay.onmessage = null;
    relay.onerror = null;
    relay.onclose = null;
    relay.close();
  }
  session.relaySocket = undefined;
  session.bridgeConnected = false;
  session.sharing = false;
  session.viewers = 0;
}

async function reconnectActive() {
  const session = activeSession.value;
  if (!session) return;
  focusTerminalAfterUi();
  await reconnectSession(session);
}

async function reconnectSession(session: SerialSession, force = false) {
  if (session.reconnecting || (!force && session.status === "open")) return;
  session.reconnecting = true;
  session.error = "";
  if (!force) broadcastNotice(session, "\r\n\x1b[36m[正在重新连接串口…]\x1b[0m\r\n");
  try {
    const closing = closeSession(session);
    session.status = "connecting";
    await closing;
    if (force && session.location === "server") {
      await new Promise<void>((resolve) => window.setTimeout(resolve, 80));
    }
    await startSession(session);
  } finally {
    session.reconnecting = false;
  }
}

function sessionFor(view: SerialView) {
  return sessions.get(view.sessionKey);
}

function canWrite(view: SerialView) {
  const session = sessions.get(view.sessionKey);
  return session?.status === "open" && (session.location !== "shared" || session.writeEnabled);
}

function handleMobileAction(key: string) {
  const view = activeView.value;
  if (!view) return;
  if (key === "reconnect") void reconnectActive();
  else if (key === "ai") toggleAiDrawer();
  else if (key === "mobile-composer") {
    showMobileCommandPanel.value = !showMobileCommandPanel.value;
    nextTick(() => view.terminalView?.fit());
  } else if (key === "search") searchController.toggleSearch();
  else if (key === "snippets") snippetsController.openSnippets();
  else if (key === "clear") clearViewTerminal(view);
  else if (key === "download-shell") downloadCurrentShell(view);
  else if (key === "recording") toggleRecording(view);
  else if (key === "settings") settingsController.openTerminalSettings();
}

async function sendRawCommand(view: SerialView, rawCommand: string) {
  const session = sessions.get(view.sessionKey);
  if (!session || !rawCommand) return false;
  try {
    const data = encodeSerialComposerPayload(rawCommand, view.sendMode, view.lineEnding);
    await writeSession(session, data);
    rememberCommand(view, rawCommand);
    return true;
  } catch (error) {
    message.error(errorMessage(error));
    return false;
  }
}

async function sendFromComposer(view: SerialView) {
  const sent = await sendRawCommand(view, view.command);
  if (sent && !view.repeatEnabled) view.command = "";
}

function fitVisibleViews() {
  nextTick(() => {
    for (const view of views) {
      if (terminalSplit.isPaneVisible(view.id)) {
        view.terminalView?.fit();
      }
    }
  });
}

function toggleAiDrawer() {
  showAiDrawer.value = !showAiDrawer.value;
  fitVisibleViews();
}

function closeAiDrawer() {
  if (!showAiDrawer.value) return;
  showAiDrawer.value = false;
  fitVisibleViews();
  focusTerminalAfterUi();
}

function toggleAiInline() {
  showAiInline.value = !showAiInline.value;
  fitVisibleViews();
  if (!showAiInline.value) focusTerminalAfterUi();
}

function closeAiInline() {
  if (!showAiInline.value) return;
  showAiInline.value = false;
  fitVisibleViews();
  focusTerminalAfterUi();
}

function openAiDrawerFromInline() {
  showAiInline.value = false;
  showAiDrawer.value = true;
  fitVisibleViews();
}

function continueInlineInDrawer(payload: { prompt: string; reply: string; model?: string }) {
  showAiInline.value = false;
  showAiDrawer.value = true;
  fitVisibleViews();
  void nextTick(() => {
    aiDrawerRef.value?.continueFromInline(payload);
  });
}

function handleSelectionAskAi(view: SerialView, payload: { selection: string; prompt?: string }) {
  activateView(view.id);
  showAiDrawer.value = true;
  fitVisibleViews();
  void nextTick(() => {
    void aiDrawerRef.value?.askWithSelection(payload.selection, payload.prompt);
  });
}

function getAiTerminalMeta(): TerminalAiSnapshotMeta {
  const view = activeView.value;
  const session = activeSession.value;
  if (!view || !session) return {};
  return {
    title: view.title,
    protocol: locationText(session.location),
    target: session.location === "tcp" ? `${session.tcpHost}:${session.tcpPort}` : session.portId,
    baudRate: session.location === "tcp" ? undefined : session.settings.baudRate,
    receiveMode: view.receiveMode,
    sendMode: view.sendMode,
    lineEnding: view.lineEnding,
  };
}

function insertAiCommand(command: string) {
  const view = activeView.value;
  if (!view) return;
  view.command = command;
  settingsController.setShowCommandComposer(true);
  showMobileCommandPanel.value = true;
  nextTick(() => view.terminalView?.fit());
  message.success("已填入发送框");
}

async function runAiCommand(command: string): Promise<boolean> {
  const view = activeView.value;
  if (!view) return false;
  if (!canWrite(view)) {
    message.warning("当前串口尚未连接或为只读模式");
    return false;
  }
  const sent = await sendRawCommand(view, command);
  view.terminalView?.focus();
  return sent;
}

function saveAiSnippet(command: string) {
  snippetsController.quickSaveSnippet(command, buildSnippetNameFromCommand(command));
}

async function useSnippet(view: SerialView, snippet: CommandSnippet) {
  snippetsController.showSnippets.value = false;
  if (snippet.action === "insert") {
    view.command = snippet.command;
    settingsController.setShowCommandComposer(true);
    nextTick(() => view.terminalView?.fit());
    return;
  }
  await sendRawCommand(view, snippet.command);
  view.terminalView?.focus();
}

function downloadCurrentShell(view: SerialView) {
  const content = view.terminalView?.getBufferText() ?? "";
  if (!content) {
    message.warning("当前终端没有可下载的数据");
    focusTerminalAfterUi(view);
    return;
  }
  downloadTextFile(`${safeFilename(view.title) || "serial"}-shell-${formatFilenameTimestamp(new Date())}.log`, `${content}\n`);
  message.success("当前 Shell 数据已下载");
  focusTerminalAfterUi(view);
}

function toggleRecording(view: SerialView) {
  if (!view.recording) {
    recordingTargetId.value = view.id;
    showRecordingOptions.value = true;
    return;
  }
  const { filename, content } = finishTargetRecording(view, { label: view.title || "serial" });
  downloadTextFile(filename, content);
  message.success("录制已停止并下载");
  focusTerminalAfterUi(view);
}

function startRecording(options: RecordingOptions) {
  const view = views.find((item) => item.id === recordingTargetId.value);
  if (!view) return;
  beginTargetRecording(view, options);
  showRecordingOptions.value = false;
  message.success("串口录制已开始");
  focusTerminalAfterUi(view);
}

function focusRecordingTarget() {
  focusTerminalAfterUi(views.find((view) => view.id === recordingTargetId.value));
}

function focusTerminalAfterUi(view = activeView.value) {
  if (!view) return;
  const viewId = view.id;
  void nextTick(() => {
    window.requestAnimationFrame(() => {
      if (showRecordingOptions.value) return;
      views.find((item) => item.id === viewId)?.terminalView?.focus();
    });
  });
}

function handleGlobalShortcut(event: KeyboardEvent) {
  const key = event.key.toLowerCase();
  const isMetaShortcut = event.metaKey && !event.ctrlKey && !event.altKey;
  const isCtrlShiftShortcut = event.ctrlKey && event.shiftKey && !event.altKey && !event.metaKey;
  if ((isMetaShortcut || isCtrlShiftShortcut) && key === "k" && activeView.value) {
    event.preventDefault();
    toggleAiInline();
    return;
  }
  searchController.handleTerminalShortcut(event);
}

function handleBrowserSerialHotplug() {
  void refreshBrowserPorts();
}

watch(settings, (value) => localStorage.setItem("space-station:serial-settings", JSON.stringify(value)), { deep: true });
watch(browserShareSettings, (value) => {
  localStorage.setItem("space-station:browser-serial-share", JSON.stringify(value));
  window.clearTimeout(shareSettingsTimer);
  shareSettingsTimer = window.setTimeout(() => {
    sessions.forEach((session) => {
      if (session.location !== "browser" || session.status !== "open" || session.closing) return;
      if (session.bridgeConnected && session.relaySocket?.readyState === WebSocket.OPEN) {
        session.relaySocket.send(JSON.stringify({
          type: "update",
          name: browserShareSettings.name.trim() || session.name,
          writeEnabled: browserShareSettings.writeEnabled,
          discoverable: browserShareSettings.enabled,
        }));
      } else {
        session.shareId ||= createClientId();
        openBrowserPluginBridge(session);
      }
    });
  }, 250);
}, { deep: true });

watch(source, (value) => {
  window.clearInterval(sharedRefreshTimer);
  sharedRefreshTimer = undefined;
  if (value === "server") void refreshServerPorts();
  else if (value === "tcp") void refreshTcpTargets();
  else if (value === "shared") {
    void refreshSharedPorts();
    sharedRefreshTimer = window.setInterval(refreshSharedPortsWhenVisible, sharedRefreshIntervalMs);
  } else {
    void refreshBrowserPorts();
  }
});

onMounted(() => {
  const viewport = document.querySelector<HTMLMetaElement>('meta[name="viewport"]');
  if (viewport && !viewport.content.includes("viewport-fit=cover")) {
    viewport.content += ", viewport-fit=cover";
  }
  const themeColor = document.querySelector<HTMLMetaElement>('meta[name="theme-color"]');
  originalThemeColor = themeColor?.content ?? "#edf1f5";
  setThemeColor("#0d1318");
  document.documentElement.classList.add("serial-page-lock");
  document.body.classList.add("serial-page-lock");
  void refreshServerPorts();
  void refreshBrowserPorts();
  void refreshSharedPorts();
  void refreshTcpTargets();
  void settingsController.refreshClipboardPermission();
  window.addEventListener("keydown", handleGlobalShortcut, true);
  window.addEventListener("focus", refreshSharedPortsWhenVisible);
  document.addEventListener("visibilitychange", refreshSharedPortsWhenVisible);
  navigator.serial?.addEventListener?.("connect", handleBrowserSerialHotplug);
  navigator.serial?.addEventListener?.("disconnect", handleBrowserSerialHotplug);
});

onBeforeUnmount(() => {
  searchController.disposeSearch();
  if (originalThemeColor !== null) setThemeColor(originalThemeColor);
  document.documentElement.classList.remove("serial-page-lock");
  document.body.classList.remove("serial-page-lock");
  window.clearInterval(sharedRefreshTimer);
  window.clearTimeout(shareSettingsTimer);
  settingsController.disposeClipboardPermission();
  window.removeEventListener("keydown", handleGlobalShortcut, true);
  window.removeEventListener("focus", refreshSharedPortsWhenVisible);
  document.removeEventListener("visibilitychange", refreshSharedPortsWhenVisible);
  navigator.serial?.removeEventListener?.("connect", handleBrowserSerialHotplug);
  navigator.serial?.removeEventListener?.("disconnect", handleBrowserSerialHotplug);
  views.forEach((view) => {
    stopViewRepeat(view);
    view.clipboardCleanup?.();
  });
  sessions.forEach((session) => void closeSession(session));
});
</script>

<style scoped>
:global(html.serial-page-lock),
:global(body.serial-page-lock),
:global(body.serial-page-lock #app),
:global(body.serial-page-lock .app-shell) { margin: 0; overflow: hidden; overscroll-behavior: none; background: #0d1318; }
.serial-app { --terminal-split-primary: #56b8c8; --terminal-split-secondary: #d5a44d; height: 100dvh; min-width: 0; display: grid; grid-template-columns: 300px minmax(0, 1fr); overflow: hidden; overscroll-behavior: none; background: #0d1318; color: #d7e0e7; }
.serial-app--sidebar-collapsed { grid-template-columns: minmax(0, 1fr); }
.serial-app--sidebar-collapsed :deep(.serial-sidebar) { display: none; }
.serial-workspace { position: relative; min-width: 0; min-height: 0; display: flex; flex-direction: column; overflow: hidden; }
.serial-search-bar { top: 84px; }
.serial-tabs { min-height: 42px; display: flex; align-items: stretch; border-bottom: 1px solid #2c3942; background: #151d23; }
.serial-cmdp-trigger { align-self: center; margin: 0 8px 0 4px; }
.serial-cmdp-trigger kbd { font: 600 10.5px/1 ui-monospace, SFMono-Regular, Menlo, monospace; opacity: 0.85; }
.serial-tab-list { min-width: 0; flex: 1; display: flex; align-items: stretch; overflow-x: auto; scrollbar-width: none; }
.serial-tab-list::-webkit-scrollbar { display: none; }
.serial-tab { flex: 0 0 auto; min-width: 130px; max-width: 230px; padding: 0 8px 0 12px; display: flex; align-items: center; gap: 8px; border: 0; border-right: 1px solid #2b3841; background: #151d23; color: #9eacb6; cursor: pointer; }
.serial-tab:hover, .serial-tab:focus { background: #202d35; color: #e5edf1; outline: none; }
.serial-tab:focus-visible { box-shadow: inset 0 0 0 2px #9bc7c4; }
.serial-tab.active { box-shadow: inset 0 -2px #9bc7c4; background: #2a3a44; color: #f4f9fb; }
.serial-tab.split-pane-bound { box-shadow: inset 0 -2px var(--terminal-pane-color); }
.serial-tab.dragging { opacity: .45; }
.serial-tab > span:nth-child(2) { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.serial-tab-close { margin-left: auto; min-width: 24px; min-height: 24px; flex: 0 0 auto; display: inline-grid; place-items: center; border-radius: 5px; color: #82919c; cursor: pointer; }
.serial-tab-close:hover { background: rgba(255, 255, 255, 0.12); color: #ffffff; }
.serial-status-dot { width: 8px; height: 8px; flex: 0 0 auto; border-radius: 50%; background: #73818b; }
.serial-status-dot.open { background: #4fc583; box-shadow: 0 0 0 3px rgba(79, 197, 131, .12); }
.serial-status-dot.connecting { background: #e1ad55; }
.serial-status-dot.error { background: #e26969; }
.serial-tab-actions { min-width: 0; flex: 0 0 auto; padding: 0 12px; display: flex; align-items: center; gap: 8px; }
.serial-tab-actions > :deep(.n-button), .serial-tab-actions :deep(.terminal-split-button) { color: #e1eaef; background: #2a3a44; border-color: #526671; }
.serial-tab-actions > :deep(.n-button:not(.n-button--disabled):hover), .serial-tab-actions :deep(.terminal-split-button:not(.n-button--disabled):hover) { color: #102027; background: #91bfbd; border-color: #91bfbd; }
.serial-tab-actions > :deep(.n-button:not(.n-button--disabled):focus), .serial-tab-actions :deep(.terminal-split-button:not(.n-button--disabled):focus) { color: #ffffff; background: #34434e; border-color: #78909d; }
.serial-tab-actions > :deep(.n-button:not(.n-button--disabled):active), .serial-tab-actions :deep(.terminal-split-button:not(.n-button--disabled):active) { color: #102027; background: #78aaa7; border-color: #9bc7c4; }
.serial-tab-actions :deep(.n-button.n-button--disabled) { color: #8999a3; background: #202b32; border-color: #394852; opacity: 1; }
.serial-tab-actions :deep(.terminal-split-button) { width: 30px; min-width: 30px; height: 30px; padding: 0; }
.serial-split-trigger { display: inline-flex; }
.serial-location, .serial-status-label { padding: 3px 8px; border-radius: 999px; background: #263640; color: #b9c8d1; font-size: 11px; white-space: nowrap; }
.serial-mobile-more { display: none; }
.serial-status-label.open { background: rgba(39, 135, 83, .26); color: #78d7a1; }
.serial-status-label.error { background: rgba(169, 62, 62, .28); color: #f0a0a0; }
.serial-status-label.is-clickable { border: 1px solid transparent; cursor: pointer; transition: filter 0.14s ease, border-color 0.14s ease; }
.serial-status-label.is-clickable:hover { filter: brightness(1.18); border-color: currentColor; }
.serial-mobile-menu { display: none; align-self: center; margin-left: 8px; }
.serial-collapsed-home {
  display: none;
  width: 28px;
  height: 28px;
  margin-left: 8px;
  align-self: center;
  flex: 0 0 auto;
  border-radius: 7px;
  overflow: hidden;
  text-decoration: none;
  transition: transform 0.14s ease, box-shadow 0.14s ease;
}
.serial-collapsed-home img { width: 100%; height: 100%; display: block; object-fit: cover; }
.serial-collapsed-home:hover { transform: scale(1.04); box-shadow: 0 0 0 2px rgba(155, 199, 196, 0.45); }
.serial-app--sidebar-collapsed .serial-collapsed-home { display: grid; place-items: center; }
.serial-sidebar-expand {
  display: none;
  flex: 0 0 auto;
  align-self: center;
  min-height: 34px;
  margin: 4px;
  border: 1px solid #526671 !important;
  background: #2a3a44 !important;
  color: #f4f9fb !important;
  font-weight: 700;
}
.serial-app--sidebar-collapsed .serial-sidebar-expand { display: inline-flex; }
.serial-sidebar-expand:hover, .serial-sidebar-expand:active {
  border-color: #9bc7c4 !important;
  background: #9bc7c4 !important;
  color: #102027 !important;
}
.serial-sidebar-expand:focus-visible { outline: 2px solid #b9d9d7; outline-offset: 1px; }
.serial-empty { flex: 1; display: grid; place-content: center; justify-items: center; padding: 30px; text-align: center; }
.serial-empty > div { color: #85b8b5; font: 700 54px/1 monospace; }
.serial-empty h1 { margin: 20px 0 8px; font-size: 24px; }
.serial-empty p { margin: 0; color: #83939e; }
.serial-empty-mobile { display: none; margin-top: 18px; }
.serial-workspace-stage { flex: 1 1 auto; min-width: 0; min-height: 0; display: flex; overflow: hidden; }
.serial-terminal-column { flex: 1 1 auto; min-width: 0; min-height: 0; display: flex; flex-direction: column; overflow: hidden; }
.serial-terminal-split { position: relative; min-width: 0; min-height: 0; flex: 1; overflow: hidden; background: #101418; }
.serial-terminal-section { position: absolute; inset: 0; min-width: 0; min-height: 0; display: flex; flex-direction: column; overflow: hidden; }
.serial-terminal-section.is-pane-hidden { visibility: hidden; pointer-events: none; }
.serial-terminal-section.is-pane-drop-target { z-index: 3; outline: 2px solid #9bc7c4; outline-offset: -3px; }
.serial-terminal-section.is-pane-drop-target::after { position: absolute; z-index: 5; inset: 8px; display: grid; place-items: center; border: 1px dashed #9bc7c4; border-radius: 8px; background: rgba(33, 67, 73, .6); color: #e0f4f2; font-size: 13px; font-weight: 700; content: var(--i18n-drop-to-pane, "拖放到此分屏"); pointer-events: none; }
.serial-terminal-split.is-split .serial-terminal-section.split-pane-bound { outline: 1px solid var(--terminal-pane-color); outline-offset: -1px; }
.serial-terminal-split.is-split .serial-terminal-section.focused { z-index: 2; outline-width: 2px; outline-offset: -2px; }
.serial-terminal-divider { position: absolute; z-index: 4; min-width: 0; min-height: 0; background: #26343d; touch-action: none; }
.serial-terminal-divider::after { position: absolute; border-radius: 999px; background: #607783; content: ""; transition: background .14s ease; }
.serial-terminal-divider.is-columns { cursor: col-resize; }
.serial-terminal-divider.is-columns::after { top: 42%; bottom: 42%; left: 2px; width: 2px; }
.serial-terminal-divider.is-rows { cursor: row-resize; }
.serial-terminal-divider.is-rows::after { top: 2px; right: 42%; height: 2px; left: 42%; }
.serial-terminal-divider:hover, .serial-terminal-divider.active { background: #3d555f; }
.serial-terminal-divider:hover::after, .serial-terminal-divider.active::after { background: #9bc7c4; }
.serial-terminal { min-height: 0; flex: 1; overflow: hidden; background: #101418; }
.serial-error { padding: 8px 12px; border-top: 1px solid #653b3b; background: #3a2222; color: #f3b3b3; font-size: 13px; }

@media (max-width: 1024px) and (min-width: 761px) {
  .serial-app:not(.serial-app--sidebar-collapsed) {
    grid-template-columns: 248px minmax(0, 1fr);
  }
}

@media (max-width: 760px), (pointer: coarse) {
  .serial-terminal :deep(.xterm),
  .serial-terminal :deep(.xterm-viewport),
  .serial-terminal :deep(.xterm-screen) {
    touch-action: none;
    -webkit-touch-callout: none;
  }
}

@media (max-width: 760px) {
  .serial-app {
    position: fixed;
    top: var(--terminal-visual-top, 0px);
    left: var(--terminal-visual-left, 0px);
    width: var(--terminal-visual-width, 100%);
    max-width: var(--terminal-visual-width, 100%);
    height: var(--terminal-visual-height, 100dvh);
    max-height: var(--terminal-visual-height, 100dvh);
    grid-template-columns: 1fr;
    overflow: hidden;
  }
  .serial-app--sidebar-collapsed :deep(.serial-sidebar) { display: flex; }
  .serial-app--session-open :deep(.serial-sidebar) { display: none; }
  .serial-collapsed-home { display: none !important; }
  .serial-sidebar-expand { display: none !important; }
  .serial-workspace { display: none; padding-bottom: env(safe-area-inset-bottom, 0px); }
  .serial-workspace.is-composer-open { padding-bottom: 0; }
  .serial-app--session-open .serial-workspace { display: flex; }
  .serial-search-bar { top: calc(92px + env(safe-area-inset-top, 0px)); }
  .serial-mobile-menu {
    display: inline-flex;
    min-height: 34px;
    border: 1px solid #647985 !important;
    background: #30434e !important;
    color: #f4f9fb !important;
    font-weight: 700;
  }
  .serial-mobile-menu:hover, .serial-mobile-menu:active {
    border-color: #9bc7c4 !important;
    background: #9bc7c4 !important;
    color: #102027 !important;
  }
  .serial-mobile-menu:focus-visible { outline: 2px solid #b9d9d7; outline-offset: 1px; }
  .serial-tabs { padding-top: env(safe-area-inset-top); min-height: calc(46px + env(safe-area-inset-top)); }
  .serial-tabs .serial-tab:not(.active) { display: none; }
  .serial-tabs .serial-tab.active { min-width: 0; max-width: none; flex: 1; }
  .serial-tab-close { min-width: 30px; min-height: 30px; }
  .serial-cmdp-trigger { display: none !important; }
  .serial-tab-actions .serial-location, .serial-tab-actions > button:not(.serial-mobile-more), .serial-desktop-actions, .serial-status-label, .serial-renderer { display: none; }
  .serial-tab-actions { padding: 0 7px; }
  .serial-mobile-more { display: inline-flex; }
  .serial-empty-mobile { display: inline-flex; }
  .serial-terminal-split.is-split .serial-terminal-section { position: absolute !important; top: 0 !important; left: 0 !important; width: 100% !important; height: 100% !important; }
  .serial-terminal-split.is-split .serial-terminal-section:not(.focused) { visibility: hidden; pointer-events: none; }
  .serial-shared-command-panel:not(.is-mobile-visible) { display: none; }
  .serial-terminal-divider { display: none !important; }
}
</style>
