<template>
  <div class="docs-workspace" :class="{ 'is-mobile': isMobile }">
    <div
      v-if="isMobile && (showSidebar || showOutline)"
      class="docs-mobile-backdrop"
      @click="closeMobileDrawers"
    />

    <!-- Left Sidebar -->
    <aside v-show="showSidebar" class="docs-sidebar" :class="{ 'is-drawer': isMobile }">
      <div class="docs-sidebar-top">
        <button type="button" class="docs-home-logo" title="返回首页" aria-label="返回首页" @click="goHome">
          <img src="/pwa-icon-192.png" alt="Space Station" />
        </button>
        <div class="docs-brand-meta">
          <strong class="docs-brand-title">文档笔记</strong>
          <small>{{ docs.length }} 篇文档</small>
        </div>
        <button
          v-if="!isMobile"
          type="button"
          class="docs-sidebar-collapse-btn"
          title="收起目录侧栏"
          aria-label="收起目录侧栏"
          @click="collapseSidebar"
        >
          <SidebarToggleIcon />
        </button>
        <button v-else type="button" class="docs-drawer-close" aria-label="关闭目录" @click="showSidebar = false">
          ×
        </button>
      </div>

      <div class="docs-sidebar-actions">
        <n-button size="small" type="primary" style="flex: 1" @click="handleCreateDoc(selectedFolderId)">
          + 新建文档
        </n-button>
        <n-button size="small" secondary @click="openFolderDialog('create', '')">
          + 目录
        </n-button>
      </div>

      <div class="docs-search-box">
        <n-input
          v-model:value="searchQuery"
          size="small"
          clearable
          placeholder="搜索标题或正文…"
        />
      </div>

      <div class="docs-sidebar-scroll">
        <!-- Search Results -->
        <template v-if="searchQuery.trim()">
          <div class="docs-section-label">
            搜索结果 ({{ searchResults.length }})
          </div>
          <div v-if="searching" class="docs-empty-hint">搜索中…</div>
          <div v-else-if="searchResults.length === 0" class="docs-empty-hint">未找到匹配的文档</div>
          <div v-else class="docs-search-list">
            <button
              v-for="item in searchResults"
              :key="item.id"
              type="button"
              class="docs-search-item"
              :class="{ active: currentDoc?.id === item.id }"
              @click="openDoc(item.id)"
            >
              <div class="docs-search-title">{{ item.title || "未命名文档" }}</div>
              <div v-if="item.snippet" class="docs-search-snippet">{{ item.snippet }}</div>
            </button>
          </div>
        </template>

        <!-- Tree View -->
        <template v-else>
          <template v-if="pinnedDocs.length > 0">
            <div class="docs-section-label">置顶文档</div>
            <div class="docs-tree-list">
              <div
                v-for="doc in pinnedDocs"
                :key="`pin-${doc.id}`"
                class="docs-tree-row docs-tree-row--doc"
                :class="{ active: currentDoc?.id === doc.id }"
                @click="openDoc(doc.id)"
              >
                <span class="docs-row-icon docs-pin-icon" title="已置顶">★</span>
                <span class="docs-row-label">{{ doc.title || "未命名文档" }}</span>
                <div class="docs-row-actions" @click.stop>
                  <button type="button" title="取消置顶" @click="togglePinDoc(doc)">取消</button>
                </div>
                <n-dropdown
                  trigger="click"
                  :options="docMenuOptions(doc)"
                  @select="handleDocRowAction(doc, $event)"
                >
                  <button type="button" class="docs-row-more-btn" aria-label="更多操作" @click.stop>···</button>
                </n-dropdown>
              </div>
            </div>
          </template>

          <div class="docs-section-label docs-section-label--flex">
            <span>全部文档</span>
            <button
              v-if="selectedFolderId"
              type="button"
              class="docs-clear-folder-btn"
              title="回到根目录新建"
              @click="selectedFolderId = ''"
            >根目录</button>
          </div>

          <div v-if="loadingTree" class="docs-empty-hint">加载中…</div>
          <div v-else-if="visibleTreeRows.length === 0" class="docs-empty-hint">
            还没有文档，点击上方「+ 新建文档」开始记录。
          </div>
          <div v-else class="docs-tree-list">
            <template v-for="row in visibleTreeRows" :key="row.key">
              <!-- Folder Row -->
              <div
                v-if="row.kind === 'folder' && row.folder"
                class="docs-tree-row docs-tree-row--folder"
                :class="{ selected: selectedFolderId === row.folder.id }"
                :style="{ paddingLeft: `${10 + row.depth * 14}px` }"
                @click="handleFolderClick(row.folder.id)"
              >
                <span class="docs-caret" :class="{ expanded: expandedFolders.has(row.folder.id) }">▸</span>
                <span class="docs-row-icon">📁</span>
                <span class="docs-row-label">{{ row.folder.name }}</span>
                <div class="docs-row-actions" @click.stop>
                  <button type="button" title="在此目录新建文档" @click="handleCreateDoc(row.folder.id)">+文</button>
                  <button type="button" title="新建子目录" @click="openFolderDialog('create', row.folder.id)">+夹</button>
                  <button type="button" title="重命名目录" @click="openFolderDialog('rename', row.folder.parentId, row.folder)">改</button>
                  <button type="button" class="danger" title="删除目录及内部文档" @click="confirmDeleteFolder(row.folder)">删</button>
                </div>
                <n-dropdown
                  trigger="click"
                  :options="folderMenuOptions"
                  @select="handleFolderRowAction(row.folder, $event)"
                >
                  <button type="button" class="docs-row-more-btn" aria-label="目录操作" @click.stop>···</button>
                </n-dropdown>
              </div>

              <!-- Doc Row -->
              <div
                v-else-if="row.kind === 'doc' && row.doc"
                class="docs-tree-row docs-tree-row--doc"
                :class="{ active: currentDoc?.id === row.doc.id }"
                :style="{ paddingLeft: `${22 + row.depth * 14}px` }"
                @click="openDoc(row.doc.id)"
              >
                <span class="docs-row-icon">📄</span>
                <span class="docs-row-label">{{ row.doc.title || "未命名文档" }}</span>
                <div class="docs-row-actions" @click.stop>
                  <button type="button" :title="row.doc.pinned ? '取消置顶' : '置顶'" @click="togglePinDoc(row.doc)">
                    {{ row.doc.pinned ? "取消" : "顶" }}
                  </button>
                  <button type="button" title="移动到目录" @click="openMoveDocDialog(row.doc)">移</button>
                  <button type="button" class="danger" title="删除文档" @click="confirmDeleteDoc(row.doc)">删</button>
                </div>
                <n-dropdown
                  trigger="click"
                  :options="docMenuOptions(row.doc)"
                  @select="handleDocRowAction(row.doc, $event)"
                >
                  <button type="button" class="docs-row-more-btn" aria-label="文档操作" @click.stop>···</button>
                </n-dropdown>
              </div>
            </template>
          </div>
        </template>
      </div>
    </aside>

    <!-- Main Editor Area -->
    <main class="docs-main">
      <header class="docs-header">
        <div class="docs-header-left">
          <button
            v-if="!showSidebar"
            type="button"
            class="docs-home-logo docs-home-logo--compact"
            title="返回首页"
            aria-label="返回首页"
            @click="goHome"
          >
            <img src="/pwa-icon-192.png" alt="Space Station" />
          </button>
          <button
            v-if="!showSidebar"
            type="button"
            class="docs-icon-btn docs-sidebar-expand-btn"
            title="展开目录侧栏"
            @click="expandSidebar"
          >
            <SidebarToggleIcon collapsed />
            <span>目录</span>
          </button>
          <input
            v-if="currentDoc"
            v-model="draftTitle"
            class="docs-title-input"
            type="text"
            placeholder="输入文档标题…"
            @input="handleTitleInput"
            @keydown.enter.prevent="editorRef?.focus()"
          />
          <span v-else class="docs-header-placeholder">选择或新建一篇 Markdown 文档</span>
        </div>

        <div class="docs-header-right">
          <span
            v-if="currentDoc"
            class="docs-save-status"
            :class="`is-${saveState}`"
            :title="saveStatusLabel"
          >
            <span class="docs-save-dot" aria-hidden="true" />
            <span class="docs-save-text">{{ saveStatusLabel }}</span>
          </span>
          <n-button
            v-if="currentDoc"
            size="tiny"
            secondary
            :loading="saveState === 'saving'"
            @click="saveCurrentDoc(true)"
          >保存</n-button>
          <n-dropdown
            v-if="currentDoc"
            trigger="click"
            :options="exportOptions"
            @select="handleExportSelect"
          >
            <n-button size="tiny" secondary :loading="exporting">导出 ▾</n-button>
          </n-dropdown>
          <button
            v-if="currentDoc"
            type="button"
            class="docs-icon-btn"
            :class="{ active: showOutline }"
            title="显示/隐藏大纲"
            @click="toggleOutline"
          >大纲</button>
          <button type="button" class="ss-cmdp-trigger" title="快速搜索工具 (⌘K)" aria-label="快速搜索工具" @click="openCommandPalette">
            <n-icon size="14"><SearchOutline /></n-icon>
            <kbd>⌘K</kbd>
          </button>
        </div>
      </header>

      <div class="docs-body">
        <div class="docs-editor-pane">
          <div v-if="loadingDoc" class="docs-center-state">正在打开文档…</div>
          <DocMarkdownEditor
            v-else-if="currentDoc"
            ref="editorRef"
            :doc-id="currentDoc.id"
            :model-value="draftContent"
            @update:model-value="handleContentChange"
            @outline-change="outlineItems = $event"
            @open-drawio="openNewDrawio"
            @edit-image="handleEditImageRequest"
          />
          <div v-else class="docs-welcome">
            <div class="docs-welcome-card">
              <h2>Space Station 文档笔记</h2>
              <p>
                支持 Typora 风格的实时 Markdown 编辑，支持粘贴/拖拽插图、内置图片标注裁剪，以及完全离线的 Draw.io 流程图/架构图双向编辑。
              </p>
              <div class="docs-welcome-actions">
                <n-button type="primary" @click="handleCreateDoc(selectedFolderId)">新建一篇文档</n-button>
                <n-button secondary @click="createSampleDoc">创建示例文档</n-button>
              </div>
            </div>
          </div>
        </div>

        <!-- Right Outline Panel -->
        <aside v-show="showOutline && currentDoc" class="docs-outline" :class="{ 'is-drawer': isMobile }">
          <div class="docs-outline-header">
            <span>文档大纲</span>
            <button v-if="isMobile" type="button" class="docs-drawer-close" aria-label="关闭大纲" @click="showOutline = false">
              ×
            </button>
          </div>
          <div v-if="outlineItems.length === 0" class="docs-outline-empty">
            使用 # / ## / ### 添加标题后将在此自动生成目录
          </div>
          <div v-else class="docs-outline-list">
            <button
              v-for="item in outlineItems"
              :key="item.id"
              type="button"
              class="docs-outline-item"
              :style="{ paddingLeft: `${10 + (item.level - 1) * 12}px` }"
              @click="handleOutlineJump(item.pos)"
            >{{ item.text }}</button>
          </div>
        </aside>
      </div>
    </main>

    <!-- Draw.io Offline Modal -->
    <DocDrawioModal
      v-model:show="drawioModal.show"
      :existing-filename="drawioModal.existingFilename"
      :existing-url="drawioModal.existingUrl"
      @saved="handleDrawioSaved"
    />

    <!-- Raster Image Annotation Modal -->
    <DocImageEditorModal
      v-model:show="imageEditorModal.show"
      :image-url="imageEditorModal.imageUrl"
      :existing-filename="imageEditorModal.existingFilename"
      @saved="handleImageEditorSaved"
    />

    <!-- Folder Create / Rename Modal -->
    <n-modal
      v-model:show="folderDialog.show"
      preset="card"
      :title="folderDialog.mode === 'create' ? '新建目录' : '重命名目录'"
      style="width: 400px; max-width: 92vw"
    >
      <n-input
        v-model:value="folderDialog.name"
        placeholder="输入目录名称"
        autofocus
        @keydown.enter="submitFolderDialog"
      />
      <template #footer>
        <div class="docs-modal-footer">
          <n-button size="small" @click="folderDialog.show = false">取消</n-button>
          <n-button size="small" type="primary" :loading="folderDialog.submitting" @click="submitFolderDialog">
            确定
          </n-button>
        </div>
      </template>
    </n-modal>

    <!-- Move Doc Modal -->
    <n-modal
      v-model:show="moveDocDialog.show"
      preset="card"
      title="移动文档到目录"
      style="width: 420px; max-width: 92vw"
    >
      <n-select
        v-model:value="moveDocDialog.targetFolderId"
        :options="folderSelectOptions"
        placeholder="选择目标目录"
      />
      <template #footer>
        <div class="docs-modal-footer">
          <n-button size="small" @click="moveDocDialog.show = false">取消</n-button>
          <n-button size="small" type="primary" :loading="moveDocDialog.submitting" @click="submitMoveDoc">
            移动
          </n-button>
        </div>
      </template>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import { SearchOutline } from "@vicons/ionicons5";
