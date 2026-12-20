<template>
  <div class="ssh-app" :class="{ 'ssh-app--terminal-open': activeTabId, 'ssh-app--sidebar-collapsed': sidebarCollapsed }" :style="mobileViewportStyle">
    <ssh-host-sidebar
      :hosts="hosts"
      :credentials="credentials"
      :proxies="proxies"
      :tabs="tabs"
      :loading="loading"
      @collapse="collapseSidebar"
      @return-terminal="returnToMobileTerminal"
      @add-host="openHostEditor()"
      @edit-host="openHostEditor"
      @connect-host="openCredentials"
      @toggle-favorite="toggleHostFavorite"
      @open-credentials="openCredentialsManager"
      @open-proxies="openProxiesManager"
      @open-port-forwards="showPortForwards = true"
      @open-settings="settingsController.openTerminalSettings"
      @export-config="exportConfiguration"
      @import-config="importConfigurationFile"
      @resume-mobile-session="resumeMobileSession"
      @open-tab-menu="openTabMenuFromElement"
      @close-tab="closeTab"
    />

    <main class="ssh-workspace" :class="{ 'is-composer-open': showMobileCommandPanel && terminalSettings.showCommandComposer }">
      <div class="ssh-tabs">
        <div class="ssh-tab-list" @wheel="handleTabListWheel" @dragover.prevent="handleTabListDragOver">
          <router-link class="ssh-collapsed-home" to="/" aria-label="返回首页" title="返回首页">
            <img src="/pwa-icon-192.png" alt="Space Station" />
          </router-link>
          <n-button class="ssh-sidebar-expand" quaternary size="small" title="展开主机侧栏" @click="expandSidebar">
            <template #icon><n-icon><SidebarToggleIcon collapsed /></n-icon></template>
            主机
          </n-button>
          <n-button class="ssh-mobile-hosts" quaternary size="small" @click="openMobileHostList">
            <template #icon><n-icon><SidebarToggleIcon collapsed /></n-icon></template>
            主机
          </n-button>
          <button
            v-for="tab in tabs"
            :key="tab.id"
            type="button"
            class="ssh-tab"
            :class="{
              active: tab.id === activeTabId,
              dragging: draggedTabId === tab.id,
              pinned: tab.pinned,
              'split-pane-bound': terminalSplit.isSplit.value && terminalSplit.isPaneVisible(tab.id),
            }"
            :style="terminalSplit.tabStyle(tab.id)"
            draggable="true"
            :title="`${tabTitle(tab)} · 双击重命名，右键查看更多操作`"
            @click="activateTab(tab.id)"
            @dblclick.prevent="openRenameTab(tab)"
            @contextmenu.prevent="openTabContextMenu($event, tab.id)"
            @dragstart="handleTabDragStart($event, tab.id)"
            @dragover.prevent
            @drop.prevent="handleTabDrop($event, tab.id)"
            @dragend="finishTabDrag"
          >
            <span class="ssh-status-dot" :class="tab.status" />
            <span v-if="tab.pinned" class="ssh-tab-pin" aria-label="已固定">●</span>
            <span class="ssh-tab-title">{{ tabTitle(tab) }}</span>
            <span
              class="ssh-tab-close"
              role="button"
              tabindex="0"
              aria-label="关闭标签页"
              title="关闭标签页"
              @click.stop="closeTab(tab.id)"
              @keydown.enter.stop.prevent="closeTab(tab.id)"
              @keydown.space.stop.prevent="closeTab(tab.id)"
            >
              <n-icon size="14"><CloseOutline /></n-icon>
            </span>
          </button>
        </div>
        <div class="ssh-tab-actions">
          <button
            type="button"
            class="ss-cmdp-trigger ss-cmdp-trigger--dark ssh-cmdp-trigger ssh-desktop-action"
            aria-label="打开命令面板"
            title="全局搜索 / 切换工具"
            @click="openCommandPalette"
          >
            <n-icon size="14"><SearchOutline /></n-icon>
            <kbd data-i18n-ignore="true">{{ paletteShortcutHint }}</kbd>
          </button>
          <template v-if="activeTab">
          <button
            v-if="activeTab.status === 'closed' || activeTab.status === 'error'"
            type="button"
            class="ssh-status-text is-clickable"
            :class="activeTab.status"
            title="点击重新连接当前会话"
            @click="reconnectTab(activeTab)"
          >
            ↻ {{ activeTab.message }}
          </button>
          <span v-else class="ssh-status-text" :class="activeTab.status">{{ activeTab.message }}</span>
          <terminal-split-button
            class="ssh-desktop-action ssh-split-trigger"
            :can-split="terminalSplit.canSplit.value"
            :is-split="terminalSplit.isSplit.value"
            :split-label="terminalSplit.splitLabel.value"
            :options="terminalSplitOptions"
            @select="handleTerminalSplitAction"
          />
          <terminal-action-bar
            v-if="isTerminalPaneVisible"
            class="ssh-desktop-action"
            ai
            :ai-open="showAiDrawer"
            clearable
            download
            :recording="activeTab.recording"
            :renderer="activeTab.renderer"
            settings
            @ai="toggleAiDrawer"
            @search="searchController.toggleSearch"
            @snippets="snippetsController.openSnippets"
            @clear="clearActiveTerminal"
            @download="downloadCurrentShell(activeTab)"
            @recording="toggleRecording(activeTab)"
            @settings="settingsController.openTerminalSettings"
          />
          <terminal-plugin-entry
            v-if="isTerminalPaneVisible && !isTelnet(activeTab.host)"
            class="ssh-desktop-action"
            transport="ssh"
            :target="activeTab.host.id"
          />
          <n-dropdown v-if="mobileActionOptions.length" trigger="click" :options="mobileActionOptions" @select="handleMobileAction">
            <n-button class="ssh-mobile-more" secondary size="tiny">更多</n-button>
          </n-dropdown>
          <div class="ssh-pane-switch">
            <button type="button" :class="{ active: activePane === 'terminal' }" @click="showTerminalPane">终端</button>
            <button v-if="!isTelnet(activeTab.host)" type="button" :class="{ active: activePane === 'sftp' }" @click="showSftpPane">文件</button>
            <button v-if="!isTelnet(activeTab.host)" type="button" :class="{ active: activePane === 'monitor' }" title="实时监测设备 CPU 核心、内存与进程 FD" @click="showMonitorPane">监测</button>
            <button
              v-if="!isTelnet(activeTab.host) && activePane !== 'terminal'"
              class="ssh-pane-switch-split ssh-pane-switch-side"
              type="button"
              :class="{ active: sideBySidePane }"
              :aria-pressed="sideBySidePane"
              :title="sideBySidePane ? '当前为与终端分屏对照，点击切换全屏' : '点击与终端左右同屏对照'"
              @click="toggleSideBySidePane"
            >
              同屏
            </button>
          </div>
          </template>
        </div>
      </div>

      <terminal-search-bar
        v-if="activeTab && isTerminalPaneVisible && searchController.showSearch.value"
        :ref="setSearchInputRef"
        v-model:query="searchController.searchQuery.value"
        v-model:target-index="searchController.searchTargetIndex.value"
        v-model:case-sensitive="searchController.searchCaseSensitive.value"
        v-model:whole-word="searchController.searchWholeWord.value"
        v-model:regex="searchController.searchRegex.value"
        class="ssh-search-bar"
        :result-count="activeTab.searchResultCount"
        :count-text="searchController.searchCountText(activeTab)"
        @index-focus="searchController.searchIndexEditing.value = $event"
        @jump="searchController.jumpToSearchIndex"
        @previous="searchController.searchTerminal(true)"
        @next="searchController.searchTerminal(false)"
        @close="searchController.closeSearch"
      />

      <section v-if="tabs.length === 0" class="ssh-welcome">
        <div class="ssh-welcome-mark">›_</div>
        <template v-if="hosts.length === 0">
          <h1>添加第一台远程主机</h1>
          <p>SSH 适合安全远程管理；Telnet 仅用于可信网络中的旧设备。</p>
          <n-button class="ssh-welcome-action" type="primary" size="large" @click="openHostEditor()">
            <template #icon><n-icon><AddOutline /></n-icon></template>
            添加远程主机
          </n-button>
        </template>
        <template v-else>
          <h1>选择一台主机开始连接</h1>
          <p>凭据只用于本次连接，不会保存到服务器。</p>
        </template>
      </section>

      <div v-show="tabs.length > 0" class="ssh-workspace-stage">
      <div
        class="ssh-workspace-body"
        :class="{
          'ssh-workspace-body--split': isSideBySideActive,
        }"
      >
        <div v-show="isTerminalPaneVisible" class="ssh-terminal-column">
          <div
            ref="terminalSplitContainerRef"
            class="ssh-terminal-split"
            :class="{
              'is-split': terminalSplit.isSplit.value,
              'is-resizing': terminalSplit.resizing.value,
            }"
          >
            <div
              v-for="tab in tabs"
              :key="tab.id"
              class="ssh-terminal-pane"
              :class="{
                focused: terminalSplit.isPaneFocused(tab.id),
                'is-pane-hidden': !terminalSplit.isPaneVisible(tab.id),
                'is-pane-drop-target': draggedTabId && paneDropTargetId === tab.id,
                'split-pane-bound': terminalSplit.isSplit.value && terminalSplit.isPaneVisible(tab.id),
              }"
              :aria-hidden="!terminalSplit.isPaneVisible(tab.id)"
              :style="terminalSplit.paneStyle(tab.id)"
              @pointerdown.capture="terminalSplit.focusPane(tab.id)"
              @dragover.prevent="handlePaneDragOver($event, tab.id)"
              @dragleave="handlePaneDragLeave($event, tab.id)"
              @drop.prevent.stop="handlePaneDrop($event, tab.id)"
            >
              <terminal-pane-header
                v-if="terminalSplit.isSplit.value"
                :title="tabTitle(tab)"
                :badge="hostProtocolLabel(tab.host)"
                :status="tab.status"
                :focused="terminalSplit.isPaneFocused(tab.id)"
                @focus="activateTab(tab.id)"
                @maximize="maximizeSplitPane(tab.id)"
                @close-pane="closeSplitPane(tab.id)"
              />
              <web-terminal
                class="ssh-terminal"
                :scrollback="terminalSettings.scrollbackLines"
                :font-family="terminalSettings.fontFamily"
                :font-size="terminalSettings.fontSize"
                :line-height="terminalSettings.lineHeight"
                :letter-spacing="terminalSettings.letterSpacing"
                :theme="settingsController.currentTerminalTheme.value"
                :show-line-numbers="terminalSettings.showLineNumbers"
                :show-line-timestamps="terminalSettings.showLineTimestamps"
                :copy-on-select="terminalSettings.copyOnSelect"
                :visible="terminalSplit.isPaneVisible(tab.id) && isTerminalPaneVisible"
                :restore-buffer="tab.restoreBuffer"
                :search-highlight-limit="searchController.highlightLimit"
                ai-enabled
                ai-mode="ssh"
                @ready="handleTerminalReady(tab, $event)"
                @data="handleTerminalData(tab, $event)"
                @resize="handleTerminalResize(tab, $event)"
                @renderer="updateRenderer(tab, $event)"
                @search-results="updateTabSearchResults(tab, $event)"
                @user-selection-start="searchController.cancelPendingSearch"
                @copy-error="settingsController.warnClipboardAccess('浏览器不允许复制终端选区，请检查站点剪贴板权限')"
                @ask-ai="handleSelectionAskAi(tab, $event)"
              />
            </div>
            <div
              v-for="divider in terminalSplit.dividers.value"
              :key="divider.id"
              class="ssh-terminal-divider"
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
            v-if="activeTab"
            :ctrl="activeTab.ctrlModifier"
            :alt="activeTab.altModifier"
            :disabled="activeTab.status !== 'connected'"
            @key="sendSpecialKey(activeTab, $event)"
            @modifier="toggleTerminalModifier(activeTab, $event)"
            @focus="activeTab.terminal?.focus()"
          />
          <terminal-ai-inline-bar
            v-if="activeTab"
            :open="showAiInline"
            mode="ssh"
            :can-run="canRunAiCommand"
            :get-terminal-handle="() => activeTab?.terminalView"
            :get-terminal-meta="getAiTerminalMeta"
            @close="closeAiInline"
            @open-drawer="openAiDrawerFromInline"
            @insert-command="insertAiCommand"
            @run-command="runAiCommand"
            @save-snippet="saveAiSnippet"
            @continue-in-drawer="continueInlineInDrawer"
          />
          <terminal-command-panel
            v-if="activeTab"
            class="ssh-shared-command-panel"
            :class="{ 'is-mobile-visible': showMobileCommandPanel }"
            :style="terminalSplit.tabStyle(activeTab.id)"
            :show-quick="snippetsController.showQuickSnippets.value"
            :show-composer="terminalSettings.showCommandComposer"
            ai-inline
            :show-ai-inline="showAiInline"
            :snippets="snippetsController.pinnedSnippets.value"
            :target-label="terminalSplit.isSplit.value ? tabTitle(activeTab) : ''"
            @toggle-quick="snippetsController.toggleQuickSnippets"
            @toggle-composer="settingsController.toggleCommandComposer"
            @toggle-ai-inline="toggleAiInline"
            @use-snippet="useSnippet(activeTab, $event, false)"
          >
            <template #composer>
              <div class="ssh-command-editor">
                <n-input
                  v-model:value="activeTab.commandDraft"
                  size="small"
                  type="textarea"
                  :autosize="{ minRows: 1, maxRows: 4 }"
                  placeholder="输入命令，Enter 发送，Shift+Enter 换行"
                  enterkeyhint="send"
                  @keydown="handleCommandKeydown(activeTab, $event)"
                />
                <n-dropdown
                  trigger="click"
                  :options="commandHistoryOptions(activeTab)"
                  :disabled="activeTab.commandHistory.length === 0"
                  @select="selectCommandHistory(activeTab, $event)"
                >
                  <n-button class="ssh-history-button" secondary size="small" :disabled="activeTab.commandHistory.length === 0">历史</n-button>
                </n-dropdown>
                <n-button type="primary" size="small" :disabled="!activeTab.commandDraft.trim()" @click="sendCommand(activeTab)">发送</n-button>
              </div>
            </template>
          </terminal-command-panel>
        </div>

        <sftp-panel
          v-for="tab in openedSftpTabs"
          v-show="tab.id === activeTabId && isSftpPaneVisible"
          :key="`sftp-${tab.id}`"
          class="ssh-sftp-pane"
          :host="tab.host"
          :compact="isSideBySideActive"
          @request-credentials="requestPersistentCredentials(tab.host)"
        />
        <ssh-monitor-panel
          v-for="tab in openedMonitorTabs"
          v-show="tab.id === activeTabId && isMonitorPaneVisible"
          :key="`monitor-${tab.id}`"
          class="ssh-monitor-pane"
          :host="tab.host"
          :active="tab.id === activeTabId && isMonitorPaneVisible"
          @request-credentials="requestPersistentCredentials(tab.host)"
          @ask-ai="handleMonitorAskAi"
        />
      </div>
      <terminal-ai-drawer
        ref="aiDrawerRef"
        :open="showAiDrawer && Boolean(activeTab)"
        mode="ssh"
        :target-label="activeTab ? tabTitle(activeTab) : ''"
        :can-run="canRunAiCommand"
        :get-terminal-handle="() => activeTab?.terminalView"
        :get-terminal-meta="getAiTerminalMeta"
        :execute-command="runAiCommand"
        @close="closeAiDrawer"
        @insert-command="insertAiCommand"
        @run-command="runAiCommand"
        @save-snippet="saveAiSnippet"
      />
      </div>
    </main>

    <ssh-tab-context-menu
      :menu="tabContextMenu"
      :context-tab="contextTab"
      :can-close-others="canCloseOtherTabs"
      :can-close-right="canCloseTabsToRight"
      v-model:rename-show="showRenameTab"
      v-model:rename-draft="renameTabDraft"
      @rename="openRenameTab"
      @toggle-pin="toggleTabPinned"
      @duplicate="duplicateTab"
      @close="closeContextTab"
      @close-others="closeOtherTabs"
      @close-right="closeTabsToRight"
      @close-menu="closeTabContextMenu"
      @save-rename="saveRenamedTab"
    />

    <ssh-host-editor-modal
      v-model:show="showHostEditor"
      :editing-id="editingId"
      :draft="hostDraft"
      :hosts="hosts"
      :credentials="credentials"
      :proxies="proxies"
      :saving="saving"
      @save="saveHost"
      @delete="deleteHost"
      @create-credential="openCreateCredentialFromHost"
      @edit-credential="openEditCredential"
      @create-proxy="openCreateProxyFromHost"
      @edit-proxy="openEditProxy"
    />

    <ssh-credentials-modal
      v-model:show="showCredentialsManager"
      :credentials="credentials"
      @create="openCreateCredential"
      @edit="openEditCredential"
      @deleted="handleCredentialDeleted"
    />

    <ssh-credential-editor-modal
      v-model:show="showCredentialEditor"
      :credential="editingCredential"
      :password-only="credentialEditorPasswordOnly"
      :initial-name="credentialEditorInitialName"
      :initial-username="credentialEditorInitialUsername"
      @saved="handleCredentialSaved"
    />

    <ssh-proxies-modal
      v-model:show="showProxiesManager"
      :proxies="proxies"
      @create="openCreateProxy"
      @edit="openEditProxy"
      @deleted="handleProxyDeleted"
    />

    <ssh-proxy-editor-modal
      v-model:show="showProxyEditor"
      :proxy="editingProxy"
      @saved="handleProxySaved"
    />

    <ssh-credential-modal
      v-model:show="showCredentials"
      :host="selectedHost"
      :credentials="credentials"
      :draft="credentialDraft"
      @connect="connect"
    />

    <ssh-fingerprint-modal
      :show="showFingerprint"
      :request="fingerprintRequest"
      @answer="answerFingerprint"
    />

    <ssh-port-forward-modal
      v-model:show="showPortForwards"
      :hosts="hosts"
    />

    <terminal-snippets-modal
      v-model:show="snippetsController.showSnippets.value"
      :controller="snippetsController"
      name-placeholder="名称，例如：查看磁盘"
      command-placeholder="df -h"
      run-badge-label="执行"
      run-option-label="点击后立即执行"
      insert-option-label="插入输入框，可编辑后发送"
      @use="activeTab && useSnippet(activeTab, $event)"
    />

    <terminal-recording-modal
      v-model:show="showRecordingOptions"
      title="开始会话录制"
      @start="startRecording"
      @after-leave="focusRecordingTarget"
    />

    <terminal-settings-modal
      v-model:show="settingsController.showTerminalSettings.value"
      :draft="settingsController.terminalSettingsDraft"
      :clipboard-permission-state="settingsController.clipboardPermissionState.value"
      :clipboard-permission-label="settingsController.clipboardPermissionLabel.value"
      title="终端设置"
      @reset-appearance="settingsController.resetTerminalAppearanceDraft"
      @request-clipboard="settingsController.requestClipboardAccess"
      @save="settingsController.saveTerminalSettings"
    />
  </div>
