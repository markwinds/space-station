<template>
  <div
    v-if="menu.show && contextTab"
    ref="menuRef"
    class="ssh-tab-context-menu"
    :style="{ left: `${clampedPosition.x}px`, top: `${clampedPosition.y}px` }"
    role="menu"
    tabindex="-1"
    @pointerdown.stop
    @keydown="handleMenuKeydown"
  >
    <div class="ssh-tab-context-heading">
      <span class="ssh-status-dot" :class="contextTab.status" />
      <strong>{{ tabTitle(contextTab) }}</strong>
    </div>
    <button type="button" role="menuitem" @click="emit('rename', contextTab)">重命名 <kbd>双击</kbd></button>
    <button type="button" role="menuitem" @click="emit('toggle-pin', contextTab)">{{ contextTab.pinned ? "取消固定" : "固定标签" }}</button>
    <button type="button" role="menuitem" @click="emit('duplicate', contextTab)">复制连接</button>
    <div class="ssh-tab-context-divider" />
    <button type="button" role="menuitem" @click="emit('close', contextTab.id)">关闭</button>
    <button type="button" role="menuitem" :disabled="!canCloseOthers" @click="emit('close-others', contextTab.id)">关闭其他标签</button>
    <button type="button" role="menuitem" :disabled="!canCloseRight" @click="emit('close-right', contextTab.id)">关闭右侧标签</button>
  </div>

  <n-modal
    :show="renameShow"
    preset="card"
    title="重命名会话"
    class="terminal-dialog ssh-rename-tab-dialog"
    :style="dialogStyle"
    @update:show="emit('update:renameShow', $event)"
  >
    <n-form-item label="标签名称">
      <n-input
        :value="renameDraft"
        maxlength="48"
        clearable
        autofocus
        placeholder="例如：生产环境日志"
        @update:value="emit('update:renameDraft', $event)"
        @keyup.enter="emit('save-rename')"
      />
    </n-form-item>
    <p class="ssh-dialog-hint">只修改当前会话标签，不会更改主机名称。</p>
    <template #footer>
      <n-space justify="end">
        <n-button @click="emit('update:renameShow', false)">取消</n-button>
        <n-button type="primary" @click="emit('save-rename')">保存</n-button>
      </n-space>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NFormItem, NInput, NModal, NSpace } from "naive-ui";
import { nextTick, reactive, ref, watch } from "vue";
import { tabTitle, type TerminalTab } from "./sshTypes";

const props = defineProps<{
  menu: { show: boolean; x: number; y: number; tabId: string };
  contextTab?: TerminalTab;
  canCloseOthers: boolean;
  canCloseRight: boolean;
  renameShow: boolean;
  renameDraft: string;
}>();

const emit = defineEmits<{
  rename: [tab: TerminalTab];
  "toggle-pin": [tab: TerminalTab];
  duplicate: [tab: TerminalTab];
  close: [tabId: string];
  "close-others": [tabId: string];
  "close-right": [tabId: string];
  "close-menu": [];
  "update:renameShow": [value: boolean];
  "update:renameDraft": [value: string];
  "save-rename": [];
}>();

const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };
const menuRef = ref<HTMLElement | null>(null);
const clampedPosition = reactive({ x: 8, y: 8 });

function clampMenuToViewport() {
  const vv = window.visualViewport;
  const vpLeft = vv?.offsetLeft ?? 0;
  const vpTop = vv?.offsetTop ?? 0;
  const vpWidth = vv?.width ?? window.innerWidth;
  const vpHeight = vv?.height ?? window.innerHeight;
  const rect = menuRef.value?.getBoundingClientRect();
  const menuWidth = rect?.width || 202;
  const menuHeight = rect?.height || 260;
  const pad = 8;
  const maxLeft = Math.max(vpLeft + pad, vpLeft + vpWidth - menuWidth - pad);
  const maxTop = Math.max(vpTop + pad, vpTop + vpHeight - menuHeight - pad);
  clampedPosition.x = Math.round(Math.max(vpLeft + pad, Math.min(props.menu.x, maxLeft)));
  clampedPosition.y = Math.round(Math.max(vpTop + pad, Math.min(props.menu.y, maxTop)));
}

