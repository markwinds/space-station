<template>
  <div class="ir-page">
    <!-- Device status strip -->
    <div class="ir-card ir-status-bar">
      <div class="ir-status-left">
        <div class="ir-device-pills">
          <div
            v-for="dev in devices"
            :key="dev.deviceId"
            class="ir-device-pill"
            :class="{ online: dev.online, active: selectedDeviceId === dev.deviceId }"
            @click="selectedDeviceId = dev.deviceId"
          >
            <span class="dot" />
            <span class="name">{{ dev.name || dev.mac || dev.deviceId }}</span>
            <span v-if="dev.rssi" class="meta">{{ dev.rssi }} dBm</span>
            <span v-if="dev.learnMode" class="learn-tag">学习中</span>
            <button
              class="rename-btn"
              title="修改设备别名"
              @click.stop="openRenameDevice(dev)"
            >
              ✎
            </button>
          </div>
          <div v-if="devices.length === 0" class="ir-device-pill offline">
            <span class="dot" />
            <span>暂无在线 ESP32 红外设备</span>
          </div>
        </div>
      </div>
      <div class="ir-status-actions">
        <n-button v-if="devices.length >= 2" size="small" secondary @click="showSortModal = true">
          排序
        </n-button>
        <n-button size="small" secondary :disabled="devices.length === 0" :loading="sending" @click="handleTestLed">
          闪灯测试
        </n-button>
        <n-button
          size="small"
          :type="activeDevice?.learnMode ? 'warning' : 'default'"
          secondary
          :disabled="!activeDevice"
          @click="handleToggleLearn"
        >
          {{ activeDevice?.learnMode ? "关闭学习模式" : "红外学习/抓包" }}
        </n-button>
      </div>
    </div>

    <!-- Remote switcher -->
    <div class="ir-remote-tabs">
      <button
        v-for="rem in visibleRemotes"
        :key="rem.id"
        class="ir-tab"
        :class="{ active: rem.id === activeRemote?.id }"
        @click="activeRemoteId = rem.id"
      >
        <span>{{ rem.name }}</span>
        <span class="tab-proto">{{ rem.protocol.toUpperCase() }}</span>
      </button>
      <button class="ir-tab add-tab" @click="showCreateModal = true">+ 新增遥控器</button>
    </div>

    <!-- AC Remote Panel -->
    <div v-if="activeRemote && activeRemote.kind === 'ac'" class="ir-card ir-ac-panel">
      <div class="ac-header">
        <div>
          <div class="ac-title">{{ activeRemote.name }}</div>
          <div class="ac-subtitle">
            协议：{{ activeRemote.protocol.toUpperCase() }}
            <span v-if="activeRemote.protocol === 'gree'"> · 型号 {{ acState.model.toUpperCase() }}</span>
          </div>
        </div>
        <div class="ac-header-actions">
          <n-select
            v-if="activeRemote.protocol === 'gree'"
            :value="acState.model"
            :options="greeModelOptions"
            size="small"
            style="width: 112px"
            @update:value="(v: string) => sendAcPatch({ model: v })"
          />
          <n-popconfirm @positive-click="handleDeleteRemote(activeRemote.id)">
            <template #trigger>
              <n-button size="small" quaternary type="error">删除</n-button>
            </template>
            确认删除「{{ activeRemote.name }}」？
          </n-popconfirm>
        </div>
      </div>

      <!-- Digital Display -->
      <div class="ac-screen" :class="{ off: !acState.power, heat: acState.power && acState.mode === 'heat', cool: acState.power && acState.mode === 'cool' }">
        <div class="ac-screen-top">
          <span class="ac-power-badge">{{ acState.power ? "运行中" : "已关机" }}</span>
          <span class="ac-mode-label">{{ modeLabelMap[acState.mode] }}</span>
          <span class="ac-fan-label">风速: {{ fanLabelMap[acState.fan] }}</span>
        </div>
        <div class="ac-temp-row">
          <span class="ac-temp-value">{{ acState.temp }}</span>
          <span class="ac-temp-unit">°C</span>
        </div>
        <div class="ac-flags-row">
          <span v-if="acState.swingV" class="ac-flag">上下扫风</span>
          <span v-if="acState.swingH" class="ac-flag">左右扫风</span>
          <span v-if="acState.turbo" class="ac-flag">强力</span>
          <span v-if="acState.light" class="ac-flag">面板灯</span>
          <span v-if="acState.sleep" class="ac-flag">睡眠</span>
          <span v-if="acState.quiet" class="ac-flag">静音</span>
        </div>
      </div>

      <!-- Primary Power & Temp Controls -->
      <div class="ac-primary-controls">
        <button
          class="ac-circle-btn power-btn"
          :class="{ on: acState.power }"
          :disabled="sending"
          @click="sendAcPatch({ power: !acState.power })"
        >
          <span class="btn-main">{{ acState.power ? "关机" : "开机" }}</span>
        </button>

        <div class="ac-temp-stepper">
          <button
            class="ac-step-btn"
            :disabled="sending || acState.temp <= 16"
            @click="sendAcPatch({ power: true, temp: Math.max(16, acState.temp - 1) })"
          >
            −
          </button>
          <div class="ac-step-label">温度</div>
          <button
            class="ac-step-btn"
            :disabled="sending || acState.temp >= 30"
            @click="sendAcPatch({ power: true, temp: Math.min(30, acState.temp + 1) })"
          >
            +
          </button>
        </div>
      </div>

      <!-- Mode Buttons -->
      <div class="ac-section">
        <div class="ac-section-title">运行模式</div>
        <div class="ac-grid-5">
          <button
            v-for="m in modeOptions"
            :key="m.value"
            class="ac-chip"
            :class="{ active: acState.mode === m.value }"
            :disabled="sending"
            @click="sendAcPatch({ power: true, mode: m.value })"
          >
            {{ m.label }}
          </button>
        </div>
      </div>

      <!-- Fan Buttons -->
      <div class="ac-section">
        <div class="ac-section-title">风速</div>
        <div class="ac-grid-6">
          <button
            v-for="f in fanOptions"
            :key="f.value"
            class="ac-chip"
            :class="{ active: acState.fan === f.value }"
            :disabled="sending"
            @click="sendAcPatch({ power: true, fan: f.value })"
          >
            {{ f.label }}
          </button>
        </div>
      </div>

      <!-- Feature Toggles -->
      <div class="ac-section">
        <div class="ac-section-title">附加功能</div>
        <div class="ac-grid-3">
          <button class="ac-chip" :class="{ active: acState.swingV }" :disabled="sending" @click="sendAcPatch({ swingV: !acState.swingV })">
            上下扫风
          </button>
          <button class="ac-chip" :class="{ active: acState.swingH }" :disabled="sending" @click="sendAcPatch({ swingH: !acState.swingH })">
            左右扫风
          </button>
          <button class="ac-chip" :class="{ active: acState.turbo }" :disabled="sending" @click="sendAcPatch({ turbo: !acState.turbo })">
            强力 Turbo
          </button>
          <button class="ac-chip" :class="{ active: acState.light }" :disabled="sending" @click="sendAcPatch({ light: !acState.light })">
            面板灯
          </button>
          <button class="ac-chip" :class="{ active: acState.sleep }" :disabled="sending" @click="sendAcPatch({ sleep: !acState.sleep })">
            睡眠模式
          </button>
          <button class="ac-chip" :class="{ active: acState.quiet }" :disabled="sending" @click="sendAcPatch({ quiet: !acState.quiet })">
            静音
          </button>
        </div>
      </div>
    </div>

    <!-- Custom Remote Panel -->
    <div v-else-if="activeRemote && activeRemote.kind === 'custom'" class="ir-card ir-custom-panel">
      <div class="ac-header">
        <div>
          <div class="ac-title">{{ activeRemote.name }}</div>
          <div class="ac-subtitle">自定义红外遥控器 · {{ activeRemote.buttons.length }} 个按键</div>
        </div>
        <div class="ac-header-actions">
          <n-button size="small" type="primary" secondary @click="showAddButtonModal = true">+ 添加按键</n-button>
          <n-popconfirm @positive-click="handleDeleteRemote(activeRemote.id)">
            <template #trigger>
              <n-button size="small" quaternary type="error">删除</n-button>
            </template>
            确认删除「{{ activeRemote.name }}」？
          </n-popconfirm>
        </div>
      </div>

      <div v-if="activeRemote.buttons.length === 0" class="ir-empty">
        暂无按键。你可以点击「添加按键」手动录入，或开启顶部「红外学习/抓包」后对着 ESP32 按实体遥控器一键保存。
      </div>

      <div v-else class="custom-btn-grid">
        <div v-for="btn in activeRemote.buttons" :key="btn.id" class="custom-btn-card">
          <button class="custom-btn-trigger" :disabled="sending" @click="handleSendCustomButton(btn)">
            <span class="custom-btn-label">{{ btn.label }}</span>
            <span class="custom-btn-meta">
              {{ btn.type === "raw" ? `RAW ${btn.freqKhz || 38}kHz (${btn.timings?.length || 0})` : `${btn.protocol.toUpperCase()} ${btn.code}` }}
            </span>
          </button>
          <button class="custom-btn-del" title="删除按键" @click="handleDeleteButton(activeRemote.id, btn.id)">×</button>
        </div>
      </div>
    </div>

    <!-- Captured IR signals (when learning mode or captures exist) -->
    <div v-if="captures.length > 0 || activeDevice?.learnMode" class="ir-card ir-capture-card">
      <div class="section-header">
        <div class="section-title">
          红外抓包 / 学习结果
          <span v-if="activeDevice?.learnMode" class="learn-live">● 正在监听遥控器</span>
        </div>
        <n-button v-if="captures.length > 0" size="tiny" quaternary @click="captures = []">清空列表</n-button>
      </div>
      <div v-if="captures.length === 0" class="ir-empty">
        已进入学习模式，请将任意实体遥控器对准 ESP32 的红外接收头（GPIO 5）按键，信号将实时显示在这里。
      </div>
      <div v-else class="capture-list">
        <div v-for="(cap, idx) in captures" :key="idx" class="capture-item">
          <div class="capture-info">
            <div class="capture-proto">
              <strong>{{ cap.protocol || "UNKNOWN" }}</strong>
              <span v-if="cap.code"> · {{ cap.code }} ({{ cap.bits || 0 }} bits)</span>
              <span v-if="cap.timings?.length"> · Raw {{ cap.timings.length }} 段</span>
            </div>
            <div v-if="cap.description" class="capture-desc">{{ cap.description }}</div>
          </div>
          <div class="capture-actions">
            <n-button size="tiny" secondary @click="handleReplayCapture(cap)">试发</n-button>
            <n-button size="tiny" type="primary" secondary @click="openSaveCapture(cap)">存为按键</n-button>
          </div>
        </div>
      </div>
    </div>

    <!-- Live Logs -->
    <div class="ir-card ir-logs-card">
      <div class="section-header">
        <div class="section-title">收发日志（最近 {{ logs.length }} 条）</div>
        <n-button size="tiny" quaternary @click="handleClearLogs">清空</n-button>
      </div>
      <div v-if="logs.length === 0" class="ir-empty">暂无日志</div>
      <div v-else class="log-list">
        <div v-for="log in logs" :key="log.id" class="log-row">
          <span class="log-dir" :class="log.direction">{{ log.direction.toUpperCase() }}</span>
          <span class="log-summary">{{ log.summary }}</span>
          <span class="log-time">{{ formatTime(log.createdAt) }}</span>
        </div>
      </div>
    </div>

    <!-- Sort Devices Modal -->
    <n-modal v-model:show="showSortModal" preset="card" title="调整设备顺序" style="max-width: 440px">
      <div class="sort-list">
        <div v-for="(dev, idx) in devices" :key="dev.deviceId" class="sort-row">
          <div class="sort-info">
            <div class="sort-name">
              <span class="sort-index">{{ idx + 1 }}</span>
              <span>{{ dev.name || dev.mac || dev.deviceId }}</span>
            </div>
            <div class="sort-mac">{{ dev.mac || dev.deviceId }}</div>
          </div>
          <div class="sort-actions">
            <n-button size="tiny" secondary :disabled="idx === 0 || savingOrder" @click="moveDevice(idx, 0)">置顶</n-button>
            <n-button size="tiny" secondary :disabled="idx === 0 || savingOrder" @click="moveDevice(idx, idx - 1)">↑</n-button>
            <n-button size="tiny" secondary :disabled="idx === devices.length - 1 || savingOrder" @click="moveDevice(idx, idx + 1)">↓</n-button>
          </div>
        </div>
      </div>
      <template #footer>
        <div style="display: flex; justify-content: flex-end">
          <n-button type="primary" @click="showSortModal = false">完成</n-button>
        </div>
      </template>
    </n-modal>

    <!-- Rename Device Modal -->
    <n-modal v-model:show="showRenameModal" preset="card" title="修改设备别名" style="max-width: 400px">
      <n-form label-placement="top">
        <n-form-item label="设备唯一标识 (MAC)">
          <n-input :value="renameForm.deviceId" disabled />
        </n-form-item>
        <n-form-item label="显示别名">
          <n-input v-model:value="renameForm.alias" placeholder="例如：客厅、主卧、书房" @keyup.enter="handleRenameDevice" />
        </n-form-item>
      </n-form>
      <template #footer>
        <div style="display: flex; justify-content: flex-end; gap: 8px">
          <n-button @click="showRenameModal = false">取消</n-button>
          <n-button type="primary" :loading="renamingDevice" @click="handleRenameDevice">保存</n-button>
        </div>
      </template>
    </n-modal>

    <!-- Create Remote Modal -->
    <n-modal v-model:show="showCreateModal" preset="card" title="新增遥控器" style="max-width: 420px">
      <n-form label-placement="top">
        <n-form-item label="名称">
          <n-input v-model:value="createForm.name" placeholder="例如：主卧格力空调、客厅电视" />
        </n-form-item>
        <n-form-item label="类型">
          <n-radio-group v-model:value="createForm.kind">
            <n-radio-button value="ac">空调遥控器（全状态帧）</n-radio-button>
            <n-radio-button value="custom">通用自定义按键</n-radio-button>
          </n-radio-group>
        </n-form-item>
        <n-form-item v-if="createForm.kind === 'ac'" label="空调协议">
          <n-select v-model:value="createForm.protocol" :options="acProtocolOptions" />
        </n-form-item>
      </n-form>
      <template #footer>
        <div style="display: flex; justify-content: flex-end; gap: 8px">
          <n-button @click="showCreateModal = false">取消</n-button>
          <n-button type="primary" :loading="creating" @click="handleCreateRemote">创建</n-button>
        </div>
      </template>
    </n-modal>

    <!-- Add Custom Button Modal -->
    <n-modal v-model:show="showAddButtonModal" preset="card" title="添加自定义红外按键" style="max-width: 460px">
      <n-form label-placement="top">
        <n-form-item v-if="customRemotes.length > 0 && saveTargetRemoteId" label="保存到遥控器">
          <n-select
            v-model:value="saveTargetRemoteId"
            :options="customRemotes.map((r) => ({ label: r.name, value: r.id }))"
          />
        </n-form-item>
        <n-form-item label="按键名称">
          <n-input v-model:value="buttonForm.label" placeholder="例如：电源、静音、摇头" />
        </n-form-item>
        <n-form-item label="发送类型">
          <n-radio-group v-model:value="buttonForm.type">
            <n-radio-button value="key">标准协议（NEC/Sony 等）</n-radio-button>
            <n-radio-button value="raw">Raw 原始微秒脉冲</n-radio-button>
          </n-radio-group>
        </n-form-item>
        <template v-if="buttonForm.type === 'key'">
          <n-form-item label="协议">
            <n-select v-model:value="buttonForm.protocol" :options="keyProtocolOptions" />
          </n-form-item>
          <n-form-item label="十六进制码（如 0x20DF10EF）">
            <n-input v-model:value="buttonForm.code" placeholder="0x20DF10EF" />
          </n-form-item>
          <n-form-item label="位数（bits）">
            <n-input-number v-model:value="buttonForm.bits" :min="8" :max="128" style="width: 100%" />
          </n-form-item>
        </template>
        <template v-else>
          <n-form-item label="载波频率（kHz）">
            <n-input-number v-model:value="buttonForm.freqKhz" :min="20" :max="60" style="width: 100%" />
          </n-form-item>
          <n-form-item label="微秒脉冲数组（逗号分隔）">
            <n-input
              v-model:value="buttonForm.timingsText"
              type="textarea"
              :rows="3"
              placeholder="9000, 4500, 560, 560, ..."
            />
          </n-form-item>
        </template>
      </n-form>
      <template #footer>
        <div style="display: flex; justify-content: flex-end; gap: 8px">
          <n-button @click="showAddButtonModal = false">取消</n-button>
          <n-button type="primary" :loading="savingButton" @click="handleSaveButton">保存</n-button>
        </div>
      </template>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import {
  NButton,
  NForm,
  NFormItem,
  NInput,
  NInputNumber,
  NModal,
  NPopconfirm,
  NRadioButton,
  NRadioGroup,
  NSelect,
  useMessage,
} from "naive-ui";
import {
  addIrCustomButton,
  clearIrLogs,
  createIrRemote,
  deleteIrCustomButton,
  deleteIrRemote,
  fetchIrState,
  renameIrDevice,
  reorderIrDevices,
  sendIrCommand,
  setIrLearnMode,
  type IrAcFan,
  type IrAcMode,
  type IrAcState,
  type IrCapturePayload,
  type IrCustomButton,
  type IrDeviceInfo,
  type IrLogEntry,
  type IrRemoteProfile,
} from "@/api";

