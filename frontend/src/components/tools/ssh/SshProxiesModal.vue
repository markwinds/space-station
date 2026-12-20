<template>
  <n-modal
    :show="show"
    preset="card"
    title="代理管理"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <div class="ssh-proxies-toolbar">
      <p class="ssh-field-hint">支持 SOCKS5 与 HTTP (CONNECT) 代理，不依赖本地 nc/socat，多台主机可共用。</p>
      <n-button type="primary" size="small" @click="emit('create')">新建代理</n-button>
    </div>

    <div class="ssh-proxies-list">
      <div v-for="item in proxies" :key="item.id" class="ssh-proxy-row">
        <div class="ssh-proxy-info">
          <div class="ssh-proxy-title">
            <strong>{{ item.name }}</strong>
            <span class="ssh-proxy-badge">{{ proxyTypeLabel(item.type) }}</span>
            <span v-if="item.username || item.hasPassword" class="ssh-proxy-badge ssh-proxy-badge--muted">已配认证</span>
          </div>
          <small>
            {{ item.host }}:{{ item.port }}
            <template v-if="item.username"> · 用户 {{ item.username }}</template>
            · {{ item.usedByCount > 0 ? `已用于 ${item.usedByCount} 台主机` : '暂未绑定主机' }}
          </small>
        </div>
        <div class="ssh-proxy-actions">
          <n-button size="small" secondary @click="emit('edit', item)">编辑</n-button>
          <n-button size="small" text type="error" :loading="deletingId === item.id" @click="handleDelete(item)">删除</n-button>
        </div>
      </div>
      <div v-if="proxies.length === 0" class="ssh-proxies-empty">
        还没有保存任何网络代理。新建后可在多台 SSH / Telnet 主机间直接复用。
      </div>
    </div>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NModal, useDialog, useMessage } from "naive-ui";
import { ref } from "vue";
import { deleteSshProxyProfile, type SshProxyProfile } from "@/api";
import { proxyTypeLabel } from "./sshTypes";

defineProps<{
  show: boolean;
  proxies: SshProxyProfile[];
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  create: [];
  edit: [proxy: SshProxyProfile];
  deleted: [id: string];
}>();

const message = useMessage();
const dialog = useDialog();
const dialogStyle = { width: "var(--terminal-dialog-width, min(580px, calc(100vw - 32px)))" };
const deletingId = ref("");

async function handleDelete(item: SshProxyProfile) {
  const hint = item.usedByCount > 0
    ? `代理“${item.name}”当前正被 ${item.usedByCount} 台主机使用。删除后这些主机将恢复为直连，确定删除吗？`
    : `确定删除代理“${item.name}”吗？`;
  const confirmed = await new Promise<boolean>((resolve) => {
    dialog.warning({
      title: "删除代理",
      content: hint,
      positiveText: "删除",
      negativeText: "取消",
      onPositiveClick: () => resolve(true),
      onNegativeClick: () => resolve(false),
      onClose: () => resolve(false),
      onMaskClick: () => resolve(false),
      onEsc: () => resolve(false),
    });
  });
  if (!confirmed) return;
  deletingId.value = item.id;
  try {
    await deleteSshProxyProfile(item.id);
    message.success("代理已删除");
    emit("deleted", item.id);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "代理删除失败");
  } finally {
    deletingId.value = "";
  }
}
</script>

<style scoped>
.ssh-proxies-toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  flex-wrap: wrap;
  gap: 10px 12px;
  margin-bottom: 14px;
}

.ssh-field-hint {
  margin: 0;
  color: #93a6b2;
  font-size: 12px;
}

.ssh-proxies-list {
  display: grid;
  gap: 8px;
  max-height: min(56dvh, 420px);
  padding-right: 4px;
  overflow-y: auto;
  color-scheme: dark;
  scrollbar-width: thin;
  scrollbar-color: #4a6470 #151d23;
}

.ssh-proxies-list::-webkit-scrollbar {
  width: 7px;
}

.ssh-proxies-list::-webkit-scrollbar-track {
  border-radius: 999px;
  background: #151d23;
}

.ssh-proxies-list::-webkit-scrollbar-thumb {
  border-radius: 999px;
  background: #4a6470;
}

.ssh-proxies-list::-webkit-scrollbar-thumb:hover {
  background: #6f98a0;
}

.ssh-proxy-row {
  padding: 10px 12px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  border: 1px solid #2c3b46;
  border-radius: 6px;
  background: #121a20;
}

.ssh-proxy-info {
  min-width: 0;
  flex: 1;
}

.ssh-proxy-title {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 6px;
}

.ssh-proxy-title strong {
  color: #edf3f5;
  font-size: 13px;
}

.ssh-proxy-badge {
  padding: 1px 6px;
  border-radius: 4px;
  background: rgba(102, 185, 179, 0.16);
  color: #9bc7c4;
  font-size: 11px;
  font-weight: 600;
}

.ssh-proxy-badge--muted {
  background: rgba(147, 166, 178, 0.14);
  color: #a9bac4;
}

.ssh-proxy-info small {
  display: block;
  margin-top: 4px;
  color: #93a6b2;
  font-size: 12px;
  font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
}

.ssh-proxy-actions {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-shrink: 0;
}

.ssh-proxies-empty {
  padding: 20px 12px;
  border: 1px dashed #2c3b46;
  border-radius: 6px;
  color: #93a6b2;
  font-size: 13px;
  text-align: center;
}
</style>
