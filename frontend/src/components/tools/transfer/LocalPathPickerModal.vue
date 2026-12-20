<template>
  <n-modal
    :show="show"
    preset="card"
    class="path-picker-modal"
    :title="title"
    :bordered="false"
    @update:show="emit('update:show', $event)"
  >
    <div class="picker-toolbar">
      <button type="button" class="picker-nav-btn" :disabled="!parentPath || currentPath === rootPath" title="上一级" @click="load(parentPath)">
        <n-icon size="16"><ArrowUpOutline /></n-icon>
      </button>
      <div class="picker-crumbs" :title="currentPath">
        <template v-for="(crumb, idx) in breadcrumbs" :key="crumb.path">
          <span v-if="idx" class="picker-crumb-sep">›</span>
          <button type="button" :disabled="crumb.path === currentPath" @click="load(crumb.path)">{{ crumb.label }}</button>
        </template>
      </div>
      <label class="picker-hidden-toggle">
        <input v-model="showHidden" type="checkbox" />
        <span>隐藏文件</span>
      </label>
    </div>

    <div class="picker-quickbar">
      <button v-for="loc in quickLocations" :key="loc.path" type="button" :class="{ active: currentPath === loc.path }" @click="load(loc.path)">
        {{ loc.label }}
      </button>
    </div>

    <div class="picker-filter">
      <n-icon size="14"><SearchOutline /></n-icon>
      <input v-model="query" placeholder="按名称筛选…" />
      <button v-if="query" type="button" @click="query = ''">×</button>
    </div>

    <div class="picker-list">
      <div v-if="loading" class="picker-state"><n-spin size="small" /><span>正在读取…</span></div>
      <div v-else-if="error" class="picker-state error">{{ error }}</div>
      <div v-else-if="!filteredItems.length" class="picker-state">没有可显示的项目</div>
      <div
        v-for="item in filteredItems"
        :key="item.path"
        role="button"
        tabindex="0"
        class="picker-row"
        :class="{ selected: selectedPaths.includes(item.path), disabled: mode === 'directory' && item.type !== 'directory' }"
        @click="handleRowClick(item)"
        @dblclick="handleRowDblClick(item)"
        @keydown.enter.prevent="handleRowClick(item)"
      >
        <n-icon size="17" :class="item.type === 'directory' ? 'is-dir' : 'is-file'">
          <FolderOutline v-if="item.type === 'directory'" />
          <DocumentOutline v-else />
        </n-icon>
        <span class="picker-row-name">{{ item.name }}</span>
        <small v-if="item.type === 'file'" class="picker-row-size">{{ formatSize(item.size) }}</small>
        <button
          v-else-if="mode === 'directory'"
          type="button"
          class="picker-enter-btn"
          title="进入此目录"
          @click.stop="load(item.path)"
        >
          进入 ›
        </button>
        <span v-else class="picker-dir-chevron" aria-hidden="true">›</span>
      </div>
    </div>

    <template #footer>
      <div class="picker-footer">
        <span class="picker-hint">
          <template v-if="mode === 'directory'">
            {{ selectedPaths.length ? `已选：${selectedPaths[0]}` : `将使用当前目录：${currentPath}（点「进入」浏览子目录）` }}
          </template>
          <template v-else>
            {{ selectedPaths.length ? `已选 ${selectedPaths.length} 个文件` : (multiple ? "点击选择多个文件，点击文件夹进入" : "选择一个文件，点击文件夹进入") }}
          </template>
        </span>
        <div class="picker-footer-actions">
          <n-button size="small" @click="emit('update:show', false)">取消</n-button>
          <n-button size="small" type="primary" :disabled="!canConfirm" @click="confirm">
            {{ mode === "directory" && !selectedPaths.length ? "选择当前目录" : "确定" }}
          </n-button>
        </div>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { ArrowUpOutline, DocumentOutline, FolderOutline, SearchOutline } from "@vicons/ionicons5";
import { NButton, NIcon, NModal, NSpin } from "naive-ui";
import { computed, ref, watch } from "vue";
import { listLocalFiles, type LocalFileBreadcrumb, type LocalFileItem, type LocalFileVolume } from "@/api";

const props = withDefaults(defineProps<{
  show: boolean;
  mode?: "file" | "directory";
  multiple?: boolean;
  title?: string;
  initialPath?: string;
}>(), {
  mode: "file",
  multiple: false,
  title: "选择本机路径",
  initialPath: "",
});