const message = useMessage();

const devices = ref<IrDeviceInfo[]>([]);
const remotes = ref<IrRemoteProfile[]>([]);
const logs = ref<IrLogEntry[]>([]);
const captures = ref<IrCapturePayload[]>([]);
const activeRemoteId = ref<string>("");
const selectedDeviceId = ref<string>("");
const sending = ref(false);

const showCreateModal = ref(false);
const creating = ref(false);
const showRenameModal = ref(false);
const renamingDevice = ref(false);
const showSortModal = ref(false);
const savingOrder = ref(false);
const renameForm = reactive({
  deviceId: "",
  alias: "",
});
const createForm = reactive({
  name: "",
  kind: "ac" as "ac" | "custom",
  protocol: "gree",
});

const showAddButtonModal = ref(false);
const savingButton = ref(false);
const saveTargetRemoteId = ref("");
const buttonForm = reactive({
  label: "",
  type: "key" as "key" | "raw",
  protocol: "nec",
  code: "",
  bits: 32,
  freqKhz: 38,
  timingsText: "",
});

const modeOptions: { label: string; value: IrAcMode }[] = [
  { label: "制冷", value: "cool" },
  { label: "制热", value: "heat" },
  { label: "除湿", value: "dry" },
  { label: "送风", value: "fan" },
  { label: "自动", value: "auto" },
];
const modeLabelMap: Record<IrAcMode, string> = {
  cool: "制冷",
  heat: "制热",
  dry: "除湿",
  fan: "送风",
  auto: "自动",
};
const fanOptions: { label: string; value: IrAcFan }[] = [
  { label: "自动", value: "auto" },
  { label: "1档", value: "1" },
  { label: "2档", value: "2" },
  { label: "3档", value: "3" },
  { label: "4档", value: "4" },
  { label: "5档", value: "5" },
];
const fanLabelMap: Record<IrAcFan, string> = {
  auto: "自动",
  low: "低风",
  mid: "中风",
  high: "高风",
  "1": "1档",
  "2": "2档",
  "3": "3档",
  "4": "4档",
  "5": "5档",
};
const greeModelOptions = [
  { label: "YAP0F20 (128位)", value: "yap0f" },
  { label: "YAW1F / YAN1F1", value: "yaw1f" },
  { label: "YBOFB", value: "ybofb" },
  { label: "YX1FSF", value: "yx1fsf" },
];
const acProtocolOptions = [
  { label: "格力 (Gree)", value: "gree" },
  { label: "美的 (Midea)", value: "midea" },
  { label: "大金 (Daikin)", value: "daikin" },
  { label: "海尔 (Haier)", value: "haier" },
  { label: "松下 (Panasonic)", value: "panasonic" },
  { label: "TCL", value: "tcl" },
];
const keyProtocolOptions = [
  { label: "NEC", value: "nec" },
  { label: "Sony", value: "sony" },
  { label: "Samsung", value: "samsung" },
  { label: "LG", value: "lg" },
  { label: "RC5", value: "rc5" },
  { label: "RC6", value: "rc6" },
  { label: "Panasonic", value: "panasonic" },
];

