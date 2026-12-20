<template>
  <div class="wd-workspace" :class="{ 'is-mobile': isMobile }">
    <div v-if="isMobile && showSidebar" class="wd-backdrop" @click="showSidebar = false" />

    <!-- Left Sidebar: Monitor List -->
    <aside class="wd-sidebar" :class="{ 'is-open': !isMobile || showSidebar }">
      <div class="wd-sidebar-head">
        <router-link class="wd-home-link" to="/" title="返回工作台">
          <n-icon size="16"><ChevronBackOutline /></n-icon>
          <span>工作台</span>
        </router-link>
        <div class="wd-head-right">
          <span class="wd-ws-dot" :class="wsConnected ? 'is-on' : 'is-off'" :title="wsConnected ? '实时推送中' : '重连中'" />
          <n-button size="tiny" type="primary" @click="openCreateModal">
            <template #icon><n-icon><AddOutline /></n-icon></template>
            新建
          </n-button>
        </div>
      </div>

      <!-- Compact Summary Strip -->
      <div class="wd-kpi-strip" :class="{ 'has-unknown': counts.unknown > 0 }">
        <div class="wd-kpi-chip is-up">
          <strong>{{ counts.up }}</strong>
          <span>正常</span>
        </div>
        <div class="wd-kpi-chip is-warn">
          <strong>{{ counts.degraded }}</strong>
          <span>预警</span>
        </div>
        <div class="wd-kpi-chip is-down">
          <strong>{{ counts.down }}</strong>
          <span>离线</span>
        </div>
        <div v-if="counts.unknown > 0" class="wd-kpi-chip is-pending">
          <strong>{{ counts.unknown }}</strong>
          <span>待测</span>
        </div>
        <div class="wd-kpi-chip is-muted">
          <strong>{{ counts.paused }}</strong>
          <span>暂停</span>
        </div>
      </div>

      <div class="wd-sidebar-search">
        <n-input v-model:value="searchQuery" size="tiny" clearable placeholder="搜索监控名称或目标…">
          <template #prefix><n-icon size="13"><SearchOutline /></n-icon></template>
        </n-input>
      </div>

      <div v-if="loadingList" class="wd-sidebar-empty">
        <n-spin size="small" />
      </div>

      <div v-else-if="filteredMonitors.length === 0" class="wd-sidebar-empty">
        <p>{{ monitors.length === 0 ? "尚未添加监控项" : "没有匹配的监控项" }}</p>
        <n-button v-if="monitors.length === 0" size="small" type="primary" secondary @click="openCreateModal">
          添加第一个探活目标
        </n-button>
      </div>

      <div v-else class="wd-mon-list">
        <div
          v-for="mon in filteredMonitors"
          :key="mon.id"
          class="wd-mon-card"
          :class="{ 'is-active': mon.id === activeMonitorId, 'is-paused': !mon.enabled }"
          @click="selectMonitor(mon.id)"
        >
          <div class="wd-mon-top">
            <span class="wd-status-dot" :class="statusDotClass(mon)" />
            <strong class="wd-mon-name">{{ mon.name }}</strong>
            <span class="wd-uptime-badge" :class="uptimeClass(mon.uptime24h)">
              {{ mon.uptime24h !== null ? `${mon.uptime24h}%` : "-" }}
            </span>
          </div>

          <div class="wd-mon-sub">
            <span class="wd-type-tag">{{ mon.type.toUpperCase() }}</span>
            <span class="wd-mon-target" :title="mon.target">{{ mon.target }}</span>
            <span v-if="mon.lastCheckMs" class="wd-mon-lat">{{ mon.lastLatencyMs }}ms</span>
          </div>

          <!-- 20-tick mini heartbeat bar -->
          <div class="wd-mini-hb">
            <span
              v-for="(hb, idx) in padHeartbeats(mon.heartbeats, 24)"
              :key="idx"
              class="wd-hb-tick"
              :class="hb ? `is-${hb.status}` : 'is-empty'"
            />
          </div>
        </div>
      </div>
    </aside>

    <!-- Main Detail Area -->
    <main class="wd-main">
      <template v-if="!activeMonitor">
        <header class="wd-topbar wd-topbar--empty">
          <div class="wd-topbar-left">
            <button
              v-if="isMobile"
              type="button"
              class="wd-menu-btn"
              aria-label="打开监控列表"
              @click="showSidebar = !showSidebar"
            >
              <n-icon size="18"><MenuOutline /></n-icon>
            </button>
            <router-link v-if="isMobile" class="wd-menu-btn" to="/" title="返回工作台" aria-label="返回工作台">
              <n-icon size="17"><HomeOutline /></n-icon>
            </router-link>
            <strong class="wd-empty-bar-title">服务监控哨兵</strong>
          </div>
          <div class="wd-topbar-actions">
            <button
              type="button"
              class="ss-cmdp-trigger"
              title="快速搜索与切换工具 (⌘K)"
              aria-label="打开命令面板"
              @click="openCommandPalette"
            >
              <n-icon size="14"><SearchOutline /></n-icon>
              <kbd>⌘K</kbd>
            </button>
          </div>
        </header>
        <div class="wd-welcome">
          <div class="wd-welcome-card">
            <n-icon size="42" class="wd-welcome-icon"><PulseOutline /></n-icon>
            <h2>服务监控哨兵（Uptime Watchdog）</h2>
            <p>
              7×24 轻量后台定时探测 HTTP/HTTPS 接口、TCP 端口连通性与 TLS 证书剩余有效期；连续异常自动通过飞书、钉钉、Slack、Bark 或通用 Webhook 推送告警并在恢复时通知。
            </p>
            <n-button type="primary" @click="openCreateModal">
              <template #icon><n-icon><AddOutline /></n-icon></template>
              新建第一个监控项
            </n-button>
          </div>
        </div>
      </template>

      <template v-else>
        <!-- Top Header -->
        <header class="wd-topbar">
          <div class="wd-topbar-left">
            <button
              v-if="isMobile"
              type="button"
              class="wd-menu-btn"
              aria-label="打开列表"
              @click="showSidebar = !showSidebar"
            >
              <n-icon size="18"><MenuOutline /></n-icon>
            </button>
            <router-link v-if="isMobile" class="wd-menu-btn" to="/" title="返回工作台" aria-label="返回工作台">
              <n-icon size="17"><HomeOutline /></n-icon>
            </router-link>
            <div class="wd-title-block">
              <div class="wd-title-row">
                <span class="wd-status-pill" :class="statusPillClass(activeMonitor)">
                  {{ statusLabel(activeMonitor) }}
                </span>
                <h2>{{ activeMonitor.name }}</h2>
                <span class="wd-type-pill">{{ activeMonitor.type.toUpperCase() }}</span>
                <span v-if="activeMonitor.alertEnabled" class="wd-alert-pill" :class="{ 'is-firing': activeMonitor.alertActive }">
                  <n-icon size="12"><NotificationsOutline /></n-icon>
                  {{ activeMonitor.alertActive ? "告警触发中" : "已配告警" }}
                </span>
              </div>
              <code class="wd-target-code">{{ activeMonitor.target }}</code>
            </div>
          </div>

          <div class="wd-topbar-actions">
            <n-button size="small" type="primary" secondary :loading="checkingNow" @click="handleCheckNow">
              <template #icon><n-icon><FlashOutline /></n-icon></template>
              立即探测
            </n-button>
            <n-button size="small" secondary @click="openEditModal(activeMonitor)">
              <template #icon><n-icon><CreateOutline /></n-icon></template>
              编辑
            </n-button>
            <n-switch :value="activeMonitor.enabled" size="small" @update:value="toggleEnabled">
              <template #checked>运行</template>
              <template #unchecked>暂停</template>
            </n-switch>
            <n-popconfirm @positive-click="handleDelete(activeMonitor.id)">
              <template #trigger>
                <n-button size="small" quaternary type="error" title="删除监控项">
                  <template #icon><n-icon><TrashOutline /></n-icon></template>
                </n-button>
              </template>
              确认删除监控项「{{ activeMonitor.name }}」及其历史记录？
            </n-popconfirm>
            <button
              type="button"
              class="ss-cmdp-trigger"
              title="快速搜索与切换工具 (⌘K)"
              aria-label="打开命令面板"
              @click="openCommandPalette"
            >
              <n-icon size="14"><SearchOutline /></n-icon>
              <kbd>⌘K</kbd>
            </button>
          </div>
        </header>

        <div class="wd-scroll">
          <div class="wd-container">
            <!-- Metric KPI Cards -->
            <div class="wd-metrics-grid">
              <div class="wd-metric-card">
                <span>最近响应延时</span>
                <strong>{{ activeMonitor.lastCheckMs ? `${activeMonitor.lastLatencyMs} ms` : "-" }}</strong>
                <small>{{ activeMonitor.lastCheckMs ? `最近探测：${formatRelativeTime(activeMonitor.lastCheckMs)}` : "等待首次探测" }}</small>
              </div>
              <div class="wd-metric-card">
                <span>24 小时可用率</span>
                <strong :class="uptimeClass(activeMonitor.uptime24h)">
                  {{ activeMonitor.uptime24h !== null ? `${activeMonitor.uptime24h}%` : "-" }}
                </strong>
                <small>{{ activeMonitor.avgLatency24h !== null ? `24h 均延 ${activeMonitor.avgLatency24h} ms` : "暂无数据" }}</small>
              </div>
              <div class="wd-metric-card">
                <span>7 天可用率</span>
                <strong :class="uptimeClass(activeMonitor.uptime7d)">
                  {{ activeMonitor.uptime7d !== null ? `${activeMonitor.uptime7d}%` : "-" }}
                </strong>
                <small>探测周期：每 {{ formatInterval(activeMonitor.intervalSeconds) }}</small>
              </div>
              <div class="wd-metric-card">
                <span>TLS 证书剩余</span>
                <strong :class="certDaysClass(activeMonitor.lastCertDays, activeMonitor.tlsWarnDays)">
                  {{ activeMonitor.lastCertDays !== null ? `${activeMonitor.lastCertDays} 天` : "N/A" }}
                </strong>
                <small>
                  {{
                    activeMonitor.lastCertDays !== null
                      ? `≤ ${activeMonitor.tlsWarnDays} 天触发预警`
                      : activeMonitor.type === "tcp"
                        ? "TCP 模式不检证书"
                        : "非 HTTPS 目标"
                  }}
                </small>
              </div>
            </div>

            <!-- Heartbeat Timeline Card -->
            <section class="wd-card">
              <header class="wd-card-head">
                <div>
                  <h3>心跳状态条（最近 60 次）</h3>
                  <small>{{ activeMonitor.lastMessage || "等待下一次探测结果" }}</small>
                </div>
                <span class="wd-legend">
                  <i><b class="dot-up" /> 正常</i>
                  <i><b class="dot-warn" /> 预警</i>
                  <i><b class="dot-down" /> 异常</i>
                </span>
              </header>

              <div class="wd-hb-bar-wrap">
                <div class="wd-hb-bar">
                  <button
                    v-for="(hb, idx) in paddedDetailHeartbeats"
                    :key="idx"
                    type="button"
                    class="wd-hb-pill"
                    :class="[
                      hb ? `is-${hb.status}` : 'is-empty',
                      { 'is-selected': selectedHbIdx === idx && Boolean(hb) },
                    ]"
                    :disabled="!hb"
                    :title="hb ? `${formatExactTime(hb.checkedAtMs)} · ${hb.status.toUpperCase()} · ${hb.latencyMs}ms · ${hb.message}` : '暂无记录'"
                    @click="selectedHbIdx = selectedHbIdx === idx ? null : idx"
                  />
                </div>
              </div>
              <div v-if="selectedHeartbeat" class="wd-inspect-bar">
                <span class="wd-status-pill is-xs" :class="`is-${selectedHeartbeat.status}`">
                  {{ selectedHeartbeat.status === "up" ? "正常" : selectedHeartbeat.status === "degraded" ? "预警" : "异常" }}
                </span>
                <code>{{ formatExactTime(selectedHeartbeat.checkedAtMs) }}</code>
                <strong>{{ selectedHeartbeat.latencyMs }} ms</strong>
                <span class="wd-inspect-msg">{{ selectedHeartbeat.message }}</span>
              </div>
            </section>

            <!-- Latency SVG Chart -->
            <section class="wd-card">
              <header class="wd-card-head">
                <h3>响应延时趋势（ms）</h3>
                <small v-if="chartStats">
                  最小 {{ chartStats.min }} ms · 平均 {{ chartStats.avg }} ms · 最大 {{ chartStats.max }} ms
                </small>
              </header>

              <div v-if="chartPoints.length < 2" class="wd-chart-empty">
                至少需要 2 次探测记录以绘制趋势曲线
              </div>
              <template v-else>
                <div class="wd-chart-wrap">
                  <svg viewBox="0 0 720 176" preserveAspectRatio="xMidYMid meet" class="wd-chart-svg">
                    <defs>
                      <linearGradient id="wdLatGrad" x1="0" y1="0" x2="0" y2="1">
                        <stop offset="0%" stop-color="#2563eb" stop-opacity="0.24" />
                        <stop offset="100%" stop-color="#2563eb" stop-opacity="0.01" />
                      </linearGradient>
                    </defs>
                    <g v-for="tick in chartYTicks" :key="tick.y">
                      <line x1="48" :y1="tick.y" x2="708" :y2="tick.y" stroke="#e2e8f0" stroke-dasharray="4 4" />
                      <text x="42" :y="tick.y + 4" text-anchor="end" font-size="10.5" fill="#64748b" font-family="ui-monospace, SFMono-Regular, Menlo, monospace">
                        {{ tick.label }}
                      </text>
                    </g>
                    <path :d="chartAreaPath" fill="url(#wdLatGrad)" />
                    <path :d="chartLinePath" fill="none" stroke="#2563eb" stroke-width="2" stroke-linejoin="round" stroke-linecap="round" />
                    <g
                      v-for="(pt, i) in chartPoints"
                      :key="i"
                      class="wd-chart-pt"
                      @click="selectedChartIdx = selectedChartIdx === i ? null : i"
                    >
                      <circle :cx="pt.x" :cy="pt.y" r="10" fill="transparent" />
                      <circle
                        :cx="pt.x"
                        :cy="pt.y"
                        :r="selectedChartIdx === i ? 5 : 3.2"
                        :fill="pt.status === 'down' ? '#dc2626' : pt.status === 'degraded' ? '#d97706' : '#2563eb'"
                        :stroke="selectedChartIdx === i ? '#ffffff' : 'none'"
                        :stroke-width="selectedChartIdx === i ? 2 : 0"
                      >
                        <title>{{ `${formatExactTime(pt.ts)} · ${pt.latency}ms · ${pt.status}` }}</title>
                      </circle>
                    </g>
                  </svg>
                </div>
                <div v-if="selectedChartPoint" class="wd-inspect-bar">
                  <span class="wd-status-pill is-xs" :class="`is-${selectedChartPoint.status}`">
                    {{ selectedChartPoint.status === "up" ? "正常" : selectedChartPoint.status === "degraded" ? "预警" : "异常" }}
                  </span>
                  <code>{{ formatExactTime(selectedChartPoint.ts) }}</code>
                  <strong>{{ selectedChartPoint.latency }} ms</strong>
                  <span class="wd-inspect-msg">{{ selectedChartPoint.message }}</span>
                </div>
              </template>
            </section>

            <!-- Recent Checks Log -->
            <section class="wd-card">
              <header class="wd-card-head">
                <h3>最近探测记录</h3>
                <small>保留最近 {{ checks.length }} 条</small>
              </header>

              <div v-if="checks.length === 0" class="wd-chart-empty">暂无历史探测记录</div>
              <div v-else class="wd-table-wrap">
                <table class="wd-table">
                  <thead>
                    <tr>
                      <th>状态</th>
                      <th>时间</th>
                      <th>延时</th>
                      <th>状态码</th>
                      <th>说明</th>
                    </tr>
                  </thead>
                  <tbody>
                    <tr v-for="chk in checks.slice(0, 40)" :key="chk.id">
                      <td>
                        <span class="wd-status-pill is-xs" :class="`is-${chk.status}`">
                          {{ chk.status === "up" ? "正常" : chk.status === "degraded" ? "预警" : "异常" }}
                        </span>
                      </td>
                      <td><code>{{ formatExactTime(chk.checkedAtMs) }}</code></td>
                      <td><code>{{ chk.latencyMs }} ms</code></td>
                      <td><code>{{ chk.statusCode || "-" }}</code></td>
                      <td class="wd-msg-cell">{{ chk.message }}</td>
                    </tr>
                  </tbody>
                </table>
              </div>
            </section>
          </div>
        </div>
      </template>
    </main>

    <!-- Create / Edit Monitor Modal -->
    <n-modal
      v-model:show="editorVisible"
      preset="card"
      class="wd-editor-modal"
      :title="editingId ? '编辑监控项' : '新建监控项'"
      :bordered="false"
    >
      <div class="wd-form">
        <div class="wd-form-grid-2">
          <div class="wd-field">
            <label>名称</label>
            <n-input v-model:value="form.name" size="small" placeholder="例如：主站 API、家宽 SSH、HTTPS 证书" />
          </div>
          <div class="wd-field">
            <label>探测类型</label>
            <n-select v-model:value="form.type" size="small" :options="PROBE_TYPE_OPTIONS" />
          </div>
        </div>

        <div class="wd-field">
          <label>探测目标</label>
          <n-input
            v-model:value="form.target"
            size="small"
            :placeholder="form.type === 'http' ? 'https://api.example.com/health' : form.type === 'tcp' ? '192.168.1.10:22' : 'example.com:443'"
          />
        </div>

        <div class="wd-form-grid-3">
          <div class="wd-field">
            <label>探测周期</label>
            <n-select v-model:value="form.intervalSeconds" size="small" :options="INTERVAL_OPTIONS" />
          </div>
          <div class="wd-field">
            <label>超时（秒）</label>
            <n-input-number v-model:value="form.timeoutSeconds" size="small" :min="2" :max="30" :show-button="false" />
          </div>
          <div class="wd-field">
            <label>证书过期预警（天）</label>
            <n-input-number v-model:value="form.tlsWarnDays" size="small" :min="1" :max="180" :show-button="false" />
          </div>
        </div>

        <div v-if="form.type === 'http'" class="wd-form-grid-2">
          <div class="wd-field">
            <label>期望 HTTP 状态码（0 = 任意 2xx/3xx）</label>
            <n-input-number v-model:value="form.expectedStatus" size="small" :min="0" :max="599" :show-button="false" />
          </div>
          <div class="wd-field">
            <label>响应体关键词断言（可选）</label>
            <n-input v-model:value="form.keyword" size="small" placeholder='例如："ok":true' />
          </div>
        </div>

        <div v-if="form.type === 'http'" class="wd-switch-row">
          <n-switch v-model:value="form.verifyTls" size="small" />
          <span>校验证书有效性（自签名测试站点可关闭）</span>
        </div>

        <div class="wd-divider" />

        <div class="wd-switch-row">
          <n-switch v-model:value="form.alertEnabled" size="small" />
          <strong>启用 Webhook 故障与恢复告警</strong>
        </div>

        <template v-if="form.alertEnabled">
          <div class="wd-form-grid-2">
            <div class="wd-field">
              <label>通知渠道格式</label>
              <n-select v-model:value="form.alertChannel" size="small" :options="ALERT_CHANNEL_OPTIONS" />
            </div>
            <div class="wd-field">
              <label>连续失败几次后告警</label>
              <n-input-number v-model:value="form.alertFailThreshold" size="small" :min="1" :max="20" :show-button="false" />
            </div>
          </div>

          <div class="wd-field">
            <label>Webhook 回调 URL（也可填本站 Webhook 抓包盒地址测试）</label>
            <div class="wd-webhook-row">
              <n-input v-model:value="form.alertWebhookUrl" size="small" placeholder="https://open.feishu.cn/open-apis/bot/v2/hook/..." />
              <n-button size="small" secondary :loading="testingAlert" :disabled="!form.alertWebhookUrl.trim()" @click="handleTestAlert">
                测试推送
              </n-button>
            </div>
          </div>
        </template>

        <div class="wd-form-actions">
          <n-button size="small" quaternary @click="editorVisible = false">取消</n-button>
          <n-button size="small" type="primary" :loading="savingMonitor" @click="submitMonitor">
            {{ editingId ? "保存修改" : "创建并立即探测" }}
          </n-button>
        </div>
      </div>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import {
  AddOutline,
  ChevronBackOutline,
  CreateOutline,
  FlashOutline,
  HomeOutline,
  MenuOutline,
  NotificationsOutline,
  PulseOutline,
  SearchOutline,
  TrashOutline,
} from "@vicons/ionicons5";
import {
  NButton,
  NIcon,
  NInput,
  NInputNumber,
  NModal,
  NPopconfirm,
  NSelect,
  NSpin,
  NSwitch,
  useMessage,
} from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref } from "vue";
import { RouterLink } from "vue-router";
import {
  createWatchdogMonitor,
  deleteWatchdogMonitor,
  fetchWatchdogMonitorDetail,
  fetchWatchdogMonitors,
  sendWatchdogTestAlert,
  triggerWatchdogCheckNow,
  updateWatchdogMonitor,
  type WatchdogAlertChannel,
  type WatchdogCheckEntry,
  type WatchdogHeartbeat,
  type WatchdogMonitor,
  type WatchdogProbeType,
} from "@/api";

