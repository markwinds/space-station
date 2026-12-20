<template>
  <div class="ns-workspace" :class="{ 'is-mobile': isMobile }">
    <div
      v-if="isMobile && showSidebar"
      class="ns-mobile-backdrop"
      @click="showSidebar = false"
    />

    <!-- Left Sidebar (unified with NetDebugSidebar) -->
    <aside v-show="showSidebar" class="ns-sidebar" :class="{ 'is-drawer': isMobile }">
      <div class="ns-sidebar-top">
        <button type="button" class="ns-home-logo" title="返回工作台" aria-label="返回工作台" @click="goHome">
          <img src="/pwa-icon-192.png" alt="Space Station" />
        </button>
        <div class="ns-brand-meta">
          <strong class="ns-brand-title">网络扫描</strong>
          <small>{{ scanning ? `扫描中 ${progress}%` : results.length ? `${reachableResults.length} 台在线` : "局域网与端口发现" }}</small>
        </div>
        <button
          v-if="!isMobile"
          type="button"
          class="ns-collapse-btn"
          title="收起侧栏"
          aria-label="收起侧栏"
          @click="showSidebar = false"
        >
          <SidebarToggleIcon />
        </button>
        <button v-else type="button" class="ns-close-drawer" aria-label="关闭侧栏" @click="showSidebar = false">
          ×
        </button>
      </div>

      <div class="ns-sidebar-scroll">
        <!-- Local Subnets -->
        <div class="ns-side-section">
          <div class="ns-side-heading">
            <span>本机网段</span>
            <button type="button" class="ns-side-link" :disabled="scanning" @click="refreshInterfaces">
              刷新
            </button>
          </div>
          <div v-if="localInterfaces.length === 0" class="ns-side-empty">未检测到活跃网卡</div>
          <div v-else class="ns-side-list">
            <button
              v-for="iface in localInterfaces"
              :key="iface.cidr"
              type="button"
              class="ns-side-item"
              :class="{ active: targetInput.trim() === iface.cidr }"
              :disabled="scanning"
              @click="selectTarget(iface.cidr)"
            >
              <span class="ns-iface-badge">{{ iface.name }}</span>
              <span class="ns-side-main">
                <strong>{{ iface.cidr }}</strong>
                <small>本机 {{ iface.ip }}</small>
              </span>
            </button>
          </div>
        </div>

        <!-- Recent Targets -->
        <div v-if="filteredRecentTargets.length > 0" class="ns-side-section">
          <div class="ns-side-heading">
            <span>最近扫描</span>
          </div>
          <div class="ns-side-list">
            <button
              v-for="item in filteredRecentTargets"
              :key="item"
              type="button"
              class="ns-side-item ns-side-item--compact"
              :class="{ active: targetInput.trim() === item }"
              :disabled="scanning"
              @click="selectTarget(item)"
            >
              <span class="ns-mono-label">{{ item }}</span>
            </button>
          </div>
        </div>

        <!-- Port Presets -->
        <div class="ns-side-section">
          <div class="ns-side-heading">
            <span>端口方案</span>
            <span class="ns-side-count">{{ normalizedPorts().length }} 端口</span>
          </div>
          <div class="ns-side-list">
            <button
              v-for="preset in portPresets"
              :key="preset.key"
              type="button"
              class="ns-side-item ns-side-item--compact"
              :class="{ active: isPresetActive(preset.ports) }"
              :disabled="scanning"
              @click="applyPortPreset(preset.ports)"
            >
              <span>{{ preset.label }}</span>
              <span class="ns-preset-cnt">{{ preset.ports.length }}</span>
            </button>
          </div>
        </div>

        <!-- Scan Options -->
        <div class="ns-side-section">
          <div class="ns-side-heading">
            <span>扫描选项</span>
          </div>
          <div class="ns-options-stack">
            <label class="ns-opt-field">
              <span>单项超时</span>
              <select v-model.number="timeoutMs" class="ns-side-select" :disabled="scanning">
                <option v-for="opt in timeoutOptions" :key="opt.value" :value="opt.value">
                  {{ opt.label }}
                </option>
              </select>
            </label>
            <label class="ns-opt-field">
              <span>并发线程</span>
              <input
                v-model.number="concurrency"
                type="number"
                class="ns-side-input"
                :min="1"
                :max="128"
                :disabled="scanning"
              />
            </label>
            <label class="ns-opt-check">
              <input v-model="grabBanners" type="checkbox" :disabled="scanning" />
              <span>服务指纹（HTTP 标题 / Banner）</span>
            </label>
            <label class="ns-opt-check">
              <input v-model="resolveNames" type="checkbox" :disabled="scanning" />
              <span>反向解析主机名</span>
            </label>
          </div>
        </div>
      </div>
    </aside>

    <!-- Main Workbench (unified with NetDebugTool) -->
    <div class="ns-main">
      <!-- Top Bar (44px, #f1f5f9) -->
      <header class="ns-topbar">
        <div class="ns-top-nav-group">
          <button
            v-if="!showSidebar"
            type="button"
            class="ns-top-icon-btn"
            title="展开侧栏"
            aria-label="展开侧栏"
            @click="showSidebar = true"
          >
            <SidebarToggleIcon />
          </button>

          <button
            v-if="!showSidebar || isMobile"
            type="button"
            class="ns-top-icon-btn"
            title="返回工作台"
            aria-label="返回工作台"
            @click="goHome"
          >
            <svg viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
              <path d="M3 10.5 12 3l9 7.5" />
              <path d="M5 9.5V20a1 1 0 0 0 1 1h4.5v-6h3v6H18a1 1 0 0 0 1-1V9.5" />
            </svg>
          </button>

          <button
            v-if="!showSidebar || isMobile"
            type="button"
            class="ss-cmdp-trigger ns-cmdp-btn"
            title="快速搜索与切换工具 (⌘K)"
            aria-label="打开命令面板"
            @click="openCommandPalette"
          >
            <svg viewBox="0 0 24 24" width="14" height="14" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
              <circle cx="11" cy="11" r="7" />
              <path d="m20 20-3.5-3.5" />
            </svg>
            <kbd>⌘K</kbd>
          </button>
        </div>

        <!-- Filter Tabs in Topbar -->
        <div class="ns-filter-tabs" role="tablist">
          <button
            type="button"
            class="ns-ftab"
            :class="{ active: statusFilter === 'reachable' }"
            @click="statusFilter = 'reachable'"
          >
            仅可达 <span class="ns-ftab-cnt">{{ reachableResults.length }}</span>
          </button>
          <button
            type="button"
            class="ns-ftab"
            :class="{ active: statusFilter === 'all' }"
            @click="statusFilter = 'all'"
          >
            全部 <span class="ns-ftab-cnt">{{ results.length }}</span>
          </button>
          <button
            type="button"
            class="ns-ftab"
            :class="{ active: statusFilter === 'unreachable' }"
            @click="statusFilter = 'unreachable'"
          >
            无响应 <span class="ns-ftab-cnt">{{ results.length - reachableResults.length }}</span>
          </button>
          <button
            v-if="changedResultsCount > 0"
            type="button"
            class="ns-ftab ns-ftab--diff"
            :class="{ active: statusFilter === 'changed' }"
            @click="statusFilter = 'changed'"
          >
            有变化 <span class="ns-ftab-cnt">{{ changedResultsCount }}</span>
          </button>
        </div>

        <!-- Right Controls -->
        <div class="ns-top-controls">
          <input
            v-model="keyword"
            type="text"
            class="ns-top-search"
            placeholder="筛选 IP / 主机 / MAC / 厂商 / 端口…"
          />
          <select v-model="sortMode" class="ns-top-select" aria-label="排序方式">
            <option v-for="opt in sortOptions" :key="opt.value" :value="opt.value">
              {{ opt.label }}
            </option>
          </select>
          <router-link class="ns-top-btn" to="/tools/net-debug" title="打开网络调试工作台">
            网络调试
          </router-link>
          <button
            type="button"
            class="ns-top-btn"
            :disabled="filteredResults.length === 0"
            title="导出扫描结果为 CSV"
            @click="exportCsv"
          >
            导出
          </button>
        </div>
      </header>

      <!-- Composite Target & Action Bar (identical to NetDebug RequestPane bar) -->
      <div class="ns-target-bar">
        <div class="ns-target-composite">
          <span class="ns-proto-badge">SCAN</span>
          <input
            v-model="targetInput"
            type="text"
            class="ns-target-input"
            :disabled="scanning"
            placeholder="输入目标网段或地址，如 192.168.1.0/24、192.168.1.1-50 或 192.168.1.1"
            spellcheck="false"
            @keyup.enter="startScan()"
          />
          <button
            v-if="targetInput && !scanning"
            type="button"
            class="ns-clear-btn"
            title="清空目标"
            @click="targetInput = ''"
          >
            ×
          </button>
          <button
            type="button"
            class="ns-ports-toggle"
            :class="{ active: showPortsEditor }"
            title="展开或收起自定义端口选择器"
            @click="showPortsEditor = !showPortsEditor"
          >
            端口 ({{ normalizedPorts().length }}) {{ showPortsEditor ? "▴" : "▾" }}
          </button>
        </div>

        <button
          v-if="!scanning"
          type="button"
          class="ns-scan-btn"
          :disabled="!targetInput.trim()"
          @click="startScan()"
        >
          开始扫描
        </button>
        <button v-else type="button" class="ns-scan-btn ns-scan-btn--stop" @click="cancelScan">
          <span class="ns-spinner" />
          停止
        </button>
      </div>

      <!-- Expandable Custom Ports Editor -->
      <div v-if="showPortsEditor" class="ns-ports-drawer">
        <n-select
          :value="ports"
          multiple
          filterable
          tag
          size="small"
          :options="portOptions"
          :disabled="scanning"
          placeholder="选择常用端口或直接输入端口号后回车（最多 64 个）"
          @update:value="handlePortsUpdate"
          @create="createPort"
        />
      </div>

      <!-- Error Banner -->
      <div v-if="error" class="ns-error-banner">
        <span>{{ error }}</span>
        <button type="button" class="ns-err-close" @click="error = ''">×</button>
      </div>

      <!-- Slim Metrics & Progress Bar (identical to NetDebug ResponsePane metrics bar) -->
      <div class="ns-metrics-bar">
        <div class="ns-metrics-left">
          <span class="ns-status-dot" :class="scanning ? 'is-running' : scanFinished ? 'is-done' : ''" />
          <strong class="ns-state-text">
            {{ scanning ? `扫描中 ${progress}%` : scanFinished ? "扫描完成" : "等待扫描" }}
          </strong>
          <span class="ns-metric-chip">
            已扫 <strong>{{ scanned }}/{{ total || 0 }}</strong>
          </span>
          <span class="ns-metric-chip">
            在线 <strong class="is-green">{{ reachableResults.length }}</strong>
            <template v-if="diffSummaryText"> ({{ diffSummaryText }})</template>
          </span>
          <span class="ns-metric-chip">
            平均延时 <strong>{{ averageLatency }}</strong>
          </span>
          <span class="ns-metric-chip">
            开放端口 <strong>{{ openPortCount }}</strong>
            <span v-if="serviceCount > 0"> ({{ serviceCount }} 种服务)</span>
          </span>
        </div>

        <div v-if="scanning || elapsedMs > 0" class="ns-metrics-right">
          <span>耗时 <strong>{{ (elapsedMs / 1000).toFixed(1) }}s</strong></span>
          <span v-if="scanRate > 0"><strong>{{ scanRate }}</strong> IP/s</span>
          <span v-if="scanning && etaSeconds !== null">约剩 {{ etaSeconds }}s</span>
        </div>

        <div v-if="scanning || (scanFinished && total > 0)" class="ns-progress-rail">
          <div class="ns-progress-fill" :class="{ 'is-done': !scanning && scanFinished }" :style="{ width: `${progress}%` }" />
        </div>
      </div>

      <!-- Full-Height Edge-to-Edge Results Table -->
      <div class="ns-table-host">
        <table class="ns-table">
          <thead>
            <tr>
              <th style="width: 112px">状态</th>
              <th style="width: 226px">IP / 主机</th>
              <th style="width: 190px">MAC / 厂商</th>
              <th style="width: 82px">延时</th>
              <th>开放端口与服务指纹</th>
              <th style="width: 196px">操作</th>
            </tr>
          </thead>
          <tbody>
            <tr
              v-for="result in filteredResults"
              :key="result.ip"
              :class="{
                unreachable: !result.reachable,
                'row-new': result.diffStatus === 'new',
                'row-gone': result.diffStatus === 'offline',
              }"
            >
              <td>
                <div class="status-cell">
                  <span class="reachability" :class="{ online: result.reachable }">
                    <i />{{ result.reachable ? "在线" : "无响应" }}
                  </span>
                  <div class="status-badges">
                    <span v-if="result.detectedBy" class="micro-badge">{{ detectLabel(result.detectedBy) }}</span>
                    <span v-if="result.diffStatus === 'new'" class="micro-badge micro-badge--new">新上线</span>
                    <span v-else-if="result.diffStatus === 'offline'" class="micro-badge micro-badge--gone">刚离线</span>
                  </div>
                </div>
              </td>

              <td>
                <div class="ip-line">
                  <button
                    type="button"
                    class="copy-code-btn"
                    title="点击复制 IP"
                    @click="copyText(result.ip, 'IP 已复制')"
                  >
                    {{ result.ip }}
                  </button>
                  <span v-if="result.isLocal" class="tag-local">本机</span>
                  <span v-if="savedHostNames[result.ip]" class="tag-saved" title="已保存在远程终端主机列表">
                    {{ savedHostNames[result.ip] }}
                  </span>
                </div>
                <div class="sub-meta">
                  <span v-if="result.hostname" class="hostname-text" :title="result.hostname">{{ result.hostname }}</span>
                  <small>{{ scopeLabel(result.scope) }}</small>
                </div>
              </td>

              <td>
                <template v-if="result.mac">
                  <button
                    type="button"
                    class="copy-code-btn copy-code-btn--mac"
                    title="点击复制 MAC 地址"
                    @click="copyText(result.mac, 'MAC 已复制')"
                  >
                    {{ result.mac }}
                  </button>
                  <div v-if="result.vendor" class="vendor-text">{{ result.vendor }}</div>
                </template>
                <span v-else class="muted-dash">—</span>
              </td>

              <td>
                <template v-if="result.latencyMs !== null">
                  <strong :class="latencyClass(result.latencyMs)">{{ formatLatency(result.latencyMs) }}</strong>
                </template>
                <span v-else class="muted-dash">—</span>
              </td>

              <td>
                <div v-if="result.openPorts.length" class="ports-cell">
                  <div class="port-list">
                    <span v-for="port in result.openPorts" :key="port.port" class="port-chip-group">
                      <router-link
                        class="port-tag-link"
                        :to="debugLinkForPort(result.ip, port)"
                        :title="`前往网络调试 ${result.ip}:${port.port} (${port.latencyMs} ms)`"
                      >
                        <span class="port-pill">{{ port.port }} · {{ port.service }}</span>
                      </router-link>
                      <a
                        v-if="webUrlForPort(result.ip, port)"
                        :href="webUrlForPort(result.ip, port)!"
                        target="_blank"
                        rel="noopener noreferrer"
                        class="web-open-btn"
                        title="在新标签页打开 Web 页面"
                      >
                        ↗
                      </a>
                    </span>
                  </div>

                  <div v-if="fingerprintsFor(result).length" class="fingerprint-list">
                    <span v-for="(fp, idx) in fingerprintsFor(result)" :key="idx" class="fp-item" :title="fp.full">
                      <strong>:{{ fp.port }}</strong> {{ fp.text }}
                    </span>
                  </div>
                </div>
                <span v-else class="muted-dash">—</span>
              </td>

              <td>
                <div class="row-actions">
                  <router-link v-if="terminalLink(result)" class="action-link action-link--term" :to="terminalLink(result)!">
                    终端
                  </router-link>

                  <n-dropdown
                    v-if="result.openPorts.length > 1"
                    trigger="click"
                    :options="debugPortMenuOptions(result)"
                    @select="openDebugPort(result, Number($event))"
                  >
                    <button type="button" class="action-link action-link--debug">调试 ▾</button>
                  </n-dropdown>
                  <router-link
                    v-else-if="result.openPorts.length === 1"
                    class="action-link action-link--debug"
                    :to="debugLinkForPort(result.ip, result.openPorts[0])"
                  >
                    调试
                  </router-link>
                  <router-link
                    v-else-if="result.reachable"
                    class="action-link action-link--debug"
                    :to="{ path: '/tools/net-debug', query: { protocol: 'http', url: `http://${result.ip}` } }"
                  >
                    调试
                  </router-link>

                  <button
                    type="button"
                    class="action-link action-link--deep"
                    :disabled="scanning"
                    title="对此主机进行深度端口扫描"
                    @click="openDeepScanModal(result.ip)"
                  >
                    深扫
                  </button>

                  <button
                    type="button"
                    class="action-link action-link--muted"
                    :disabled="scanning"
                    title="单独重新探测此主机"
                    @click="rescanSingleHost(result.ip)"
                  >
                    重测
                  </button>
                </div>
              </td>
            </tr>
            <tr v-if="filteredResults.length === 0">
              <td colspan="6" class="empty-results">
                <template v-if="results.length === 0">
                  在左侧选择本机网段或在上方输入目标地址，点击「开始扫描」即可实时发现局域网设备与服务。
                </template>
                <template v-else-if="statusFilter === 'reachable' && reachableResults.length === 0">
                  当前尚未发现可达主机（可切换顶栏「全部」查看无响应地址）。
                </template>
                <template v-else>没有符合当前筛选条件的结果</template>
              </td>
            </tr>
          </tbody>
        </table>
      </div>
    </div>

    <!-- Single-Host Deep Port Scan Modal -->
    <n-modal
      v-model:show="deepModalOpen"
      preset="card"
      :title="`深度端口扫描 · ${deepTargetIp}`"
      style="width: min(640px, 94vw)"
      :mask-closable="!deepScanning"
    >
      <div class="deep-modal-body">
        <div class="deep-presets">
          <span class="ns-side-label">预设范围</span>
          <button
            v-for="p in deepPortPresets"
            :key="p.label"
            type="button"
            class="preset-btn"
            :class="{ active: deepPortSpec === p.spec }"
            :disabled="deepScanning"
            @click="deepPortSpec = p.spec"
          >
            {{ p.label }}
          </button>
        </div>

        <div class="deep-input-row">
          <n-input
            v-model:value="deepPortSpec"
            placeholder="例如 1-1024 或 22,80,443,3000-3010,8000-8100（最多 4096 端口）"
            :disabled="deepScanning"
          />
          <n-button v-if="!deepScanning" type="primary" :disabled="!deepPortSpec.trim()" @click="startDeepPortScan">
            开始深扫
          </n-button>
          <n-button v-else type="warning" secondary @click="cancelDeepPortScan">
            停止
          </n-button>
        </div>

        <div v-if="deepScanning || deepScanned > 0" class="deep-progress">
          <n-progress
            type="line"
            :percentage="deepTotal ? Math.round((deepScanned / deepTotal) * 100) : 0"
            :indicator-placement="'inside'"
            :processing="deepScanning"
          />
          <span>{{ deepScanned }} / {{ deepTotal }} 端口 · 已发现 {{ deepOpenPorts.length }} 个开放</span>
        </div>

        <div v-if="deepOpenPorts.length > 0" class="deep-results-list">
          <div v-for="p in deepOpenPorts" :key="p.port" class="deep-port-row">
            <router-link class="port-tag-link" :to="debugLinkForPort(deepTargetIp, p)">
              <span class="port-pill port-pill--ok">{{ p.port }} · {{ p.service }}</span>
            </router-link>
            <span class="deep-port-lat">{{ p.latencyMs }} ms</span>
            <span class="deep-port-fp">{{ p.httpTitle || p.httpServer || p.banner || "" }}</span>
            <router-link class="action-link action-link--debug" :to="debugLinkForPort(deepTargetIp, p)">去调试</router-link>
          </div>
        </div>
        <div v-else-if="!deepScanning && deepScanned > 0" class="deep-empty">
          在指定范围内未发现开放的 TCP 端口。
        </div>
      </div>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import {
  NButton,
  NDropdown,
  NInput,
  NModal,
  NProgress,
  NSelect,
  useMessage,
  type DropdownOption,
} from "naive-ui";
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { useRouter } from "vue-router";
import { fetchSshHosts } from "@/api";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import { writeClipboard } from "@/utils/clipboard";

