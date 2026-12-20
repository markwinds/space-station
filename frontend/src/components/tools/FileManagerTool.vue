<template>
  <section
    class="commander"
    :class="{ 'commander--sidebar-collapsed': sidebarCollapsed, 'commander--single-pane': singlePaneMode }"
  >
    <header class="commander-toolbar">
      <div class="toolbar-brand">
        <router-link class="toolbar-home-logo" to="/" aria-label="返回首页" title="返回首页">
          <img src="/pwa-icon-192.png" alt="Space Station" />
        </router-link>
        <button
          class="toolbar-sidebar-expand"
          type="button"
          aria-label="展开位置侧栏"
          title="展开位置侧栏"
          @click="openSidebar"
        >
          <SidebarToggleIcon collapsed />
          <span>位置</span>
        </button>
        <strong class="toolbar-brand-title">文件管理器</strong>
      </div>

      <div class="toolbar-commands">
        <button type="button" :disabled="busy" @click="openCreateFile">
          <n-icon size="18"><DocumentOutline /></n-icon><span>新建文件</span>
        </button>
        <button type="button" :disabled="busy" @click="openCreateFolder">
          <n-icon size="18"><FolderOutline /></n-icon><span>新建文件夹</span>
        </button>
        <button type="button" :disabled="busy" @click="chooseFiles">
          <n-icon size="18"><CloudUploadOutline /></n-icon><span>上传</span>
        </button>
        <span class="toolbar-separator" />
        <button type="button" :disabled="!canPreviewSelected" title="快速预览 (Space)" @click="openPreviewForSelected">
          <n-icon size="18"><ScanOutline /></n-icon><span>预览</span>
        </button>
        <button v-if="!singlePaneMode" type="button" :disabled="!canTransfer" @click="requestTransfer('copy')">
          <n-icon size="18"><CopyOutline /></n-icon><span>复制 {{ transferArrow }}</span>
        </button>
        <button v-if="!singlePaneMode" type="button" :disabled="!canTransfer" @click="requestTransfer('move')">
          <n-icon size="18"><SwapHorizontalOutline /></n-icon><span>移动 {{ transferArrow }}</span>
        </button>
        <button v-if="compareTargetPair" type="button" title="在文件对比中打开所选文件" @click="openCompareForPair">
          <n-icon size="18"><GitCompareOutline /></n-icon><span>对比</span>
        </button>
        <span class="toolbar-separator" />
        <button type="button" :disabled="activeSelection.length !== 1 || busy" title="重命名 (F2)" @click="openRename(activeSelection[0])">
          <n-icon size="18"><CreateOutline /></n-icon><span>重命名</span>
        </button>
        <button class="danger-command" type="button" :disabled="!activeSelection.length || busy" @click="removeSelected()">
          <n-icon size="18"><TrashOutline /></n-icon><span>{{ activeTab.trashSupported ? '废纸篓' : '删除' }}</span>
        </button>
      </div>

      <div class="toolbar-tail">
        <button
          v-if="!singlePaneMode"
          class="icon-only desktop-only"
          type="button"
          title="同步另一侧到当前路径"
          @click="syncOtherPane"
        >
          <n-icon size="18"><DuplicateOutline /></n-icon>
        </button>
        <button
          v-if="!singlePaneMode"
          class="icon-only desktop-only"
          type="button"
          title="交换左右面板"
          @click="swapPanes"
        >
          <n-icon size="18"><SwapHorizontalOutline /></n-icon>
        </button>
        <button
          class="icon-only desktop-only"
          type="button"
          :class="{ active: singlePaneMode }"
          :title="singlePaneMode ? '切换到双栏视图' : '切换到单栏视图'"
          @click="toggleSinglePane"
        >
          <n-icon size="18"><BrowsersOutline /></n-icon>
        </button>
        <button class="icon-only" type="button" :class="{ active: activeTab.showHidden }" title="显示隐藏文件" @click="activeTab.showHidden = !activeTab.showHidden">
          <n-icon size="19"><EyeOutline /></n-icon>
        </button>
        <button class="icon-only" type="button" title="收藏当前路径" @click="addFavorite">
          <n-icon size="19"><StarOutline /></n-icon>
        </button>
        <button type="button" class="ss-cmdp-trigger" title="快速搜索工具 (⌘K)" aria-label="快速搜索工具" @click="openCommandPalette">
          <n-icon size="14"><SearchOutline /></n-icon>
          <kbd>⌘K</kbd>
        </button>
      </div>
      <input ref="fileInput" class="native-file-input" type="file" multiple @change="handleFileInput" />
    </header>

    <div class="mobile-pane-switcher">
      <button v-for="slot in panes" :key="slot.id" type="button" :class="{ active: slot.id === activePaneId }" @click="activatePane(slot.id)">
        {{ slot.id === 'left' ? '左侧' : '右侧' }} · {{ shortPath(currentTab(slot).path) }}
      </button>
    </div>

    <main class="commander-main">
      <div v-if="showMobileSidebar" class="mobile-sidebar-backdrop" @click="showMobileSidebar = false" />
      <aside class="commander-sidebar" :class="{ 'mobile-open': showMobileSidebar }">
        <div v-if="showMobileSidebar" class="sidebar-mobile-brand">
          <router-link class="toolbar-home-logo" to="/" aria-label="返回首页" title="返回首页">
            <img src="/pwa-icon-192.png" alt="Space Station" />
          </router-link>
          <strong>文件管理器</strong>
          <button class="sidebar-mobile-close" type="button" aria-label="关闭侧栏" @click="showMobileSidebar = false">×</button>
        </div>
        <div class="sidebar-section">
          <div class="sidebar-heading">
            <h2>位置</h2>
            <button
              v-if="!showMobileSidebar"
              class="sidebar-desktop-collapse"
              type="button"
              aria-label="收起位置侧栏"
              title="收起位置侧栏"
              @click="collapseSidebar"
            >
              <SidebarToggleIcon />
            </button>
          </div>
          <button v-for="location in locations" :key="location.path" type="button" :class="{ active: activeTab.path === location.path }" @click="navigateFromSidebar(location.path)">
            <n-icon size="17"><component :is="location.icon" /></n-icon>
            <span>{{ location.label }}</span>
          </button>
        </div>

        <div v-if="volumes.length" class="sidebar-section">
          <div class="sidebar-heading"><h2>设备</h2></div>
          <button
            v-for="volume in volumes"
            :key="volume.path"
            type="button"
            :class="{ active: activeTab.path === volume.path || activeTab.path.startsWith(volume.path + '/') }"
            :title="`${volume.path}${volume.availableBytes ? ` · ${formatSize(volume.availableBytes)} 可用` : ''}`"
            @click="navigateFromSidebar(volume.path)"
          >
            <n-icon size="16"><ServerOutline /></n-icon>
            <span>{{ volume.label }}</span>
            <small v-if="volume.availableBytes" class="volume-free">{{ formatSize(volume.availableBytes) }}</small>
          </button>
        </div>

        <div class="sidebar-section sidebar-favorites">
          <div class="sidebar-heading"><h2>收藏</h2><button type="button" title="收藏当前路径" @click="addFavorite">＋</button></div>
          <p v-if="!favorites.length">点击上方星标收藏常用路径</p>
          <div v-for="favorite in favorites" :key="favorite" class="favorite-row">
            <button type="button" :class="{ active: activeTab.path === favorite }" :title="favorite" @click="navigateFromSidebar(favorite)">
              <n-icon size="16"><StarOutline /></n-icon><span>{{ shortPath(favorite) }}</span>
            </button>
            <button class="favorite-remove" type="button" title="移除收藏" @click="removeFavorite(favorite)">×</button>
          </div>
        </div>
        <div class="sidebar-shortcuts">
          <span>Space 预览 · Tab 切换面板</span>
          <span>F2 重命名 · ⌘↑ 上一级</span>
          <span>⌘C / ⌘V 复制 · ⌥⌘V 移动</span>
        </div>
      </aside>

      <div class="pane-deck">
        <section
          v-for="slot in visiblePanes"
          :key="slot.id"
          class="file-pane"
          :class="{ active: slot.id === activePaneId }"
          @mousedown="activatePane(slot.id)"
          @dragenter.prevent="handlePaneDragEnter($event, slot)"
          @dragover.prevent="handlePaneDragOver($event, slot)"
          @dragleave.prevent="handlePaneDragLeave($event, slot)"
          @drop.prevent="handlePaneDrop($event, slot)"
        >
          <div class="pane-tabbar">
            <div class="pane-tabs-scroll">
              <div
                v-for="tab in slot.tabs"
                :key="tab.id"
                class="pane-tab"
                :class="{ active: tab.id === slot.activeTabId }"
                :title="tab.path"
                @click.stop="selectTab(slot, tab.id)"
                @auxclick.middle.stop.prevent="closeTab(slot, tab.id)"
              >
                <n-icon size="13"><FolderOutline /></n-icon>
                <span>{{ shortPath(tab.path) }}</span>
                <small>{{ visibleItems(tab).length }}</small>
                <button
                  v-if="slot.tabs.length > 1"
                  type="button"
                  class="pane-tab-close"
                  aria-label="关闭标签页"
                  @click.stop="closeTab(slot, tab.id)"
                >
                  ×
                </button>
              </div>
            </div>
            <button type="button" class="pane-tab-add" title="新建标签页" aria-label="新建标签页" @click.stop="addTab(slot)">
              <n-icon size="14"><AddOutline /></n-icon>
            </button>
          </div>

          <div class="pane-pathbar">
            <div class="history-controls">
              <button type="button" :disabled="currentTab(slot).historyIndex <= 0" title="后退" @click.stop="goHistory(currentTab(slot), -1)"><n-icon><ChevronBackOutline /></n-icon></button>
              <button type="button" :disabled="currentTab(slot).historyIndex >= currentTab(slot).history.length - 1" title="前进" @click.stop="goHistory(currentTab(slot), 1)"><n-icon><ChevronForwardOutline /></n-icon></button>
              <button type="button" :disabled="currentTab(slot).path === currentTab(slot).rootPath" title="上一级" @click.stop="navigate(currentTab(slot), currentTab(slot).parentPath)"><n-icon><ArrowUpOutline /></n-icon></button>
            </div>
            <nav v-if="editingPathTabId !== currentTab(slot).id" class="pane-breadcrumbs" :title="currentTab(slot).path">
              <template v-for="(crumb, index) in currentTab(slot).breadcrumbs" :key="crumb.path">
                <span v-if="index">›</span>
                <button type="button" :disabled="crumb.path === currentTab(slot).path" @click.stop="navigate(currentTab(slot), crumb.path)">{{ crumb.label }}</button>
              </template>
            </nav>
            <input
              v-else
              :ref="(element) => setPathInput(currentTab(slot).id, element)"
              v-model="pathDraft"
              class="pane-path-input"
              @keydown.enter.stop="submitPath(currentTab(slot))"
              @keydown.escape.stop="editingPathTabId = ''"
              @blur="editingPathTabId = ''"
            />
            <button type="button" title="输入路径" @click.stop="beginEditPath(slot)"><n-icon><CreateOutline /></n-icon></button>
            <button type="button" :class="{ spinning: currentTab(slot).loading }" title="刷新" @click.stop="refresh(currentTab(slot))"><n-icon><RefreshOutline /></n-icon></button>
          </div>

          <div class="pane-filterbar">
            <n-icon size="15"><SearchOutline /></n-icon>
            <input v-model="currentTab(slot).query" :placeholder="`筛选 ${shortPath(currentTab(slot).path)}`" @mousedown.stop />
            <button v-if="currentTab(slot).query" type="button" @click.stop="currentTab(slot).query = ''">×</button>
          </div>

          <div class="pane-columns">
            <button type="button" @click.stop="toggleSort(currentTab(slot), 'name')">名称 <span>{{ sortMark(currentTab(slot), 'name') }}</span></button>
            <button type="button" @click.stop="toggleSort(currentTab(slot), 'size')">大小 <span>{{ sortMark(currentTab(slot), 'size') }}</span></button>
            <button type="button" @click.stop="toggleSort(currentTab(slot), 'modifiedAt')">修改日期 <span>{{ sortMark(currentTab(slot), 'modifiedAt') }}</span></button>
          </div>

          <div class="pane-content" @click.self="clearSelection(slot)">
            <div v-if="currentTab(slot).loading" class="pane-placeholder"><n-spin size="small" /><span>正在读取…</span></div>
            <div v-else-if="currentTab(slot).error" class="pane-placeholder error"><n-icon size="28"><AlertCircleOutline /></n-icon><strong>无法打开文件夹</strong><span>{{ currentTab(slot).error }}</span><button type="button" @click.stop="refresh(currentTab(slot))">重试</button></div>
            <div v-else-if="!visibleItems(currentTab(slot)).length" class="pane-placeholder"><n-icon size="34"><FolderOpenOutline /></n-icon><strong>{{ currentTab(slot).query ? '没有匹配项目' : '空文件夹' }}</strong><span>可将文件拖放到这里</span></div>
            <div v-else class="pane-rows">
              <article
                v-for="(item, index) in visibleItems(currentTab(slot))"
                :key="item.path"
                :data-row-path="item.path"
                class="file-row"
                :class="{
                  selected: currentTab(slot).selectedPaths.includes(item.path),
                  'drop-target-folder': dropHoverFolderPath === item.path,
                }"
                draggable="true"
                @dragstart="handleRowDragStart($event, slot, item, index)"
                @dragend="handleRowDragEnd"
                @dragover.prevent="handleFolderDragOver($event, item)"
                @dragleave="handleFolderDragLeave(item)"
                @drop.prevent.stop="handleFolderDrop($event, slot, item)"
                @pointerdown="lastRowPointerType = $event.pointerType"
                @click.stop="selectItem($event, slot, item, index)"
                @dblclick.stop="openItem(currentTab(slot), item)"
                @contextmenu.prevent.stop="openContextMenu($event, slot, item, index)"
              >
                <div class="file-name-cell">
                  <n-icon size="18" :class="['file-type-icon', iconClassFor(item)]"><component :is="iconFor(item)" /></n-icon>
                  <span>{{ item.name }}</span>
                </div>
                <span>{{ item.type === 'file' ? formatSize(item.size) : '—' }}</span>
                <span class="file-time-cell">{{ formatTime(item.modifiedAt) }}</span>
                <n-dropdown
                  trigger="click"
                  :options="rowActionOptions(slot, item)"
                  @select="handleRowAction(slot, item, index, $event)"
                >
                  <button type="button" class="file-row-more" aria-label="文件操作" @click.stop>···</button>
                </n-dropdown>
              </article>
            </div>
            <div v-if="slot.dragging && !dropHoverFolderPath" class="pane-drop-target">
              <n-icon size="34"><component :is="internalDrag ? (dragCopyMode ? CopyOutline : SwapHorizontalOutline) : CloudUploadOutline" /></n-icon>
              <strong v-if="internalDrag">
                {{ dragCopyMode ? '复制到' : '移动到' }} {{ shortPath(currentTab(slot).path) }}
              </strong>
              <strong v-else>上传到 {{ shortPath(currentTab(slot).path) }}</strong>
              <small v-if="internalDrag">{{ dragCopyMode ? '松开完成复制' : '按住 Option/Alt 可改为复制' }}</small>
            </div>
          </div>

          <footer class="pane-statusbar">
            <span>{{ selectionSummary(currentTab(slot)) }}</span>
            <span>{{ formatSize(currentTab(slot).availableBytes) }} 可用</span>
          </footer>
        </section>
      </div>
    </main>

    <aside v-if="uploads.length" class="activity-popover">
      <header><strong>活动</strong><button type="button" @click="clearFinishedUploads">清除</button></header>
      <div v-for="upload in uploads" :key="upload.id" class="activity-row">
        <div><span>{{ upload.name }}</span><small :class="{ error: upload.status === 'error' }">{{ uploadStatusText(upload) }}</small></div>
        <n-progress type="line" :percentage="uploadPercent(upload)" :status="upload.status === 'error' ? 'error' : upload.status === 'done' ? 'success' : 'default'" :show-indicator="false" :height="5" />
      </div>
    </aside>

    <div v-if="contextMenu.show" class="context-menu" :style="{ left: `${contextMenu.x}px`, top: `${contextMenu.y}px` }" @mousedown.stop>
      <template v-if="contextMenu.item?.type === 'directory'">
        <button type="button" @click="openContextItem">打开</button>
        <button type="button" @click="openContextItemInNewTab">在新标签页打开</button>
      </template>
      <template v-else-if="contextMenu.item">
        <button type="button" @click="previewContextItem">快速预览</button>
        <button type="button" @click="openSystemContextItem">用系统应用打开</button>
        <button type="button" @click="downloadContextItem">下载</button>
      </template>
      <button v-if="compareTargetPair" type="button" @click="compareContextItems">在文件对比中打开</button>
      <span />
      <template v-if="!singlePaneMode">
        <button type="button" @click="contextTransfer('copy')">复制到另一侧</button>
        <button type="button" @click="contextTransfer('move')">移动到另一侧</button>
        <span />
      </template>
      <button type="button" @click="compressContextItems">压缩为 ZIP</button>
      <template v-if="contextMenu.item && isArchiveItem(contextMenu.item)">
        <button type="button" @click="extractContextItem(true)">解压到同名文件夹</button>
        <button type="button" @click="extractContextItem(false)">解压到当前目录</button>
      </template>
      <span />
      <button type="button" @click="copyPathContextItem">复制路径</button>
      <button type="button" @click="revealContextItem">在访达中显示</button>
      <span />
      <button type="button" @click="renameContextItem">重命名</button>
      <button type="button" @click="deleteContextItem(false)">{{ contextTab().trashSupported ? '移到废纸篓' : '删除' }}</button>
      <button v-if="contextTab().trashSupported" class="danger" type="button" @click="deleteContextItem(true)">永久删除…</button>
    </div>

    <n-modal v-model:show="showNameDialog" preset="card" :title="nameDialogTitle" class="commander-dialog">
      <n-form-item label="名称"><n-input v-model:value="nameDraft" autofocus maxlength="255" @keyup.enter="submitNameDialog" /></n-form-item>
      <template #footer><div class="dialog-actions"><n-button @click="showNameDialog = false">取消</n-button><n-button type="primary" :loading="busy" @click="submitNameDialog">确定</n-button></div></template>
    </n-modal>

    <n-modal v-model:show="showConflictDialog" preset="card" title="目标位置存在同名项目" class="commander-dialog conflict-dialog">
      <p>请选择这次{{ pendingTransfer?.operation === 'move' ? '移动' : '复制' }}如何处理同名文件或文件夹。</p>
      <div class="conflict-actions">
        <button type="button" @click="performPendingTransfer('keepBoth')"><strong>两者都保留</strong><span>为传入项目自动添加“copy”后缀</span></button>
        <button type="button" @click="performPendingTransfer('skip')"><strong>跳过</strong><span>只处理不存在冲突的项目</span></button>
        <button class="danger" type="button" @click="performPendingTransfer('replace')"><strong>替换</strong><span>删除目标中的同名项目后继续</span></button>
      </div>
      <template #footer><div class="dialog-actions"><n-button @click="showConflictDialog = false">取消</n-button></div></template>
    </n-modal>

    <FilePreviewModal
      v-model:show="previewState.show"
      :item="previewItem"
      :can-prev="previewIndex > 0"
      :can-next="previewIndex >= 0 && previewIndex < previewableFiles.length - 1"
      @navigate="stepPreview"
      @saved="handlePreviewSaved"
      @download="download"
      @open-system="openWithSystem"
    />
  </section>