const PROBE_TYPE_OPTIONS = [
  { label: "HTTP / HTTPS 接口（含证书检测）", value: "http" },
  { label: "TCP 端口连通性", value: "tcp" },
  { label: "TLS / SSL 证书到期监控", value: "tls" },
];

const INTERVAL_OPTIONS = [
  { label: "每 15 秒", value: 15 },
  { label: "每 30 秒", value: 30 },
  { label: "每 1 分钟", value: 60 },
  { label: "每 5 分钟", value: 300 },
  { label: "每 15 分钟", value: 900 },
  { label: "每 1 小时", value: 3600 },
];

const ALERT_CHANNEL_OPTIONS = [
  { label: "通用 JSON Webhook", value: "generic" },
  { label: "飞书机器人", value: "feishu" },
  { label: "钉钉机器人", value: "dingtalk" },
  { label: "Slack Incoming Webhook", value: "slack" },
  { label: "Bark iOS 推送", value: "bark" },
];

const message = useMessage();

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

const isMobile = ref(false);
const showSidebar = ref(false);
let mobileMql: MediaQueryList | null = null;

const wsConnected = ref(false);
let ws: WebSocket | null = null;
let wsPingTimer: number | undefined;
let wsReconnectTimer: number | undefined;
let reconnectAttempt = 0;
let unmounted = false;

