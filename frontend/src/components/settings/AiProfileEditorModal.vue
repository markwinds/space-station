<template>
  <n-modal
    :show="show"
    class="ai-editor-modal"
    :class="{ 'terminal-dialog': dark }"
    preset="card"
    :title="editingProfile ? '编辑 AI 模型配置' : '添加 AI 模型配置'"
    :mask-closable="!saving"
    @update:show="emit('update:show', $event)"
  >
    <div class="ai-editor">
      <div v-if="!editingProfile" class="ai-editor__presets">
        <span class="ai-editor__presets-label">快速模板：</span>
        <n-button
          v-for="preset in presets"
          :key="preset.key"
          size="tiny"
          secondary
          @click="applyPreset(preset)"
        >
          {{ preset.label }}
        </n-button>
      </div>

      <div class="ai-editor__grid">
        <div class="ai-editor__field">
          <label class="ai-editor__label">配置名称</label>
          <n-input v-model:value="form.name" placeholder="例如 DeepSeek / 本地 Ollama" />
        </div>

        <div class="ai-editor__field">
          <label class="ai-editor__label">协议类型</label>
          <n-select v-model:value="form.provider" :options="providerOptions" />
        </div>
      </div>

      <div class="ai-editor__field">
        <label class="ai-editor__label">API Base URL</label>
        <n-input
          v-model:value="form.baseUrl"
          placeholder="例如 https://api.openai.com/v1 或 http://127.0.0.1:11434/v1"
        />
        <span class="ai-editor__hint">OpenAI 兼容接口地址，后端会自动拼接 /chat/completions 与 /models</span>
      </div>

      <div class="ai-editor__field">
        <div class="ai-editor__label-row">
          <label class="ai-editor__label">模型名称</label>
          <n-button size="tiny" secondary :loading="testing" :disabled="!form.baseUrl.trim()" @click="handleTest">
            <template #icon><n-icon><FlashOutline /></n-icon></template>
            测试连接并拉取模型
          </n-button>
        </div>
        <n-auto-complete
          v-model:value="form.model"
          :options="modelAutoOptions"
          placeholder="例如 gpt-4o-mini / deepseek-chat / qwen2.5-coder:7b"
          :get-show="() => discoveredModels.length > 0"
          clearable
        />
        <div v-if="discoveredModels.length > 0" class="ai-editor__model-chips">
          <button
            v-for="modelId in discoveredModels.slice(0, 12)"
            :key="modelId"
            type="button"
            class="ai-editor__model-chip"
            :class="{ active: form.model === modelId }"
            @click="form.model = modelId"
          >
            {{ modelId }}
          </button>
          <span v-if="discoveredModels.length > 12" class="ai-editor__hint">
            共 {{ discoveredModels.length }} 个模型，可在输入框搜索
          </span>
        </div>
      </div>

      <div v-if="testResult" class="ai-editor__test-result" :class="testResult.ok ? 'is-ok' : 'is-err'">
        <n-icon size="16">
          <CheckmarkCircleOutline v-if="testResult.ok" />
          <AlertCircleOutline v-else />
        </n-icon>
        <span>
          {{ testResult.message }}
          <template v-if="testResult.latencyMs !== undefined"> · {{ testResult.latencyMs }} ms</template>
        </span>
      </div>

      <div class="ai-editor__field">
        <div class="ai-editor__label-row">
          <label class="ai-editor__label">API Key</label>
          <n-checkbox v-if="editingProfile?.hasApiKey" v-model:checked="form.clearApiKey" size="small">
            清除已保存密钥
          </n-checkbox>
        </div>
        <n-input
          v-model:value="form.apiKey"
          type="password"
          show-password-on="click"
          :disabled="form.clearApiKey"
          :placeholder="editingProfile?.hasApiKey ? '留空保持已保存的加密 API Key 不变' : '本地 Ollama 可留空；云端接口填写 sk-...'"
        />
        <span class="ai-editor__hint">密钥仅在服务端使用 AES-256-GCM 加密存储，不会下发给浏览器</span>
      </div>

      <div class="ai-editor__field">
        <label class="ai-editor__label">网络代理（可选）</label>
        <n-input
          v-model:value="form.proxy"
          clearable
          placeholder="例如 http://127.0.0.1:7890 或 socks5h://127.0.0.1:1080"
        />
      </div>

      <div class="ai-editor__switches">
        <n-checkbox v-model:checked="form.isDefault">设为默认模型</n-checkbox>
        <n-checkbox v-model:checked="form.verifyTls">校验 HTTPS 证书</n-checkbox>
        <button type="button" class="ai-editor__advanced-toggle" @click="showAdvanced = !showAdvanced">
          {{ showAdvanced ? "收起高级参数" : "高级参数" }}
        </button>
      </div>

      <div v-if="showAdvanced" class="ai-editor__grid ai-editor__grid--3">
        <div class="ai-editor__field">
          <label class="ai-editor__label">Temperature</label>
          <n-input-number v-model:value="form.temperature" :min="0" :max="2" :step="0.1" size="small" />
        </div>
        <div class="ai-editor__field">
          <label class="ai-editor__label">Max Tokens</label>
          <n-input-number v-model:value="form.maxTokens" :min="64" :max="32768" :step="256" size="small" />
        </div>
        <div class="ai-editor__field">
          <label class="ai-editor__label">超时（秒）</label>
          <n-input-number v-model:value="form.timeoutSeconds" :min="5" :max="600" :step="10" size="small" />
        </div>
      </div>

      <div v-if="saveError" class="ai-editor__test-result is-err">
        <n-icon size="16"><AlertCircleOutline /></n-icon>
        <span>{{ saveError }}</span>
      </div>
    </div>

    <template #footer>
      <div class="ai-editor__footer">
        <n-button secondary :disabled="saving" @click="emit('update:show', false)">取消</n-button>
        <n-button type="primary" :loading="saving" @click="handleSave">保存配置</n-button>
      </div>
    </template>
  </n-modal>