import { NButton, NDropdown, NIcon, NInput, NModal, NSelect, useDialog, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import { onBeforeRouteLeave, useRoute, useRouter } from "vue-router";
import {
  createDoc,
  createDocFolder,
  deleteDoc,
  deleteDocFolder,
  fetchDoc,
  fetchDocsTree,
  searchDocs,
  updateDoc,
  updateDocFolder,
  type DocDetail,
  type DocFolder,
  type DocMeta,
  type DocSearchResult,
} from "@/api";
import DocDrawioModal from "./docs/DocDrawioModal.vue";
import DocImageEditorModal from "./docs/DocImageEditorModal.vue";
import DocMarkdownEditor from "./docs/DocMarkdownEditor.vue";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import {
  downloadMarkdownFile,
  downloadStandaloneHtmlFile,
  printDocumentToPdf,
} from "./docs/docExport";
import {
  extractDocAssetFilename,
  type DocImageEditRequest,
  type DocOutlineItem,
} from "./docs/docEditorTypes";

interface TreeRow {
  key: string;
  kind: "folder" | "doc";
  depth: number;
  folder?: DocFolder;
  doc?: DocMeta;
}

const route = useRoute();
const router = useRouter();
const message = useMessage();
const dialog = useDialog();

const docsSidebarCollapsedKey = "space-station:docs-sidebar-collapsed";
const initialMobile = typeof window !== "undefined" && window.matchMedia("(max-width: 860px)").matches;
const isMobile = ref(initialMobile);
const desktopSidebarCollapsed = ref(localStorage.getItem(docsSidebarCollapsedKey) === "true");
const showSidebar = ref(initialMobile ? false : !desktopSidebarCollapsed.value);
const showOutline = ref(!initialMobile);
const loadingTree = ref(false);
const loadingDoc = ref(false);
let mobileMediaQuery: MediaQueryList | null = null;

const folders = ref<DocFolder[]>([]);
const docs = ref<DocMeta[]>([]);
const expandedFolders = ref<Set<string>>(new Set());
const selectedFolderId = ref("");

const currentDoc = ref<DocDetail | null>(null);
const draftTitle = ref("");
const draftContent = ref("");
const saveState = ref<"saved" | "dirty" | "saving">("saved");
const exporting = ref(false);
const exportOptions = [
  { label: "导出 Markdown (.md)", key: "md" },
  { label: "导出单文件 HTML (.html)", key: "html" },
  { label: "导出 PDF（矢量打印）", key: "pdf" },
];
const folderMenuOptions = [
  { label: "在此新建文档", key: "new-doc" },
  { label: "新建子目录", key: "new-folder" },
  { label: "重命名目录", key: "rename" },
  { label: "删除目录", key: "delete" },
];

function docMenuOptions(doc: DocMeta) {
  return [
    { label: doc.pinned ? "取消置顶" : "置顶文档", key: "pin" },
    { label: "移动到目录", key: "move" },
    { label: "删除文档", key: "delete" },
  ];
}

function handleFolderRowAction(folder: DocFolder, key: string | number) {
  if (key === "new-doc") void handleCreateDoc(folder.id);
  else if (key === "new-folder") openFolderDialog("create", folder.id);
  else if (key === "rename") openFolderDialog("rename", folder.parentId, folder);
  else if (key === "delete") confirmDeleteFolder(folder);
}

function handleDocRowAction(doc: DocMeta, key: string | number) {
  if (key === "pin") void togglePinDoc(doc);
  else if (key === "move") openMoveDocDialog(doc);
  else if (key === "delete") confirmDeleteDoc(doc);
}

function collapseSidebar() {
  showSidebar.value = false;
  if (!isMobile.value) {
    desktopSidebarCollapsed.value = true;
    localStorage.setItem(docsSidebarCollapsedKey, "true");
  }
}

function expandSidebar() {
  showSidebar.value = true;
  if (isMobile.value) {
    showOutline.value = false;
  } else {
    desktopSidebarCollapsed.value = false;
    localStorage.setItem(docsSidebarCollapsedKey, "false");
  }
}

function toggleOutline() {
  const next = !showOutline.value;
  showOutline.value = next;
  if (isMobile.value && next) showSidebar.value = false;
}

function closeMobileDrawers() {
  showSidebar.value = false;
  showOutline.value = false;
}

function handleOutlineJump(pos: number) {
  editorRef.value?.scrollToPos(pos);
  if (isMobile.value) showOutline.value = false;
}

function handleMobileMediaChange(event: MediaQueryListEvent) {
  isMobile.value = event.matches;
  if (event.matches) {
    showSidebar.value = false;
    showOutline.value = false;
  } else {
    showSidebar.value = !desktopSidebarCollapsed.value;
  }
}
const outlineItems = ref<DocOutlineItem[]>([]);
const editorRef = ref<InstanceType<typeof DocMarkdownEditor> | null>(null);

const searchQuery = ref("");
const searching = ref(false);
const searchResults = ref<DocSearchResult[]>([]);
let searchTimer: number | undefined;
let autosaveTimer: number | undefined;
let activeSavePromise: Promise<void> | null = null;

const drawioModal = reactive<{
  show: boolean;
  existingFilename: string;
  existingUrl: string;
  insertedInSession: boolean;
  updateSrc: ((nextUrl: string) => void) | null;
}>({
  show: false,
  existingFilename: "",
  existingUrl: "",
  insertedInSession: false,
  updateSrc: null,
});

const imageEditorModal = reactive<{
  show: boolean;
  imageUrl: string;
  existingFilename: string;
  updateSrc: ((nextUrl: string) => void) | null;
}>({
  show: false,
  imageUrl: "",
  existingFilename: "",
  updateSrc: null,
});

const folderDialog = reactive<{
  show: boolean;
  mode: "create" | "rename";
  parentId: string;
  folderId: string;
  name: string;
  submitting: boolean;
}>({
  show: false,
  mode: "create",
  parentId: "",
  folderId: "",
  name: "",
  submitting: false,
});

const moveDocDialog = reactive<{
  show: boolean;
  docId: string;
  targetFolderId: string;
  submitting: boolean;
}>({
  show: false,
  docId: "",
  targetFolderId: "",
  submitting: false,
});

const saveStatusLabel = computed(() => {
  if (saveState.value === "saving") return "保存中…";
  if (saveState.value === "dirty") return "未保存";
  return "已保存";
});

const pinnedDocs = computed(() => docs.value.filter((d) => d.pinned));

const visibleTreeRows = computed<TreeRow[]>(() => {
  const rows: TreeRow[] = [];
  const foldersByParent = new Map<string, DocFolder[]>();
  const docsByFolder = new Map<string, DocMeta[]>();

  for (const folder of folders.value) {
    const key = folder.parentId || "";
    const list = foldersByParent.get(key) || [];
    list.push(folder);
    foldersByParent.set(key, list);
  }
  for (const doc of docs.value) {
    const key = doc.folderId || "";
    const list = docsByFolder.get(key) || [];
    list.push(doc);
    docsByFolder.set(key, list);
  }

  const folderIds = new Set(folders.value.map((f) => f.id));
  const visited = new Set<string>();

  const walk = (parentId: string, depth: number) => {
    const childFolders = (foldersByParent.get(parentId) || []).slice().sort((a, b) => a.name.localeCompare(b.name, "zh-CN"));
    for (const folder of childFolders) {
      if (visited.has(folder.id)) continue;
      visited.add(folder.id);
      rows.push({ key: `f-${folder.id}`, kind: "folder", depth, folder });
      if (expandedFolders.value.has(folder.id)) {
        walk(folder.id, depth + 1);
      }
    }
    const childDocs = docsByFolder.get(parentId) || [];
    for (const doc of childDocs) {
      rows.push({ key: `d-${doc.id}`, kind: "doc", depth, doc });
    }
  };

  walk("", 0);

  // Include any orphaned docs whose folderId no longer exists
  for (const doc of docs.value) {
    if (doc.folderId && !folderIds.has(doc.folderId)) {
      rows.push({ key: `d-${doc.id}`, kind: "doc", depth: 0, doc });
    }
  }
  return rows;
});

const folderSelectOptions = computed(() => {
  const options: Array<{ label: string; value: string }> = [{ label: "根目录", value: "" }];
  const byParent = new Map<string, DocFolder[]>();
  for (const f of folders.value) {
    const key = f.parentId || "";
    const list = byParent.get(key) || [];
    list.push(f);
    byParent.set(key, list);
  }
  const visited = new Set<string>();
  const walk = (parentId: string, prefix: string) => {
    const children = (byParent.get(parentId) || []).slice().sort((a, b) => a.name.localeCompare(b.name, "zh-CN"));
    for (const child of children) {
      if (visited.has(child.id)) continue;
      visited.add(child.id);
      const label = prefix ? `${prefix} / ${child.name}` : child.name;
      options.push({ label, value: child.id });
      walk(child.id, label);
    }
  };
  walk("", "");
  return options;
});

async function goHome() {
  if (currentDoc.value && saveState.value === "dirty") {
    await saveCurrentDoc(false);
  } else if (activeSavePromise) {
    await activeSavePromise;
  }
  closeMobileDrawers();
  (document.activeElement as HTMLElement | null)?.blur?.();
  await router.push("/");
}

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

async function refreshTree(preserveSelection = true) {
  loadingTree.value = true;
  try {
    const data = await fetchDocsTree();
    folders.value = data.folders;
    docs.value = data.docs;
    if (!preserveSelection && !currentDoc.value && data.docs.length > 0) {
      const requestedId = typeof route.query.doc === "string" ? route.query.doc.trim() : "";
      const matched = requestedId ? data.docs.find((d) => d.id === requestedId) : undefined;
      await openDoc((matched ?? data.docs[0]).id);
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "加载文档目录失败");
  } finally {
    loadingTree.value = false;
  }
}

function handleFolderClick(folderId: string) {
  selectedFolderId.value = folderId;
  const next = new Set(expandedFolders.value);
  if (next.has(folderId)) next.delete(folderId);
  else next.add(folderId);
  expandedFolders.value = next;
}

function expandAncestors(folderId: string) {
  if (!folderId) return;
  const byId = new Map(folders.value.map((f) => [f.id, f]));
  const next = new Set(expandedFolders.value);
  let cursor = folderId;
  let guard = 0;
  while (cursor && guard < 32) {
    next.add(cursor);
    cursor = byId.get(cursor)?.parentId || "";
    guard += 1;
  }
  expandedFolders.value = next;
}

async function openDoc(id: string) {
  if (currentDoc.value?.id === id) {
    if (isMobile.value) showSidebar.value = false;
    return;
  }
  if (currentDoc.value && saveState.value === "dirty") {
    await saveCurrentDoc(false);
  }
  if (isMobile.value) showSidebar.value = false;
  loadingDoc.value = true;
  try {
    const detail = await fetchDoc(id);
    currentDoc.value = detail;
    draftTitle.value = detail.title;
    draftContent.value = detail.content;
    saveState.value = "saved";
    selectedFolderId.value = detail.folderId || "";
    expandAncestors(detail.folderId);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "打开文档失败");
  } finally {
    loadingDoc.value = false;
  }
}