const monitors = ref<WatchdogMonitor[]>([]);
const loadingList = ref(true);
const searchQuery = ref("");
const activeMonitorId = ref("");
const checks = ref<WatchdogCheckEntry[]>([]);
const checkingNow = ref(false);
const selectedHbIdx = ref<number | null>(null);
const selectedChartIdx = ref<number | null>(null);

const editorVisible = ref(false);
const editingId = ref("");
const savingMonitor = ref(false);
const testingAlert = ref(false);

const form = reactive({
  name: "",
  type: "http" as WatchdogProbeType,
  target: "",
  enabled: true,
  intervalSeconds: 60,
  timeoutSeconds: 10,
  expectedStatus: 0,
  keyword: "",
  verifyTls: true,
  tlsWarnDays: 14,
  alertEnabled: false,
  alertFailThreshold: 2,
  alertChannel: "generic" as WatchdogAlertChannel,
  alertWebhookUrl: "",
});

const nowTick = ref(Date.now());
let clockTimer: number | undefined;

const counts = computed(() => {
  let up = 0;
  let degraded = 0;
  let down = 0;
  let paused = 0;
  let unknown = 0;
  for (const m of monitors.value) {
    if (!m.enabled) {
      paused++;
    } else if (m.currentStatus === "up") {
      up++;
    } else if (m.currentStatus === "degraded") {
      degraded++;
    } else if (m.currentStatus === "down") {
      down++;
    } else {
      unknown++;
    }
  }
  return { up, degraded, down, paused, unknown };
});

