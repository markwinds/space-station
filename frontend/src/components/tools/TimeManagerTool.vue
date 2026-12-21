<template>
  <div class="time-manager" :style="mobileViewportStyle">
    <section
      v-show="viewMode === 'map'"
      class="tm-canvas-shell"
      @pointerdown.capture="recordCanvasPointer"
      @pointerup.capture="clearSelectionOnBlankTap"
      @click="captureExpandedNodeState"
    >
      <div ref="mindContainerRef" class="tm-mind-elixir"></div>
    </section>

    <section v-if="viewMode === 'calendar'" class="tm-calendar-surface">
      <div class="tm-calendar-toolbar">
        <n-radio-group v-model:value="calendarMode" size="small">
          <n-radio-button value="month">月</n-radio-button>
          <n-radio-button value="week">周</n-radio-button>
          <n-radio-button value="day">日</n-radio-button>
        </n-radio-group>
        <n-button-group>
          <n-button tertiary @click="shiftCalendar(-1)">
            <template #icon><n-icon><ChevronBackOutline /></n-icon></template>
          </n-button>
          <n-button tertiary @click="calendarCursor = startOfDay(new Date())">今天</n-button>
          <n-button tertiary @click="shiftCalendar(1)">
            <template #icon><n-icon><ChevronForwardOutline /></n-icon></template>
          </n-button>
        </n-button-group>
        <strong>{{ calendarTitle }}</strong>
      </div>
      <div class="tm-calendar-grid" :class="`mode-${calendarMode}`">
        <article v-for="day in calendarDays" :key="day.key" class="tm-day-cell" :class="{ today: day.isToday }">
          <header>
            <span>{{ day.label }}</span>
            <small>{{ day.tasks.length }}</small>
          </header>
          <button
            v-for="task in day.tasks"
            :key="task.id"
            type="button"
            class="tm-calendar-task"
            :class="{ done: task.completed, 'has-icon': task.icon }"
            @click="openTask(task.id)"
          >
            <time>{{ formatTime(task.scheduledAt) }}</time>
            <span v-if="task.icon" class="tm-calendar-task-icon" aria-hidden="true">{{ task.icon }}</span>
            <span class="tm-calendar-task-title">{{ task.title }}</span>
          </button>
          <button
            v-if="calendarMode !== 'day' && day.tasks.length > 3"
            type="button"
            class="tm-calendar-more"
            @click="openCalendarDay(day.date)"
          >
            +{{ day.tasks.length - 3 }}
          </button>
        </article>
      </div>
    </section>

    <header class="tm-floating-top">
      <div class="tm-toolbar">
        <n-button tertiary circle title="返回工作台" aria-label="返回工作台" @click="goHome">
          <template #icon><n-icon><ChevronBackOutline /></n-icon></template>
        </n-button>
        <n-popover
          v-model:show="boardMenuOpen"
          trigger="click"
          placement="bottom-start"
          :show-arrow="false"
        >
          <template #trigger>
            <n-button class="tm-board-trigger" tertiary title="切换计划表">
              <template #icon><n-icon><LayersOutline /></n-icon></template>
              <span class="tm-board-trigger-name">{{ activeBoard?.name || "未命名计划表" }}</span>
              <n-icon class="tm-board-trigger-caret"><ChevronDownOutline /></n-icon>
            </n-button>
          </template>
          <div class="tm-board-menu">
            <div class="tm-board-menu-header">
              <strong>计划表</strong>
              <small>{{ state.boards.length }} 个</small>
            </div>
            <div class="tm-board-list">
              <div
                v-for="board in state.boards"
                :key="board.id"
                class="tm-board-item"
                :class="{ active: board.id === state.activeBoardId }"
              >
                <template v-if="editingBoardId === board.id">
                  <n-input
                    ref="boardRenameInput"
                    v-model:value="editingBoardName"
                    size="small"
                    placeholder="计划表名称"
                    @keydown.enter.prevent="commitBoardRename"
                    @keydown.esc.prevent="cancelBoardRename"
                  />
                  <n-button size="tiny" type="primary" :disabled="!editingBoardName.trim()" @click="commitBoardRename">
                    保存
                  </n-button>
                  <n-button size="tiny" quaternary @click="cancelBoardRename">取消</n-button>
                </template>
                <template v-else>
                  <button class="tm-board-item-main" type="button" @click="switchBoard(board.id)">
                    <span class="tm-board-item-name">{{ board.name || "未命名计划表" }}</span>
                    <small>{{ boardTaskCount(board.id) }} 项</small>
                  </button>
                  <n-button quaternary size="tiny" title="导出该计划表 (JSON)" @click.stop="exportBoard(board.id)">
                    <template #icon><n-icon><DownloadOutline /></n-icon></template>
                  </n-button>
                  <n-button quaternary size="tiny" title="重命名" @click.stop="startBoardRename(board.id)">
                    <template #icon><n-icon><CreateOutline /></n-icon></template>
                  </n-button>
                  <n-popconfirm
                    :disabled="state.boards.length <= 1"
                    positive-text="删除"
                    negative-text="取消"
                    @positive-click="deleteBoard(board.id)"
                  >
                    <template #trigger>
                      <n-button
                        quaternary
                        size="tiny"
                        type="error"
                        :disabled="state.boards.length <= 1"
                        :title="state.boards.length <= 1 ? '至少保留一个计划表' : '删除计划表'"
                        @click.stop
                      >
                        <template #icon><n-icon><TrashOutline /></n-icon></template>
                      </n-button>
                    </template>
                    确定删除“{{ board.name || "未命名计划表" }}”及其全部任务吗？
                  </n-popconfirm>
                </template>
              </div>
            </div>
            <n-input-group>
              <n-input
                v-model:value="newBoardName"
                size="small"
                placeholder="新计划表名称"
                @keydown.enter.prevent="createBoard"
              />
              <n-button size="small" type="primary" :disabled="!newBoardName.trim()" @click="createBoard">
                新建
              </n-button>
            </n-input-group>
            <div class="tm-board-menu-io">
              <n-button size="small" secondary @click="triggerImportFile">
                <template #icon><n-icon><CloudUploadOutline /></n-icon></template>
                导入 JSON
              </n-button>
              <n-button size="small" secondary @click="exportAllData">
                <template #icon><n-icon><DownloadOutline /></n-icon></template>
                导出全部
              </n-button>
              <input
                ref="importFileInput"
                class="tm-hidden-file-input"
                type="file"
                accept=".json,application/json"
                @change="handleImportFileSelected"
              />
            </div>
          </div>
        </n-popover>
        <n-input v-model:value="keyword" clearable placeholder="查找" class="tm-search">
          <template #prefix><n-icon><SearchOutline /></n-icon></template>
        </n-input>
        <n-button tertiary circle title="撤销" :disabled="viewMode !== 'map'" @click="undo">
          <template #icon><n-icon><ArrowUndoOutline /></n-icon></template>
        </n-button>
        <n-button tertiary circle title="重做" :disabled="viewMode !== 'map'" @click="redo">
          <template #icon><n-icon><ArrowRedoOutline /></n-icon></template>
        </n-button>
        <n-button tertiary circle title="居中" :disabled="viewMode !== 'map'" @click="centerMind">
          <template #icon><n-icon><LocateOutline /></n-icon></template>
        </n-button>
        <n-button
          tertiary
          circle
          :type="isFiltered ? 'primary' : 'default'"
          title="过滤器"
          @click="togglePanel('filters')"
        >
          <template #icon><n-icon><FunnelOutline /></n-icon></template>
        </n-button>
        <n-button
          tertiary
          circle
          :type="viewMode === 'calendar' ? 'primary' : 'default'"
          :title="viewMode === 'calendar' ? '返回脑图' : '日历'"
          @click="toggleCalendarView"
        >
          <template #icon><n-icon><CalendarOutline /></n-icon></template>
        </n-button>
        <n-popover trigger="click" placement="bottom-end" :show-arrow="false">
          <template #trigger>
            <n-button class="tm-desktop-settings" tertiary circle title="桌面端设置">
              <template #icon><n-icon><SettingsOutline /></n-icon></template>
            </n-button>
          </template>
          <div class="tm-settings-popover">
            <strong>桌面端交互</strong>
            <n-checkbox v-model:checked="state.settings.openDetailsOnNodeClick">
              点击节点后自动打开详情
            </n-checkbox>
            <p>关闭时点击节点只会选中，仍可通过底部“详情”按钮打开。</p>
          </div>
        </n-popover>
        <button type="button" class="ss-cmdp-trigger" title="快速搜索工具 (⌘K)" aria-label="快速搜索工具" @click="openCommandPalette">
          <n-icon size="14"><SearchOutline /></n-icon>
          <kbd>⌘K</kbd>
        </button>
      </div>
    </header>

    <div v-if="viewMode === 'map'" class="tm-floating-bottom" @pointerdown.stop @pointerup.stop @click.stop>
      <n-button v-if="!selectedTaskId" size="small" tertiary @click="addTask(null)">
        <template #icon><n-icon><AddOutline /></n-icon></template>
        新任务
      </n-button>
      <n-button v-if="selectedTaskId" size="small" tertiary @click="addTask(selectedTaskId)">
        <template #icon><n-icon><AddOutline /></n-icon></template>
        子任务
      </n-button>
      <n-button
        v-if="selectedTask"
        size="small"
        tertiary
        :title="selectedTask.completed ? '标记未完成' : '标记完成'"
        @click="toggleSelectedTaskCompleted"
      >
        <template #icon>
          <n-icon>
            <CheckmarkCircleOutline v-if="selectedTask.completed" />
            <EllipseOutline v-else />
          </n-icon>
        </template>
      </n-button>
      <n-button v-if="selectedTaskId" size="small" tertiary @click="openTaskEditor">
        <template #icon><n-icon><CreateOutline /></n-icon></template>
        详情
      </n-button>
      <n-button v-if="selectedTaskId" size="small" tertiary type="error" @click="deleteTask(selectedTaskId)">
        <template #icon><n-icon><TrashOutline /></n-icon></template>
        删除
      </n-button>
    </div>

    <div v-if="activePanel" class="tm-drawer-backdrop" @click="activePanel = null" />

    <aside class="tm-drawer" :class="{ open: activePanel === 'filters' }">
      <div class="tm-drawer-header">
        <strong>过滤器</strong>
        <n-button quaternary circle @click="activePanel = null">
          <template #icon><n-icon><CloseOutline /></n-icon></template>
        </n-button>
      </div>
      <div class="tm-drawer-body" @focusin="handleDrawerFocusIn">
        <n-select
          v-model:value="activeFilterId"
          clearable
          placeholder="应用已保存过滤器"
          :options="savedFilterOptions"
        />
        <n-input v-model:value="draftFilterName" placeholder="过滤器名称" />
        <n-radio-group v-model:value="draftFilter.logic" size="small">
          <n-radio-button value="all">且</n-radio-button>
          <n-radio-button value="any">或</n-radio-button>
        </n-radio-group>
        <n-select
          v-model:value="draftFilter.nodeId"
          clearable
          filterable
          placeholder="只看某个节点下面"
          :options="nodeOptions"
        />
        <div class="tm-condition-list">
          <div v-for="condition in draftFilter.conditions" :key="condition.id" class="tm-condition-row">
            <n-select v-model:value="condition.field" :options="conditionFieldOptions" @update:value="resetCondition(condition)" />
            <n-select v-model:value="condition.operator" :options="operatorOptions(condition.field)" />
            <n-select
              v-if="condition.field === 'tag'"
              :value="conditionSelectValue(condition)"
              clearable
              :options="tagOptions"
              placeholder="标签"
              @update:value="condition.value = $event || ''"
            />
            <n-select
              v-else-if="condition.field === 'completed'"
              :value="conditionSelectValue(condition)"
              :options="completedOptions"
              @update:value="condition.value = $event || 'false'"
            />
            <n-date-picker
              v-else-if="condition.field === 'scheduledAt'"
              :value="dateValue(condition.value)"
              type="datetime"
              clearable
              @update:value="condition.value = $event ? new Date($event).toISOString() : ''"
            />
            <n-input
              v-else
              :value="String(condition.value ?? '')"
              placeholder="关键字"
              @update:value="condition.value = $event"
            />
            <n-button tertiary type="error" title="删除条件" @click="removeCondition(condition.id)">
              <template #icon><n-icon><TrashOutline /></n-icon></template>
            </n-button>
          </div>
        </div>
        <div class="tm-row-actions">
          <n-button tertiary @click="clearFilters">清除过滤</n-button>
          <n-button tertiary @click="addCondition">添加条件</n-button>
          <n-button type="primary" :disabled="!draftFilterName.trim()" @click="saveFilter">保存</n-button>
        </div>
        <div class="tm-saved-list">
          <button
            v-for="filter in state.filters"
            :key="filter.id"
            class="tm-saved-filter"
            :class="{ active: activeFilterId === filter.id }"
            @click="applyFilter(filter.id)"
          >
            <span>{{ filter.name }}</span>
            <n-button quaternary size="tiny" type="error" @click.stop="confirmDeleteFilter(filter.id)">
              <template #icon><n-icon><CloseOutline /></n-icon></template>
            </n-button>
          </button>
        </div>
      </div>
    </aside>

    <aside class="tm-drawer tm-drawer--right" :class="{ open: activePanel === 'editor' }">
      <div class="tm-drawer-header">
        <strong>任务详情</strong>
        <n-button quaternary circle @click="activePanel = null">
          <template #icon><n-icon><CloseOutline /></n-icon></template>
        </n-button>
      </div>
      <div v-if="selectedTask" class="tm-drawer-body" @focusin="handleDrawerFocusIn">
        <div class="tm-task-title-row">
          <n-popover
            v-model:show="iconPickerOpen"
            trigger="click"
            placement="bottom-start"
            :show-arrow="false"
          >
            <template #trigger>
              <button class="tm-task-icon-button" type="button" :title="selectedTask.icon ? '更换任务图标' : '添加任务图标'">
                <span v-if="selectedTask.icon" aria-hidden="true">{{ selectedTask.icon }}</span>
                <n-icon v-else><AddOutline /></n-icon>
              </button>
            </template>
            <div class="tm-icon-picker">
              <div class="tm-icon-picker-header">
                <strong>选择任务图标</strong>
                <n-button v-if="selectedTask.icon" quaternary size="tiny" @click="chooseTaskIcon('')">清除</n-button>
              </div>
              <section v-for="group in taskIconGroups" :key="group.name" class="tm-icon-group">
                <small>{{ group.name }}</small>
                <div class="tm-icon-grid">
                  <button
                    v-for="icon in group.icons"
                    :key="icon"
                    type="button"
                    :class="{ selected: selectedTask.icon === icon }"
                    :aria-label="`选择图标 ${icon}`"
                    @click="chooseTaskIcon(icon)"
                  >
                    {{ icon }}
                  </button>
                </div>
              </section>
            </div>
          </n-popover>
          <n-input
            ref="taskTitleInput"
            :value="selectedTask.title"
            placeholder="任务标题"
            @update:value="updateTaskTitle(selectedTask.id, $event)"
          />
        </div>
        <button
          class="tm-detail-toggle"
          type="button"
          :aria-expanded="detailsExpanded"
          @click="detailsExpanded = !detailsExpanded"
        >
          <span class="tm-detail-toggle-label">
            <n-icon :class="{ expanded: detailsExpanded }"><ChevronDownOutline /></n-icon>
            {{ detailsExpanded ? "收起详细配置" : "展开详细配置" }}
          </span>
        </button>
        <div class="tm-detail-options" :class="{ expanded: detailsExpanded }">
          <n-checkbox :checked="selectedTask.completed" @update:checked="toggleTask(selectedTask.id, $event)">
            已完成
          </n-checkbox>
          <n-date-picker
            :value="dateValue(selectedTask.scheduledAt)"
            type="datetime"
            clearable
            :actions="['now', 'confirm']"
            @update:value="updateTask(selectedTask.id, { scheduledAt: $event ? new Date($event).toISOString() : '' })"
          />
          <n-select
            :value="selectedTask.tagIds"
            multiple
            clearable
            placeholder="标签"
            :options="tagOptions"
            @update:value="updateTask(selectedTask.id, { tagIds: $event })"
          />
          <n-input-group>
            <n-input v-model:value="newTagName" placeholder="新增标签" @keydown.enter.prevent="addTag" />
            <n-button type="primary" @click="addTag">添加</n-button>
          </n-input-group>
          <div class="tm-tag-list">
            <span v-for="tag in state.tags" :key="tag.id" class="tm-tag" :style="{ '--tag-color': tag.color }">
              {{ tag.name }}
              <button type="button" aria-label="删除标签" @click="confirmDeleteTag(tag.id)">×</button>
            </span>
          </div>
          <n-input
            :value="selectedTask.notes"
            type="textarea"
            placeholder="备注"
            @update:value="updateTaskNotes(selectedTask.id, $event)"
          />
        </div>
      </div>
      <div v-else class="tm-empty-state">
        选择一个节点后编辑任务。
      </div>
    </aside>

    <div
      v-if="completionEffect"
      :key="completionEffect.id"
      class="tm-completion-effect"
      :style="{ left: `${completionEffect.x}px`, top: `${completionEffect.y}px` }"
      aria-hidden="true"
    >
      <span>✓</span>
    </div>

    <n-modal
      v-model:show="importDialog.show"
      preset="card"
      :title="importDialog.scope === 'board' ? '导入计划表' : '导入时间管理器数据'"
      style="width: min(460px, 92vw)"
      :mask-closable="false"
    >
      <div v-if="importDialog.show" class="tm-import-dialog">
        <div class="tm-import-summary">
          <strong>{{ importDialog.fileName }}</strong>
          <p v-if="importDialog.scope === 'board'">
            单表文件：计划表「{{ importDialog.singleBoardName }}」，共 {{ importDialog.singleTaskCount }} 项任务、{{ importDialog.tagCount }} 个标签。
          </p>
          <p v-else>
            全量备份：共 {{ importDialog.fullBoards.length }} 个计划表、{{ importDialog.totalTaskCount }} 项任务、{{ importDialog.tagCount }} 个标签、{{ importDialog.filterCount }} 个过滤器。
          </p>
        </div>

        <template v-if="importDialog.scope === 'board'">
          <n-radio-group v-model:value="importDialog.boardMode" class="tm-import-modes">
            <n-radio value="new">导入为新计划表（推荐，不影响现有数据）</n-radio>
            <n-radio value="overwrite">覆盖当前计划表「{{ activeBoard?.name || "未命名计划表" }}」的全部任务</n-radio>
          </n-radio-group>
          <label v-if="importDialog.boardMode === 'new'" class="tm-import-field">
            <span>新计划表名称</span>
            <n-input v-model:value="importDialog.targetBoardName" placeholder="输入计划表名称" />
          </label>
          <p v-else class="tm-import-warning">
            覆盖将清空当前计划表「{{ activeBoard?.name || "未命名计划表" }}」中现有的 {{ boardTasks.length }} 项任务并替换为导入内容。
          </p>
        </template>

        <template v-else>
          <n-radio-group v-model:value="importDialog.fullMode" class="tm-import-modes">
            <n-radio value="append-all">追加导入全部计划表（保留现有数据）</n-radio>
            <n-radio value="single-board">仅从备份中导入某一个计划表</n-radio>
            <n-radio value="replace-all">完全覆盖全部现有数据（替换所有计划表与设置）</n-radio>
          </n-radio-group>
          <template v-if="importDialog.fullMode === 'single-board'">
            <label class="tm-import-field">
              <span>选择要导入的计划表</span>
              <n-select
                v-model:value="importDialog.selectedSourceBoardId"
                :options="importSourceBoardOptions"
                placeholder="选择计划表"
                @update:value="handleSelectImportSourceBoard"
              />
            </label>
            <n-radio-group v-model:value="importDialog.boardMode" class="tm-import-modes tm-import-modes--sub">
              <n-radio value="new">作为新计划表导入</n-radio>
              <n-radio value="overwrite">覆盖当前计划表「{{ activeBoard?.name || "未命名计划表" }}」</n-radio>
            </n-radio-group>
            <label v-if="importDialog.boardMode === 'new'" class="tm-import-field">
              <span>新计划表名称</span>
              <n-input v-model:value="importDialog.targetBoardName" placeholder="输入计划表名称" />
            </label>
            <p v-else class="tm-import-warning">
              覆盖将清空当前计划表「{{ activeBoard?.name || "未命名计划表" }}」中现有的 {{ boardTasks.length }} 项任务。
            </p>
          </template>
          <p v-else-if="importDialog.fullMode === 'replace-all'" class="tm-import-warning">
            此操作将替换当前全部 {{ state.boards.length }} 个计划表与 {{ state.tasks.length }} 项任务，请确认已做好备份。
          </p>
        </template>
      </div>
      <template #footer>
        <div class="tm-import-footer">
          <n-button size="small" @click="closeImportDialog">取消</n-button>
          <n-button
            size="small"
            :type="isImportDestructive ? 'error' : 'primary'"
            :disabled="!canConfirmImport"
            @click="confirmImport"
          >
            {{ isImportDestructive ? "确认覆盖导入" : "确认导入" }}
          </n-button>
        </div>
      </template>
    </n-modal>

  </div>
