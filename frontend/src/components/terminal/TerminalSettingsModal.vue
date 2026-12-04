<template>
  <n-modal
    :show="show"
    preset="card"
    :title="title"
    class="terminal-dialog terminal-settings-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <n-form label-placement="top">
      <div class="terminal-settings-layout">
        <section class="terminal-settings-card">
          <div class="terminal-settings-heading">
            <h3>显示 <terminal-setting-help text="字体和间距会立即应用到已打开终端。" /></h3>
            <n-button size="tiny" secondary @click="emit('reset-appearance')">恢复默认显示</n-button>
          </div>
          <n-form-item label="配色主题">
            <terminal-theme-picker v-model="draft.themeId" />
          </n-form-item>
          <n-form-item>
            <template #label>终端字体 <terminal-setting-help text="按顺序尝试本机已安装字体；也可以直接输入自定义 CSS 字体栈。" /></template>
            <n-input
              v-model:value="draft.fontFamily"
              placeholder='例如："DejaVu Sans Mono", monospace'
              clearable
            />
          </n-form-item>
          <div class="terminal-settings-grid terminal-settings-grid--three">
            <n-form-item label="字体大小">
              <n-input-number v-model:value="draft.fontSize" :min="10" :max="28" :step="1" />
            </n-form-item>
            <n-form-item label="行高">
              <n-input-number v-model:value="draft.lineHeight" :min="1" :max="2" :step="0.05" />
            </n-form-item>
            <n-form-item label="字符间距">
              <n-input-number v-model:value="draft.letterSpacing" :min="0" :max="4" :step="0.5" />
            </n-form-item>
          </div>
          <n-form-item>
            <template #label>行信息侧栏 <terminal-setting-help text="时间取浏览器收到并解析该行时的本地时间；启用前的历史行不补记时间。" /></template>
            <div class="terminal-settings-switches">
              <n-checkbox v-model:checked="draft.showLineNumbers">显示行号</n-checkbox>
              <n-checkbox v-model:checked="draft.showLineTimestamps">显示时间</n-checkbox>
            </div>
          </n-form-item>
        </section>

        <section class="terminal-settings-card">
          <h3>缓存与录制 <terminal-setting-help text="回滚设置对新打开或重新连接的终端生效；录制达到上限后停止追加并提示。" /></h3>
          <div class="terminal-settings-grid">
            <n-form-item>
              <template #label>回滚缓冲区（输出行） <terminal-setting-help text="按 120 列折算；窄屏自动增加内部屏幕行容量。" /></template>
              <n-input-number v-model:value="draft.scrollbackLines" :min="1000" :max="500000" :step="10000" />
            </n-form-item>
            <n-form-item label="单次录制上限（MiB）">
              <n-input-number v-model:value="draft.recordingMaxMiB" :min="1" :max="500" :step="10" />
            </n-form-item>
          </div>
        </section>

        <section class="terminal-settings-card terminal-settings-card--wide">
          <h3>交互</h3>
          <div class="terminal-settings-options">
            <n-checkbox v-model:checked="draft.showCommandComposer">显示底部命令编辑和发送框</n-checkbox>
            <n-checkbox v-model:checked="draft.copyOnSelect">选中终端文本后自动复制</n-checkbox>
            <span class="terminal-setting-with-help">
              <n-checkbox v-model:checked="draft.pasteOnRightClick">在终端内右键时自动粘贴</n-checkbox>
              <terminal-setting-help text="无读取权限时保留浏览器原生右键菜单；不会额外发送回车，但多行内容仍可能被远程 Shell 执行。" />
            </span>
          </div>
          <div class="terminal-clipboard-permission">
            <span>剪贴板读取权限：{{ clipboardPermissionLabel }}</span>
            <n-button size="small" secondary :loading="clipboardPermissionState === 'checking'" @click="emit('request-clipboard')">检测/授权</n-button>
          </div>
        </section>
      </div>
    </n-form>
    <template #footer>
      <div class="terminal-dialog-actions">
        <n-button @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" @click="emit('save')">保存</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NCheckbox, NForm, NFormItem, NInput, NInputNumber, NModal } from "naive-ui";
import TerminalSettingHelp from "./TerminalSettingHelp.vue";
import TerminalThemePicker from "./TerminalThemePicker.vue";
import type { TerminalPreferences } from "./terminalPreferences";

withDefaults(defineProps<{
  show: boolean;
  draft: TerminalPreferences;
  clipboardPermissionState: string;
  clipboardPermissionLabel: string;
  title?: string;
}>(), {
  title: "终端设置（SSH 与串口共用）",
});

const emit = defineEmits<{
  "update:show": [value: boolean];
  "reset-appearance": [];
  "request-clipboard": [];
  save: [];
}>();

const dialogStyle = { width: "var(--terminal-dialog-width, min(860px, calc(100vw - 32px)))" };
</script>

<style scoped>
.terminal-settings-layout {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 12px;
}

.terminal-settings-card {
  min-width: 0;
  padding: 14px 14px 10px;
  border: 1px solid #2b3a44;
  border-radius: 9px;
  background: #121a20;
}

.terminal-settings-card--wide {
  grid-column: 1 / -1;
}

.terminal-settings-card h3 {
  margin: 0 0 10px;
  color: #dce7ec;
  font-size: 14px;
}

.terminal-settings-heading {
  min-height: 28px;
  margin-bottom: 10px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
}

.terminal-settings-heading h3 {
  margin: 0;
}

.terminal-settings-card :deep(.n-form-item) {
  margin-bottom: 10px;
}

.terminal-settings-card > :last-child {
  margin-bottom: 0;
}

.terminal-settings-grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 0 12px;
}

.terminal-settings-grid--three {
  grid-template-columns: repeat(3, minmax(0, 1fr));
}

.terminal-settings-grid :deep(.n-input-number) {
  width: 100%;
}

.terminal-settings-switches {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, max-content));
  gap: 10px 22px;
}

.terminal-settings-options {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 10px 18px;
}

.terminal-setting-with-help {
  display: inline-flex;
  align-items: center;
  gap: 4px;
}

.terminal-clipboard-permission {
  padding-top: 2px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  color: #95a9b5;
  font-size: 12px;
}

.terminal-dialog-actions {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 10px;
}

:global(.terminal-settings-dialog) {
  --terminal-dialog-width: min(860px, calc(100vw - 32px));
}

@media (max-width: 760px) {
  .terminal-settings-layout,
  .terminal-settings-grid,
  .terminal-settings-grid--three,
  .terminal-settings-options {
    grid-template-columns: 1fr;
  }

  .terminal-settings-card--wide {
    grid-column: auto;
  }
}
</style>
