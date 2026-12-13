<template>
  <aside class="serial-sidebar">
    <div class="serial-brand">
      <router-link to="/" aria-label="返回首页" title="返回首页">
        <img src="/pwa-icon-192.png" alt="Space Station" />
      </router-link>
      <div><strong>串口终端</strong></div>
      <n-button v-if="views.length" class="serial-mobile-return" secondary size="small" @click="emit('return-terminal')">
        返回终端
      </n-button>
      <n-button class="serial-sidebar-collapse" quaternary circle size="small" aria-label="收起串口侧栏" title="收起串口侧栏" @click="emit('collapse')">
        <template #icon><n-icon><SidebarToggleIcon /></n-icon></template>
      </n-button>
    </div>

    <div class="serial-source-switch">
      <button type="button" :class="{ active: source === 'browser' }" @click="emit('update:source', 'browser')">浏览器串口</button>
      <button type="button" :class="{ active: source === 'shared' }" @click="emit('update:source', 'shared')">他人共享</button>
      <button type="button" :class="{ active: source === 'server' }" @click="emit('update:source', 'server')">服务器串口</button>
      <button type="button" :class="{ active: source === 'tcp' }" @click="emit('update:source', 'tcp')">TCP 透传</button>
    </div>

    <n-alert v-if="source === 'browser' && !browserSupported" type="warning" :show-icon="false">
      当前浏览器不支持 Web Serial，请使用桌面版 Chrome 或 Edge，或改用服务器串口。
    </n-alert>

    <template v-if="source === 'browser'">
      <div class="serial-field-heading">
        <span>已授权设备</span>
        <n-button class="serial-refresh-button" size="tiny" secondary circle :disabled="!browserSupported" aria-label="刷新已授权设备" title="刷新已授权设备" @click="emit('refresh-browser-ports')">
          <template #icon><n-icon :size="15"><ReloadOutline /></n-icon></template>
        </n-button>
      </div>
      <n-select :value="browserPortId" :options="browserPortOptions" placeholder="先选择一个串口" @update:value="emit('update:browserPortId', $event)" />
      <n-button type="primary" secondary :disabled="!browserSupported" @click="emit('request-browser-port')">选择浏览器串口</n-button>
      <div class="serial-share-settings">
        <n-checkbox v-model:checked="browserShareSettings.enabled">共享给其他客户端</n-checkbox>
        <n-input v-if="browserShareSettings.enabled" v-model:value="browserShareSettings.name" size="small" maxlength="120" placeholder="共享名称" />
        <n-checkbox v-if="browserShareSettings.enabled" v-model:checked="browserShareSettings.writeEnabled">允许其他客户端写入</n-checkbox>
        <p v-if="browserShareSettings.enabled" class="serial-share-status" :class="browserShareStatus.kind">
          <span aria-hidden="true" />{{ browserShareStatus.text }}
        </p>
      </div>
    </template>

    <template v-else-if="source === 'shared'">
      <div class="serial-field-heading">
        <span>在线浏览器共享</span>
        <n-button class="serial-refresh-button" size="tiny" secondary circle :loading="loadingSharedPorts" aria-label="刷新在线浏览器共享" title="刷新在线浏览器共享" @click="emit('refresh-shared-ports')">
          <template #icon><n-icon :size="15"><ReloadOutline /></n-icon></template>
        </n-button>
      </div>
      <n-select :value="sharedPortId" filterable :options="sharedPortOptions" placeholder="选择其他客户端共享的串口" @update:value="emit('update:sharedPortId', $event)" />
      <p class="serial-shared-refresh-state">
        {{ sharedPortsCount ? `已发现 ${sharedPortsCount} 个在线共享` : "暂无在线共享" }} · 每 2 秒自动刷新
      </p>
    </template>

    <template v-else-if="source === 'server'">
      <div class="serial-field-heading">
        <span>服务器设备</span>
        <n-button class="serial-refresh-button" size="tiny" secondary circle :loading="loadingServerPorts" aria-label="刷新服务器设备" title="刷新服务器设备" @click="emit('refresh-server-ports')">
          <template #icon><n-icon :size="15"><ReloadOutline /></n-icon></template>
        </n-button>
      </div>
      <n-select :value="serverPortId" filterable :options="serverPortOptions" placeholder="选择服务器串口" @update:value="emit('update:serverPortId', $event)" />
    </template>

    <template v-else>
      <div class="serial-field-heading">
        <span>TCP 透传模块</span>
        <div class="serial-heading-actions">
          <n-button class="serial-refresh-button" size="tiny" secondary circle aria-label="新增 TCP 模块" title="新增 TCP 模块" @click="emit('start-create-tcp')">
            <template #icon><n-icon><AddOutline /></n-icon></template>
          </n-button>
          <n-button class="serial-refresh-button" size="tiny" secondary circle :loading="loadingTcpTargets" aria-label="刷新 TCP 模块列表" title="刷新 TCP 模块列表" @click="emit('refresh-tcp-targets')">
            <template #icon><n-icon :size="15"><ReloadOutline /></n-icon></template>
          </n-button>
        </div>
      </div>
      <div v-if="tcpEditorOpen" class="serial-tcp-editor">
        <div class="serial-tcp-editor-title">{{ editingTcpTargetId ? "编辑 TCP 模块" : "新增 TCP 模块" }}</div>
        <n-input v-model:value="tcpDraft.name" size="small" maxlength="120" placeholder="名称（选填），例如：客厅 ESP 模块" />
        <n-input v-model:value="tcpDraft.host" size="small" maxlength="255" placeholder="主机 / IP，例如 192.168.1.100" @keyup.enter="emit('save-tcp-target', true)" />
        <n-input-number v-model:value="tcpDraft.port" size="small" :min="1" :max="65535" :show-button="false" placeholder="端口，例如 8899" @keyup.enter="emit('save-tcp-target', true)" />
        <n-input v-model:value="tcpDraft.note" size="small" maxlength="256" placeholder="备注（选填）" />
        <div class="serial-tcp-editor-actions">
          <n-button size="tiny" type="primary" :loading="savingTcpTargets" @click="emit('save-tcp-target', true)">保存并连接</n-button>
          <n-button class="serial-tcp-btn-save" size="tiny" secondary :loading="savingTcpTargets" @click="emit('save-tcp-target', false)">保存</n-button>
          <n-button class="serial-tcp-btn-cancel" size="tiny" quaternary @click="emit('cancel-tcp-editor')">取消</n-button>
        </div>
      </div>
      <div v-if="tcpTargets.length" class="serial-tcp-list">
        <div
          v-for="target in tcpTargets"
          :key="target.id"
          class="serial-tcp-item"
          :class="{ active: target.id === selectedTcpTargetId }"
        >
          <button
            type="button"
            class="serial-tcp-item-main"
            @click="emit('update:selectedTcpTargetId', target.id)"
            @dblclick="emit('open-tcp-target', target)"
          >
            <strong>{{ target.name }}</strong>
            <span>{{ target.host }}:{{ target.port }}</span>
            <small v-if="target.note">{{ target.note }}</small>
          </button>
          <div class="serial-tcp-item-actions">
            <n-button quaternary size="tiny" title="编辑" aria-label="编辑" @click.stop="emit('start-edit-tcp', target)">
              <template #icon><n-icon><CreateOutline /></n-icon></template>
            </n-button>
            <n-popconfirm positive-text="删除" negative-text="取消" @positive-click="emit('delete-tcp-target', target)">
              <template #trigger>
                <n-button quaternary size="tiny" type="error" title="删除" aria-label="删除" @click.stop>
                  <template #icon><n-icon><TrashOutline /></n-icon></template>
                </n-button>
              </template>
              确定删除“{{ target.name }}”吗？
            </n-popconfirm>
          </div>
        </div>
      </div>
      <div v-else-if="!tcpEditorOpen" class="serial-tcp-empty">
        <p>还没有保存的 TCP 透传模块，点击右上角新增。</p>
        <n-button size="small" secondary @click="emit('start-create-tcp')">新增 TCP 模块</n-button>
      </div>
    </template>

    <div v-if="source !== 'shared' && source !== 'tcp'" class="serial-divider" />
    <div v-if="source !== 'shared' && source !== 'tcp'" class="serial-grid">
      <label><span>波特率</span><n-select v-model:value="settings.baudRate" filterable tag :options="baudOptions" /></label>
      <label><span>数据位</span><n-select v-model:value="settings.dataBits" :options="dataBitsOptions" /></label>
      <label><span>停止位</span><n-select v-model:value="settings.stopBits" :options="stopBitsOptions" /></label>
      <label><span>校验位</span><n-select v-model:value="settings.parity" :options="parityOptions" /></label>
    </div>
    <label v-if="source !== 'shared' && source !== 'tcp'" class="serial-flow">
      <span>流控制</span>
      <n-select v-model:value="settings.flowControl" :options="flowOptions" />
    </label>
    <n-button class="serial-open" type="primary" :disabled="!selectedPortAvailable" @click="emit('open-selected-port')">
      {{ source === "tcp" ? "连接 TCP 串口" : "打开串口" }}
    </n-button>

    <section v-if="views.length" class="serial-mobile-sessions" aria-label="已打开串口">
      <div class="serial-mobile-sessions-title">
        <strong>已打开串口</strong>
        <span>{{ views.length }}</span>
      </div>
      <div class="serial-mobile-session-list">
        <div v-for="view in views" :key="`mobile-${view.id}`" class="serial-mobile-session">
          <button type="button" @click="emit('activate-view', view.id)">
            <span class="serial-status-dot" :class="sessionStatusFor(view)" />
            <span>{{ view.title }}</span>
          </button>
          <button type="button" aria-label="关闭串口" @click="emit('close-view', view.id)">×</button>
        </div>
      </div>
    </section>
  </aside>
