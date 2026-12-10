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
        <n-form-item :label="usernameLabel" :required="usernameRequired">
          <n-input v-model:value="draft.username" :placeholder="usernamePlaceholder" />
        </n-form-item>
      </div>
      <n-alert v-if="isTelnet(draft)" type="warning" :show-icon="true" class="ssh-form-alert">
        Telnet 不加密用户名、密码和终端内容。仅建议在可信内网或受保护的专用网络中使用。
      </n-alert>

      <n-form-item label="认证方式" required>
        <n-select :value="authMode" :options="authModeOptions" @update:value="handleAuthModeChange" />
      </n-form-item>

      <n-form-item v-if="authMode === 'credential'" label="认证凭据" required>
        <div class="ssh-credential-picker">
          <div class="ssh-credential-picker-row">
            <n-select
              :value="draft.credentialId || null"
              :options="credentialOptions"
              filterable
              clearable
              placeholder="选择已保存凭据"
              @update:value="handleCredentialChange"
            />
            <n-button secondary @click="emit('create-credential')">新建</n-button>
            <n-button v-if="selectedCredential" secondary @click="emit('edit-credential', selectedCredential)">编辑</n-button>
          </div>
          <p v-if="selectedCredential" class="ssh-field-hint">
            {{ credentialMethodLabel(selectedCredential.method) }}认证
            <template v-if="selectedCredential.username"> · 默认用户名：{{ selectedCredential.username }}</template>
            <template v-else> · 未设置默认用户名，请在本主机填写用户名</template>
          </p>
          <p v-else class="ssh-field-hint">
            {{ credentialOptions.length ? '选择一个凭据即可自动认证，也可点击「新建」创建供多台主机复用的凭据。' : '还没有可用凭据，点击右侧「新建」即可创建并自动绑定。' }}
          </p>
        </div>
      </n-form-item>

      <n-alert v-else-if="authMode === 'agent'" type="info" :show-icon="true" class="ssh-form-alert">
        使用运行 Space Station 服务进程可访问的 SSH Agent（SSH_AUTH_SOCK）进行认证。
      </n-alert>

      <n-alert v-else-if="draft.hasCredential && !draft.credentialId" type="success" :show-icon="true" class="ssh-form-alert">
        这台主机已保存加密凭据。
        <n-button class="ssh-forget-credential" text type="error" @click="emit('forget-credential')">删除已保存凭据</n-button>
      </n-alert>

      <n-form-item v-if="!isTelnet(draft)" label="跳板机（可选）">
        <n-select v-model:value="draft.jumpHostId" clearable :options="jumpHostOptions" placeholder="直接连接" />
      </n-form-item>
      <n-form-item label="网络代理（可选）">
        <div class="ssh-credential-picker">
          <div class="ssh-credential-picker-row">
            <n-select
              :value="draft.proxyId || null"
              :options="proxyOptions"
              :disabled="!isTelnet(draft) && Boolean(draft.jumpHostId)"
              filterable
              clearable
              placeholder="直连（不使用代理）"
              @update:value="handleProxyChange"
            />
            <n-button secondary :disabled="!isTelnet(draft) && Boolean(draft.jumpHostId)" @click="emit('create-proxy')">新建</n-button>
            <n-button
              v-if="selectedProxy && (isTelnet(draft) || !draft.jumpHostId)"
              secondary
              @click="emit('edit-proxy', selectedProxy)"
            >编辑</n-button>
          </div>
          <p v-if="!isTelnet(draft) && draft.jumpHostId" class="ssh-field-hint">
            已配置跳板机，实际连接将使用跳板机的代理设置。
          </p>
          <p v-else-if="selectedProxy" class="ssh-field-hint">
            {{ proxyTypeLabel(selectedProxy.type) }} · {{ selectedProxy.host }}:{{ selectedProxy.port }}
            <template v-if="selectedProxy.username"> · 用户 {{ selectedProxy.username }}</template>
          </p>
        </div>
      </n-form-item>
      <div v-if="!isTelnet(draft)" class="ssh-host-key-policy">
        <n-checkbox v-model:checked="draft.skipHostKeyCheck">不校验远程主机指纹</n-checkbox>
        <p class="ssh-field-hint">
          {{ draft.skipHostKeyCheck ? '连接 SSH、跳板机与 SFTP 时将跳过主机密钥校验，适用于经常重装或动态测试设备，但无法防范中间人攻击。' : '默认启用首次信任并校验主机指纹；勾选后可在设备重装或更换密钥时直接连接。' }}
        </p>
      </div>
      <n-form-item v-if="!isTelnet(draft) && !draft.skipHostKeyCheck && draft.hostKeySha256" label="已信任主机指纹">
        <n-input :value="draft.hostKeySha256" readonly />
        <n-button class="ssh-reset-key" size="small" @click="draft.hostKeySha256 = ''">重置信任</n-button>
      </n-form-item>
    </n-form>
    <template #footer>
      <div class="ssh-dialog-actions">
        <n-button v-if="editingId" type="error" secondary @click="emit('delete')">删除</n-button>
        <span class="ssh-dialog-spacer" />
        <n-button @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" :loading="saving" @click="handleSaveClick">保存</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NAlert, NButton, NCheckbox, NForm, NFormItem, NInput, NInputNumber, NModal, NSelect, useMessage } from "naive-ui";