const visibleRemotes = computed(() => {
  if (!selectedDeviceId.value) return remotes.value;
  const bound = remotes.value.filter((r) => r.deviceId === selectedDeviceId.value);
  if (bound.length > 0) return bound;
  return remotes.value.filter((r) => !r.deviceId);
});
const activeRemote = computed(() => visibleRemotes.value.find((r) => r.id === activeRemoteId.value) ?? visibleRemotes.value[0] ?? null);
const customRemotes = computed(() => visibleRemotes.value.filter((r) => r.kind === "custom"));

watch(selectedDeviceId, () => {
  const first = visibleRemotes.value[0];
  if (first) {
    activeRemoteId.value = first.id;
  }
});
const activeDevice = computed(() => {
  if (selectedDeviceId.value) {
    const found = devices.value.find((d) => d.deviceId === selectedDeviceId.value);
    if (found) return found;
  }
  return devices.value[0] ?? null;
});
const acState = computed<IrAcState>(() => {
  return (
    activeRemote.value?.state ?? {
      power: false,
      mode: "cool",
      temp: 26,
      fan: "auto",
      swingV: true,
      swingH: false,
      turbo: false,
      light: true,
      sleep: false,
      quiet: false,
      model: "yap0f",
    }
  );
});

let ws: WebSocket | null = null;
let wsReconnectTimer: number | null = null;
let wsPingTimer: number | null = null;
let unmounted = false;

