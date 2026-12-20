<template>
  <!-- 1. Import Modal (cURL + Postman/Backup JSON) -->
  <n-modal
    :show="showImport"
    preset="card"
    title="导入请求 / 集合"
    style="width: min(680px, 94vw)"
    @update:show="emit('update:showImport', $event)"
  >
    <div class="nd-modal-tabs">
      <button
        type="button"
        class="nd-mtab"
        :class="{ active: importMode === 'curl' }"
        @click="importMode = 'curl'"
      >
        导入 cURL 命令
      </button>
      <button
        type="button"
        class="nd-mtab"
        :class="{ active: importMode === 'json' }"
        @click="importMode = 'json'"
      >
        导入 Postman / JSON 集合
      </button>
    </div>

    <div v-if="importMode === 'curl'" class="nd-modal-body">
      <p class="nd-modal-tip">
        直接粘贴从 Chrome / Edge DevTools「复制为 cURL」或终端复制的命令，解析后将在新标签页打开：
      </p>
      <textarea
        v-model="curlInput"
        class="nd-modal-textarea"
        placeholder="curl 'https://api.example.com/v1/items' -H 'Authorization: Bearer xxx' --data-raw '{&quot;name&quot;:&quot;demo&quot;}'"
        spellcheck="false"
      />
      <div class="nd-modal-footer">
        <n-button @click="emit('update:showImport', false)">取消</n-button>
        <n-button type="primary" :disabled="!curlInput.trim()" @click="handleImportCurl">
          解析并打开
        </n-button>
      </div>
    </div>

    <div v-else class="nd-modal-body">
      <div class="nd-modal-file-row">
        <p class="nd-modal-tip" style="margin: 0">
          支持 Postman Collection v2.1 / Environment JSON，或 Space Station 导出的备份文件：
        </p>
        <label class="nd-upload-label">
          选择 JSON 文件
          <input type="file" accept=".json,application/json" style="display: none" @change="handleJsonFilePick" />
        </label>
      </div>
      <textarea
        v-model="jsonInput"
        class="nd-modal-textarea"
        placeholder="粘贴 Postman Collection v2.1 或导出备份 JSON 内容…"
        spellcheck="false"
      />
      <div class="nd-modal-footer">
        <n-button @click="emit('update:showImport', false)">取消</n-button>
        <n-button type="primary" :disabled="!jsonInput.trim()" @click="handleImportJson">
          导入到工作区
        </n-button>
      </div>
    </div>
  </n-modal>

  <!-- 2. Code Snippet Modal -->
  <n-modal
    :show="showCode"
    preset="card"
    title="生成请求代码"
    style="width: min(720px, 94vw)"
    @update:show="emit('update:showCode', $event)"
  >
    <div class="nd-code-top">
      <div class="nd-modal-tabs" style="margin-bottom: 0; border-bottom: none">
        <button
          v-for="t in codeTargets"
          :key="t.value"
          type="button"
          class="nd-mtab"
          :class="{ active: codeTarget === t.value }"
          @click="codeTarget = t.value"
        >
          {{ t.label }}
        </button>
      </div>
      <n-button size="small" type="primary" @click="copyCodeSnippet">复制代码</n-button>
    </div>
    <pre class="nd-code-pre">{{ generatedCode }}</pre>
  </n-modal>

  <!-- 3. Environment Manager Modal -->
  <n-modal
    :show="showEnv"
    preset="card"
    title="环境变量管理"
    style="width: min(860px, 96vw)"
    @update:show="emit('update:showEnv', $event)"
  >
    <div class="nd-env-layout">
      <!-- Env List -->
      <div class="nd-env-list">
        <button type="button" class="nd-env-add-btn" @click="createNewEnv">+ 新建环境</button>
        <div
          v-for="env in environments"
          :key="env.id"
          class="nd-env-item"
          :class="{ active: selectedEnvId === env.id }"
          @click="selectEnv(env)"
        >
          <span class="nd-env-name">{{ env.name }}</span>
          <span v-if="env.isGlobal" class="nd-env-tag">全局</span>
          <button
            v-else
            type="button"
            class="nd-env-del"
            title="删除环境"
            @click.stop="emit('delete-env', env)"
          >
            ×
          </button>
        </div>
      </div>

      <!-- Env Editor -->
      <div v-if="editingEnv" class="nd-env-editor">
        <div class="nd-env-editor-head">
          <input
            v-model="editingEnv.name"
            type="text"
            class="nd-env-name-input"
            :disabled="editingEnv.isGlobal"
            placeholder="环境名称，例如 开发环境"
          />
          <n-button type="primary" size="small" :loading="savingEnv" @click="saveEditingEnv">
            保存环境
          </n-button>
        </div>
        <p class="nd-modal-tip" style="margin: 0 0 8px">
          使用 <code v-pre>{{变量名}}</code> 引用；内置动态变量：<code v-pre>{{$timestamp}}</code>、<code v-pre>{{$isoTimestamp}}</code>、<code v-pre>{{$uuid}}</code>、<code v-pre>{{$randomInt}}</code>。当前环境优先覆盖全局变量。
        </p>

        <div class="nd-env-table-wrap">
          <table class="nd-env-table">
            <thead>
              <tr>
                <th style="width: 32px; text-align: center">✓</th>
                <th style="width: 28%">变量名</th>
                <th>变量值</th>
                <th style="width: 66px; text-align: center">密钥</th>
                <th style="width: 34px" />
              </tr>
            </thead>
            <tbody>
              <tr v-for="(v, idx) in editingEnv.variables" :key="v.id">
                <td style="text-align: center">
                  <input v-model="v.enabled" type="checkbox" />
                </td>
                <td>
                  <input v-model="v.key" type="text" class="nd-env-cell-input" placeholder="例如 baseUrl" spellcheck="false" />
                </td>
                <td>
                  <input
                    v-model="v.value"
                    :type="v.secret && !revealedVarIds[v.id] ? 'password' : 'text'"
                    class="nd-env-cell-input"
                    placeholder="变量值"
                    spellcheck="false"
                  />
                </td>
                <td style="text-align: center">
                  <label class="nd-secret-toggle" title="勾选后默认掩码隐藏">
                    <input v-model="v.secret" type="checkbox" />
                    <button
                      v-if="v.secret"
                      type="button"
                      class="nd-mini-eye"
                      @click="revealedVarIds[v.id] = !revealedVarIds[v.id]"
                    >
                      {{ revealedVarIds[v.id] ? "隐" : "显" }}
                    </button>
                  </label>
                </td>
                <td style="text-align: center">
                  <button type="button" class="nd-env-del" @click="removeEnvVar(idx)">×</button>
                </td>
              </tr>
            </tbody>
          </table>
        </div>
        <div class="nd-env-add-row">
          <button type="button" class="nd-text-link" @click="addEnvVar">+ 添加变量</button>
        </div>
      </div>
    </div>
  </n-modal>

  <!-- 4. Save Request / Rename Modal -->
  <n-modal
    :show="showSaveRequest"
    preset="card"
    :title="saveRequestTitle"
    style="width: min(460px, 92vw)"
    @update:show="emit('update:showSaveRequest', $event)"
  >
    <div class="nd-form-stack">
      <label class="nd-flabel">
        <span>接口名称</span>
        <input
          v-model="saveReqName"
          type="text"
          class="nd-finput"
          placeholder="例如 获取用户信息"
          @keydown.enter.prevent="confirmSaveRequest"
        />
      </label>
      <label class="nd-flabel">
        <span>所属目录</span>
        <select v-model="saveReqCollectionId" class="nd-finput">
          <option value="">根目录（不分组）</option>
          <option v-for="opt in folderOptions" :key="opt.id" :value="opt.id">
            {{ opt.label }}
          </option>
        </select>
      </label>
      <div class="nd-modal-footer">
        <n-button @click="emit('update:showSaveRequest', false)">取消</n-button>
        <n-button type="primary" :disabled="!saveReqName.trim()" @click="confirmSaveRequest">确定保存</n-button>
      </div>
    </div>
  </n-modal>

  <!-- 5. Create / Rename Folder Modal -->
  <n-modal
    :show="showFolderModal"
    preset="card"
    :title="folderModalEditing ? '重命名目录' : '新建目录'"
    style="width: min(420px, 92vw)"
    @update:show="emit('update:showFolderModal', $event)"
  >
    <div class="nd-form-stack">
      <label class="nd-flabel">
        <span>目录名称</span>
        <input
          v-model="folderNameInput"
          type="text"
          class="nd-finput"
          placeholder="例如 用户服务 API"
          @keydown.enter.prevent="confirmFolderModal"
        />
      </label>
      <div class="nd-modal-footer">
        <n-button @click="emit('update:showFolderModal', false)">取消</n-button>
        <n-button type="primary" :disabled="!folderNameInput.trim()" @click="confirmFolderModal">确定</n-button>
      </div>
    </div>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NModal, useMessage } from "naive-ui";
