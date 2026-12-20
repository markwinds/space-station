<template>
  <n-modal
    :show="show"
    preset="card"
    title="命令片段"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <n-tabs v-model:value="tab" type="line" animated>
      <n-tab-pane name="local" tab="本地片段">
        <div class="terminal-snippet-editor">
          <n-input v-model:value="controller.snippetDraft.name" :placeholder="namePlaceholder" />
          <n-input v-model:value="controller.snippetDraft.command" type="textarea" :rows="3" :placeholder="commandPlaceholder" />
          <n-select v-model:value="controller.snippetDraft.action" :options="actionOptions" />
          <n-checkbox v-model:checked="controller.snippetDraft.pinned">显示为终端快捷按钮</n-checkbox>
          <div class="terminal-snippet-editor-actions">
            <n-button v-if="controller.editingSnippetId.value" @click="controller.cancelSnippetEdit">取消编辑</n-button>
            <n-button type="primary" @click="controller.saveSnippet">{{ controller.editingSnippetId.value ? "保存修改" : "添加片段" }}</n-button>
          </div>
        </div>
        <div class="terminal-snippet-list">
          <p v-if="controller.snippets.value.length" class="terminal-snippet-order-hint">远程终端与串口共用此本地列表；拖动左侧手柄调整顺序。</p>
          <div
            v-for="snippet in controller.snippets.value"
            :key="snippet.id"
            class="terminal-snippet-row"
            :data-snippet-id="snippet.id"
            :class="{
              'terminal-snippet-row--dragging': controller.draggedSnippetId.value === snippet.id,
              'terminal-snippet-row--drop-before': controller.snippetDropTargetId.value === snippet.id && controller.snippetDropPosition.value === 'before',
              'terminal-snippet-row--drop-after': controller.snippetDropTargetId.value === snippet.id && controller.snippetDropPosition.value === 'after',
            }"
          >
            <button
              class="terminal-snippet-drag-handle"
              type="button"
              aria-label="拖动调整片段顺序"
              title="按住拖动排序"
              @pointerdown="controller.startSnippetPointerDrag($event, snippet.id)"
              @pointermove="controller.updateSnippetPointerDrag"
              @pointerup="controller.dropSnippetPointerDrag"
              @pointercancel="controller.cancelSnippetPointerDrag"
            >⠿</button>
            <button class="terminal-snippet-content" type="button" @click="emit('use', snippet)">
              <span class="terminal-snippet-title">
                <strong>{{ snippet.name }}</strong>
                <small>{{ snippet.action === "insert" ? "插入" : runBadgeLabel }}</small>
              </span>
              <code>{{ snippet.command }}</code>
            </button>
            <n-button
              text
              type="primary"
              :disabled="controller.sharedActionId.value === snippet.id || controller.localShareStatus(snippet) === '已共享'"
              @click="controller.storeSnippetInLibrary(snippet)"
            >{{ controller.localShareStatus(snippet) }}</n-button>
            <n-button text type="primary" @click="controller.editSnippet(snippet)">编辑</n-button>
            <n-button text type="error" @click="controller.deleteSnippet(snippet.id)">删除</n-button>
          </div>
          <p v-if="controller.snippets.value.length === 0" class="terminal-snippet-hint">还没有本地片段，可新建或从共享库添加。</p>
        </div>
      </n-tab-pane>
      <n-tab-pane name="shared" tab="共享片段库">
        <div class="terminal-shared-snippet-heading">
          <p>共享库保存在服务器；按需把单条片段添加到当前浏览器。</p>
          <n-button size="tiny" secondary :loading="controller.libraryLoading.value" @click="controller.loadSharedSnippetLibrary(true)">刷新</n-button>
        </div>
        <n-alert type="warning" :show-icon="false">共享片段对能访问本服务的客户端可见，请勿保存口令、令牌等秘密。</n-alert>
        <div class="terminal-snippet-list terminal-shared-snippet-list">
          <div v-for="snippet in controller.librarySnippets.value" :key="snippet.id" class="terminal-snippet-row">
            <div class="terminal-snippet-content">
              <span class="terminal-snippet-title">
                <strong>{{ snippet.name }}</strong>
                <small>{{ snippet.action === "insert" ? "插入" : runBadgeLabel }}</small>
              </span>
              <code>{{ snippet.command }}</code>
            </div>
            <n-button
              text
              type="primary"
              :disabled="controller.sharedActionId.value === snippet.id || controller.sharedImportStatus(snippet) === '已在本地'"
              @click="controller.addSharedSnippetToLocal(snippet)"
            >{{ controller.sharedImportStatus(snippet) }}</n-button>
            <n-popconfirm @positive-click="controller.deleteSnippetFromLibrary(snippet.id)">
              <template #trigger>
                <n-button text type="error" :disabled="controller.sharedActionId.value === snippet.id">删除</n-button>
              </template>
              只会从共享库删除，不影响各浏览器已有的本地片段。确认删除吗？
            </n-popconfirm>
          </div>
          <p v-if="controller.libraryLoading.value && controller.librarySnippets.value.length === 0" class="terminal-snippet-hint">正在读取共享片段…</p>
          <p v-else-if="controller.librarySnippets.value.length === 0" class="terminal-snippet-hint">共享库还没有片段。</p>
        </div>
      </n-tab-pane>
    </n-tabs>
  </n-modal>