const filteredMonitors = computed(() => {
  const q = searchQuery.value.trim().toLowerCase();
  if (!q) return monitors.value;
  return monitors.value.filter(
    (m) => m.name.toLowerCase().includes(q) || m.target.toLowerCase().includes(q) || m.type.includes(q),
  );
});

const activeMonitor = computed(() => monitors.value.find((m) => m.id === activeMonitorId.value) ?? null);

function padHeartbeats(list: WatchdogHeartbeat[], total: number): Array<WatchdogHeartbeat | null> {
  const slice = list.slice(-total);
  const pad = Math.max(0, total - slice.length);
  return [...Array<null>(pad).fill(null), ...slice];
}

const paddedDetailHeartbeats = computed(() => {
  const chronological = [...checks.value].slice(0, 60).reverse();
  const pad = Math.max(0, 60 - chronological.length);
  return [...Array<null>(pad).fill(null), ...chronological];
});

const selectedHeartbeat = computed(() => {
  if (selectedHbIdx.value === null) return null;
  return paddedDetailHeartbeats.value[selectedHbIdx.value] ?? null;
});

const chartChronological = computed(() => [...checks.value].slice(0, 50).reverse());

const chartStats = computed(() => {
  const valid = chartChronological.value.filter((c) => c.latencyMs >= 0).map((c) => c.latencyMs);
  if (valid.length === 0) return null;
  const min = Math.min(...valid);
  const max = Math.max(...valid);
  const avg = Math.round(valid.reduce((a, b) => a + b, 0) / valid.length);
  return { min, max, avg };
});

const chartMaxLat = computed(() => Math.max(10, ...chartChronological.value.map((c) => c.latencyMs)));

const chartYTicks = computed(() => {
  const max = chartMaxLat.value;
  return [
    { y: 20, label: `${max}` },
    { y: 88, label: `${Math.round(max / 2)}` },
    { y: 156, label: "0" },
  ];
});