import { computed, reactive, ref, watch } from "vue";
import { writeClipboard } from "@/utils/clipboard";
import { generateCodeSnippet, type CodeSnippetTarget } from "./codeGenerator";
import { parseCurlCommand } from "./curlParser";
import { parseImportJson, type ParsedImportBundle } from "./postmanImport";
import {
  createEmptyEnvVariable,
  type NetDebugCollection,
  type NetDebugEnvironment,
  type NetDebugRequestDraft,
} from "./types";

const props = defineProps<{
  showImport: boolean;
  showCode: boolean;
  showEnv: boolean;
  envModalCreateMode?: boolean;
  showSaveRequest: boolean;
  saveRequestTitle: string;
  saveRequestInitialName: string;
  saveRequestInitialCollectionId: string;
  showFolderModal: boolean;
  folderModalEditing: boolean;
  folderModalInitialName: string;
  collections: NetDebugCollection[];
  environments: NetDebugEnvironment[];
  activeEnvId: string;
  currentDraft: NetDebugRequestDraft | null;
  resolvedVars: Record<string, string>;
}>();

const emit = defineEmits<{
  (e: "update:showImport", v: boolean): void;
  (e: "update:showCode", v: boolean): void;
  (e: "update:showEnv", v: boolean): void;
  (e: "update:showSaveRequest", v: boolean): void;
  (e: "update:showFolderModal", v: boolean): void;
  (e: "import-curl", draft: NetDebugRequestDraft): void;
  (e: "import-bundle", bundle: ParsedImportBundle): void;
  (e: "save-env", env: NetDebugEnvironment, done: () => void): void;
  (e: "delete-env", env: NetDebugEnvironment): void;
  (e: "confirm-save-request", payload: { name: string; collectionId: string }): void;
  (e: "confirm-folder", name: string): void;
}>();