const emit = defineEmits<{
  (e: "update:show", value: boolean): void;
  (e: "select", paths: string[]): void;
}>();

const currentPath = ref("");
const parentPath = ref("");
const homePath = ref("");
const rootPath = ref("");
const breadcrumbs = ref<LocalFileBreadcrumb[]>([]);
const volumes = ref<LocalFileVolume[]>([]);
const items = ref<LocalFileItem[]>([]);
const selectedPaths = ref<string[]>([]);
const query = ref("");
const showHidden = ref(false);
const loading = ref(false);
const error = ref("");

const quickLocations = computed(() => {
  const list: Array<{ label: string; path: string }> = [];
  if (homePath.value) list.push({ label: "主目录", path: homePath.value });
  if (rootPath.value && rootPath.value !== homePath.value) list.push({ label: "根目录", path: rootPath.value });
  for (const vol of volumes.value) {
    list.push({ label: vol.label, path: vol.path });
  }
  return list;
});

const filteredItems = computed(() => {
  const q = query.value.trim().toLowerCase();
  return items.value.filter((item) => {
    if (!showHidden.value && item.hidden) return false;
    if (props.mode === "directory" && item.type !== "directory") return false;
    if (q && !item.name.toLowerCase().includes(q)) return false;
    return true;
  });
});

const canConfirm = computed(() => {
  if (props.mode === "directory") return Boolean(selectedPaths.value.length || currentPath.value);
  return selectedPaths.value.length > 0;
});

async function load(path = "") {
  loading.value = true;
  error.value = "";
  selectedPaths.value = [];
  query.value = "";
  try {
    const res = await listLocalFiles(path);
    currentPath.value = res.path;
    parentPath.value = res.parentPath;
    homePath.value = res.homePath;
    rootPath.value = res.rootPath;
    breadcrumbs.value = res.breadcrumbs;
    items.value = res.items;
    if (Array.isArray(res.volumes)) volumes.value = res.volumes;
  } catch (err) {
    error.value = err instanceof Error ? err.message : "读取目录失败";
  } finally {
    loading.value = false;
  }
}

watch(
  () => props.show,
  (visible) => {
    if (!visible) return;
    void load(props.initialPath || currentPath.value || "");
  },
);

function handleRowClick(item: LocalFileItem) {
  if (props.mode === "directory") {
    if (item.type !== "directory") return;
    selectedPaths.value = selectedPaths.value[0] === item.path ? [] : [item.path];
    return;
  }
  if (item.type === "directory") {
    void load(item.path);
    return;
  }
  if (props.multiple) {
    selectedPaths.value = selectedPaths.value.includes(item.path)
      ? selectedPaths.value.filter((p) => p !== item.path)
      : [...selectedPaths.value, item.path];
  } else {
    selectedPaths.value = [item.path];
  }
}

function handleRowDblClick(item: LocalFileItem) {
  if (item.type === "directory") {
    void load(item.path);
  } else if (props.mode === "file") {
    selectedPaths.value = [item.path];
    confirm();
  }
}

function confirm() {
  if (props.mode === "directory") {
    const chosen = selectedPaths.value.length ? selectedPaths.value : (currentPath.value ? [currentPath.value] : []);
    if (chosen.length) emit("select", chosen);
  } else if (selectedPaths.value.length) {
    emit("select", [...selectedPaths.value]);
  }
  emit("update:show", false);
}

function formatSize(size: number) {
  if (!size) return "0 B";
  const units = ["B", "KB", "MB", "GB", "TB"];
  const unit = Math.min(Math.floor(Math.log(size) / Math.log(1024)), units.length - 1);
  return `${(size / 1024 ** unit).toLocaleString(undefined, { maximumFractionDigits: unit ? 1 : 0 })} ${units[unit]}`;
}
</script>

<style scoped>
:global(.path-picker-modal) {
  width: min(640px, 94vw) !important;
}

.picker-toolbar {
  display: flex;
  align-items: center;
  gap: 8px;
  margin-bottom: 8px;
}

.picker-nav-btn {
  width: 28px;
  height: 28px;
  padding: 0;
  display: inline-grid;
  place-items: center;
  border: 1px solid #d5e0e8;
  border-radius: 6px;
  background: #f8fafc;
  color: #364a58;
  cursor: pointer;
  flex: 0 0 auto;
}

.picker-nav-btn:disabled {
  opacity: 0.35;
  cursor: default;
}