</template>

<script setup lang="ts">
import {
  AddOutline,
  ArrowRedoOutline,
  ArrowUndoOutline,
  CalendarOutline,
  CheckmarkCircleOutline,
  ChevronBackOutline,
  ChevronDownOutline,
  ChevronForwardOutline,
  CloseOutline,
  CloudUploadOutline,
  CreateOutline,
  DownloadOutline,
  EllipseOutline,
  FunnelOutline,
  LayersOutline,
  LocateOutline,
  SearchOutline,
  SettingsOutline,
  TrashOutline,
} from "@vicons/ionicons5";
import MindElixir, { RIGHT, type MindElixirData, type MindElixirInstance, type NodeObj, type Topic } from "mind-elixir";
import "mind-elixir/style.css";
import {
  NButton,
  NButtonGroup,
  NCheckbox,
  NDatePicker,
  NIcon,
  NInput,
  NInputGroup,
  NModal,
  NPopconfirm,
  NPopover,
  NRadio,
  NRadioButton,
  NRadioGroup,
  NSelect,
  useDialog,
  useMessage,
  type InputInst,
} from "naive-ui";
import { computed, markRaw, nextTick, onBeforeUnmount, onMounted, reactive, ref, shallowRef, watch } from "vue";
import { useRouter } from "vue-router";
import { appLocale } from "@/i18n";
import { createClientId } from "@/utils/id";
import {
  fetchTimeManagerState,
  saveTimeManagerState,
  type TimeManagerBoard,
  type TimeManagerFilterCondition,
  type TimeManagerSavedFilter,
  type TimeManagerState,
  type TimeManagerTag,
  type TimeManagerTask,
} from "@/api";

type ViewMode = "map" | "calendar";
type CalendarMode = "month" | "week" | "day";
type PanelName = "filters" | "editor" | null;
type TaskNodeMeta = {
  taskId?: string;
  icon?: string;
  completed?: boolean;
  scheduledAt?: string;
  tagIds?: string[];
  notes?: string;
};

const defaultBoardName = "我的计划";
const mindContainerRef = ref<HTMLElement | null>(null);
const mind = shallowRef<MindElixirInstance | null>(null);
const state = reactive<TimeManagerState>({
  boards: [],
  activeBoardId: "",
  tasks: [],
  tags: [],
  filters: [],
  collapsedNodeIds: [],
  settings: { calendarStartHour: 7, calendarEndHour: 22, openDetailsOnNodeClick: false },
});

const viewMode = ref<ViewMode>("map");
const calendarMode = ref<CalendarMode>("month");
const calendarCursor = ref(startOfDay(new Date()));
const activePanel = ref<PanelName>(null);
const selectedTaskId = ref<string | null>(null);
const taskTitleInput = ref<InputInst | null>(null);
const detailsExpanded = ref(false);
const iconPickerOpen = ref(false);
const boardMenuOpen = ref(false);
const newBoardName = ref("");
const editingBoardId = ref<string | null>(null);
const editingBoardName = ref("");
const boardRenameInput = ref<InputInst | InputInst[] | null>(null);
const importFileInput = ref<HTMLInputElement | null>(null);

interface TimeManagerBoardExportPayload {
  format: "space-station-time-manager";
  version: 1;
  scope: "board";
  exportedAt: string;
  board: TimeManagerBoard;
  tasks: TimeManagerTask[];
  tags: TimeManagerTag[];
  collapsedNodeIds: string[];
}

interface TimeManagerFullExportPayload {
  format: "space-station-time-manager";
  version: 1;
  scope: "all";
  exportedAt: string;
  data: TimeManagerState;
}

const importDialog = reactive<{
  show: boolean;
  fileName: string;
  scope: "board" | "all";
  boardMode: "new" | "overwrite";
  fullMode: "append-all" | "single-board" | "replace-all";
  targetBoardName: string;
  singleBoardName: string;
  singleTaskCount: number;
  singlePayload: TimeManagerBoardExportPayload | null;
  fullState: TimeManagerState | null;
  fullBoards: TimeManagerBoard[];
  selectedSourceBoardId: string | null;
  totalTaskCount: number;
  tagCount: number;
  filterCount: number;
}>({
  show: false,
  fileName: "",
  scope: "board",
  boardMode: "new",
  fullMode: "append-all",
  targetBoardName: "",
  singleBoardName: "",
  singleTaskCount: 0,
  singlePayload: null,
  fullState: null,
  fullBoards: [],
  selectedSourceBoardId: null,
  totalTaskCount: 0,
  tagCount: 0,
  filterCount: 0,
});

const importSourceBoardOptions = computed(() =>
  importDialog.fullBoards.map((board) => {
    const count = importDialog.fullState?.tasks.filter((task) => task.boardId === board.id).length ?? 0;
    return { label: `${board.name || "未命名计划表"} (${count} 项)`, value: board.id };
  }),
);
const isImportDestructive = computed(() => {
  if (importDialog.scope === "board") return importDialog.boardMode === "overwrite";
  if (importDialog.fullMode === "replace-all") return true;
  if (importDialog.fullMode === "single-board") return importDialog.boardMode === "overwrite";
  return false;
});
const canConfirmImport = computed(() => {
  if (!importDialog.show) return false;
  if (importDialog.scope === "board") {
    return importDialog.boardMode === "overwrite" || Boolean(importDialog.targetBoardName.trim());
  }
  if (importDialog.fullMode === "single-board") {
    if (!importDialog.selectedSourceBoardId) return false;
    return importDialog.boardMode === "overwrite" || Boolean(importDialog.targetBoardName.trim());
  }
  return true;
});
const completionEffect = ref<{ id: number; x: number; y: number } | null>(null);
const activeFilterId = ref<string | null>(null);
const keyword = ref("");
const newTagName = ref("");
const draftFilterName = ref("");
const draftFilter = reactive<Pick<TimeManagerSavedFilter, "logic" | "nodeId" | "conditions">>({
  logic: "all",
  nodeId: null,
  conditions: [],
});
const router = useRouter();
const message = useMessage();
const dialog = useDialog();
const suppressMindSync = ref(false);
const skipNextMindRefresh = ref(false);
const canvasPointerStart = ref<{ x: number; y: number } | null>(null);
const mobileViewportStyle = ref<Record<string, string>>({});
let loaded = false;
let saving = false;
let saveAgain = false;
let activeSavePromise: Promise<void> | null = null;
let pendingScaleFit = false;
let pendingFocusTaskId: string | null = null;
let saveTimer = 0;
let searchFocusTimer = 0;
let initialScaleFrame = 0;
let mobileViewportFrame = 0;
let drawerFocusTimer = 0;
let completionEffectId = 0;
let completionEffectTimer = 0;