</template>

<script setup lang="ts">
import type { Terminal } from "@xterm/xterm";
import { AddOutline, CloseOutline, SearchOutline } from "@vicons/ionicons5";
import { NButton, NDropdown, NIcon, NInput, useDialog, useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import { RouterLink, useRoute } from "vue-router";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import {
  fetchSshCredentials,
  fetchSshHosts,
  fetchSshProxies,
  prewarmSftp,
  saveSshHosts,
  type SshCredentialProfile,
  type SshHost,
  type SshProxyProfile,
} from "@/api";
import { writeClipboard } from "@/utils/clipboard";
import type { CommandSnippet } from "@/utils/commandSnippets";
import SftpPanel from "./SftpPanel.vue";
import SshMonitorPanel from "./ssh/SshMonitorPanel.vue";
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
import WebTerminal from "../terminal/WebTerminal.vue";
import { attachTerminalClipboard } from "../terminal/terminalClipboard";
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
import type { TerminalPreferences } from "../terminal/terminalPreferences";
import type {
  TerminalRenderer,
  WebTerminalReadyEvent,
  WebTerminalResizeEvent,
  WebTerminalSearchResult,
} from "../terminal/WebTerminal.types";
import SshCredentialEditorModal from "./ssh/SshCredentialEditorModal.vue";
import SshCredentialModal from "./ssh/SshCredentialModal.vue";
import SshCredentialsModal from "./ssh/SshCredentialsModal.vue";
import SshFingerprintModal from "./ssh/SshFingerprintModal.vue";
import SshHostEditorModal from "./ssh/SshHostEditorModal.vue";
import SshHostSidebar from "./ssh/SshHostSidebar.vue";
import SshPortForwardModal from "./ssh/SshPortForwardModal.vue";
import SshProxiesModal from "./ssh/SshProxiesModal.vue";
import SshProxyEditorModal from "./ssh/SshProxyEditorModal.vue";
import SshTabContextMenu from "./ssh/SshTabContextMenu.vue";
import {
  applyTerminalModifiers,
  buildSpecialKeySequence,
  createSshId,
  effectiveHostUsername,
  emptyHost,
  hostProtocolLabel,
  isTelnet,
  isTransientSshError,
  tabTitle,
  type ConnectionStatus,
  type CredentialData,
  type CredentialDraft,
  type FingerprintRequest,
  type TerminalModifier,
  type TerminalSpecialKey,
  type TerminalTab,
} from "./ssh/sshTypes";

const message = useMessage();
const dialog = useDialog();
const route = useRoute();
const { mobileViewportStyle } = useMobileVisualViewport();
const isMac =
  typeof navigator !== "undefined" && /Mac|iPhone|iPad|iPod/i.test(navigator.platform || navigator.userAgent);
const paletteShortcutHint = isMac ? "⌘K" : "Ctrl K";

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

const isMobileViewport = ref(typeof window !== "undefined" ? window.matchMedia("(max-width: 760px)").matches : false);
let mobileViewportMedia: MediaQueryList | null = null;
function handleMobileViewportChange(event: MediaQueryListEvent) {
  isMobileViewport.value = event.matches;
}

const hosts = ref<SshHost[]>([]);
const credentials = ref<SshCredentialProfile[]>([]);
const proxies = ref<SshProxyProfile[]>([]);
const tabs = ref<TerminalTab[]>([]);
const activeTabId = ref("");
const activeTab = computed(() => tabs.value.find((tab) => tab.id === activeTabId.value));
const activePane = ref<"terminal" | "sftp" | "monitor">("terminal");
const sideBySidePane = ref(localStorage.getItem("space-station:ssh-side-by-side") !== "false");
const isSideBySideActive = computed(() => !isMobileViewport.value && activePane.value !== "terminal" && sideBySidePane.value);
const isTerminalPaneVisible = computed(() => activePane.value === "terminal" || isSideBySideActive.value);
const isSftpPaneVisible = computed(() => activePane.value === "sftp");
const isMonitorPaneVisible = computed(() => activePane.value === "monitor");
const showMobileCommandPanel = ref(false);
const openedSftpTabIds = ref<string[]>([]);
const openedSftpTabs = computed(() => tabs.value.filter((tab) => !isTelnet(tab.host) && openedSftpTabIds.value.includes(tab.id)));
const openedMonitorTabIds = ref<string[]>([]);
const openedMonitorTabs = computed(() => tabs.value.filter((tab) => !isTelnet(tab.host) && openedMonitorTabIds.value.includes(tab.id)));

const terminalSplit = useTerminalSplit(activeTabId, () => tabs.value.map((tab) => tab.id), "space-station:ssh-terminal-split");
const terminalSplitContainerRef = terminalSplit.containerRef;
const terminalSplitOptions = computed(() => terminalSplitMenuOptions(terminalSplit.canSplit.value, terminalSplit.isSplit.value));

const sidebarCollapsed = ref(localStorage.getItem("space-station:ssh-sidebar-collapsed") === "true");
const lastMobileTabId = ref("");
const draggedTabId = ref("");
const paneDropTargetId = ref("");
const tabContextMenu = reactive({ show: false, x: 0, y: 0, tabId: "" });
const showRenameTab = ref(false);
const renamingTabId = ref("");
const renameTabDraft = ref("");
const contextTab = computed(() => tabs.value.find((tab) => tab.id === tabContextMenu.tabId));
const canCloseOtherTabs = computed(() => tabs.value.some((tab) => tab.id !== contextTab.value?.id && !tab.pinned));
const canCloseTabsToRight = computed(() => {
  const index = tabs.value.findIndex((tab) => tab.id === contextTab.value?.id);
  return index >= 0 && tabs.value.slice(index + 1).some((tab) => !tab.pinned);
});

const settingsController = useTerminalSettings({
  getTerminalHandles: () => tabs.value.map((tab) => tab.terminalView),
  getActiveTerminalHandle: () => activeTab.value?.terminalView,
  saveSuccessMessage: "终端显示设置已应用；回滚行数将在新终端中生效",
});
const terminalSettings = settingsController.terminalSettings;

const snippetsController = useTerminalSnippets({
  quickStorageKey: "ssh-show-quick-snippets",
  trimCommand: true,
  getActiveTerminalHandle: () => activeTab.value?.terminalView,
});

const searchController = useTerminalSearchController<TerminalTab>({
  getActivePane: () => activeTab.value,
  getAllPanes: () => tabs.value,
  isTerminalVisible: () => isTerminalPaneVisible.value,
  isLineNumbersEnabled: () => terminalSettings.showLineNumbers,
  onFocusActive: (tab) => tab.terminal?.focus(),
});

function setSearchInputRef(instance: unknown) {
  searchController.searchInput.value = (instance as { focus: () => void } | null) ?? null;
}

const showPortForwards = ref(false);
const showAiDrawer = ref(false);
const showAiInline = ref(false);
const aiDrawerRef = ref<InstanceType<typeof TerminalAiDrawer> | null>(null);
const canRunAiCommand = computed(() =>
  Boolean(activeTab.value && activeTab.value.status === "connected" && activeTab.value.socket.readyState === WebSocket.OPEN),
);
const showCredentialsManager = ref(false);
const showCredentialEditor = ref(false);
const editingCredential = ref<SshCredentialProfile | null>(null);
const credentialEditorPasswordOnly = ref(false);
const credentialEditorInitialName = ref("");
const credentialEditorInitialUsername = ref("");
const bindCreatedCredentialToHost = ref(false);
const showProxiesManager = ref(false);
const showProxyEditor = ref(false);
const editingProxy = ref<SshProxyProfile | null>(null);
const bindCreatedProxyToHost = ref(false);
const showRecordingOptions = ref(false);
const recordingTargetId = ref("");
const loading = ref(true);
const saving = ref(false);
const showHostEditor = ref(false);
const showCredentials = ref(false);
const showFingerprint = ref(false);
const editingId = ref("");
const selectedHost = ref<SshHost | null>(null);
const fingerprintRequest = ref<FingerprintRequest | null>(null);
const fingerprintQueue: FingerprintRequest[] = [];
const hostDraft = reactive<SshHost>(emptyHost());
const credentialDraft = reactive<CredentialDraft>({
  method: "password",
  password: "",
  privateKey: "",
  passphrase: "",
  remember: true,
  persist: false,
});

const credentialCache = new Map<string, CredentialData>();
const noticeEncoder = new TextEncoder();
let originalViewportContent: string | null = null;
let originalThemeColor: string | null = null;
let hostSaveQueue: Promise<void> = Promise.resolve();

const mobileActionOptions = computed(() => {
  const tab = activeTab.value;
  if (!tab) return [];
  const options: Array<{ label: string; key: string; disabled?: boolean }> = [];
  if (tab.status === "closed" || tab.status === "error") options.push({ label: "重新连接", key: "reconnect" });
  if (isTerminalPaneVisible.value) {
    options.push(
      { label: showAiDrawer.value ? "关闭 AI 助手" : "AI 终端助手", key: "ai" },
      { label: showMobileCommandPanel.value ? "隐藏底部命令框" : "显示底部命令框", key: "mobile-composer" },
      { label: "搜索终端", key: "search" },
      { label: "命令片段", key: "snippets" },
      { label: "清空终端屏幕", key: "clear" },
      { label: "下载当前 Shell 数据", key: "download-shell" },
      { label: tab.recording ? "停止录制" : "开始录制", key: "recording" },
      { label: "终端设置", key: "settings" },
      { label: `渲染：${tab.renderer === "webgl" ? "GPU" : "Canvas"}`, key: "renderer", disabled: true },
    );
  }
  return options;
});

function setThemeColor(color: string) {
  document.querySelectorAll('meta[name="theme-color"]').forEach((element) => element.remove());
  const meta = document.createElement("meta");
  meta.name = "theme-color";
  meta.content = color;
  document.head.appendChild(meta);
}

onMounted(() => {
  mobileViewportMedia = window.matchMedia("(max-width: 760px)");
  isMobileViewport.value = mobileViewportMedia.matches;
  mobileViewportMedia.addEventListener("change", handleMobileViewportChange);
  const viewport = document.querySelector<HTMLMetaElement>('meta[name="viewport"]');
  if (viewport) {
    originalViewportContent = viewport.content;
    if (!viewport.content.includes("viewport-fit=cover")) viewport.content += ", viewport-fit=cover";
  }
  const themeColor = document.querySelector<HTMLMetaElement>('meta[name="theme-color"]');
  originalThemeColor = themeColor?.content ?? "#edf1f5";
  setThemeColor("#101418");
  document.documentElement.classList.add("ssh-page-lock");
  document.body.classList.add("ssh-page-lock");
  void Promise.all([loadHosts(), loadCredentials(), loadProxies()]).then(() => openHostFromRoute());
  void settingsController.refreshClipboardPermission();
  window.addEventListener("keydown", handleGlobalShortcut, true);
  window.addEventListener("pointerdown", closeTabContextMenu);
});

onBeforeUnmount(() => {
  mobileViewportMedia?.removeEventListener("change", handleMobileViewportChange);
  mobileViewportMedia = null;
  searchController.disposeSearch();
  const viewport = document.querySelector<HTMLMetaElement>('meta[name="viewport"]');
  if (viewport && originalViewportContent !== null) viewport.content = originalViewportContent;
  if (originalThemeColor !== null) setThemeColor(originalThemeColor);
  document.documentElement.classList.remove("ssh-page-lock");
  document.body.classList.remove("ssh-page-lock");
  settingsController.disposeClipboardPermission();
  window.removeEventListener("keydown", handleGlobalShortcut, true);
  window.removeEventListener("pointerdown", closeTabContextMenu);
  tabs.value.forEach(disposeTab);
  tabs.value = [];
  credentialCache.clear();
});

function writeTabLine(tab: TerminalTab, line: string) {
  if (tab.terminal) tab.terminal.writeln(line);
  else tab.pendingOutput.push(noticeEncoder.encode(`${line}\r\n`));
}

function collapseSidebar() {
  sidebarCollapsed.value = true;
  localStorage.setItem("space-station:ssh-sidebar-collapsed", "true");
}

function expandSidebar() {
  sidebarCollapsed.value = false;
  localStorage.setItem("space-station:ssh-sidebar-collapsed", "false");
}

function openMobileHostList() {
  if (activeTabId.value) lastMobileTabId.value = activeTabId.value;
  activeTabId.value = "";
}

function returnToMobileTerminal() {
  const target = tabs.value.find((tab) => tab.id === lastMobileTabId.value) ?? tabs.value[0];
  if (target) activateTab(target.id);
}

function enqueueHostSave(snapshot = hosts.value.map((host) => ({ ...host }))) {
  const operation = hostSaveQueue.then(() => saveSshHosts(snapshot));
  hostSaveQueue = operation.catch(() => undefined);
  return operation;
}

async function loadHosts() {
  try {
    const loaded = (await fetchSshHosts()).hosts.map((host) => ({
      ...host,
      protocol: host.protocol || "ssh",
      credentialId: host.credentialId || "",
      proxyId: host.proxyId || "",
    }));
    hosts.value = loaded;
    tabs.value.forEach((tab) => {
      const updated = loaded.find((item) => item.id === tab.host.id);
      if (updated) tab.host = updated;
    });
  } catch (error) {
    message.error(error instanceof Error ? error.message : "远程主机加载失败");
  } finally {
    loading.value = false;
  }
}

async function loadCredentials() {
  try {
    credentials.value = (await fetchSshCredentials()).credentials;
  } catch (error) {
    message.error(error instanceof Error ? error.message : "认证凭据加载失败");
  }
}

async function loadProxies() {
  try {
    proxies.value = (await fetchSshProxies()).proxies;
  } catch (error) {
    message.error(error instanceof Error ? error.message : "网络代理加载失败");
  }
}

function openProxiesManager() {
  void loadProxies();
  showProxiesManager.value = true;
}

function openCreateProxy() {
  editingProxy.value = null;
  bindCreatedProxyToHost.value = false;
  showProxyEditor.value = true;
}

function openCreateProxyFromHost() {
  editingProxy.value = null;
  bindCreatedProxyToHost.value = true;
  showProxyEditor.value = true;
}

function openEditProxy(proxy: SshProxyProfile) {
  editingProxy.value = proxy;
  bindCreatedProxyToHost.value = false;
  showProxyEditor.value = true;
}

async function handleProxySaved(proxy: SshProxyProfile) {
  await loadProxies();
  if (bindCreatedProxyToHost.value) {
    hostDraft.proxyId = proxy.id;
    bindCreatedProxyToHost.value = false;
  }
}

async function handleProxyDeleted(deletedId: string) {
  if (hostDraft.proxyId === deletedId) {
    hostDraft.proxyId = "";
  }
  await Promise.all([loadProxies(), loadHosts()]);
}

function openCredentialsManager() {
  void loadCredentials();
  showCredentialsManager.value = true;
}

function openCreateCredential() {
  editingCredential.value = null;
  credentialEditorPasswordOnly.value = false;
  credentialEditorInitialName.value = "";
  credentialEditorInitialUsername.value = "";
  bindCreatedCredentialToHost.value = false;
  showCredentialEditor.value = true;
}

function openCreateCredentialFromHost() {
  editingCredential.value = null;
  credentialEditorPasswordOnly.value = isTelnet(hostDraft);
  credentialEditorInitialName.value = hostDraft.name.trim() || hostDraft.host.trim();
  credentialEditorInitialUsername.value = hostDraft.username.trim();
  bindCreatedCredentialToHost.value = true;
  showCredentialEditor.value = true;
}

function openEditCredential(credential: SshCredentialProfile) {
  editingCredential.value = credential;
  credentialEditorPasswordOnly.value = hosts.value.some((host) => isTelnet(host) && host.credentialId === credential.id);
  credentialEditorInitialName.value = "";
  credentialEditorInitialUsername.value = "";
  bindCreatedCredentialToHost.value = false;
  showCredentialEditor.value = true;
}

async function handleCredentialSaved(credential: SshCredentialProfile) {
  hosts.value.forEach((host) => {
    if (host.credentialId === credential.id) credentialCache.delete(host.id);
  });
  await Promise.all([loadCredentials(), loadHosts()]);
  if (bindCreatedCredentialToHost.value) {
    hostDraft.credentialId = credential.id;
    hostDraft.useAgent = false;
    hostDraft.hasCredential = true;
    bindCreatedCredentialToHost.value = false;
  }
}

async function handleCredentialDeleted(deletedId: string) {
  hosts.value.forEach((host) => {
    if (host.credentialId === deletedId) credentialCache.delete(host.id);
  });
  if (hostDraft.credentialId === deletedId) {
    hostDraft.credentialId = "";
    hostDraft.hasCredential = false;
  }
  await Promise.all([loadCredentials(), loadHosts()]);
}

function openHostFromRoute() {
  const hostId = typeof route.query.hostId === "string" ? route.query.hostId.trim() : "";
  if (hostId) {
    const byId = hosts.value.find((item) => item.id === hostId);
    if (byId) {
      openCredentials(byId);
      return;
    }
  }
  const host = typeof route.query.host === "string" ? route.query.host.trim() : "";
  if (!host) return;
  const protocol = route.query.protocol === "telnet" ? "telnet" : "ssh";
  const existing = hosts.value.find((item) => item.host === host && (item.protocol || "ssh") === protocol);
  if (existing) {
    openCredentials(existing);
    return;
  }
  openHostEditor();
  hostDraft.host = host;
  hostDraft.name = host;
  hostDraft.protocol = protocol;
  if (protocol === "telnet") {
    hostDraft.port = 23;
    hostDraft.username = "";
    hostDraft.useAgent = false;
    hostDraft.jumpHostId = "";
    hostDraft.hostKeySha256 = "";
    hostDraft.skipHostKeyCheck = false;
  }
}

watch(
  () => route.query.hostId,
  (nextHostId) => {
    if (typeof nextHostId === "string" && nextHostId.trim() && hosts.value.length > 0) {
      openHostFromRoute();
    }
  },
);

async function toggleHostFavorite(host: SshHost) {
  const previous = Boolean(host.favorite);
  host.favorite = !previous;
  try {
    await enqueueHostSave();
  } catch (error) {
    host.favorite = previous;
    message.error(error instanceof Error ? error.message : "收藏状态保存失败");
  }
}

function markHostUsed(host: SshHost) {
  host.lastUsedAt = new Date().toISOString();
  void enqueueHostSave().catch((error) => {
    console.warn("Recent remote host save failed", error);
  });
}

function openHostEditor(host?: SshHost) {
  editingId.value = host?.id ?? "";
  Object.assign(
    hostDraft,
    host
      ? { ...emptyHost(), ...host, protocol: host.protocol || "ssh", credentialId: host.credentialId || "", proxyId: host.proxyId || "" }
      : emptyHost(),
  );
  showHostEditor.value = true;
}

async function saveHost() {
  const hostAddress = hostDraft.host.trim();
  const useAgent = isTelnet(hostDraft) ? false : Boolean(hostDraft.useAgent);
  const credentialId = useAgent ? "" : (hostDraft.credentialId || "");
  const effectiveUsername = effectiveHostUsername({ username: hostDraft.username, credentialId }, credentials.value);
  if (!hostAddress || (!isTelnet(hostDraft) && !effectiveUsername)) {
    message.warning(isTelnet(hostDraft) ? "请填写主机地址" : "请填写主机地址和用户名");
    return;
  }
  saving.value = true;
  try {
    const value: SshHost = {
      ...hostDraft,
      protocol: isTelnet(hostDraft) ? "telnet" : "ssh",
      id: editingId.value || createSshId(),
      name: hostDraft.name.trim() || hostAddress,
      host: hostAddress,
      username: hostDraft.username.trim(),
      group: hostDraft.group.trim(),
      port: Math.max(1, Math.min(65535, Number(hostDraft.port) || (isTelnet(hostDraft) ? 23 : 22))),
      credentialId,
      proxyId: hostDraft.proxyId || "",
      hasCredential: Boolean(credentialId),
      useAgent,
      jumpHostId: isTelnet(hostDraft) ? "" : hostDraft.jumpHostId || "",
      hostKeySha256: isTelnet(hostDraft) ? "" : hostDraft.hostKeySha256,
      skipHostKeyCheck: isTelnet(hostDraft) ? false : Boolean(hostDraft.skipHostKeyCheck),
    };
    const next = editingId.value ? hosts.value.map((host) => (host.id === editingId.value ? value : host)) : [value, ...hosts.value];
    if (value.jumpHostId === value.id) {
      message.warning("不能将当前主机设置为自己的跳板机");
      return;
    }
    const jumpHost = next.find((host) => host.id === value.jumpHostId);
    if (jumpHost?.jumpHostId) {
      message.warning("当前只支持单层跳板，所选跳板机自身不能再配置跳板机");
      return;
    }
    await enqueueHostSave(next);
    hosts.value = next;
    credentialCache.delete(value.id);
    tabs.value.forEach((tab) => {
      if (tab.host.id === value.id) {
        tab.host = value;
        if (value.useAgent) {
          tab.pendingCredential = { method: "agent", password: "", privateKey: "", passphrase: "" };
        } else if (value.credentialId) {
          tab.pendingCredential = { method: "stored", password: "", privateKey: "", passphrase: "" };
        }
      }
    });
    showHostEditor.value = false;
    void Promise.all([loadCredentials(), loadProxies()]);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "远程主机保存失败");
  } finally {
    saving.value = false;
  }
}