const chartPoints = computed(() => {
  const list = chartChronological.value;
  if (list.length < 2) return [];
  const maxLat = chartMaxLat.value;
  const leftPad = 48;
  const rightPad = 12;
  const usableW = 720 - leftPad - rightPad;
  const topPad = 20;
  const bottomY = 156;
  const usableH = bottomY - topPad;
  return list.map((c, idx) => {
    const x = leftPad + (idx / (list.length - 1)) * usableW;
    const y = topPad + usableH - (Math.max(0, c.latencyMs) / maxLat) * usableH;
    return { x, y, latency: c.latencyMs, status: c.status, ts: c.checkedAtMs, message: c.message };
  });
});

const selectedChartPoint = computed(() => {
  if (selectedChartIdx.value === null) return null;
  return chartPoints.value[selectedChartIdx.value] ?? null;
});

const chartLinePath = computed(() => {
  const pts = chartPoints.value;
  if (pts.length < 2) return "";
  return pts.map((p, i) => `${i === 0 ? "M" : "L"}${p.x.toFixed(1)},${p.y.toFixed(1)}`).join(" ");
});

const chartAreaPath = computed(() => {
  const pts = chartPoints.value;
  if (pts.length < 2) return "";
  const first = pts[0];
  const last = pts[pts.length - 1];
  return `${chartLinePath.value} L${last.x.toFixed(1)},156 L${first.x.toFixed(1)},156 Z`;
});

function upsertMonitor(mon: WatchdogMonitor) {
  const idx = monitors.value.findIndex((m) => m.id === mon.id);
  if (idx >= 0) monitors.value[idx] = mon;
  else monitors.value = [mon, ...monitors.value];
}

async function loadMonitors(preserve = true) {
  loadingList.value = true;
  try {
    const res = await fetchWatchdogMonitors();
    monitors.value = res.monitors || [];
    if (preserve && activeMonitorId.value && monitors.value.some((m) => m.id === activeMonitorId.value)) {
      await loadDetail(activeMonitorId.value);
    } else if (monitors.value.length > 0) {
      await selectMonitor(monitors.value[0].id);
    } else {
      activeMonitorId.value = "";
      checks.value = [];
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "加载监控列表失败");
  } finally {
    loadingList.value = false;
  }
}

async function selectMonitor(id: string) {
  activeMonitorId.value = id;
  selectedHbIdx.value = null;
  selectedChartIdx.value = null;
  if (isMobile.value) showSidebar.value = false;
  await loadDetail(id);
}

async function loadDetail(id: string) {
  if (!id) return;
  try {
    const res = await fetchWatchdogMonitorDetail(id, 80);
    if (res.monitor) upsertMonitor(res.monitor);
    checks.value = res.checks || [];
  } catch (error) {
    message.error(error instanceof Error ? error.message : "加载探测记录失败");
  }
}

function openCreateModal() {
  editingId.value = "";
  form.name = "";
  form.type = "http";
  form.target = "";
  form.enabled = true;
  form.intervalSeconds = 60;
  form.timeoutSeconds = 10;
  form.expectedStatus = 0;
  form.keyword = "";
  form.verifyTls = true;
  form.tlsWarnDays = 14;
  form.alertEnabled = false;
  form.alertFailThreshold = 2;
  form.alertChannel = "generic";
  form.alertWebhookUrl = "";
  editorVisible.value = true;
}

function openEditModal(mon: WatchdogMonitor) {
  editingId.value = mon.id;
  form.name = mon.name;
  form.type = mon.type;
  form.target = mon.target;
  form.enabled = mon.enabled;
  form.intervalSeconds = mon.intervalSeconds;
  form.timeoutSeconds = mon.timeoutSeconds;
  form.expectedStatus = mon.expectedStatus;
  form.keyword = mon.keyword;
  form.verifyTls = mon.verifyTls;
  form.tlsWarnDays = mon.tlsWarnDays;
  form.alertEnabled = mon.alertEnabled;
  form.alertFailThreshold = mon.alertFailThreshold;
  form.alertChannel = mon.alertChannel;
  form.alertWebhookUrl = mon.alertWebhookUrl;
  editorVisible.value = true;
}

async function submitMonitor() {
  const target = form.target.trim();
  if (!target) {
    message.warning("请填写探测目标地址");
    return;
  }
  if (form.type === "tcp") {
    const lastColon = target.lastIndexOf(":");
    const hostPart = lastColon > 0 ? target.slice(0, lastColon).trim() : "";
    const portNum = lastColon > 0 ? Number(target.slice(lastColon + 1).trim()) : NaN;
    if (!hostPart || !Number.isInteger(portNum) || portNum < 1 || portNum > 65535) {
      message.warning("TCP 目标请使用 主机:端口 格式（端口 1~65535），如 192.168.1.10:22");
      return;
    }
  }
  if (form.alertEnabled) {
    const webhookUrl = form.alertWebhookUrl.trim();
    if (!webhookUrl) {
      message.warning("启用告警时请填写 Webhook 回调 URL");
      return;
    }
    try {
      const parsed = new URL(webhookUrl);
      if (parsed.protocol !== "http:" && parsed.protocol !== "https:") {
        message.warning("Webhook 回调 URL 必须以 http:// 或 https:// 开头");
        return;
      }
    } catch {
      message.warning("请输入合法的 Webhook 回调 URL");
      return;
    }
  }
  savingMonitor.value = true;
  try {
    const payload = {
      name: form.name.trim(),
      type: form.type,
      target: form.target.trim(),
      enabled: form.enabled,
      intervalSeconds: form.intervalSeconds,
      timeoutSeconds: form.timeoutSeconds,
      expectedStatus: form.expectedStatus,
      keyword: form.keyword.trim(),
      verifyTls: form.verifyTls,
      tlsWarnDays: form.tlsWarnDays,
      alertEnabled: form.alertEnabled,
      alertFailThreshold: form.alertFailThreshold,
      alertChannel: form.alertChannel,
      alertWebhookUrl: form.alertWebhookUrl.trim(),
    };

    if (editingId.value) {
      const res = await updateWatchdogMonitor(editingId.value, payload);
      if (res.monitor) upsertMonitor(res.monitor);
      editorVisible.value = false;
      message.success("监控配置已更新");
    } else {
      const res = await createWatchdogMonitor(payload);
      editorVisible.value = false;
      if (res.monitor) {
        upsertMonitor(res.monitor);
        await selectMonitor(res.monitor.id);
        message.success("监控项已创建，正在执行首次探测");
      }
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "保存失败");
  } finally {
    savingMonitor.value = false;
  }
}

async function toggleEnabled(val: boolean) {
  if (!activeMonitor.value) return;
  try {
    const res = await updateWatchdogMonitor(activeMonitor.value.id, { enabled: val });
    if (res.monitor) upsertMonitor(res.monitor);
    message.success(val ? "已恢复定时探测" : "已暂停探测");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "操作失败");
  }
}