</template>

<script setup lang="ts">
import axios from "axios";
import {
  AddOutline, AlertCircleOutline, ArchiveOutline, ArrowUpOutline, BrowsersOutline,
  ChevronBackOutline, ChevronForwardOutline, CloudUploadOutline, CodeSlashOutline,
  CopyOutline, CreateOutline, DesktopOutline, DocumentOutline, DocumentsOutline,
  DocumentTextOutline, DownloadOutline, DuplicateOutline, EyeOutline, FolderOpenOutline,
  FolderOutline, GitCompareOutline, HomeOutline, ImageOutline, LinkOutline,
  MusicalNotesOutline, RefreshOutline, ScanOutline, SearchOutline, ServerOutline,
  StarOutline, SwapHorizontalOutline, TrashOutline, VideocamOutline,
} from "@vicons/ionicons5";
import { NButton, NDropdown, NFormItem, NIcon, NInput, NModal, NProgress, NSpin, useDialog, useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref } from "vue";
import { RouterLink, useRouter } from "vue-router";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import FilePreviewModal from "@/components/tools/files/FilePreviewModal.vue";
import { appLocale } from "@/i18n";
import { writeClipboard } from "@/utils/clipboard";
import { createClientId } from "@/utils/id";
import {
  compressLocalFiles, createLocalFile, createLocalFolder, deleteLocalFile, extractLocalArchive,
  listLocalFiles, localFileDownloadUrl, moveLocalFilesToTrash, openLocalFileWithSystem,
  renameLocalFile, revealLocalFile, transferLocalFiles, uploadLocalFile,
  type LocalFileBreadcrumb, type LocalFileConflictPolicy, type LocalFileItem, type LocalFileVolume,
} from "@/api";

