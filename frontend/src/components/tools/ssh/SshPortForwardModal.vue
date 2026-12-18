<template>
  <n-modal
    :show="show"
    preset="card"
    title="本地端口转发"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="emit('update:show', $event)"
  >
    <n-alert type="info" :show-icon="true">监听地址固定为服务端的 127.0.0.1，不会暴露到公网。</n-alert>
    <div class="ssh-forward-form">
      <n-select v-model:value="draft.hostId" :options="hostOptions" placeholder="SSH 主机" />
      <n-input-number v-model:value="draft.localPort" :min="1" :max="65535" placeholder="本地端口" />
      <n-input v-model:value="draft.remoteHost" placeholder="远端地址，例如 127.0.0.1" />
      <n-input-number v-model:value="draft.remotePort" :min="1" :max="65535" placeholder="远端端口" />
      <n-button type="primary" @click="startForward">启动转发</n-button>
    </div>
    <div class="ssh-forward-list">
      <div v-for="forward in forwards" :key="forward.id" class="ssh-forward-row">
        <div>
          <strong>127.0.0.1:{{ forward.localPort }}</strong>
          <small> → {{ forward.remoteHost }}:{{ forward.remotePort }} · {{ forward.message }}</small>
        </div>
        <n-button text type="error" @click="stopForward(forward.id)">停止</n-button>
      </div>
      <p v-if="forwards.length === 0" class="ssh-field-hint">没有运行中的端口转发。</p>
    </div>
  </n-modal>
</template>

<script setup lang="ts">
import { NAlert, NButton, NInput, NInputNumber, NModal, NSelect, useMessage } from "naive-ui";
import { computed, reactive, ref, watch } from "vue";
import {
  fetchSshPortForwards,
  startSshPortForward,
  stopSshPortForward,
  type SshHost,
  type SshPortForward,
} from "@/api";
import { isTelnet } from "./sshTypes";

const props = defineProps<{
  show: boolean;
  hosts: SshHost[];
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
}>();

const message = useMessage();
const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };
const forwards = ref<SshPortForward[]>([]);
const draft = reactive<{
  hostId: string;
  localPort: number | null;
  remoteHost: string;
  remotePort: number | null;
}>({ hostId: "", localPort: null, remoteHost: "", remotePort: null });

const hostOptions = computed(() =>
  props.hosts.filter((host) => !isTelnet(host)).map((host) => ({ label: host.name, value: host.id })),
);

watch(() => props.show, (visible) => {
  if (!visible) return;
  if (!draft.hostId) {
    const firstSshHost = props.hosts.find((host) => !isTelnet(host));
    if (firstSshHost) draft.hostId = firstSshHost.id;
  }
  void refreshForwards();
});

async function refreshForwards() {
  try {
    forwards.value = (await fetchSshPortForwards()).forwards;
  } catch (error) {
    message.error(error instanceof Error ? error.message : "端口转发状态读取失败");
  }
}

async function startForward() {
  const remoteHost = draft.remoteHost.trim();
  if (!draft.hostId || !remoteHost || !draft.localPort || !draft.remotePort) {
    message.warning("请填写完整的转发参数");
    return;
  }
  try {
    await startSshPortForward({
      hostId: draft.hostId,
      localPort: draft.localPort,
      remoteHost,
      remotePort: draft.remotePort,
    });
    await new Promise((resolve) => window.setTimeout(resolve, 150));
    await refreshForwards();
  } catch (error) {
    message.error(error instanceof Error ? error.message : "端口转发启动失败");
  }
}

async function stopForward(id: string) {
  try {
    await stopSshPortForward(id);
    await refreshForwards();
  } catch (error) {
    message.error(error instanceof Error ? error.message : "端口转发停止失败");
  }
}
</script>

<style scoped>
.ssh-forward-form {
  margin-top: 14px;
  display: grid;
  grid-template-columns: 1fr 130px;
  gap: 10px;
}

.ssh-forward-form > :last-child {
  grid-column: 2;
}

.ssh-forward-list {
  margin-top: 16px;
  display: grid;
  gap: 7px;
}

.ssh-forward-row {
  padding: 9px 10px;
  display: flex;
  align-items: center;
  gap: 10px;
  border: 1px solid #2c3b46;
  border-radius: 6px;
  background: #121a20;
}

.ssh-forward-row > div {
  min-width: 0;
  flex: 1;
}

.ssh-forward-row strong,
.ssh-forward-row small {
  display: block;
}

.ssh-forward-row small {
  margin-top: 3px;
  color: #93a6b2;
}

.ssh-field-hint {
  margin: 7px 0 0;
  color: #93a6b2;
  font-size: 12px;
}

@media (max-width: 760px) {
  .ssh-forward-form {
    grid-template-columns: 1fr;
  }

  .ssh-forward-form > :last-child {
    grid-column: 1;
  }
}
</style>
