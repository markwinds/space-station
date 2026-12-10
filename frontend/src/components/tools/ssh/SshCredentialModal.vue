<template>
  <n-modal
    :show="show"
    preset="card"
    :title="host && isTelnet(host) ? 'Telnet 登录' : 'SSH 连接认证'"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <p class="ssh-connect-target">
      <template v-if="displayUsername">{{ displayUsername }}@</template>{{ host?.host }}:{{ host?.port }}
    </p>
    <n-alert v-if="host && isTelnet(host)" type="warning" :show-icon="true">
      Telnet 会以明文传输登录信息和终端内容。密码可留空直接连接。
    </n-alert>
    <n-form-item v-if="host && isTelnet(host)" label="密码（可选）">
      <n-input v-model:value="draft.password" type="password" show-password-on="click" @keyup.enter="emit('connect')" />
    </n-form-item>
    <n-tabs v-else v-model:value="draft.method" type="segment">
      <n-tab-pane name="password" tab="密码">
        <n-form-item label="密码">
          <n-input v-model:value="draft.password" type="password" show-password-on="click" @keyup.enter="emit('connect')" />
        </n-form-item>
      </n-tab-pane>
      <n-tab-pane name="privateKey" tab="私钥">
        <n-upload :show-file-list="false" @change="loadPrivateKey">
          <n-button size="small">读取私钥文件</n-button>
        </n-upload>
        <p class="ssh-field-hint">支持无后缀的 id_rsa、id_ed25519，以及 PEM、KEY 等私钥文件。</p>
        <n-input
          v-model:value="draft.privateKey"
          class="ssh-private-key"
          type="textarea"
          :rows="7"
          placeholder="-----BEGIN OPENSSH PRIVATE KEY-----"
        />
        <n-form-item label="私钥口令（可选）">
          <n-input v-model:value="draft.passphrase" type="password" show-password-on="click" />
        </n-form-item>
      </n-tab-pane>
      <n-tab-pane name="agent" tab="SSH Agent">
        <n-alert type="info" :show-icon="true">
          使用运行 Space Station 服务进程可访问的 SSH Agent（SSH_AUTH_SOCK）进行认证，无需上传私钥。
        </n-alert>
      </n-tab-pane>
    </n-tabs>
    <n-checkbox v-if="draft.method !== 'agent'" v-model:checked="draft.remember">本次打开期间记住凭据</n-checkbox>
    <n-checkbox v-if="draft.method !== 'agent'" v-model:checked="draft.persist" class="ssh-persist-credential">
      加密保存到凭据库，刷新后可直接连接并可供其他主机复用
    </n-checkbox>
    <template #footer>
      <div class="ssh-dialog-actions">
        <n-button @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" @click="emit('connect')">连接</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NAlert, NButton, NCheckbox, NFormItem, NInput, NModal, NTabPane, NTabs, NUpload, useMessage, type UploadFileInfo } from "naive-ui";
import { computed } from "vue";
import type { SshCredentialProfile, SshHost } from "@/api";
import { effectiveHostUsername, isTelnet, type CredentialDraft } from "./sshTypes";

const props = defineProps<{
  show: boolean;
  host: SshHost | null;
  credentials: SshCredentialProfile[];
  draft: CredentialDraft;
}>();

const displayUsername = computed(() => (props.host ? effectiveHostUsername(props.host, props.credentials) : ""));

const emit = defineEmits<{
  "update:show": [value: boolean];
  connect: [];
}>();

const message = useMessage();
const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };

async function loadPrivateKey(options: { file: UploadFileInfo }) {
  const file = options.file.file;
  if (!file) return;
  if (file.size > 1024 * 1024) {
    message.error("私钥文件不能超过 1 MiB");
    return;
  }
  const content = (await file.text()).trim();
  if (!/^-----BEGIN (?:OPENSSH |RSA |EC |DSA |ENCRYPTED )?PRIVATE KEY-----/.test(content)) {
    message.error("所选文件不是支持的 SSH 私钥");
    return;
  }
  props.draft.privateKey = `${content}\n`;
  message.success(`已读取 ${file.name}`);
}
</script>

<style scoped>
.ssh-connect-target {
  margin: 0 0 16px;
  color: #9bc7c4;
  font-family: monospace;
}

.ssh-field-hint {
  margin: 7px 0 0;
  color: #93a6b2;
  font-size: 12px;
}

.ssh-private-key {
  margin: 12px 0;
  font-family: monospace;
}

.ssh-persist-credential {
  margin-left: 18px;
}

.ssh-dialog-actions {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 10px;
}

@media (max-width: 760px) {
  .ssh-persist-credential {
    display: flex;
    margin: 10px 0 0;
  }
}
</style>