</template>

<script setup lang="ts">
import { AddOutline, CreateOutline, ReloadOutline, TrashOutline } from "@vicons/ionicons5";
import { NAlert, NButton, NCheckbox, NIcon, NInput, NInputNumber, NPopconfirm, NSelect, type SelectOption } from "naive-ui";
import type { TcpSerialTarget } from "@/api";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import {
  baudOptions,
  dataBitsOptions,
  flowOptions,
  parityOptions,
  stopBitsOptions,
  type BrowserShareSettings,
  type BrowserShareStatus,
  type Location,
  type SerialSettings,
  type SerialView,
  type SessionStatus,
  type TcpTargetDraft,
} from "./serialTypes";

defineProps<{
  source: Location;
  browserSupported: boolean;
  browserPortId: string | null;
  browserPortOptions: SelectOption[];
  browserShareSettings: BrowserShareSettings;
  browserShareStatus: BrowserShareStatus;
  sharedPortId: string | null;
  sharedPortOptions: SelectOption[];
  sharedPortsCount: number;
  loadingSharedPorts: boolean;
  serverPortId: string | null;
  serverPortOptions: SelectOption[];
  loadingServerPorts: boolean;
  tcpTargets: TcpSerialTarget[];
  selectedTcpTargetId: string | null;
  loadingTcpTargets: boolean;
  savingTcpTargets: boolean;
  tcpEditorOpen: boolean;
  editingTcpTargetId: string;
  tcpDraft: TcpTargetDraft;
  settings: SerialSettings;
  selectedPortAvailable: boolean;
  views: SerialView[];
  sessionStatusFor: (view: SerialView) => SessionStatus | undefined;
}>();