function formatTime(iso: string) {
  try {
    const d = new Date(iso);
    return d.toLocaleTimeString("zh-CN", { hour12: false });
  } catch {
    return iso;
  }
}

async function loadState() {
  try {
    const data = await fetchIrState(80);
    devices.value = data.devices || [];
    remotes.value = data.remotes || [];
    logs.value = data.logs || [];
    if (!activeRemoteId.value && remotes.value.length > 0) {
      activeRemoteId.value = remotes.value[0].id;
    }
    if (!selectedDeviceId.value && devices.value.length > 0) {
      selectedDeviceId.value = devices.value[0].deviceId;
    }
  } catch (err) {
    message.error(err instanceof Error ? err.message : "加载状态失败");
  }
}

function connectWs() {
  if (unmounted) return;
  const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  const socket = new WebSocket(`${protocol}//${window.location.host}/api/tools/ir/ws`);
  ws = socket;

  socket.onopen = () => {
    if (wsPingTimer) window.clearInterval(wsPingTimer);
    wsPingTimer = window.setInterval(() => {
      if (socket.readyState === WebSocket.OPEN) {
        socket.send('{"type":"ping"}');
      }
    }, 20000);
  };

  socket.onmessage = (ev) => {
    try {
      const msg = JSON.parse(ev.data);
      if (msg.type === "devices" && Array.isArray(msg.devices)) {
        devices.value = msg.devices;
        if (!selectedDeviceId.value && devices.value.length > 0) {
          selectedDeviceId.value = devices.value[0].deviceId;
        }
      } else if (msg.type === "remotes_changed" && Array.isArray(msg.remotes)) {
        remotes.value = msg.remotes;
        if (activeRemoteId.value && !remotes.value.some((r) => r.id === activeRemoteId.value)) {
          activeRemoteId.value = remotes.value[0]?.id ?? "";
        }
      } else if (msg.type === "log" && msg.entry) {
        logs.value = [msg.entry, ...logs.value].slice(0, 80);
      } else if (msg.type === "logs_cleared") {
        logs.value = [];
      } else if (msg.type === "rx_capture" && msg.capture) {
        captures.value = [msg.capture, ...captures.value].slice(0, 20);
        message.info(`捕获到红外信号: ${msg.capture.protocol || "UNKNOWN"}`);
      } else if (msg.type === "tx_ack" && msg.payload) {
        if (msg.payload.ok === false) {
          message.error(msg.payload.message || "设备发射失败");
        }
      }
    } catch {
      // ignore non-json
    }
  };

  socket.onclose = () => {
    if (wsPingTimer) {
      window.clearInterval(wsPingTimer);
      wsPingTimer = null;
    }
    if (!unmounted) {
      wsReconnectTimer = window.setTimeout(connectWs, 3000);
    }
  };
}