interface LocalInterface {
  name: string;
  ip: string;
  cidr: string;
  scope: string;
}

interface ScanPort {
  port: number;
  service: string;
  latencyMs: number;
  banner?: string;
  httpTitle?: string;
  httpServer?: string;
}

interface ScanResult {
  ip: string;
  hostname: string;
  mac: string;
  vendor: string;
  isLocal: boolean;
  detectedBy: string;
  scope: "private" | "public" | "loopback" | "link-local";
  reachable: boolean;
  latencyMs: number | null;
  openPorts: ScanPort[];
  diffStatus?: "new" | "offline" | "";
}

const PREFS_KEY = "space-station:network-scan:prefs:v2";
const RECENT_KEY = "space-station:network-scan:recent:v1";

const router = useRouter();
const message = useMessage();

const isMobile = ref(typeof window !== "undefined" && window.matchMedia("(max-width: 820px)").matches);
const showSidebar = ref(!isMobile.value);
const showPortsEditor = ref(false);

function loadPrefs() {
  try {
    const raw = localStorage.getItem(PREFS_KEY);
    return raw ? (JSON.parse(raw) as Record<string, unknown>) : null;
  } catch {
    return null;
  }
}
const savedPrefs = loadPrefs();

const localInterfaces = ref<LocalInterface[]>([]);
const recentTargets = ref<string[]>(
  (() => {
    try {
      const raw = localStorage.getItem(RECENT_KEY);
      const arr = raw ? JSON.parse(raw) : [];
      return Array.isArray(arr) ? arr.filter((x): x is string => typeof x === "string").slice(0, 6) : [];
    } catch {
      return [];
    }
  })(),
);
const savedHostNames = ref<Record<string, string>>({});