function scheduleAutosave() {
  saveState.value = "dirty";
  if (autosaveTimer !== undefined) window.clearTimeout(autosaveTimer);
  autosaveTimer = window.setTimeout(() => {
    void saveCurrentDoc(false);
  }, 1000);
}

function handleTitleInput() {
  if (!currentDoc.value) return;
  const idx = docs.value.findIndex((d) => d.id === currentDoc.value?.id);
  if (idx >= 0) {
    docs.value[idx] = { ...docs.value[idx], title: draftTitle.value };
  }
  scheduleAutosave();
}

function handleContentChange(nextMarkdown: string) {
  draftContent.value = nextMarkdown;
  scheduleAutosave();
}

async function saveCurrentDoc(notify = false) {
  if (!currentDoc.value) return;
  if (autosaveTimer !== undefined) {
    window.clearTimeout(autosaveTimer);
    autosaveTimer = undefined;
  }
  const targetId = currentDoc.value.id;
  const title = draftTitle.value.trim() || "未命名文档";
  const content = editorRef.value ? editorRef.value.getMarkdown() : draftContent.value;
  saveState.value = "saving";
  const run = (async () => {
    try {
      const updated = await updateDoc({ id: targetId, title, content });
      if (currentDoc.value?.id === targetId) {
        currentDoc.value = { ...currentDoc.value, title: updated.title, updatedAt: updated.updatedAt };
        draftTitle.value = updated.title;
        saveState.value = "saved";
      }
      const idx = docs.value.findIndex((d) => d.id === targetId);
      if (idx >= 0) {
        docs.value[idx] = {
          ...docs.value[idx],
          title: updated.title,
          updatedAt: updated.updatedAt,
        };
      }
      if (notify) message.success("文档已保存");
    } catch (error) {
      saveState.value = "dirty";
      message.error(error instanceof Error ? error.message : "保存文档失败");
    }
  })();
  activeSavePromise = run;
  try {
    await run;
  } finally {
    if (activeSavePromise === run) activeSavePromise = null;
  }
}

