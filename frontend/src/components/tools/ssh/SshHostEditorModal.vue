<template>
  <n-modal
    :show="show"
    preset="card"
    :title="editingId ? '编辑远程主机' : '添加远程主机'"
    class="terminal-dialog ssh-host-editor-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <n-form label-placement="top" :show-feedback="false" class="ssh-host-form">
      <div class="ssh-editor-topbar">
        <n-tabs v-model:value="activeTab" type="segment" size="small" class="ssh-editor-tabs">
          <n-tab-pane name="basic" tab="基础连接" />
          <n-tab-pane name="advanced">
            <template #tab>
              <span class="ssh-tab-label">
                网络与安全
                <span v-if="advancedConfiguredCount > 0" class="ssh-tab-badge">{{ advancedConfiguredCount }}</span>
              </span>
            </template>
          </n-tab-pane>
        </n-tabs>
      </div>

      <div v-show="activeTab === 'basic'" class="ssh-editor-pane">
        <section class="ssh-editor-card">
          <div class="ssh-card-header">
            <h3>连接目标</h3>
            <div class="ssh-protocol-pills" role="radiogroup" aria-label="连接协议">
              <button
                type="button"
                role="radio"
                :aria-checked="!isTelnet(draft)"
                :class="{ active: !isTelnet(draft) }"
                @click="selectProtocol('ssh')"
              >SSH</button>
              <button
                type="button"
                role="radio"
                :aria-checked="isTelnet(draft)"
                :class="{ active: isTelnet(draft) }"
                @click="selectProtocol('telnet')"
              >Telnet</button>
            </div>
          </div>

          <n-alert v-if="isTelnet(draft)" type="warning" :show-icon="true" class="ssh-inline-alert">
            Telnet 为明文传输，仅建议在可信内网或受保护的专用网络中使用。
          </n-alert>

          <div class="ssh-form-grid ssh-form-grid--endpoint">
            <n-form-item label="主机地址" required>
              <n-input v-model:value="draft.host" placeholder="example.com 或 IP" />
            </n-form-item>
            <n-form-item label="端口" required>
              <n-input-number v-model:value="draft.port" :min="1" :max="65535" />
            </n-form-item>
          </div>

          <div class="ssh-form-grid">
            <n-form-item label="主机名称（可选）">
              <n-input v-model:value="draft.name" placeholder="留空则使用主机地址" />
            </n-form-item>
            <n-form-item label="分组（可选）">
              <n-input v-model:value="draft.group" placeholder="例如：生产环境" />
            </n-form-item>
          </div>
        </section>

        <section class="ssh-editor-card">
          <div class="ssh-card-header">
            <h3>身份认证</h3>
            <span class="ssh-card-caption">{{ authSummaryText }}</span>
          </div>

          <div class="ssh-auth-pills" role="radiogroup" aria-label="认证方式">
            <button
              v-for="option in authModeOptions"
              :key="option.value"
              type="button"
              role="radio"
              :aria-checked="authMode === option.value"
              :class="{ active: authMode === option.value }"
              @click="handleAuthModeChange(option.value)"
            >{{ option.label }}</button>
          </div>

          <n-form-item v-if="authMode === 'credential'" label="认证凭据" required>
            <div class="ssh-picker">
              <div class="ssh-picker-row">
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
                <template v-if="selectedCredential.username"> · 默认用户：{{ selectedCredential.username }}</template>
                <template v-else> · 未设默认用户</template>
              </p>
              <p v-else class="ssh-field-hint">
                {{ credentialOptions.length ? '可选择已有凭据，或点击「新建」创建供多台主机复用。' : '还没有可用凭据，点击右侧「新建」即可创建并自动绑定。' }}
              </p>
            </div>
          </n-form-item>

          <p v-else-if="authMode === 'agent'" class="ssh-field-hint ssh-agent-hint">
            将使用运行 Space Station 服务进程可访问的 SSH Agent（SSH_AUTH_SOCK）进行认证。
          </p>

          <p v-else class="ssh-field-hint ssh-agent-hint">
            {{ isTelnet(draft) ? '每次连接时弹窗输入登录密码（可留空）。' : '每次连接时弹窗输入密码、私钥或临时使用 SSH Agent，不会自动读取凭据库。' }}
          </p>

          <n-form-item :label="usernameLabel" :required="usernameRequired">
            <n-input v-model:value="draft.username" :placeholder="usernamePlaceholder" />
          </n-form-item>
        </section>
      </div>

      <div v-show="activeTab === 'advanced'" class="ssh-editor-pane">
        <section class="ssh-editor-card">
          <div class="ssh-card-header">
            <h3>网络路由</h3>
            <span class="ssh-card-caption">{{ routeSummaryText }}</span>
          </div>

          <n-form-item v-if="!isTelnet(draft)" label="跳板机（可选）">
            <n-select v-model:value="draft.jumpHostId" clearable :options="jumpHostOptions" placeholder="直接连接" />
          </n-form-item>

          <n-form-item label="网络代理（可选）">
            <div class="ssh-picker">
              <div class="ssh-picker-row">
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
                已配置跳板机，实际连接将沿用跳板机的代理设置。
              </p>
              <p v-else-if="selectedProxy" class="ssh-field-hint">
                {{ proxyTypeLabel(selectedProxy.type) }} · {{ selectedProxy.host }}:{{ selectedProxy.port }}
                <template v-if="selectedProxy.username"> · 用户 {{ selectedProxy.username }}</template>
              </p>
              <p v-else class="ssh-field-hint">
                支持 SOCKS5 与 HTTP (CONNECT) 代理，不依赖本地 nc/socat。
              </p>
            </div>
          </n-form-item>
        </section>

        <section v-if="!isTelnet(draft)" class="ssh-editor-card">
          <div class="ssh-card-header">
            <h3>主机指纹安全</h3>
            <span class="ssh-card-caption">
              {{ draft.skipHostKeyCheck ? '已关闭校验' : draft.hostKeySha256 ? '已信任指纹' : '首次连接确认' }}
            </span>
          </div>

          <div class="ssh-host-key-policy">
            <n-checkbox v-model:checked="draft.skipHostKeyCheck">不校验远程主机指纹</n-checkbox>
            <p class="ssh-field-hint">
              {{ draft.skipHostKeyCheck ? '连接 SSH、跳板机与 SFTP 时将跳过主机密钥校验，适用于频繁重装或动态测试设备，但无法防范中间人攻击。' : '默认启用首次信任并校验主机指纹；勾选后可在设备重装或更换密钥时直接连接。' }}
            </p>
          </div>

          <n-form-item v-if="!draft.skipHostKeyCheck && draft.hostKeySha256" label="已信任主机指纹">
            <div class="ssh-picker-row">
              <n-input :value="draft.hostKeySha256" readonly />
              <n-button size="small" secondary @click="draft.hostKeySha256 = ''">重置信任</n-button>
            </div>
          </n-form-item>
        </section>
      </div>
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
import { NAlert, NButton, NCheckbox, NForm, NFormItem, NInput, NInputNumber, NModal, NSelect, NTabPane, NTabs, useMessage } from "naive-ui";
import { computed, ref, watch } from "vue";
import type { SshCredentialProfile, SshHost, SshProxyProfile } from "@/api";
import { credentialMethodLabel, credentialOptionLabel, effectiveHostUsername, isTelnet, proxyOptionLabel, proxyTypeLabel } from "./sshTypes";

