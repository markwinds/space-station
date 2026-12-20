<template>
  <section class="rt-card ai-profiles-card">
    <header class="rt-card-head">
      <div class="rt-card-title-group">
        <n-icon size="17" class="rt-card-icon"><SparklesOutline /></n-icon>
        <h3>终端 AI 助手模型</h3>
      </div>
      <div class="rt-head-actions">
        <span class="rt-pill rt-pill-success">实时生效</span>
        <n-button size="tiny" type="primary" secondary @click="openCreate">
          <template #icon><n-icon><AddOutline /></n-icon></template>
          添加模型
        </n-button>
      </div>
    </header>

    <div v-if="loading" class="ai-profiles__empty">
      <n-spin size="small" />
      <span>正在读取 AI 模型配置…</span>
    </div>

    <div v-else-if="profiles.length === 0" class="ai-profiles__empty">
      <p>尚未配置 AI 模型。支持 OpenAI、DeepSeek、通义千问及本地 Ollama 等 OpenAI 兼容接口，配置后即可在远程终端和串口终端中使用 AI 助手。</p>
      <n-button size="small" type="primary" @click="openCreate">
        <template #icon><n-icon><AddOutline /></n-icon></template>
        立即添加第一个模型
      </n-button>
    </div>

    <div v-else class="ai-profiles__list">
      <div v-for="profile in profiles" :key="profile.id" class="ai-profile-row">
        <div class="ai-profile-row__main">
          <div class="ai-profile-row__title">
            <strong>{{ profile.name }}</strong>
            <span v-if="profile.isDefault" class="ai-badge ai-badge--default">默认</span>
            <span class="ai-badge ai-badge--model">{{ profile.model }}</span>
            <span v-if="profile.hasApiKey" class="ai-badge ai-badge--key">已存密钥</span>
            <span v-else class="ai-badge ai-badge--muted">无密钥</span>
            <span v-if="profile.proxy" class="ai-badge ai-badge--muted">代理</span>
          </div>
          <div class="ai-profile-row__url">{{ profile.baseUrl }}</div>
        </div>
        <div class="ai-profile-row__actions">
          <n-button
            v-if="!profile.isDefault"
            size="tiny"
            quaternary
            @click="setAsDefault(profile)"
          >
            设为默认
          </n-button>
          <n-button
            size="tiny"
            secondary
            :loading="testingId === profile.id"
            @click="quickTest(profile)"
          >
            测试
          </n-button>
          <n-button size="tiny" secondary @click="openEdit(profile)">编辑</n-button>
          <n-popconfirm @positive-click="handleDelete(profile.id)">
            <template #trigger>
              <n-button size="tiny" quaternary type="error">删除</n-button>
            </template>
            确认删除模型配置「{{ profile.name }}」？
          </n-popconfirm>
        </div>
      </div>
    </div>

    <p class="rt-footnote">
      所有 AI 请求均由 Space Station 后端流式代理发送，API Key 使用本地加密库保存，不会暴露到浏览器。
    </p>

    <ai-profile-editor-modal
      v-model:show="editorOpen"
      :editing-profile="editingProfile"
      @saved="handleSaved"
    />
  </section>
</template>

<script setup lang="ts">
import { AddOutline, SparklesOutline } from "@vicons/ionicons5";
import { NButton, NIcon, NPopconfirm, NSpin, useMessage } from "naive-ui";
import { onMounted, ref } from "vue";
import {
  deleteAiProfile,
  fetchAiProfiles,
  saveAiProfile,
  testAiProfile,
  type AiProfile,
} from "@/api";
import AiProfileEditorModal from "./AiProfileEditorModal.vue";

const message = useMessage();
const profiles = ref<AiProfile[]>([]);
const loading = ref(true);
const testingId = ref("");
const editorOpen = ref(false);
const editingProfile = ref<AiProfile | null>(null);

async function loadProfiles() {
  loading.value = true;
  try {
    profiles.value = await fetchAiProfiles();
  } catch (error) {
    message.error(error instanceof Error ? error.message : "读取 AI 配置失败");
  } finally {
    loading.value = false;
  }
}

function openCreate() {
  editingProfile.value = null;
  editorOpen.value = true;
}

function openEdit(profile: AiProfile) {
  editingProfile.value = profile;
  editorOpen.value = true;
}

function handleSaved(payload: { profile: AiProfile; profiles: AiProfile[] }) {
  profiles.value = payload.profiles;
}