async function deleteHost() {
  const confirmed = await new Promise<boolean>((resolve) => {
    dialog.warning({
      title: "删除远程主机",
      content: `确定删除远程主机“${hostDraft.name}”吗？该主机的持久化监测数据与后台采集任务会同步删除，凭据库中的共享凭据会保留。`,
      positiveText: "删除",
      negativeText: "取消",
      onPositiveClick: () => resolve(true),
      onNegativeClick: () => resolve(false),
      onClose: () => resolve(false),
      onMaskClick: () => resolve(false),
    });
  });
  if (!confirmed) return;
  try {
    const removedId = editingId.value;
    const next = hosts.value.filter((host) => host.id !== removedId);
    await enqueueHostSave(next);
    hosts.value = next;
    if (removedId) {
      credentialCache.delete(removedId);
      localStorage.removeItem(`space-station:ssh-monitor:cores:${removedId}`);
      localStorage.removeItem(`space-station:ssh-monitor:watch:${removedId}`);
    }
    showHostEditor.value = false;
    void Promise.all([loadCredentials(), loadProxies()]);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "远程主机删除失败");
  }
}

function openCredentials(host: SshHost) {
  markHostUsed(host);
  if (!isTelnet(host) && host.useAgent) {
    void openTerminal(host, { method: "agent", password: "", privateKey: "", passphrase: "" }, false, false);
    return;
  }
  const cached = credentialCache.get(host.id);
  if (cached) {
    void openTerminal(host, { ...cached }, true, false);
    return;
  }
  if (host.credentialId || host.hasCredential) {
    void openTerminal(host, { method: "stored", password: "", privateKey: "", passphrase: "" }, false, false);
    return;
  }
  selectedHost.value = host;
  Object.assign(credentialDraft, {
    method: "password",
    password: "",
    privateKey: "",
    passphrase: "",
    remember: true,
    persist: false,
  });
  showCredentials.value = true;
}