const targetInput = ref(typeof savedPrefs?.target === "string" ? savedPrefs.target : "");
const ports = ref<Array<number | string>>(
  Array.isArray(savedPrefs?.ports) ? (savedPrefs.ports as Array<number | string>) : [22, 23, 80, 443, 445, 3306, 3389, 6379, 8080],
);
const timeoutMs = ref(typeof savedPrefs?.timeoutMs === "number" ? savedPrefs.timeoutMs : 600);
const concurrency = ref(typeof savedPrefs?.concurrency === "number" ? savedPrefs.concurrency : 48);
const resolveNames = ref(typeof savedPrefs?.resolveNames === "boolean" ? savedPrefs.resolveNames : true);
const grabBanners = ref(typeof savedPrefs?.grabBanners === "boolean" ? savedPrefs.grabBanners : true);

const scanning = ref(false);
const scanFinished = ref(false);
const scanned = ref(0);
const total = ref(0);
const elapsedMs = ref(0);
const error = ref("");
const results = ref<ScanResult[]>([]);
const keyword = ref("");
const statusFilter = ref<"reachable" | "all" | "unreachable" | "changed">("reachable");
const sortMode = ref<"ip" | "latency" | "ports" | "status">("ip");

const lastScannedTarget = ref("");
const previousOnlineIps = ref<Set<string>>(new Set());
const currentScanIsSingleHost = ref(false);

const deepModalOpen = ref(false);
const deepTargetIp = ref("");
const deepPortSpec = ref(
  "21,22,23,25,53,80,110,111,135,139,143,443,445,548,554,587,631,873,993,995,1080,1433,1521,1883,2049,2181,2375,2376,3000,3128,3306,3389,4200,5000,5001,5173,5432,5672,5900,6379,6443,7890,8000,8006,8008,8080,8081,8096,8123,8443,8883,8888,9000,9001,9090,9092,9200,9443,11211,15672,27017,32400",
);
const deepScanning = ref(false);
const deepScanned = ref(0);
const deepTotal = ref(0);
const deepOpenPorts = ref<ScanPort[]>([]);

let socket: WebSocket | undefined;
let deepSocket: WebSocket | undefined;
let scanStartTime = 0;
let elapsedTimer: number | null = null;
let mobileMql: MediaQueryList | null = null;

const portOptions = [
  [21, "FTP"], [22, "SSH"], [23, "Telnet"], [25, "SMTP"], [53, "DNS"], [80, "HTTP"],
  [139, "NetBIOS"], [443, "HTTPS"], [445, "SMB"], [554, "RTSP"], [631, "IPP"],
  [1433, "MSSQL"], [1521, "Oracle"], [1883, "MQTT"], [2375, "Docker"], [3000, "Web/Grafana"],
  [3306, "MySQL"], [3389, "RDP"], [5000, "Web/NAS"], [5001, "HTTPS/NAS"], [5173, "Vite"],
  [5432, "PostgreSQL"], [5900, "VNC"], [6379, "Redis"], [6443, "K8s-API"], [7890, "Proxy"],
  [8000, "HTTP"], [8006, "Proxmox"], [8080, "HTTP"], [8096, "Jellyfin"], [8123, "HomeAssistant"],
  [8443, "HTTPS"], [9000, "MinIO/Web"], [9090, "Prometheus"], [9200, "Elasticsearch"],
  [9443, "Portainer"], [27017, "MongoDB"], [32400, "Plex"],
].map(([value, service]) => ({ label: `${value} · ${service}`, value }));

const portPresets = [
  { key: "fast", label: "快速发现", ports: [22, 80, 443] },
  { key: "common", label: "常用服务", ports: [22, 23, 80, 443, 445, 3306, 3389, 6379, 8080] },
  { key: "web", label: "Web / API", ports: [80, 443, 3000, 5000, 5173, 8000, 8080, 8443, 9000, 9090] },
  { key: "ops", label: "运维 / 数据库", ports: [21, 22, 23, 445, 1433, 3306, 3389, 5432, 5900, 6379, 27017] },
  { key: "homelab", label: "NAS / Homelab", ports: [22, 80, 443, 445, 1883, 2375, 5000, 5001, 8006, 8096, 8123, 9000, 9443, 32400] },
];

const deepPortPresets = [
  {
    label: "常用 60+ 服务",
    spec: "21,22,23,25,53,80,110,111,135,139,143,443,445,548,554,587,631,873,993,995,1080,1433,1521,1883,2049,2181,2375,2376,3000,3128,3306,3389,4200,5000,5001,5173,5432,5672,5900,6379,6443,7890,8000,8006,8008,8080,8081,8096,8123,8443,8883,8888,9000,9001,9090,9092,9200,9443,11211,15672,27017,32400",
  },
  { label: "系统端口 1-1024", spec: "1-1024" },
  { label: "Web 与开发端口", spec: "80,443,3000-3010,4000-4010,5000-5010,5170-5180,8000-8099,8443,8888,9000-9099" },
  { label: "1-2000", spec: "1-2000" },
];