async function sendAcPatch(patch: Partial<IrAcState>) {
  if (!activeRemote.value) return;
  const nextState: IrAcState = { ...acState.value, ...patch };
  // Optimistic local update
  activeRemote.value.state = nextState;
  sending.value = true;
  try {
    const res = await sendIrCommand({
      remoteId: activeRemote.value.id,
      deviceId: selectedDeviceId.value || activeRemote.value.deviceId || "",
      type: "ac",
      protocol: activeRemote.value.protocol,
      state: nextState,
    });
    if (res.remote) {
      const idx = remotes.value.findIndex((r) => r.id === res.remote!.id);
      if (idx >= 0) remotes.value[idx] = res.remote;
    }
    message.success(nextState.power ? `已发送：${modeLabelMap[nextState.mode]} ${nextState.temp}°C` : "已发送：关机");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "发送失败");
  } finally {
    sending.value = false;
  }
}

async function handleSendCustomButton(btn: IrCustomButton) {
  if (!activeRemote.value) return;
  sending.value = true;
  try {
    const payload: Record<string, unknown> = {
      remoteId: activeRemote.value.id,
      deviceId: selectedDeviceId.value || activeRemote.value.deviceId || "",
      type: btn.type,
      protocol: btn.protocol,
    };
    if (btn.type === "key") {
      payload.code = btn.code;
      payload.bits = btn.bits || 32;
    } else {
      payload.freqKhz = btn.freqKhz || 38;
      payload.timings = btn.timings || [];
    }
    await sendIrCommand(payload);
    message.success(`已发送：${btn.label}`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "发送失败");
  } finally {
    sending.value = false;
  }
}

async function handleTestLed() {
  sending.value = true;
  try {
    await sendIrCommand({
      deviceId: selectedDeviceId.value || "",
      type: "test_led",
    });
    message.success("已发送闪灯测试指令，请观察 ESP32 板载蓝灯");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "发送失败");
  } finally {
    sending.value = false;
  }
}