function getEnabledMenuItems(): HTMLButtonElement[] {
  if (!menuRef.value) return [];
  return Array.from(menuRef.value.querySelectorAll<HTMLButtonElement>('button[role="menuitem"]:not(:disabled)'));
}

function handleMenuKeydown(event: KeyboardEvent) {
  if (event.key === "Escape") {
    event.preventDefault();
    event.stopPropagation();
    emit("close-menu");
    return;
  }
  const items = getEnabledMenuItems();
  if (!items.length) return;
  const activeIndex = items.indexOf(document.activeElement as HTMLButtonElement);
  if (event.key === "ArrowDown") {
    event.preventDefault();
    items[(activeIndex + 1 + items.length) % items.length]?.focus();
  } else if (event.key === "ArrowUp") {
    event.preventDefault();
    items[(activeIndex - 1 + items.length) % items.length]?.focus();
  } else if (event.key === "Home") {
    event.preventDefault();
    items[0]?.focus();
  } else if (event.key === "End") {
    event.preventDefault();
    items[items.length - 1]?.focus();
  }
}

watch(
  () => [props.menu.show, props.menu.x, props.menu.y, props.menu.tabId] as const,
  async ([visible]) => {
    if (!visible) return;
    clampedPosition.x = props.menu.x;
    clampedPosition.y = props.menu.y;
    await nextTick();
    clampMenuToViewport();
    const first = getEnabledMenuItems()[0];
    (first ?? menuRef.value)?.focus({ preventScroll: true });
  },
);
</script>

<style scoped>
.ssh-tab-context-menu {
  position: fixed;
  z-index: 3500;
  width: 202px;
  padding: 6px;
  border: 1px solid #41525d;
  border-radius: 9px;
  background: #1d272d;
  color: #dde7ec;
  box-shadow: 0 14px 38px rgba(0, 0, 0, 0.42);
}

.ssh-tab-context-heading {
  min-width: 0;
  padding: 7px 9px 9px;
  display: flex;
  align-items: center;
  gap: 8px;
  color: #f1f6f8;
}

.ssh-tab-context-heading strong {
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  font-size: 12px;
}

.ssh-tab-context-menu button {
  width: 100%;
  min-height: 32px;
  padding: 0 9px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  border: 0;
  border-radius: 6px;
  background: transparent;
  color: #d5e0e5;
  font: inherit;
  text-align: left;
  cursor: pointer;
}

.ssh-tab-context-menu button:hover {
  background: #33454f;
  color: #fff;
}

.ssh-tab-context-menu button:disabled {
  color: #677680;
  cursor: default;
}

.ssh-tab-context-menu button:disabled:hover {
  background: transparent;
}

.ssh-tab-context-menu kbd {
  color: #80919b;
  font: 10px/1 "SFMono-Regular", Consolas, monospace;
}

@media (hover: none) {
  .ssh-tab-context-menu kbd {
    display: none;
  }
}

.ssh-tab-context-divider {
  height: 1px;
  margin: 5px 7px;
  background: #35444d;
}

.ssh-status-dot {
  width: 7px;
  height: 7px;
  flex: 0 0 auto;
  border-radius: 50%;
  background: #87909a;
}

.ssh-status-dot.connecting,
.ssh-status-dot.reconnecting,
.ssh-status-dot.authenticating {
  background: #e4b860;
}

.ssh-status-dot.connected {
  background: #66bd83;
}

.ssh-status-dot.error {
  background: #e06c75;
}

.ssh-rename-tab-dialog {
  max-width: 440px;
}

.ssh-dialog-hint {
  margin: -5px 0 0;
  color: #93a6b2;
  font-size: 12px;
}
</style>