const message = useMessage();

// Import state
const importMode = ref<"curl" | "json">("curl");
const curlInput = ref("");
const jsonInput = ref("");

// Code snippet state
const codeTarget = ref<CodeSnippetTarget>("curl");
const codeTargets: Array<{ value: CodeSnippetTarget; label: string }> = [
  { value: "curl", label: "cURL" },
  { value: "fetch", label: "JavaScript Fetch" },
  { value: "axios", label: "Axios" },
  { value: "python", label: "Python Requests" },
];

const generatedCode = computed(() => {
  if (!props.currentDraft) return "";
  return generateCodeSnippet(props.currentDraft, codeTarget.value, props.resolvedVars);
});

// Env manager state
const selectedEnvId = ref("global");
const editingEnv = ref<NetDebugEnvironment | null>(null);
const savingEnv = ref(false);
const revealedVarIds = reactive<Record<string, boolean>>({});
let pendingCreatePrevIds: Set<string> | null = null;
let pendingCreateName = "";

// Save request modal state
const saveReqName = ref("");
const saveReqCollectionId = ref("");

// Folder modal state
const folderNameInput = ref("");

watch(
  () => props.showImport,
  (open) => {
    if (open) {
      curlInput.value = "";
      jsonInput.value = "";
    }
  },
);

watch(
  () => props.showEnv,
  (open) => {
    if (open) {
      if (props.envModalCreateMode) {
        createNewEnv();
        return;
      }
      const target =
        props.environments.find((e) => e.id === props.activeEnvId) ||
        props.environments[0] ||
        null;
      if (target) selectEnv(target);
    }
  },
);

watch(
  () => props.environments,
  (list) => {
    if (!props.showEnv) return;
    if (selectedEnvId.value === "") {
      if (pendingCreatePrevIds) {
        const created =
          list.find((e) => !pendingCreatePrevIds!.has(e.id)) ||
          list.find((e) => !e.isGlobal && e.name === pendingCreateName);
        if (created) {
          pendingCreatePrevIds = null;
          pendingCreateName = "";
          selectEnv(created);
          return;
        }
      }
      // Keep the unsaved new-environment draft open instead of jumping back to list[0]
      if (editingEnv.value && editingEnv.value.id === "") return;
    }
    const match = list.find((e) => e.id === selectedEnvId.value);
    if (match) {
      editingEnv.value = JSON.parse(JSON.stringify(match));
    } else if (list[0]) {
      selectEnv(list[0]);
    }
  },
  { deep: true },
);

watch(
  () => props.showSaveRequest,
  (open) => {
    if (open) {
      saveReqName.value = props.saveRequestInitialName || "新建请求";
      saveReqCollectionId.value = props.saveRequestInitialCollectionId || "";
    }
  },
);