.picker-crumbs {
  flex: 1;
  min-width: 0;
  display: flex;
  align-items: center;
  overflow-x: auto;
  white-space: nowrap;
  scrollbar-width: none;
  font-size: 12px;
}

.picker-crumbs::-webkit-scrollbar {
  display: none;
}

.picker-crumb-sep {
  color: #a6b3bc;
  margin: 0 2px;
}

.picker-crumbs button {
  border: 0;
  background: transparent;
  color: #3b5566;
  padding: 2px 4px;
  border-radius: 4px;
  cursor: pointer;
}

.picker-crumbs button:hover:not(:disabled) {
  background: #eaf1f6;
}

.picker-crumbs button:disabled {
  color: #16242f;
  font-weight: 700;
  cursor: default;
}

.picker-hidden-toggle {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  font-size: 11.5px;
  color: #627482;
  cursor: pointer;
  flex: 0 0 auto;
}

.picker-quickbar {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
  margin-bottom: 8px;
}

.picker-quickbar button {
  height: 24px;
  padding: 0 9px;
  border: 1px solid #d9e4ec;
  border-radius: 999px;
  background: #f6f9fb;
  color: #3a5060;
  font-size: 11.5px;
  cursor: pointer;
}

.picker-quickbar button.active,
.picker-quickbar button:hover {
  border-color: #2563eb;
  background: #eff6ff;
  color: #1d4ed8;
}

.picker-filter {
  display: flex;
  align-items: center;
  gap: 6px;
  padding: 5px 10px;
  border: 1px solid #dde6ed;
  border-radius: 6px;
  background: #fafcfd;
  color: #7d8e99;
  margin-bottom: 8px;
}

.picker-filter input {
  flex: 1;
  min-width: 0;
  border: 0;
  outline: none;
  background: transparent;
  font-size: 12.5px;
  color: #1e2d38;
}

.picker-filter button {
  border: 0;
  background: transparent;
  color: #7d8e99;
  cursor: pointer;
}

.picker-list {
  height: 300px;
  overflow-y: auto;
  border: 1px solid #e1e9ef;
  border-radius: 8px;
  background: #ffffff;
}

.picker-state {
  height: 100%;
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 8px;
  color: #7d8e99;
  font-size: 12.5px;
}

.picker-state.error {
  color: #c24141;
}

.picker-row {
  width: 100%;
  min-height: 34px;
  padding: 0 10px;
  display: flex;
  align-items: center;
  gap: 8px;
  border: 0;
  border-bottom: 1px solid #f0f4f7;
  background: transparent;
  color: #243642;
  font-size: 12.5px;
  text-align: left;
  cursor: pointer;
}

.picker-row:hover {
  background: #f2f7fa;
}

.picker-row.selected {
  background: #eff6ff;
  color: #1d4ed8;
  font-weight: 600;
}

.picker-row .is-dir {
  color: #2563eb;
  flex: 0 0 auto;
}

.picker-row .is-file {
  color: #6b7f8e;
  flex: 0 0 auto;
}

.picker-row-name {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.picker-row-size {
  color: #8494a0;
  font-size: 11px;
  flex: 0 0 auto;
}

.picker-enter-btn {
  padding: 3px 9px;
  border: 1px solid rgba(37, 99, 235, 0.25);
  border-radius: 5px;
  background: #ffffff;
  color: #2563eb;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
  flex: 0 0 auto;
}

.picker-enter-btn:hover {
  background: #eff6ff;
  border-color: #2563eb;
}

.picker-dir-chevron {
  color: #94a3b8;
  font-size: 16px;
  line-height: 1;
  flex: 0 0 auto;
}

.picker-footer {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
}

.picker-hint {
  font-size: 11.5px;
  color: #6a7c89;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.picker-footer-actions {
  display: flex;
  gap: 8px;
  flex: 0 0 auto;
}

@media (max-width: 640px) {
  .picker-list {
    height: min(45dvh, 300px);
    -webkit-overflow-scrolling: touch;
  }

  .picker-row {
    min-height: 40px;
  }

  .picker-enter-btn {
    min-height: 30px;
    padding: 4px 10px;
  }

  .picker-footer {
    flex-wrap: wrap;
    gap: 8px;
  }

  .picker-hint {
    flex: 1 1 100%;
    white-space: normal;
  }

  .picker-footer-actions {
    width: 100%;
    justify-content: flex-end;
  }
}
</style>