const activeBoard = computed<TimeManagerBoard | undefined>(
  () => state.boards.find((board) => board.id === state.activeBoardId) ?? state.boards[0],
);
const rootId = computed(() => activeBoard.value?.id ?? "");
const boardTasks = computed(() => state.tasks.filter((task) => task.boardId === rootId.value));
const selectedTask = computed(() => state.tasks.find((task) => task.id === selectedTaskId.value));
const tagOptions = computed(() => state.tags.map((tag) => ({ label: tag.name, value: tag.id })));
const nodeOptions = computed(() =>
  flattenTasks(boardTasks.value).map(({ task, depth }) => ({ label: `${"　".repeat(depth)}${task.title}`, value: task.id })),
);
const savedFilterOptions = computed(() => state.filters.map((filter) => ({ label: filter.name, value: filter.id })));
const completedOptions = [
  { label: "已完成", value: "true" },
  { label: "未完成", value: "false" },
];
const conditionFieldOptions = [
  { label: "标签", value: "tag" },
  { label: "完成状态", value: "completed" },
  { label: "时间点", value: "scheduledAt" },
  { label: "关键字", value: "keyword" },
];
const taskIconGroups = [
  { name: "可爱动物", icons: ["🐶", "🐱", "🐰", "🐼", "🐻", "🐨", "🦊", "🐯", "🦁", "🐸", "🐧", "🐥", "🦄", "🐹", "🐵"] },
  { name: "数字", icons: ["0️⃣", "1️⃣", "2️⃣", "3️⃣", "4️⃣", "5️⃣", "6️⃣", "7️⃣", "8️⃣", "9️⃣", "🔟"] },
  { name: "生活与心情", icons: ["⭐", "❤️", "🌈", "🌸", "☀️", "🔥", "☕", "🍎", "🎵", "🎁", "🏃", "🏠"] },
  { name: "工作与学习", icons: ["📌", "📚", "💡", "🎯", "✏️", "💻", "🔧", "📞", "✉️", "🗓️", "🚀", "✅"] },
];

const filteredTasks = computed(() => {
  const descendants = draftFilter.nodeId ? new Set([draftFilter.nodeId, ...descendantIds(draftFilter.nodeId)]) : null;
  return boardTasks.value.filter((task) => {
    if (descendants && !descendants.has(task.id)) {
      return false;
    }
    if (keyword.value.trim() && !matchesKeyword(task, keyword.value)) {
      return false;
    }
    if (draftFilter.conditions.length === 0) {
      return true;
    }
    const results = draftFilter.conditions.map((condition) => matchesCondition(task, condition));
    return draftFilter.logic === "all" ? results.every(Boolean) : results.some(Boolean);
  });
});
const isFiltered = computed(() => Boolean(keyword.value.trim() || draftFilter.nodeId || draftFilter.conditions.length));
const mindData = computed(() => buildMindData(filteredTasks.value));
const timedVisibleTasks = computed(() => filteredTasks.value.filter((task) => task.scheduledAt));

const calendarTitle = computed(() => {
  const cursor = calendarCursor.value;
  if (calendarMode.value === "day") {
    return formatDate(cursor);
  }
  if (calendarMode.value === "week") {
    const start = startOfWeek(cursor);
    const end = addDays(start, 6);
    return `${formatDate(start)} - ${formatDate(end)}`;
  }
  return `${cursor.getFullYear()} 年 ${cursor.getMonth() + 1} 月`;
});
const calendarDays = computed(() => {
  let start = startOfMonth(calendarCursor.value);
  let count = 42;
  if (calendarMode.value === "week") {
    start = startOfWeek(calendarCursor.value);
    count = 7;
  }
  if (calendarMode.value === "day") {
    start = startOfDay(calendarCursor.value);
    count = 1;
  }
  return Array.from({ length: count }, (_, index) => {
    const date = addDays(start, index);
    const tasks = timedVisibleTasks.value
      .filter((task) => isSameDay(new Date(task.scheduledAt), date))
      .sort((a, b) => a.scheduledAt.localeCompare(b.scheduledAt));
    return {
      key: date.toISOString(),
      date,
      label: calendarMode.value === "month" ? `${date.getDate()}` : formatDate(date),
      isToday: isSameDay(date, new Date()),
      tasks,
    };
  });
});

onMounted(async () => {
  lockPageViewport();
  updateMobileViewport();
  window.addEventListener("resize", scheduleMobileViewportUpdate, { passive: true });
  window.visualViewport?.addEventListener("resize", scheduleMobileViewportUpdate, { passive: true });
  window.visualViewport?.addEventListener("scroll", scheduleMobileViewportUpdate, { passive: true });
  try {
    const remote = await fetchTimeManagerState();
    Object.assign(state, normalizeState(remote));
    await nextTick();
    loaded = true;
  } catch (error) {
    message.error(error instanceof Error ? error.message : "读取时间管理器数据失败");
  }
  await nextTick();
  initMind();
});

onBeforeUnmount(() => {
  if (saveTimer) {
    window.clearTimeout(saveTimer);
    saveTimer = 0;
    if (loaded) void persistStateNow();
  }
  mind.value?.destroy();
  window.clearTimeout(searchFocusTimer);
  window.clearTimeout(completionEffectTimer);
  window.clearTimeout(drawerFocusTimer);
  window.cancelAnimationFrame(initialScaleFrame);
  window.cancelAnimationFrame(mobileViewportFrame);
  window.removeEventListener("resize", scheduleMobileViewportUpdate);
  window.visualViewport?.removeEventListener("resize", scheduleMobileViewportUpdate);
  window.visualViewport?.removeEventListener("scroll", scheduleMobileViewportUpdate);
  unlockPageViewport();
});

watch(
  () => [mindData.value, viewMode.value],
  async ([, nextMode], [, prevMode]) => {
    if (!mind.value || nextMode !== "map") {
      return;
    }
    const enteringMap = prevMode !== "map";
    if (enteringMap) {
      skipNextMindRefresh.value = false;
    } else if (skipNextMindRefresh.value) {
      skipNextMindRefresh.value = false;
      return;
    }
    await nextTick();
    refreshMind();
  },
  { deep: true },
);

watch(
  state,
  () => {
    if (!loaded) return;
    scheduleSave();
  },
  { deep: true },
);

watch(rootId, async (boardId, previousBoardId) => {
  if (!previousBoardId || boardId === previousBoardId) {
    return;
  }
  mind.value?.clearHistory?.();
  if (viewMode.value !== "map") {
    pendingScaleFit = true;
    return;
  }
  await nextTick();
  window.cancelAnimationFrame(initialScaleFrame);
  initialScaleFrame = window.requestAnimationFrame(() => {
    initialScaleFrame = 0;
    if (viewMode.value === "map") mind.value?.scaleFit();
    else pendingScaleFit = true;
  });
});

watch(activeFilterId, (filterId) => {
  if (filterId) {
    loadFilter(filterId);
  }
});

watch(selectedTaskId, () => {
  detailsExpanded.value = false;
  iconPickerOpen.value = false;
});

watch(keyword, () => {
  window.clearTimeout(searchFocusTimer);
  if (!keyword.value.trim()) {
    return;
  }
  searchFocusTimer = window.setTimeout(() => {
    focusFirstSearchMatch();
  }, 180);
});

function initMind() {
  if (!mindContainerRef.value) {
    return;
  }
  mind.value = markRaw(new MindElixir({
    el: mindContainerRef.value,
    direction: RIGHT,
    editable: true,
    contextMenu: true,
    toolBar: false,
    keypress: true,
    allowUndo: true,
    draggable: true,
    compact: false,
    overflowHidden: false,
    alignment: "nodes",
    newTopicName: " ",
    theme: {
      name: "space-station-task",
      palette,
      cssVar: {
        "--bgcolor": "#eef3f7",
        "--color": "#172632",
        "--root-bgcolor": "#153243",
        "--root-color": "#ffffff",
        "--root-radius": "8px",
        "--main-bgcolor": "#ffffff",
        "--main-color": "#172632",
        "--main-radius": "8px",
        "--selected": "#2563eb",
        "--accent-color": "#2563eb",
        "--topic-padding": "8px 12px",
        "--node-gap-x": "42px",
        "--node-gap-y": "14px",
        "--main-gap-x": "72px",
        "--main-gap-y": "18px",
      },
    },
  }));
  mind.value.bus.addListener("operation", handleMindOperation);
  mind.value.bus.addListener("expandNode", syncCollapsedNodeIdsFromMind);
  mind.value.bus.addListener("selectNodes", (nodes) => {
    const selected = nodes.at(-1);
    selectedTaskId.value = selected?.id === rootId.value ? null : selected?.id ?? null;
  });
  const rawBeginEdit = mind.value.beginEdit?.bind(mind.value);
  if (rawBeginEdit) {
    mind.value.beginEdit = async (el?: Topic) => {
      const targetEl = el ?? mind.value?.currentNode;
      const nodeId = targetEl?.nodeObj?.id;
      if (isMobileViewport() && nodeId) {
        if (nodeId === rootId.value) {
          boardMenuOpen.value = true;
          startBoardRename(nodeId);
          return;
        }
        selectedTaskId.value = nodeId;
        openTaskEditor();
        await nextTick();
        focusTaskTitle();
        return;
      }
      await rawBeginEdit(el);
    };
  }
  const rawUndo = mind.value.undo?.bind(mind.value);
  if (rawUndo) {
    mind.value.undo = () => {
      if (viewMode.value !== "map") return;
      rawUndo();
      if (mind.value) {
        skipNextMindRefresh.value = true;
        syncTasksFromMind(mind.value.getData());
      }
    };
  }
  const rawRedo = mind.value.redo?.bind(mind.value);
  if (rawRedo) {
    mind.value.redo = () => {
      if (viewMode.value !== "map") return;
      rawRedo();
      if (mind.value) {
        skipNextMindRefresh.value = true;
        syncTasksFromMind(mind.value.getData());
      }
    };
  }
  mind.value.init(mindData.value);
  mind.value.clearHistory?.();
  initialScaleFrame = window.requestAnimationFrame(() => {
    initialScaleFrame = 0;
    if (viewMode.value === "map") mind.value?.scaleFit();
    else pendingScaleFit = true;
  });
}

function refreshMind(clearHistory = false) {
  if (!mind.value) {
    return;
  }
  const retainedSelectedId = selectedTaskId.value && state.tasks.some((task) => task.id === selectedTaskId.value) ? selectedTaskId.value : null;
  selectedTaskId.value = retainedSelectedId;
  suppressMindSync.value = true;
  mind.value.refresh(mindData.value);
  if (clearHistory) {
    mind.value.clearHistory?.();
  }
  const focusId = pendingFocusTaskId;
  pendingFocusTaskId = null;
  if (retainedSelectedId) {
    const selectedTopic = findTopic(retainedSelectedId);
    if (selectedTopic) {
      mind.value.selectNode(selectedTopic);
      if (focusId === retainedSelectedId) {
        mind.value.scrollIntoView(selectedTopic, true);
      }
    }
  } else {
    selectedTaskId.value = null;
  }
  if (pendingScaleFit && viewMode.value === "map") {
    pendingScaleFit = false;
    window.cancelAnimationFrame(initialScaleFrame);
    initialScaleFrame = window.requestAnimationFrame(() => {
      initialScaleFrame = 0;
      if (viewMode.value === "map") mind.value?.scaleFit();
    });
  }
  requestAnimationFrame(() => {
    suppressMindSync.value = false;
  });
}

function handleMindOperation(operation: unknown) {
  if (suppressMindSync.value || !mind.value) {
    return;
  }
  const op = operation as { name?: string; objs?: Array<{ id: string; children?: unknown[] }>; obj?: { id?: string; children?: unknown[] } };
  if (op.name === "removeNodes") {
    const visibleIds = (op.objs ?? []).flatMap((node) => [node.id, ...collectNodeIds(node as NodeObj<TaskNodeMeta>)]);
    const allIds = visibleIds.flatMap((id) => (id === rootId.value ? [] : [id, ...descendantIds(id)]));
    removeTaskIds([...new Set(allIds)]);
  }
  skipNextMindRefresh.value = true;
  syncTasksFromMind(mind.value.getData());
}

function syncTasksFromMind(data: MindElixirData) {
  const rootNode = data.nodeData as NodeObj<TaskNodeMeta>;
  const boardId = rootId.value;
  if (!rootNode || rootNode.id !== boardId) {
    return;
  }
  syncBoardNameFromRoot(rootNode);
  const exported = extractTasksFromNode(rootNode);
  const exportedIds = new Set(exported.map((task) => task.id));
  const visibleIds = new Set(filteredTasks.value.map((task) => task.id));
  const now = new Date().toISOString();

  exported.forEach((task, index) => {
    const existing = state.tasks.find((item) => item.id === task.id);
    if (existing) {
      const preservedParentId =
        isFiltered.value && task.parentId === null && existing.parentId && !visibleIds.has(existing.parentId)
          ? existing.parentId
          : task.parentId;
      Object.assign(existing, {
        title: task.title,
        parentId: preservedParentId,
        sortOrder: isFiltered.value ? existing.sortOrder : index,
        updatedAt: now,
      });
    } else {
      state.tasks.push({ ...task, sortOrder: index, createdAt: now, updatedAt: now });
    }
  });

  if (!isFiltered.value) {
    state.tasks = state.tasks.filter((task) => task.boardId !== boardId || exportedIds.has(task.id));
  } else {
    const removedVisibleIds = [...visibleIds].filter((id) => !exportedIds.has(id));
    if (removedVisibleIds.length) {
      const cascade = removedVisibleIds.flatMap((id) => [id, ...descendantIds(id)]);
      removeTaskIds([...new Set(cascade)]);
    }
  }
}

function buildMindData(tasks: TimeManagerTask[]): MindElixirData {
  const children = buildNodeChildren(tasks, null);
  return {
    nodeData: {
      id: rootId.value,
      topic: activeBoard.value?.name || "未命名计划表",
      expanded: !state.collapsedNodeIds.includes(rootId.value),
      children,
    },
    direction: RIGHT,
    compact: false,
    meta: { tool: "time-manager" },
  };
}