async function handleCheckNow() {
  if (!activeMonitor.value || checkingNow.value) return;
  checkingNow.value = true;
  try {
    const res = await triggerWatchdogCheckNow(activeMonitor.value.id);
    if (res.monitor) upsertMonitor(res.monitor);
    if (res.check && !checks.value.some((c) => c.id === res.check.id)) {
      checks.value = [res.check, ...checks.value].slice(0, 80);
    }
    message.success(`探测完成：${res.check.message} (${res.check.latencyMs}ms)`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "立即探测失败");
  } finally {
    checkingNow.value = false;
  }
}

async function handleDelete(id: string) {
  try {
    await deleteWatchdogMonitor(id);
    monitors.value = monitors.value.filter((m) => m.id !== id);
    if (activeMonitorId.value === id) {
      if (monitors.value.length > 0) await selectMonitor(monitors.value[0].id);
      else {
        activeMonitorId.value = "";
        checks.value = [];
      }
    }
    message.success("已删除监控项");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "删除失败");
  }
}

async function handleTestAlert() {
  if (!form.alertWebhookUrl.trim() || testingAlert.value) return;
  testingAlert.value = true;
  try {
    const res = await sendWatchdogTestAlert(form.alertChannel, form.alertWebhookUrl.trim());
    if (res.ok) message.success(`测试告警推送成功（HTTP ${res.statusCode}）`);
    else message.warning(`目标返回 HTTP ${res.statusCode}，请检查 Webhook 地址`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "测试告警推送失败");
  } finally {
    testingAlert.value = false;
  }
}

function connectWebSocket() {
  if (unmounted) return;
  cleanupWebSocket();

  const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  const socket = new WebSocket(`${protocol}//${window.location.host}/api/tools/watchdog/ws`);
  ws = socket;

  socket.onopen = () => {
    wsConnected.value = true;
    const wasReconnect = reconnectAttempt > 0;
    reconnectAttempt = 0;
    if (wasReconnect) void loadMonitors(true);
    wsPingTimer = window.setInterval(() => {
      if (socket.readyState === WebSocket.OPEN) socket.send("ping");
    }, 25000);
  };

  socket.onmessage = (event) => {
    try {
      const msg = JSON.parse(String(event.data || "{}"));
      if (msg.type === "checked" && msg.monitor) {
        const mon = msg.monitor as WatchdogMonitor;
        upsertMonitor(mon);
        if (mon.id === activeMonitorId.value && msg.check) {
          const chk = msg.check as WatchdogCheckEntry;
          if (!checks.value.some((c) => c.id === chk.id)) {
            checks.value = [chk, ...checks.value].slice(0, 80);
          }
        }
      } else if (msg.type === "monitor_saved" && msg.monitor) {
        upsertMonitor(msg.monitor as WatchdogMonitor);
      } else if (msg.type === "monitor_deleted" && msg.id) {
        monitors.value = monitors.value.filter((m) => m.id !== msg.id);
        if (activeMonitorId.value === msg.id) {
          checks.value = [];
          selectedHbIdx.value = null;
          selectedChartIdx.value = null;
          if (monitors.value.length > 0) {
            void selectMonitor(monitors.value[0].id);
          } else {
            activeMonitorId.value = "";
          }
        }
      }
    } catch {
      // ignore
    }
  };

  socket.onclose = () => {
    wsConnected.value = false;
    if (wsPingTimer !== undefined) {
      window.clearInterval(wsPingTimer);
      wsPingTimer = undefined;
    }
    if (!unmounted) {
      reconnectAttempt += 1;
      const delay = Math.min(1000 * Math.pow(1.6, Math.min(reconnectAttempt, 6)), 12000);
      wsReconnectTimer = window.setTimeout(connectWebSocket, delay);
    }
  };

  socket.onerror = () => socket.close();
}

function cleanupWebSocket() {
  if (wsPingTimer !== undefined) {
    window.clearInterval(wsPingTimer);
    wsPingTimer = undefined;
  }
  if (wsReconnectTimer !== undefined) {
    window.clearTimeout(wsReconnectTimer);
    wsReconnectTimer = undefined;
  }
  if (ws) {
    ws.onopen = null;
    ws.onmessage = null;
    ws.onclose = null;
    ws.onerror = null;
    ws.close();
    ws = null;
  }
}

function statusDotClass(mon: WatchdogMonitor): string {
  if (!mon.enabled) return "is-paused";
  return `is-${mon.currentStatus}`;
}

function statusPillClass(mon: WatchdogMonitor): string {
  if (!mon.enabled) return "is-paused";
  return `is-${mon.currentStatus}`;
}

function statusLabel(mon: WatchdogMonitor): string {
  if (!mon.enabled) return "已暂停";
  if (mon.currentStatus === "up") return "运行正常";
  if (mon.currentStatus === "degraded") return "预警状态";
  if (mon.currentStatus === "down") return "异常离线";
  return "等待探测";
}

function uptimeClass(val: number | null): string {
  if (val === null) return "";
  if (val >= 99.5) return "t-up";
  if (val >= 95) return "t-warn";
  return "t-down";
}

function certDaysClass(days: number | null, warnDays: number): string {
  if (days === null) return "";
  if (days <= 0) return "t-down";
  if (days <= warnDays) return "t-warn";
  return "t-up";
}

function formatInterval(sec: number): string {
  if (sec < 60) return `${sec} 秒`;
  if (sec < 3600) return `${Math.round(sec / 60)} 分钟`;
  return `${Math.round(sec / 3600)} 小时`;
}

function formatRelativeTime(tsMs: number): string {
  const diff = Math.max(0, Math.floor((nowTick.value - tsMs) / 1000));
  if (diff < 5) return "刚刚";
  if (diff < 60) return `${diff} 秒前`;
  const min = Math.floor(diff / 60);
  if (min < 60) return `${min} 分钟前`;
  const hr = Math.floor(min / 60);
  if (hr < 24) return `${hr} 小时前`;
  return new Date(tsMs).toLocaleDateString();
}

function formatExactTime(tsMs: number): string {
  return new Date(tsMs).toLocaleString();
}

function handleMobileChange(e: MediaQueryListEvent) {
  isMobile.value = e.matches;
  if (!e.matches) showSidebar.value = false;
}

onMounted(() => {
  mobileMql = window.matchMedia("(max-width: 900px)");
  isMobile.value = mobileMql.matches;
  mobileMql.addEventListener("change", handleMobileChange);
  void loadMonitors(false);
  connectWebSocket();
  clockTimer = window.setInterval(() => {
    nowTick.value = Date.now();
  }, 10000);
});

onBeforeUnmount(() => {
  unmounted = true;
  mobileMql?.removeEventListener("change", handleMobileChange);
  cleanupWebSocket();
  if (clockTimer !== undefined) window.clearInterval(clockTimer);
});
</script>