async function handleCreateDoc(folderId: string) {
  if (currentDoc.value && saveState.value === "dirty") {
    await saveCurrentDoc(false);
  }
  try {
    const created = await createDoc({ title: "未命名文档", folderId, content: "" });
    expandAncestors(folderId);
    await refreshTree(true);
    currentDoc.value = created;
    draftTitle.value = created.title;
    draftContent.value = created.content;
    saveState.value = "saved";
    if (isMobile.value) showSidebar.value = false;
  } catch (error) {
    message.error(error instanceof Error ? error.message : "创建文档失败");
  }
}

async function createSampleDoc() {
  const sampleContent = [
    "# 欢迎使用文档笔记",
    "",
    "这里支持 **Typora 风格实时 Markdown 编辑**，可以直接输入 `# `、`- `、`- [ ] `、`> `、` ``` ` 等语法快捷键。",
    "",
    "## 核心能力",
    "",
    "- [x] 实时所见即所得编辑，支持一键切换 Markdown 源码",
    "- [x] 直接粘贴或拖拽截图插入文档，双击图片可进行**箭头/方框/画笔/马赛克/裁剪**标注",
    "- [x] 内置**离线 Draw.io 图表引擎**，点击顶部 `Draw.io 图表` 绘制流程图或架构图，双击可随时再次编辑",
    "",
    "## 代码块示例",
    "",
    "```ts",
    "export function hello(name: string): string {",
    "  return `Hello, ${name}!`;",
    "}",
    "```",
    "",
    "> 提示：所有文档、图片和 Draw.io 图表均保存在本机数据目录的 `docs/` 下，完全离线可用。",
  ].join("\n");
  try {
    const created = await createDoc({ title: "快速上手指南", folderId: selectedFolderId.value, content: sampleContent });
    await refreshTree(true);
    currentDoc.value = created;
    draftTitle.value = created.title;
    draftContent.value = created.content;
    saveState.value = "saved";
  } catch (error) {
    message.error(error instanceof Error ? error.message : "创建示例文档失败");
  }
}