const timeoutOptions = [200, 400, 600, 800, 1200, 2000, 3000].map((value) => ({ label: `${value} ms`, value }));
const sortOptions = [
  { label: "按 IP 排序", value: "ip" },
  { label: "按延时排序", value: "latency" },
  { label: "按端口数", value: "ports" },
  { label: "按状态排序", value: "status" },
];

watch([targetInput, ports, timeoutMs, concurrency, resolveNames, grabBanners], () => {
  try {
    localStorage.setItem(
      PREFS_KEY,
      JSON.stringify({
        target: targetInput.value,
        ports: ports.value,
        timeoutMs: timeoutMs.value,
        concurrency: concurrency.value,
        resolveNames: resolveNames.value,
        grabBanners: grabBanners.value,
      }),
    );
  } catch {
    // ignore
  }
}, { deep: true });

const filteredRecentTargets = computed(() => {
  const localCidrs = new Set(localInterfaces.value.map((i) => i.cidr));
  return recentTargets.value.filter((t) => !localCidrs.has(t));
});

const progress = computed(() => (total.value ? Math.min(100, Math.round((scanned.value / total.value) * 100)) : 0));
const scanRate = computed(() => {
  if (elapsedMs.value < 200 || scanned.value === 0) return 0;
  return Math.round((scanned.value / elapsedMs.value) * 1000);
});
const etaSeconds = computed(() => {
  if (!scanning.value || scanRate.value <= 0 || total.value <= scanned.value) return null;
  return Math.max(1, Math.ceil((total.value - scanned.value) / scanRate.value));
});

const reachableResults = computed(() => results.value.filter((item) => item.reachable));
const changedResultsCount = computed(() => results.value.filter((item) => Boolean(item.diffStatus)).length);
const diffSummaryText = computed(() => {
  const added = results.value.filter((r) => r.diffStatus === "new").length;
  const gone = results.value.filter((r) => r.diffStatus === "offline").length;
  const parts: string[] = [];
  if (added > 0) parts.push(`+${added} 新上线`);
  if (gone > 0) parts.push(`-${gone} 离线`);
  return parts.join(" / ");
});

const averageLatency = computed(() => {
  const values = reachableResults.value.map((item) => item.latencyMs).filter((v): v is number => v !== null);
  return values.length ? `${(values.reduce((sum, v) => sum + v, 0) / values.length).toFixed(1)} ms` : "—";
});
const openPortCount = computed(() => results.value.reduce((sum, item) => sum + item.openPorts.length, 0));
const serviceCount = computed(
  () => new Set(results.value.flatMap((item) => item.openPorts.map((port) => port.service))).size,
);

const filteredResults = computed(() => {
  const query = keyword.value.trim().toLowerCase();
  return results.value
    .filter((item) => {
      if (statusFilter.value === "reachable") return item.reachable || item.diffStatus === "offline";
      if (statusFilter.value === "unreachable") return !item.reachable;
      if (statusFilter.value === "changed") return Boolean(item.diffStatus);
      return true;
    })
    .filter((item) => {
      if (!query) return true;
      const savedName = savedHostNames.value[item.ip] || "";
      const portBlob = item.openPorts
        .map((p) => `${p.port} ${p.service} ${p.httpTitle || ""} ${p.httpServer || ""} ${p.banner || ""}`)
        .join(" ");
      return `${item.ip} ${item.hostname} ${savedName} ${item.mac} ${item.vendor} ${portBlob}`.toLowerCase().includes(query);
    })
    .slice()
    .sort((left, right) => {
      if (sortMode.value === "status" && left.reachable !== right.reachable) return left.reachable ? -1 : 1;
      if (sortMode.value === "ports" && left.openPorts.length !== right.openPorts.length) {
        return right.openPorts.length - left.openPorts.length;
      }
      if (sortMode.value === "latency") {
        return (left.latencyMs ?? Number.MAX_SAFE_INTEGER) - (right.latencyMs ?? Number.MAX_SAFE_INTEGER);
      }
      return ipNumber(left.ip) - ipNumber(right.ip);
    });
});

function goHome() {
  router.push("/");
}

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

function wsEndpoint(): string {
  const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  return `${protocol}//${window.location.host}/api/tools/network/scan`;
}

function normalizedPorts() {
  return [...new Set(ports.value.map(Number).filter((p) => Number.isInteger(p) && p >= 1 && p <= 65535))].slice(0, 64);
}

function isPresetActive(presetPorts: number[]) {
  const cur = normalizedPorts();
  return cur.length === presetPorts.length && presetPorts.every((p) => cur.includes(p));
}

function applyPortPreset(presetPorts: number[]) {
  ports.value = [...presetPorts];
}

function selectTarget(val: string) {
  targetInput.value = val;
  if (isMobile.value) showSidebar.value = false;
}

function recordRecentTarget(val: string) {
  const trimmed = val.trim();
  if (!trimmed) return;
  recentTargets.value = [trimmed, ...recentTargets.value.filter((x) => x !== trimmed)].slice(0, 6);
  try {
    localStorage.setItem(RECENT_KEY, JSON.stringify(recentTargets.value));
  } catch {
    // ignore
  }
}

function handlePortsUpdate(next: Array<number | string>) {
  const valid: number[] = [];
  const seen = new Set<number>();
  let invalidFound = false;
  for (const item of next) {
    const n = Number(item);
    if (Number.isInteger(n) && n >= 1 && n <= 65535) {
      if (!seen.has(n)) {
        seen.add(n);
        valid.push(n);
      }
    } else {
      invalidFound = true;
    }
  }
  if (invalidFound) {
    message.warning("端口必须是 1 到 65535 之间的整数");
  }
  ports.value = valid.slice(0, 64);
}

function createPort(value: string) {
  const trimmed = value.trim();
  const port = Number(trimmed);
  if (!trimmed || !Number.isInteger(port) || port < 1 || port > 65535) {
    return { label: trimmed || value, value: trimmed, disabled: true };
  }
  return { label: String(port), value: port };
}

function stopElapsedTimer() {
  if (elapsedTimer !== null) {
    window.clearInterval(elapsedTimer);
    elapsedTimer = null;
  }
}

function ensureControlSocket(onReady?: () => void) {
  if (socket && socket.readyState === WebSocket.OPEN) {
    onReady?.();
    return;
  }
  detachSocket(socket);
  const ws = new WebSocket(wsEndpoint());
  socket = ws;

  ws.onmessage = (event) => {
    if (socket !== ws) return;
    try {
      const payload = JSON.parse(String(event.data)) as Record<string, unknown>;
      handleMessage(payload, onReady);
    } catch {
      error.value = "收到无法解析的扫描响应。";
      scanning.value = false;
      stopElapsedTimer();
    }
  };
  ws.onerror = () => {
    if (socket !== ws) return;
    if (scanning.value) {
      error.value = "无法连接网络扫描服务。";
      scanning.value = false;
      stopElapsedTimer();
    }
  };
  ws.onclose = () => {
    if (socket !== ws) return;
    socket = undefined;
    if (scanning.value) {
      scanning.value = false;
      stopElapsedTimer();
      error.value ||= "扫描连接已关闭。";
    }
  };
}

function detachSocket(target?: WebSocket) {
  if (!target) return;
  target.onmessage = null;
  target.onerror = null;
  target.onclose = null;
  if (target.readyState === WebSocket.OPEN || target.readyState === WebSocket.CONNECTING) {
    target.close();
  }
  if (socket === target) socket = undefined;
  if (deepSocket === target) deepSocket = undefined;
}

function refreshInterfaces() {
  ensureControlSocket(() => {
    socket?.send(JSON.stringify({ type: "interfaces" }));
  });
}

function applyInterfaces(ifaces: LocalInterface[]) {
  localInterfaces.value = ifaces;
  if (!targetInput.value.trim() && ifaces.length > 0) {
    targetInput.value = ifaces[0].cidr;
  }
}

function startScan(overrideTarget?: string) {
  if (scanning.value) return;
  const target = (overrideTarget ?? targetInput.value).trim();
  if (!target) return;

  currentScanIsSingleHost.value = Boolean(overrideTarget);
  error.value = "";

  if (!overrideTarget) {
    recordRecentTarget(target);
    if (lastScannedTarget.value === target && results.value.length > 0) {
      previousOnlineIps.value = new Set(results.value.filter((r) => r.reachable).map((r) => r.ip));
    } else {
      previousOnlineIps.value = new Set();
    }
    lastScannedTarget.value = target;
    scanFinished.value = false;
    scanned.value = 0;
    total.value = 0;
    results.value = [];
  }

  scanStartTime = performance.now();
  elapsedMs.value = 0;
  stopElapsedTimer();
  elapsedTimer = window.setInterval(() => {
    elapsedMs.value = Math.round(performance.now() - scanStartTime);
  }, 150);

  scanning.value = true;
  ensureControlSocket(() => {
    socket?.send(
      JSON.stringify({
        type: "scan",
        cidr: target,
        ports: normalizedPorts(),
        timeoutMs: timeoutMs.value,
        concurrency: concurrency.value,
        resolveNames: resolveNames.value,
        grabBanners: grabBanners.value,
      }),
    );
  });
}