<style scoped>
.wd-workspace {
  position: relative;
  display: flex;
  width: 100%;
  height: 100dvh;
  padding-top: env(safe-area-inset-top, 0px);
  background: #ffffff;
  color: #172632;
  overflow: hidden;
}

.wd-backdrop {
  position: fixed;
  inset: 0;
  z-index: 40;
  background: rgba(15, 23, 42, 0.36);
}

.wd-sidebar {
  width: 300px;
  flex: 0 0 300px;
  display: flex;
  flex-direction: column;
  background: #ffffff;
  border-right: 1px solid #e2e8f0;
  z-index: 50;
}

.wd-workspace.is-mobile .wd-sidebar {
  position: fixed;
  top: 0;
  bottom: 0;
  left: 0;
  padding-top: env(safe-area-inset-top, 0px);
  transform: translateX(-100%);
  transition: transform 180ms ease;
}

.wd-workspace.is-mobile .wd-sidebar.is-open {
  transform: translateX(0);
}

.wd-sidebar-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 12px 12px 10px;
  border-bottom: 1px solid #eef2f6;
}

.wd-home-link {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 4px 8px 4px 4px;
  border-radius: 7px;
  color: #334155;
  font-size: 13px;
  font-weight: 700;
  text-decoration: none;
}

.wd-home-link:hover {
  background: #f1f5f9;
}

.wd-head-right {
  display: inline-flex;
  align-items: center;
  gap: 8px;
}

.wd-ws-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
}

.wd-ws-dot.is-on {
  background: #16a34a;
  box-shadow: 0 0 0 3px rgba(22, 163, 74, 0.16);
}

.wd-ws-dot.is-off {
  background: #d97706;
}

.wd-kpi-strip {
  display: grid;
  grid-template-columns: repeat(4, 1fr);
  gap: 6px;
  padding: 10px 10px 6px;
}

.wd-kpi-strip.has-unknown {
  grid-template-columns: repeat(5, 1fr);
  gap: 4px;
}

.wd-kpi-chip {
  padding: 6px 4px;
  border-radius: 8px;
  text-align: center;
  display: grid;
  gap: 1px;
}

.wd-kpi-chip strong {
  font-size: 15px;
  line-height: 1.1;
}

.wd-kpi-chip span {
  font-size: 10.5px;
  font-weight: 600;
}

