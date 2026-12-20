<template>
  <div class="nd-kv-wrap">
    <div class="nd-kv-toolbar">
      <span class="nd-kv-hint">{{ hint }}</span>
      <div class="nd-kv-toolbar-actions">
        <button
          v-if="allowBulkEdit"
          type="button"
          class="nd-text-btn"
          @click="toggleBulkMode"
        >
          {{ bulkMode ? "切换表格编辑" : "批量文本编辑" }}
        </button>
        <button
          v-if="!bulkMode && modelValue.length > 0"
          type="button"
          class="nd-text-btn nd-text-btn--danger"
          @click="clearAll"
        >
          清空
        </button>
      </div>
    </div>

    <!-- Bulk Text Editor -->
    <div v-if="bulkMode" class="nd-kv-bulk">
      <textarea
        v-model="bulkText"
        class="nd-kv-bulk-textarea"
        :placeholder="bulkPlaceholder"
        spellcheck="false"
      />
      <div class="nd-kv-bulk-footer">
        <span class="nd-kv-bulk-tip">每行一项，格式：Key{{ bulkSeparator }}Value；以 // 开头的行将设为禁用</span>
        <button type="button" class="nd-mini-primary" @click="applyBulkText">应用到表格</button>
      </div>
    </div>

    <!-- Interactive Table Editor -->
    <div v-else class="nd-kv-table-scroll">
      <table class="nd-kv-table">
        <thead>
          <tr>
            <th class="col-check">
              <input
                type="checkbox"
                :checked="allEnabled"
                :disabled="modelValue.length === 0"
                title="全部启用/禁用"
                @change="toggleAll"
              />
            </th>
            <th class="col-key">{{ keyLabel }}</th>
            <th class="col-val">{{ valueLabel }}</th>
            <th v-if="showDescription" class="col-desc">说明</th>
            <th class="col-act" />
          </tr>
        </thead>
        <tbody>
          <tr
            v-for="(row, idx) in displayRows"
            :key="row.id"
            :class="{ 'is-disabled': !row.enabled && idx < modelValue.length, 'is-ghost': idx === modelValue.length }"
          >
            <td class="col-check">
              <input
                v-if="idx < modelValue.length"
                type="checkbox"
                :checked="row.enabled"
                @change="updateRow(idx, { enabled: ($event.target as HTMLInputElement).checked })"
              />
            </td>
            <td class="col-key">
              <input
                type="text"
                class="nd-kv-input"
                :value="row.key"
                :placeholder="keyPlaceholder"
                :list="suggestions && suggestions.length > 0 ? datalistId : undefined"
                spellcheck="false"
                @input="handleCellInput(idx, 'key', ($event.target as HTMLInputElement).value)"
              />
            </td>
            <td class="col-val">
              <input
                type="text"
                class="nd-kv-input"
                :value="row.value"
                :placeholder="valuePlaceholder"
                spellcheck="false"
                @input="handleCellInput(idx, 'value', ($event.target as HTMLInputElement).value)"
              />
            </td>
            <td v-if="showDescription" class="col-desc">
              <input
                type="text"
                class="nd-kv-input nd-kv-input--muted"
                :value="row.description || ''"
                placeholder="可选备注"
                @input="handleCellInput(idx, 'description', ($event.target as HTMLInputElement).value)"
              />
            </td>
            <td class="col-act">
              <button
                v-if="idx < modelValue.length"
                type="button"
                class="nd-row-del-btn"
                title="删除此行"
                aria-label="删除此行"
                @click="removeRow(idx)"
              >
                ×
              </button>
            </td>
          </tr>
        </tbody>
      </table>
      <datalist v-if="suggestions && suggestions.length > 0" :id="datalistId">
        <option v-for="item in suggestions" :key="item" :value="item" />
      </datalist>
    </div>
  </div>
</template>

<script setup lang="ts">
import { useDialog } from "naive-ui";
import { computed, ref } from "vue";
import { createEmptyKeyValue, nextRowId, type NetDebugKeyValue } from "./types";