function rescanSingleHost(ip: string) {
  startScan(ip);
}

function handleMessage(payload: Record<string, unknown>, onReady?: () => void) {
  const type = payload.type;
  if (type === "ready" || type === "interfaces") {
    if (Array.isArray(payload.interfaces)) applyInterfaces(payload.interfaces as LocalInterface[]);
    if (type === "ready") onReady?.();
    return;
  }
  if (type === "started") {
    if (!currentScanIsSingleHost.value) total.value = Number(payload.total) || 0;
    return;
  }
  if (type === "result") {
    const incoming = payload as unknown as ScanResult & { scanned: number; total: number };
    const hadBaseline = !currentScanIsSingleHost.value && previousOnlineIps.value.size > 0;
    let diffStatus: "new" | "offline" | "" = "";
    if (hadBaseline) {
      const wasOnline = previousOnlineIps.value.has(incoming.ip);
      if (incoming.reachable && !wasOnline) diffStatus = "new";
      else if (!incoming.reachable && wasOnline) diffStatus = "offline";
    }
    const row: ScanResult = {
      ip: incoming.ip,
      hostname: incoming.hostname || "",
      mac: incoming.mac || "",
      vendor: incoming.vendor || "",
      isLocal: Boolean(incoming.isLocal),
      detectedBy: incoming.detectedBy || "",
      scope: incoming.scope || "private",
      reachable: Boolean(incoming.reachable),
      latencyMs: incoming.latencyMs ?? null,
      openPorts: Array.isArray(incoming.openPorts) ? incoming.openPorts : [],
      diffStatus,
    };

    const index = results.value.findIndex((item) => item.ip === row.ip);
    if (index >= 0) {
      const prev = results.value[index];
      results.value[index] = {
        ...row,
        hostname: row.hostname || prev.hostname,
        mac: row.mac || prev.mac,
        vendor: row.vendor || prev.vendor,
        diffStatus: currentScanIsSingleHost.value ? prev.diffStatus : row.diffStatus,
      };
    } else {
      results.value.push(row);
    }

    if (!currentScanIsSingleHost.value) {
      scanned.value = Math.max(scanned.value, Number(incoming.scanned) || results.value.length);
      total.value = Number(incoming.total) || total.value;
    }
    return;
  }
  if (type === "host_update") {
    const ip = String(payload.ip || "");
    const hostname = String(payload.hostname || "");
    const item = results.value.find((r) => r.ip === ip);
    if (item && hostname) item.hostname = hostname;
    return;
  }
  if (type === "arp_update" && Array.isArray(payload.entries)) {
    for (const entry of payload.entries as Array<{ ip: string; mac: string; vendor: string }>) {
      const item = results.value.find((r) => r.ip === entry.ip);
      if (item) {
        if (entry.mac) item.mac = entry.mac;
        if (entry.vendor) item.vendor = entry.vendor;
      }
    }
    return;
  }
  if (type === "complete" || type === "cancelled") {
    if (!currentScanIsSingleHost.value) {
      scanned.value = Number(payload.scanned) || scanned.value;
      scanFinished.value = type === "complete";
    } else if (type === "complete") {
      message.success("单机重新探测完成");
    }
    if (typeof payload.elapsedMs === "number") elapsedMs.value = payload.elapsedMs;
    scanning.value = false;
    stopElapsedTimer();
    return;
  }
  if (type === "error") {
    error.value = String(payload.message || "扫描失败。");
    scanning.value = false;
    stopElapsedTimer();
  }
}

function cancelScan() {
  if (socket && socket.readyState === WebSocket.OPEN) {
    socket.send(JSON.stringify({ type: "cancel" }));
  } else {
    scanning.value = false;
    stopElapsedTimer();
  }
}

// --- Deep Port Scan ---
function openDeepScanModal(ip: string) {
  deepTargetIp.value = ip;
  const existing = results.value.find((r) => r.ip === ip);
  deepOpenPorts.value = existing ? [...existing.openPorts] : [];
  deepScanned.value = 0;
  deepTotal.value = 0;
  deepScanning.value = false;
  deepModalOpen.value = true;
}

function mergePortsIntoHost(ip: string, discovered: ScanPort[]) {
  const row = results.value.find((r) => r.ip === ip);
  if (!row) return;
  const byPort = new Map<number, ScanPort>();
  for (const p of row.openPorts) byPort.set(p.port, p);
  for (const p of discovered) byPort.set(p.port, p);
  row.openPorts = [...byPort.values()].sort((a, b) => a.port - b.port);
  if (row.openPorts.length > 0) row.reachable = true;
}

function startDeepPortScan() {
  if (deepScanning.value || !deepTargetIp.value || !deepPortSpec.value.trim()) return;
  detachSocket(deepSocket);
  deepScanning.value = true;
  deepScanned.value = 0;
  deepTotal.value = 0;
  deepOpenPorts.value = [];

  const ws = new WebSocket(wsEndpoint());
  deepSocket = ws;
  ws.onmessage = (event) => {
    if (deepSocket !== ws) return;
    try {
      const msg = JSON.parse(String(event.data)) as Record<string, unknown>;
      if (msg.type === "ready") {
        ws.send(
          JSON.stringify({
            type: "port_scan",
            ip: deepTargetIp.value,
            portSpec: deepPortSpec.value.trim(),
            timeoutMs: Math.min(timeoutMs.value, 600),
            grabBanners: grabBanners.value,
          }),
        );
      } else if (msg.type === "port_scan_progress") {
        deepScanned.value = Number(msg.scanned) || 0;
        deepTotal.value = Number(msg.total) || 0;
        if (Array.isArray(msg.openPorts)) {
          deepOpenPorts.value = msg.openPorts as ScanPort[];
          mergePortsIntoHost(deepTargetIp.value, deepOpenPorts.value);
        }
      } else if (msg.type === "port_scan_complete" || msg.type === "port_scan_cancelled") {
        deepScanned.value = Number(msg.scanned) || deepScanned.value;
        deepTotal.value = Number(msg.total) || deepTotal.value;
        if (Array.isArray(msg.openPorts)) {
          deepOpenPorts.value = msg.openPorts as ScanPort[];
          mergePortsIntoHost(deepTargetIp.value, deepOpenPorts.value);
        }
        deepScanning.value = false;
        detachSocket(ws);
        if (msg.type === "port_scan_complete") {
          message.success(`深度扫描完成，发现 ${deepOpenPorts.value.length} 个开放端口`);
        }
      } else if (msg.type === "error") {
        message.error(String(msg.message || "深度扫描失败"));
        deepScanning.value = false;
        detachSocket(ws);
      }
    } catch {
      deepScanning.value = false;
      detachSocket(ws);
    }
  };
  ws.onerror = () => {
    if (deepSocket !== ws) return;
    message.error("深度扫描连接失败");
    deepScanning.value = false;
    detachSocket(ws);
  };
  ws.onclose = () => {
    if (deepSocket !== ws) return;
    deepSocket = undefined;
    if (deepScanning.value) {
      deepScanning.value = false;
      message.error("深度扫描连接已中断");
    }
  };
}

function cancelDeepPortScan() {
  if (deepSocket && deepSocket.readyState === WebSocket.OPEN) {
    deepSocket.send(JSON.stringify({ type: "cancel" }));
  } else {
    deepScanning.value = false;
  }
}

watch(deepModalOpen, (open) => {
  if (!open && deepScanning.value) {
    cancelDeepPortScan();
    detachSocket(deepSocket);
    deepScanning.value = false;
  }
});

// --- Helpers & Links ---
function terminalLink(result: ScanResult) {
  const protocol = result.openPorts.some((item) => item.port === 22)
    ? "ssh"
    : result.openPorts.some((item) => item.port === 23)
      ? "telnet"
      : "";
  return protocol ? { path: "/tools/ssh", query: { host: result.ip, protocol } } : null;
}

function isHttpsPort(port: ScanPort): boolean {
  const svc = (port.service || "").toUpperCase();
  return svc.includes("HTTPS") || port.port === 443 || port.port === 5001 || port.port === 6443 || port.port === 8006 || port.port === 8443 || port.port === 9443;
}

function isHttpPort(port: ScanPort): boolean {
  const svc = (port.service || "").toUpperCase();
  return (
    (!isHttpsPort(port) && (svc.includes("HTTP") || svc.includes("WEB") || svc === "VITE" || svc === "JELLYFIN" || svc === "HOMEASSISTANT" || svc === "PROMETHEUS" || svc === "PLEX")) ||
    [80, 3000, 4200, 5000, 5173, 8000, 8008, 8080, 8081, 8888, 9000, 9090].includes(port.port)
  );
}