async function handleToggleLearn() {
  if (!activeDevice.value) return;
  try {
    const next = !activeDevice.value.learnMode;
    await setIrLearnMode(activeDevice.value.deviceId, next);
    message.success(next ? "已开启红外学习模式" : "已关闭红外学习模式");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "切换失败");
  }
}

async function handleCreateRemote() {
  if (!createForm.name.trim()) {
    message.warning("请输入遥控器名称");
    return;
  }
  creating.value = true;
  try {
    const res = await createIrRemote({
      name: createForm.name.trim(),
      kind: createForm.kind,
      protocol: createForm.kind === "ac" ? createForm.protocol : "nec",
      deviceId: selectedDeviceId.value || "",
    });
    activeRemoteId.value = res.remote.id;
    createForm.name = "";
    showCreateModal.value = false;
    message.success("已创建遥控器");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "创建失败");
  } finally {
    creating.value = false;
  }
}

async function handleDeleteRemote(id: string) {
  try {
    await deleteIrRemote(id);
    message.success("已删除");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除失败");
  }
}

async function handleDeleteButton(remoteId: string, buttonId: string) {
  try {
    await deleteIrCustomButton(remoteId, buttonId);
    message.success("按键已删除");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除失败");
  }
}

async function handleReplayCapture(cap: IrCapturePayload) {
  sending.value = true;
  try {
    if (cap.timings && cap.timings.length > 0) {
      await sendIrCommand({
        deviceId: selectedDeviceId.value || "",
        type: "raw",
        protocol: cap.protocol || "raw",
        freqKhz: cap.freqKhz || 38,
        timings: cap.timings,
      });
    } else if (cap.code) {
      await sendIrCommand({
        deviceId: selectedDeviceId.value || "",
        type: "key",
        protocol: (cap.protocol || "nec").toLowerCase(),
        code: cap.code,
        bits: cap.bits || 32,
      });
    }
    message.success("已试发捕获的红外信号");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "试发失败");
  } finally {
    sending.value = false;
  }
}

async function openSaveCapture(cap: IrCapturePayload) {
  let targetId = activeRemote.value?.kind === "custom" ? activeRemote.value.id : customRemotes.value[0]?.id || "";
  if (!targetId) {
    try {
      const created = await createIrRemote({
        name: "学习遥控器",
        kind: "custom",
        protocol: "raw",
        deviceId: selectedDeviceId.value || "",
      });
      targetId = created.remote.id;
      activeRemoteId.value = targetId;
    } catch (err) {
      message.error(err instanceof Error ? err.message : "自动创建遥控器失败");
      return;
    }
  }
  saveTargetRemoteId.value = targetId;
  buttonForm.label = "";
  if (cap.code && cap.protocol && cap.protocol.toUpperCase() !== "UNKNOWN") {
    buttonForm.type = "key";
    buttonForm.protocol = cap.protocol.toLowerCase();
    buttonForm.code = cap.code;
    buttonForm.bits = cap.bits || 32;
  } else {
    buttonForm.type = "raw";
    buttonForm.freqKhz = cap.freqKhz || 38;
    buttonForm.timingsText = (cap.timings || []).join(", ");
  }
  showAddButtonModal.value = true;
}

async function handleSaveButton() {
  const targetId = saveTargetRemoteId.value || activeRemote.value?.id;
  if (!targetId) return;
  if (!buttonForm.label.trim()) {
    message.warning("请输入按键名称");
    return;
  }
  savingButton.value = true;
  try {
    if (buttonForm.type === "key") {
      await addIrCustomButton(targetId, {
        label: buttonForm.label.trim(),
        type: "key",
        protocol: buttonForm.protocol,
        code: buttonForm.code.trim(),
        bits: buttonForm.bits,
      });
    } else {
      const timings = buttonForm.timingsText
        .split(/[\s,]+/)
        .map((s) => Number.parseInt(s, 10))
        .filter((n) => Number.isFinite(n) && n > 0);
      await addIrCustomButton(targetId, {
        label: buttonForm.label.trim(),
        type: "raw",
        protocol: "raw",
        freqKhz: buttonForm.freqKhz,
        timings,
      });
    }
    showAddButtonModal.value = false;
    buttonForm.label = "";
    saveTargetRemoteId.value = "";
    message.success("按键已保存");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存按键失败");
  } finally {
    savingButton.value = false;
  }
}

function openRenameDevice(dev: IrDeviceInfo) {
  renameForm.deviceId = dev.mac || dev.deviceId;
  renameForm.alias = dev.name || "";
  showRenameModal.value = true;
}

async function handleRenameDevice() {
  if (!renameForm.alias.trim()) {
    message.warning("请输入设备别名");
    return;
  }
  renamingDevice.value = true;
  try {
    const res = await renameIrDevice(renameForm.deviceId, renameForm.alias.trim());
    if (res.devices) devices.value = res.devices;
    showRenameModal.value = false;
    message.success("设备别名已更新");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "修改失败");
  } finally {
    renamingDevice.value = false;
  }
}

async function moveDevice(fromIndex: number, toIndex: number) {
  if (fromIndex === toIndex || toIndex < 0 || toIndex >= devices.value.length) return;
  const next = [...devices.value];
  const [item] = next.splice(fromIndex, 1);
  next.splice(toIndex, 0, item);
  devices.value = next;
  savingOrder.value = true;
  try {
    const res = await reorderIrDevices(next.map((d) => d.mac || d.deviceId));
    if (res.devices) devices.value = res.devices;
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存排序失败");
  } finally {
    savingOrder.value = false;
  }
}

