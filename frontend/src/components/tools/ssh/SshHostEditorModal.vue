<template>
  <n-modal
    :show="show"
    preset="card"
    :title="editingId ? '编辑远程主机' : '添加远程主机'"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <n-form label-placement="top">
      <p class="ssh-form-required-hint"><span>*</span> 为必填项；主机名称可留空，将自动使用主机地址。</p>
      <n-form-item label="连接协议" required>
        <n-select v-model:value="draft.protocol" :options="hostProtocolOptions" @update:value="handleProtocolChange" />
      </n-form-item>
      <div class="ssh-form-grid">
        <n-form-item label="主机名称（可选）">
          <n-input v-model:value="draft.name" placeholder="留空则使用主机地址" />
        </n-form-item>
        <n-form-item label="分组（可选）">
          <n-input v-model:value="draft.group" placeholder="例如：生产环境" />
        </n-form-item>
      </div>
      <n-form-item label="主机地址" required>
        <n-input v-model:value="draft.host" placeholder="example.com 或 IP" />
      </n-form-item>
      <div class="ssh-form-grid ssh-form-grid--connection">
        <n-form-item label="端口" required>
          <n-input-number v-model:value="draft.port" :min="1" :max="65535" />
        </n-form-item>
        <n-form-item :label="isTelnet(draft) ? '用户名（可选）' : '用户名'" :required="!isTelnet(draft)">
          <n-input v-model:value="draft.username" :placeholder="isTelnet(draft) ? '用于自动响应登录提示' : 'root'" />
        </n-form-item>
      </div>
      <n-alert v-if="isTelnet(draft)" type="warning" :show-icon="true">
        Telnet 不加密用户名、密码和终端内容。仅建议在可信内网或受保护的专用网络中使用。
      </n-alert>
      <n-checkbox v-if="!isTelnet(draft)" v-model:checked="draft.useAgent">默认使用服务端 SSH Agent 认证</n-checkbox>
      <n-form-item v-if="!isTelnet(draft)" label="跳板机（可选）">
        <n-select v-model:value="draft.jumpHostId" clearable :options="jumpHostOptions" placeholder="直接连接" />
      </n-form-item>
      <n-form-item v-if="!isTelnet(draft) && draft.hostKeySha256" label="已信任主机指纹">
        <n-input :value="draft.hostKeySha256" readonly />
        <n-button class="ssh-reset-key" size="small" @click="draft.hostKeySha256 = ''">重置信任</n-button>
      </n-form-item>
      <n-alert v-if="draft.hasCredential" type="success" :show-icon="true">
        这台主机已保存加密凭据。
        <n-button class="ssh-forget-credential" text type="error" @click="emit('forget-credential')">删除已保存凭据</n-button>
      </n-alert>
    </n-form>
    <template #footer>
      <div class="ssh-dialog-actions">
        <n-button v-if="editingId" type="error" secondary @click="emit('delete')">删除</n-button>
        <span class="ssh-dialog-spacer" />
        <n-button @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" :loading="saving" @click="emit('save')">保存</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NAlert, NButton, NCheckbox, NForm, NFormItem, NInput, NInputNumber, NModal, NSelect } from "naive-ui";
import { computed } from "vue";
import type { SshHost } from "@/api";
import { isTelnet } from "./sshTypes";

const props = defineProps<{
  show: boolean;
  editingId: string;
  draft: SshHost;
  hosts: SshHost[];
  saving: boolean;
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  save: [];
  delete: [];
  "forget-credential": [];
}>();

const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };

const hostProtocolOptions = [
  { label: "SSH（加密，推荐）", value: "ssh" },
  { label: "Telnet（明文，仅可信网络）", value: "telnet" },
];

const jumpHostOptions = computed(() => props.hosts
  .filter((host) => !isTelnet(host) && host.id !== props.editingId && !host.jumpHostId)
  .map((host) => ({ label: `${host.name} (${host.username}@${host.host})`, value: host.id })));

function handleProtocolChange(protocol: string) {
  if (protocol === "telnet") {
    if (props.draft.port === 22) props.draft.port = 23;
    if (props.draft.username === "root") props.draft.username = "";
    props.draft.useAgent = false;
    props.draft.jumpHostId = "";
    props.draft.hostKeySha256 = "";
  } else {
    if (props.draft.port === 23) props.draft.port = 22;
    if (!props.draft.username) props.draft.username = "root";
  }
}
</script>

<style scoped>
.ssh-form-grid {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 12px;
}

.ssh-form-grid--connection {
  grid-template-columns: 140px 1fr;
}

.ssh-form-required-hint {
  margin: 0 0 14px;
  color: #687783;
  font-size: 12px;
}

.ssh-form-required-hint span {
  color: #d03050;
  font-weight: 800;
}

.ssh-dialog-actions {
  display: flex;
  align-items: center;
  gap: 10px;
}

.ssh-dialog-spacer {
  flex: 1;
}

.ssh-reset-key,
.ssh-forget-credential {
  margin-left: 8px;
}

@media (max-width: 760px) {
  .ssh-form-grid,
  .ssh-form-grid--connection {
    grid-template-columns: 1fr;
    gap: 0;
  }
}
</style>