type PaneId = "left" | "right";
type SortKey = "name" | "size" | "modifiedAt";
type TabState = {
  id: string;
  path: string;
  parentPath: string;
  homePath: string;
  rootPath: string;
  availableBytes: number;
  trashSupported: boolean;
  breadcrumbs: LocalFileBreadcrumb[];
  items: LocalFileItem[];
  selectedPaths: string[];
  selectionAnchor: number;
  history: string[];
  historyIndex: number;
  query: string;
  showHidden: boolean;
  sortKey: SortKey;
  sortDirection: "asc" | "desc";
  loading: boolean;
  error: string;
  requestSeq: number;
};
type PaneSlot = {
  id: PaneId;
  tabs: TabState[];
  activeTabId: string;
  dragging: boolean;
};
type UploadState = { id: string; name: string; loaded: number; total: number; status: "queued" | "uploading" | "done" | "error"; error: string };
type PendingTransfer = {
  sources: string[];
  sourcePaneId: PaneId;
  destinationPath: string;
  destinationPaneId: PaneId;
  operation: "copy" | "move";
};
type InternalDragState = {
  sourcePaneId: PaneId;
  sourceTabId: string;
  paths: string[];
  names: string[];
};

const fileSidebarCollapsedKey = "space-station:file-manager-sidebar-collapsed";
const singlePaneStorageKey = "space-station:file-manager-single-pane";
const lastPathsStorageKey = "space-station:file-manager-paths";

const router = useRouter();
const message = useMessage();
const dialog = useDialog();

const sidebarCollapsed = ref(localStorage.getItem(fileSidebarCollapsedKey) === "true");
const singlePaneMode = ref(localStorage.getItem(singlePaneStorageKey) === "true");
const showMobileSidebar = ref(false);

function collapseSidebar() {
  sidebarCollapsed.value = true;
  localStorage.setItem(fileSidebarCollapsedKey, "true");
}

function openSidebar() {
  if (window.matchMedia("(max-width: 720px)").matches) {
    showMobileSidebar.value = !showMobileSidebar.value;
    return;
  }
  sidebarCollapsed.value = false;
  localStorage.setItem(fileSidebarCollapsedKey, "false");
}

function toggleSinglePane() {
  singlePaneMode.value = !singlePaneMode.value;
  localStorage.setItem(singlePaneStorageKey, String(singlePaneMode.value));
}

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

function makeTab(): TabState {
  return {
    id: createClientId("tab"),
    path: "",
    parentPath: "",
    homePath: "",
    rootPath: "",
    availableBytes: 0,
    trashSupported: false,
    breadcrumbs: [],
    items: [],
    selectedPaths: [],
    selectionAnchor: -1,
    history: [],
    historyIndex: -1,
    query: "",
    showHidden: false,
    sortKey: "name",
    sortDirection: "asc",
    loading: false,
    error: "",
    requestSeq: 0,
  };
}

function makePaneSlot(id: PaneId): PaneSlot {
  const initial = makeTab();
  return { id, tabs: [initial], activeTabId: initial.id, dragging: false };
}

const panes = reactive<PaneSlot[]>([makePaneSlot("left"), makePaneSlot("right")]);
const activePaneId = ref<PaneId>("left");
const volumes = ref<LocalFileVolume[]>([]);
const busy = ref(false);
const fileInput = ref<HTMLInputElement | null>(null);
const pathInputs = new Map<string, HTMLInputElement>();
const editingPathTabId = ref("");
const pathDraft = ref("");
const favorites = ref<string[]>(loadFavorites());
const uploads = reactive<UploadState[]>([]);
const showNameDialog = ref(false);
const dialogMode = ref<"create-folder" | "create-file" | "rename">("create-folder");
const nameDraft = ref("");
const editingItem = ref<LocalFileItem | null>(null);
const showConflictDialog = ref(false);
const pendingTransfer = ref<PendingTransfer | null>(null);
const clipboard = ref<{ paths: string[]; names: string[]; sourcePaneId: PaneId } | null>(null);
const contextMenu = reactive<{ show: boolean; x: number; y: number; paneId: PaneId; item: LocalFileItem | null }>({
  show: false, x: 0, y: 0, paneId: "left", item: null,
});
const internalDrag = ref<InternalDragState | null>(null);
const dragCopyMode = ref(false);
const dropHoverFolderPath = ref("");
const previewState = reactive<{ show: boolean; path: string }>({ show: false, path: "" });
let lastRowPointerType = "mouse";

function currentTab(slot: PaneSlot): TabState {
  return slot.tabs.find((tab) => tab.id === slot.activeTabId) ?? slot.tabs[0];
}

const visiblePanes = computed(() => (singlePaneMode.value ? [activePaneSlot.value] : panes));
const activePaneSlot = computed(() => panes.find((slot) => slot.id === activePaneId.value) ?? panes[0]);
const inactivePaneSlot = computed(() => panes.find((slot) => slot.id !== activePaneId.value) ?? panes[1]);
const activeTab = computed(() => currentTab(activePaneSlot.value));
const inactiveTab = computed(() => currentTab(inactivePaneSlot.value));
const activeSelection = computed(() => selectedItems(activeTab.value));
const canTransfer = computed(() => Boolean(activeSelection.value.length && activeTab.value.path !== inactiveTab.value.path && !busy.value));
const canPreviewSelected = computed(() => activeSelection.value.length === 1 && activeSelection.value[0].type === "file");
const transferArrow = computed(() => (activePaneId.value === "left" ? "→" : "←"));

const nameDialogTitle = computed(() => {
  if (dialogMode.value === "create-folder") return "新建文件夹";
  if (dialogMode.value === "create-file") return "新建文件";
  return "重命名";
});

const compareTargetPair = computed<[LocalFileItem, LocalFileItem] | null>(() => {
  const activeFiles = activeSelection.value.filter((item) => item.type === "file");
  if (activeFiles.length === 2) return [activeFiles[0], activeFiles[1]];
  if (!singlePaneMode.value && activeFiles.length === 1) {
    const otherFiles = selectedItems(inactiveTab.value).filter((item) => item.type === "file");
    if (otherFiles.length === 1 && otherFiles[0].path !== activeFiles[0].path) {
      return activePaneId.value === "left" ? [activeFiles[0], otherFiles[0]] : [otherFiles[0], activeFiles[0]];
    }
  }
  return null;
});

const previewableFiles = computed(() => visibleItems(activeTab.value).filter((item) => item.type === "file"));
const previewIndex = computed(() => previewableFiles.value.findIndex((item) => item.path === previewState.path));
const previewItem = computed(() => (previewIndex.value >= 0 ? previewableFiles.value[previewIndex.value] : null));

const locations = computed(() => {
  const home = currentTab(panes[0]).homePath || currentTab(panes[1]).homePath;
  const root = currentTab(panes[0]).rootPath || currentTab(panes[1]).rootPath;
  const entries = [
    { label: "主目录", path: home, icon: HomeOutline },
    { label: "桌面", path: joinPath(home, "Desktop"), icon: DesktopOutline },
    { label: "文稿", path: joinPath(home, "Documents"), icon: DocumentsOutline },
    { label: "下载", path: joinPath(home, "Downloads"), icon: DownloadOutline },
    { label: "根目录", path: root, icon: FolderOpenOutline },
  ];
  return entries.filter((entry, index) => entry.path && entries.findIndex((candidate) => candidate.path === entry.path) === index);
});

function loadSavedPaths(): { left?: string; right?: string } {
  try {
    const raw = JSON.parse(localStorage.getItem(lastPathsStorageKey) ?? "{}");
    return raw && typeof raw === "object" ? raw : {};
  } catch {
    return {};
  }
}

function saveLastPaths() {
  try {
    localStorage.setItem(
      lastPathsStorageKey,
      JSON.stringify({
        left: currentTab(panes[0]).path,
        right: currentTab(panes[1]).path,
      }),
    );
  } catch {
    // ignore storage errors
  }
}

onMounted(async () => {
  window.addEventListener("mousedown", closeContextMenu);
  window.addEventListener("keydown", handleKeydown);
  const saved = loadSavedPaths();
  let leftLoaded = saved.left ? await navigate(currentTab(panes[0]), saved.left, false) : false;
  if (!leftLoaded) leftLoaded = await navigate(currentTab(panes[0]), "", false);
  const defaultRight = leftLoaded ? joinPath(currentTab(panes[0]).homePath, "Downloads") : "";
  let rightLoaded = saved.right ? await navigate(currentTab(panes[1]), saved.right, false) : false;
  if (!rightLoaded) await navigate(currentTab(panes[1]), defaultRight, false);
});

onBeforeUnmount(() => {
  window.removeEventListener("mousedown", closeContextMenu);
  window.removeEventListener("keydown", handleKeydown);
});

async function navigate(tab: TabState, path: string, pushHistory = true) {
  const seq = ++tab.requestSeq;
  tab.loading = true;
  tab.error = "";
  try {
    const result = await listLocalFiles(path);
    if (seq !== tab.requestSeq) return false;
    tab.path = result.path;
    tab.parentPath = result.parentPath;
    tab.homePath = result.homePath;
    tab.rootPath = result.rootPath;
    tab.availableBytes = result.availableBytes;
    tab.trashSupported = result.trashSupported;
    tab.breadcrumbs = result.breadcrumbs;
    tab.items = result.items;
    tab.selectedPaths = [];
    tab.selectionAnchor = -1;
    tab.query = "";
    if (Array.isArray(result.volumes)) volumes.value = result.volumes;
    if (pushHistory || tab.historyIndex < 0) {
      const nextHistory = tab.history.slice(0, tab.historyIndex + 1);
      if (nextHistory[nextHistory.length - 1] !== result.path) nextHistory.push(result.path);
      tab.history = nextHistory;
      tab.historyIndex = nextHistory.length - 1;
    }
    saveLastPaths();
    return true;
  } catch (error) {
    if (seq === tab.requestSeq) tab.error = errorText(error, "读取文件夹失败");
    return false;
  } finally {
    if (seq === tab.requestSeq) tab.loading = false;
  }
}

async function goHistory(tab: TabState, offset: number) {
  const index = tab.historyIndex + offset;
  if (index < 0 || index >= tab.history.length) return;
  if (await navigate(tab, tab.history[index], false)) tab.historyIndex = index;
}

function refresh(tab: TabState) {
  return navigate(tab, tab.path, false);
}

async function refreshMatchingPanes(dirPaths: string[]) {
  const targets = new Set(dirPaths.filter(Boolean));
  const tasks: Array<Promise<unknown>> = [];
  for (const slot of panes) {
    for (const tab of slot.tabs) {
      if (targets.has(tab.path)) tasks.push(refresh(tab));
    }
  }
  await Promise.all(tasks);
}

function activatePane(id: PaneId) {
  activePaneId.value = id;
}

function selectTab(slot: PaneSlot, tabId: string) {
  activatePane(slot.id);
  slot.activeTabId = tabId;
  saveLastPaths();
}