async function handleClearLogs() {
  try {
    await clearIrLogs();
  } catch (err) {
    message.error(err instanceof Error ? err.message : "清空失败");
  }
}

onMounted(() => {
  void loadState();
  connectWs();
});

onBeforeUnmount(() => {
  unmounted = true;
  if (wsReconnectTimer) window.clearTimeout(wsReconnectTimer);
  if (wsPingTimer) window.clearInterval(wsPingTimer);
  if (ws) ws.close();
});
</script>

<style scoped>
.ir-page {
  max-width: 760px;
  margin: 0 auto;
  display: flex;
  flex-direction: column;
  gap: 14px;
  padding-bottom: 32px;
}

.ir-card {
  background: var(--ss-surface, #ffffff);
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.08));
  border-radius: 16px;
  padding: 16px;
  box-shadow: 0 2px 10px rgba(15, 23, 42, 0.03);
}

.ir-status-bar {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 12px 14px;
}

.ir-device-pills {
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
}

.ir-device-pill {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 5px 11px;
  border-radius: 999px;
  font-size: 13px;
  background: rgba(148, 163, 184, 0.14);
  cursor: pointer;
  border: 1px solid transparent;
}

.ir-device-pill.online .dot {
  background: #10b981;
  box-shadow: 0 0 0 3px rgba(16, 185, 129, 0.22);
}

.ir-device-pill.offline .dot {
  background: #94a3b8;
}

.ir-device-pill.active {
  border-color: rgba(16, 185, 129, 0.45);
  background: rgba(16, 185, 129, 0.1);
}

.ir-device-pill .dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
}

.ir-device-pill .meta {
  font-size: 11px;
  opacity: 0.7;
}

.rename-btn {
  border: none;
  background: transparent;
  color: inherit;
  opacity: 0.55;
  font-size: 12px;
  padding: 0 2px;
  cursor: pointer;
}

.rename-btn:hover {
  opacity: 1;
}

.sort-list {
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.sort-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 10px 12px;
  border-radius: 12px;
  background: rgba(148, 163, 184, 0.1);
}

.sort-info {
  min-width: 0;
}

.sort-name {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 14px;
  font-weight: 600;
}

.sort-index {
  width: 20px;
  height: 20px;
  border-radius: 50%;
  background: rgba(37, 99, 235, 0.15);
  color: #2563eb;
  font-size: 12px;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  flex-shrink: 0;
}

.sort-mac {
  font-size: 11px;
  opacity: 0.6;
  margin-top: 2px;
  padding-left: 28px;
}

.sort-actions {
  display: flex;
  gap: 6px;
  flex-shrink: 0;
}

.learn-tag {
  font-size: 11px;
  padding: 1px 6px;
  border-radius: 999px;
  background: #f59e0b;
  color: #fff;
}

.ir-status-actions {
  display: flex;
  gap: 8px;
}

.ir-remote-tabs {
  display: flex;
  gap: 8px;
  overflow-x: auto;
  padding-bottom: 2px;
}

.ir-tab {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 8px 14px;
  border-radius: 12px;
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.1));
  background: var(--ss-surface, #fff);
  color: inherit;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  white-space: nowrap;
}

.ir-tab.active {
  background: #2563eb;
  color: #fff;
  border-color: #2563eb;
}

.ir-tab .tab-proto {
  font-size: 11px;
  opacity: 0.75;
}

.ir-tab.add-tab {
  border-style: dashed;
  opacity: 0.85;
}

.ac-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  margin-bottom: 14px;
}

.ac-title {
  font-size: 17px;
  font-weight: 600;
}

.ac-subtitle {
  font-size: 12px;
  opacity: 0.65;
  margin-top: 2px;
}

.ac-header-actions {
  display: flex;
  align-items: center;
  gap: 8px;
}