.wd-kpi-chip.is-up { background: rgba(22, 163, 74, 0.1); color: #15803d; }
.wd-kpi-chip.is-warn { background: rgba(217, 119, 6, 0.12); color: #b45309; }
.wd-kpi-chip.is-down { background: rgba(220, 38, 38, 0.11); color: #b91c1c; }
.wd-kpi-chip.is-pending { background: rgba(37, 99, 235, 0.1); color: #1d4ed8; }
.wd-kpi-chip.is-muted { background: #f1f5f9; color: #64748b; }

.wd-sidebar-search {
  padding: 4px 10px 8px;
}

.wd-sidebar-empty {
  padding: 28px 16px;
  text-align: center;
  color: #64748b;
  font-size: 13px;
  display: grid;
  justify-items: center;
  gap: 10px;
}

.wd-mon-list {
  flex: 1;
  overflow-y: auto;
  padding: 2px 8px 14px;
  display: grid;
  align-content: start;
  gap: 6px;
}

.wd-mon-card {
  display: grid;
  gap: 5px;
  padding: 9px 10px;
  border-radius: 10px;
  border: 1px solid #eef2f6;
  background: #fafcff;
  cursor: pointer;
  transition: 120ms ease;
}

.wd-mon-card:hover {
  border-color: #cbd5e1;
  background: #ffffff;
}

.wd-mon-card.is-active {
  border-color: rgba(37, 99, 235, 0.42);
  background: #eff6ff;
}

.wd-mon-card.is-paused {
  opacity: 0.65;
}

.wd-mon-top {
  display: flex;
  align-items: center;
  gap: 6px;
  min-width: 0;
}

.wd-status-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  flex: 0 0 auto;
}

.wd-status-dot.is-up { background: #16a34a; }
.wd-status-dot.is-degraded { background: #d97706; }
.wd-status-dot.is-down { background: #dc2626; }
.wd-status-dot.is-unknown,
.wd-status-dot.is-paused { background: #94a3b8; }

.wd-mon-name {
  flex: 1;
  min-width: 0;
  font-size: 13px;
  color: #0f172a;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.wd-uptime-badge {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11.5px;
  font-weight: 700;
}

.wd-mon-sub {
  display: flex;
  align-items: center;
  gap: 6px;
  font-size: 11px;
  color: #64748b;
  min-width: 0;
}

.wd-type-tag {
  padding: 0 4px;
  border-radius: 4px;
  background: rgba(15, 23, 42, 0.06);
  color: #475569;
  font-weight: 700;
  font-size: 10px;
}

.wd-mon-target {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.wd-mon-lat {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.wd-mini-hb {
  display: grid;
  grid-template-columns: repeat(24, 1fr);
  gap: 2px;
  height: 12px;
}

.wd-hb-tick {
  border-radius: 2px;
  background: #e2e8f0;
}

.wd-hb-tick.is-up { background: #22c55e; }
.wd-hb-tick.is-degraded { background: #f59e0b; }
.wd-hb-tick.is-down { background: #ef4444; }

/* Main Detail Area */
.wd-main {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
  background: #f1f5f9;
}

.wd-empty-bar-title {
  font-size: 14.5px;
  color: #0f172a;
}

.wd-welcome {
  flex: 1;
  display: grid;
  place-items: center;
  padding: 24px;
}

.wd-welcome-card {
  max-width: 500px;
  padding: 32px;
  border-radius: 16px;
  border: 1px solid #e2e8f0;
  background: #ffffff;
  text-align: center;
  display: grid;
  justify-items: center;
  gap: 12px;
}

.wd-welcome-icon {
  color: #16a34a;
}

.wd-welcome-card h2 {
  margin: 0;
  font-size: 20px;
}

.wd-welcome-card p {
  margin: 0;
  font-size: 13.5px;
  color: #526577;
  line-height: 1.65;
}

.wd-topbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  flex-wrap: wrap;
  padding: 11px 18px;
  background: #ffffff;
  border-bottom: 1px solid #e2e8f0;
}

.wd-topbar-left,
.wd-topbar-actions {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.wd-menu-btn {
  width: 32px;
  height: 32px;
  display: grid;
  place-items: center;
  border: 1px solid #dbe4ee;
  border-radius: 7px;
  background: #f8fafc;
  color: #334155;
  cursor: pointer;
}

.wd-title-block {
  display: grid;
  gap: 2px;
}

.wd-title-row {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.wd-title-row h2 {
  margin: 0;
  font-size: 16.5px;
  color: #0f172a;
}

.wd-target-code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12px;
  color: #64748b;
  word-break: break-all;
}

.wd-status-pill {
  padding: 2px 9px;
  border-radius: 999px;
  font-size: 11.5px;
  font-weight: 700;
}

.wd-status-pill.is-xs {
  padding: 1px 7px;
  font-size: 11px;
}

.wd-status-pill.is-up { background: rgba(22, 163, 74, 0.14); color: #15803d; }
.wd-status-pill.is-degraded { background: rgba(217, 119, 6, 0.15); color: #b45309; }
.wd-status-pill.is-down { background: rgba(220, 38, 38, 0.14); color: #b91c1c; }
.wd-status-pill.is-unknown,
.wd-status-pill.is-paused { background: #e2e8f0; color: #475569; }

.wd-type-pill {
  padding: 1px 7px;
  border-radius: 5px;
  background: #eff6ff;
  color: #1d4ed8;
  font-size: 11px;
  font-weight: 700;
}

.wd-alert-pill {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 1px 8px;
  border-radius: 999px;
  background: #f1f5f9;
  color: #475569;
  font-size: 11px;
  font-weight: 600;
}

.wd-alert-pill.is-firing {
  background: rgba(220, 38, 38, 0.14);
  color: #b91c1c;
}

.wd-scroll {
  flex: 1;
  overflow-y: auto;
  padding: 16px 18px 28px;
}

.wd-container {
  max-width: 980px;
  margin: 0 auto;
  display: grid;
  gap: 14px;
}

.wd-metrics-grid {
  display: grid;
  grid-template-columns: repeat(4, minmax(0, 1fr));
  gap: 10px;
}

.wd-metric-card {
  padding: 13px 15px;
  border-radius: 12px;
  border: 1px solid #e2e8f0;
  background: #ffffff;
  display: grid;
  gap: 4px;
}

.wd-metric-card span {
  font-size: 12px;
  color: #64748b;
  font-weight: 600;
}

.wd-metric-card strong {
  font-size: 21px;
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.wd-metric-card small {
  font-size: 11.5px;
  color: #64748b;
}

.t-up { color: #15803d !important; }
.t-warn { color: #b45309 !important; }
.t-down { color: #dc2626 !important; }

.wd-card {
  padding: 15px 17px;
  border-radius: 12px;
  border: 1px solid #e2e8f0;
  background: #ffffff;
  display: grid;
  gap: 12px;
}

.wd-card-head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.wd-card-head h3 {
  margin: 0;
  font-size: 14px;
  color: #0f172a;
}

.wd-card-head small {
  display: block;
  margin-top: 2px;
  font-size: 12px;
  color: #64748b;
}

.wd-legend {
  display: inline-flex;
  gap: 10px;
  font-size: 11.5px;
  color: #64748b;
}

.wd-legend i {
  font-style: normal;
  display: inline-flex;
  align-items: center;
  gap: 4px;
}

.wd-legend b {
  width: 8px;
  height: 8px;
  border-radius: 2px;
  display: inline-block;
}

.dot-up { background: #22c55e; }
.dot-warn { background: #f59e0b; }
.dot-down { background: #ef4444; }

.wd-hb-bar-wrap {
  overflow-x: auto;
  -webkit-overflow-scrolling: touch;
  padding: 3px 0;
}

.wd-hb-bar {
  display: grid;
  grid-template-columns: repeat(60, minmax(6px, 1fr));
  gap: 3px;
  height: 30px;
}

.wd-hb-pill {
  padding: 0;
  border: 0;
  border-radius: 4px;
  background: #e2e8f0;
  cursor: pointer;
  transition: transform 100ms ease, box-shadow 100ms ease;
}

.wd-hb-pill:disabled {
  cursor: default;
}

.wd-hb-pill:not(:disabled):hover,
.wd-hb-pill.is-selected {
  transform: scaleY(1.14);
  box-shadow: 0 0 0 2px rgba(37, 99, 235, 0.45);
}

.wd-hb-pill.is-up { background: #22c55e; }
.wd-hb-pill.is-degraded { background: #f59e0b; }
.wd-hb-pill.is-down { background: #ef4444; }

.wd-inspect-bar {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 8px;
  padding: 7px 10px;
  border-radius: 8px;
  background: #f8fafc;
  border: 1px solid #e2e8f0;
  font-size: 12px;
  color: #334155;
}

.wd-inspect-bar code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #475569;
}

.wd-inspect-msg {
  color: #64748b;
  word-break: break-word;
}

.wd-chart-empty {
  padding: 24px 12px;
  text-align: center;
  font-size: 13px;
  color: #94a3b8;
}

.wd-chart-wrap {
  width: 100%;
  overflow-x: auto;
  -webkit-overflow-scrolling: touch;
}

.wd-chart-svg {
  width: 100%;
  height: auto;
  min-height: 130px;
  max-height: 200px;
  display: block;
}

.wd-chart-pt {
  cursor: pointer;
}

.wd-table-wrap {
  width: 100%;
  overflow-x: auto;
  -webkit-overflow-scrolling: touch;
}

.wd-table {
  width: 100%;
  min-width: 540px;
  border-collapse: collapse;
  font-size: 12.5px;
}

.wd-table th,
.wd-table td {
  padding: 8px 8px;
  border-bottom: 1px solid #f1f5f9;
  text-align: left;
}

.wd-table th {
  font-size: 11.5px;
  color: #64748b;
  background: #f8fafc;
}

.wd-msg-cell {
  color: #334155;
  word-break: break-word;
}

.wd-editor-modal {
  width: min(560px, 94vw);
}

.wd-form {
  display: grid;
  gap: 12px;
}

.wd-form-grid-2 {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 10px;
}

.wd-form-grid-3 {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 10px;
}

.wd-field {
  display: grid;
  gap: 5px;
  min-width: 0;
}

.wd-field label {
  font-size: 12px;
  font-weight: 600;
  color: #475569;
}

.wd-switch-row {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12.5px;
  color: #334155;
}

.wd-divider {
  height: 1px;
  background: #e2e8f0;
}

.wd-webhook-row {
  display: flex;
  gap: 8px;
}

.wd-form-actions {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
  margin-top: 4px;
}

@media (max-width: 900px) {
  .wd-topbar {
    padding: 10px 12px;
  }

  .wd-menu-btn {
    width: 34px;
    height: 34px;
  }

  .wd-scroll {
    padding: 12px 12px 24px;
  }

  .wd-metrics-grid {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }

  .wd-form-grid-2,
  .wd-form-grid-3 {
    grid-template-columns: 1fr;
  }

  .wd-hb-bar {
    min-width: 480px;
    gap: 2px;
  }
}
</style>
