<template>
  <n-modal
    :show="show"
    preset="card"
    title="确认主机身份"
    class="terminal-dialog"
    :style="dialogStyle"
    @update:show="(visible) => { if (!visible && request) emit('answer', false); }"
  >
    <n-alert type="warning" :show-icon="true">
      这是第一次连接该主机。请核对服务器上的主机密钥指纹后再信任。
    </n-alert>
    <dl class="ssh-fingerprint">
      <dt>主机</dt>
      <dd>{{ request?.host }}:{{ request?.port }}</dd>
      <dt>SHA256</dt>
      <dd>{{ request?.fingerprint }}</dd>
    </dl>
    <template #footer>
      <div class="ssh-dialog-actions">
        <n-button @click="emit('answer', false)">拒绝</n-button>
        <n-button type="warning" @click="emit('answer', true)">信任并连接</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { NAlert, NButton, NModal } from "naive-ui";
import type { FingerprintRequest } from "./sshTypes";

defineProps<{
  show: boolean;
  request: FingerprintRequest | null;
}>();

const emit = defineEmits<{
  answer: [trusted: boolean];
}>();

const dialogStyle = { width: "var(--terminal-dialog-width, min(560px, calc(100vw - 32px)))" };
</script>

<style scoped>
.ssh-fingerprint {
  display: grid;
  grid-template-columns: 70px minmax(0, 1fr);
  gap: 10px;
  margin: 18px 0 0;
}

.ssh-fingerprint dt {
  color: #93a6b2;
}

.ssh-fingerprint dd {
  margin: 0;
  overflow-wrap: anywhere;
  color: #e6eff3;
  font-family: monospace;
}

.ssh-dialog-actions {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 10px;
}
</style>