</template>

<script setup lang="ts">
import { AlertCircleOutline, CheckmarkCircleOutline, FlashOutline } from "@vicons/ionicons5";
import {
  NAutoComplete,
  NButton,
  NCheckbox,
  NIcon,
  NInput,
  NInputNumber,
  NModal,
  NSelect,
  useMessage,
} from "naive-ui";
import { computed, reactive, ref, watch } from "vue";
import {
  saveAiProfile,
  testAiProfile,
  type AiProfile,
  type TestAiProfileResponse,
} from "@/api";

interface AiPreset {
  key: string;
  label: string;
  name: string;
  baseUrl: string;
  model: string;
  verifyTls?: boolean;
}

const presets: AiPreset[] = [
  { key: "openai", label: "OpenAI", name: "OpenAI", baseUrl: "https://api.openai.com/v1", model: "gpt-4o-mini" },
  { key: "deepseek", label: "DeepSeek", name: "DeepSeek", baseUrl: "https://api.deepseek.com/v1", model: "deepseek-chat" },
  { key: "qwen", label: "通义千问", name: "通义千问", baseUrl: "https://dashscope.aliyuncs.com/compatible-mode/v1", model: "qwen-plus" },
  { key: "ollama", label: "本地 Ollama", name: "本地 Ollama", baseUrl: "http://127.0.0.1:11434/v1", model: "qwen2.5-coder:7b" },
];

const providerOptions = [{ label: "OpenAI 兼容接口", value: "openai-compatible" }];

const props = defineProps<{
  show: boolean;
  editingProfile?: AiProfile | null;
  dark?: boolean;
}>();

const emit = defineEmits<{
  "update:show": [show: boolean];
  saved: [payload: { profile: AiProfile; profiles: AiProfile[] }];
}>();