async function addTab(slot: PaneSlot, targetPath?: string) {
  activatePane(slot.id);
  const path = targetPath ?? currentTab(slot).path;
  const created = makeTab();
  created.showHidden = currentTab(slot).showHidden;
  slot.tabs.push(created);
  slot.activeTabId = created.id;
  await navigate(created, path, true);
}

function closeTab(slot: PaneSlot, tabId: string) {
  if (slot.tabs.length <= 1) return;
  const idx = slot.tabs.findIndex((tab) => tab.id === tabId);
  if (idx < 0) return;
  slot.tabs.splice(idx, 1);
  if (slot.activeTabId === tabId) {
    const next = slot.tabs[Math.min(idx, slot.tabs.length - 1)];
    slot.activeTabId = next.id;
    saveLastPaths();
  }
}

function syncOtherPane() {
  if (singlePaneMode.value || !activeTab.value.path) return;
  void navigate(inactiveTab.value, activeTab.value.path, true);
}

function swapPanes() {
  if (singlePaneMode.value) return;
  const leftTabs = panes[0].tabs;
  const leftActive = panes[0].activeTabId;
  panes[0].tabs = panes[1].tabs;
  panes[0].activeTabId = panes[1].activeTabId;
  panes[1].tabs = leftTabs;
  panes[1].activeTabId = leftActive;
  activePaneId.value = activePaneId.value === "left" ? "right" : "left";
  saveLastPaths();
}

function clearSelection(slot: PaneSlot) {
  const tab = currentTab(slot);
  tab.selectedPaths = [];
  tab.selectionAnchor = -1;
  activatePane(slot.id);
}

function visibleItems(tab: TabState) {
  const needle = tab.query.trim().toLocaleLowerCase();
  return tab.items
    .filter((item) => (tab.showHidden || !item.hidden) && (!needle || item.name.toLocaleLowerCase().includes(needle)))
    .slice()
    .sort((left, right) => {
      const leftFolder = left.type === "directory";
      const rightFolder = right.type === "directory";
      if (leftFolder !== rightFolder) return leftFolder ? -1 : 1;
      const comparison = tab.sortKey === "name"
        ? left.name.localeCompare(right.name, undefined, { numeric: true, sensitivity: "base" })
        : left[tab.sortKey] - right[tab.sortKey];
      return tab.sortDirection === "asc" ? comparison : -comparison;
    });
}

function selectItem(event: MouseEvent, slot: PaneSlot, item: LocalFileItem, index: number) {
  activatePane(slot.id);
  const tab = currentTab(slot);
  if (event.shiftKey && tab.selectionAnchor >= 0) {
    const entries = visibleItems(tab);
    const start = Math.min(tab.selectionAnchor, index);
    const end = Math.max(tab.selectionAnchor, index);
    tab.selectedPaths = entries.slice(start, end + 1).map((entry) => entry.path);
  } else if (event.metaKey || event.ctrlKey) {
    tab.selectedPaths = tab.selectedPaths.includes(item.path)
      ? tab.selectedPaths.filter((path) => path !== item.path)
      : [...tab.selectedPaths, item.path];
    tab.selectionAnchor = index;
  } else {
    tab.selectedPaths = [item.path];
    tab.selectionAnchor = index;
    const isTouchOrMobile = lastRowPointerType === "touch" || window.matchMedia("(max-width: 720px)").matches;
    if (isTouchOrMobile) {
      openItem(tab, item);
    }
  }
}

function selectedItems(tab: TabState) {
  return tab.items.filter((item) => tab.selectedPaths.includes(item.path));
}

function openItem(tab: TabState, item: LocalFileItem) {
  if (item.type === "directory") {
    void navigate(tab, item.path);
  } else if (item.type === "file") {
    openPreview(item);
  }
}

function openPreview(item: LocalFileItem) {
  if (item.type !== "file") return;
  previewState.path = item.path;
  previewState.show = true;
}

function openPreviewForSelected() {
  if (!canPreviewSelected.value) return;
  openPreview(activeSelection.value[0]);
}

function stepPreview(offset: -1 | 1) {
  const nextIndex = previewIndex.value + offset;
  if (nextIndex < 0 || nextIndex >= previewableFiles.value.length) return;
  const target = previewableFiles.value[nextIndex];
  previewState.path = target.path;
  activeTab.value.selectedPaths = [target.path];
}

function handlePreviewSaved(payload: { path: string; size: number; modifiedAt: number }) {
  for (const slot of panes) {
    for (const tab of slot.tabs) {
      const found = tab.items.find((item) => item.path === payload.path);
      if (found) {
        found.size = payload.size;
        found.modifiedAt = payload.modifiedAt;
      }
    }
  }
}

function openCompareForPair() {
  const pair = compareTargetPair.value;
  if (!pair) return;
  void router.push({
    name: "file-compare",
    query: { left: pair[0].path, right: pair[1].path },
  });
}

function toggleSort(tab: TabState, key: SortKey) {
  if (tab.sortKey === key) tab.sortDirection = tab.sortDirection === "asc" ? "desc" : "asc";
  else {
    tab.sortKey = key;
    tab.sortDirection = "asc";
  }
}

function sortMark(tab: TabState, key: SortKey) {
  return tab.sortKey === key ? (tab.sortDirection === "asc" ? "↑" : "↓") : "";
}

function beginEditPath(slot: PaneSlot) {
  activatePane(slot.id);
  const tab = currentTab(slot);
  pathDraft.value = tab.path;
  editingPathTabId.value = tab.id;
  void nextTick(() => {
    const input = pathInputs.get(tab.id);
    input?.focus();
    input?.select();
  });
}

function setPathInput(id: string, element: unknown) {
  if (element instanceof HTMLInputElement) pathInputs.set(id, element);
  else pathInputs.delete(id);
}

function submitPath(tab: TabState) {
  const path = pathDraft.value.trim();
  editingPathTabId.value = "";
  if (path) void navigate(tab, path);
}

function openCreateFolder() {
  dialogMode.value = "create-folder";
  editingItem.value = null;
  nameDraft.value = "";
  showNameDialog.value = true;
}

function openCreateFile() {
  dialogMode.value = "create-file";
  editingItem.value = null;
  nameDraft.value = "";
  showNameDialog.value = true;
}

function openRename(item?: LocalFileItem) {
  if (!item) return;
  dialogMode.value = "rename";
  editingItem.value = item;
  nameDraft.value = item.name;
  showNameDialog.value = true;
}

async function submitNameDialog() {
  const name = nameDraft.value.trim();
  if (!validName(name)) {
    message.warning("请输入不包含 / 或 \\ 的有效名称");
    return;
  }
  busy.value = true;
  try {
    if (dialogMode.value === "create-folder") {
      await createLocalFolder(activeTab.value.path, name);
    } else if (dialogMode.value === "create-file") {
      await createLocalFile(activeTab.value.path, name);
    } else if (editingItem.value) {
      await renameLocalFile(editingItem.value.path, name);
    }
    showNameDialog.value = false;
    await refreshMatchingPanes([activeTab.value.path]);
  } catch (error) {
    message.error(errorText(error, "操作失败"));
  } finally {
    busy.value = false;
  }
}

function requestTransfer(operation: "copy" | "move", paths = activeTab.value.selectedPaths, sourcePaneId = activePaneId.value) {
  const destinationSlot = panes.find((slot) => slot.id !== sourcePaneId) ?? inactivePaneSlot.value;
  const destinationTab = currentTab(destinationSlot);
  requestTransferToDestination(operation, paths, sourcePaneId, destinationTab.path, destinationSlot.id, destinationTab.items);
}

function requestTransferToDestination(
  operation: "copy" | "move",
  paths: string[],
  sourcePaneId: PaneId,
  destinationPath: string,
  destinationPaneId: PaneId,
  destinationItems?: LocalFileItem[],
) {
  const sourceSlot = panes.find((slot) => slot.id === sourcePaneId) ?? activePaneSlot.value;
  const sourceTab = currentTab(sourceSlot);
  if (!paths.length || !destinationPath) return;
  if (operation === "move" && paths.every((p) => parentDirOf(p) === destinationPath)) return;
  const names = sourceTab.items.filter((item) => paths.includes(item.path)).map((item) => item.name);
  const conflict = destinationItems ? destinationItems.some((item) => names.includes(item.name)) : false;
  pendingTransfer.value = {
    sources: [...paths],
    sourcePaneId,
    destinationPath,
    destinationPaneId,
    operation,
  };
  if (conflict) showConflictDialog.value = true;
  else void performPendingTransfer("error");
}

async function performPendingTransfer(policy: LocalFileConflictPolicy) {
  const pending = pendingTransfer.value;
  if (!pending) return;
  showConflictDialog.value = false;
  busy.value = true;
  const sourceSlot = panes.find((slot) => slot.id === pending.sourcePaneId) ?? activePaneSlot.value;
  const sourceDir = currentTab(sourceSlot).path;
  try {
    const result = await transferLocalFiles(pending.sources, pending.destinationPath, pending.operation, policy);
    message.success(`${pending.operation === "move" ? "移动" : "复制"}完成：${result.completed} 项${result.skipped ? `，跳过 ${result.skipped} 项` : ""}`);
    if (pending.operation === "move") clipboard.value = null;
    currentTab(sourceSlot).selectedPaths = [];
    await refreshMatchingPanes([sourceDir, pending.destinationPath]);
  } catch (error) {
    const text = errorText(error, "文件操作失败");
    if (policy === "error" && text.includes("同名")) {
      showConflictDialog.value = true;
      return;
    }
    message.error(text);
  } finally {
    busy.value = false;
    if (!showConflictDialog.value) pendingTransfer.value = null;
  }
}

function confirmAction(title: string, content: string, positiveText = "确定") {
  return new Promise<boolean>((resolve) => {
    dialog.warning({
      title,
      content,
      positiveText,
      negativeText: "取消",
      onPositiveClick: () => resolve(true),
      onNegativeClick: () => resolve(false),
      onClose: () => resolve(false),
      onMaskClick: () => resolve(false),
    });
  });
}

function navigateFromSidebar(path: string) {
  showMobileSidebar.value = false;
  void navigate(activeTab.value, path);
}

function isArchiveItem(item: LocalFileItem) {
  if (item.type !== "file") return false;
  const lower = item.name.toLowerCase();
  return lower.endsWith(".zip") || lower.endsWith(".tar") || lower.endsWith(".tar.gz") ||
    lower.endsWith(".tgz") || lower.endsWith(".tar.bz2") || lower.endsWith(".tar.xz");
}