const props = withDefaults(
  defineProps<{
    modelValue: NetDebugKeyValue[];
    keyLabel?: string;
    valueLabel?: string;
    keyPlaceholder?: string;
    valuePlaceholder?: string;
    hint?: string;
    showDescription?: boolean;
    allowBulkEdit?: boolean;
    bulkSeparator?: string;
    suggestions?: string[];
  }>(),
  {
    keyLabel: "Key",
    valueLabel: "Value",
    keyPlaceholder: "参数名",
    valuePlaceholder: "参数值，支持 {{变量}}",
    hint: "",
    showDescription: true,
    allowBulkEdit: true,
    bulkSeparator: ": ",
    suggestions: () => [],
  },
);

const emit = defineEmits<{
  (e: "update:modelValue", value: NetDebugKeyValue[]): void;
}>();

const dialog = useDialog();
const datalistId = `nd-dl-${Math.random().toString(36).slice(2, 9)}`;
const bulkMode = ref(false);
const bulkText = ref("");
const ghostRow = ref<NetDebugKeyValue>(createEmptyKeyValue());

const displayRows = computed(() => [...props.modelValue, ghostRow.value]);

const allEnabled = computed(
  () => props.modelValue.length > 0 && props.modelValue.every((r) => r.enabled),
);

const bulkPlaceholder = computed(
  () => `Content-Type${props.bulkSeparator}application/json\n// X-Debug${props.bulkSeparator}1`,
);

function updateRow(idx: number, patch: Partial<NetDebugKeyValue>) {
  const next = props.modelValue.map((item, i) => (i === idx ? { ...item, ...patch } : item));
  emit("update:modelValue", next);
}

function handleCellInput(idx: number, field: "key" | "value" | "description", val: string) {
  if (idx === props.modelValue.length) {
    if (!val) return;
    const created: NetDebugKeyValue = {
      ...ghostRow.value,
      enabled: true,
      [field]: val,
    };
    ghostRow.value = createEmptyKeyValue();
    emit("update:modelValue", [...props.modelValue, created]);
    return;
  }
  updateRow(idx, { [field]: val });
}

function removeRow(idx: number) {
  const next = props.modelValue.filter((_, i) => i !== idx);
  emit("update:modelValue", next);
}

function toggleAll(event: Event) {
  const checked = (event.target as HTMLInputElement).checked;
  emit(
    "update:modelValue",
    props.modelValue.map((item) => ({ ...item, enabled: checked })),
  );
}

function clearAll() {
  const hasContent = props.modelValue.some(
    (r) => r.key.trim() || r.value.trim() || (r.description || "").trim(),
  );
  if (!hasContent) {
    emit("update:modelValue", []);
    return;
  }
  dialog.warning({
    title: "清空参数表",
    content: `确定要清空当前 ${props.modelValue.length} 行内容吗？`,
    positiveText: "确认清空",
    negativeText: "取消",
    onPositiveClick: () => {
      emit("update:modelValue", []);
    },
  });
}

function toggleBulkMode() {
  if (!bulkMode.value) {
    bulkText.value = props.modelValue
      .map((r) => `${r.enabled ? "" : "// "}${r.key}${props.bulkSeparator}${r.value}`)
      .join("\n");
    bulkMode.value = true;
  } else {
    applyBulkText();
  }
}

function applyBulkText() {
  const sepChar = props.bulkSeparator.trim()[0] || ":";
  const rows: NetDebugKeyValue[] = [];
  for (const rawLine of bulkText.value.split(/\r?\n/)) {
    const trimmed = rawLine.trim();
    if (!trimmed) continue;
    let enabled = true;
    let line = trimmed;
    if (line.startsWith("//")) {
      enabled = false;
      line = line.slice(2).trim();
    }
    const idx = line.indexOf(sepChar);
    if (idx >= 0) {
      rows.push({
        id: nextRowId(),
        key: line.slice(0, idx).trim(),
        value: line.slice(idx + 1).trim(),
        enabled,
        description: "",
      });
    } else if (line) {
      rows.push({
        id: nextRowId(),
        key: line,
        value: "",
        enabled,
        description: "",
      });
    }
  }
  emit("update:modelValue", rows);
  bulkMode.value = false;
}
</script>

<style scoped>
.nd-kv-wrap {
  display: flex;
  flex-direction: column;
  height: 100%;
  min-height: 0;
}

.nd-kv-toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 0 2px 8px;
  flex-shrink: 0;
}