watch(
  () => props.showFolderModal,
  (open) => {
    if (open) {
      folderNameInput.value = props.folderModalInitialName || "";
    }
  },
);

const folderOptions = computed(() => {
  const byParent = new Map<string, NetDebugCollection[]>();
  const validIds = new Set(props.collections.map((c) => c.id));
  for (const col of props.collections) {
    const pid = validIds.has(col.parentId) ? col.parentId : "";
    const arr = byParent.get(pid) || [];
    arr.push(col);
    byParent.set(pid, arr);
  }
  const out: Array<{ id: string; label: string }> = [];
  const walk = (pid: string, prefix: string) => {
    for (const col of byParent.get(pid) || []) {
      out.push({ id: col.id, label: prefix + col.name });
      walk(col.id, prefix + "　");
    }
  };
  walk("", "");
  return out;
});

function handleImportCurl() {
  try {
    const draft = parseCurlCommand(curlInput.value);
    emit("import-curl", draft);
    emit("update:showImport", false);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "cURL 解析失败");
  }
}

function handleJsonFilePick(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  const reader = new FileReader();
  reader.onload = () => {
    jsonInput.value = String(reader.result || "");
  };
  reader.readAsText(file);
}

function handleImportJson() {
  try {
    const bundle = parseImportJson(jsonInput.value);
    emit("import-bundle", bundle);
    emit("update:showImport", false);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "JSON 导入解析失败");
  }
}

async function copyCodeSnippet() {
  const ok = await writeClipboard(generatedCode.value);
  if (ok) message.success("代码已复制");
  else message.error("复制失败，请手动复制");
}

function selectEnv(env: NetDebugEnvironment) {
  selectedEnvId.value = env.id;
  editingEnv.value = JSON.parse(JSON.stringify(env));
}

function createNewEnv() {
  const draft: NetDebugEnvironment = {
    id: "",
    name: `环境 ${props.environments.length}`,
    isGlobal: false,
    variables: [createEmptyEnvVariable()],
  };
  selectedEnvId.value = "";
  editingEnv.value = draft;
}

function addEnvVar() {
  if (!editingEnv.value) return;
  editingEnv.value.variables.push(createEmptyEnvVariable());
}

function removeEnvVar(idx: number) {
  if (!editingEnv.value) return;
  editingEnv.value.variables.splice(idx, 1);
}

function saveEditingEnv() {
  if (!editingEnv.value) return;
  if (!editingEnv.value.name.trim()) {
    message.warning("请输入环境名称");
    return;
  }
  savingEnv.value = true;
  const cleaned: NetDebugEnvironment = {
    ...editingEnv.value,
    name: editingEnv.value.name.trim(),
    variables: editingEnv.value.variables.filter((v) => v.key.trim() || v.value.trim()),
  };
  if (!cleaned.id) {
    pendingCreatePrevIds = new Set(props.environments.map((e) => e.id));
    pendingCreateName = cleaned.name;
  } else {
    pendingCreatePrevIds = null;
    pendingCreateName = "";
  }
  emit("save-env", cleaned, () => {
    savingEnv.value = false;
  });
}

function confirmSaveRequest() {
  if (!saveReqName.value.trim()) return;
  emit("confirm-save-request", {
    name: saveReqName.value.trim(),
    collectionId: saveReqCollectionId.value,
  });
}

function confirmFolderModal() {
  if (!folderNameInput.value.trim()) return;
  emit("confirm-folder", folderNameInput.value.trim());
}
</script>

<style scoped>
.nd-modal-tabs {
  display: flex;
  gap: 6px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
  margin-bottom: 12px;
}

.nd-mtab {
  border: none;
  background: transparent;
  padding: 7px 12px;
  font-size: 13px;
  font-weight: 500;
  color: #64748b;
  cursor: pointer;
  border-bottom: 2px solid transparent;
}

.nd-mtab.active {
  color: #2563eb;
  font-weight: 600;
  border-bottom-color: #2563eb;
}