function rowActionOptions(slot: PaneSlot, item: LocalFileItem) {
  const tab = currentTab(slot);
  const options: Array<{ label: string; key: string }> = item.type === "directory"
    ? [
        { label: "打开", key: "open" },
        { label: "在新标签页打开", key: "open-tab" },
      ]
    : [
        { label: "快速预览", key: "preview" },
        { label: "用系统应用打开", key: "open-system" },
        { label: "下载", key: "download" },
      ];
  if (!singlePaneMode.value) {
    options.push({ label: "复制到另一侧", key: "copy" });
    options.push({ label: "移动到另一侧", key: "move" });
  }
  options.push({ label: "压缩为 ZIP", key: "compress" });
  if (isArchiveItem(item)) {
    options.push({ label: "解压到同名文件夹", key: "extract-sub" });
    options.push({ label: "解压到当前目录", key: "extract-here" });
  }
  options.push({ label: "复制路径", key: "copy-path" });
  options.push({ label: "在访达中显示", key: "reveal" });
  options.push({ label: "重命名", key: "rename" });
  options.push({ label: tab.trashSupported ? "移到废纸篓" : "删除", key: "delete" });
  if (tab.trashSupported) options.push({ label: "永久删除…", key: "permanent-delete" });
  return options;
}

function handleRowAction(slot: PaneSlot, item: LocalFileItem, index: number, key: string | number) {
  activatePane(slot.id);
  const tab = currentTab(slot);
  if (!tab.selectedPaths.includes(item.path)) {
    tab.selectedPaths = [item.path];
    tab.selectionAnchor = index;
  }
  if (key === "open") openItem(tab, item);
  else if (key === "open-tab") void addTab(slot, item.path);
  else if (key === "preview") openPreview(item);
  else if (key === "open-system") void openWithSystem(item);
  else if (key === "download") download(item);
  else if (key === "copy") requestTransfer("copy", tab.selectedPaths, slot.id);
  else if (key === "move") requestTransfer("move", tab.selectedPaths, slot.id);
  else if (key === "compress") void compressPaths(tab, tab.selectedPaths);
  else if (key === "extract-sub") void extractArchive(tab, item, true);
  else if (key === "extract-here") void extractArchive(tab, item, false);
  else if (key === "copy-path") void copyPath(item.path);
  else if (key === "reveal") void revealItem(item.path);
  else if (key === "rename") openRename(item);
  else if (key === "delete") void removeSelected(false);
  else if (key === "permanent-delete") void removeSelected(true);
}

async function compressPaths(tab: TabState, paths: string[]) {
  if (!paths.length || busy.value) return;
  busy.value = true;
  try {
    const res = await compressLocalFiles(paths);
    message.success(`已创建压缩包 ${res.name}`);
    await refreshMatchingPanes([tab.path]);
    tab.selectedPaths = [res.path];
  } catch (error) {
    message.error(errorText(error, "压缩失败"));
  } finally {
    busy.value = false;
  }
}

async function extractArchive(tab: TabState, item: LocalFileItem, toSubfolder: boolean) {
  if (busy.value) return;
  busy.value = true;
  try {
    const res = await extractLocalArchive(item.path, toSubfolder);
    message.success(toSubfolder ? `已解压到 ${res.name}` : "已解压到当前目录");
    await refreshMatchingPanes([tab.path]);
  } catch (error) {
    message.error(errorText(error, "解压失败"));
  } finally {
    busy.value = false;
  }
}

async function copyPath(path: string) {
  if (await writeClipboard(path)) {
    message.success("已复制路径");
  } else {
    message.error("无法写入剪贴板");
  }
}

async function revealItem(path: string) {
  try {
    await revealLocalFile(path);
  } catch (error) {
    message.error(errorText(error, "无法打开系统文件管理器"));
  }
}

async function openWithSystem(item: LocalFileItem) {
  try {
    await openLocalFileWithSystem(item.path);
  } catch (error) {
    message.error(errorText(error, "无法使用系统应用打开"));
  }
}

async function removeSelected(permanent = false) {
  const tab = activeTab.value;
  const selected = selectedItems(tab);
  if (!selected.length) return;
  if (permanent || !tab.trashSupported) {
    const names = selected.slice(0, 3).map((item) => item.name).join("、");
    const confirmed = await confirmAction(
      "确认永久删除",
      `永久删除 ${selected.length} 个项目（${names}${selected.length > 3 ? "…" : ""}）？文件夹内的内容也会被删除，此操作无法撤销。`,
      "永久删除",
    );
    if (!confirmed) return;
  }
  busy.value = true;
  try {
    if (!permanent && tab.trashSupported) await moveLocalFilesToTrash(selected.map((item) => item.path));
    else for (const item of selected) await deleteLocalFile(item.path);
    message.success(!permanent && tab.trashSupported ? `已将 ${selected.length} 项移到废纸篓` : `已删除 ${selected.length} 项`);
    await refreshMatchingPanes([tab.path]);
  } catch (error) {
    message.error(errorText(error, "删除失败"));
    await refreshMatchingPanes([tab.path]);
  } finally {
    busy.value = false;
  }
}

function chooseFiles() {
  fileInput.value?.click();
}

function handleFileInput(event: Event) {
  const input = event.target as HTMLInputElement;
  if (input.files?.length) void uploadFiles(activeTab.value, Array.from(input.files));
  input.value = "";
}

function handleRowDragStart(event: DragEvent, slot: PaneSlot, item: LocalFileItem, index: number) {
  const tab = currentTab(slot);
  if (!tab.selectedPaths.includes(item.path)) {
    tab.selectedPaths = [item.path];
    tab.selectionAnchor = index;
  }
  const names = selectedItems(tab).map((entry) => entry.name);
  internalDrag.value = {
    sourcePaneId: slot.id,
    sourceTabId: tab.id,
    paths: [...tab.selectedPaths],
    names,
  };
  dragCopyMode.value = event.altKey;
  if (event.dataTransfer) {
    event.dataTransfer.effectAllowed = "copyMove";
    event.dataTransfer.setData("application/x-space-station-files", JSON.stringify(tab.selectedPaths));
    event.dataTransfer.setData("text/plain", names.join("\n"));
  }
}

function handleRowDragEnd() {
  internalDrag.value = null;
  dragCopyMode.value = false;
  dropHoverFolderPath.value = "";
  panes.forEach((slot) => { slot.dragging = false; });
}

function handlePaneDragEnter(event: DragEvent, slot: PaneSlot) {
  if (internalDrag.value) {
    if (internalDrag.value.sourcePaneId === slot.id && !dropHoverFolderPath.value) return;
    dragCopyMode.value = event.altKey;
    slot.dragging = true;
    return;
  }
  activatePane(slot.id);
  slot.dragging = true;
}

function handlePaneDragOver(event: DragEvent, slot: PaneSlot) {
  if (internalDrag.value) {
    dragCopyMode.value = event.altKey;
    if (event.dataTransfer) event.dataTransfer.dropEffect = event.altKey ? "copy" : "move";
    if (internalDrag.value.sourcePaneId !== slot.id) slot.dragging = true;
    return;
  }
  slot.dragging = true;
}

function handlePaneDragLeave(event: DragEvent, slot: PaneSlot) {
  const related = event.relatedTarget as Node | null;
  if (!related || !(event.currentTarget as HTMLElement).contains(related)) {
    slot.dragging = false;
    dropHoverFolderPath.value = "";
  }
}

function handleFolderDragOver(event: DragEvent, item: LocalFileItem) {
  if (item.type !== "directory") return;
  if (internalDrag.value && internalDrag.value.paths.includes(item.path)) return;
  dragCopyMode.value = event.altKey;
  dropHoverFolderPath.value = item.path;
}

function handleFolderDragLeave(item: LocalFileItem) {
  if (dropHoverFolderPath.value === item.path) dropHoverFolderPath.value = "";
}

function handleFolderDrop(event: DragEvent, slot: PaneSlot, item: LocalFileItem) {
  if (item.type !== "directory") {
    handlePaneDrop(event, slot);
    return;
  }
  const drag = internalDrag.value;
  slot.dragging = false;
  dropHoverFolderPath.value = "";
  if (drag) {
    internalDrag.value = null;
    if (drag.paths.includes(item.path)) return;
    const operation: "copy" | "move" = event.altKey ? "copy" : "move";
    requestTransferToDestination(operation, drag.paths, drag.sourcePaneId, item.path, slot.id);
    return;
  }
  const files = Array.from(event.dataTransfer?.files ?? []);
  if (files.length) void uploadFilesToDirectory(currentTab(slot), item.path, files);
}

function handlePaneDrop(event: DragEvent, slot: PaneSlot) {
  slot.dragging = false;
  dropHoverFolderPath.value = "";
  const drag = internalDrag.value;
  if (drag) {
    internalDrag.value = null;
    const targetTab = currentTab(slot);
    if (drag.sourcePaneId === slot.id) return;
    const operation: "copy" | "move" = event.altKey ? "copy" : "move";
    requestTransferToDestination(operation, drag.paths, drag.sourcePaneId, targetTab.path, slot.id, targetTab.items);
    return;
  }
  const files = Array.from(event.dataTransfer?.files ?? []);
  if (files.length) void uploadFiles(currentTab(slot), files);
}

async function uploadFiles(tab: TabState, files: File[]) {
  const collisions = files.filter((file) => tab.items.some((item) => item.name === file.name));
  if (collisions.length) {
    const confirmed = await confirmAction("覆盖同名文件", `${collisions.length} 个同名项目已存在，继续将覆盖同名文件。`, "覆盖上传");
    if (!confirmed) return;
  }
  await uploadFilesToDirectory(tab, tab.path, files);
}

async function uploadFilesToDirectory(tab: TabState, target: string, files: File[]) {
  const jobs = files.map((file) => {
    const state: UploadState = { id: createClientId("upload"), name: file.name, loaded: 0, total: file.size, status: "queued", error: "" };
    uploads.push(state);
    return { file, state };
  });
  let next = 0;
  const workers = Array.from({ length: Math.min(2, jobs.length) }, async () => {
    while (next < jobs.length) {
      const job = jobs[next++];
      job.state.status = "uploading";
      try {
        await uploadLocalFile(target, job.file, (loaded) => { job.state.loaded = loaded; });
        job.state.loaded = job.file.size;
        job.state.status = "done";
      } catch (error) {
        job.state.status = "error";
        job.state.error = errorText(error, "上传失败");
      }
    }
  });
  await Promise.all(workers);
  await refreshMatchingPanes([target, tab.path]);
  const failures = jobs.filter((job) => job.state.status === "error").length;
  failures ? message.error(`${failures} 个文件上传失败`) : message.success(`已上传 ${jobs.length} 个文件`);
}

function openContextMenu(event: MouseEvent, slot: PaneSlot, item: LocalFileItem, index: number) {
  const tab = currentTab(slot);
  if (!tab.selectedPaths.includes(item.path)) selectItem(event, slot, item, index);
  contextMenu.show = true;
  contextMenu.x = Math.max(8, Math.min(event.clientX, window.innerWidth - 205));
  contextMenu.y = Math.max(8, Math.min(event.clientY, window.innerHeight - 360));
  contextMenu.paneId = slot.id;
  contextMenu.item = item;
}