async function togglePinDoc(doc: DocMeta) {
  try {
    await updateDoc({ id: doc.id, pinned: !doc.pinned });
    await refreshTree(true);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "更新置顶状态失败");
  }
}

function confirmDeleteDoc(doc: DocMeta) {
  dialog.warning({
    title: "删除文档",
    content: `确定删除文档「${doc.title || "未命名文档"}」吗？此操作无法撤销。`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        await deleteDoc(doc.id);
        if (currentDoc.value?.id === doc.id) {
          currentDoc.value = null;
          draftTitle.value = "";
          draftContent.value = "";
          outlineItems.value = [];
          saveState.value = "saved";
        }
        await refreshTree(true);
        message.success("文档已删除");
      } catch (error) {
        message.error(error instanceof Error ? error.message : "删除文档失败");
      }
    },
  });
}

function openFolderDialog(mode: "create" | "rename", parentId: string, folder?: DocFolder) {
  folderDialog.mode = mode;
  folderDialog.parentId = parentId;
  folderDialog.folderId = folder?.id || "";
  folderDialog.name = folder?.name || "";
  folderDialog.show = true;
}

async function submitFolderDialog() {
  const name = folderDialog.name.trim();
  if (!name) {
    message.warning("请输入目录名称");
    return;
  }
  folderDialog.submitting = true;
  try {
    if (folderDialog.mode === "create") {
      const created = await createDocFolder({ name, parentId: folderDialog.parentId });
      expandAncestors(created.id);
      selectedFolderId.value = created.id;
    } else {
      await updateDocFolder({ id: folderDialog.folderId, name });
    }
    folderDialog.show = false;
    await refreshTree(true);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "保存目录失败");
  } finally {
    folderDialog.submitting = false;
  }
}

function confirmDeleteFolder(folder: DocFolder) {
  dialog.warning({
    title: "删除目录",
    content: `确定删除目录「${folder.name}」以及其中的所有子目录和文档吗？此操作无法撤销。`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        await deleteDocFolder(folder.id);
        if (selectedFolderId.value === folder.id) selectedFolderId.value = "";
        await refreshTree(true);
        if (currentDoc.value && !docs.value.some((d) => d.id === currentDoc.value?.id)) {
          currentDoc.value = null;
          draftTitle.value = "";
          draftContent.value = "";
          outlineItems.value = [];
        }
        message.success("目录已删除");
      } catch (error) {
        message.error(error instanceof Error ? error.message : "删除目录失败");
      }
    },
  });
}

function openMoveDocDialog(doc: DocMeta) {
  moveDocDialog.docId = doc.id;
  moveDocDialog.targetFolderId = doc.folderId || "";
  moveDocDialog.show = true;
}

async function submitMoveDoc() {
  moveDocDialog.submitting = true;
  try {
    await updateDoc({ id: moveDocDialog.docId, folderId: moveDocDialog.targetFolderId });
    if (currentDoc.value?.id === moveDocDialog.docId) {
      currentDoc.value = { ...currentDoc.value, folderId: moveDocDialog.targetFolderId };
    }
    expandAncestors(moveDocDialog.targetFolderId);
    moveDocDialog.show = false;
    await refreshTree(true);
    message.success("文档已移动");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "移动文档失败");
  } finally {
    moveDocDialog.submitting = false;
  }
}