function buildNodeChildren(tasks: TimeManagerTask[], parentId: string | null): NodeObj<TaskNodeMeta>[] {
  const availableIds = new Set(tasks.map((task) => task.id));
  return tasks
    .filter((task) => (task.parentId && availableIds.has(task.parentId) ? task.parentId : null) === parentId)
    .sort((a, b) => a.sortOrder - b.sortOrder || a.createdAt.localeCompare(b.createdAt))
    .map((task) => ({
      ...taskToNode(task),
      children: buildNodeChildren(tasks, task.id),
    }));
}

function taskToNode(task: TimeManagerTask): NodeObj<TaskNodeMeta> {
  const statusIcons = task.completed ? ["✓"] : task.scheduledAt ? ["⏱"] : [];
  return {
    id: task.id,
    topic: task.title,
    expanded: !state.collapsedNodeIds.includes(task.id),
    style: nodeStyle(task),
    tags: nodeTags(task),
    icons: task.icon ? [task.icon, ...statusIcons] : statusIcons,
    note: task.notes,
    metadata: {
      taskId: task.id,
      icon: task.icon,
      completed: task.completed,
      scheduledAt: task.scheduledAt,
      tagIds: task.tagIds,
      notes: task.notes,
    },
  };
}

function nodeStyle(task: TimeManagerTask) {
  const firstTag = state.tags.find((tag) => task.tagIds.includes(tag.id));
  return {
    background: task.completed ? "#eef3f7" : "#ffffff",
    color: task.completed ? "#788895" : "#172632",
    border: `1px solid ${firstTag?.color ?? "rgba(54, 77, 99, 0.16)"}`,
    textDecoration: task.completed ? "line-through" : "none",
  };
}

function nodeTags(task: TimeManagerTask) {
  const tags = task.tagIds
    .map((id) => state.tags.find((tag) => tag.id === id))
    .filter(Boolean)
    .map((tag) => ({
      text: tag!.name,
      style: {
        background: `${tag!.color}20`,
        color: "#1f3442",
        border: `1px solid ${tag!.color}55`,
      },
    }));
  if (task.scheduledAt) {
    tags.unshift({
      text: formatDateTime(task.scheduledAt),
      style: { background: "#e8f0f6", color: "#334858", border: "1px solid rgba(54, 77, 99, 0.12)" },
    });
  }
  return tags;
}

function extractTasksFromNode(root: NodeObj<TaskNodeMeta>) {
  const tasks: TimeManagerTask[] = [];
  const now = new Date().toISOString();
  const visit = (node: NodeObj<TaskNodeMeta>, parentId: string | null) => {
    if (node.id !== rootId.value) {
      const existing = state.tasks.find((task) => task.id === node.id);
      tasks.push({
        id: node.id,
        boardId: rootId.value,
        title: node.topic?.trim() ?? "",
        icon: existing?.icon ?? node.metadata?.icon ?? "",
        parentId,
        tagIds: existing?.tagIds ?? node.metadata?.tagIds ?? [],
        scheduledAt: existing?.scheduledAt ?? node.metadata?.scheduledAt ?? "",
        completed: existing?.completed ?? Boolean(node.metadata?.completed),
        notes: existing?.notes ?? node.note ?? node.metadata?.notes ?? "",
        sortOrder: tasks.length,
        createdAt: existing?.createdAt ?? now,
        updatedAt: now,
      });
    }
    node.children?.forEach((child) => visit(child as NodeObj<TaskNodeMeta>, node.id === rootId.value ? null : node.id));
  };
  root.children?.forEach((child) => visit(child as NodeObj<TaskNodeMeta>, null));
  return tasks;
}

async function addTask(parentId: string | null) {
  const resolvedParentId = parentId && boardTasks.value.some((task) => task.id === parentId) ? parentId : null;
  const now = new Date().toISOString();
  const task: TimeManagerTask = {
    id: createId(),
    boardId: rootId.value,
    title: "",
    icon: "",
    parentId: resolvedParentId,
    tagIds: [],
    scheduledAt: "",
    completed: false,
    notes: "",
    sortOrder: boardTasks.value.length + 1,
    createdAt: now,
    updatedAt: now,
  };
  const node = taskToNode(task);
  const parentEl = findTopic(resolvedParentId ?? rootId.value);
  if (mind.value && parentEl) {
    await mind.value.addChild(parentEl, node);
    selectedTaskId.value = task.id;
    viewMode.value = "map";
    openTaskEditor();
    await nextTick();
    const el = findTopic(task.id);
    if (el) {
      mind.value.selectNode(el, true);
    }
    focusTaskTitle();
    return;
  }
  state.tasks.push(task);
  selectedTaskId.value = task.id;
  viewMode.value = "map";
  openTaskEditor();
  nextTick(() => {
    refreshMind();
    const el = findTopic(task.id);
    if (el) {
      mind.value?.selectNode(el, true);
    }
    focusTaskTitle();
  });
}

function focusTaskTitle() {
  taskTitleInput.value?.focus();
  taskTitleInput.value?.select();
}

function updateTask(id: string, patch: Partial<TimeManagerTask>) {
  const task = state.tasks.find((item) => item.id === id);
  if (!task) {
    return;
  }
  Object.assign(task, patch, { updatedAt: new Date().toISOString() });
}

function updateTaskTitle(id: string, title: string) {
  const task = state.tasks.find((item) => item.id === id);
  if (!task) {
    return;
  }
  if (!isFiltered.value && mind.value && viewMode.value === "map") {
    const topic = findTopic(id);
    if (topic?.nodeObj && topic.text) {
      skipNextMindRefresh.value = true;
      task.title = title;
      task.updatedAt = new Date().toISOString();
      topic.nodeObj.topic = title;
      topic.text.textContent = title;
      mind.value.linkDiv();
      return;
    }
  }
  updateTask(id, { title });
}

function updateTaskNotes(id: string, notes: string) {
  const task = state.tasks.find((item) => item.id === id);
  if (!task) {
    return;
  }
  if (!isFiltered.value && mind.value && viewMode.value === "map") {
    const topic = findTopic(id);
    if (topic?.nodeObj) {
      skipNextMindRefresh.value = true;
      task.notes = notes;
      task.updatedAt = new Date().toISOString();
      topic.nodeObj.note = notes;
      const meta = (topic.nodeObj as NodeObj<TaskNodeMeta>).metadata;
      if (meta) {
        meta.notes = notes;
      }
      return;
    }
  }
  updateTask(id, { notes });
}

function chooseTaskIcon(icon: string) {
  if (!selectedTask.value) {
    return;
  }
  updateTask(selectedTask.value.id, { icon });
  iconPickerOpen.value = false;
}

function toggleTask(id: string, checked: boolean) {
  updateTask(id, { completed: checked });
  if (checked) {
    playTaskCompletionEffect(id);
  }
}

function toggleSelectedTaskCompleted() {
  if (!selectedTask.value) {
    return;
  }
  const taskId = selectedTask.value.id;
  const completed = !selectedTask.value.completed;
  updateTask(taskId, { completed });
  if (completed) {
    playTaskCompletionEffect(taskId);
  }
}

function playTaskCompletionEffect(taskId: string) {
  if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
    return;
  }
  const topicRect = findTopic(taskId)?.getBoundingClientRect();
  const topicIsVisible = Boolean(
    topicRect &&
    topicRect.width > 0 &&
    topicRect.height > 0 &&
    topicRect.right > 0 &&
    topicRect.left < window.innerWidth &&
    topicRect.bottom > 0 &&
    topicRect.top < window.innerHeight
  );
  const x = topicIsVisible && topicRect ? topicRect.left + topicRect.width / 2 : window.innerWidth / 2;
  const y = topicIsVisible && topicRect ? topicRect.top + topicRect.height / 2 : window.innerHeight / 2;
  window.clearTimeout(completionEffectTimer);
  completionEffect.value = { id: ++completionEffectId, x, y };
  completionEffectTimer = window.setTimeout(() => {
    completionEffect.value = null;
  }, 720);
}

function deleteTask(id: string) {
  if (!state.tasks.some((task) => task.id === id)) {
    return;
  }
  const topic = findTopic(id);
  if (mind.value && topic) {
    try {
      mind.value.removeNodes([topic]);
      selectedTaskId.value = null;
      activePanel.value = null;
      return;
    } catch (error) {
      console.warn("Mind map removeNode failed, falling back to task removal.", error);
    }
  }
  removeTaskIds([id, ...descendantIds(id)]);
}

function removeTaskIds(ids: string[]) {
  const removeSet = new Set(ids);
  state.tasks = state.tasks.filter((task) => !removeSet.has(task.id));
  state.collapsedNodeIds = state.collapsedNodeIds.filter((id) => !removeSet.has(id));
  if (selectedTaskId.value && removeSet.has(selectedTaskId.value)) {
    selectedTaskId.value = null;
  }
  if (!selectedTaskId.value && activePanel.value === "editor") {
    activePanel.value = null;
  }
}

function syncBoardNameFromRoot(rootNode: NodeObj<TaskNodeMeta>) {
  const board = activeBoard.value;
  if (!board || rootNode.id !== board.id) {
    return;
  }
  const name = rootNode.topic?.trim() ?? "";
  if (!name) {
    nextTick(() => refreshMind());
    return;
  }
  if (name !== board.name) {
    board.name = name;
    board.updatedAt = new Date().toISOString();
  }
}

function boardTaskCount(boardId: string) {
  return state.tasks.filter((task) => task.boardId === boardId).length;
}

function resetBoardView() {
  clearFilters();
  mind.value?.clearSelection();
  selectedTaskId.value = null;
  activePanel.value = null;
}

function switchBoard(boardId: string) {
  boardMenuOpen.value = false;
  cancelBoardRename();
  if (boardId === state.activeBoardId || !state.boards.some((board) => board.id === boardId)) {
    return;
  }
  resetBoardView();
  state.activeBoardId = boardId;
}

function createBoard() {
  const name = newBoardName.value.trim();
  if (!name) {
    return;
  }
  const now = new Date().toISOString();
  const board: TimeManagerBoard = { id: createId(), name, createdAt: now, updatedAt: now };
  state.boards.push(board);
  newBoardName.value = "";
  switchBoard(board.id);
}

function startBoardRename(boardId: string) {
  const board = state.boards.find((item) => item.id === boardId);
  if (!board) {
    return;
  }
  editingBoardId.value = board.id;
  editingBoardName.value = board.name;
  nextTick(() => {
    const input = Array.isArray(boardRenameInput.value) ? boardRenameInput.value[0] : boardRenameInput.value;
    input?.focus();
    input?.select();
  });
}

function commitBoardRename() {
  const board = state.boards.find((item) => item.id === editingBoardId.value);
  const name = editingBoardName.value.trim();
  if (board && name && name !== board.name) {
    board.name = name;
    board.updatedAt = new Date().toISOString();
  }
  cancelBoardRename();
}

function cancelBoardRename() {
  editingBoardId.value = null;
  editingBoardName.value = "";
}

function deleteBoard(boardId: string) {
  if (state.boards.length <= 1) {
    return;
  }
  const removedTaskIds = new Set(state.tasks.filter((task) => task.boardId === boardId).map((task) => task.id));
  const wasActive = boardId === rootId.value;
  if (wasActive) {
    resetBoardView();
  }
  state.boards = state.boards.filter((board) => board.id !== boardId);
  state.tasks = state.tasks.filter((task) => task.boardId !== boardId);
  state.collapsedNodeIds = state.collapsedNodeIds.filter((id) => id !== boardId && !removedTaskIds.has(id));
  state.filters.forEach((filter) => {
    if (filter.nodeId && removedTaskIds.has(filter.nodeId)) {
      filter.nodeId = null;
    }
  });
  if (editingBoardId.value === boardId) {
    cancelBoardRename();
  }
  if (wasActive || !state.boards.some((board) => board.id === state.activeBoardId)) {
    state.activeBoardId = state.boards[0].id;
  }
}