function closeContextMenu() {
  contextMenu.show = false;
}

function contextSlot() {
  return panes.find((slot) => slot.id === contextMenu.paneId) ?? activePaneSlot.value;
}

function contextTab() {
  return currentTab(contextSlot());
}

function openContextItem() {
  const item = contextMenu.item;
  if (item) openItem(contextTab(), item);
  closeContextMenu();
}

function openContextItemInNewTab() {
  const item = contextMenu.item;
  const slot = contextSlot();
  closeContextMenu();
  if (item && item.type === "directory") void addTab(slot, item.path);
}

function previewContextItem() {
  const item = contextMenu.item;
  closeContextMenu();
  if (item) openPreview(item);
}

function openSystemContextItem() {
  const item = contextMenu.item;
  closeContextMenu();
  if (item) void openWithSystem(item);
}

function downloadContextItem() {
  if (contextMenu.item) download(contextMenu.item);
  closeContextMenu();
}

function compareContextItems() {
  closeContextMenu();
  openCompareForPair();
}

function contextTransfer(operation: "copy" | "move") {
  const slot = contextSlot();
  requestTransfer(operation, currentTab(slot).selectedPaths, slot.id);
  closeContextMenu();
}

function compressContextItems() {
  const tab = contextTab();
  const paths = [...tab.selectedPaths];
  closeContextMenu();
  void compressPaths(tab, paths);
}

function extractContextItem(toSubfolder: boolean) {
  const tab = contextTab();
  const item = contextMenu.item;
  closeContextMenu();
  if (item) void extractArchive(tab, item, toSubfolder);
}

function copyPathContextItem() {
  const item = contextMenu.item;
  closeContextMenu();
  if (item) void copyPath(item.path);
}

function revealContextItem() {
  const item = contextMenu.item;
  closeContextMenu();
  if (item) void revealItem(item.path);
}

function renameContextItem() {
  const item = contextMenu.item;
  closeContextMenu();
  openRename(item ?? undefined);
}

function deleteContextItem(permanent: boolean) {
  activatePane(contextSlot().id);
  closeContextMenu();
  void removeSelected(permanent);
}

function scrollSelectedRowIntoView(path: string) {
  void nextTick(() => {
    const escaped = CSS.escape(path);
    const el = document.querySelector(`.file-pane.active [data-row-path="${escaped}"]`);
    el?.scrollIntoView({ block: "nearest" });
  });
}

function handleKeydown(event: KeyboardEvent) {
  if (previewState.show || showNameDialog.value || showConflictDialog.value) return;
  if (document.querySelector(".n-modal-mask, .n-dialog, .cmdp-backdrop, .cmdp-modal")) return;
  const target = event.target as HTMLElement | null;
  if (
    target &&
    (target instanceof HTMLInputElement ||
      target instanceof HTMLTextAreaElement ||
      target instanceof HTMLSelectElement ||
      target.isContentEditable)
  ) {
    return;
  }
  const tab = activeTab.value;
  const entries = visibleItems(tab);
  const current = tab.selectedPaths.length === 1 ? entries.findIndex((item) => item.path === tab.selectedPaths[0]) : -1;

  if (event.key === "Tab" && !singlePaneMode.value) {
    event.preventDefault();
    activatePane(activePaneId.value === "left" ? "right" : "left");
    return;
  }
  if (
    event.key === " " &&
    activeSelection.value.length === 1 &&
    activeSelection.value[0].type === "file" &&
    !(target && target.closest("button, a"))
  ) {
    event.preventDefault();
    openPreview(activeSelection.value[0]);
    return;
  }
  if (event.key === "F2" && activeSelection.value.length === 1 && !busy.value) {
    event.preventDefault();
    openRename(activeSelection.value[0]);
    return;
  }
  if (event.key === "Backspace" && !event.metaKey && !event.ctrlKey && !event.altKey) {
    if (tab.path && tab.path !== tab.rootPath) {
      event.preventDefault();
      void navigate(tab, tab.parentPath);
    }
    return;
  }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === "a") {
    event.preventDefault();
    tab.selectedPaths = entries.map((item) => item.path);
    return;
  }
  if ((event.metaKey || event.ctrlKey) && event.key === "ArrowUp") {
    event.preventDefault();
    void navigate(tab, tab.parentPath);
    return;
  }
  if ((event.metaKey || event.ctrlKey) && (event.key === "ArrowDown" || event.key === "Enter")) {
    event.preventDefault();
    if (activeSelection.value.length === 1) openItem(tab, activeSelection.value[0]);
    return;
  }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === "c") {
    if (tab.selectedPaths.length) {
      const names = selectedItems(tab).map((item) => item.name);
      clipboard.value = { paths: [...tab.selectedPaths], names, sourcePaneId: activePaneId.value };
      message.info(`已复制 ${names.length} 项，按 ⌘V 粘贴`);
    }
    return;
  }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === "v") {
    event.preventDefault();
    if (busy.value) return;
    if (clipboard.value) {
      const operation: "copy" | "move" = event.altKey ? "move" : "copy";
      const paths = [...clipboard.value.paths];
      const names = clipboard.value.names;
      pendingTransfer.value = {
        sources: paths,
        sourcePaneId: clipboard.value.sourcePaneId,
        destinationPath: tab.path,
        destinationPaneId: activePaneId.value,
        operation,
      };
      if (tab.items.some((item) => names.includes(item.name))) showConflictDialog.value = true;
      else void performPendingTransfer("error");
    }
    return;
  }
  if ((event.metaKey || event.ctrlKey) && event.key === "Backspace") {
    event.preventDefault();
    if (busy.value) return;
    void removeSelected(event.altKey);
    return;
  }
  if (event.key === "Enter" && activeSelection.value.length === 1) {
    event.preventDefault();
    openItem(tab, activeSelection.value[0]);
    return;
  }
  if ((event.key === "ArrowDown" || event.key === "ArrowUp") && entries.length) {
    event.preventDefault();
    const next = current < 0 ? 0 : Math.max(0, Math.min(entries.length - 1, current + (event.key === "ArrowDown" ? 1 : -1)));
    tab.selectedPaths = [entries[next].path];
    tab.selectionAnchor = next;
    scrollSelectedRowIntoView(entries[next].path);
  }
}

function download(item: LocalFileItem) {
  const anchor = document.createElement("a");
  anchor.href = localFileDownloadUrl(item.path);
  anchor.download = item.name;
  document.body.appendChild(anchor);
  anchor.click();
  anchor.remove();
}

function addFavorite() {
  const path = activeTab.value.path;
  if (!path || favorites.value.includes(path)) {
    if (path) message.info("该路径已在收藏中");
    return;
  }
  favorites.value.push(path);
  saveFavorites();
}

function removeFavorite(path: string) {
  favorites.value = favorites.value.filter((favorite) => favorite !== path);
  saveFavorites();
}

function loadFavorites(): string[] {
  try {
    const value = JSON.parse(localStorage.getItem("space-station:file-favorites") ?? "[]");
    return Array.isArray(value) ? value.filter((item): item is string => typeof item === "string") : [];
  } catch {
    return [];
  }
}

function saveFavorites() {
  localStorage.setItem("space-station:file-favorites", JSON.stringify(favorites.value));
}

function selectionSummary(tab: TabState) {
  const selected = selectedItems(tab);
  if (!selected.length) return `${visibleItems(tab).length} 项`;
  const size = selected.reduce((sum, item) => sum + (item.type === "file" ? item.size : 0), 0);
  return `已选择 ${selected.length} 项${size ? ` · ${formatSize(size)}` : ""}`;
}