function openNewDrawio() {
  drawioModal.existingFilename = "";
  drawioModal.existingUrl = "";
  drawioModal.insertedInSession = false;
  drawioModal.updateSrc = null;
  drawioModal.show = true;
}

function handleEditImageRequest(request: DocImageEditRequest) {
  const filename = extractDocAssetFilename(request.src);
  if (request.isDrawio) {
    drawioModal.existingFilename = filename;
    drawioModal.existingUrl = request.src;
    drawioModal.insertedInSession = false;
    drawioModal.updateSrc = request.updateSrc;
    drawioModal.show = true;
  } else {
    imageEditorModal.imageUrl = request.src;
    imageEditorModal.existingFilename = filename;
    imageEditorModal.updateSrc = request.updateSrc;
    imageEditorModal.show = true;
  }
}

function handleDrawioSaved(payload: { filename: string; url: string }) {
  if (drawioModal.updateSrc) {
    drawioModal.updateSrc(payload.url);
    scheduleAutosave();
  } else if (!drawioModal.insertedInSession) {
    drawioModal.insertedInSession = true;
    drawioModal.existingFilename = payload.filename;
    drawioModal.existingUrl = payload.url;
    editorRef.value?.insertImage(payload.url, "Draw.io 图表");
  } else {
    drawioModal.existingUrl = payload.url;
    scheduleAutosave();
  }
}

function handleImageEditorSaved(payload: { filename: string; url: string }) {
  if (imageEditorModal.updateSrc) {
    imageEditorModal.updateSrc(payload.url);
    scheduleAutosave();
  }
}

async function handleExportSelect(key: string) {
  if (!currentDoc.value || exporting.value) return;
  const title = draftTitle.value.trim() || "未命名文档";
  if (key === "md") {
    const content = editorRef.value ? editorRef.value.getMarkdown() : draftContent.value;
    downloadMarkdownFile(title, content);
    return;
  }
  exporting.value = true;
  try {
    const bodyHtml = editorRef.value ? editorRef.value.getHtml() : "";
    if (key === "html") {
      await downloadStandaloneHtmlFile(title, bodyHtml);
      message.success("已导出单文件 HTML");
    } else if (key === "pdf") {
      await printDocumentToPdf(title, bodyHtml);
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "导出失败");
  } finally {
    exporting.value = false;
  }
}

function handleKeydown(event: KeyboardEvent) {
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === "s") {
    if (currentDoc.value && !drawioModal.show && !imageEditorModal.show) {
      event.preventDefault();
      void saveCurrentDoc(true);
    }
  }
}

watch(searchQuery, (q) => {
  if (searchTimer !== undefined) window.clearTimeout(searchTimer);
  const trimmed = q.trim();
  if (!trimmed) {
    searchResults.value = [];
    searching.value = false;
    return;
  }
  searching.value = true;
  searchTimer = window.setTimeout(async () => {
    try {
      searchResults.value = await searchDocs(trimmed);
    } catch {
      searchResults.value = [];
    } finally {
      searching.value = false;
    }
  }, 240);
});

watch(
  () => route.query.doc,
  (nextDocId) => {
    const id = typeof nextDocId === "string" ? nextDocId.trim() : "";
    if (id && docs.value.some((d) => d.id === id)) {
      void openDoc(id);
    }
  },
);

function handleBeforeUnload(event: BeforeUnloadEvent) {
  if (currentDoc.value && (saveState.value === "dirty" || saveState.value === "saving")) {
    event.preventDefault();
    event.returnValue = "";
  }
}

onBeforeRouteLeave(async () => {
  if (currentDoc.value && saveState.value === "dirty") {
    await saveCurrentDoc(false);
  } else if (activeSavePromise) {
    await activeSavePromise;
  }
  return true;
});

onMounted(() => {
  mobileMediaQuery = window.matchMedia("(max-width: 860px)");
  isMobile.value = mobileMediaQuery.matches;
  mobileMediaQuery.addEventListener("change", handleMobileMediaChange);
  window.addEventListener("keydown", handleKeydown);
  window.addEventListener("beforeunload", handleBeforeUnload);
  void refreshTree(false);
});

onBeforeUnmount(() => {
  mobileMediaQuery?.removeEventListener("change", handleMobileMediaChange);
  window.removeEventListener("keydown", handleKeydown);
  window.removeEventListener("beforeunload", handleBeforeUnload);
  if (autosaveTimer !== undefined) window.clearTimeout(autosaveTimer);
  if (searchTimer !== undefined) window.clearTimeout(searchTimer);
  if (currentDoc.value && saveState.value === "dirty") {
    void saveCurrentDoc(false);
  }
});
</script>

<style scoped>
.docs-workspace {
  position: relative;
  height: 100dvh;
  width: 100%;
  padding-top: env(safe-area-inset-top, 0px);
  display: flex;
  overflow: hidden;
  background: #ffffff;
  color: #1f2e3a;
  box-sizing: border-box;
}

.docs-mobile-backdrop {
  position: fixed;
  inset: 0;
  z-index: 50;
  background: rgba(15, 23, 42, 0.36);
  backdrop-filter: blur(2px);
}

.docs-drawer-close {
  width: 28px;
  height: 28px;
  padding: 0;
  border: 1px solid #d9e3ea;
  border-radius: 6px;
  background: #ffffff;
  color: #465a69;
  font-size: 18px;
  line-height: 1;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  cursor: pointer;
}

.docs-sidebar {
  width: 268px;
  flex: 0 0 268px;
  display: flex;
  flex-direction: column;
  background: #f6f8fa;
  border-right: 1px solid #e1e8ee;
  min-height: 0;
}

.docs-sidebar-top {
  height: 54px;
  padding: 0 12px;
  display: flex;
  align-items: center;
  gap: 10px;
  border-bottom: 1px solid #e6edf2;
}

.docs-home-logo {
  width: 34px;
  height: 34px;
  padding: 0;
  display: grid;
  place-items: center;
  flex: 0 0 auto;
  border: 0;
  border-radius: 8px;
  overflow: hidden;
  background: transparent;
  cursor: pointer;
  transition: transform 0.14s ease, box-shadow 0.14s ease;
}

.docs-home-logo:hover {
  transform: scale(1.04);
  box-shadow: 0 0 0 2px rgba(37, 99, 235, 0.35);
}

.docs-home-logo img {
  width: 100%;
  height: 100%;
  display: block;
  object-fit: cover;
}

.docs-home-logo--compact {
  width: 28px;
  height: 28px;
  border-radius: 7px;
}