.nd-kv-hint {
  font-size: 12px;
  color: #64748b;
}

.nd-kv-toolbar-actions {
  display: flex;
  align-items: center;
  gap: 10px;
}

.nd-text-btn {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  cursor: pointer;
  padding: 2px 6px;
  border-radius: 4px;
}

.nd-text-btn:hover {
  background: rgba(37, 99, 235, 0.08);
}

.nd-text-btn--danger {
  color: #dc2626;
}

.nd-text-btn--danger:hover {
  background: rgba(220, 38, 38, 0.08);
}

.nd-kv-table-scroll {
  flex: 1;
  min-height: 0;
  overflow: auto;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 6px;
  background: #ffffff;
}

.nd-kv-table {
  width: 100%;
  border-collapse: collapse;
  table-layout: fixed;
  font-size: 13px;
}

.nd-kv-table th {
  position: sticky;
  top: 0;
  z-index: 1;
  background: #f8fafc;
  color: #475569;
  font-weight: 600;
  font-size: 12px;
  text-align: left;
  padding: 6px 8px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.nd-kv-table td {
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
  padding: 0;
  vertical-align: middle;
}

.nd-kv-table tr.is-disabled td {
  opacity: 0.5;
}

.nd-kv-table tr.is-ghost {
  background: #fafcfd;
}

.nd-kv-table tr:hover td {
  background: rgba(37, 99, 235, 0.025);
}

.col-check {
  width: 34px;
  text-align: center !important;
}

.col-check input {
  cursor: pointer;
  accent-color: #2563eb;
}

.col-key {
  width: 32%;
  border-right: 1px solid rgba(48, 67, 86, 0.08);
}

.col-val {
  width: 42%;
  border-right: 1px solid rgba(48, 67, 86, 0.08);
}

.col-desc {
  width: 20%;
}

.col-act {
  width: 32px;
  text-align: center;
}

.nd-kv-input {
  width: 100%;
  border: none;
  outline: none;
  background: transparent;
  padding: 7px 8px;
  font-size: 13px;
  color: #1e293b;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
}

.nd-kv-input:focus {
  background: rgba(37, 99, 235, 0.04);
}

.nd-kv-input--muted {
  font-family: inherit;
  color: #64748b;
}

.nd-row-del-btn {
  width: 24px;
  height: 24px;
  border: none;
  background: transparent;
  color: #94a3b8;
  font-size: 16px;
  line-height: 1;
  border-radius: 4px;
  cursor: pointer;
}

.nd-row-del-btn:hover {
  color: #dc2626;
  background: rgba(220, 38, 38, 0.08);
}

.nd-kv-bulk {
  flex: 1;
  display: flex;
  flex-direction: column;
  gap: 8px;
  min-height: 0;
}

.nd-kv-bulk-textarea {
  flex: 1;
  min-height: 140px;
  width: 100%;
  resize: none;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  padding: 10px 12px;
  font-size: 13px;
  line-height: 1.5;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  color: #1e293b;
  outline: none;
}

.nd-kv-bulk-textarea:focus {
  border-color: #2563eb;
}

.nd-kv-bulk-footer {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.nd-kv-bulk-tip {
  font-size: 12px;
  color: #64748b;
}

.nd-mini-primary {
  border: none;
  background: #2563eb;
  color: #ffffff;
  font-size: 12px;
  font-weight: 500;
  padding: 5px 12px;
  border-radius: 6px;
  cursor: pointer;
}

.nd-mini-primary:hover {
  background: #1d4ed8;
}

@media (max-width: 640px) {
  .nd-kv-toolbar {
    flex-wrap: wrap;
    gap: 6px;
  }

  .nd-kv-table-scroll {
    -webkit-overflow-scrolling: touch;
  }

  .nd-kv-table {
    table-layout: auto;
    min-width: 440px;
  }

  .col-key {
    min-width: 130px;
  }

  .col-val {
    min-width: 160px;
  }

  .col-desc {
    min-width: 110px;
  }

  .col-act {
    width: 38px;
  }

  .nd-row-del-btn {
    width: 32px;
    height: 32px;
  }

  .nd-kv-bulk-footer {
    flex-wrap: wrap;
  }
}
</style>