const message = useMessage();
const saving = ref(false);
const testing = ref(false);
const showAdvanced = ref(false);
const saveError = ref("");
const testResult = ref<TestAiProfileResponse | null>(null);
const discoveredModels = ref<string[]>([]);

const form = reactive({
  name: "",
  provider: "openai-compatible" as "openai-compatible",
  baseUrl: "",
  model: "",
  apiKey: "",
  clearApiKey: false,
  proxy: "",
  verifyTls: true,
  temperature: 0.2,
  maxTokens: 2048,
  timeoutSeconds: 90,
  isDefault: false,
});

const modelAutoOptions = computed(() => {
  const query = form.model.trim().toLowerCase();
  return discoveredModels.value
    .filter((id) => !query || id.toLowerCase().includes(query))
    .slice(0, 40)
    .map((id) => ({ label: id, value: id }));
});

function resetForm() {
  const p = props.editingProfile;
  form.name = p?.name ?? "";
  form.provider = p?.provider ?? "openai-compatible";
  form.baseUrl = p?.baseUrl ?? "";
  form.model = p?.model ?? "";
  form.apiKey = "";
  form.clearApiKey = false;
  form.proxy = p?.proxy ?? "";
  form.verifyTls = p?.verifyTls ?? true;
  form.temperature = p?.temperature ?? 0.2;
  form.maxTokens = p?.maxTokens ?? 2048;
  form.timeoutSeconds = p?.timeoutSeconds ?? 90;
  form.isDefault = p?.isDefault ?? false;
  showAdvanced.value = false;
  saveError.value = "";
  testResult.value = null;
  discoveredModels.value = [];
}

watch(
  () => [props.show, props.editingProfile] as const,
  ([visible]) => {
    if (visible) resetForm();
  },
  { immediate: true },
);

function applyPreset(preset: AiPreset) {
  form.name = preset.name;
  form.baseUrl = preset.baseUrl;
  form.model = preset.model;
  form.verifyTls = preset.verifyTls ?? true;
  testResult.value = null;
  saveError.value = "";
}

async function handleTest() {
  if (!form.baseUrl.trim()) {
    saveError.value = "请先填写 API Base URL";
    return;
  }
  testing.value = true;
  saveError.value = "";
  testResult.value = null;
  try {
    const res = await testAiProfile({
      id: props.editingProfile?.id,
      baseUrl: form.baseUrl.trim(),
      model: form.model.trim(),
      apiKey: form.apiKey.trim() || undefined,
      clearApiKey: form.clearApiKey,
      proxy: form.proxy.trim(),
      verifyTls: form.verifyTls,
      timeoutSeconds: form.timeoutSeconds,
    });
    testResult.value = res;
    if (Array.isArray(res.models) && res.models.length > 0) {
      discoveredModels.value = res.models;
      if (!form.model.trim()) {
        form.model = res.models[0];
      }
    }
  } catch (error) {
    const msg = error instanceof Error ? error.message : "连接测试失败";
    testResult.value = { ok: false, message: msg, models: [] };
  } finally {
    testing.value = false;
  }
}

async function handleSave() {
  saveError.value = "";
  const baseUrl = form.baseUrl.trim();
  const model = form.model.trim();
  if (!baseUrl.startsWith("http://") && !baseUrl.startsWith("https://")) {
    saveError.value = "API Base URL 必须以 http:// 或 https:// 开头";
    return;
  }
  if (!model) {
    saveError.value = "请填写模型名称";
    return;
  }
  saving.value = true;
  try {
    const saved = await saveAiProfile({
      id: props.editingProfile?.id,
      name: form.name.trim() || model,
      provider: form.provider,
      baseUrl,
      model,
      apiKey: form.apiKey.trim() || undefined,
      clearApiKey: form.clearApiKey,
      proxy: form.proxy.trim(),
      verifyTls: form.verifyTls,
      temperature: form.temperature,
      maxTokens: form.maxTokens,
      timeoutSeconds: form.timeoutSeconds,
      isDefault: form.isDefault,
    });
    message.success(props.editingProfile ? "AI 模型配置已更新" : "AI 模型配置已保存");
    emit("saved", saved);
    emit("update:show", false);
  } catch (error: unknown) {
    const axiosMsg = (error as { response?: { data?: { message?: string } } })?.response?.data?.message;
    saveError.value = axiosMsg || (error instanceof Error ? error.message : "保存失败");
  } finally {
    saving.value = false;
  }
}
</script>

