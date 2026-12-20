<template>
  <n-modal
    :show="show"
    preset="card"
    title="凭据管理"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <div class="ssh-credentials-toolbar">
      <p class="ssh-field-hint">所有凭据均使用服务端主密钥 AES-256-GCM 加密存储，多台主机可共用同一凭据。</p>
      <n-button type="primary" size="small" @click="emit('create')">新建凭据</n-button>
    </div>

    <div class="ssh-credentials-list">
      <div v-for="item in credentials" :key="item.id" class="ssh-credential-row">
        <div class="ssh-credential-info">
          <div class="ssh-credential-title">
            <strong>{{ item.name }}</strong>
            <span class="ssh-credential-badge">{{ credentialMethodLabel(item.method) }}</span>
            <span v-if="item.method === 'privateKey' && item.hasPassphrase" class="ssh-credential-badge ssh-credential-badge--muted">含口令</span>
          </div>
          <small>
            <template v-if="item.username">默认用户：{{ item.username }} · </template>
            <template v-else>未设默认用户 · </template>
            {{ item.usedByCount > 0 ? `已用于 ${item.usedByCount} 台主机` : '暂未绑定主机' }}
          </small>
        </div>
        <div class="ssh-credential-actions">
          <n-button size="small" secondary @click="emit('edit', item)">编辑</n-button>
          <n-button size="small" text type="error" :loading="deletingId === item.id" @click="handleDelete(item)">删除</n-button>
        </div>
      </div>
      <div v-if="credentials.length === 0" class="ssh-credentials-empty">
        还没有保存任何认证凭据。新建后可在多台远程主机之间直接复用。
      </div>
    </div>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NModal, useDialog, useMessage } from "naive-ui";
import { ref } from "vue";
import { deleteSshCredentialProfile, type SshCredentialProfile } from "@/api";
import { credentialMethodLabel } from "./sshTypes";

defineProps<{
  show: boolean;
  credentials: SshCredentialProfile[];
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  create: [];
  edit: [credential: SshCredentialProfile];
  deleted: [id: string];
}>();

const message = useMessage();
const dialog = useDialog();
const dialogStyle = { width: "var(--terminal-dialog-width, min(580px, calc(100vw - 32px)))" };
const deletingId = ref("");

async function handleDelete(item: SshCredentialProfile) {
  const hint = item.usedByCount > 0
    ? `凭据“${item.name}”当前正被 ${item.usedByCount} 台主机使用。删除后这些主机将改为连接时询问凭据（默认用户名会自动保留），确定删除吗？`
    : `确定删除凭据“${item.name}”吗？`;
  const confirmed = await new Promise<boolean>((resolve) => {
    dialog.warning({
      title: "删除凭据",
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
    await deleteSshCredentialProfile(item.id);
    message.success("凭据已删除");
    emit("deleted", item.id);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "凭据删除失败");
  } finally {
    deletingId.value = "";
  }
}
</script>

<style scoped>
.ssh-credentials-toolbar {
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

.ssh-credentials-list {
  display: grid;
  gap: 8px;
  max-height: min(56dvh, 420px);
  padding-right: 4px;
  overflow-y: auto;
  color-scheme: dark;
  scrollbar-width: thin;
  scrollbar-color: #4a6470 #151d23;
}

.ssh-credentials-list::-webkit-scrollbar {
  width: 7px;
}

.ssh-credentials-list::-webkit-scrollbar-track {
  border-radius: 999px;
  background: #151d23;
}

.ssh-credentials-list::-webkit-scrollbar-thumb {
  border-radius: 999px;
  background: #4a6470;
}

.ssh-credentials-list::-webkit-scrollbar-thumb:hover {
  background: #6f98a0;
}

.ssh-credential-row {
  padding: 10px 12px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  border: 1px solid #2c3b46;
  border-radius: 6px;
  background: #121a20;
}

.ssh-credential-info {
  min-width: 0;
  flex: 1;
}

.ssh-credential-title {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 6px;
}

.ssh-credential-title strong {
  color: #edf3f5;
  font-size: 13px;
}

.ssh-credential-badge {
  padding: 1px 6px;
  border-radius: 4px;
  background: rgba(102, 185, 179, 0.16);
  color: #9bc7c4;
  font-size: 11px;
  font-weight: 600;
}

.ssh-credential-badge--muted {
  background: rgba(147, 166, 178, 0.14);
  color: #a9bac4;
}

.ssh-credential-info small {
  display: block;
  margin-top: 4px;
  color: #93a6b2;
  font-size: 12px;
}

.ssh-credential-actions {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-shrink: 0;
}

.ssh-credentials-empty {
  padding: 20px 12px;
  border: 1px dashed #2c3b46;
  border-radius: 6px;
  color: #93a6b2;
  font-size: 13px;
  text-align: center;
}
</style>