function requestPersistentCredentials(host: SshHost) {
  selectedHost.value = host;
  Object.assign(credentialDraft, {
    method: "password",
    password: "",
    privateKey: "",
    passphrase: "",
    remember: true,
    persist: true,
  });
  showCredentials.value = true;
}

async function connect() {
  const host = selectedHost.value;
  const credential = credentialDraft.method === "privateKey" ? credentialDraft.privateKey : credentialDraft.password;
  if (!host || (!isTelnet(host) && credentialDraft.method !== "agent" && !credential)) {
    message.warning("请输入认证凭据");
    return;
  }
  if (isTelnet(host)) credentialDraft.method = "password";
  const canRememberCredential = credentialDraft.method !== "agent" && Boolean(credential);
  showCredentials.value = false;
  await openTerminal(
    host,
    {
      method: credentialDraft.method,
      password: credentialDraft.password,
      privateKey: credentialDraft.privateKey,
      passphrase: credentialDraft.passphrase,
    },
    canRememberCredential && (credentialDraft.remember || credentialDraft.persist),
    canRememberCredential && credentialDraft.persist,
  );
  Object.assign(credentialDraft, { password: "", privateKey: "", passphrase: "" });
}

function createTerminalSocket(host: SshHost) {
  const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  const endpoint = isTelnet(host) ? "/api/tools/telnet/terminal" : "/api/tools/ssh/terminal";
  const socket = new WebSocket(`${protocol}//${window.location.host}${endpoint}`);
  socket.binaryType = "arraybuffer";
  return socket;
}

function buildConnectPayload(host: SshHost, credential: CredentialData, persistCredential: boolean, tabId: string) {
  return {
    type: "connect",
    tabId,
    hostId: host.id,
    password: credential.method === "password" ? credential.password : "",
    privateKey: credential.method === "privateKey" ? credential.privateKey : "",
    passphrase: credential.passphrase,
    useAgent: credential.method === "agent",
    saveCredential: persistCredential,
  };
}

async function openTerminal(
  host: SshHost,
  credential: CredentialData,
  rememberCredential: boolean,
  persistCredential: boolean,
) {
  const id = createSshId();
  const socket = createTerminalSocket(host);
  const tab: TerminalTab = {
    id,
    host,
    customTitle: "",
    pinned: false,
    status: "connecting",
    message: "正在打开连接…",
    socket,
    connectPayload: buildConnectPayload(host, credential, persistCredential, id),
    pendingCredential: credential,
    rememberCredential,
    persistCredential,
    usedStoredCredential: credential.method === "stored",
    ...createEmptyRecordingFields(),
    renderer: "canvas",
    searchResultIndex: -1,
    searchResultCount: 0,
    searchResultLimited: false,
    reconnectHintShown: false,
    socketReady: false,
    automaticRetryCount: 0,
    resumeToken: "",
    connectionId: "",
    lastServerSequence: 0,
    pendingOutput: [],
    intentionalClose: false,
    commandDraft: "",
    commandHistory: [],
    ctrlModifier: false,
    altModifier: false,
  };
  tabs.value.push(tab);
  const reactiveTab = tabs.value[tabs.value.length - 1];
  bindTerminalSocket(reactiveTab, socket);
  activeTabId.value = id;
  activePane.value = "terminal";
  await nextTick();
}

function bindTerminalSocket(tab: TerminalTab, socket: WebSocket) {
  socket.onmessage = (event) => {
    if (tab.socket === socket) handleSocketMessage(tab, event);
  };
  socket.onerror = (event) => {
    if (tab.socket !== socket) return;
    console.warn("Remote terminal WebSocket error", { tabId: tab.id, connectionId: tab.connectionId, event });
    if (!tab.socketReady) updateTab(tab, "connecting", "WebSocket 通道建立失败，正在重试…");
  };
  socket.onclose = (event) => {
    if (tab.socket !== socket) return;
    stopSocketHeartbeat(tab);
    console.warn("Remote terminal WebSocket closed", {
      tabId: tab.id,
      connectionId: tab.connectionId,
      code: event.code,
      reason: event.reason,
      wasClean: event.wasClean,
      lastClientPongAt: tab.lastClientPongAt,
    });
    if (tab.intentionalClose) return;
    if (tab.resumeToken && scheduleResumeReconnect(tab)) return;
    if (!tab.socketReady && scheduleAutomaticReconnect(tab)) return;
    if (tab.status !== "closed" && tab.status !== "error") {
      const reason = event.reason ? `：${event.reason}` : "";
      updateTab(tab, "closed", `连接已关闭（${event.code}）${reason}`);
    }
    showReconnectHint(tab);
  };
}

function startSocketHeartbeat(tab: TerminalTab, socket: WebSocket) {
  stopSocketHeartbeat(tab);
  tab.lastClientPongAt = Date.now();
  let lastTickAt = Date.now();
  tab.heartbeatTimer = window.setInterval(() => {
    const now = Date.now();
    const tickGap = now - lastTickAt;
    lastTickAt = now;
    if (tab.socket !== socket || socket.readyState !== WebSocket.OPEN) return;
    if (document.visibilityState === "hidden" || tickGap > 25_000) {
      tab.lastClientPongAt = now;
      socket.send(JSON.stringify({ type: "client-ping", at: now, tabId: tab.id }));
      return;
    }
    if (tab.lastClientPongAt && now - tab.lastClientPongAt > 75_000) {
      console.warn("Remote terminal heartbeat timed out", { tabId: tab.id, connectionId: tab.connectionId });
      stopSocketHeartbeat(tab);
      socket.close(4000, "Heartbeat timeout");
      return;
    }
    socket.send(JSON.stringify({ type: "client-ping", at: now, tabId: tab.id }));
  }, 10_000);
}

function stopSocketHeartbeat(tab: TerminalTab) {
  if (tab.heartbeatTimer !== undefined) window.clearInterval(tab.heartbeatTimer);
  tab.heartbeatTimer = undefined;
}

function handleTerminalReady(tab: TerminalTab, event: WebTerminalReadyEvent) {
  const { terminal, element } = event;
  tab.terminal = terminal;
  tab.terminalView = event.handle;
  for (const bytes of tab.pendingOutput) applyTerminalOutput(tab, bytes);
  tab.pendingOutput = [];
  terminal.attachCustomKeyEventHandler((keyEvent) => {
    if (keyEvent.key === "F12") return false;
    if (keyEvent.type !== "keydown") return true;
    const key = keyEvent.key.toLowerCase();
    const isMetaShortcut = keyEvent.metaKey && !keyEvent.ctrlKey && !keyEvent.altKey;
    const isCtrlShiftShortcut = keyEvent.ctrlKey && keyEvent.shiftKey && !keyEvent.altKey && !keyEvent.metaKey;
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "f") {
      if (!keyEvent.defaultPrevented) searchController.toggleSearch();
      keyEvent.preventDefault();
      return false;
    }
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "k") {
      if (!keyEvent.defaultPrevented) toggleAiInline();
      keyEvent.preventDefault();
      return false;
    }
    if ((isMetaShortcut || isCtrlShiftShortcut) && key === "g" && terminalSettings.showLineNumbers) {
      tab.terminalView?.openGotoLine();
      keyEvent.preventDefault();
      return false;
    }
    if ((keyEvent.ctrlKey || keyEvent.metaKey) && key === "c" && terminal.hasSelection()) {
      keyEvent.preventDefault();
      const selection = terminal.getSelection();
      if (selection) {
        void writeClipboard(selection).then((success) => {
          if (!success) settingsController.warnClipboardAccess("浏览器不允许复制终端选区，请检查站点剪贴板权限");
        });
      }
      return false;
    }
    return true;
  });
  setupTerminalClipboard(tab, terminal, element);
  sendResize(tab);
}

function setupTerminalClipboard(tab: TerminalTab, terminal: Terminal, element: HTMLElement) {
  tab.clipboardCleanup = attachTerminalClipboard(terminal, element, {
    copyOnSelect: () => terminalSettings.copyOnSelect,
    pasteOnRightClick: () => terminalSettings.pasteOnRightClick,
    canPaste: () => tab.socket.readyState === WebSocket.OPEN && tab.status === "connected",
    canReadClipboard: settingsController.canReadClipboardAutomatically,
    onCopyError: () => settingsController.warnClipboardAccess("浏览器不允许自动写入剪贴板，请检查站点权限"),
    onPasteUnavailable: () => {
      terminal.focus();
      settingsController.notifyClipboardFallbackHint("剪贴板读取尚未授权或终端未连接，已保留原生右键菜单");
    },
    onPasteError: (error) => {
      settingsController.markClipboardReadFailed();
      message.error(`${describeTerminalClipboardError(error)}；下次右键将显示原生菜单`);
    },
  });
}

function handleTerminalData(tab: TerminalTab, data: string) {
  if (tab.status === "closed" || tab.status === "error") {
    reconnectTab(tab);
    return;
  }
  if (tab.socket.readyState === WebSocket.OPEN) {
    tab.socket.send(new TextEncoder().encode(applyTerminalModifiers(tab, data)));
  }
}

function toggleTerminalModifier(tab: TerminalTab, modifier: TerminalModifier) {
  if (modifier === "ctrl") tab.ctrlModifier = !tab.ctrlModifier;
  else tab.altModifier = !tab.altModifier;
  tab.terminal?.focus();
}

function sendSpecialKey(tab: TerminalTab, key: TerminalSpecialKey) {
  if (tab.socket.readyState !== WebSocket.OPEN || tab.status !== "connected") return;
  const data = buildSpecialKeySequence(tab, key, tab.terminal);
  if (data) tab.socket.send(new TextEncoder().encode(data));
  tab.terminal?.focus();
}