.docs-brand-meta {
  min-width: 0;
  flex: 1;
  display: grid;
  gap: 1px;
}

.docs-brand-title {
  font-size: 14px;
  font-weight: 700;
  color: #1a2d3a;
  line-height: 1.25;
}

.docs-brand-meta small {
  color: #778996;
  font-size: 11px;
  line-height: 1.2;
}

.docs-sidebar-collapse-btn {
  width: 28px;
  height: 28px;
  padding: 0;
  display: inline-grid;
  place-items: center;
  flex: 0 0 auto;
  border: 1px solid transparent;
  border-radius: 6px;
  background: transparent;
  color: #5b6e7c;
  font-size: 17px;
  cursor: pointer;
  transition: background 0.14s ease, color 0.14s ease;
}

.docs-sidebar-collapse-btn:hover {
  background: #e7eff4;
  color: #152530;
}

.docs-sidebar-expand-btn {
  display: inline-flex;
  align-items: center;
  gap: 5px;
}

.docs-sidebar-expand-btn :deep(svg) {
  font-size: 15px;
}

.docs-sidebar-actions {
  padding: 10px 12px 6px;
  display: flex;
  gap: 6px;
}

.docs-search-box {
  padding: 4px 12px 10px;
  border-bottom: 1px solid #e9eff4;
}

.docs-sidebar-scroll {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  padding: 8px 6px 20px;
}

.docs-section-label {
  padding: 6px 8px 4px;
  font-size: 11px;
  font-weight: 700;
  color: #778996;
  letter-spacing: 0.03em;
}

.docs-section-label--flex {
  display: flex;
  align-items: center;
  justify-content: space-between;
}