const emit = defineEmits<{
  collapse: [];
  "return-terminal": [];
  "update:source": [value: Location];
  "update:browserPortId": [value: string | null];
  "update:sharedPortId": [value: string | null];
  "update:serverPortId": [value: string | null];
  "update:selectedTcpTargetId": [value: string | null];
  "refresh-browser-ports": [];
  "request-browser-port": [];
  "refresh-shared-ports": [];
  "refresh-server-ports": [];
  "refresh-tcp-targets": [];
  "start-create-tcp": [];
  "start-edit-tcp": [target: TcpSerialTarget];
  "cancel-tcp-editor": [];
  "save-tcp-target": [connectAfterSave: boolean];
  "delete-tcp-target": [target: TcpSerialTarget];
  "open-tcp-target": [target: TcpSerialTarget];
  "open-selected-port": [];
  "activate-view": [viewId: string];
  "close-view": [viewId: string];
}>();
</script>

<style scoped>
.serial-sidebar { min-height: 0; padding: 18px; display: flex; flex-direction: column; gap: 13px; overflow: auto; overscroll-behavior: contain; background: #151d23; border-right: 1px solid #2d3b45; scrollbar-color: #445865 #151d23; scrollbar-width: thin; }
.serial-sidebar::-webkit-scrollbar { width: 8px; height: 8px; }
.serial-sidebar::-webkit-scrollbar-thumb { background: #445865; border: 2px solid #151d23; border-radius: 8px; }
.serial-brand { display: flex; align-items: center; gap: 12px; margin-bottom: 3px; }
.serial-brand > a { width: 42px; height: 42px; display: grid; place-items: center; border-radius: 10px; overflow: hidden; text-decoration: none; transition: transform 0.14s ease, box-shadow 0.14s ease; }
.serial-brand > a:hover { transform: scale(1.03); box-shadow: 0 0 0 2px rgba(155, 199, 196, 0.45); }
.serial-brand > a img { width: 100%; height: 100%; display: block; object-fit: cover; }
.serial-brand > div { min-width: 0; flex: 1; display: grid; gap: 2px; }
.serial-brand strong { font-size: 18px; }
.serial-brand small, .serial-hint { color: #8fa0ad; }
.serial-mobile-return { display: none; flex: 0 0 auto; }
.serial-sidebar-collapse { flex: 0 0 auto; background: transparent !important; color: #b9c6ce !important; font-size: 18px; }
.serial-sidebar-collapse:hover, .serial-sidebar-collapse:active { background: #30434e !important; color: #f4f9fb !important; }
.serial-sidebar-collapse:focus-visible { outline: 2px solid #9bc7c4; outline-offset: 1px; }
.serial-source-switch { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 3px; padding: 3px; border-radius: 8px; background: #0e151a; }
.serial-source-switch button { min-height: 34px; border: 0; border-radius: 6px; background: transparent; color: #9caab4; cursor: pointer; }
.serial-source-switch button:hover, .serial-source-switch button:focus { background: #202d35; color: #f4f9fb; outline: none; }
.serial-source-switch button:focus-visible { box-shadow: inset 0 0 0 2px #9bc7c4; }
.serial-source-switch button.active { background: #283842; color: #e9f0f4; font-weight: 700; }
.serial-heading-actions { display: flex; align-items: center; gap: 6px; }
.serial-tcp-editor { padding: 10px; display: grid; gap: 8px; border: 1px solid #354a56; border-radius: 8px; background: #10181e; }
.serial-tcp-editor-title { color: #dce6ec; font-size: 12px; font-weight: 700; }
.serial-tcp-editor :deep(.n-input-number) { width: 100%; }
.serial-tcp-editor-actions { display: flex; align-items: center; gap: 6px; }
.serial-tcp-editor-actions :deep(.serial-tcp-btn-save),
.serial-tcp-empty :deep(.n-button) { color: #eaf2f6 !important; background: #2a3a44 !important; border: 1px solid #526671 !important; }
.serial-tcp-editor-actions :deep(.serial-tcp-btn-save:hover),
.serial-tcp-empty :deep(.n-button:hover) { color: #102027 !important; background: #91bfbd !important; border-color: #91bfbd !important; }
.serial-tcp-editor-actions :deep(.serial-tcp-btn-cancel) { color: #cbd7df !important; background: #1a252d !important; border: 1px solid #3c505c !important; }
.serial-tcp-editor-actions :deep(.serial-tcp-btn-cancel:hover) { color: #ffffff !important; background: #293944 !important; border-color: #637c8a !important; }
.serial-tcp-list { display: grid; gap: 6px; max-height: 240px; overflow-y: auto; padding-right: 2px; }
.serial-tcp-item { display: flex; align-items: center; gap: 4px; padding: 6px 6px 6px 10px; border: 1px solid #2b3b45; border-radius: 8px; background: #11191f; transition: border-color .15s ease, background .15s ease; }
.serial-tcp-item:hover { border-color: #46606e; background: #18232b; }
.serial-tcp-item.active { border-color: #7fb5b2; background: #1c2c35; }
.serial-tcp-item-main { min-width: 0; flex: 1; padding: 0; display: grid; gap: 2px; border: 0; background: transparent; color: inherit; text-align: left; cursor: pointer; }
.serial-tcp-item-main strong { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; color: #e8f0f4; font-size: 13px; }
.serial-tcp-item-main span { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; color: #9bc7c4; font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace; font-size: 12px; }
.serial-tcp-item-main small { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; color: #8fa0ad; font-size: 11px; }
.serial-tcp-item-actions { display: flex; align-items: center; gap: 2px; flex: 0 0 auto; }
.serial-tcp-item-actions :deep(.n-button) { color: #c7d4dc; }
.serial-tcp-item-actions :deep(.n-button:hover) { color: #ffffff; background: #2b3d48; }
.serial-tcp-item-actions :deep(.n-button--error-type) { color: #f09595; }
.serial-tcp-item-actions :deep(.n-button--error-type:hover) { color: #ffd4d4; background: rgba(226, 105, 105, .2); }
.serial-tcp-empty { padding: 12px; display: grid; gap: 8px; justify-items: start; border: 1px dashed #324450; border-radius: 8px; background: #11191f; }
.serial-tcp-empty p { margin: 0; color: #8fa0ad; font-size: 12px; line-height: 1.5; }
.serial-share-settings { padding: 10px; display: grid; gap: 9px; border: 1px solid #30414b; border-radius: 8px; background: #11191f; }
.serial-share-settings :deep(.n-checkbox__label) { color: #e2ebf0 !important; font-weight: 600; }
.serial-share-settings :deep(.n-checkbox-box__border) { border-color: #718692 !important; }
.serial-share-settings .serial-hint { margin: 0; color: #aebdc6; }
.serial-share-status, .serial-shared-refresh-state { margin: 0; color: #b9c8d1; font-size: 12px; line-height: 1.5; }
.serial-share-status { display: flex; align-items: center; gap: 7px; }
.serial-share-status > span { width: 7px; height: 7px; flex: none; border-radius: 50%; background: #d8a84f; box-shadow: 0 0 0 3px rgba(216, 168, 79, .12); }
.serial-share-status.online { color: #82dba8; }
.serial-share-status.online > span { background: #4fc583; box-shadow: 0 0 0 3px rgba(79, 197, 131, .14); }
.serial-share-status.offline { color: #f0a0a0; }
.serial-share-status.offline > span { background: #e26969; box-shadow: 0 0 0 3px rgba(226, 105, 105, .14); }
.serial-shared-refresh-state { color: #b4c3cc; }
.serial-field-heading { display: flex; align-items: center; justify-content: space-between; min-height: 24px; color: #c9d3da; font-size: 13px; font-weight: 700; }
.serial-field-heading :deep(.n-button) { color: #e1eaef; background: #2a3a44; border-color: #526671; }
.serial-field-heading :deep(.n-button:not(.n-button--disabled):hover) { color: #102027; background: #91bfbd; border-color: #91bfbd; }
.serial-field-heading :deep(.n-button:not(.n-button--disabled):focus) { color: #ffffff; background: #34434e; border-color: #78909d; }
.serial-field-heading :deep(.n-button:not(.n-button--disabled):active) { color: #102027; background: #78aaa7; border-color: #9bc7c4; }
.serial-field-heading :deep(.n-button:focus-visible) { box-shadow: 0 0 0 2px #151d23, 0 0 0 4px #9bc7c4; }
.serial-field-heading :deep(.n-button.n-button--disabled) { color: #8999a3; background: #202b32; border-color: #394852; opacity: 1; }
.serial-field-heading :deep(.serial-refresh-button) { width: 28px; min-width: 28px; height: 28px; padding: 0; border-radius: 999px; --n-icon-size: 15px; }
.serial-hint { margin: -4px 0 0; font-size: 12px; line-height: 1.55; }
.serial-divider { height: 1px; background: #2a3841; }
.serial-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
.serial-grid label, .serial-flow { min-width: 0; display: grid; gap: 5px; }
.serial-grid label > span, .serial-flow > span { color: #aebbc4; font-size: 12px; }
.serial-open { width: 100%; }
.serial-rules { margin-top: auto; padding: 12px; border: 1px solid #2c3d47; border-radius: 8px; background: #11191f; }
.serial-rules strong { font-size: 13px; }
.serial-rules p { margin: 6px 0 0; color: #8fa0ad; font-size: 12px; line-height: 1.55; }
.serial-mobile-sessions { display: none; }
.serial-status-dot { width: 8px; height: 8px; flex: 0 0 auto; border-radius: 50%; background: #73818b; }
.serial-status-dot.open { background: #4fc583; box-shadow: 0 0 0 3px rgba(79, 197, 131, .12); }
.serial-status-dot.connecting { background: #e1ad55; }
.serial-status-dot.error { background: #e26969; }

@media (max-width: 760px) {
  .serial-sidebar { width: 100%; border-right: 0; padding: max(14px, env(safe-area-inset-top)) 14px max(14px, env(safe-area-inset-bottom)); }
  .serial-sidebar-collapse { display: none !important; }
  .serial-mobile-return { display: inline-flex; }
  .serial-mobile-sessions { padding: 9px; display: grid; gap: 8px; border: 1px solid #34434d; border-radius: 8px; background: #1d262c; }
  .serial-mobile-sessions-title { display: flex; align-items: center; justify-content: space-between; color: #b9c7cf; font-size: 12px; }
  .serial-mobile-sessions-title span { min-width: 24px; padding: 1px 7px; border-radius: 999px; background: #30404a; color: #dce6eb; text-align: center; }
  .serial-mobile-session-list { display: flex; gap: 7px; overflow-x: auto; scrollbar-width: none; }
  .serial-mobile-session-list::-webkit-scrollbar { display: none; }
  .serial-mobile-session { flex: 0 0 auto; display: flex; align-items: stretch; overflow: hidden; border: 1px solid #42535e; border-radius: 7px; background: #27343c; }
  .serial-mobile-session > button { min-height: 34px; padding: 0 9px; display: flex; align-items: center; gap: 7px; border: 0; background: transparent; color: #e0e8ed; }
  .serial-mobile-session > button:first-child { max-width: 170px; }
  .serial-mobile-session > button:first-child span:last-child { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .serial-mobile-session > button:last-child { padding: 0 10px; border-left: 1px solid #42535e; color: #aebbc4; font-size: 18px; }
}

@media (max-width: 760px) and (display-mode: standalone) {
  .serial-sidebar {
    padding-top: calc(64px + env(safe-area-inset-top, 0px));
  }
  .serial-brand {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
    height: calc(52px + env(safe-area-inset-top, 0px));
    padding: env(safe-area-inset-top, 0px) 14px 0;
    background: #151d23;
    border-bottom: 1px solid #27343d;
    box-sizing: border-box;
  }
}

@media (max-width: 760px) {
  :global(html.is-pwa-standalone) .serial-sidebar {
    padding-top: calc(64px + env(safe-area-inset-top, 0px));
  }
  :global(html.is-pwa-standalone) .serial-brand {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
    height: calc(52px + env(safe-area-inset-top, 0px));
    padding: env(safe-area-inset-top, 0px) 14px 0;
    background: #151d23;
    border-bottom: 1px solid #27343d;
    box-sizing: border-box;
  }
}
</style>