function handleTerminalResize(tab: TerminalTab, event: WebTerminalResizeEvent) {
  if (tab.socket.readyState !== WebSocket.OPEN) return;
  tab.socket.send(JSON.stringify({ type: "resize", columns: event.columns, rows: event.rows }));
}

function updateTabSearchResults(tab: TerminalTab, event: WebTerminalSearchResult) {
  const reactiveTab = tabs.value.find((candidate) => candidate.id === tab.id);
  if (reactiveTab) searchController.updateSearchResults(reactiveTab, event);
}

function handleSocketMessage(tab: TerminalTab, event: MessageEvent) {
  if (event.data instanceof ArrayBuffer) {
    const frame = new Uint8Array(event.data);
    const sequenced = frame.byteLength >= 12 && frame[0] === 0x53 && frame[1] === 0x53 && frame[2] === 0x4f && frame[3] === 0x31;
    let bytes = frame;
    if (sequenced) {
      let sequence = 0;
      for (let index = 4; index < 12; ++index) sequence = sequence * 256 + frame[index];
      if (sequence <= tab.lastServerSequence) return;
      tab.lastServerSequence = sequence;
      bytes = frame.subarray(12);
    }
    applyTerminalOutput(tab, bytes);
    return;
  }
  let payload: Record<string, unknown>;
  try {
    payload = JSON.parse(String(event.data)) as Record<string, unknown>;
  } catch {
    console.warn("Invalid remote terminal WebSocket JSON message", { tabId: tab.id, data: event.data });
    return;
  }
  const sequence = Number(payload.seq ?? 0);
  if (Number.isSafeInteger(sequence) && sequence > 0) {
    if (sequence <= tab.lastServerSequence) return;
    tab.lastServerSequence = sequence;
  }
  if (payload.type === "ready") {
    tab.socketReady = true;
    tab.connectionId = String(payload.connectionId ?? "");
    startSocketHeartbeat(tab, tab.socket);
    if (tab.resumeToken) {
      tab.socket.send(JSON.stringify({
        type: "resume",
        resumeToken: tab.resumeToken,
        lastSequence: tab.lastServerSequence,
        tabId: tab.id,
      }));
    } else {
      tab.connectPayload.columns = tab.terminal?.cols ?? 100;
      tab.connectPayload.rows = tab.terminal?.rows ?? 30;
      tab.socket.send(JSON.stringify(tab.connectPayload));
    }
  } else if (payload.type === "session") {
    tab.resumeToken = String(payload.resumeToken ?? "");
  } else if (payload.type === "resumed") {
    tab.resumeToken = String(payload.resumeToken ?? "");
    tab.automaticRetryCount = 0;
    tab.resumeDeadline = undefined;
    tab.reconnectHintShown = false;
    updateTab(tab, "connected", "连接已恢复");
    sendResize(tab);
    tab.terminal?.focus();
  } else if (payload.type === "resume-failed") {
    tab.resumeToken = "";
    tab.lastServerSequence = 0;
    tab.automaticRetryCount = 0;
    tab.resumeDeadline = undefined;
    tab.terminal?.writeln(`\r\n\x1b[33m${String(payload.message ?? "原 SSH 会话已过期，正在建立新会话…")}\x1b[0m`);
    tab.connectPayload.columns = tab.terminal?.cols ?? 100;
    tab.connectPayload.rows = tab.terminal?.rows ?? 30;
    tab.socket.send(JSON.stringify(tab.connectPayload));
  } else if (payload.type === "resume-gap") {
    tab.terminal?.writeln("\r\n\x1b[33m断线期间输出超过缓存上限，部分内容无法恢复。\x1b[0m");
  } else if (payload.type === "client-pong") {
    tab.lastClientPongAt = Date.now();
  } else if (payload.type === "status") {
    updateTab(tab, String(payload.status) as ConnectionStatus, String(payload.message ?? ""));
    if (payload.status === "connected") {
      tab.automaticRetryCount = 0;
      if (tab.rememberCredential && tab.pendingCredential) credentialCache.set(tab.host.id, { ...tab.pendingCredential });
      if (tab.persistCredential) {
        const host = hosts.value.find((item) => item.id === tab.host.id);
        if (host) host.hasCredential = true;
      }
      if (!isTelnet(tab.host) && (tab.host.hasCredential || tab.host.useAgent || tab.persistCredential)) {
        void prewarmSftp(tab.host.id);
      }
      tab.terminal?.focus();
    } else if (payload.status === "closed") {
      terminateServerSession(tab);
    }
  } else if (payload.type === "host-key") {
    const request: FingerprintRequest = {
      tabId: tab.id,
      host: String(payload.host),
      port: Number(payload.port),
      fingerprint: String(payload.fingerprint),
    };
    if (showFingerprint.value && fingerprintRequest.value) fingerprintQueue.push(request);
    else {
      fingerprintRequest.value = request;
      showFingerprint.value = true;
    }
  } else if (payload.type === "credential-saved") {
    const savedHostId = String(payload.hostId ?? tab.host.id);
    const savedCredentialId = String(payload.credentialId ?? "");
    const host = hosts.value.find((item) => item.id === savedHostId);
    if (host) {
      host.credentialId = savedCredentialId;
      host.hasCredential = Boolean(savedCredentialId);
      host.useAgent = false;
      if (tab.host.id === host.id) tab.host = host;
    }
    void loadCredentials();
  } else if (payload.type === "warning") {
    message.warning(String(payload.message ?? "SSH 操作未完全成功"));
  } else if (payload.type === "host-key-mismatch" || payload.type === "error") {
    const errorText = String(payload.message ?? "SSH 连接失败");
    if (payload.type === "error" && isTransientSshError(errorText) && scheduleAutomaticReconnect(tab)) return;
    credentialCache.delete(tab.host.id);
    updateTab(tab, "error", errorText);
    writeTabLine(tab, `\r\n\x1b[31m${errorText}\x1b[0m`);
    terminateServerSession(tab);
    showReconnectHint(tab);
  }
}

function applyTerminalOutput(tab: TerminalTab, bytes: Uint8Array) {
  if (!tab.terminal) {
    tab.pendingOutput.push(bytes.slice());
    return;
  }
  tab.terminal.write(bytes);
  if (appendTargetRecording(tab, bytes, terminalSettings.recordingMaxMiB)) {
    message.warning(`录制缓冲区已达到 ${terminalSettings.recordingMaxMiB} MiB 上限，已停止追加`);
  }
}

const resumeRetryDelays = [500, 1_000, 2_000, 4_000, 8_000];

function scheduleResumeReconnect(tab: TerminalTab) {
  if (!tabs.value.some((item) => item.id === tab.id)) return false;
  tab.resumeDeadline ??= Date.now() + 90_000;
  const delay = resumeRetryDelays[Math.min(tab.automaticRetryCount, resumeRetryDelays.length - 1)];
  if (Date.now() + delay >= tab.resumeDeadline) return false;
  tab.automaticRetryCount += 1;
  tab.socketReady = false;
  updateTab(tab, "reconnecting", `WebSocket 已断开，${delay / 1000} 秒后恢复会话…`);
  if (tab.reconnectTimer !== undefined) window.clearTimeout(tab.reconnectTimer);
  tab.reconnectTimer = window.setTimeout(() => {
    tab.reconnectTimer = undefined;
    if (!tabs.value.some((item) => item.id === tab.id) || !tab.resumeToken) return;
    const socket = createTerminalSocket(tab.host);
    tab.intentionalClose = false;
    tab.socket = socket;
    bindTerminalSocket(tab, socket);
  }, delay);
  return true;
}

function scheduleAutomaticReconnect(tab: TerminalTab) {
  if (tab.automaticRetryCount >= 1 || !tabs.value.some((item) => item.id === tab.id)) return false;
  tab.automaticRetryCount += 1;
  const previousSocket = tab.socket;
  previousSocket.onopen = null;
  previousSocket.onmessage = null;
  previousSocket.onerror = null;
  previousSocket.onclose = null;
  terminateServerSession(tab, previousSocket);
  if (previousSocket.readyState === WebSocket.OPEN || previousSocket.readyState === WebSocket.CONNECTING) previousSocket.close();
  tab.socketReady = false;
  tab.lastServerSequence = 0;
  tab.connectPayload = buildConnectPayload(
    tab.host,
    tab.pendingCredential ? { ...tab.pendingCredential } : { method: "stored", password: "", privateKey: "", passphrase: "" },
    tab.persistCredential,
    tab.id,
  );
  stopSocketHeartbeat(tab);
  if (tab.reconnectTimer !== undefined) window.clearTimeout(tab.reconnectTimer);
  updateTab(tab, "connecting", "正在建立连接…");
  tab.reconnectTimer = window.setTimeout(() => {
    tab.reconnectTimer = undefined;
    if (tab.intentionalClose || !tabs.value.some((item) => item.id === tab.id) || tab.socket !== previousSocket) return;
    const socket = createTerminalSocket(tab.host);
    tab.intentionalClose = false;
    tab.socket = socket;
    bindTerminalSocket(tab, socket);
  }, 250);
  return true;
}

function terminateServerSession(tab: TerminalTab, socket = tab.socket) {
  const resumeToken = tab.resumeToken;
  if (resumeToken && socket.readyState === WebSocket.OPEN) {
    socket.send(JSON.stringify({ type: "terminate", resumeToken, tabId: tab.id }));
  } else if (resumeToken) {
    void fetch("/api/tools/ssh/session/terminate", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ resumeToken }),
      keepalive: true,
    }).catch(() => undefined);
  }
  tab.resumeToken = "";
  tab.resumeDeadline = undefined;
}

function showReconnectHint(tab: TerminalTab) {
  if (tab.reconnectHintShown) return;
  tab.reconnectHintShown = true;
  writeTabLine(tab, "\r\n\x1b[33m连接已中断，按任意键重连…\x1b[0m");
}

function answerFingerprint(trusted: boolean) {
  const request = fingerprintRequest.value;
  const tab = tabs.value.find((item) => item.id === request?.tabId);
  if (tab?.socket.readyState === WebSocket.OPEN) tab.socket.send(JSON.stringify({ type: "trust-host", trusted }));
  if (trusted && tab) {
    const host = hosts.value.find((item) => item.id === tab.host.id);
    if (host && request) host.hostKeySha256 = request.fingerprint;
  }
  const nextRequest = fingerprintQueue.shift() ?? null;
  fingerprintRequest.value = nextRequest;
  showFingerprint.value = Boolean(nextRequest);
}

function sendResize(tab: TerminalTab) {
  if (tab.socket.readyState === WebSocket.OPEN && tab.terminal) {
    tab.socket.send(JSON.stringify({ type: "resize", columns: tab.terminal.cols, rows: tab.terminal.rows }));
  }
}

function updateTab(tab: TerminalTab, status: ConnectionStatus, statusMessage: string) {
  const reactiveTab = tabs.value.find((item) => item.id === tab.id);
  if (!reactiveTab) return;
  reactiveTab.status = status;
  reactiveTab.message = statusMessage;
  if (status !== "connected") {
    reactiveTab.ctrlModifier = false;
    reactiveTab.altModifier = false;
  }
}

function activateTab(id: string) {
  const selected = tabs.value.find((item) => item.id === id);
  if (selected && isTelnet(selected.host)) activePane.value = "terminal";
  activeTabId.value = id;
  if (isSftpPaneVisible.value && !openedSftpTabIds.value.includes(id)) openedSftpTabIds.value.push(id);
  if (isMonitorPaneVisible.value && !openedMonitorTabIds.value.includes(id)) openedMonitorTabIds.value.push(id);
  nextTick(() => {
    const tab = tabs.value.find((item) => item.id === id);
    if (isTerminalPaneVisible.value) {
      tab?.terminal?.focus();
      searchController.syncActivePaneSearch(tab);
    }
  });
}

function resumeMobileSession(tab: TerminalTab) {
  activateTab(tab.id);
  activePane.value = "terminal";
  void nextTick(() => {
    tab.terminalView?.fit();
    sendResize(tab);
  });
}

function handleMobileAction(key: string) {
  const tab = activeTab.value;
  if (!tab) return;
  if (key === "reconnect") reconnectTab(tab);
  else if (key === "ai") toggleAiDrawer();
  else if (key === "mobile-composer") {
    showMobileCommandPanel.value = !showMobileCommandPanel.value;
    nextTick(() => tab.terminalView?.fit());
  } else if (key === "search") searchController.toggleSearch();
  else if (key === "snippets") snippetsController.openSnippets();
  else if (key === "clear") clearActiveTerminal();
  else if (key === "download-shell") downloadCurrentShell(tab);
  else if (key === "recording") toggleRecording(tab);
  else if (key === "settings") settingsController.openTerminalSettings();
}

function openTabContextMenu(event: MouseEvent, tabId: string) {
  activateTab(tabId);
  tabContextMenu.tabId = tabId;
  tabContextMenu.x = event.clientX;
  tabContextMenu.y = event.clientY;
  tabContextMenu.show = true;
}