async function setAsDefault(profile: AiProfile) {
  try {
    const res = await saveAiProfile({
      id: profile.id,
      name: profile.name,
      provider: profile.provider,
      baseUrl: profile.baseUrl,
      model: profile.model,
      proxy: profile.proxy,
      verifyTls: profile.verifyTls,
      temperature: profile.temperature,
      maxTokens: profile.maxTokens,
      timeoutSeconds: profile.timeoutSeconds,
      isDefault: true,
    });
    profiles.value = res.profiles;
    message.success(`已将「${profile.name}」设为默认模型`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "设置默认模型失败");
  }
}

async function quickTest(profile: AiProfile) {
  testingId.value = profile.id;
  try {
    const res = await testAiProfile({
      id: profile.id,
      baseUrl: profile.baseUrl,
      model: profile.model,
      proxy: profile.proxy,
      verifyTls: profile.verifyTls,
      timeoutSeconds: profile.timeoutSeconds,
    });
    if (res.ok) {
      const latency = res.latencyMs !== undefined ? `（${res.latencyMs} ms）` : "";
      message.success(`${profile.name}：${res.message}${latency}`);
    } else {
      message.error(`${profile.name}：${res.message}`);
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "连接测试失败");
  } finally {
    testingId.value = "";
  }
}

async function handleDelete(id: string) {
  try {
    profiles.value = await deleteAiProfile(id);
    message.success("已删除 AI 模型配置");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "删除失败");
  }
}

onMounted(() => {
  void loadProfiles();
});
</script>

<style scoped>
.ai-profiles-card {
  display: flex;
  flex-direction: column;
  gap: 14px;
  padding: 18px 20px;
  border-radius: 12px;
  background: rgba(255, 255, 255, 0.96);
  border: 1px solid rgba(48, 67, 86, 0.14);
  box-shadow: 0 1px 3px rgba(15, 23, 42, 0.04);
}
.rt-card-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}
.rt-card-title-group {
  display: flex;
  align-items: center;
  gap: 8px;
}
.rt-card-title-group h3 {
  margin: 0;
  font-size: 15px;
  font-weight: 700;
  color: #182734;
}
.rt-card-icon {
  color: #2563eb;
  flex: 0 0 auto;
}
.rt-head-actions {
  display: flex;
  align-items: center;
  gap: 8px;
}
.rt-pill {
  display: inline-flex;
  align-items: center;
  padding: 2px 8px;
  border-radius: 999px;
  font-size: 11px;
  font-weight: 500;
}
.rt-pill-success {
  background: rgba(24, 160, 88, 0.12);
  color: #16794b;
}
.rt-footnote {
  margin: 0;
  font-size: 12px;
  color: #64748b;
  line-height: 1.5;
}
.ai-profiles__empty {
  display: flex;
  flex-direction: column;
  align-items: flex-start;
  gap: 10px;
  padding: 12px 14px;
  border-radius: 10px;
  background: rgba(148, 163, 184, 0.08);
  border: 1px dashed rgba(148, 163, 184, 0.32);
  font-size: 13px;
  color: #5b6b79;
}
.ai-profiles__empty p {
  margin: 0;
  line-height: 1.55;
}
.ai-profiles__list {
  display: flex;
  flex-direction: column;
  gap: 8px;
}
.ai-profile-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  padding: 10px 12px;
  border-radius: 10px;
  border: 1px solid rgba(15, 23, 42, 0.08);
  background: rgba(248, 250, 252, 0.8);
}
.ai-profile-row__main {
  min-width: 0;
  flex: 1 1 auto;
}
.ai-profile-row__title {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px;
  font-size: 13px;
  color: #1f2d3a;
}
.ai-profile-row__url {
  margin-top: 3px;
  font-size: 12px;
  color: #64748b;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.ai-profile-row__actions {
  display: flex;
  flex: 0 0 auto;
  align-items: center;
  gap: 4px;
}
.ai-badge {
  display: inline-flex;
  align-items: center;
  padding: 1px 7px;
  border-radius: 999px;
  font-size: 11px;
  font-weight: 500;
}
.ai-badge--default {
  background: rgba(24, 160, 88, 0.14);
  color: #16794b;
}
.ai-badge--model {
  background: rgba(37, 99, 235, 0.1);
  color: #1d4ed8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.ai-badge--key {
  background: rgba(15, 118, 110, 0.12);
  color: #0f766e;
}
.ai-badge--muted {
  background: rgba(100, 116, 139, 0.12);
  color: #475569;
}
@media (max-width: 640px) {
  .ai-profiles-card {
    padding: 14px;
  }
  .ai-profile-row {
    flex-direction: column;
    align-items: stretch;
  }
  .ai-profile-row__actions {
    justify-content: flex-end;
  }
}
</style>