<style scoped>
:global(.ai-editor-modal) {
  width: min(560px, calc(100vw - 24px));
  max-height: min(92dvh, 840px);
  display: flex;
  flex-direction: column;
}
:global(.ai-editor-modal > .n-card-header),
:global(.ai-editor-modal > .n-card__footer) {
  flex: 0 0 auto;
}
:global(.ai-editor-modal > .n-card__content) {
  flex: 1 1 auto;
  min-height: 0;
  overflow-y: auto;
  overscroll-behavior: contain;
}
.ai-editor {
  display: flex;
  flex-direction: column;
  gap: 12px;
}
.ai-editor__presets {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px;
}
.ai-editor__presets-label {
  font-size: 12px;
  opacity: 0.78;
}
.ai-editor__grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 10px;
}
.ai-editor__grid--3 {
  grid-template-columns: repeat(3, minmax(0, 1fr));
}
.ai-editor__field {
  display: flex;
  flex-direction: column;
  gap: 5px;
}
.ai-editor__label-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}
.ai-editor__label {
  font-size: 12px;
  font-weight: 600;
}
.ai-editor__hint {
  font-size: 11px;
  opacity: 0.7;
  line-height: 1.4;
}
.ai-editor__model-chips {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 5px;
  margin-top: 2px;
}
.ai-editor__model-chip {
  padding: 2px 8px;
  border-radius: 999px;
  border: 1px solid rgba(128, 148, 160, 0.35);
  background: rgba(128, 148, 160, 0.12);
  color: inherit;
  font-size: 11px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  cursor: pointer;
}
.ai-editor__model-chip:hover {
  border-color: #2f857e;
}
.ai-editor__model-chip.active {
  background: #2f857e;
  border-color: #2f857e;
  color: #ffffff;
}
.ai-editor__test-result {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 8px 10px;
  border-radius: 8px;
  font-size: 12px;
  line-height: 1.45;
}
.ai-editor__test-result.is-ok {
  background: rgba(24, 160, 88, 0.14);
  border: 1px solid rgba(24, 160, 88, 0.35);
  color: #16794b;
}
.ai-editor__test-result.is-err {
  background: rgba(208, 48, 80, 0.12);
  border: 1px solid rgba(208, 48, 80, 0.35);
  color: #c81e3a;
}
:global(.terminal-dialog) .ai-editor__test-result.is-ok {
  background: rgba(45, 180, 120, 0.16);
  border-color: rgba(82, 211, 152, 0.42);
  color: #7ee2b8;
}
:global(.terminal-dialog) .ai-editor__test-result.is-err {
  background: rgba(224, 93, 111, 0.16);
  border-color: rgba(244, 129, 145, 0.44);
  color: #ffb3be;
}
.ai-editor__switches {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 14px;
}
.ai-editor__advanced-toggle {
  margin-left: auto;
  padding: 2px 4px;
  border: 0;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
}
:global(.terminal-dialog) .ai-editor__advanced-toggle {
  color: #82d4ce;
}
.ai-editor__advanced-toggle:hover {
  text-decoration: underline;
}
.ai-editor__footer {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}
@media (max-width: 760px) {
  .ai-editor__model-chip {
    min-height: 32px;
    padding: 5px 11px;
    font-size: 12px;
  }
}
@media (max-width: 560px) {
  .ai-editor__grid,
  .ai-editor__grid--3 {
    grid-template-columns: 1fr;
  }
}
</style>
