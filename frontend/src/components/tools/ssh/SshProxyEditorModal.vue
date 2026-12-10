<template>
  <n-modal
    :show="show"
    preset="card"
    :title="proxy ? '编辑代理' : '新建代理'"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <n-form label-placement="top">
      <div class="ssh-proxy-grid">
        <n-form-item label="代理名称（可选）">
          <n-input v-model:value="draft.name" placeholder="例如：本机 Clash，留空用地址" />
        </n-form-item>
        <n-form-item label="代理协议" required>
          <n-select v-model:value="draft.type" :options="proxyTypeOptions" @update:value="handleTypeChange" />
        </n-form-item>
      </div>
      <div class="ssh-proxy-grid ssh-proxy-grid--endpoint">
        <n-form-item label="代理地址" required>
          <n-input v-model:value="draft.host" placeholder="127.0.0.1 或代理域名" @keyup.enter="handleSave" />
        </n-form-item>
        <n-form-item label="端口" required>
          <n-input-number v-model:value="draft.port" :min="1" :max="65535" @keyup.enter="handleSave" />
        </n-form-item>
      </div>
      <p class="ssh-field-hint ssh-proxy-hint">
        代理连接由 Space Station 后端直接发起，无需本地 nc / socat；多台主机可共用同一代理。
      </p>
      <div class="ssh-proxy-grid">
        <n-form-item label="用户名（可选）">
          <n-input v-model:value="draft.username" placeholder="无认证可留空" />
        </n-form-item>
        <n-form-item :label="keepingExistingPassword ? '密码（留空保持不变）' : '密码（可选）'">
          <n-input
            v-model:value="draft.password"
            type="password"
            show-password-on="click"
            :disabled="draft.clearPassword"
            :placeholder="keepingExistingPassword ? '已加密保存，输入新密码才会覆盖' : '无认证可留空'"
            @keyup.enter="handleSave"
          />
        </n-form-item>
      </div>
      <n-checkbox v-if="keepingExistingPassword" v-model:checked="draft.clearPassword">
        清除已保存的代理密码
      </n-checkbox>
    </n-form>

    <template #footer>
      <div class="ssh-dialog-actions">
        <n-button @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" :loading="saving" @click="handleSave">保存代理</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NCheckbox, NForm, NFormItem, NInput, NInputNumber, NModal, NSelect, useMessage } from "naive-ui";
import { computed, reactive, ref, watch } from "vue";
import { saveSshProxy, type SshProxyProfile } from "@/api";

const props = defineProps<{
  show: boolean;
  proxy: SshProxyProfile | null;
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  saved: [proxy: SshProxyProfile];
}>();

const message = useMessage();
const dialogStyle = { width: "var(--terminal-dialog-width, min(540px, calc(100vw - 32px)))" };
const saving = ref(false);

const proxyTypeOptions = [
  { label: "SOCKS5（推荐，支持远程 DNS 解析）", value: "socks5" },
  { label: "HTTP (CONNECT)", value: "http" },
];

const draft = reactive<{
  name: string;
  type: "socks5" | "http";
  host: string;
  port: number;
  username: string;
  password: string;
  clearPassword: boolean;
}>({
  name: "",
  type: "socks5",
  host: "127.0.0.1",
  port: 7890,
  username: "",
  password: "",
  clearPassword: false,
});

const keepingExistingPassword = computed(() => Boolean(props.proxy?.hasPassword));

watch(
  () => props.show,
  (visible) => {
    if (!visible) return;
    if (props.proxy) {
      draft.name = props.proxy.name;
      draft.type = props.proxy.type;
      draft.host = props.proxy.host;
      draft.port = props.proxy.port;
      draft.username = props.proxy.username || "";
      draft.password = "";
      draft.clearPassword = false;
    } else {
      draft.name = "";
      draft.type = "socks5";
      draft.host = "127.0.0.1";
      draft.port = 7890;
      draft.username = "";
      draft.password = "";
      draft.clearPassword = false;
    }
  },
);

function handleTypeChange(type: "socks5" | "http") {
  if (!props.proxy) {
    if (type === "http" && draft.port === 1080) draft.port = 8080;
    else if (type === "socks5" && draft.port === 8080) draft.port = 1080;
  }
}

async function handleSave() {
  const host = draft.host.trim();
  const port = Math.trunc(Number(draft.port) || 0);
  if (!host) {
    message.warning("请填写代理服务器地址");
    return;
  }
  if (port < 1 || port > 65535) {
    message.warning("代理端口必须在 1 到 65535 之间");
    return;
  }
  saving.value = true;
  try {
    const response = await saveSshProxy({
      id: props.proxy?.id || "",
      name: draft.name.trim() || `${host}:${port}`,
      type: draft.type,
      host,
      port,
      username: draft.username.trim(),
      password: draft.clearPassword ? "" : draft.password,
      clearPassword: draft.clearPassword,
    });
    draft.password = "";
    message.success(props.proxy ? "代理已更新" : "代理已保存");
    emit("saved", response.proxy);
    emit("update:show", false);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "代理保存失败");
  } finally {
    saving.value = false;
  }
}
</script>

<style scoped>
.ssh-proxy-grid {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 12px;
}

.ssh-proxy-grid--endpoint {
  grid-template-columns: 1fr 140px;
}

.ssh-field-hint {
  margin: 0;
  color: #93a6b2;
  font-size: 12px;
}

.ssh-proxy-hint {
  margin: -8px 0 14px;
}

.ssh-dialog-actions {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 10px;
}

@media (max-width: 760px) {
  .ssh-proxy-grid,
  .ssh-proxy-grid--endpoint {
    grid-template-columns: 1fr;
    gap: 0;
  }
}
</style>