function openTabMenuFromElement(event: MouseEvent, tabId: string) {
  const bounds = (event.currentTarget as HTMLElement).getBoundingClientRect();
  tabContextMenu.tabId = tabId;
  tabContextMenu.x = bounds.right - 202;
  tabContextMenu.y = bounds.bottom + 5;
  tabContextMenu.show = true;
}

function closeTabContextMenu() {
  tabContextMenu.show = false;
}

function openRenameTab(tab: TerminalTab) {
  closeTabContextMenu();
  renamingTabId.value = tab.id;
  renameTabDraft.value = tabTitle(tab);
  showRenameTab.value = true;
}

function saveRenamedTab() {
  const tab = tabs.value.find((item) => item.id === renamingTabId.value);
  const title = renameTabDraft.value.trim();
  if (!tab || !title) {
    message.warning("请输入标签名称");
    return;
  }
  tab.customTitle = title === tab.host.name ? "" : title;
  showRenameTab.value = false;
}

function toggleTabPinned(tab: TerminalTab) {
  closeTabContextMenu();
  const index = tabs.value.findIndex((item) => item.id === tab.id);
  if (index < 0) return;
  const [target] = tabs.value.splice(index, 1);
  target.pinned = !target.pinned;
  if (target.pinned) {
    const insertAt = tabs.value.findIndex((item) => !item.pinned);
    tabs.value.splice(insertAt < 0 ? tabs.value.length : insertAt, 0, target);
  } else {
    const pinnedCount = tabs.value.filter((item) => item.pinned).length;
    tabs.value.splice(pinnedCount, 0, target);
  }
}

function duplicateTab(tab: TerminalTab) {
  closeTabContextMenu();
  const credential = tab.pendingCredential
    ? { ...tab.pendingCredential }
    : { method: "stored", password: "", privateKey: "", passphrase: "" };
  void openTerminal(tab.host, credential, tab.rememberCredential, tab.persistCredential);
}

function closeContextTab(tabId: string) {
  closeTabContextMenu();
  closeTab(tabId);
}

function closeOtherTabs(tabId: string) {
  closeTabContextMenu();
  const targets = tabs.value.filter((tab) => tab.id !== tabId && !tab.pinned);
  confirmAndCloseTabs(targets, () => activateTab(tabId));
}

function closeTabsToRight(tabId: string) {
  closeTabContextMenu();
  const index = tabs.value.findIndex((tab) => tab.id === tabId);
  if (index < 0) return;
  const targets = tabs.value.slice(index + 1).filter((tab) => !tab.pinned);
  confirmAndCloseTabs(targets, () => activateTab(tabId));
}

function handleTerminalSplitAction(key: string | number) {
  if (key === "close-pane") terminalSplit.closeFocusedPane();
  else if (key === "close-all") terminalSplit.closeSplit();
  else if (key === "columns" || key === "rows") terminalSplit.split(key);
  if (activePane.value === "sftp") activePane.value = "terminal";
  focusTerminalAfterUi();
}

function maximizeSplitPane(tabId: string) {
  terminalSplit.maximizePane(tabId);
  nextTick(() => {
    const tab = tabs.value.find((item) => item.id === tabId);
    tab?.terminalView?.fit();
    tab?.terminal?.focus();
  });
}

function closeSplitPane(tabId: string) {
  terminalSplit.closePane(tabId);
  nextTick(() => {
    activeTab.value?.terminalView?.fit();
    activeTab.value?.terminal?.focus();
  });
}

function clearActiveTerminal() {
  activeTab.value?.terminalView?.clear();
  activeTab.value?.terminal?.focus();
}

function finishTerminalSplitResize(event: PointerEvent) {
  terminalSplit.stopResize(event);
}

function handleTabDragStart(event: DragEvent, id: string) {
  draggedTabId.value = id;
  paneDropTargetId.value = "";
  if (event.dataTransfer) {
    event.dataTransfer.effectAllowed = "move";
    event.dataTransfer.setData("text/plain", id);
  }
}

function handleTabListWheel(event: WheelEvent) {
  const element = event.currentTarget as HTMLElement;
  if (element.scrollWidth <= element.clientWidth || Math.abs(event.deltaX) >= Math.abs(event.deltaY)) return;
  event.preventDefault();
  element.scrollLeft += event.deltaY;
}

function handleTabListDragOver(event: DragEvent) {
  const element = event.currentTarget as HTMLElement;
  const bounds = element.getBoundingClientRect();
  const edgeSize = Math.min(48, bounds.width / 4);
  if (event.clientX < bounds.left + edgeSize) element.scrollLeft -= 18;
  else if (event.clientX > bounds.right - edgeSize) element.scrollLeft += 18;
}

function handleTabDrop(event: DragEvent, targetId: string) {
  const sourceId = draggedTabId.value || event.dataTransfer?.getData("text/plain") || "";
  if (!sourceId || sourceId === targetId) return;
  const currentTabs = tabs.value;
  const reorderedTabs = [...currentTabs];
  const sourceIndex = reorderedTabs.findIndex((tab) => tab.id === sourceId);
  if (sourceIndex < 0 || !reorderedTabs.some((tab) => tab.id === targetId)) return;
  const targetBounds = (event.currentTarget as HTMLElement).getBoundingClientRect();
  const insertAfter = event.clientX > targetBounds.left + targetBounds.width / 2;
  const [sourceTab] = reorderedTabs.splice(sourceIndex, 1);
  let targetIndex = reorderedTabs.findIndex((tab) => tab.id === targetId);
  if (insertAfter) targetIndex += 1;
  reorderedTabs.splice(Math.max(0, targetIndex), 0, sourceTab);
  const nextTabs = [...reorderedTabs.filter((tab) => tab.pinned), ...reorderedTabs.filter((tab) => !tab.pinned)];
  if (nextTabs.every((tab, index) => tab.id === currentTabs[index]?.id)) {
    finishTabDrag();
    return;
  }
  tabs.value = nextTabs;
  activateTab(sourceId);
  finishTabDrag();
}

function handlePaneDragOver(event: DragEvent, targetId: string) {
  const sourceId = draggedTabId.value || event.dataTransfer?.getData("text/plain") || "";
  if (!sourceId || sourceId === targetId || !tabs.value.some((tab) => tab.id === sourceId)) return;
  if (event.dataTransfer) event.dataTransfer.dropEffect = "move";
  paneDropTargetId.value = targetId;
}

function handlePaneDragLeave(event: DragEvent, targetId: string) {
  const current = event.currentTarget as HTMLElement;
  if (event.relatedTarget instanceof Node && current.contains(event.relatedTarget)) return;
  if (paneDropTargetId.value === targetId) paneDropTargetId.value = "";
}

function handlePaneDrop(event: DragEvent, targetId: string) {
  const sourceId = draggedTabId.value || event.dataTransfer?.getData("text/plain") || "";
  if (terminalSplit.movePaneTo(sourceId, targetId)) {
    activePane.value = "terminal";
    nextTick(() => tabs.value.find((tab) => tab.id === sourceId)?.terminalView?.focus());
  }
  finishTabDrag();
}

function finishTabDrag() {
  draggedTabId.value = "";
  paneDropTargetId.value = "";
}

function showTerminalPane() {
  activePane.value = "terminal";
  nextTick(() => {
    const tab = activeTab.value;
    tab?.terminalView?.fit();
    tab?.terminal?.focus();
    if (tab) sendResize(tab);
  });
}

function showSftpPane() {
  const tab = activeTab.value;
  if (!tab || isTelnet(tab.host)) return;
  if (!openedSftpTabIds.value.includes(tab.id)) openedSftpTabIds.value.push(tab.id);
  activePane.value = "sftp";
  if (sideBySidePane.value) fitVisibleTerminals();
}

function showMonitorPane() {
  const tab = activeTab.value;
  if (!tab || isTelnet(tab.host)) return;
  if (!openedMonitorTabIds.value.includes(tab.id)) openedMonitorTabIds.value.push(tab.id);
  activePane.value = "monitor";
  if (sideBySidePane.value) fitVisibleTerminals();
}

function toggleSideBySidePane() {
  sideBySidePane.value = !sideBySidePane.value;
  localStorage.setItem("space-station:ssh-side-by-side", String(sideBySidePane.value));
  fitVisibleTerminals();
}

function handleMonitorAskAi(prompt: string) {
  showAiDrawer.value = true;
  fitVisibleTerminals();
  void nextTick(() => {
    void aiDrawerRef.value?.askPrompt(prompt);
  });
}

function reconnectTab(tab: TerminalTab) {
  if (tab.reconnectTimer !== undefined) {
    window.clearTimeout(tab.reconnectTimer);
    tab.reconnectTimer = undefined;
  }
  stopSocketHeartbeat(tab);
  const credential = tab.pendingCredential ? { ...tab.pendingCredential } : { method: "stored", password: "", privateKey: "", passphrase: "" };
  const previousSocket = tab.socket;
  previousSocket.onopen = null;
  previousSocket.onmessage = null;
  previousSocket.onerror = null;
  previousSocket.onclose = null;
  if (previousSocket.readyState === WebSocket.OPEN || previousSocket.readyState === WebSocket.CONNECTING) previousSocket.close();
  if (!tab.resumeToken) {
    tab.lastServerSequence = 0;
    tab.connectPayload = buildConnectPayload(tab.host, credential, tab.persistCredential, tab.id);
  }
  tab.usedStoredCredential = credential.method === "stored";
  tab.reconnectHintShown = false;
  tab.socketReady = false;
  tab.automaticRetryCount = 0;
  updateTab(tab, tab.resumeToken ? "reconnecting" : "connecting", tab.resumeToken ? "正在恢复原 SSH 会话…" : "正在重新连接…");
  tab.terminal?.writeln(tab.resumeToken
    ? "\r\n\x1b[36m正在恢复原 SSH 会话…\x1b[0m"
    : isTelnet(tab.host)
      ? "\r\n\x1b[36m正在重新连接 Telnet…\x1b[0m"
      : "\r\n\x1b[36m正在重新连接，文件传输状态将继续保留…\x1b[0m");
  const socket = createTerminalSocket(tab.host);
  tab.intentionalClose = false;
  tab.socket = socket;
  bindTerminalSocket(tab, socket);
  focusTerminalAfterUi(tab);
}

function handleGlobalShortcut(event: KeyboardEvent) {
  if (event.key === "Escape" && tabContextMenu.show) {
    closeTabContextMenu();
    return;
  }
  const key = event.key.toLowerCase();
  const isMetaShortcut = event.metaKey && !event.ctrlKey && !event.altKey;
  const isCtrlShiftShortcut = event.ctrlKey && event.shiftKey && !event.altKey && !event.metaKey;
  if ((isMetaShortcut || isCtrlShiftShortcut) && key === "k" && activeTab.value && isTerminalPaneVisible.value) {
    event.preventDefault();
    toggleAiInline();
    return;
  }
  searchController.handleTerminalShortcut(event);
}

function updateRenderer(tab: TerminalTab, renderer: TerminalRenderer) {
  const reactiveTab = tabs.value.find((item) => item.id === tab.id);
  if (reactiveTab) reactiveTab.renderer = renderer;
}

function downloadCurrentShell(tab: TerminalTab) {
  const content = tab.terminalView?.getBufferText() ?? "";
  if (!content) {
    message.warning("当前终端没有可下载的数据");
    focusTerminalAfterUi(tab);
    return;
  }
  const filenameTime = formatFilenameTimestamp(new Date());
  downloadTextFile(`${safeFilename(tab.host.name) || "ssh-session"}-shell-${filenameTime}.log`, `${content}\n`);
  message.success("当前 Shell 数据已下载");
  focusTerminalAfterUi(tab);
}

function toggleRecording(tab: TerminalTab) {
  if (!tab.recording) {
    recordingTargetId.value = tab.id;
    showRecordingOptions.value = true;
    return;
  }
  const { filename, content } = finishTargetRecording(tab, {
    label: tab.host.name || "ssh-session",
    includeHeader: true,
  });
  downloadTextFile(filename, content, "text/plain");
  message.success("录制已停止并下载");
  focusTerminalAfterUi(tab);
}

function startRecording(options: RecordingOptions) {
  const tab = tabs.value.find((item) => item.id === recordingTargetId.value);
  if (!tab) return;
  beginTargetRecording(tab, options);
  showRecordingOptions.value = false;
  message.success("会话录制已开始");
  focusTerminalAfterUi(tab);
}

function focusRecordingTarget() {
  focusTerminalAfterUi(tabs.value.find((item) => item.id === recordingTargetId.value));
}

function focusTerminalAfterUi(tab = activeTab.value) {
  if (!tab) return;
  const tabId = tab.id;
  void nextTick(() => {
    window.requestAnimationFrame(() => {
      if (!isTerminalPaneVisible.value || showRecordingOptions.value) return;
      tabs.value.find((item) => item.id === tabId)?.terminal?.focus();
    });
  });
}