const IMAGE_EXTS = new Set(["png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "ico", "avif"]);
const VIDEO_EXTS = new Set(["mp4", "webm", "mov", "m4v", "mkv", "avi", "ogv"]);
const AUDIO_EXTS = new Set(["mp3", "wav", "ogg", "m4a", "flac", "aac"]);
const ARCHIVE_EXTS = new Set(["zip", "tar", "gz", "tgz", "bz2", "xz", "7z", "rar", "dmg"]);
const CODE_EXTS = new Set([
  "ts", "tsx", "js", "jsx", "mjs", "cjs", "vue", "cpp", "cc", "cxx", "hpp", "h", "c",
  "py", "go", "rs", "java", "kt", "swift", "rb", "php", "json", "yaml", "yml", "toml",
  "xml", "html", "css", "scss", "less", "sh", "zsh", "bash", "sql", "cmake", "dockerfile",
]);
const DOC_EXTS = new Set(["md", "markdown", "txt", "log", "pdf", "csv", "rtf", "doc", "docx", "xls", "xlsx", "ppt", "pptx"]);

function fileExt(name: string) {
  const dot = name.lastIndexOf(".");
  return dot > 0 ? name.slice(dot + 1).toLowerCase() : "";
}

function iconFor(item: LocalFileItem) {
  if (item.type === "directory") return FolderOutline;
  if (item.type === "symlink") return LinkOutline;
  const ext = fileExt(item.name);
  if (IMAGE_EXTS.has(ext)) return ImageOutline;
  if (VIDEO_EXTS.has(ext)) return VideocamOutline;
  if (AUDIO_EXTS.has(ext)) return MusicalNotesOutline;
  if (ARCHIVE_EXTS.has(ext)) return ArchiveOutline;
  if (CODE_EXTS.has(ext)) return CodeSlashOutline;
  if (DOC_EXTS.has(ext)) return DocumentTextOutline;
  return DocumentOutline;
}

function iconClassFor(item: LocalFileItem) {
  if (item.type === "directory") return "is-folder";
  if (item.type === "symlink") return "is-symlink";
  const ext = fileExt(item.name);
  if (IMAGE_EXTS.has(ext)) return "is-image";
  if (VIDEO_EXTS.has(ext)) return "is-video";
  if (AUDIO_EXTS.has(ext)) return "is-audio";
  if (ARCHIVE_EXTS.has(ext)) return "is-archive";
  if (CODE_EXTS.has(ext)) return "is-code";
  if (DOC_EXTS.has(ext)) return "is-doc";
  return "is-file";
}

function shortPath(path: string) {
  if (!path) return "…";
  const clean = path.replace(/[\\/]$/, "");
  return clean.split(/[\\/]/).filter(Boolean).pop() ?? path;
}

function parentDirOf(path: string) {
  const clean = path.replace(/[\\/]$/, "");
  const sep = Math.max(clean.lastIndexOf("/"), clean.lastIndexOf("\\"));
  if (sep <= 0) return "/";
  return clean.slice(0, sep);
}

function joinPath(parent: string, name: string) {
  if (!parent) return "";
  const separator = parent.includes("\\") ? "\\" : "/";
  return parent.endsWith(separator) ? `${parent}${name}` : `${parent}${separator}${name}`;
}

function formatSize(size: number) {
  if (!size) return "0 B";
  const units = ["B", "KB", "MB", "GB", "TB"];
  const unit = Math.min(Math.floor(Math.log(size) / Math.log(1024)), units.length - 1);
  return `${(size / 1024 ** unit).toLocaleString(undefined, { maximumFractionDigits: unit ? 1 : 0 })} ${units[unit]}`;
}

function formatTime(timestamp: number) {
  return timestamp
    ? new Intl.DateTimeFormat(appLocale.value, { year: "2-digit", month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit" }).format(timestamp)
    : "—";
}

function validName(name: string) {
  return Boolean(name && name !== "." && name !== ".." && !/[\\/]/.test(name));
}

function uploadPercent(upload: UploadState) {
  return upload.status === "done" ? 100 : !upload.total ? (upload.status === "uploading" ? 50 : 0) : Math.min(100, Math.round((upload.loaded / upload.total) * 100));
}

function uploadStatusText(upload: UploadState) {
  if (upload.status === "queued") return "等待";
  if (upload.status === "done") return "完成";
  if (upload.status === "error") return upload.error;
  return `${formatSize(upload.loaded)} / ${formatSize(upload.total)}`;
}

function clearFinishedUploads() {
  for (let index = uploads.length - 1; index >= 0; index--) {
    if (!["queued", "uploading"].includes(uploads[index].status)) uploads.splice(index, 1);
  }
}

function errorText(error: unknown, fallback: string) {
  if (axios.isAxiosError(error)) return error.response?.data?.message || error.message || fallback;
  return error instanceof Error ? error.message : fallback;
}
</script>

<style scoped>
.commander { --blue:#2d6ea3; --ink:#202b33; --muted:#77838c; --line:rgba(39,55,66,.14); height:100dvh; min-width:0; display:grid; grid-template-rows:58px minmax(0,1fr); overflow:hidden; outline:none; background:#e9edf0; color:var(--ink); }
.commander-toolbar { display:flex; align-items:center; gap:14px; padding:7px 14px; border-bottom:1px solid var(--line); background:#fafbfc; box-shadow:0 1px 5px rgba(30,45,55,.06); }
.toolbar-brand { min-width:152px; display:flex; align-items:center; gap:10px; }
.toolbar-brand-title { font-size:14px; font-weight:700; color:var(--ink); white-space:nowrap; }
.toolbar-home-logo { width:34px; height:34px; display:grid; place-items:center; flex:0 0 auto; border-radius:8px; overflow:hidden; text-decoration:none; transition:transform .14s ease, box-shadow .14s ease; }
.toolbar-home-logo:hover { transform:scale(1.04); box-shadow:0 0 0 2px rgba(45,110,163,.32); }
.toolbar-home-logo img { width:100%; height:100%; display:block; object-fit:cover; }
.toolbar-sidebar-expand { display:none; height:30px; padding:0 9px; align-items:center; gap:5px; border:1px solid var(--line); border-radius:7px; background:#fff; color:#334b5a; font-size:12px; font-weight:600; cursor:pointer; flex:0 0 auto; white-space:nowrap; }
.toolbar-sidebar-expand:hover { background:#e8edf0; color:#16242f; }
.toolbar-sidebar-expand :deep(svg) { font-size:15px; }
.commander--sidebar-collapsed .toolbar-sidebar-expand { display:inline-flex; }
.commander--sidebar-collapsed .commander-main { grid-template-columns:1fr; }
.commander--sidebar-collapsed .commander-sidebar { display:none; }
.commander--single-pane .pane-deck { grid-template-columns:1fr; }
.sidebar-mobile-brand { display:flex; align-items:center; gap:10px; padding:2px 4px 10px; border-bottom:1px solid var(--line); }
.sidebar-mobile-brand strong { flex:1; font-size:14px; color:#1f2e3a; }
.sidebar-desktop-collapse { width:26px; height:26px; padding:0; display:inline-grid; place-items:center; border:0; border-radius:5px; background:transparent; color:#697780; font-size:16px; cursor:pointer; }
.sidebar-desktop-collapse:hover { background:#dfe8ee; color:#174f78; }
.toolbar-commands { display:flex; align-items:stretch; gap:3px; height:43px; overflow-x:auto; scrollbar-width:none; }
.toolbar-commands::-webkit-scrollbar { display:none; }
.toolbar-commands button,.toolbar-tail button:not(.ss-cmdp-trigger) { min-width:52px; padding:3px 7px; display:flex; flex-direction:column; align-items:center; justify-content:center; gap:1px; border:0; border-radius:6px; background:transparent; color:#354651; font-size:11px; cursor:pointer; flex:0 0 auto; }
.toolbar-commands button:hover:not(:disabled),.toolbar-tail button:not(.ss-cmdp-trigger):hover { background:#e8edf0; }
.toolbar-commands button:disabled { opacity:.35; cursor:default; }
.toolbar-commands .danger-command:not(:disabled) { color:#a54747; }
.toolbar-separator { width:1px; margin:4px 4px; background:var(--line); flex:0 0 1px; }
.toolbar-tail { margin-left:auto; display:flex; align-items:center; gap:4px; flex:0 0 auto; }
.toolbar-tail .icon-only { min-width:34px; height:34px; }
.toolbar-tail .active { color:var(--blue); background:#dfeaf2; }
.native-file-input { display:none; }
.mobile-pane-switcher { display:none; }

.commander-main { min-height:0; display:grid; grid-template-columns:196px minmax(0,1fr); }
.commander-sidebar { min-height:0; padding:12px 9px 10px; display:flex; flex-direction:column; gap:16px; overflow:auto; border-right:1px solid var(--line); background:#f3f5f6; }
.sidebar-section { display:grid; gap:2px; }
.sidebar-section h2 { margin:0 8px 5px; color:#8a949b; font-size:11px; font-weight:800; letter-spacing:.08em; text-transform:uppercase; }
.sidebar-section>button,.favorite-row>button:first-child { width:100%; min-width:0; height:32px; padding:0 8px; display:flex; align-items:center; gap:8px; border:0; border-radius:6px; background:transparent; color:#40525e; text-align:left; cursor:pointer; font-size:12.5px; }
.sidebar-section button:hover,.sidebar-section button.active { background:#dfe8ee; color:#174f78; }
.sidebar-section button span { overflow:hidden; text-overflow:ellipsis; white-space:nowrap; flex:1; min-width:0; }
.volume-free { font-size:11px; color:#8b97a0; flex:0 0 auto; font-variant-numeric:tabular-nums; }
.sidebar-heading { display:flex; align-items:center; justify-content:space-between; }
.sidebar-heading button { border:0; background:transparent; color:#71818c; cursor:pointer; }
.sidebar-favorites p { margin:4px 8px; color:#9ba4aa; font-size:11.5px; line-height:1.5; }
.favorite-row { display:grid; grid-template-columns:minmax(0,1fr) 24px; }
.favorite-row .favorite-remove { padding:0; border:0; background:transparent; color:#9aa4aa; opacity:0; cursor:pointer; font-size:14px; }
.favorite-row:hover .favorite-remove { opacity:1; }
.sidebar-shortcuts { margin-top:auto; padding:9px 6px 4px; display:grid; gap:4px; border-top:1px solid var(--line); color:#8a959d; font-size:11px; }

.pane-deck { min-width:0; min-height:0; padding:8px; display:grid; grid-template-columns:minmax(0,1fr) minmax(0,1fr); gap:8px; }
.file-pane { min-width:0; min-height:0; display:grid; grid-template-rows:32px 39px 32px 30px minmax(0,1fr) 28px; overflow:hidden; border:1px solid var(--line); border-radius:8px; background:#fff; box-shadow:0 5px 18px rgba(34,49,58,.06); }
.file-pane.active { border-color:rgba(45,110,163,.7); box-shadow:0 0 0 1px rgba(45,110,163,.2),0 6px 22px rgba(34,64,85,.09); }

.pane-tabbar { padding:4px 6px 0; display:flex; align-items:flex-end; gap:4px; border-bottom:1px solid var(--line); background:#edf0f2; min-width:0; }
.pane-tabs-scroll { flex:1; min-width:0; display:flex; align-items:flex-end; gap:3px; overflow-x:auto; scrollbar-width:none; }
.pane-tabs-scroll::-webkit-scrollbar { display:none; }
.pane-tab { min-width:72px; max-width:190px; height:27px; padding:0 7px 0 8px; display:flex; align-items:center; gap:5px; border:1px solid transparent; border-bottom:0; border-radius:6px 6px 0 0; background:rgba(255,255,255,.45); color:#5c6c76; font-size:11.5px; cursor:pointer; flex:0 1 auto; }
.pane-tab:hover { background:rgba(255,255,255,.78); color:#273b47; }
.pane-tab.active { border-color:var(--line); background:#fff; color:#1c313f; font-weight:600; margin-bottom:-1px; padding-bottom:1px; }
.pane-tab span { min-width:0; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
.pane-tab small { margin-left:auto; color:#9ba4aa; font-size:11px; }
.pane-tab-close { width:18px; height:18px; padding:0; display:inline-grid; place-items:center; border:0; border-radius:4px; background:transparent; color:#86949d; font-size:13px; line-height:1; cursor:pointer; flex:0 0 auto; }
.pane-tab-close:hover { background:#e3ebf0; color:#1b2c37; }
.pane-tab-add { width:26px; height:26px; margin-bottom:2px; padding:0; display:inline-grid; place-items:center; flex:0 0 auto; border:0; border-radius:5px; background:transparent; color:#697780; cursor:pointer; }
.pane-tab-add:hover { background:#dde5ea; color:#1b303e; }

.pane-pathbar { min-width:0; padding:4px 6px; display:flex; align-items:center; gap:3px; border-bottom:1px solid var(--line); }
.history-controls { display:flex; gap:1px; }
.pane-pathbar button { width:28px; height:28px; padding:0; display:grid; place-items:center; flex:0 0 auto; border:0; border-radius:5px; background:transparent; color:#566873; cursor:pointer; }
.pane-pathbar button:hover:not(:disabled) { background:#eaf0f3; }
.pane-pathbar button:disabled { opacity:.3; }
.pane-breadcrumbs { min-width:0; flex:1; display:flex; align-items:center; overflow:auto; white-space:nowrap; scrollbar-width:none; }
.pane-breadcrumbs>span { color:#b1b9be; }
.pane-breadcrumbs button { width:auto; max-width:140px; padding:0 5px; display:block; overflow:hidden; color:#405865; font-size:12px; text-overflow:ellipsis; white-space:nowrap; }
.pane-breadcrumbs button:disabled { color:#203846; font-weight:700; opacity:1; }
.pane-path-input { min-width:0; height:28px; flex:1; padding:0 7px; border:1px solid #7ba6c4; border-radius:5px; outline:none; font:12px ui-monospace,monospace; }
.spinning :deep(svg) { animation:spin .8s linear infinite; }
@keyframes spin { to { transform:rotate(360deg); } }
.pane-filterbar { padding:4px 9px; display:flex; align-items:center; gap:6px; border-bottom:1px solid var(--line); color:#8a969d; background:#fafbfb; }
.pane-filterbar input { min-width:0; flex:1; border:0; outline:0; background:transparent; color:#34454f; font-size:12px; }
.pane-filterbar button { border:0; background:transparent; color:#87939a; cursor:pointer; }
.pane-columns,.file-row { display:grid; grid-template-columns:minmax(160px,1fr) 82px 124px; align-items:center; }
.pane-columns { padding:0 9px; border-bottom:1px solid var(--line); background:#f2f4f5; }
.pane-columns button { padding:0; border:0; background:transparent; color:#5c6c76; font-size:11px; font-weight:700; text-align:left; cursor:pointer; }
.pane-content { position:relative; min-height:0; overflow:auto; background:#fff; }
.file-row { min-height:34px; padding:0 9px; border-bottom:1px solid rgba(38,54,65,.065); color:#44545e; font-size:11.5px; user-select:none; }
.file-row:hover { background:#f0f5f8; }
.file-row.selected { background:#dbeaf4; color:#163f5c; }
.file-pane.active .file-row.selected { background:#c9e0ef; }
.file-row.drop-target-folder { outline:2px dashed #2d6ea3; outline-offset:-2px; background:#e1f0fa !important; }
.file-name-cell { min-width:0; display:flex; align-items:center; gap:7px; }
.file-type-icon { flex:0 0 auto; color:#5a7486; }
.file-type-icon.is-folder { color:#3b82b6; }
.file-type-icon.is-symlink { color:#7c5cbf; }
.file-type-icon.is-image { color:#1f9d6b; }
.file-type-icon.is-video { color:#8b5cf6; }
.file-type-icon.is-audio { color:#d9468f; }
.file-type-icon.is-archive { color:#c98220; }
.file-type-icon.is-code { color:#16838a; }
.file-type-icon.is-doc { color:#4a6b82; }
.file-name-cell span { overflow:hidden; font-size:12.5px; font-weight:600; text-overflow:ellipsis; white-space:nowrap; }
.file-row>span { color:#6c7b84; font-variant-numeric:tabular-nums; }
.pane-placeholder { height:100%; min-height:170px; display:flex; flex-direction:column; align-items:center; justify-content:center; gap:7px; color:#9aa4aa; text-align:center; }
.pane-placeholder strong { color:#64737c; font-size:13px; }
.pane-placeholder span { max-width:80%; font-size:11.5px; }
.pane-placeholder.error { color:#ad5656; }
.pane-placeholder button { border:1px solid var(--line); border-radius:5px; background:#fff; cursor:pointer; }
.pane-drop-target { position:absolute; inset:8px; display:flex; flex-direction:column; align-items:center; justify-content:center; gap:6px; border:2px dashed #4d8bb4; border-radius:8px; background:rgba(230,242,249,.94); color:#28658c; pointer-events:none; }
.pane-drop-target small { font-size:11.5px; color:#4f7996; }
.pane-statusbar { padding:0 9px; display:flex; align-items:center; justify-content:space-between; border-top:1px solid var(--line); background:#f5f7f8; color:#6d7b83; font-size:11px; }

.activity-popover { position:fixed; right:14px; bottom:14px; z-index:15; width:min(360px,calc(100vw - 28px)); max-height:220px; padding:10px; display:grid; gap:8px; overflow:auto; border:1px solid var(--line); border-radius:9px; background:rgba(255,255,255,.97); box-shadow:0 14px 44px rgba(25,40,50,.22); }
.activity-popover header,.activity-row>div { display:flex; justify-content:space-between; gap:8px; }
.activity-popover header button { border:0; background:transparent; color:var(--blue); cursor:pointer; }
.activity-row span { overflow:hidden; font-size:11.5px; font-weight:700; text-overflow:ellipsis; white-space:nowrap; }
.activity-row small { flex:0 0 auto; color:#7c8991; font-size:11px; }
.activity-row small.error { color:#bd4141; }
.context-menu { position:fixed; z-index:60; width:196px; padding:5px; display:grid; border:1px solid rgba(39,55,66,.2); border-radius:7px; background:rgba(255,255,255,.98); box-shadow:0 12px 35px rgba(22,36,45,.23); }
.context-menu button { height:30px; padding:0 9px; border:0; border-radius:4px; background:transparent; color:#344650; font-size:12px; text-align:left; cursor:pointer; }
.context-menu button:hover { background:#e5eff5; }
.context-menu button.danger { color:#ac4242; }
.context-menu>span { height:1px; margin:4px; background:var(--line); }
.commander-dialog { width:min(440px,calc(100vw - 28px)); }
.dialog-actions { display:flex; justify-content:flex-end; gap:8px; }
.conflict-dialog p { color:#667680; font-size:12.5px; }
.conflict-actions { display:grid; gap:7px; }
.conflict-actions button { padding:10px 12px; display:grid; gap:2px; border:1px solid var(--line); border-radius:7px; background:#f8fafb; color:#304550; text-align:left; cursor:pointer; }
.conflict-actions button:hover { border-color:#7ca5bf; background:#eef5f8; }
.conflict-actions button.danger { color:#9b3c3c; }
.conflict-actions span { color:#839099; font-size:11.5px; }

.mobile-sidebar-backdrop { display: none; }
.sidebar-mobile-close { width: 34px; height: 34px; border: 1px solid var(--line); border-radius: 6px; background: #fff; color: #5b6e7c; font-size: 18px; line-height: 1; display: inline-flex; align-items: center; justify-content: center; cursor: pointer; }
.file-row-more { display: none; width: 34px; height: 34px; padding: 0; border: 0; border-radius: 6px; background: transparent; color: #5b6e7c; font-size: 14px; font-weight: 700; align-items: center; justify-content: center; cursor: pointer; }

@media (hover: none) {
  .favorite-row .favorite-remove { opacity: 1; }
  .file-row-more { display: inline-flex; }
}

@media (max-width:950px) { .commander-main{grid-template-columns:154px minmax(0,1fr)} .toolbar-brand{min-width:auto} .toolbar-brand-title{display:none} .toolbar-commands button{min-width:40px} .toolbar-commands button span{font-size:0} .toolbar-commands button span::first-letter{font-size:0} .pane-columns,.file-row{grid-template-columns:minmax(130px,1fr) 68px 98px} .file-row>span:last-child{font-size:11px} }
@media (max-width:720px) {
  .commander { padding-top: env(safe-area-inset-top, 0px); background: #fafbfc; grid-template-rows: 52px 38px minmax(0,1fr); box-sizing: border-box; }
  .commander-toolbar { gap: 6px; padding: 5px 8px; overflow-x: auto; scrollbar-width: none; }
  .commander-toolbar::-webkit-scrollbar { display: none; }
  .desktop-only { display: none !important; }
  .toolbar-home-logo { width: 34px; height: 34px; border-radius: 7px; }
  .toolbar-sidebar-expand { display: inline-flex !important; height: 34px; padding: 0 9px; }
  .mobile-sidebar-backdrop { display: block; position: fixed; inset: 0; z-index: 45; background: rgba(15,23,42,.36); }
  .commander-sidebar { display: none; }
  .commander-sidebar.mobile-open { display: flex !important; position: fixed; top: 0; bottom: 0; left: 0; z-index: 50; width: min(280px, 82vw); padding-top: calc(12px + env(safe-area-inset-top, 0px)); padding-bottom: calc(12px + env(safe-area-inset-bottom, 0px)); box-shadow: 12px 0 36px rgba(15,23,42,.22); }
  .commander-sidebar.mobile-open .favorite-remove { opacity: 1; }
  .commander-main { grid-template-columns: 1fr; }
  .toolbar-commands { flex: 0 0 auto; }
  .toolbar-commands button { min-width: 36px; min-height: 36px; padding: 3px 6px; }
  .toolbar-separator { margin-inline: 1px; }
  .toolbar-tail { margin-left: 0; flex: 0 0 auto; }
  .toolbar-tail .icon-only { min-width: 36px; height: 36px; }
  .mobile-pane-switcher { display: grid; grid-template-columns: 1fr 1fr; padding: 4px 6px; gap: 4px; border-bottom: 1px solid var(--line); background: #f4f6f7; }
  .mobile-pane-switcher button { min-height: 30px; overflow: hidden; border: 0; border-radius: 5px; background: transparent; color: #667680; font-size: 12px; text-overflow: ellipsis; white-space: nowrap; }
  .mobile-pane-switcher button.active { background: #d8e7f0; color: #1d5c84; font-weight: 700; }
  .pane-deck { grid-template-columns: 1fr; padding: 5px 5px calc(5px + env(safe-area-inset-bottom, 0px)); }
  .file-pane:not(.active) { display: none; }
  .pane-pathbar button { width: 34px; height: 34px; }
  .pane-tab-add { width: 32px; height: 32px; }
  .pane-columns { grid-template-columns: minmax(120px,1fr) 68px 34px; }
  .pane-columns button:nth-of-type(3) { display: none; }
  .file-row { min-height: 44px; grid-template-columns: minmax(120px,1fr) 68px 34px; font-size: 12px; }
  .file-name-cell span { font-size: 13px; }
  .file-time-cell { display: none; }
  .file-row-more { display: inline-flex; }
}

@media (display-mode: standalone) {
  .commander {
    padding-top: calc(52px + env(safe-area-inset-top, 0px));
    grid-template-rows: minmax(0, 1fr);
    box-sizing: border-box;
  }

  .commander-toolbar {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
    height: calc(52px + env(safe-area-inset-top, 0px));
    padding: env(safe-area-inset-top, 0px) 10px 0;
    background: #fafbfc;
    box-sizing: border-box;
  }
}

:global(html.is-pwa-standalone) .commander {
  padding-top: calc(52px + env(safe-area-inset-top, 0px));
  grid-template-rows: minmax(0, 1fr);
  box-sizing: border-box;
}

:global(html.is-pwa-standalone) .commander-toolbar {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  z-index: 42;
  height: calc(52px + env(safe-area-inset-top, 0px));
  padding: env(safe-area-inset-top, 0px) 10px 0;
  background: #fafbfc;
  box-sizing: border-box;
}

@media (max-width: 720px) and (display-mode: standalone) {
  .commander {
    grid-template-rows: 36px minmax(0, 1fr);
  }
}

@media (max-width: 720px) {
  :global(html.is-pwa-standalone) .commander {
    grid-template-rows: 36px minmax(0, 1fr);
  }
}
</style>