.nd-modal-body {
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.nd-modal-tip {
  margin: 0;
  font-size: 12.5px;
  color: #64748b;
  line-height: 1.5;
}

.nd-modal-tip code {
  background: #f1f5f9;
  padding: 1px 4px;
  border-radius: 3px;
  font-size: 11.5px;
}

.nd-modal-file-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.nd-upload-label {
  padding: 4px 10px;
  border: 1px solid rgba(37, 99, 235, 0.35);
  border-radius: 6px;
  background: #eff6ff;
  color: #2563eb;
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
  flex-shrink: 0;
}

.nd-modal-textarea {
  width: 100%;
  min-height: 200px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 8px;
  padding: 10px 12px;
  font-size: 12.5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  resize: vertical;
  outline: none;
}

.nd-modal-textarea:focus {
  border-color: #2563eb;
}

.nd-modal-footer {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
  margin-top: 6px;
}

.nd-code-top {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
  margin-bottom: 12px;
  padding-bottom: 4px;
}

.nd-code-pre {
  margin: 0;
  padding: 12px 14px;
  border-radius: 8px;
  background: #0f172a;
  color: #e2e8f0;
  font-size: 12.5px;
  line-height: 1.55;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  max-height: 420px;
  overflow: auto;
  white-space: pre;
}

.nd-env-layout {
  display: grid;
  grid-template-columns: 190px 1fr;
  gap: 14px;
  min-height: 360px;
}

.nd-env-list {
  display: flex;
  flex-direction: column;
  gap: 4px;
  border-right: 1px solid rgba(48, 67, 86, 0.12);
  padding-right: 12px;
}

.nd-env-add-btn {
  height: 32px;
  border: 1px dashed rgba(37, 99, 235, 0.45);
  border-radius: 6px;
  background: #eff6ff;
  color: #2563eb;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
  margin-bottom: 6px;
}

.nd-env-item {
  display: flex;
  align-items: center;
  gap: 6px;
  padding: 7px 9px;
  border-radius: 6px;
  cursor: pointer;
  font-size: 13px;
  color: #334155;
}

.nd-env-item:hover {
  background: #f1f5f9;
}

.nd-env-item.active {
  background: rgba(37, 99, 235, 0.1);
  color: #1d4ed8;
  font-weight: 600;
}

.nd-env-name {
  flex: 1;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.nd-env-tag {
  font-size: 10.5px;
  background: #e2e8f0;
  color: #475569;
  padding: 1px 5px;
  border-radius: 4px;
}

.nd-env-del {
  border: none;
  background: transparent;
  color: #94a3b8;
  font-size: 15px;
  cursor: pointer;
  padding: 0 4px;
}

.nd-env-del:hover {
  color: #dc2626;
}

.nd-env-editor {
  display: flex;
  flex-direction: column;
  min-width: 0;
}

.nd-env-editor-head {
  display: flex;
  align-items: center;
  gap: 10px;
  margin-bottom: 8px;
}

.nd-env-name-input {
  flex: 1;
  height: 32px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 6px;
  padding: 0 10px;
  font-size: 13.5px;
  font-weight: 600;
  outline: none;
}

.nd-env-name-input:disabled {
  background: #f1f5f9;
  color: #475569;
}

.nd-env-table-wrap {
  flex: 1;
  max-height: 290px;
  overflow: auto;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 6px;
}

.nd-env-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 12.5px;
}

.nd-env-table th {
  position: sticky;
  top: 0;
  background: #f8fafc;
  color: #475569;
  padding: 6px 8px;
  text-align: left;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-env-table td {
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
  padding: 0;
}

.nd-env-cell-input {
  width: 100%;
  border: none;
  outline: none;
  padding: 7px 8px;
  font-size: 12.5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.nd-secret-toggle {
  display: inline-flex;
  align-items: center;
  gap: 4px;
}

.nd-mini-eye {
  border: none;
  background: #f1f5f9;
  color: #475569;
  font-size: 11px;
  padding: 1px 4px;
  border-radius: 3px;
  cursor: pointer;
}

.nd-env-add-row {
  padding-top: 8px;
}

.nd-text-link {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12.5px;
  font-weight: 500;
  cursor: pointer;
  padding: 2px 4px;
}

.nd-form-stack {
  display: flex;
  flex-direction: column;
  gap: 12px;
}

.nd-flabel {
  display: flex;
  flex-direction: column;
  gap: 5px;
  font-size: 13px;
  font-weight: 500;
  color: #334155;
}

.nd-finput {
  height: 36px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 6px;
  padding: 0 10px;
  font-size: 13px;
  outline: none;
  background: #ffffff;
}

.nd-finput:focus {
  border-color: #2563eb;
}

@media (max-width: 680px) {
  .nd-env-layout {
    grid-template-columns: 1fr;
  }

  .nd-env-list {
    border-right: none;
    border-bottom: 1px solid rgba(48, 67, 86, 0.12);
    padding-right: 0;
    padding-bottom: 10px;
  }
}
</style>