function useSnippet(tab: TerminalTab, snippet: CommandSnippet, closeModal = true) {
  if (snippet.action === "insert") {
    tab.commandDraft = snippet.command;
    settingsController.setShowCommandComposer(true);
    if (closeModal) snippetsController.showSnippets.value = false;
    nextTick(() => tab.terminalView?.fit());
    return;
  }
  if (tab.socket.readyState !== WebSocket.OPEN || tab.status !== "connected") {
    message.warning("SSH 尚未连接");
    return;
  }
  sendTerminalCommand(tab, snippet.command);
  rememberCommand(tab, snippet.command);
  if (closeModal) snippetsController.showSnippets.value = false;
  tab.terminal?.focus();
}

function sendCommand(tab: TerminalTab) {
  const command = tab.commandDraft.trimEnd();
  if (!command) return;
  if (tab.socket.readyState !== WebSocket.OPEN || tab.status !== "connected") {
    message.warning("远程终端尚未连接");
    return;
  }
  sendTerminalCommand(tab, command);
  rememberCommand(tab, command);
  tab.commandDraft = "";
  tab.terminal?.focus();
}

function sendTerminalCommand(tab: TerminalTab, command: string) {
  tab.socket.send(new TextEncoder().encode(`${command}\r`));
}

function fitVisibleTerminals() {
  nextTick(() => {
    for (const tab of tabs.value) {
      if (terminalSplit.isPaneVisible(tab.id)) {
        tab.terminalView?.fit();
        sendResize(tab);
      }
    }
  });
}

function toggleAiDrawer() {
  showAiDrawer.value = !showAiDrawer.value;
  fitVisibleTerminals();
}

function closeAiDrawer() {
  if (!showAiDrawer.value) return;
  showAiDrawer.value = false;
  fitVisibleTerminals();
  focusTerminalAfterUi();
}

function toggleAiInline() {
  showAiInline.value = !showAiInline.value;
  fitVisibleTerminals();
  if (!showAiInline.value) focusTerminalAfterUi();
}

function closeAiInline() {
  if (!showAiInline.value) return;
  showAiInline.value = false;
  fitVisibleTerminals();
  focusTerminalAfterUi();
}

function openAiDrawerFromInline() {
  showAiInline.value = false;
  showAiDrawer.value = true;
  fitVisibleTerminals();
}

function continueInlineInDrawer(payload: { prompt: string; reply: string; model?: string }) {
  showAiInline.value = false;
  showAiDrawer.value = true;
  fitVisibleTerminals();
  void nextTick(() => {
    aiDrawerRef.value?.continueFromInline(payload);
  });
}

function handleSelectionAskAi(tab: TerminalTab, payload: { selection: string; prompt?: string }) {
  activateTab(tab.id);
  showAiDrawer.value = true;
  fitVisibleTerminals();
  void nextTick(() => {
    void aiDrawerRef.value?.askWithSelection(payload.selection, payload.prompt);
  });
}

function getAiTerminalMeta(): TerminalAiSnapshotMeta {
  const tab = activeTab.value;
  if (!tab) return {};
  return {
    title: tabTitle(tab),
    protocol: hostProtocolLabel(tab.host),
    target: tab.host.username ? `${tab.host.username}@${tab.host.host}` : tab.host.host,
  };
}

function insertAiCommand(command: string) {
  const tab = activeTab.value;
  if (!tab) return;
  tab.commandDraft = command;
  settingsController.setShowCommandComposer(true);
  showMobileCommandPanel.value = true;
  nextTick(() => tab.terminalView?.fit());
  message.success("已填入命令框");
}

function runAiCommand(command: string): boolean {
  const tab = activeTab.value;
  if (!tab) return false;
  if (tab.socket.readyState !== WebSocket.OPEN || tab.status !== "connected") {
    message.warning("远程终端尚未连接");
    return false;
  }
  sendTerminalCommand(tab, command);
  rememberCommand(tab, command);
  tab.terminal?.focus();
  return true;
}

function saveAiSnippet(command: string) {
  snippetsController.quickSaveSnippet(command, buildSnippetNameFromCommand(command));
}

function rememberCommand(tab: TerminalTab, command: string) {
  tab.commandHistory = [command, ...tab.commandHistory.filter((item) => item !== command)].slice(0, 30);
}

function commandHistoryOptions(tab: TerminalTab) {
  return tab.commandHistory.map((command, index) => ({
    key: String(index),
    label: command.replace(/\s+/g, " ").slice(0, 64),
  }));
}

function selectCommandHistory(tab: TerminalTab, key: string | number) {
  const command = tab.commandHistory[Number(key)];
  if (command !== undefined) tab.commandDraft = command;
}

function handleCommandKeydown(tab: TerminalTab, event: KeyboardEvent) {
  if (event.isComposing) return;
  if (event.key === "Enter" && !event.shiftKey) {
    event.preventDefault();
    sendCommand(tab);
  }
}

function exportConfiguration() {
  downloadTextFile(
    "space-station-ssh.json",
    JSON.stringify({ version: 1, hosts: hosts.value, snippets: snippetsController.snippets.value, terminalSettings }, null, 2),
    "application/json",
  );
}

async function importConfigurationFile(file: File) {
  try {
    const data = JSON.parse(await file.text()) as {
      hosts?: SshHost[];
      snippets?: CommandSnippet[];
      terminalSettings?: Partial<TerminalPreferences>;
    };
    if (!Array.isArray(data.hosts)) throw new Error("配置中缺少主机列表");
    const importedHosts = data.hosts.map((host) => ({ ...host, credentialId: "", proxyId: "", hasCredential: false }));
    await enqueueHostSave(importedHosts);
    hosts.value = importedHosts;
    if (Array.isArray(data.snippets)) {
      snippetsController.snippets.value = data.snippets
        .filter((item) => typeof item.id === "string" && typeof item.name === "string" && typeof item.command === "string")
        .map((item) => ({ ...item, action: item.action === "insert" ? "insert" : "run" }));
    }
    if (data.terminalSettings) {
      settingsController.replaceTerminalSettings({ ...terminalSettings, ...data.terminalSettings });
    }
    snippetsController.persistSnippets();
    message.success("SSH 配置已导入（凭据不会导入）");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "配置导入失败");
  }
}

function performCloseTab(id: string) {
  const index = tabs.value.findIndex((tab) => tab.id === id);
  if (index < 0) return;
  const wasActive = activeTabId.value === id;
  const [tab] = tabs.value.splice(index, 1);
  openedSftpTabIds.value = openedSftpTabIds.value.filter((tabId) => tabId !== id);
  openedMonitorTabIds.value = openedMonitorTabIds.value.filter((tabId) => tabId !== id);
  disposeTab(tab);
  if (wasActive) {
    const nextTab = tabs.value[Math.min(index, tabs.value.length - 1)];
    activeTabId.value = nextTab?.id ?? "";
    if (nextTab && isTelnet(nextTab.host)) {
      activePane.value = "terminal";
    } else if (isSftpPaneVisible.value && activeTabId.value && !openedSftpTabIds.value.includes(activeTabId.value)) {
      openedSftpTabIds.value.push(activeTabId.value);
    } else if (isMonitorPaneVisible.value && activeTabId.value && !openedMonitorTabIds.value.includes(activeTabId.value)) {
      openedMonitorTabIds.value.push(activeTabId.value);
    }
  }
}

function isTabActiveOrProtected(tab: TerminalTab) {
  return (
    tab.pinned ||
    tab.recording ||
    tab.status === "connected" ||
    tab.status === "connecting" ||
    tab.status === "reconnecting" ||
    tab.status === "authenticating"
  );
}

function confirmAndCloseTabs(targets: TerminalTab[], afterClose?: () => void) {
  if (!targets.length) return;
  const activeTargets = targets.filter(isTabActiveOrProtected);
  if (activeTargets.length === 0) {
    targets.forEach((tab) => performCloseTab(tab.id));
    afterClose?.();
    return;
  }
  const hasRecording = activeTargets.some((tab) => tab.recording);
  dialog.warning({
    title: `关闭 ${targets.length} 个会话标签？`,
    content: `其中有 ${activeTargets.length} 个会话仍处于连接${hasRecording ? "或正在录制" : ""}状态，关闭后将终止远程会话${hasRecording ? "并丢弃未下载的录制内容" : ""}。确认继续吗？`,
    positiveText: "确认关闭",
    negativeText: "取消",
    onPositiveClick: () => {
      targets.forEach((tab) => performCloseTab(tab.id));
      afterClose?.();
    },
  });
}

function closeTab(id: string) {
  const tab = tabs.value.find((item) => item.id === id);
  if (!tab) return;
  if (!isTabActiveOrProtected(tab)) {
    performCloseTab(id);
    return;
  }
  const reasons: string[] = [];
  if (tab.pinned) reasons.push("已固定");
  if (tab.recording) reasons.push("正在录制会话");
  if (tab.status === "connected" || tab.status === "connecting" || tab.status === "reconnecting" || tab.status === "authenticating") {
    reasons.push("仍处于连接状态");
  }
  dialog.warning({
    title: `关闭会话「${tabTitle(tab)}」？`,
    content: `该标签页${reasons.join("、")}，关闭后将终止远程会话${tab.recording ? "并丢弃未下载的录制内容" : ""}。确认关闭吗？`,
    positiveText: "确认关闭",
    negativeText: "取消",
    onPositiveClick: () => {
      performCloseTab(id);
    },
  });
}

function disposeTab(tab: TerminalTab) {
  tab.clipboardCleanup?.();
  tab.intentionalClose = true;
  if (tab.reconnectTimer !== undefined) window.clearTimeout(tab.reconnectTimer);
  tab.reconnectTimer = undefined;
  stopSocketHeartbeat(tab);
  terminateServerSession(tab);
  if (tab.socket.readyState === WebSocket.OPEN || tab.socket.readyState === WebSocket.CONNECTING) tab.socket.close();
  if (tab.pendingCredential) {
    tab.pendingCredential.password = "";
    tab.pendingCredential.privateKey = "";
    tab.pendingCredential.passphrase = "";
  }
  if (tab.connectPayload) {
    tab.connectPayload.password = "";
    tab.connectPayload.privateKey = "";
    tab.connectPayload.passphrase = "";
  }
}
</script>