function sanitizeExportFilename(name: string, fallback: string) {
  const cleaned = name
    .trim()
    .replace(/[\\/:*?"<>|\u0000-\u001f]+/g, "-")
    .replace(/\s+/g, "-")
    .replace(/-+/g, "-")
    .replace(/^-|-$/g, "");
  return cleaned.slice(0, 60) || fallback;
}

function formatExportTimestamp(date = new Date()) {
  const pad = (value: number) => String(value).padStart(2, "0");
  return `${date.getFullYear()}${pad(date.getMonth() + 1)}${pad(date.getDate())}-${pad(date.getHours())}${pad(date.getMinutes())}`;
}

function downloadJsonFile(filename: string, payload: unknown) {
  const blob = new Blob([`${JSON.stringify(payload, null, 2)}\n`], { type: "application/json;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url;
  link.download = filename;
  link.click();
  window.setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function exportBoard(boardId: string) {
  const board = state.boards.find((item) => item.id === boardId);
  if (!board) return;
  const tasks = state.tasks.filter((task) => task.boardId === board.id);
  const usedTagIds = new Set(tasks.flatMap((task) => task.tagIds));
  const tags = state.tags.filter((tag) => usedTagIds.has(tag.id));
  const boardNodeIds = new Set([board.id, ...tasks.map((task) => task.id)]);
  const collapsedNodeIds = state.collapsedNodeIds.filter((id) => boardNodeIds.has(id));
  const payload: TimeManagerBoardExportPayload = {
    format: "space-station-time-manager",
    version: 1,
    scope: "board",
    exportedAt: new Date().toISOString(),
    board: JSON.parse(JSON.stringify(board)),
    tasks: JSON.parse(JSON.stringify(tasks)),
    tags: JSON.parse(JSON.stringify(tags)),
    collapsedNodeIds,
  };
  const safeName = sanitizeExportFilename(board.name, "board");
  downloadJsonFile(`time-manager-${safeName}-${formatExportTimestamp()}.json`, payload);
  message.success(`已导出计划表「${board.name || "未命名计划表"}」`);
}

function exportAllData() {
  const payload: TimeManagerFullExportPayload = {
    format: "space-station-time-manager",
    version: 1,
    scope: "all",
    exportedAt: new Date().toISOString(),
    data: JSON.parse(JSON.stringify(state)),
  };
  downloadJsonFile(`time-manager-all-${formatExportTimestamp()}.json`, payload);
  message.success(`已导出全部 ${state.boards.length} 个计划表`);
}

function triggerImportFile() {
  boardMenuOpen.value = false;
  importFileInput.value?.click();
}

function normalizeImportedTags(rawTags: unknown): TimeManagerTag[] {
  if (!Array.isArray(rawTags)) return [];
  const tags: TimeManagerTag[] = [];
  rawTags.forEach((item, index) => {
    if (!item || typeof item !== "object") return;
    const candidate = item as Partial<TimeManagerTag>;
    const name = typeof candidate.name === "string" ? candidate.name.trim() : "";
    if (!name) return;
    tags.push({
      id: typeof candidate.id === "string" && candidate.id ? candidate.id : createId(),
      name,
      color: typeof candidate.color === "string" && candidate.color ? candidate.color : palette[index % palette.length],
    });
  });
  return tags;
}

function normalizeImportedBoardTasks(rawTasks: unknown, boardId: string): TimeManagerTask[] {
  if (!Array.isArray(rawTasks)) return [];
  const now = new Date().toISOString();
  return rawTasks
    .filter((item): item is Partial<TimeManagerTask> => Boolean(item && typeof item === "object"))
    .map((task, index) => ({
      id: typeof task.id === "string" && task.id ? task.id : createId(),
      boardId,
      title: typeof task.title === "string" ? task.title : "",
      icon: typeof task.icon === "string" ? task.icon : "",
      parentId: typeof task.parentId === "string" && task.parentId ? task.parentId : null,
      tagIds: Array.isArray(task.tagIds) ? task.tagIds.filter((id): id is string => typeof id === "string") : [],
      scheduledAt: typeof task.scheduledAt === "string" ? task.scheduledAt : "",
      completed: Boolean(task.completed),
      notes: typeof task.notes === "string" ? task.notes : "",
      sortOrder: Number.isFinite(task.sortOrder) ? Number(task.sortOrder) : index,
      createdAt: typeof task.createdAt === "string" && task.createdAt ? task.createdAt : now,
      updatedAt: typeof task.updatedAt === "string" && task.updatedAt ? task.updatedAt : now,
    }));
}

async function handleImportFileSelected(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  try {
    const rawText = await file.text();
    const parsed = JSON.parse(rawText) as Record<string, unknown>;
    if (!parsed || typeof parsed !== "object") {
      throw new Error("无效的 JSON 文件");
    }

    if (parsed.scope === "board" && parsed.board && typeof parsed.board === "object") {
      const now = new Date().toISOString();
      const rawBoard = parsed.board as Partial<TimeManagerBoard>;
      const board: TimeManagerBoard = {
        id: typeof rawBoard.id === "string" && rawBoard.id ? rawBoard.id : createId(),
        name: typeof rawBoard.name === "string" && rawBoard.name.trim() ? rawBoard.name.trim() : "导入的计划表",
        createdAt: typeof rawBoard.createdAt === "string" && rawBoard.createdAt ? rawBoard.createdAt : now,
        updatedAt: typeof rawBoard.updatedAt === "string" && rawBoard.updatedAt ? rawBoard.updatedAt : now,
      };
      const tasks = normalizeImportedBoardTasks(parsed.tasks, board.id);
      const tags = normalizeImportedTags(parsed.tags);
      const collapsedNodeIds = Array.isArray(parsed.collapsedNodeIds)
        ? parsed.collapsedNodeIds.filter((id): id is string => typeof id === "string")
        : [];
      importDialog.fileName = file.name;
      importDialog.scope = "board";
      importDialog.boardMode = "new";
      importDialog.singleBoardName = board.name;
      importDialog.targetBoardName = suggestImportedBoardName(board.name);
      importDialog.singleTaskCount = tasks.length;
      importDialog.tagCount = tags.length;
      importDialog.singlePayload = {
        format: "space-station-time-manager",
        version: 1,
        scope: "board",
        exportedAt: typeof parsed.exportedAt === "string" ? parsed.exportedAt : now,
        board,
        tasks,
        tags,
        collapsedNodeIds,
      };
      importDialog.fullState = null;
      importDialog.fullBoards = [];
      importDialog.selectedSourceBoardId = null;
      importDialog.show = true;
      return;
    }

    const rawState = parsed.scope === "all" && parsed.data && typeof parsed.data === "object"
      ? (parsed.data as TimeManagerState)
      : (Array.isArray(parsed.boards) && Array.isArray(parsed.tasks) ? (parsed as unknown as TimeManagerState) : null);

    if (!rawState || !Array.isArray(rawState.boards) || rawState.boards.length === 0) {
      throw new Error("未识别到有效的时间管理器计划表数据");
    }

    const normalized = normalizeState(rawState);
    importDialog.fileName = file.name;
    importDialog.scope = "all";
    importDialog.fullMode = "append-all";
    importDialog.boardMode = "new";
    importDialog.singlePayload = null;
    importDialog.fullState = normalized;
    importDialog.fullBoards = normalized.boards;
    importDialog.selectedSourceBoardId = normalized.boards[0]?.id ?? null;
    importDialog.targetBoardName = suggestImportedBoardName(normalized.boards[0]?.name || "导入的计划表");
    importDialog.totalTaskCount = normalized.tasks.length;
    importDialog.tagCount = normalized.tags.length;
    importDialog.filterCount = normalized.filters.length;
    importDialog.show = true;
  } catch (error) {
    message.error(error instanceof Error ? error.message : "解析导入文件失败");
  }
}

function suggestImportedBoardName(baseName: string) {
  const trimmed = baseName.trim() || "导入的计划表";
  const existingNames = new Set(state.boards.map((board) => board.name.trim()));
  if (!existingNames.has(trimmed)) return trimmed;
  let suffix = 2;
  let candidate = `${trimmed} (导入)`;
  while (existingNames.has(candidate)) {
    candidate = `${trimmed} (导入 ${suffix})`;
    suffix += 1;
  }
  return candidate;
}

function handleSelectImportSourceBoard(boardId: string | null) {
  const board = importDialog.fullBoards.find((item) => item.id === boardId);
  if (board) {
    importDialog.targetBoardName = suggestImportedBoardName(board.name);
  }
}

function closeImportDialog() {
  importDialog.show = false;
  importDialog.singlePayload = null;
  importDialog.fullState = null;
  importDialog.fullBoards = [];
  importDialog.selectedSourceBoardId = null;
}

function mergeImportedTags(importedTags: TimeManagerTag[]) {
  const tagIdMap = new Map<string, string>();
  importedTags.forEach((tag) => {
    const normalizedName = tag.name.trim().toLowerCase();
    const existing = state.tags.find((item) => item.name.trim().toLowerCase() === normalizedName);
    if (existing) {
      tagIdMap.set(tag.id, existing.id);
    } else {
      const nextId = state.tags.some((item) => item.id === tag.id) ? createId() : tag.id;
      state.tags.push({
        id: nextId,
        name: tag.name.trim(),
        color: tag.color || palette[state.tags.length % palette.length],
      });
      tagIdMap.set(tag.id, nextId);
    }
  });
  return tagIdMap;
}

function importSingleBoardData(
  sourceBoard: TimeManagerBoard,
  sourceTasks: TimeManagerTask[],
  sourceTags: TimeManagerTag[],
  sourceCollapsedIds: string[],
  mode: "new" | "overwrite",
  targetName: string,
) {
  const now = new Date().toISOString();
  const tagIdMap = mergeImportedTags(sourceTags);
  const taskIdMap = new Map<string, string>();
  sourceTasks.forEach((task) => {
    taskIdMap.set(task.id, createId());
  });

  let targetBoardId = rootId.value;
  if (mode === "new" || !activeBoard.value) {
    const newBoard: TimeManagerBoard = {
      id: createId(),
      name: targetName.trim() || sourceBoard.name || "导入的计划表",
      createdAt: sourceBoard.createdAt || now,
      updatedAt: now,
    };
    state.boards.push(newBoard);
    targetBoardId = newBoard.id;
  } else {
    targetBoardId = activeBoard.value.id;
    const removedTaskIds = new Set(state.tasks.filter((task) => task.boardId === targetBoardId).map((task) => task.id));
    state.tasks = state.tasks.filter((task) => task.boardId !== targetBoardId);
    state.collapsedNodeIds = state.collapsedNodeIds.filter((id) => id !== targetBoardId && !removedTaskIds.has(id));
    state.filters.forEach((filter) => {
      if (filter.nodeId && removedTaskIds.has(filter.nodeId)) {
        filter.nodeId = null;
      }
    });
    activeBoard.value.updatedAt = now;
  }

  const remappedTasks: TimeManagerTask[] = sourceTasks.map((task, index) => ({
    ...task,
    id: taskIdMap.get(task.id)!,
    boardId: targetBoardId,
    parentId: task.parentId ? (taskIdMap.get(task.parentId) ?? null) : null,
    tagIds: [...new Set(task.tagIds.map((id) => tagIdMap.get(id)).filter((id): id is string => Boolean(id)))],
    sortOrder: Number.isFinite(task.sortOrder) ? task.sortOrder : index,
    updatedAt: now,
  }));

  state.tasks.push(...remappedTasks);

  const remappedCollapsed = sourceCollapsedIds
    .map((id) => (id === sourceBoard.id ? targetBoardId : taskIdMap.get(id)))
    .filter((id): id is string => Boolean(id));
  if (remappedCollapsed.length) {
    state.collapsedNodeIds = [...new Set([...state.collapsedNodeIds, ...remappedCollapsed])];
  }

  return targetBoardId;
}

async function confirmImport() {
  if (!canConfirmImport.value) return;

  if (importDialog.scope === "board" && importDialog.singlePayload) {
    const payload = importDialog.singlePayload;
    const targetBoardId = importSingleBoardData(
      payload.board,
      payload.tasks,
      payload.tags,
      payload.collapsedNodeIds,
      importDialog.boardMode,
      importDialog.targetBoardName,
    );
    resetBoardView();
    state.activeBoardId = targetBoardId;
    pendingScaleFit = true;
    closeImportDialog();
    await nextTick();
    refreshMind(true);
    void persistStateNow();
    message.success(importDialog.boardMode === "overwrite" ? "已覆盖当前计划表" : "已导入为新计划表");
    return;
  }

  if (importDialog.scope === "all" && importDialog.fullState) {
    const full = importDialog.fullState;
    if (importDialog.fullMode === "replace-all") {
      resetBoardView();
      const next = normalizeState(JSON.parse(JSON.stringify(full)));
      state.boards = next.boards;
      state.activeBoardId = next.activeBoardId;
      state.tasks = next.tasks;
      state.tags = next.tags;
      state.filters = next.filters;
      state.collapsedNodeIds = next.collapsedNodeIds;
      state.settings = next.settings;
      pendingScaleFit = true;
      closeImportDialog();
      await nextTick();
      refreshMind(true);
      void persistStateNow();
      message.success(`已覆盖导入 ${next.boards.length} 个计划表`);
      return;
    }

    if (importDialog.fullMode === "single-board") {
      const sourceBoard = full.boards.find((item) => item.id === importDialog.selectedSourceBoardId);
      if (!sourceBoard) return;
      const sourceTasks = full.tasks.filter((task) => task.boardId === sourceBoard.id);
      const usedTagIds = new Set(sourceTasks.flatMap((task) => task.tagIds));
      const sourceTags = full.tags.filter((tag) => usedTagIds.has(tag.id));
      const boardNodeIds = new Set([sourceBoard.id, ...sourceTasks.map((task) => task.id)]);
      const sourceCollapsed = full.collapsedNodeIds.filter((id) => boardNodeIds.has(id));
      const targetBoardId = importSingleBoardData(
        sourceBoard,
        sourceTasks,
        sourceTags,
        sourceCollapsed,
        importDialog.boardMode,
        importDialog.targetBoardName,
      );
      resetBoardView();
      state.activeBoardId = targetBoardId;
      pendingScaleFit = true;
      closeImportDialog();
      await nextTick();
      refreshMind(true);
      void persistStateNow();
      message.success(importDialog.boardMode === "overwrite" ? "已从备份覆盖当前计划表" : "已从备份导入所选计划表");
      return;
    }

    // append-all
    let lastImportedBoardId = state.activeBoardId;
    full.boards.forEach((sourceBoard) => {
      const sourceTasks = full.tasks.filter((task) => task.boardId === sourceBoard.id);
      const usedTagIds = new Set(sourceTasks.flatMap((task) => task.tagIds));
      const sourceTags = full.tags.filter((tag) => usedTagIds.has(tag.id));
      const boardNodeIds = new Set([sourceBoard.id, ...sourceTasks.map((task) => task.id)]);
      const sourceCollapsed = full.collapsedNodeIds.filter((id) => boardNodeIds.has(id));
      lastImportedBoardId = importSingleBoardData(
        sourceBoard,
        sourceTasks,
        sourceTags,
        sourceCollapsed,
        "new",
        suggestImportedBoardName(sourceBoard.name),
      );
    });
    resetBoardView();
    state.activeBoardId = lastImportedBoardId;
    pendingScaleFit = true;
    closeImportDialog();
    await nextTick();
    refreshMind(true);
    void persistStateNow();
    message.success(`已追加导入 ${full.boards.length} 个计划表`);
  }
}

function addTag() {
  const name = newTagName.value.trim();
  if (!name) {
    return;
  }
  state.tags.push({ id: createId(), name, color: palette[state.tags.length % palette.length] });
  newTagName.value = "";
}

function confirmDeleteTag(id: string) {
  const tag = state.tags.find((item) => item.id === id);
  if (!tag) return;
  const usedCount = state.tasks.filter((task) => task.tagIds.includes(id)).length;
  dialog.warning({
    title: "删除标签",
    content: usedCount > 0 ? `确定删除标签「${tag.name}」吗？它将从 ${usedCount} 个任务中移除。` : `确定删除标签「${tag.name}」吗？`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: () => {
      deleteTag(id);
    },
  });
}

function deleteTag(id: string) {
  state.tags = state.tags.filter((tag) => tag.id !== id);
  state.tasks.forEach((task) => {
    task.tagIds = task.tagIds.filter((tagId) => tagId !== id);
  });
}

function addCondition() {
  draftFilter.conditions.push({ id: createId(), field: "keyword", operator: "contains", value: "" });
}

function removeCondition(id: string) {
  draftFilter.conditions = draftFilter.conditions.filter((condition) => condition.id !== id);
}

function resetCondition(condition: TimeManagerFilterCondition) {
  if (condition.field === "completed") {
    condition.operator = "equals";
    condition.value = "false";
  } else if (condition.field === "scheduledAt") {
    condition.operator = "after";
    condition.value = "";
  } else {
    condition.operator = "contains";
    condition.value = "";
  }
}

function clearFilters() {
  activeFilterId.value = null;
  draftFilterName.value = "";
  draftFilter.logic = "all";
  draftFilter.nodeId = null;
  draftFilter.conditions = [];
  keyword.value = "";
}

function saveFilter() {
  const now = new Date().toISOString();
  const existing = activeFilterId.value ? state.filters.find((filter) => filter.id === activeFilterId.value) : undefined;
  if (existing) {
    Object.assign(existing, {
      name: draftFilterName.value.trim(),
      logic: draftFilter.logic,
      nodeId: draftFilter.nodeId,
      conditions: JSON.parse(JSON.stringify(draftFilter.conditions)),
      updatedAt: now,
    });
    return;
  }
  const filter: TimeManagerSavedFilter = {
    id: createId(),
    name: draftFilterName.value.trim(),
    logic: draftFilter.logic,
    nodeId: draftFilter.nodeId,
    conditions: JSON.parse(JSON.stringify(draftFilter.conditions)),
    createdAt: now,
    updatedAt: now,
  };
  state.filters.push(filter);
  activeFilterId.value = filter.id;
}

function applyFilter(id: string) {
  activeFilterId.value = id;
  loadFilter(id);
}

function loadFilter(id: string) {
  const filter = state.filters.find((item) => item.id === id);
  if (!filter) {
    return;
  }
  draftFilterName.value = filter.name;
  draftFilter.logic = filter.logic;
  draftFilter.nodeId = filter.nodeId && boardTasks.value.some((task) => task.id === filter.nodeId) ? filter.nodeId : null;
  draftFilter.conditions = JSON.parse(JSON.stringify(filter.conditions));
}

function confirmDeleteFilter(id: string) {
  const filter = state.filters.find((item) => item.id === id);
  if (!filter) return;
  dialog.warning({
    title: "删除过滤器",
    content: `确定删除过滤器「${filter.name}」吗？`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: () => {
      deleteFilter(id);
    },
  });
}

function deleteFilter(id: string) {
  state.filters = state.filters.filter((filter) => filter.id !== id);
  if (activeFilterId.value === id) {
    clearFilters();
  }
}

function operatorOptions(field: TimeManagerFilterCondition["field"]) {
  if (field === "scheduledAt") {
    return [
      { label: "早于", value: "before" },
      { label: "晚于", value: "after" },
      { label: "为空", value: "empty" },
      { label: "不为空", value: "notEmpty" },
    ];
  }
  if (field === "completed") {
    return [{ label: "等于", value: "equals" }];
  }
  return [
    { label: "包含", value: "contains" },
    { label: "等于", value: "equals" },
  ];
}

function matchesCondition(task: TimeManagerTask, condition: TimeManagerFilterCondition) {
  if (condition.field === "tag") {
    const value = String(condition.value);
    const selectedTag = state.tags.find((tag) => tag.id === value);
    return condition.operator === "equals"
      ? task.tagIds.includes(value)
      : task.tagIds.includes(value) ||
          task.tagIds.some((tagId) => tagName(tagId).toLowerCase().includes((selectedTag?.name ?? value).toLowerCase()));
  }
  if (condition.field === "completed") {
    return task.completed === (condition.value === true || condition.value === "true");
  }
  if (condition.field === "scheduledAt") {
    if (condition.operator === "empty") return !task.scheduledAt;
    if (condition.operator === "notEmpty") return Boolean(task.scheduledAt);
    if (!task.scheduledAt || !condition.value) return false;
    return condition.operator === "before"
      ? Date.parse(task.scheduledAt) < Date.parse(String(condition.value))
      : Date.parse(task.scheduledAt) > Date.parse(String(condition.value));
  }
  if (condition.operator === "equals") {
    const needle = String(condition.value).trim().toLowerCase();
    if (!needle) return true;
    return task.title.trim().toLowerCase() === needle
      || task.notes.trim().toLowerCase() === needle
      || task.tagIds.some((id) => tagName(id).trim().toLowerCase() === needle);
  }
  return matchesKeyword(task, String(condition.value));
}

function matchesKeyword(task: TimeManagerTask, value: string) {
  const needle = value.trim().toLowerCase();
  if (!needle) {
    return true;
  }
  return [task.title, task.notes, task.tagIds.map(tagName).join(" ")]
    .join(" ")
    .toLowerCase()
    .includes(needle);
}

function flattenTasks(tasks: TimeManagerTask[]) {
  const availableIds = new Set(tasks.map((task) => task.id));
  const rows: Array<{ task: TimeManagerTask; depth: number }> = [];
  const visit = (parentId: string | null, depth: number) => {
    tasks
      .filter((task) => (task.parentId && availableIds.has(task.parentId) ? task.parentId : null) === parentId)
      .sort((a, b) => a.sortOrder - b.sortOrder || a.createdAt.localeCompare(b.createdAt))
      .forEach((task) => {
        rows.push({ task, depth });
        visit(task.id, depth + 1);
      });
  };
  visit(null, 0);
  return rows;
}

function descendantIds(parentId: string) {
  const ids: string[] = [];
  const visit = (id: string) => {
    state.tasks.filter((task) => task.parentId === id).forEach((task) => {
      ids.push(task.id);
      visit(task.id);
    });
  };
  visit(parentId);
  return ids;
}

function collectNodeIds(node: NodeObj<TaskNodeMeta>) {
  const ids: string[] = [];
  node.children?.forEach((child) => {
    ids.push(child.id, ...collectNodeIds(child as NodeObj<TaskNodeMeta>));
  });
  return ids;
}

function tagName(id: string) {
  return state.tags.find((tag) => tag.id === id)?.name ?? "";
}

function openTask(id: string) {
  const switchingFromCalendar = viewMode.value !== "map";
  selectedTaskId.value = id;
  if (switchingFromCalendar) {
    pendingFocusTaskId = id;
    viewMode.value = "map";
  }
  openTaskEditor();
  if (!switchingFromCalendar) {
    nextTick(() => {
      const el = findTopic(id);
      if (el) {
        mind.value?.selectNode(el);
        mind.value?.scrollIntoView(el, true);
      }
    });
  }
}

function openTaskEditor() {
  detailsExpanded.value = false;
  activePanel.value = "editor";
}

function togglePanel(panel: Exclude<PanelName, null>) {
  activePanel.value = activePanel.value === panel ? null : panel;
}

async function goHome() {
  if (saveTimer) {
    window.clearTimeout(saveTimer);
    saveTimer = 0;
    if (loaded) await persistStateNow();
  } else if (activeSavePromise) {
    await activeSavePromise;
  }
  await router.push("/");
}

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

function openCalendarDay(date: Date) {
  calendarCursor.value = startOfDay(date);
  calendarMode.value = "day";
}

function toggleCalendarView() {
  viewMode.value = viewMode.value === "calendar" ? "map" : "calendar";
}

function centerMind() {
  if (viewMode.value !== "map") {
    pendingScaleFit = true;
    return;
  }
  mind.value?.scaleFit();
}

async function focusFirstSearchMatch() {
  const firstMatch = filteredTasks.value[0];
  if (!firstMatch) {
    return;
  }
  viewMode.value = "map";
  selectedTaskId.value = firstMatch.id;
  await nextTick();
  requestAnimationFrame(() => {
    const el = findTopic(firstMatch.id);
    if (!el) {
      return;
    }
    mind.value?.selectNode(el);
    mind.value?.scrollIntoView(el, true);
  });
}

function recordCanvasPointer(event: PointerEvent) {
  canvasPointerStart.value = { x: event.clientX, y: event.clientY };
}

function clearSelectionOnBlankTap(event: PointerEvent) {
  const start = canvasPointerStart.value;
  canvasPointerStart.value = null;
  if (!start) {
    return;
  }
  const moved = Math.hypot(event.clientX - start.x, event.clientY - start.y);
  if (moved > 8) {
    return;
  }
  const target = event.target instanceof Element ? event.target : null;
  const topic = target?.closest("me-tpc") as (HTMLElement & { nodeObj?: NodeObj<TaskNodeMeta> }) | null;
  if (topic) {
    const nodeId = topic.nodeObj?.id;
    const desktop = window.matchMedia("(min-width: 761px)").matches;
    if (desktop && state.settings.openDetailsOnNodeClick && nodeId && nodeId !== rootId.value) {
      selectedTaskId.value = nodeId;
      openTaskEditor();
    }
    return;
  }
  if (target?.closest(".tm-toolbar, .tm-floating-bottom, .tm-drawer, .context-menu")) {
    return;
  }
  mind.value?.clearSelection();
  selectedTaskId.value = null;
  if (activePanel.value === "editor") {
    activePanel.value = null;
  }
}

function captureExpandedNodeState(event: MouseEvent) {
  const target = event.target instanceof Element ? event.target : null;
  if (target?.closest("me-epd")) {
    syncCollapsedNodeIdsFromMind();
  }
}

function syncCollapsedNodeIdsFromMind() {
  if (!mind.value) {
    return;
  }
  const visibleNodeIds = new Set<string>();
  const collapsedVisibleNodeIds: string[] = [];
  const visit = (node: NodeObj<TaskNodeMeta>) => {
    visibleNodeIds.add(node.id);
    if (node.expanded === false) {
      collapsedVisibleNodeIds.push(node.id);
    }
    node.children?.forEach((child) => visit(child as NodeObj<TaskNodeMeta>));
  };
  visit(mind.value.getData().nodeData as NodeObj<TaskNodeMeta>);
  const collapsedNodeIds = [
    ...state.collapsedNodeIds.filter((id) => !visibleNodeIds.has(id)),
    ...collapsedVisibleNodeIds,
  ];
  const previousNodeIds = new Set(state.collapsedNodeIds);
  if (collapsedNodeIds.length === previousNodeIds.size && collapsedNodeIds.every((id) => previousNodeIds.has(id))) {
    return;
  }
  skipNextMindRefresh.value = true;
  state.collapsedNodeIds = collapsedNodeIds;
}

function undo() {
  if (viewMode.value !== "map") return;
  mind.value?.undo?.();
}

function redo() {
  if (viewMode.value !== "map") return;
  mind.value?.redo?.();
}

function findTopic(id: string) {
  try {
    return mind.value?.findEle(id);
  } catch {
    return null;
  }
}

function isMobileViewport() {
  return window.innerWidth <= 760 || window.matchMedia("(pointer: coarse)").matches;
}

function updateMobileViewport() {
  mobileViewportFrame = 0;
  const vv = window.visualViewport;
  if (!vv || !isMobileViewport()) {
    mobileViewportStyle.value = {};
    return;
  }
  const layoutHeight = window.innerHeight || document.documentElement.clientHeight;
  const keyboardInset = Math.max(0, Math.round(layoutHeight - (vv.height + vv.offsetTop)));
  const keyboardOpen = keyboardInset > 40 || layoutHeight - vv.height > 120;
  mobileViewportStyle.value = {
    "--tm-vv-height": `${Math.max(1, Math.round(vv.height))}px`,
    "--tm-keyboard-inset": `${keyboardInset}px`,
    "--tm-drawer-safe-bottom": keyboardOpen ? "0px" : "env(safe-area-inset-bottom, 0px)",
  };
  if (keyboardOpen) {
    ensureFocusedDrawerFieldVisible();
  }
}

function scheduleMobileViewportUpdate() {
  window.cancelAnimationFrame(mobileViewportFrame);
  mobileViewportFrame = window.requestAnimationFrame(updateMobileViewport);
}

function ensureFocusedDrawerFieldVisible() {
  const active = document.activeElement;
  if (!(active instanceof HTMLElement)) {
    return;
  }
  if (!active.closest(".tm-drawer-body")) {
    return;
  }
  window.clearTimeout(drawerFocusTimer);
  drawerFocusTimer = window.setTimeout(() => {
    active.scrollIntoView({ block: "nearest", behavior: "smooth" });
  }, 80);
}

function handleDrawerFocusIn(event: FocusEvent) {
  if (!isMobileViewport()) {
    return;
  }
  const target = event.target;
  if (target instanceof HTMLElement && (target.tagName === "INPUT" || target.tagName === "TEXTAREA")) {
    scheduleMobileViewportUpdate();
    window.clearTimeout(drawerFocusTimer);
    drawerFocusTimer = window.setTimeout(() => {
      target.scrollIntoView({ block: "nearest", behavior: "smooth" });
    }, 150);
  }
}

function lockPageViewport() {
  document.documentElement.classList.add("time-manager-page-lock");
  document.body.classList.add("time-manager-page-lock");
}

function unlockPageViewport() {
  document.documentElement.classList.remove("time-manager-page-lock");
  document.body.classList.remove("time-manager-page-lock");
}

function shiftCalendar(delta: number) {
  const current = calendarCursor.value;
  if (calendarMode.value === "month") {
    calendarCursor.value = new Date(current.getFullYear(), current.getMonth() + delta, 1);
  } else if (calendarMode.value === "week") {
    calendarCursor.value = addDays(current, delta * 7);
  } else {
    calendarCursor.value = addDays(current, delta);
  }
}

function conditionSelectValue(condition: TimeManagerFilterCondition) {
  return typeof condition.value === "boolean" ? String(condition.value) : condition.value;
}

function dateValue(value: string | boolean) {
  if (!value || typeof value === "boolean") {
    return null;
  }
  const parsed = Date.parse(value);
  return Number.isNaN(parsed) ? null : parsed;
}

function normalizeState(input: TimeManagerState): TimeManagerState {
  const now = new Date().toISOString();
  const boards: TimeManagerBoard[] = Array.isArray(input.boards)
    ? input.boards
        .filter((board) => board && typeof board.id === "string" && board.id)
        .map((board) => ({
          id: board.id,
          name: typeof board.name === "string" && board.name.trim() ? board.name.trim() : "未命名计划表",
          createdAt: board.createdAt || now,
          updatedAt: board.updatedAt || now,
        }))
    : [];
  if (!boards.length) {
    boards.push({ id: createId(), name: defaultBoardName, createdAt: now, updatedAt: now });
  }
  const boardIds = new Set(boards.map((board) => board.id));
  const activeBoardId = boardIds.has(input.activeBoardId) ? input.activeBoardId : boards[0].id;
  const validNodeIds = new Set([
    ...boardIds,
    ...(Array.isArray(input.tasks)
      ? input.tasks.map((task) => task.id).filter((id): id is string => typeof id === "string")
      : []),
  ]);
  return {
    boards,
    activeBoardId,
    tasks: Array.isArray(input.tasks)
      ? input.tasks.map((task, index) => ({
          id: task.id || createId(),
          boardId: boardIds.has(task.boardId) ? task.boardId : boards[0].id,
          title: typeof task.title === "string" ? task.title : "",
          icon: typeof task.icon === "string" ? task.icon : "",
          parentId: task.parentId ?? null,
          tagIds: Array.isArray(task.tagIds) ? task.tagIds : [],
          scheduledAt: task.scheduledAt || "",
          completed: Boolean(task.completed),
          notes: task.notes || "",
          sortOrder: Number.isFinite(task.sortOrder) ? task.sortOrder : index,
          createdAt: task.createdAt || new Date().toISOString(),
          updatedAt: task.updatedAt || new Date().toISOString(),
        }))
      : [],
    tags: Array.isArray(input.tags) ? input.tags : [],
    filters: Array.isArray(input.filters) ? input.filters : [],
    collapsedNodeIds: Array.isArray(input.collapsedNodeIds)
      ? [...new Set(input.collapsedNodeIds.filter((id): id is string => typeof id === "string" && validNodeIds.has(id)))]
      : [],
    settings: {
      calendarStartHour: input.settings?.calendarStartHour ?? 7,
      calendarEndHour: input.settings?.calendarEndHour ?? 22,
      openDetailsOnNodeClick: input.settings?.openDetailsOnNodeClick ?? false,
    },
  };
}

async function persistStateNow() {
  if (!loaded) return;
  if (saving) {
    saveAgain = true;
    if (activeSavePromise) await activeSavePromise;
    return;
  }
  saving = true;
  activeSavePromise = (async () => {
    try {
      await saveTimeManagerState(JSON.parse(JSON.stringify(state)));
    } catch (error) {
      message.error(error instanceof Error ? error.message : "保存时间管理器数据失败");
    } finally {
      saving = false;
      activeSavePromise = null;
      if (saveAgain) {
        saveAgain = false;
        await persistStateNow();
      }
    }
  })();
  await activeSavePromise;
}

function scheduleSave() {
  if (!loaded) return;
  window.clearTimeout(saveTimer);
  saveTimer = window.setTimeout(() => {
    saveTimer = 0;
    void persistStateNow();
  }, 350);
}

function createId() {
  return createClientId();
}

function startOfDay(date: Date) {
  return new Date(date.getFullYear(), date.getMonth(), date.getDate());
}

function startOfWeek(date: Date) {
  const day = date.getDay() || 7;
  return addDays(startOfDay(date), 1 - day);
}

function startOfMonth(date: Date) {
  return new Date(date.getFullYear(), date.getMonth(), 1);
}

function addDays(date: Date, days: number) {
  const next = new Date(date);
  next.setDate(next.getDate() + days);
  return next;
}

function isSameDay(left: Date, right: Date) {
  return left.getFullYear() === right.getFullYear() && left.getMonth() === right.getMonth() && left.getDate() === right.getDate();
}

function formatDate(date: Date) {
  return `${date.getMonth() + 1}/${date.getDate()}`;
}

function formatTime(value: string) {
  return new Date(value).toLocaleTimeString(appLocale.value, { hour: "2-digit", minute: "2-digit" });
}

function formatDateTime(value: string) {
  return new Date(value).toLocaleString(appLocale.value, { month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit" });
}

const palette = ["#2563eb", "#16a34a", "#d97706", "#dc2626", "#7c3aed", "#0891b2"];
</script>

<style scoped>
:global(html.time-manager-page-lock),
:global(body.time-manager-page-lock) {
  width: 100%;
  height: 100%;
  overflow: hidden;
  overscroll-behavior: none;
  touch-action: manipulation;
}

.time-manager {
  position: fixed;
  inset: 0;
  width: 100%;
  height: 100dvh;
  overflow: hidden;
  background: #eef3f7;
  color: #172632;
  overscroll-behavior: none;
  user-select: none;
  -webkit-user-select: none;
  -webkit-touch-callout: none;
}

.time-manager :deep(input),
.time-manager :deep(textarea),
.time-manager :deep([contenteditable="true"]),
.time-manager :deep([contenteditable="plaintext-only"]) {
  user-select: text;
  -webkit-user-select: text;
  -webkit-touch-callout: default;
}

.tm-canvas-shell,
.tm-mind-elixir {
  width: 100%;
  height: 100%;
}

.tm-mind-elixir :deep(.map-container) {
  width: 100%;
  height: 100%;
  background: #eef3f7;
  touch-action: none;
}

.tm-mind-elixir :deep(me-tpc) {
  box-shadow: 0 10px 22px rgba(42, 61, 78, 0.1);
  max-width: min(280px, 62vw);
}

.tm-mind-elixir :deep(me-tpc.selected) {
  box-shadow: 0 0 0 3px rgba(37, 99, 235, 0.2), 0 12px 26px rgba(42, 61, 78, 0.16);
}

.tm-mind-elixir :deep(me-parent me-tpc .insert-preview) {
  left: -22px;
  width: calc(100% + 72px);
}

.tm-mind-elixir :deep(me-parent me-tpc .insert-preview.show) {
  background: #0ea5e9;
  opacity: 0.88;
  box-shadow: 0 0 0 2px rgba(255, 255, 255, 0.92), 0 8px 18px rgba(14, 116, 144, 0.28);
}

.tm-mind-elixir :deep(me-parent me-tpc .insert-preview.before) {
  height: 18px;
  top: -18px;
}

.tm-mind-elixir :deep(me-parent me-tpc .insert-preview.after) {
  height: 18px;
  bottom: -18px;
}

.tm-mind-elixir :deep(me-parent me-tpc .insert-preview.in.show) {
  background: rgba(14, 165, 233, 0.2);
  outline: 3px solid #0ea5e9;
  outline-offset: 3px;
}

.tm-floating-top {
  position: absolute;
  top: 12px;
  left: 12px;
  z-index: 20;
  pointer-events: none;
}

.tm-toolbar,
.tm-floating-bottom,
.tm-calendar-toolbar,
.tm-drawer {
  border: 1px solid rgba(54, 77, 99, 0.14);
  border-radius: 8px;
  background: rgba(255, 255, 255, 0.9);
  box-shadow: 0 14px 34px rgba(42, 61, 78, 0.12);
  backdrop-filter: blur(14px);
  pointer-events: auto;
}

.tm-toolbar {
  display: flex;
  align-items: center;
  gap: 6px;
  padding: 8px;
}

.tm-search {
  width: 210px;
}

.tm-board-trigger {
  max-width: 220px;
  flex: 0 0 auto;
}

.tm-board-trigger :deep(.n-button__content) {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  min-width: 0;
}

.tm-board-trigger-name {
  overflow: hidden;
  max-width: 150px;
  font-weight: 600;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.tm-board-trigger-caret {
  color: #71808b;
  font-size: 14px;
}

.tm-board-menu {
  width: min(300px, calc(100vw - 40px));
  display: grid;
  gap: 10px;
  padding: 2px;
  color: #243746;
}

.tm-board-menu-header {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
}

.tm-board-menu-header strong {
  font-size: 14px;
}

.tm-board-menu-header small,
.tm-board-item-main small {
  color: #71808b;
  font-size: 12px;
}

.tm-board-list {
  display: grid;
  gap: 4px;
  max-height: min(320px, 50dvh);
  overflow-y: auto;
}

.tm-board-item {
  display: flex;
  align-items: center;
  gap: 4px;
  min-height: 34px;
  padding: 2px 4px;
  border: 1px solid transparent;
  border-radius: 6px;
}

.tm-board-item:hover {
  background: #f1f5f9;
}

.tm-board-item.active {
  border-color: rgba(37, 99, 235, 0.35);
  background: rgba(37, 99, 235, 0.08);
}

.tm-board-item-main {
  display: flex;
  flex: 1;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  min-width: 0;
  padding: 4px 6px;
  border: 0;
  background: transparent;
  color: inherit;
  font: inherit;
  text-align: left;
  cursor: pointer;
}

.tm-board-item-name {
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.tm-board-item.active .tm-board-item-name {
  color: #1d4ed8;
  font-weight: 600;
}

.tm-board-menu-io {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 8px;
  padding-top: 8px;
  border-top: 1px solid rgba(54, 77, 99, 0.1);
}

.tm-hidden-file-input {
  display: none;
}

.tm-import-dialog {
  display: grid;
  gap: 14px;
}

.tm-import-summary {
  padding: 10px 12px;
  border-radius: 8px;
  background: #f3f7fa;
  border: 1px solid rgba(54, 77, 99, 0.12);
}

.tm-import-summary strong {
  display: block;
  font-size: 13px;
  color: #172632;
  word-break: break-all;
}

.tm-import-summary p {
  margin: 4px 0 0;
  font-size: 12px;
  color: #5b6e7c;
  line-height: 1.5;
}

.tm-import-modes {
  display: grid;
  gap: 8px;
}

.tm-import-modes--sub {
  padding-left: 4px;
}

.tm-import-field {
  display: grid;
  gap: 6px;
}

.tm-import-field span {
  font-size: 12px;
  font-weight: 600;
  color: #465a69;
}

.tm-import-warning {
  margin: 0;
  padding: 8px 10px;
  border-radius: 7px;
  background: #fef2f2;
  border: 1px solid #fecaca;
  color: #b91c1c;
  font-size: 12px;
  line-height: 1.5;
}

.tm-import-footer {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

.tm-settings-popover {
  width: min(300px, calc(100vw - 40px));
  display: grid;
  gap: 12px;
  padding: 2px;
  color: #243746;
}

.tm-settings-popover strong {
  font-size: 14px;
}

.tm-settings-popover p {
  margin: 0;
  color: #71808b;
  font-size: 12px;
  line-height: 1.55;
}

.tm-floating-bottom {
  position: absolute;
  left: 50%;
  bottom: 14px;
  z-index: 20;
  display: flex;
  gap: 8px;
  padding: 8px;
  transform: translateX(-50%);
}

.tm-drawer-backdrop {
  display: none;
}

.tm-calendar-more {
  display: none;
  border: 0;
  border-radius: 4px;
  padding: 2px 4px;
  background: rgba(37, 99, 235, 0.12);
  color: #1d4ed8;
  font-size: 10px;
  font-weight: 700;
  text-align: center;
  cursor: pointer;
}

.tm-drawer {
  position: absolute;
  top: 86px;
  bottom: 14px;
  left: 12px;
  z-index: 30;
  width: min(380px, calc(100vw - 24px));
  display: grid;
  grid-template-rows: auto minmax(0, 1fr);
  overflow: hidden;
  opacity: 0;
  pointer-events: none;
  transform: translateX(calc(-100% - 18px));
  transition: transform 0.18s ease, opacity 0.18s ease;
}

.tm-drawer--right {
  right: 12px;
  left: auto;
  transform: translateX(calc(100% + 18px));
}

.tm-drawer.open {
  opacity: 1;
  pointer-events: auto;
  transform: translateX(0);
}

.tm-drawer-header {
  min-height: 52px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 10px 12px;
  border-bottom: 1px solid rgba(54, 77, 99, 0.12);
}

.tm-drawer-body {
  min-height: 0;
  display: grid;
  align-content: start;
  gap: 12px;
  padding: 12px;
  overflow: auto;
}

.tm-task-title-row {
  display: grid;
  grid-template-columns: 38px minmax(0, 1fr);
  gap: 8px;
  align-items: center;
}

.tm-task-icon-button {
  width: 38px;
  height: 34px;
  display: grid;
  place-items: center;
  padding: 0;
  border: 1px solid rgba(54, 77, 99, 0.16);
  border-radius: 6px;
  background: rgba(238, 243, 247, 0.72);
  color: #60707e;
  cursor: pointer;
  font-size: 21px;
}

.tm-task-icon-button:hover,
.tm-task-icon-button:focus-visible {
  border-color: rgba(37, 99, 235, 0.42);
  background: rgba(219, 234, 254, 0.66);
  color: #2563eb;
}

.tm-task-icon-button:focus-visible {
  outline: 2px solid rgba(37, 99, 235, 0.24);
  outline-offset: 2px;
}

.tm-icon-picker {
  width: min(272px, calc(100vw - 80px));
  max-height: min(60dvh, 420px);
  display: grid;
  gap: 12px;
  overflow: auto;
}

.tm-icon-picker-header {
  min-height: 26px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.tm-icon-group {
  display: grid;
  gap: 6px;
}

.tm-icon-group small {
  color: #60707e;
  font-weight: 600;
}

.tm-icon-grid {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(30px, 1fr));
  gap: 4px;
}

.tm-icon-grid button {
  width: 32px;
  height: 32px;
  display: grid;
  place-items: center;
  padding: 0;
  border: 1px solid transparent;
  border-radius: 7px;
  background: transparent;
  cursor: pointer;
  font-size: 20px;
}

.tm-icon-grid button:hover,
.tm-icon-grid button:focus-visible {
  background: #eef3f7;
}

.tm-icon-grid button.selected {
  border-color: rgba(37, 99, 235, 0.42);
  background: #dbeafe;
  box-shadow: inset 0 0 0 1px rgba(37, 99, 235, 0.1);
}

.tm-detail-toggle {
  display: none;
  width: 100%;
  min-height: 40px;
  align-items: center;
  gap: 12px;
  padding: 7px 2px;
  border: 0;
  background: transparent;
  color: #2563eb;
  cursor: pointer;
  font: inherit;
  font-weight: 600;
}

.tm-detail-toggle::before,
.tm-detail-toggle::after {
  min-width: 20px;
  flex: 1 1 auto;
  border-top: 1px dashed rgba(71, 103, 134, 0.28);
  content: "";
}

.tm-detail-toggle-label {
  flex: 0 0 auto;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  white-space: nowrap;
}

.tm-detail-toggle:hover,
.tm-detail-toggle:focus-visible {
  color: #1d4ed8;
}

.tm-detail-toggle:focus-visible {
  border-radius: 6px;
  outline: 2px solid rgba(37, 99, 235, 0.28);
  outline-offset: 2px;
}

.tm-detail-toggle .n-icon {
  flex: 0 0 auto;
  transition: transform 0.18s ease;
}

.tm-detail-toggle .n-icon.expanded {
  transform: rotate(180deg);
}

.tm-detail-options {
  display: grid;
  gap: 12px;
}

.tm-condition-list,
.tm-saved-list,
.tm-tag-list {
  display: grid;
  gap: 8px;
}

.tm-condition-row {
  display: grid;
  grid-template-columns: minmax(72px, 0.9fr) minmax(72px, 0.8fr) minmax(100px, 1.1fr) 34px;
  gap: 6px;
  align-items: center;
}

.tm-row-actions,
.tm-calendar-toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.tm-saved-filter {
  width: 100%;
  min-height: 36px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 0 4px 0 10px;
  border: 1px solid rgba(54, 77, 99, 0.12);
  border-radius: 8px;
  background: #f7fafc;
  color: #21313d;
  text-align: left;
  cursor: pointer;
}

.tm-saved-filter.active {
  border-color: #153243;
  background: #e6eef4;
}

.tm-tag {
  --tag-color: #2563eb;
  display: inline-flex;
  align-items: center;
  gap: 4px;
  justify-self: start;
  padding: 3px 8px;
  border-radius: 999px;
  background: color-mix(in srgb, var(--tag-color) 14%, white);
  color: #1f3442;
  font-size: 12px;
}

.tm-tag button {
  border: 0;
  background: transparent;
  color: inherit;
  cursor: pointer;
}

.tm-empty-state {
  padding: 18px;
  color: #657482;
}

.tm-calendar-surface {
  width: 100%;
  height: 100%;
  display: grid;
  grid-template-rows: auto minmax(0, 1fr);
  gap: 10px;
  padding: 86px 12px 12px;
  background: #eef3f7;
}

.tm-calendar-toolbar {
  justify-content: flex-start;
  padding: 10px;
}

.tm-calendar-grid {
  min-height: 0;
  overflow: auto;
  padding: 10px;
  display: grid;
  grid-template-columns: repeat(7, minmax(130px, 1fr));
  grid-auto-rows: minmax(130px, 1fr);
  gap: 8px;
  border: 1px solid rgba(54, 77, 99, 0.14);
  border-radius: 8px;
  background: rgba(255, 255, 255, 0.9);
}

.tm-calendar-grid.mode-week {
  grid-auto-rows: minmax(68vh, 1fr);
}

.tm-calendar-grid.mode-day {
  grid-template-columns: 1fr;
  grid-auto-rows: minmax(68vh, 1fr);
}

.tm-day-cell {
  min-width: 0;
  display: grid;
  align-content: start;
  gap: 6px;
  padding: 8px;
  border: 1px solid rgba(54, 77, 99, 0.1);
  border-radius: 8px;
  background: #f8fbfd;
}

.tm-day-cell.today {
  border-color: #2563eb;
}

.tm-day-cell header {
  display: flex;
  justify-content: space-between;
  gap: 8px;
}

.tm-day-cell small {
  color: #657482;
}

.tm-calendar-task {
  min-width: 0;
  display: grid;
  grid-template-columns: 44px minmax(0, 1fr);
  gap: 6px;
  align-items: center;
  padding: 6px;
  border: 0;
  border-radius: 7px;
  background: #e8f0f6;
  color: #1f3442;
  text-align: left;
  cursor: pointer;
}

.tm-calendar-task.has-icon {
  grid-template-columns: 44px 24px minmax(0, 1fr);
}

.tm-calendar-task time {
  color: #60707e;
  font-size: 12px;
}

.tm-calendar-task-title {
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.tm-calendar-task-icon {
  font-size: 17px;
  text-align: center;
}

.tm-calendar-task.done .tm-calendar-task-title {
  color: #788895;
  text-decoration: line-through;
}

.tm-completion-effect {
  position: absolute;
  z-index: 80;
  width: 0;
  height: 0;
  pointer-events: none;
}

.tm-completion-effect::before,
.tm-completion-effect::after {
  position: absolute;
  left: 0;
  top: 0;
  width: 42px;
  height: 42px;
  border: 2px solid rgba(22, 163, 74, 0.72);
  border-radius: 50%;
  content: "";
  opacity: 0;
  transform: translate(-50%, -50%) scale(0.25);
  animation: tm-completion-ring 650ms ease-out both;
}

.tm-completion-effect::after {
  border-color: rgba(37, 99, 235, 0.42);
  animation-delay: 80ms;
}

.tm-completion-effect span {
  position: absolute;
  left: -17px;
  top: -17px;
  width: 34px;
  height: 34px;
  display: grid;
  place-items: center;
  border: 3px solid rgba(255, 255, 255, 0.94);
  border-radius: 50%;
  background: #16a34a;
  box-shadow: 0 7px 18px rgba(22, 163, 74, 0.28);
  color: #ffffff;
  font-size: 20px;
  font-weight: 800;
  animation: tm-completion-check 700ms cubic-bezier(0.16, 1, 0.3, 1) both;
}

@keyframes tm-completion-ring {
  0% {
    opacity: 0.9;
    transform: translate(-50%, -50%) scale(0.25);
  }
  100% {
    opacity: 0;
    transform: translate(-50%, -50%) scale(1.75);
  }
}

@keyframes tm-completion-check {
  0% {
    opacity: 0;
    transform: scale(0.25) rotate(-18deg);
  }
  28% {
    opacity: 1;
    transform: scale(1.18) rotate(5deg);
  }
  58% {
    opacity: 1;
    transform: scale(1) rotate(0);
  }
  100% {
    opacity: 0;
    transform: scale(0.92) rotate(0);
  }
}

@media (max-width: 760px) {
  .time-manager {
    height: 100dvh;
    min-height: 100dvh;
    max-height: 100dvh;
  }

  .tm-floating-top {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
  }

  .tm-toolbar {
    width: 100%;
    padding: calc(6px + env(safe-area-inset-top, 0px)) 10px 6px 6px;
    border-top: 0;
    border-right: 0;
    border-left: 0;
    border-radius: 0;
    background: #ffffff;
    box-shadow: 0 1px 3px rgba(42, 61, 78, 0.06);
    backdrop-filter: none;
    -webkit-backdrop-filter: none;
    overflow-x: auto;
    scrollbar-width: none;
  }

  .tm-toolbar > * {
    flex-shrink: 0;
  }

  .tm-toolbar::-webkit-scrollbar {
    display: none;
  }

  .tm-search {
    width: 112px;
    flex: 0 0 112px;
  }

  .tm-board-trigger {
    max-width: 150px;
  }

  .tm-board-trigger-name {
    max-width: 88px;
  }

  .tm-desktop-settings {
    display: none !important;
  }

  .tm-mind-elixir :deep(me-parent me-tpc .insert-preview) {
    left: -34px;
    width: calc(100% + 128px);
  }

  .tm-mind-elixir :deep(me-parent me-tpc .insert-preview.before) {
    height: 24px;
    top: -24px;
  }

  .tm-mind-elixir :deep(me-parent me-tpc .insert-preview.after) {
    height: 24px;
    bottom: -24px;
  }

  .tm-floating-bottom {
    right: 0;
    bottom: 0;
    left: 0;
    justify-content: center;
    padding: 6px 6px calc(6px + env(safe-area-inset-bottom, 0px));
    border-right: 0;
    border-bottom: 0;
    border-left: 0;
    border-radius: 0;
    transform: none;
  }

  .tm-drawer-backdrop {
    display: block;
    position: fixed;
    inset: 0;
    z-index: 28;
    background: rgba(15, 23, 42, 0.28);
  }

  .tm-drawer,
  .tm-drawer--right {
    position: fixed;
    top: auto;
    right: 0;
    bottom: 0;
    left: 0;
    z-index: 44;
    width: auto;
    max-height: min(76dvh, calc(var(--tm-vv-height, 100dvh) - 64px - env(safe-area-inset-top, 0px)), 640px);
    padding-bottom: var(--tm-drawer-safe-bottom, env(safe-area-inset-bottom, 0px));
    border-right: 0;
    border-bottom: 0;
    border-left: 0;
    border-radius: 12px 12px 0 0;
    transform: translateY(calc(100% + 18px));
  }

  .tm-drawer.open,
  .tm-drawer--right.open {
    bottom: var(--tm-keyboard-inset, 0px);
    transform: translateY(0);
  }

  .time-manager :deep(input),
  .time-manager :deep(textarea),
  .time-manager :deep(.n-input__input-el),
  .time-manager :deep(.n-input__textarea-el) {
    font-size: 16px;
  }

  .tm-detail-toggle {
    display: flex;
  }

  .tm-detail-options:not(.expanded) {
    display: none;
  }

  .tm-drawer--right .tm-drawer-body {
    overscroll-behavior: contain;
    scroll-padding-bottom: 16px;
  }

  .tm-condition-row {
    grid-template-columns: 1fr;
  }

  .tm-calendar-surface {
    height: 100dvh;
    padding: calc(58px + env(safe-area-inset-top, 0px)) 0 env(safe-area-inset-bottom, 0px);
    gap: 0;
    overflow: hidden;
  }

  .tm-calendar-toolbar {
    border-right: 0;
    border-left: 0;
    border-radius: 0;
    flex-wrap: wrap;
  }

  .tm-calendar-grid {
    grid-template-columns: repeat(7, minmax(0, 1fr));
    grid-auto-rows: minmax(76px, auto);
    gap: 3px;
    padding: 3px;
    border-right: 0;
    border-bottom: 0;
    border-left: 0;
    border-radius: 0;
    overflow-y: auto;
    -webkit-overflow-scrolling: touch;
  }

  .tm-calendar-grid.mode-week {
    grid-template-columns: repeat(7, minmax(0, 1fr));
    grid-auto-rows: minmax(220px, auto);
  }

  .tm-calendar-grid.mode-day {
    grid-template-columns: 1fr;
    grid-auto-rows: minmax(240px, auto);
    padding: 8px;
  }

  .tm-day-cell {
    gap: 3px;
    padding: 4px;
    border-radius: 5px;
  }

  .tm-day-cell header {
    align-items: center;
    min-height: 18px;
    font-size: 11px;
  }

  .tm-day-cell small {
    font-size: 10px;
  }

  .tm-calendar-task {
    grid-template-columns: 1fr;
    gap: 0;
    min-height: 22px;
    padding: 2px 3px;
    border-radius: 4px;
    font-size: 10px;
  }

  .tm-calendar-task.has-icon {
    grid-template-columns: 17px minmax(0, 1fr);
  }

  .tm-calendar-task-icon {
    font-size: 12px;
  }

  .tm-calendar-grid:not(.mode-day) .tm-calendar-task time {
    display: none;
  }

  .tm-calendar-grid:not(.mode-day) .tm-calendar-task:nth-of-type(n + 4) {
    display: none;
  }

  .tm-calendar-grid:not(.mode-day) .tm-calendar-more {
    display: block;
    min-height: 22px;
  }

  .tm-calendar-grid.mode-day .tm-day-cell {
    padding: 10px;
    gap: 8px;
  }

  .tm-calendar-grid.mode-day .tm-calendar-task {
    grid-template-columns: 48px minmax(0, 1fr);
    gap: 8px;
    min-height: 38px;
    padding: 8px 10px;
    border-radius: 7px;
    font-size: 13px;
  }

  .tm-calendar-grid.mode-day .tm-calendar-task.has-icon {
    grid-template-columns: 48px 24px minmax(0, 1fr);
  }

  .tm-calendar-grid.mode-day .tm-calendar-task time {
    display: block;
    font-size: 12px;
  }

  .tm-calendar-grid.mode-day .tm-calendar-task-icon {
    font-size: 16px;
  }
}

@media (display-mode: standalone) {
  .tm-floating-top {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
  }

  .tm-toolbar {
    width: 100%;
    padding: calc(6px + env(safe-area-inset-top, 0px)) 8px 6px;
    border-top: 0;
    border-right: 0;
    border-left: 0;
    border-radius: 0;
    background: #ffffff;
    box-shadow: 0 1px 3px rgba(42, 61, 78, 0.06);
    backdrop-filter: none;
    -webkit-backdrop-filter: none;
    overflow-x: auto;
    scrollbar-width: none;
  }
}

:global(html.is-pwa-standalone) .tm-floating-top {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  z-index: 42;
}

:global(html.is-pwa-standalone) .tm-toolbar {
  width: 100%;
  padding: calc(6px + env(safe-area-inset-top, 0px)) 8px 6px;
  border-top: 0;
  border-right: 0;
  border-left: 0;
  border-radius: 0;
  background: #ffffff;
  box-shadow: 0 1px 3px rgba(42, 61, 78, 0.06);
  backdrop-filter: none;
  -webkit-backdrop-filter: none;
  overflow-x: auto;
  scrollbar-width: none;
}
</style>