function webUrlForPort(ip: string, port: ScanPort): string | null {
  if (isHttpsPort(port)) return port.port === 443 ? `https://${ip}` : `https://${ip}:${port.port}`;
  if (isHttpPort(port)) return port.port === 80 ? `http://${ip}` : `http://${ip}:${port.port}`;
  return null;
}

function debugLinkForPort(ip: string, port: ScanPort) {
  if (isHttpsPort(port)) {
    const url = port.port === 443 ? `https://${ip}` : `https://${ip}:${port.port}`;
    return { path: "/tools/net-debug", query: { protocol: "http", url, insecure: "1" } };
  }
  if (isHttpPort(port)) {
    const url = port.port === 80 ? `http://${ip}` : `http://${ip}:${port.port}`;
    return { path: "/tools/net-debug", query: { protocol: "http", url } };
  }
  return {
    path: "/tools/net-debug",
    query: { protocol: "socket", transport: "tcp", host: ip, port: String(port.port) },
  };
}

function debugPortMenuOptions(result: ScanResult): DropdownOption[] {
  return result.openPorts.map((port) => {
    const kind = isHttpsPort(port) ? "HTTPS" : isHttpPort(port) ? "HTTP" : "TCP";
    return {
      label: `${kind} · ${port.port}${port.service ? ` (${port.service})` : ""}`,
      key: String(port.port),
    };
  });
}

function openDebugPort(result: ScanResult, portNum: number) {
  const target = result.openPorts.find((p) => p.port === portNum);
  if (!target) return;
  router.push(debugLinkForPort(result.ip, target));
}

function fingerprintsFor(result: ScanResult): Array<{ port: number; text: string; full: string }> {
  const items: Array<{ port: number; text: string; full: string }> = [];
  for (const p of result.openPorts) {
    const parts: string[] = [];
    if (p.httpTitle) parts.push(p.httpTitle);
    if (p.httpServer) parts.push(p.httpServer);
    if (p.banner) parts.push(p.banner);
    if (parts.length > 0) {
      const full = parts.join(" · ");
      items.push({ port: p.port, text: full.length > 56 ? `${full.slice(0, 56)}…` : full, full });
    }
  }
  return items;
}

function detectLabel(by: string): string {
  if (by === "icmp+tcp") return "ICMP+TCP";
  if (by === "icmp") return "ICMP";
  if (by === "tcp") return "TCP";
  if (by === "tcp-rst") return "RST";
  return "";
}

function scopeLabel(scope: ScanResult["scope"]) {
  return ({ private: "内网", public: "公网", loopback: "回环", "link-local": "链路本地" })[scope] || scope;
}

function latencyClass(value: number) {
  return value < 30 ? "latency-good" : value < 100 ? "latency-medium" : "latency-slow";
}

function formatLatency(value: number) {
  return `${value < 1 ? value.toFixed(1) : Math.round(value)} ms`;
}

function ipNumber(value: string) {
  return value.split(".").reduce((sum, part) => sum * 256 + Number(part), 0);
}

async function copyText(text: string, tip: string) {
  const ok = await writeClipboard(text);
  if (ok) message.success(tip);
  else message.error("复制失败，请手动复制");
}

function exportCsv() {
  if (filteredResults.value.length === 0) {
    message.warning("当前没有可导出的扫描结果");
    return;
  }
  const escape = (value: unknown) => `"${String(value ?? "").replaceAll('"', '""')}"`;
  const rows = [["IP", "状态", "变化", "主机名", "备注名", "MAC", "厂商", "延时(ms)", "检测方式", "开放端口与指纹"]];
  for (const item of filteredResults.value) {
    rows.push([
      item.ip,
      item.reachable ? "在线" : "无响应",
      item.diffStatus === "new" ? "新上线" : item.diffStatus === "offline" ? "刚离线" : "",
      item.hostname,
      savedHostNames.value[item.ip] || "",
      item.mac,
      item.vendor,
      item.latencyMs === null ? "" : String(item.latencyMs),
      detectLabel(item.detectedBy),
      item.openPorts
        .map((p) => {
          const extra = p.httpTitle || p.httpServer || p.banner || "";
          return extra ? `${p.port}/${p.service}(${extra})` : `${p.port}/${p.service}`;
        })
        .join("; "),
    ]);
  }
  const url = URL.createObjectURL(
    new Blob(["\ufeff" + rows.map((row) => row.map(escape).join(",")).join("\n")], {
      type: "text/csv;charset=utf-8",
    }),
  );
  const link = document.createElement("a");
  link.href = url;
  link.download = `network-scan-${(targetInput.value || "export").replaceAll(/[^\w.-]+/g, "-")}.csv`;
  link.click();
  window.setTimeout(() => URL.revokeObjectURL(url), 1000);
  message.success(`已导出 ${filteredResults.value.length} 条扫描结果`);
}

const onMobileChange = (e: MediaQueryListEvent) => {
  isMobile.value = e.matches;
  if (!e.matches) showSidebar.value = true;
};

onMounted(() => {
  mobileMql = window.matchMedia("(max-width: 820px)");
  isMobile.value = mobileMql.matches;
  showSidebar.value = !mobileMql.matches;
  mobileMql.addEventListener("change", onMobileChange);

  ensureControlSocket();
  fetchSshHosts()
    .then(({ hosts }) => {
      const map: Record<string, string> = {};
      for (const h of hosts || []) {
        if (h.host && h.name) map[h.host.trim()] = h.name.trim();
      }
      savedHostNames.value = map;
    })
    .catch(() => {});
});

onBeforeUnmount(() => {
  mobileMql?.removeEventListener("change", onMobileChange);
  stopElapsedTimer();
  if (scanning.value && socket?.readyState === WebSocket.OPEN) {
    socket.send(JSON.stringify({ type: "cancel" }));
  }
  detachSocket(socket);
  detachSocket(deepSocket);
});
</script>

<style scoped>
/* Unified Workbench Shell (matches NetDebugTool design tokens) */
.ns-workspace {
  display: flex;
  width: 100%;
  height: 100dvh;
  overflow: hidden;
  background: #ffffff;
  color: #1e293b;
}

.ns-mobile-backdrop {
  position: fixed;
  inset: 0;
  z-index: 35;
  background: rgba(15, 23, 42, 0.35);
}

/* Left Sidebar */
.ns-sidebar {
  width: 272px;
  flex-shrink: 0;
  display: flex;
  flex-direction: column;
  height: 100%;
  background: #f8fafc;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  user-select: none;
}

.ns-sidebar.is-drawer {
  position: fixed;
  top: 0;
  left: 0;
  bottom: 0;
  z-index: 40;
  width: min(84vw, 300px);
  box-shadow: 0 12px 36px rgba(15, 23, 42, 0.18);
}

.ns-sidebar-top {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: calc(10px + env(safe-area-inset-top, 0px)) 12px 10px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
}

.ns-home-logo {
  width: 32px;
  height: 32px;
  padding: 0;
  border: none;
  background: transparent;
  border-radius: 8px;
  overflow: hidden;
  cursor: pointer;
  flex-shrink: 0;
}

.ns-home-logo img {
  width: 100%;
  height: 100%;
  display: block;
}

.ns-brand-meta {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  line-height: 1.25;
}

.ns-brand-title {
  font-size: 14px;
  font-weight: 700;
  color: #0f172a;
}

.ns-brand-meta small {
  font-size: 11.5px;
  color: #64748b;
}

.ns-collapse-btn,
.ns-close-drawer {
  width: 28px;
  height: 28px;
  border: none;
  background: transparent;
  color: #64748b;
  border-radius: 6px;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  font-size: 18px;
}

.ns-collapse-btn:hover,
.ns-close-drawer:hover {
  background: rgba(15, 23, 42, 0.06);
  color: #0f172a;
}

.ns-sidebar-scroll {
  flex: 1;
  min-height: 0;
  overflow-y: auto;
  padding: 10px 10px 16px;
  display: flex;
  flex-direction: column;
  gap: 16px;
}