<style scoped>
:global(html.ssh-page-lock),
:global(body.ssh-page-lock),
:global(body.ssh-page-lock #app),
:global(body.ssh-page-lock .app-shell) { margin: 0; overflow: hidden; overscroll-behavior: none; background: #101418; }
.ssh-app { --terminal-split-primary: #56b8c8; --terminal-split-secondary: #d5a44d; height: 100dvh; min-height: 0; display: grid; grid-template-columns: 300px minmax(0, 1fr); overflow: hidden; background: #101418; color: #d8dee9; }
.ssh-app--sidebar-collapsed { grid-template-columns: minmax(0, 1fr); }
.ssh-app--sidebar-collapsed :deep(.ssh-sidebar) { display: none; }
.ssh-workspace { position: relative; min-width: 0; min-height: 0; display: grid; grid-template-rows: 42px minmax(0, 1fr); }
.ssh-tabs { min-width: 0; display: grid; grid-template-columns: minmax(0, 1fr) auto; align-items: stretch; border-bottom: 1px solid #27313a; background: #151a1f; overflow: hidden; }
.ssh-tabs :deep(.n-button--secondary) { color: #e4edf2; background: #34434e; border-color: #536570; }
.ssh-tabs :deep(.n-button--secondary:not(.n-button--disabled):hover) { color: #101418; background: #9bc7c4; border-color: #9bc7c4; }
.ssh-tabs :deep(.n-button--secondary:not(.n-button--disabled):focus) { color: #ffffff; background: #3a4b55; border-color: #78909d; }
.ssh-tabs :deep(.n-button--secondary:not(.n-button--disabled):active) { color: #102027; background: #82b2af; border-color: #aed8d5; }
.ssh-tabs :deep(.n-button--secondary:focus-visible) { box-shadow: 0 0 0 2px #151a1f, 0 0 0 4px #9bc7c4; }
.ssh-tabs :deep(.n-button--secondary.n-button--disabled) { color: #8999a3; background: #202b32; border-color: #394852; opacity: 1; }
.ssh-tabs :deep(.terminal-split-button) { width: 30px; min-width: 30px; height: 30px; padding: 0; }
.ssh-tab-list { min-width: 0; display: flex; overflow-x: auto; overscroll-behavior-x: contain; scrollbar-width: none; }
.ssh-tab-list::-webkit-scrollbar, .ssh-tab-actions::-webkit-scrollbar { display: none; }
.ssh-tab-actions { max-width: 70vw; padding: 0 4px; display: flex; align-items: center; gap: 4px; overflow-x: auto; scrollbar-width: none; background: #151a1f; box-shadow: -8px 0 12px #101418aa; }
.ssh-mobile-hosts { display: none; }
.ssh-collapsed-home {
  display: none;
  width: 28px;
  height: 28px;
  margin-right: 4px;
  align-self: center;
  flex: 0 0 auto;
  border-radius: 7px;
  overflow: hidden;
  text-decoration: none;
  transition: transform 0.14s ease, box-shadow 0.14s ease;
}
.ssh-collapsed-home img { width: 100%; height: 100%; display: block; object-fit: cover; }
.ssh-collapsed-home:hover { transform: scale(1.04); box-shadow: 0 0 0 2px rgba(155, 199, 196, 0.45); }
.ssh-app--sidebar-collapsed .ssh-collapsed-home { display: grid; place-items: center; }
.ssh-sidebar-expand {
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
.ssh-app--sidebar-collapsed .ssh-sidebar-expand { display: inline-flex; }
.ssh-sidebar-expand:hover, .ssh-sidebar-expand:active {
  border-color: #9bc7c4 !important;
  background: #9bc7c4 !important;
  color: #102027 !important;
}
.ssh-sidebar-expand:focus-visible { outline: 2px solid #b9d9d7; outline-offset: 1px; }
.ssh-mobile-more { display: none; }
.ssh-tab { min-width: 130px; max-width: 220px; padding: 0 8px 0 12px; display: flex; align-items: center; gap: 8px; border: 0; border-right: 1px solid #27313a; border-bottom: 2px solid transparent; background: transparent; color: #8997a2; cursor: pointer; }
.ssh-tab:hover, .ssh-tab:focus { background: #202b32; color: #e5edf1; outline: none; }
.ssh-tab:focus-visible { box-shadow: inset 0 0 0 2px #9bc7c4; }
.ssh-tab.active { border-bottom-color: #9bc7c4; background: #2a3a44; color: #f4f9fb; }
.ssh-tab.pinned { min-width: 112px; background: #19242a; }
.ssh-tab.split-pane-bound { border-bottom-color: var(--terminal-pane-color); }
.ssh-tab.dragging { opacity: .45; }
.ssh-tab-title { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.ssh-tab-pin { flex: 0 0 auto; color: #d4a84c; font-size: 7px; }
.ssh-tab-close { margin-left: auto; min-width: 24px; min-height: 24px; flex: 0 0 auto; display: inline-grid; place-items: center; border-radius: 5px; opacity: .65; transition: opacity .14s ease, background .14s ease; cursor: pointer; }
.ssh-tab-close:hover { background: rgba(255, 255, 255, 0.12); color: #ffffff; opacity: 1; }
.ssh-tab:hover .ssh-tab-close, .ssh-tab.active .ssh-tab-close { opacity: 1; }
.ssh-cmdp-trigger { margin-right: 2px; }
.ssh-cmdp-trigger kbd { font: 600 10.5px/1 ui-monospace, SFMono-Regular, Menlo, monospace; opacity: 0.85; }
.ssh-status-dot { width: 7px; height: 7px; flex: 0 0 auto; border-radius: 50%; background: #87909a; }
.ssh-status-dot.connecting, .ssh-status-dot.reconnecting, .ssh-status-dot.authenticating { background: #e4b860; }
.ssh-status-dot.connected { background: #66bd83; }
.ssh-status-dot.error { background: #e06c75; }
.ssh-pane-switch { align-self: center; margin: 0 4px; padding: 2px; display: flex; border: 1px solid #2b3740; border-radius: 6px; background: #101418; }
.ssh-pane-switch button { padding: 3px 9px; border: 0; border-radius: 4px; background: transparent; color: #7f8d99; font-size: 12px; cursor: pointer; }
.ssh-pane-switch button:hover, .ssh-pane-switch button:focus { background: #202b32; color: #f4f9fb; outline: none; }
.ssh-pane-switch button:focus-visible { box-shadow: inset 0 0 0 1px #9bc7c4; }
.ssh-pane-switch button.active { background: #2b3a42; color: #dce4e9; }
.ssh-pane-switch .ssh-pane-switch-side { margin-left: 4px; padding-left: 8px; border-left: 1px solid #2b3740; border-radius: 0 4px 4px 0; color: #8ba3af; }
.ssh-pane-switch .ssh-pane-switch-side.active { background: #234443; color: #b7ece8; }
.ssh-split-trigger { display: inline-flex; }
.ssh-search-bar { top: 47px; }
.ssh-status-text { align-self: center; max-width: 220px; padding: 2px 6px; overflow: hidden; border: 1px solid #3c4851; border-radius: 4px; color: #8c9aa4; font: 10px/1.4 monospace; text-overflow: ellipsis; white-space: nowrap; }
.ssh-status-text.connected { border-color: #3b7256; color: #76cf96; background: #193124; }
.ssh-status-text.connecting, .ssh-status-text.reconnecting, .ssh-status-text.authenticating { border-color: #816b35; color: #e4c36e; background: #382e18; }
.ssh-status-text.error { border-color: #814751; color: #f08a95; background: #381d22; }
.ssh-status-text.closed { border-color: #56616a; color: #a8b2ba; background: #252c31; }
.ssh-status-text.is-clickable { cursor: pointer; transition: filter 0.14s ease, border-color 0.14s ease; }
.ssh-status-text.is-clickable:hover { filter: brightness(1.18); border-color: currentColor; }
.ssh-workspace-stage { min-width: 0; min-height: 0; display: flex; overflow: hidden; }
.ssh-workspace-body { flex: 1 1 auto; min-width: 0; min-height: 0; display: grid; grid-template-columns: minmax(0, 1fr); overflow: hidden; }
.ssh-workspace-body--split { grid-template-columns: minmax(0, 1.25fr) minmax(320px, 0.95fr); }
.ssh-workspace-body--split .ssh-sftp-pane,
.ssh-workspace-body--split .ssh-monitor-pane { border-left: 1px solid #2b3943; }
.ssh-terminal-column { min-width: 0; min-height: 0; display: flex; flex-direction: column; overflow: hidden; background: #101418; }
.ssh-terminal-split { position: relative; min-width: 0; min-height: 0; flex: 1; overflow: hidden; background: #101418; }
.ssh-terminal-pane { position: absolute; inset: 0; min-width: 0; min-height: 0; display: flex; flex-direction: column; overflow: hidden; }
.ssh-terminal-pane .ssh-terminal { flex: 1; }
.ssh-terminal-pane.is-pane-hidden { visibility: hidden; pointer-events: none; }
.ssh-terminal-pane.is-pane-drop-target { z-index: 3; outline: 2px solid #9bc7c4; outline-offset: -3px; }
.ssh-terminal-pane.is-pane-drop-target::after { position: absolute; z-index: 5; inset: 8px; display: grid; place-items: center; border: 1px dashed #9bc7c4; border-radius: 8px; background: rgba(33, 67, 73, .6); color: #e0f4f2; font-size: 13px; font-weight: 700; content: var(--i18n-drop-to-pane, "拖放到此分屏"); pointer-events: none; }
.ssh-terminal-split.is-split .ssh-terminal-pane.split-pane-bound { outline: 1px solid var(--terminal-pane-color); outline-offset: -1px; }
.ssh-terminal-split.is-split .ssh-terminal-pane.focused { z-index: 2; outline-width: 2px; outline-offset: -2px; }
.ssh-terminal-divider { position: absolute; z-index: 4; min-width: 0; min-height: 0; background: #26343d; touch-action: none; }
.ssh-terminal-divider::after { position: absolute; border-radius: 999px; background: #607783; content: ""; transition: background .14s ease; }
.ssh-terminal-divider.is-columns { cursor: col-resize; }
.ssh-terminal-divider.is-columns::after { top: 42%; bottom: 42%; left: 2px; width: 2px; }
.ssh-terminal-divider.is-rows { cursor: row-resize; }
.ssh-terminal-divider.is-rows::after { top: 2px; right: 42%; height: 2px; left: 42%; }
.ssh-terminal-divider:hover, .ssh-terminal-divider.active { background: #3d555f; }
.ssh-terminal-divider:hover::after, .ssh-terminal-divider.active::after { background: #9bc7c4; }
.ssh-terminal { box-sizing: border-box; min-width: 0; min-height: 0; overflow: hidden; background: #101418; }
.ssh-terminal :deep(.xterm) { touch-action: pan-y; }
.ssh-terminal :deep(.xterm-viewport) { overflow-y: auto !important; overscroll-behavior-y: contain; touch-action: pan-y; -webkit-overflow-scrolling: touch; }
.ssh-welcome { display: grid; place-content: center; justify-items: center; color: #788690; text-align: center; }
.ssh-welcome-mark { color: #79a8a5; font: 700 52px/1 monospace; }
.ssh-welcome h1 { margin: 18px 0 7px; color: #b9c3ca; font-size: 20px; }
.ssh-welcome p { margin: 0; font-size: 13px; }
.ssh-welcome-action { margin-top: 20px; }
.ssh-command-editor { display: grid; grid-template-columns: minmax(0, 1fr) auto auto; align-items: stretch; gap: 8px; }
.ssh-command-editor :deep(textarea) { font-family: "SFMono-Regular", Consolas, monospace; }
.ssh-command-editor :deep(.ssh-history-button) { min-width: 62px; color: #e1e9ed; background: #2c3941; border-color: #596b76; }
.ssh-command-editor :deep(.ssh-history-button:hover), .ssh-command-editor :deep(.ssh-history-button:focus) { color: #fff; background: #3a4b55; border-color: #78909d; }
.ssh-command-editor :deep(.ssh-history-button:active) { color: #102027; background: #82b2af; border-color: #aed8d5; }
.ssh-command-editor :deep(.ssh-history-button.n-button--disabled) { color: #84939c; background: #242f36; border-color: #3d4c55; opacity: 1; }

@media (max-width: 1024px) and (min-width: 761px) {
  .ssh-app:not(.ssh-app--sidebar-collapsed) {
    grid-template-columns: 240px minmax(0, 1fr);
  }
  .ssh-workspace-body--split {
    grid-template-columns: minmax(220px, 1fr) minmax(240px, 1fr);
  }
}

@media (max-width: 760px) {
  .ssh-app {
    position: fixed;
    top: var(--terminal-visual-top, 0px);
    left: var(--terminal-visual-left, 0px);
    width: var(--terminal-visual-width, 100%);
    max-width: var(--terminal-visual-width, 100%);
    height: var(--terminal-visual-height, 100dvh);
    max-height: var(--terminal-visual-height, 100dvh);
    grid-template-columns: minmax(0, 1fr);
    overflow: hidden;
  }
  .ssh-app--sidebar-collapsed :deep(.ssh-sidebar) { display: flex; }
  .ssh-app:not(.ssh-app--terminal-open) .ssh-workspace { display: none; }
  .ssh-app--terminal-open :deep(.ssh-sidebar) { display: none; }
  .ssh-collapsed-home { display: none !important; }
  .ssh-sidebar-expand { display: none !important; }
  .ssh-workspace { box-sizing: border-box; width: 100%; height: 100%; grid-template-rows: calc(42px + env(safe-area-inset-top, 0px)) minmax(0, 1fr); padding-bottom: env(safe-area-inset-bottom, 0px); }
  .ssh-workspace.is-composer-open { padding-bottom: 0; }
  .ssh-search-bar { top: calc(47px + env(safe-area-inset-top, 0px)); }
  .ssh-tabs { grid-template-columns: minmax(0, 1fr) auto; padding-top: env(safe-area-inset-top, 0px); background: #151a1f; box-sizing: border-box; }
  .ssh-tab-list .ssh-tab:not(.active) { display: none; }
  .ssh-tab-list .ssh-tab.active { min-width: 0; max-width: none; flex: 1; }
  .ssh-tab-close { min-width: 30px; min-height: 30px; }
  .ssh-tab-actions { max-width: none; padding-right: max(4px, env(safe-area-inset-right, 0px)); box-shadow: none; }
  .ssh-mobile-hosts {
    display: inline-flex;
    flex: 0 0 auto;
    min-height: 34px;
    margin: 4px;
    border: 1px solid #647985 !important;
    background: #30434e !important;
    color: #f4f9fb !important;
    font-weight: 700;
  }
  .ssh-mobile-hosts:hover, .ssh-mobile-hosts:active {
    border-color: #9bc7c4 !important;
    background: #9bc7c4 !important;
    color: #102027 !important;
  }
  .ssh-mobile-hosts:focus-visible { outline: 2px solid #b9d9d7; outline-offset: 1px; }
  .ssh-mobile-more { display: inline-flex; }
  .ssh-desktop-action { display: none !important; }
  .ssh-status-text { display: none; }
  .ssh-terminal :deep(.xterm), .ssh-terminal :deep(.xterm-viewport), .ssh-terminal :deep(.xterm-screen) { touch-action: none; }
  .ssh-terminal-split.is-split .ssh-terminal-pane { position: absolute !important; top: 0 !important; left: 0 !important; width: 100% !important; height: 100% !important; }
  .ssh-terminal-split.is-split .ssh-terminal-pane:not(.focused) { visibility: hidden; pointer-events: none; }
  .ssh-pane-switch-split { display: none; }
  .ssh-workspace-body--split { grid-template-columns: minmax(0, 1fr); }
  .ssh-workspace-body--split .ssh-terminal-column { display: none !important; }
  .ssh-shared-command-panel:not(.is-mobile-visible) { display: none; }
  .ssh-terminal-divider { display: none !important; }
  .ssh-command-editor { grid-template-columns: minmax(0, 1fr) auto 64px; gap: 6px; }
}
</style>