import { computed, ref, watch } from "vue";
import type { SshCredentialProfile, SshHost, SshProxyProfile } from "@/api";
import { credentialMethodLabel, credentialOptionLabel, effectiveHostUsername, isTelnet, proxyOptionLabel, proxyTypeLabel } from "./sshTypes";

type HostAuthMode = "prompt" | "credential" | "agent";

const props = defineProps<{
  show: boolean;
  editingId: string;
  draft: SshHost;
  hosts: SshHost[];
  credentials: SshCredentialProfile[];
  proxies: SshProxyProfile[];
  saving: boolean;
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  save: [];
  delete: [];
  "forget-credential": [];
  "create-credential": [];
  "edit-credential": [credential: SshCredentialProfile];
  "create-proxy": [];
  "edit-proxy": [proxy: SshProxyProfile];
}>();

const message = useMessage();
const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };
const authMode = ref<HostAuthMode>("prompt");

const hostProtocolOptions = [
  { label: "SSH（加密，推荐）", value: "ssh" },
  { label: "Telnet（明文，仅可信网络）", value: "telnet" },
];

const authModeOptions = computed(() => {
  if (isTelnet(props.draft)) {
    return [
      { label: "每次连接时询问", value: "prompt" },
      { label: "使用凭据库（密码）", value: "credential" },
    ];
  }
  return [
    { label: "每次连接时询问", value: "prompt" },
    { label: "使用凭据库（密码 / 私钥）", value: "credential" },
    { label: "服务端 SSH Agent", value: "agent" },
  ];
});

const availableCredentials = computed(() =>
  isTelnet(props.draft)
    ? props.credentials.filter((item) => item.method === "password")
    : props.credentials,
);

const credentialOptions = computed(() =>
  availableCredentials.value.map((item) => ({
    label: credentialOptionLabel(item),
    value: item.id,
  })),
);

const selectedCredential = computed(() =>
  props.draft.credentialId
    ? availableCredentials.value.find((item) => item.id === props.draft.credentialId) ?? null
    : null,
);

const proxyOptions = computed(() =>
  props.proxies.map((item) => ({
    label: proxyOptionLabel(item),
    value: item.id,
  })),
);

const selectedProxy = computed(() =>
  props.draft.proxyId
    ? props.proxies.find((item) => item.id === props.draft.proxyId) ?? null
    : null,
);

const usernameRequired = computed(() => {
  if (isTelnet(props.draft)) return false;
  return !selectedCredential.value?.username.trim();
});