</template>

<script setup lang="ts">
import { NAlert, NButton, NCheckbox, NInput, NModal, NPopconfirm, NSelect, NTabPane, NTabs } from "naive-ui";
import { computed } from "vue";
import type { CommandSnippet } from "@/utils/commandSnippets";
import type { useTerminalSnippets } from "./useTerminalSnippets";

type SnippetsController = ReturnType<typeof useTerminalSnippets>;

const props = withDefaults(defineProps<{
  show: boolean;
  controller: SnippetsController;
  namePlaceholder?: string;
  commandPlaceholder?: string;
  runBadgeLabel?: string;
  runOptionLabel?: string;
  insertOptionLabel?: string;
}>(), {
  namePlaceholder: "名称，例如：查看磁盘",
  commandPlaceholder: "df -h",
  runBadgeLabel: "执行",
  runOptionLabel: "点击直接执行",
  insertOptionLabel: "点击填入编辑框",
});

const emit = defineEmits<{
  "update:show": [value: boolean];
  use: [snippet: CommandSnippet];
}>();

const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };

const tab = computed({
  get: () => props.controller.snippetLibraryTab.value,
  set: (value) => { props.controller.snippetLibraryTab.value = value; },
});

const actionOptions = computed(() => [
  { label: props.runOptionLabel, value: "run" },
  { label: props.insertOptionLabel, value: "insert" },
]);
</script>

<style scoped>
.terminal-snippet-editor {
  display: grid;
  grid-template-columns: 1fr auto;
  align-items: center;
  gap: 10px;
}

.terminal-snippet-editor > :nth-child(2) {
  grid-column: 1 / -1;
}

.terminal-snippet-editor-actions {
  grid-column: 1 / -1;
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

.terminal-snippet-list {
  margin-top: 16px;
  display: grid;
  gap: 7px;
  max-height: 280px;
  overflow: auto;
  scrollbar-width: none;
}

.terminal-snippet-list::-webkit-scrollbar {
  display: none;
}

.terminal-snippet-order-hint {
  margin: 0 0 2px;
  color: #8fa2ae;
  font-size: 12px;
}

.terminal-shared-snippet-heading {
  margin-bottom: 10px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
}

.terminal-shared-snippet-heading p {
  margin: 0;
  color: #93a6b2;
  font-size: 12px;
  line-height: 1.5;
}

.terminal-shared-snippet-list {
  max-height: 390px;
}

.terminal-snippet-row {
  position: relative;
  padding: 8px 10px;
  display: flex;
  align-items: center;
  gap: 8px;
  border: 1px solid #2c3b46;
  border-radius: 6px;
  background: #121a20;
}

.terminal-snippet-row--dragging {
  opacity: 0.45;
}

.terminal-snippet-row--drop-before::before,
.terminal-snippet-row--drop-after::after {
  position: absolute;
  right: 4px;
  left: 4px;
  height: 2px;
  border-radius: 2px;
  background: #58b982;
  content: "";
}

.terminal-snippet-row--drop-before::before {
  top: -5px;
}

.terminal-snippet-row--drop-after::after {
  bottom: -5px;
}

.terminal-snippet-drag-handle {
  flex: 0 0 auto;
  width: 34px;
  height: 34px;
  padding: 0;
  border: 0;
  border-radius: 6px;
  background: transparent;
  color: #7c909c;
  font-size: 22px;
  line-height: 1;
  cursor: grab;
  touch-action: none;
  user-select: none;
}

.terminal-snippet-drag-handle:hover {
  background: #223039;
  color: #c7d6df;
}

.terminal-snippet-drag-handle:active {
  cursor: grabbing;
}

.terminal-snippet-content {
  min-width: 0;
  flex: 1;
  display: grid;
  gap: 4px;
  border: 0;
  background: transparent;
  color: #e2ecf1;
  text-align: left;
  cursor: pointer;
}

.terminal-snippet-title {
  display: flex;
  align-items: center;
  gap: 7px;
}

.terminal-snippet-title small {
  padding: 1px 6px;
  border-radius: 999px;
  background: #253640;
  color: #9fc4c2;
  font-size: 10px;
}

.terminal-snippet-row code {
  overflow: hidden;
  color: #93a7b4;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.terminal-snippet-hint {
  margin: 7px 0 0;
  color: #8fa2ae;
  font-size: 12px;
}

@media (max-width: 760px) {
  .terminal-snippet-row {
    align-items: flex-start;
    flex-wrap: wrap;
  }

  .terminal-snippet-row > .terminal-snippet-content {
    flex-basis: calc(100% - 50px);
  }

  .terminal-shared-snippet-list .terminal-snippet-content {
    flex-basis: 100%;
  }
}

@media (max-width: 520px) {
  .terminal-snippet-editor {
    grid-template-columns: 1fr;
  }
}
</style>