.ns-side-section {
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.ns-side-heading {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 0 4px;
  font-size: 11.5px;
  font-weight: 700;
  color: #64748b;
  text-transform: uppercase;
  letter-spacing: 0.02em;
}

.ns-side-link {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 11.5px;
  font-weight: 500;
  cursor: pointer;
  padding: 0 2px;
}

.ns-side-link:hover {
  text-decoration: underline;
}

.ns-side-count {
  font-size: 11px;
  font-weight: 600;
  color: #2563eb;
}

.ns-side-empty {
  padding: 6px 8px;
  font-size: 12px;
  color: #94a3b8;
}

.ns-side-list {
  display: flex;
  flex-direction: column;
  gap: 2px;
}

.ns-side-item {
  width: 100%;
  border: 1px solid transparent;
  background: transparent;
  border-radius: 7px;
  padding: 6px 8px;
  display: flex;
  align-items: center;
  gap: 8px;
  text-align: left;
  cursor: pointer;
  color: #334155;
  font-size: 12.5px;
}

.ns-side-item:hover:not(:disabled) {
  background: rgba(15, 23, 42, 0.05);
}

.ns-side-item.active {
  background: rgba(37, 99, 235, 0.1);
  border-color: rgba(37, 99, 235, 0.2);
  color: #1d4ed8;
  font-weight: 600;
}

.ns-side-item--compact {
  justify-content: space-between;
  padding: 6px 9px;
}

.ns-iface-badge {
  font-size: 10.5px;
  font-weight: 700;
  padding: 2px 6px;
  border-radius: 4px;
  background: #e2e8f0;
  color: #475569;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.ns-side-item.active .ns-iface-badge {
  background: #dbeafe;
  color: #1d4ed8;
}

.ns-side-main {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  line-height: 1.3;
}

.ns-side-main strong {
  font-size: 12.5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.ns-side-main small {
  font-size: 11px;
  color: #64748b;
  font-weight: 400;
}

.ns-mono-label {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12px;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.ns-preset-cnt {
  font-size: 11px;
  color: #94a3b8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.ns-options-stack {
  display: flex;
  flex-direction: column;
  gap: 8px;
  padding: 8px;
  border-radius: 8px;
  background: #ffffff;
  border: 1px solid rgba(48, 67, 86, 0.1);
}

.ns-opt-field {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  font-size: 12px;
  color: #475569;
}

.ns-side-select,
.ns-side-input {
  width: 110px;
  height: 28px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  border-radius: 6px;
  padding: 0 7px;
  font-size: 12px;
  color: #0f172a;
  background: #ffffff;
  outline: none;
}

.ns-side-select:focus,
.ns-side-input:focus {
  border-color: #2563eb;
}

.ns-opt-check {
  display: flex;
  align-items: center;
  gap: 7px;
  font-size: 12px;
  color: #334155;
  cursor: pointer;
}

.ns-opt-check input {
  accent-color: #2563eb;
}

/* Main Right Workbench */
.ns-main {
  flex: 1;
  min-width: 0;
  height: 100%;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

/* Topbar (44px, identical to NetDebugTool) */
.ns-topbar {
  min-height: calc(44px + env(safe-area-inset-top, 0px));
  display: flex;
  align-items: center;
  gap: 8px;
  padding: env(safe-area-inset-top, 0px) 10px 0;
  background: #f1f5f9;
  border-bottom: 1px solid rgba(48, 67, 86, 0.14);
  flex-shrink: 0;
}

.ns-top-nav-group {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  flex-shrink: 0;
}

.ns-cmdp-btn {
  height: 30px;
}

.ns-top-icon-btn {
  width: 30px;
  height: 30px;
  border: 1px solid rgba(48, 67, 86, 0.14);
  background: #ffffff;
  color: #475569;
  border-radius: 6px;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  flex-shrink: 0;
}

.ns-filter-tabs {
  height: 100%;
  display: flex;
  align-items: flex-end;
  gap: 3px;
  overflow-x: auto;
  scrollbar-width: none;
}

.ns-ftab {
  height: 35px;
  padding: 0 12px;
  border-radius: 7px 7px 0 0;
  border: 1px solid transparent;
  border-bottom: none;
  background: rgba(255, 255, 255, 0.55);
  color: #64748b;
  font-size: 12.5px;
  font-weight: 500;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  white-space: nowrap;
}

.ns-ftab:hover {
  background: rgba(255, 255, 255, 0.85);
  color: #334155;
}

.ns-ftab.active {
  background: #ffffff;
  color: #0f172a;
  font-weight: 600;
  border-color: rgba(48, 67, 86, 0.14);
  position: relative;
}

.ns-ftab.active::after {
  content: "";
  position: absolute;
  left: 0;
  right: 0;
  bottom: -1px;
  height: 2px;
  background: #ffffff;
}

.ns-ftab--diff {
  color: #0f766e;
}

.ns-ftab-cnt {
  font-size: 11px;
  color: #64748b;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.ns-top-controls {
  margin-left: auto;
  display: flex;
  align-items: center;
  gap: 6px;
  flex-shrink: 0;
}

.ns-top-search {
  height: 28px;
  width: 210px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  padding: 0 9px;
  font-size: 12px;
  color: #0f172a;
  outline: none;
}

.ns-top-search:focus {
  border-color: #2563eb;
}

.ns-top-select {
  height: 28px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  padding: 0 7px;
  outline: none;
}

.ns-top-btn {
  height: 28px;
  padding: 0 10px;
  border: 1px solid rgba(48, 67, 86, 0.16);
  border-radius: 6px;
  background: #ffffff;
  color: #334155;
  font-size: 12px;
  font-weight: 500;
  text-decoration: none;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  white-space: nowrap;
}

.ns-top-btn:hover:not(:disabled) {
  background: #f8fafc;
  border-color: rgba(48, 67, 86, 0.28);
}

.ns-top-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

/* Composite Target Bar (matches NetDebug URL Bar) */
.ns-target-bar {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 10px 14px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
  background: #ffffff;
  flex-shrink: 0;
}

.ns-target-composite {
  flex: 1;
  min-width: 0;
  height: 38px;
  display: flex;
  align-items: center;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 8px;
  background: #f8fafc;
  transition: border-color 0.15s, background 0.15s, box-shadow 0.15s;
}

.ns-target-composite:focus-within {
  background: #ffffff;
  border-color: #2563eb;
  box-shadow: 0 0 0 3px rgba(37, 99, 235, 0.12);
}

.ns-proto-badge {
  height: 100%;
  padding: 0 12px;
  display: inline-flex;
  align-items: center;
  font-size: 12px;
  font-weight: 800;
  color: #2563eb;
  border-right: 1px solid rgba(48, 67, 86, 0.14);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  flex-shrink: 0;
}

.ns-target-input {
  flex: 1;
  min-width: 0;
  height: 100%;
  border: none;
  background: transparent;
  padding: 0 10px;
  font-size: 13.5px;
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  outline: none;
}

.ns-target-input::placeholder {
  font-family: inherit;
  color: #94a3b8;
  font-size: 13px;
}

.ns-clear-btn {
  border: none;
  background: transparent;
  color: #94a3b8;
  font-size: 16px;
  width: 26px;
  height: 26px;
  border-radius: 50%;
  cursor: pointer;
}

.ns-ports-toggle {
  height: 100%;
  border: none;
  border-left: 1px solid rgba(48, 67, 86, 0.14);
  background: transparent;
  padding: 0 11px;
  font-size: 12px;
  font-weight: 600;
  color: #475569;
  cursor: pointer;
  white-space: nowrap;
  flex-shrink: 0;
}

.ns-ports-toggle:hover,
.ns-ports-toggle.active {
  color: #2563eb;
  background: rgba(37, 99, 235, 0.05);
}

.ns-scan-btn {
  height: 38px;
  min-width: 94px;
  padding: 0 18px;
  border: none;
  border-radius: 8px;
  background: #2563eb;
  color: #ffffff;
  font-size: 13.5px;
  font-weight: 600;
  cursor: pointer;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 6px;
  flex-shrink: 0;
}

.ns-scan-btn:hover:not(:disabled) {
  background: #1d4ed8;
}

.ns-scan-btn:disabled {
  opacity: 0.45;
  cursor: not-allowed;
}

.ns-scan-btn--stop {
  background: #dc2626;
}

.ns-scan-btn--stop:hover {
  background: #b91c1c;
}

.ns-spinner {
  width: 12px;
  height: 12px;
  border: 2px solid rgba(255, 255, 255, 0.35);
  border-top-color: #ffffff;
  border-radius: 50%;
  animation: ns-spin 0.7s linear infinite;
}

@keyframes ns-spin {
  to {
    transform: rotate(360deg);
  }
}

.ns-ports-drawer {
  padding: 8px 14px;
  background: #f8fafc;
  border-bottom: 1px solid rgba(48, 67, 86, 0.1);
  flex-shrink: 0;
}

.ns-error-banner {
  margin: 8px 14px 0;
  padding: 7px 12px;
  border-radius: 6px;
  background: #fef2f2;
  border: 1px solid #fecaca;
  color: #991b1b;
  font-size: 12.5px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  flex-shrink: 0;
}

.ns-err-close {
  border: none;
  background: transparent;
  color: #991b1b;
  font-size: 16px;
  cursor: pointer;
}

/* Slim Metrics Strip (matches NetDebug ResponsePane header) */
.ns-metrics-bar {
  position: relative;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 7px 14px;
  background: #fafcfd;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
  flex-wrap: wrap;
  flex-shrink: 0;
}

.ns-metrics-left,
.ns-metrics-right {
  display: flex;
  align-items: center;
  gap: 10px;
  font-size: 12px;
  color: #64748b;
  flex-wrap: wrap;
}

.ns-status-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #94a3b8;
}

.ns-status-dot.is-running {
  background: #2563eb;
  box-shadow: 0 0 0 3px rgba(37, 99, 235, 0.2);
}

.ns-status-dot.is-done {
  background: #16a34a;
}

.ns-state-text {
  color: #0f172a;
  font-size: 12.5px;
}

.ns-metric-chip strong,
.ns-metrics-right strong {
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.ns-metric-chip strong.is-green {
  color: #16a34a;
}

.ns-progress-rail {
  position: absolute;
  left: 0;
  right: 0;
  bottom: 0;
  height: 2px;
  background: rgba(37, 99, 235, 0.12);
}

.ns-progress-fill {
  height: 100%;
  background: #2563eb;
  transition: width 0.18s ease;
}

.ns-progress-fill.is-done {
  background: #16a34a;
}

/* Full-Height Results Table */
.ns-table-host {
  flex: 1;
  min-height: 0;
  overflow: auto;
  background: #ffffff;
}

.ns-table {
  width: 100%;
  min-width: 880px;
  border-collapse: collapse;
  font-size: 12.5px;
  color: #1e293b;
}

.ns-table th {
  position: sticky;
  top: 0;
  z-index: 2;
  padding: 8px 12px;
  background: #f8fafc;
  color: #475569;
  font-size: 12px;
  font-weight: 600;
  text-align: left;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
  white-space: nowrap;
}

.ns-table td {
  padding: 9px 12px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
  vertical-align: top;
}

.ns-table tbody tr:hover td {
  background: rgba(37, 99, 235, 0.025);
}

.ns-table tr.unreachable {
  color: #94a3b8;
}

.ns-table tr.row-new td {
  background: rgba(22, 163, 74, 0.045);
}

.ns-table tr.row-gone td {
  background: rgba(220, 38, 38, 0.04);
}

.status-cell {
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.status-badges {
  display: flex;
  flex-wrap: wrap;
  gap: 4px;
}

.micro-badge {
  font-size: 10px;
  padding: 1px 5px;
  border-radius: 4px;
  background: #f1f5f9;
  color: #64748b;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.micro-badge--new {
  background: #dcfce7;
  color: #15803d;
  font-weight: 600;
}

.micro-badge--gone {
  background: #fee2e2;
  color: #b91c1c;
  font-weight: 600;
}

.reachability {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  white-space: nowrap;
}

.reachability i {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  background: #94a3b8;
}

.reachability.online {
  color: #16a34a;
  font-weight: 600;
}

.reachability.online i {
  background: #16a34a;
  box-shadow: 0 0 0 3px rgba(22, 163, 74, 0.16);
}

.ip-line {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}

.copy-code-btn {
  border: none;
  background: transparent;
  padding: 0;
  color: #0f172a;
  font: 600 12.5px/1.4 ui-monospace, SFMono-Regular, Menlo, monospace;
  cursor: pointer;
}

.copy-code-btn:hover {
  color: #2563eb;
  text-decoration: underline;
}

.copy-code-btn--mac {
  font-weight: 500;
  font-size: 11.5px;
  color: #334155;
}

.tag-local {
  font-size: 10px;
  font-weight: 700;
  padding: 1px 5px;
  border-radius: 4px;
  background: #dbeafe;
  color: #1d4ed8;
}

.tag-saved {
  font-size: 10.5px;
  font-weight: 600;
  padding: 1px 6px;
  border-radius: 4px;
  background: #f3e8ff;
  color: #7e22ce;
}

.sub-meta {
  display: flex;
  align-items: center;
  gap: 6px;
  margin-top: 2px;
  color: #64748b;
  font-size: 11px;
}

.hostname-text {
  max-width: 155px;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  color: #334155;
}

.vendor-text {
  margin-top: 2px;
  font-size: 11px;
  color: #64748b;
}

.muted-dash {
  color: #cbd5e1;
}

.latency-good {
  color: #16a34a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.latency-medium {
  color: #d97706;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.latency-slow {
  color: #dc2626;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.ports-cell {
  display: flex;
  flex-direction: column;
  gap: 5px;
}

.port-list {
  display: flex;
  flex-wrap: wrap;
  gap: 5px;
}

.port-chip-group {
  display: inline-flex;
  align-items: center;
  gap: 2px;
}

.port-tag-link {
  text-decoration: none;
}

.port-pill {
  display: inline-flex;
  align-items: center;
  padding: 2px 7px;
  border-radius: 5px;
  background: #f1f5f9;
  color: #334155;
  font-size: 11.5px;
  font-weight: 500;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.port-tag-link:hover .port-pill {
  background: #dbeafe;
  color: #1d4ed8;
}

.port-pill--ok {
  background: #dcfce7;
  color: #15803d;
}

.web-open-btn {
  display: inline-flex;
  align-items: center;
  justify-content: center;
  width: 18px;
  height: 20px;
  border-radius: 4px;
  color: #64748b;
  font-size: 11px;
  text-decoration: none;
}

.web-open-btn:hover {
  background: rgba(37, 99, 235, 0.1);
  color: #2563eb;
}

.fingerprint-list {
  display: flex;
  flex-wrap: wrap;
  gap: 4px 8px;
  font-size: 11px;
  color: #475569;
}

.fp-item {
  background: #f8fafc;
  border: 1px solid rgba(48, 67, 86, 0.1);
  border-radius: 4px;
  padding: 1px 6px;
  max-width: 320px;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.fp-item strong {
  color: #2563eb;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.row-actions {
  display: inline-flex;
  align-items: center;
  gap: 10px;
  white-space: nowrap;
}

.action-link {
  border: none;
  background: transparent;
  padding: 0;
  font-size: 12px;
  font-weight: 600;
  text-decoration: none;
  cursor: pointer;
  white-space: nowrap;
}

.action-link:hover:not(:disabled) {
  text-decoration: underline;
}

.action-link:disabled {
  opacity: 0.4;
  cursor: not-allowed;
}

.action-link--term {
  color: #0f766e;
}

.action-link--debug {
  color: #2563eb;
}

.action-link--deep {
  color: #7c3aed;
}

.action-link--muted {
  color: #64748b;
  font-weight: 500;
}

.empty-results {
  height: 220px;
  color: #94a3b8;
  text-align: center;
  vertical-align: middle !important;
  font-size: 13px;
}

/* Deep Port Scan Modal */
.deep-modal-body {
  display: flex;
  flex-direction: column;
  gap: 12px;
}

.deep-presets {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}

.ns-side-label {
  font-size: 12px;
  color: #64748b;
  font-weight: 600;
}

.preset-btn {
  border: 1px solid rgba(48, 67, 86, 0.18);
  background: #ffffff;
  color: #475569;
  font-size: 12px;
  padding: 3px 9px;
  border-radius: 6px;
  cursor: pointer;
}

.preset-btn.active {
  background: #2563eb;
  border-color: #2563eb;
  color: #ffffff;
}

.deep-input-row {
  display: flex;
  gap: 8px;
}

.deep-progress {
  display: flex;
  flex-direction: column;
  gap: 4px;
  font-size: 12px;
  color: #64748b;
}

.deep-results-list {
  max-height: 300px;
  overflow-y: auto;
  border: 1px solid rgba(48, 67, 86, 0.14);
  border-radius: 8px;
  padding: 6px;
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.deep-port-row {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: 5px 8px;
  border-radius: 6px;
  background: #f8fafc;
  font-size: 12px;
}

.deep-port-lat {
  color: #64748b;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.deep-port-fp {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  color: #334155;
}

.deep-empty {
  text-align: center;
  color: #94a3b8;
  padding: 20px;
  font-size: 12.5px;
}

@media (max-width: 820px) {
  .ns-topbar {
    height: auto;
    flex-wrap: wrap;
    row-gap: 6px;
    padding: calc(6px + env(safe-area-inset-top, 0px)) 8px 6px;
  }

  .ns-top-icon-btn {
    width: 34px;
    height: 34px;
  }

  .ns-cmdp-btn {
    min-width: 34px;
    height: 34px;
    padding: 0 6px;
  }

  .ns-cmdp-btn kbd {
    display: none;
  }

  .ns-filter-tabs {
    flex: 1 1 auto;
    height: auto;
    align-items: center;
    min-width: 0;
  }

  .ns-ftab {
    height: 32px;
    border-radius: 6px;
    border-bottom: 1px solid transparent;
    padding: 0 9px;
  }

  .ns-ftab.active::after {
    display: none;
  }

  .ns-top-controls {
    flex: 1 1 100%;
    margin-left: 0;
    justify-content: space-between;
  }

  .ns-top-search {
    flex: 1;
    width: auto;
    min-width: 110px;
    height: 32px;
  }

  .ns-top-btn {
    height: 32px;
  }

  .ns-top-controls .ns-top-select {
    display: none;
  }

  .ns-target-bar {
    flex-wrap: wrap;
    padding: 8px 10px;
  }

  .ns-target-composite {
    flex: 1 1 100%;
  }

  .ns-scan-btn {
    width: 100%;
  }

  .row-actions {
    gap: 4px;
  }

  .action-link {
    min-height: 32px;
    padding: 4px 8px;
    display: inline-flex;
    align-items: center;
    border-radius: 5px;
    background: rgba(15, 23, 42, 0.04);
  }

  .web-open-btn {
    min-width: 32px;
    min-height: 32px;
    padding: 4px 8px;
    width: auto;
    height: auto;
  }
}
</style>