const usernameLabel = computed(() => {
  if (isTelnet(props.draft)) return "用户名（可选）";
  if (selectedCredential.value?.username.trim()) return "用户名（可选覆盖）";
  return "用户名";
});

const usernamePlaceholder = computed(() => {
  const defaultUsername = selectedCredential.value?.username.trim();
  if (defaultUsername) return `留空则使用凭据默认：${defaultUsername}`;
  return isTelnet(props.draft) ? "用于自动响应登录提示" : "root";
});

const jumpHostOptions = computed(() => props.hosts
  .filter((host) => !isTelnet(host) && host.id !== props.editingId && !host.jumpHostId)
  .map((host) => {
    const user = effectiveHostUsername(host, props.credentials);
    const target = user ? `${user}@${host.host}` : host.host;
    return { label: `${host.name} (${target})`, value: host.id };
  }));

function syncAuthModeFromDraft() {
  if (!isTelnet(props.draft) && props.draft.useAgent) {
    authMode.value = "agent";
  } else if (props.draft.credentialId) {
    authMode.value = "credential";
  } else {
    authMode.value = "prompt";
  }
}

watch(() => props.show, (visible) => {
  if (visible) syncAuthModeFromDraft();
}, { immediate: true });

watch(() => props.draft.credentialId, (credentialId) => {
  if (credentialId) {
    authMode.value = "credential";
    props.draft.useAgent = false;
  }
});

function handleAuthModeChange(mode: HostAuthMode) {
  authMode.value = mode;
  if (mode === "agent") {
    props.draft.useAgent = true;
    props.draft.credentialId = "";
  } else if (mode === "prompt") {
    props.draft.useAgent = false;
    props.draft.credentialId = "";
  } else {
    props.draft.useAgent = false;
  }
}

function handleCredentialChange(value: string | null) {
  const nextId = value || "";
  props.draft.credentialId = nextId;
  props.draft.useAgent = false;
  if (!props.editingId && nextId) {
    const chosen = availableCredentials.value.find((item) => item.id === nextId);
    if (chosen?.username.trim() && props.draft.username.trim() === "root") {
      props.draft.username = "";
    }
  }
}

function handleProxyChange(value: string | null) {
  props.draft.proxyId = value || "";
}

function handleProtocolChange(protocol: string) {
  if (protocol === "telnet") {
    if (props.draft.port === 22) props.draft.port = 23;
    if (props.draft.username === "root") props.draft.username = "";
    props.draft.useAgent = false;
    props.draft.jumpHostId = "";
    props.draft.hostKeySha256 = "";
    props.draft.skipHostKeyCheck = false;
    const current = props.credentials.find((item) => item.id === props.draft.credentialId);
    if (current && current.method !== "password") {
      props.draft.credentialId = "";
    }
    if (authMode.value === "agent" || (authMode.value === "credential" && !props.draft.credentialId)) {
      authMode.value = "prompt";
    }
  } else {
    if (props.draft.port === 23) props.draft.port = 22;
    if (!props.draft.username && !selectedCredential.value?.username.trim()) props.draft.username = "root";
  }
}

function handleSaveClick() {
  if (authMode.value === "credential" && !props.draft.credentialId) {
    message.warning("请选择一个认证凭据，或点击「新建」创建凭据");
    return;
  }
  emit("save");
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
  color: #93a6b2;
  font-size: 12px;
}

.ssh-form-required-hint span {
  color: #f08a95;
  font-weight: 800;
}

.ssh-form-alert {
  margin-bottom: 16px;
}

.ssh-credential-picker {
  width: 100%;
}

.ssh-credential-picker-row {
  display: flex;
  align-items: center;
  gap: 8px;
}

.ssh-credential-picker-row > :first-child {
  flex: 1;
  min-width: 0;
}

.ssh-field-hint {
  margin: 7px 0 0;
  color: #93a6b2;
  font-size: 12px;
}

.ssh-host-key-policy {
  margin-bottom: 16px;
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