type HostAuthMode = "prompt" | "credential" | "agent";
type EditorTab = "basic" | "advanced";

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
  "create-credential": [];
  "edit-credential": [credential: SshCredentialProfile];
  "create-proxy": [];
  "edit-proxy": [proxy: SshProxyProfile];
}>();

const message = useMessage();
const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };
const activeTab = ref<EditorTab>("basic");
const authMode = ref<HostAuthMode>("prompt");
const rememberedCredentialId = ref("");

const authModeOptions = computed<Array<{ label: string; value: HostAuthMode }>>(() => {
  if (isTelnet(props.draft)) {
    return [
      { label: "每次询问", value: "prompt" },
      { label: "凭据库（密码）", value: "credential" },
    ];
  }
  return [
    { label: "每次询问", value: "prompt" },
    { label: "凭据库", value: "credential" },
    { label: "SSH Agent", value: "agent" },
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

const authSummaryText = computed(() => {
  if (authMode.value === "agent") return "服务端 Agent";
  if (authMode.value === "credential") {
    return selectedCredential.value ? selectedCredential.value.name : "待选择凭据";
  }
  return "连接时输入";
});

const routeSummaryText = computed(() => {
  if (!isTelnet(props.draft) && props.draft.jumpHostId) {
    const jump = props.hosts.find((item) => item.id === props.draft.jumpHostId);
    return jump ? `经跳板机 ${jump.name}` : "经跳板机";
  }
  if (selectedProxy.value) return `经代理 ${selectedProxy.value.name}`;
  return "直连";
});

const advancedConfiguredCount = computed(() => {
  let count = 0;
  if (!isTelnet(props.draft) && props.draft.jumpHostId) count += 1;
  else if (props.draft.proxyId) count += 1;
  if (!isTelnet(props.draft) && props.draft.skipHostKeyCheck) count += 1;
  return count;
});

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
  if (visible) {
    activeTab.value = "basic";
    rememberedCredentialId.value = props.draft.credentialId || "";
    syncAuthModeFromDraft();
  }
}, { immediate: true });

watch(() => props.draft.credentialId, (credentialId) => {
  if (credentialId) {
    rememberedCredentialId.value = credentialId;
    authMode.value = "credential";
    props.draft.useAgent = false;
  }
});

function selectProtocol(protocol: "ssh" | "telnet") {
  if ((props.draft.protocol || "ssh") === protocol) return;
  props.draft.protocol = protocol;
  handleProtocolChange(protocol);
}

function handleAuthModeChange(mode: HostAuthMode) {
  if (props.draft.credentialId) {
    rememberedCredentialId.value = props.draft.credentialId;
  }
  authMode.value = mode;
  if (mode === "agent") {
    props.draft.useAgent = true;
    props.draft.credentialId = "";
    props.draft.hasCredential = false;
  } else if (mode === "prompt") {
    props.draft.useAgent = false;
    props.draft.credentialId = "";
    props.draft.hasCredential = false;
  } else {
    props.draft.useAgent = false;
    if (!props.draft.credentialId && rememberedCredentialId.value) {
      const stillValid = availableCredentials.value.some((item) => item.id === rememberedCredentialId.value);
      if (stillValid) {
        props.draft.credentialId = rememberedCredentialId.value;
        props.draft.hasCredential = true;
      }
    }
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

function handleProtocolChange(protocol: "ssh" | "telnet") {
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
  const hostAddress = props.draft.host.trim();
  if (!hostAddress) {
    activeTab.value = "basic";
    message.warning("请填写主机地址");
    return;
  }
  if (authMode.value === "credential" && !props.draft.credentialId) {
    activeTab.value = "basic";
    message.warning("请选择一个认证凭据，或点击「新建」创建凭据");
    return;
  }
  const effectiveUser = effectiveHostUsername(props.draft, props.credentials);
  if (!isTelnet(props.draft) && !effectiveUser) {
    activeTab.value = "basic";
    message.warning("请填写用户名，或选择带默认用户名的凭据");
    return;
  }
  emit("save");
}
</script>

<style scoped>
.ssh-host-form {
  display: grid;
  gap: 12px;
}

.ssh-editor-topbar {
  display: flex;
  align-items: center;
}

.ssh-editor-tabs {
  width: 100%;
}

.ssh-editor-tabs :deep(.n-tabs-pane-wrapper) {
  display: none;
}

.ssh-tab-label {
  display: inline-flex;
  align-items: center;
  gap: 6px;
}

.ssh-tab-badge {
  min-width: 16px;
  height: 16px;
  padding: 0 5px;
  display: inline-grid;
  place-items: center;
  border-radius: 999px;
  background: rgba(121, 168, 165, 0.25);
  color: #a9dad7;
  font-size: 11px;
  font-weight: 700;
  line-height: 1;
}

.ssh-editor-pane {
  display: grid;
  gap: 12px;
}

.ssh-editor-card {
  padding: 13px 14px;
  display: grid;
  gap: 11px;
  border: 1px solid #2b3943;
  border-radius: 8px;
  background: #121a20;
}

.ssh-card-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.ssh-card-header h3 {
  margin: 0;
  color: #e4eef2;
  font-size: 13px;
  font-weight: 700;
}

.ssh-card-caption {
  color: #8ea1ad;
  font-size: 12px;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.ssh-protocol-pills,
.ssh-auth-pills {
  padding: 2px;
  display: inline-grid;
  grid-auto-flow: column;
  grid-auto-columns: 1fr;
  gap: 2px;
  border: 1px solid #2e3e49;
  border-radius: 7px;
  background: #0d1318;
}

.ssh-auth-pills {
  width: 100%;
}

.ssh-protocol-pills button,
.ssh-auth-pills button {
  height: 26px;
  padding: 0 11px;
  border: 0;
  border-radius: 5px;
  background: transparent;
  color: #8ea0ac;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  transition: background 0.15s ease, color 0.15s ease;
}

.ssh-auth-pills button {
  height: 28px;
}

.ssh-protocol-pills button:hover,
.ssh-auth-pills button:hover {
  color: #dce7ec;
}

.ssh-protocol-pills button.active,
.ssh-auth-pills button.active {
  background: #273c43;
  color: #f0f9fa;
  box-shadow: inset 0 0 0 1px #4c7374;
}

.ssh-form-grid {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 11px;
}

.ssh-form-grid--endpoint {
  grid-template-columns: 1fr 124px;
}

.ssh-host-form :deep(.n-form-item-label) {
  padding-bottom: 5px;
  font-size: 12px;
  color: #b7c6cf;
}

.ssh-host-form :deep(.n-input-number) {
  width: 100%;
}

.ssh-inline-alert {
  padding: 8px 12px;
}

.ssh-picker {
  width: 100%;
}

.ssh-picker-row {
  width: 100%;
  display: flex;
  align-items: center;
  gap: 8px;
}

.ssh-picker-row > :first-child {
  flex: 1;
  min-width: 0;
}

.ssh-field-hint {
  margin: 6px 0 0;
  color: #8da0ac;
  font-size: 12px;
  line-height: 1.5;
}

.ssh-agent-hint {
  margin-top: 0;
}

.ssh-host-key-policy {
  display: grid;
  gap: 2px;
}

.ssh-dialog-actions {
  display: flex;
  align-items: center;
  gap: 10px;
}

.ssh-dialog-spacer {
  flex: 1;
}

@media (max-width: 760px) {
  .ssh-form-grid,
  .ssh-form-grid--endpoint {
    grid-template-columns: 1fr;
    gap: 10px;
  }
}
</style>