.docs-clear-folder-btn {
  border: 0;
  background: transparent;
  color: var(--ss-primary, #2563eb);
  font-size: 11px;
  font-weight: 600;
  cursor: pointer;
  padding: 0 4px;
}

.docs-empty-hint {
  padding: 16px 12px;
  color: #8293a0;
  font-size: 12.5px;
  line-height: 1.6;
}

.docs-tree-list {
  display: flex;
  flex-direction: column;
  gap: 1px;
}

.docs-tree-row {
  position: relative;
  height: 32px;
  padding-right: 6px;
  display: flex;
  align-items: center;
  gap: 6px;
  border-radius: 6px;
  cursor: pointer;
  font-size: 13px;
  color: #2d404e;
  user-select: none;
}

.docs-tree-row:hover {
  background: #e9f0f4;
}

.docs-tree-row--folder.selected {
  background: #eff6ff;
}

.docs-tree-row--doc.active {
  background: #dbeafe;
  color: #1d4ed8;
  font-weight: 600;
}

.docs-caret {
  width: 12px;
  text-align: center;
  font-size: 11px;
  color: #6d808f;
  transition: transform 0.14s ease;
  flex: 0 0 auto;
}

.docs-caret.expanded {
  transform: rotate(90deg);
}

.docs-row-icon {
  font-size: 13px;
  flex: 0 0 auto;
}

.docs-pin-icon {
  color: #d69e2e;
}

.docs-row-label {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.docs-row-actions {
  display: none;
  align-items: center;
  gap: 2px;
  flex: 0 0 auto;
}

.docs-tree-row:hover .docs-row-actions {
  display: inline-flex;
}

.docs-row-actions button {
  height: 22px;
  padding: 0 5px;
  border: 0;
  border-radius: 4px;
  background: rgba(255, 255, 255, 0.85);
  color: #3c5160;
  font-size: 11px;
  font-weight: 600;
  cursor: pointer;
}

.docs-row-actions button:hover {
  background: #ffffff;
  color: #16242f;
}

.docs-row-actions button.danger:hover {
  background: #fdecec;
  color: #c53030;
}

.docs-row-more-btn {
  display: none;
  width: 28px;
  height: 28px;
  padding: 0;
  border: 0;
  border-radius: 6px;
  background: transparent;
  color: #5b6e7c;
  font-size: 14px;
  font-weight: 700;
  letter-spacing: 0.05em;
  align-items: center;
  justify-content: center;
  cursor: pointer;
  flex: 0 0 auto;
}

.docs-row-more-btn:hover {
  background: rgba(255, 255, 255, 0.8);
  color: #152530;
}

.docs-search-list {
  display: flex;
  flex-direction: column;
  gap: 4px;
  padding: 0 4px;
}

.docs-search-item {
  width: 100%;
  text-align: left;
  padding: 8px 10px;
  border: 1px solid #e3eaef;
  border-radius: 7px;
  background: #ffffff;
  cursor: pointer;
}

.docs-search-item:hover,
.docs-search-item.active {
  border-color: var(--ss-primary, #2563eb);
  background: #eff6ff;
}

.docs-search-title {
  font-size: 13px;
  font-weight: 600;
  color: #1b2f3d;
}

.docs-search-snippet {
  margin-top: 3px;
  font-size: 11.5px;
  color: #6b7d8a;
  display: -webkit-box;
  -webkit-line-clamp: 2;
  -webkit-box-orient: vertical;
  overflow: hidden;
}

.docs-main {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  background: #ffffff;
}

.docs-header {
  height: 50px;
  flex: 0 0 50px;
  padding: 0 14px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  border-bottom: 1px solid #e5ecf1;
  background: #ffffff;
}

.docs-header-left {
  flex: 1;
  min-width: 0;
  display: flex;
  align-items: center;
  gap: 10px;
}

.docs-header-right {
  display: flex;
  align-items: center;
  gap: 8px;
  flex: 0 0 auto;
}

.docs-icon-btn {
  height: 28px;
  padding: 0 9px;
  border: 1px solid #d9e3ea;
  border-radius: 6px;
  background: #f8fafc;
  color: #415564;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  flex: 0 0 auto;
}

.docs-icon-btn.active {
  border-color: rgba(37, 99, 235, 0.35);
  background: #eff6ff;
  color: #1d4ed8;
}

.docs-title-input {
  flex: 1;
  min-width: 0;
  height: 32px;
  border: 0;
  outline: none;
  background: transparent;
  color: #152530;
  font-size: 16px;
  font-weight: 700;
}

.docs-title-input::placeholder {
  color: #9baab5;
  font-weight: 500;
}

.docs-header-placeholder {
  color: #8293a0;
  font-size: 13.5px;
}

.docs-save-status {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  font-size: 12px;
  font-weight: 600;
  padding: 2px 8px;
  border-radius: 999px;
  white-space: nowrap;
}

.docs-save-dot {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: currentColor;
  flex: 0 0 auto;
}

.docs-save-status.is-saved {
  color: #25735c;
  background: #e9f7f2;
}

.docs-save-status.is-dirty {
  color: #b7791f;
  background: #fef6e4;
}

.docs-save-status.is-saving {
  color: #2b6cb0;
  background: #ebf4ff;
}

.docs-body {
  flex: 1;
  min-height: 0;
  display: flex;
}

.docs-editor-pane {
  flex: 1;
  min-width: 0;
  min-height: 0;
  display: flex;
  flex-direction: column;
}

.docs-center-state {
  flex: 1;
  display: grid;
  place-items: center;
  color: #778996;
  font-size: 14px;
}

.docs-welcome {
  flex: 1;
  display: grid;
  place-items: center;
  padding: 24px;
  background: #fafcfd;
}

.docs-welcome-card {
  max-width: 460px;
  padding: 28px 30px;
  border-radius: 14px;
  border: 1px solid #e3ebf0;
  background: #ffffff;
  box-shadow: 0 8px 28px rgba(15, 23, 42, 0.05);
}

.docs-welcome-card h2 {
  margin: 0 0 10px;
  font-size: 20px;
  color: #152530;
}

.docs-welcome-card p {
  margin: 0 0 20px;
  color: #5b6e7c;
  font-size: 14px;
  line-height: 1.7;
}

.docs-welcome-actions {
  display: flex;
  gap: 10px;
}

.docs-outline {
  width: 220px;
  flex: 0 0 220px;
  border-left: 1px solid #e7edf2;
  background: #fbfcfd;
  display: flex;
  flex-direction: column;
  min-height: 0;
}

.docs-outline-header {
  padding: 12px 14px 8px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  font-size: 12px;
  font-weight: 700;
  color: #6b7d8a;
  border-bottom: 1px solid #eef3f6;
}

.docs-outline-empty {
  padding: 14px;
  font-size: 12px;
  line-height: 1.6;
  color: #93a3af;
}

.docs-outline-list {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  padding: 8px 6px 20px;
  display: flex;
  flex-direction: column;
  gap: 2px;
}

.docs-outline-item {
  width: 100%;
  text-align: left;
  padding: 5px 8px;
  border: 0;
  border-radius: 5px;
  background: transparent;
  color: #3d5160;
  font-size: 12.5px;
  line-height: 1.45;
  cursor: pointer;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.docs-outline-item:hover {
  background: #eaf1f5;
  color: #152530;
}

.docs-modal-footer {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

@media (display-mode: standalone) and (min-width: 861px) {
  .docs-workspace {
    padding-top: 0;
  }

  .docs-sidebar-top {
    padding-top: calc(10px + env(safe-area-inset-top, 0px));
  }

  .docs-header {
    height: calc(48px + env(safe-area-inset-top, 0px));
    padding-top: env(safe-area-inset-top, 0px);
    background: #ffffff;
    box-sizing: border-box;
  }
}

@media (min-width: 861px) {
  :global(html.is-pwa-standalone) .docs-workspace {
    padding-top: 0;
  }

  :global(html.is-pwa-standalone) .docs-sidebar-top {
    padding-top: calc(10px + env(safe-area-inset-top, 0px));
  }

  :global(html.is-pwa-standalone) .docs-header {
    height: calc(48px + env(safe-area-inset-top, 0px));
    padding-top: env(safe-area-inset-top, 0px);
    background: #ffffff;
    box-sizing: border-box;
  }
}

@media (max-width: 860px) {
  .docs-workspace {
    position: fixed;
    inset: 0;
    padding-top: 0;
  }

  .docs-sidebar.is-drawer {
    position: fixed;
    top: 0;
    bottom: 0;
    left: 0;
    z-index: 60;
    width: min(304px, 86vw);
    flex: none;
    box-shadow: 12px 0 36px rgba(15, 23, 42, 0.2);
    padding-top: env(safe-area-inset-top, 0px);
    padding-bottom: env(safe-area-inset-bottom, 0px);
  }

  .docs-outline.is-drawer {
    position: fixed;
    top: 0;
    bottom: 0;
    right: 0;
    z-index: 60;
    width: min(280px, 82vw);
    flex: none;
    box-shadow: -12px 0 36px rgba(15, 23, 42, 0.18);
    padding-top: env(safe-area-inset-top, 0px);
    padding-bottom: env(safe-area-inset-bottom, 0px);
  }

  .docs-tree-row {
    min-height: 38px;
    height: auto;
    padding-top: 4px;
    padding-bottom: 4px;
    font-size: 14px;
  }

  .docs-row-actions {
    display: none !important;
  }

  .docs-row-more-btn {
    display: inline-flex;
  }

  .docs-header {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
    height: calc(52px + env(safe-area-inset-top, 0px));
    padding: env(safe-area-inset-top, 0px) 10px 0;
    gap: 8px;
    background: #ffffff;
    box-sizing: border-box;
  }

  .docs-body {
    padding-top: calc(52px + env(safe-area-inset-top, 0px));
    box-sizing: border-box;
  }

  .docs-header-left {
    gap: 6px;
  }

  .docs-header-right {
    gap: 6px;
  }

  .docs-home-logo--compact {
    width: 34px;
    height: 34px;
  }

  .docs-icon-btn {
    min-height: 34px;
    height: 34px;
    padding: 0 9px;
  }

  .docs-drawer-close,
  .docs-row-more-btn {
    width: 34px;
    height: 34px;
  }

  .docs-header-right :deep(.n-button) {
    min-height: 34px;
  }

  .docs-title-input {
    font-size: 16px;
  }

  .docs-header-placeholder {
    font-size: 13px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .docs-welcome {
    padding: 16px;
  }

  .docs-welcome-card {
    padding: 22px 18px;
  }

  .docs-welcome-actions {
    flex-wrap: wrap;
  }

  .docs-outline-item {
    padding: 8px 10px;
    font-size: 13.5px;
  }
}

@media (hover: none) {
  .docs-row-actions {
    display: none !important;
  }

  .docs-row-more-btn {
    display: inline-flex;
  }
}

@media (max-width: 600px) {
  .docs-save-status {
    padding: 5px;
  }

  .docs-save-text {
    display: none;
  }
}
</style>