.ac-screen {
  border-radius: 16px;
  padding: 18px 20px;
  background: linear-gradient(135deg, #1e293b, #334155);
  color: #f8fafc;
  margin-bottom: 16px;
  transition: background 0.25s ease;
}

.ac-screen.cool {
  background: linear-gradient(135deg, #0369a1, #0284c7);
}

.ac-screen.heat {
  background: linear-gradient(135deg, #c2410c, #ea580c);
}

.ac-screen.off {
  background: linear-gradient(135deg, #475569, #64748b);
  opacity: 0.85;
}

.ac-screen-top {
  display: flex;
  align-items: center;
  justify-content: space-between;
  font-size: 13px;
  opacity: 0.92;
}

.ac-power-badge {
  padding: 2px 9px;
  border-radius: 999px;
  background: rgba(255, 255, 255, 0.18);
  font-weight: 600;
}

.ac-temp-row {
  display: flex;
  align-items: baseline;
  justify-content: center;
  margin: 12px 0 8px;
}

.ac-temp-value {
  font-size: 64px;
  line-height: 1;
  font-weight: 700;
  letter-spacing: -2px;
}

.ac-temp-unit {
  font-size: 24px;
  margin-left: 4px;
  opacity: 0.85;
}

.ac-flags-row {
  display: flex;
  flex-wrap: wrap;
  justify-content: center;
  gap: 6px;
  min-height: 22px;
}

.ac-flag {
  font-size: 11px;
  padding: 2px 8px;
  border-radius: 999px;
  background: rgba(255, 255, 255, 0.18);
}

.ac-primary-controls {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 14px;
  margin-bottom: 18px;
}

.ac-circle-btn {
  width: 78px;
  height: 78px;
  border-radius: 50%;
  border: none;
  font-size: 15px;
  font-weight: 600;
  cursor: pointer;
  color: #fff;
  background: #64748b;
  box-shadow: 0 4px 14px rgba(15, 23, 42, 0.14);
  transition: transform 0.1s ease, background 0.2s ease;
  flex-shrink: 0;
}

.ac-circle-btn.on {
  background: #ef4444;
}

.ac-circle-btn:active {
  transform: scale(0.95);
}

.ac-temp-stepper {
  flex: 1;
  display: flex;
  align-items: center;
  justify-content: space-between;
  background: rgba(148, 163, 184, 0.12);
  border-radius: 16px;
  padding: 8px;
}

.ac-step-btn {
  width: 58px;
  height: 58px;
  border-radius: 14px;
  border: none;
  background: var(--ss-surface, #fff);
  color: inherit;
  font-size: 28px;
  font-weight: 600;
  cursor: pointer;
  box-shadow: 0 2px 6px rgba(15, 23, 42, 0.08);
}

.ac-step-btn:active {
  transform: scale(0.95);
}

.ac-step-btn:disabled {
  opacity: 0.4;
  cursor: not-allowed;
}

.ac-step-label {
  font-size: 14px;
  font-weight: 500;
  opacity: 0.75;
}

.ac-section {
  margin-top: 14px;
}

.ac-section-title {
  font-size: 12px;
  font-weight: 600;
  opacity: 0.65;
  margin-bottom: 8px;
}

.ac-grid-5 {
  display: grid;
  grid-template-columns: repeat(5, 1fr);
  gap: 8px;
}

.ac-grid-6 {
  display: grid;
  grid-template-columns: repeat(6, 1fr);
  gap: 6px;
}

.ac-grid-4 {
  display: grid;
  grid-template-columns: repeat(4, 1fr);
  gap: 8px;
}

.ac-grid-3 {
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: 8px;
}

.ac-chip {
  padding: 11px 6px;
  border-radius: 12px;
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.1));
  background: rgba(148, 163, 184, 0.08);
  color: inherit;
  font-size: 13px;
  font-weight: 500;
  cursor: pointer;
  transition: all 0.15s ease;
}

.ac-chip.active {
  background: #2563eb;
  color: #fff;
  border-color: #2563eb;
}

.ac-chip:active {
  transform: scale(0.97);
}

.custom-btn-grid {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(140px, 1fr));
  gap: 10px;
}

.custom-btn-card {
  position: relative;
}

.custom-btn-trigger {
  width: 100%;
  min-height: 68px;
  padding: 10px 12px;
  border-radius: 12px;
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.1));
  background: rgba(148, 163, 184, 0.08);
  color: inherit;
  display: flex;
  flex-direction: column;
  align-items: flex-start;
  justify-content: center;
  gap: 4px;
  cursor: pointer;
  text-align: left;
}

.custom-btn-trigger:active {
  transform: scale(0.97);
  background: rgba(37, 99, 235, 0.12);
}

.custom-btn-label {
  font-size: 14px;
  font-weight: 600;
}

.custom-btn-meta {
  font-size: 11px;
  opacity: 0.65;
  word-break: break-all;
}

.custom-btn-del {
  position: absolute;
  top: 4px;
  right: 6px;
  border: none;
  background: transparent;
  color: inherit;
  opacity: 0.45;
  font-size: 16px;
  cursor: pointer;
}

.custom-btn-del:hover {
  opacity: 1;
  color: #ef4444;
}

.section-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  margin-bottom: 10px;
}

.section-title {
  font-size: 14px;
  font-weight: 600;
  display: flex;
  align-items: center;
  gap: 8px;
}

.learn-live {
  font-size: 12px;
  color: #f59e0b;
}

.ir-empty {
  font-size: 13px;
  opacity: 0.65;
  text-align: center;
  padding: 16px 8px;
}

.capture-list,
.log-list {
  display: flex;
  flex-direction: column;
  gap: 8px;
  max-height: 240px;
  overflow-y: auto;
}

.capture-item {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 8px 10px;
  border-radius: 10px;
  background: rgba(148, 163, 184, 0.08);
}

.capture-proto {
  font-size: 13px;
}

.capture-desc {
  font-size: 12px;
  opacity: 0.7;
  margin-top: 2px;
}

.capture-actions {
  display: flex;
  gap: 6px;
  flex-shrink: 0;
}

.log-row {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12px;
  padding: 4px 0;
  border-bottom: 1px dashed rgba(148, 163, 184, 0.18);
}

.log-dir {
  font-size: 10px;
  font-weight: 700;
  padding: 1px 6px;
  border-radius: 6px;
  flex-shrink: 0;
}

.log-dir.tx {
  background: rgba(37, 99, 235, 0.15);
  color: #2563eb;
}

.log-dir.rx {
  background: rgba(16, 185, 129, 0.15);
  color: #059669;
}

.log-dir.sys {
  background: rgba(148, 163, 184, 0.2);
}

.log-summary {
  flex: 1;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.log-time {
  opacity: 0.55;
  flex-shrink: 0;
}
</style>
