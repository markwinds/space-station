<template>
  <n-modal
    :show="show"
    preset="card"
    :title="credential ? '编辑认证凭据' : '新建认证凭据'"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <n-form label-placement="top">
      <div class="ssh-cred-grid">
        <n-form-item label="凭据名称" required>
          <n-input v-model:value="draft.name" placeholder="例如：生产环境 Ed25519" />
        </n-form-item>
        <n-form-item label="默认用户名（可选）">
          <n-input v-model:value="draft.username" placeholder="例如：root，主机可单独覆盖" />
        </n-form-item>
      </div>
      <p class="ssh-field-hint ssh-cred-username-hint">
        多个主机可共用此凭据；主机未填用户名时自动使用这里的默认用户名，主机填了用户名时优先使用主机的。
      </p>

      <n-form-item label="认证方式" required>
        <n-tabs v-model:value="draft.method" type="segment">
          <n-tab-pane name="password" tab="密码">
            <n-form-item :label="keepingExistingPassword ? '密码（留空保持不变）' : '密码'" :required="!keepingExistingPassword">
              <n-input
                v-model:value="draft.password"
                type="password"
                show-password-on="click"
                :placeholder="keepingExistingPassword ? '已保存加密密码，输入新密码才会覆盖' : '请输入登录密码'"
                @keyup.enter="handleSave"
              />
            </n-form-item>
          </n-tab-pane>
          <n-tab-pane name="privateKey" tab="私钥" :disabled="passwordOnly">
            <n-upload :show-file-list="false" @change="loadPrivateKey">
              <n-button size="small">读取私钥文件</n-button>
            </n-upload>
            <p class="ssh-field-hint">
              支持无后缀的 id_rsa、id_ed25519，以及 PEM、KEY 等私钥文件。
              <template v-if="keepingExistingPrivateKey">留空则保留当前已保存的私钥。</template>
            </p>
            <n-input
              v-model:value="draft.privateKey"
              class="ssh-private-key"
              type="textarea"
              :rows="6"
              :placeholder="keepingExistingPrivateKey ? '已保存加密私钥，粘贴新私钥才会覆盖' : '-----BEGIN OPENSSH PRIVATE KEY-----'"
            />
            <n-form-item :label="keepingExistingPassphrase ? '私钥口令（留空保持不变）' : '私钥口令（可选）'">
              <n-input
                v-model:value="draft.passphrase"
                type="password"
                show-password-on="click"
                :disabled="draft.clearPassphrase"
                :placeholder="keepingExistingPassphrase ? '已保存私钥口令，输入新口令才会覆盖' : '无口令可留空'"
              />
            </n-form-item>
            <n-checkbox v-if="keepingExistingPassphrase && !draft.privateKey.trim()" v-model:checked="draft.clearPassphrase">
              清除已保存的私钥口令
            </n-checkbox>
          </n-tab-pane>
        </n-tabs>
      </n-form-item>
    </n-form>

    <template #footer>
      <div class="ssh-dialog-actions">
        <n-button @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" :loading="saving" @click="handleSave">保存凭据</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import {
  NButton,
  NCheckbox,
  NForm,
  NFormItem,
  NInput,
  NModal,
  NTabPane,
  NTabs,
  NUpload,
  useMessage,
  type UploadFileInfo,
} from "naive-ui";
import { computed, reactive, ref, watch } from "vue";
import { saveSshCredential, type SshCredentialProfile } from "@/api";

const props = defineProps<{
  show: boolean;
  credential: SshCredentialProfile | null;
  passwordOnly?: boolean;
  initialName?: string;
  initialUsername?: string;
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  saved: [credential: SshCredentialProfile];
}>();

const message = useMessage();
const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };
const saving = ref(false);

const draft = reactive<{
  name: string;
  username: string;
  method: "password" | "privateKey";
  password: string;
  privateKey: string;
  passphrase: string;
  clearPassphrase: boolean;
}>({
  name: "",
  username: "",
  method: "password",
  password: "",
  privateKey: "",
  passphrase: "",
  clearPassphrase: false,
});

const keepingExistingPassword = computed(
  () => Boolean(props.credential && props.credential.method === "password" && draft.method === "password"),
);
const keepingExistingPrivateKey = computed(
  () => Boolean(props.credential && props.credential.method === "privateKey" && draft.method === "privateKey"),
);
const keepingExistingPassphrase = computed(
  () => Boolean(keepingExistingPrivateKey.value && props.credential?.hasPassphrase),
);

watch(
  () => props.show,
  (visible) => {
    if (!visible) return;
    if (props.credential) {
      draft.name = props.credential.name;
      draft.username = props.credential.username || "";
      draft.method = props.passwordOnly ? "password" : props.credential.method;
      draft.password = "";
      draft.privateKey = "";
      draft.passphrase = "";
      draft.clearPassphrase = false;
    } else {
      draft.name = props.initialName?.trim() || "";
      draft.username = props.initialUsername?.trim() || "";
      draft.method = "password";
      draft.password = "";
      draft.privateKey = "";
      draft.passphrase = "";
      draft.clearPassphrase = false;
    }
  },
);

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
  draft.privateKey = `${content}\n`;
  if (!draft.name.trim()) draft.name = file.name;
  message.success(`已读取 ${file.name}`);
}

async function handleSave() {
  const name = draft.name.trim();
  if (!name) {
    message.warning("请填写凭据名称");
    return;
  }
  if (draft.method === "password" && !draft.password && !keepingExistingPassword.value) {
    message.warning("请输入密码");
    return;
  }
  if (draft.method === "privateKey" && !draft.privateKey.trim() && !keepingExistingPrivateKey.value) {
    message.warning("请输入或读取私钥");
    return;
  }
  saving.value = true;
  try {
    const response = await saveSshCredential({
      id: props.credential?.id || "",
      name,
      method: draft.method,
      username: draft.username.trim(),
      password: draft.method === "password" ? draft.password : "",
      privateKey: draft.method === "privateKey" ? draft.privateKey : "",
      passphrase: draft.method === "privateKey" && !draft.clearPassphrase ? draft.passphrase : "",
      clearPassphrase: draft.method === "privateKey" && draft.clearPassphrase,
    });
    draft.password = "";
    draft.privateKey = "";
    draft.passphrase = "";
    message.success(props.credential ? "凭据已更新" : "凭据已保存");
    emit("saved", response.credential);
    emit("update:show", false);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "凭据保存失败");
  } finally {
    saving.value = false;
  }
}
</script>

<style scoped>
.ssh-cred-grid {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 12px;
}

.ssh-field-hint {
  margin: 7px 0 0;
  color: #93a6b2;
  font-size: 12px;
}

.ssh-cred-username-hint {
  margin: -10px 0 14px;
}

.ssh-private-key {
  margin: 12px 0;
  font-family: monospace;
}

.ssh-dialog-actions {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 10px;
}

@media (max-width: 760px) {
  .ssh-cred-grid {
    grid-template-columns: 1fr;
    gap: 0;
  }
}
</style>
