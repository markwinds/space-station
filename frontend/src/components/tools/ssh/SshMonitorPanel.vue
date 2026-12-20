<template>
  <section class="ssh-monitor">
    <header class="ssh-monitor__header">
      <div class="ssh-monitor__title-group">
        <span class="ssh-monitor__dot" :class="statusClass" />
        <strong>设备监测</strong>
        <n-select
          v-model:value="viewRange"
          size="tiny"
          :options="rangeOptions"
          class="ssh-monitor__range"
        />
      </div>
      <div class="ssh-monitor__controls">
        <div v-if="viewRange === 'live'" class="ssh-monitor__interval-input" title="自定义实时采样间隔（1–300 秒）">
          <n-input-number
            v-model:value="liveIntervalSeconds"
            size="tiny"
            :min="1"
            :max="300"
            :step="1"
            :show-button="false"
            class="ssh-monitor__interval-num"
          >
            <template #suffix>秒</template>
          </n-input-number>
        </div>
        <n-button v-if="viewRange !== 'custom'" size="tiny" secondary @click="togglePaused">
          {{ paused ? "继续" : "暂停" }}
        </n-button>
        <n-button v-else size="tiny" secondary @click="refreshNow">刷新</n-button>
        <n-button
          v-if="viewRange === 'live'"
          size="tiny"
          secondary
          :disabled="timestamps.length === 0"
          title="清空当前实时曲线"
          @click="clearLiveHistory"
        >
          清空
        </n-button>
        <n-button
          size="tiny"
          :type="persistConfig.enabled ? 'success' : 'default'"
          secondary
          title="配置后台常驻持续采集与 SQLite 历史保留时长"
          @click="openPersistModal"
        >
          <span class="ssh-monitor__persist-dot" :class="{ active: persistConfig.enabled }" />
          {{ persistConfig.enabled ? "后台采集中" : "持久化" }}
        </n-button>
        <n-button size="tiny" secondary :disabled="timestamps.length === 0" title="导出当前视图 CSV" @click="exportCsv">
          CSV
        </n-button>
        <n-button size="tiny" secondary type="primary" :disabled="!hasAnyData" title="把当前指标与趋势发给 AI 分析" @click="handleAskAi">
          <template #icon><n-icon><SparklesOutline /></n-icon></template>
          AI 分析
        </n-button>
      </div>
    </header>

    <div v-if="viewRange === 'custom'" class="ssh-monitor__custom-range">
      <n-date-picker
        v-model:value="customDateRange"
        type="datetimerange"
        size="small"
        clearable
        class="ssh-monitor__date-picker"
      />
      <n-button size="small" type="primary" secondary :disabled="!customDateRange" @click="refreshNow">
        查询
      </n-button>
    </div>

    <div class="ssh-monitor__body">
      <div v-if="errorMessage" class="ssh-monitor__alert is-error">
        <span>{{ errorMessage }}</span>
        <div class="ssh-monitor__alert-actions">
          <n-button v-if="needsCredentials" size="tiny" type="primary" @click="emit('requestCredentials')">
            输入凭据
          </n-button>
          <n-button size="tiny" secondary @click="refreshNow">重试</n-button>
        </div>
      </div>

      <div v-else-if="unsupportedMessage" class="ssh-monitor__alert">
        <span>{{ unsupportedMessage }}</span>
      </div>

      <div v-else-if="viewRange !== 'live' && !loading && timestamps.length === 0" class="ssh-monitor__alert">
        <span>
          该时间范围内暂无持久化采样记录。
          {{ persistConfig.enabled ? "后台采集刚启动，请等待几秒后自动刷新。" : "开启「持久化」后，关闭页面也会在后端持续采样并存入 SQLite。" }}
        </span>
        <div class="ssh-monitor__alert-actions">
          <n-button v-if="!persistConfig.enabled" size="tiny" type="primary" @click="openPersistModal">
            开启后台采集
          </n-button>
          <n-button size="tiny" secondary @click="viewRange = 'live'">切回实时</n-button>
        </div>
      </div>

      <div v-else-if="!hasAnyData && loading" class="ssh-monitor__loading">
        <n-spin size="medium" />
        <span>{{ viewRange === "live" ? "正在建立监测采集通道…" : "正在加载 SQLite 历史曲线…" }}</span>
      </div>

      <template v-else-if="hasAnyData">
        <!-- Layer 1: Host Overview Strip -->
        <section class="ssh-monitor__overview" aria-label="主机概览">
          <div class="ssh-monitor__kpi">
            <span>主机 / 内核</span>
            <strong :title="`${hostSummary.hostname} · ${hostSummary.kernel}`">
              {{ hostSummary.hostname || host.name || host.host }}
            </strong>
            <small>{{ hostSummary.arch || "Linux" }} {{ hostSummary.kernel }}</small>
          </div>
          <div class="ssh-monitor__kpi">
            <span>运行时间</span>
            <strong>{{ hostSummary.uptimeSeconds > 0 ? formatUptime(hostSummary.uptimeSeconds) : "--" }}</strong>
            <small>{{ viewRange === "live" ? `每 ${liveIntervalSeconds} 秒采样` : `历史 · ${rangeLabel}` }}</small>
          </div>
          <div class="ssh-monitor__kpi">
            <span>系统负载</span>
            <strong>{{ hostSummary.load1.toFixed(2) }} / {{ hostSummary.load5.toFixed(2) }} / {{ hostSummary.load15.toFixed(2) }}</strong>
            <small>1m / 5m / 15m</small>
          </div>
        </section>

        <!-- Layer 2: Host Resource Cards (CPU / Memory / System FD cleanly separated) -->
        <div class="ssh-monitor__section-label">系统资源</div>

        <!-- Card 2.1: CPU & Per-Core -->
        <section class="ssh-monitor__card">
          <header class="ssh-monitor__card-head">
            <div class="ssh-monitor__card-title">
              <h4>CPU 占用</h4>
              <strong class="ssh-monitor__big-val" :class="usageLevelClass(currentTotalCpu)">
                {{ currentTotalCpu !== null ? `${currentTotalCpu.toFixed(1)}%` : "--" }}
              </strong>
              <span v-if="currentCpuBreakdown" class="ssh-monitor__sub">
                用户 {{ currentCpuBreakdown.user.toFixed(1) }}% · 系统 {{ currentCpuBreakdown.system.toFixed(1) }}% · IO {{ currentCpuBreakdown.iowait.toFixed(1) }}%
              </span>
            </div>
            <div class="ssh-monitor__mini-actions">
              <button type="button" class="ssh-monitor__chip-btn" @click="pinTopHotCores">热点 2 核</button>
              <button v-if="coreIds.length <= 16" type="button" class="ssh-monitor__chip-btn" @click="pinAllCores">
                全选
              </button>
              <button v-if="selectedCores.length > 0" type="button" class="ssh-monitor__chip-btn" @click="clearPinnedCores">
                仅总计
              </button>
            </div>
          </header>

          <monitor-line-chart
            :series="cpuChartSeries"
            :timestamps="timestamps"
            :min-y="0"
            :max-y="100"
            unit="%"
          />

          <div v-if="coreList.length > 0" class="ssh-monitor__cores">
            <button
              v-for="core in coreList"
              :key="core.id"
              type="button"
              class="ssh-monitor__core-tile"
              :class="{
                active: selectedCores.includes(core.id),
                'is-warm': core.usage !== null && core.usage >= 65 && core.usage < 88,
                'is-hot': core.usage !== null && core.usage >= 88,
              }"
              :style="selectedCores.includes(core.id) ? { borderColor: coreColor(core.id) } : undefined"
              :title="`${core.id}：点击${selectedCores.includes(core.id) ? '取消固定' : '叠加到折线图'}`"
              @click="toggleCore(core.id)"
            >
              <span class="ssh-monitor__core-name">{{ core.shortLabel }}</span>
              <strong class="ssh-monitor__core-val">{{ core.usage !== null ? `${Math.round(core.usage)}%` : "--" }}</strong>
              <span class="ssh-monitor__core-bar">
                <span
                  class="ssh-monitor__core-fill"
                  :style="{
                    width: `${Math.max(0, Math.min(100, core.usage ?? 0))}%`,
                    backgroundColor: selectedCores.includes(core.id) ? coreColor(core.id) : undefined,
                  }"
                />
              </span>
            </button>
          </div>
        </section>

        <!-- Card 2.2: Memory -->
        <section class="ssh-monitor__card">
          <header class="ssh-monitor__card-head">
            <div class="ssh-monitor__card-title">
              <h4>内存占用</h4>
              <strong class="ssh-monitor__big-val" :class="usageLevelClass(currentMemPercent)">
                {{ currentMemPercent !== null ? `${currentMemPercent.toFixed(1)}%` : "--" }}
              </strong>
              <span v-if="currentMemory" class="ssh-monitor__sub">
                {{ formatKiB(currentMemory.usedKiB) }} / {{ formatKiB(currentMemory.totalKiB) }}
              </span>
            </div>
          </header>

          <monitor-line-chart
            :series="memoryChartSeries"
            :timestamps="timestamps"
            :min-y="0"
            :max-y="100"
            unit="%"
          />

          <div v-if="currentMemory" class="ssh-monitor__kv-grid">
            <div class="ssh-monitor__kv">
              <span>可用</span>
              <strong>{{ formatKiB(currentMemory.availableKiB) }}</strong>
            </div>
            <div class="ssh-monitor__kv">
              <span>缓存 / 缓冲</span>
              <strong>{{ formatKiB(currentMemory.cachedKiB) }}</strong>
            </div>
            <div class="ssh-monitor__kv">
              <span>Swap</span>
              <strong>
                {{ currentMemory.swapTotalKiB > 0
                  ? `${formatKiB(currentMemory.swapUsedKiB)} / ${formatKiB(currentMemory.swapTotalKiB)}`
                  : "未启用" }}
              </strong>
            </div>
          </div>
        </section>

        <!-- Card 2.3: System FD (cleanly separated from process monitoring!) -->
        <section class="ssh-monitor__card">
          <header class="ssh-monitor__card-head">
            <div class="ssh-monitor__card-title">
              <h4>系统 FD 占用</h4>
              <strong class="ssh-monitor__big-val">
                {{ currentSystemFd ? currentSystemFd.allocated.toLocaleString() : "--" }}
              </strong>
              <span class="ssh-monitor__sub">已分配句柄数</span>
            </div>
            <button type="button" class="ssh-monitor__chip-btn" @click="showSystemFdChart = !showSystemFdChart">
              {{ showSystemFdChart ? "收起曲线" : "展开曲线" }}
            </button>
          </header>

          <monitor-line-chart
            v-if="showSystemFdChart"
            :series="systemFdChartSeries"
            :timestamps="timestamps"
            :min-y="0"
            unit=""
            :height="112"
          />
        </section>

        <!-- Layer 3: Process Monitoring (dedicated independent module) -->
        <div class="ssh-monitor__section-label">指定进程监测（CPU · 内存 · FD · 线程）</div>

        <section class="ssh-monitor__card">
          <header class="ssh-monitor__card-head">
            <div class="ssh-monitor__card-title">
              <h4>进程追踪</h4>
              <span class="ssh-monitor__sub">
                {{ watchedTargets.length > 0 ? `已配置 ${watchedTargets.length} 个目标` : "按 PID 或进程名添加" }}
              </span>
            </div>
            <div class="ssh-monitor__mini-actions">
              <button
                type="button"
                class="ssh-monitor__chip-btn"
                :class="{ active: processChartMetric === 'fd' }"
                @click="processChartMetric = 'fd'"
              >
                FD 占用
              </button>
              <button
                type="button"
                class="ssh-monitor__chip-btn"
                :class="{ active: processChartMetric === 'rss' }"
                @click="processChartMetric = 'rss'"
              >
                RSS 内存
              </button>
              <button
                type="button"
                class="ssh-monitor__chip-btn"
                :class="{ active: processChartMetric === 'cpu' }"
                @click="processChartMetric = 'cpu'"
              >
                CPU %
              </button>
            </div>
          </header>

          <form class="ssh-monitor__watch-form" @submit.prevent="addManualWatchTarget">
            <n-input
              v-model:value="watchInput"
              size="tiny"
              clearable
              placeholder="输入 PID（如 1234）或进程名关键字（如 nginx）回车添加"
            />
            <n-button size="tiny" type="primary" secondary attr-type="submit" :disabled="!watchInput.trim()">
              添加
            </n-button>
            <n-button size="tiny" secondary @click="openProcessPicker">
              选择进程
            </n-button>
          </form>

          <div v-if="watchedTargets.length > 0" class="ssh-monitor__watch-tags">
            <span v-for="target in watchedTargets" :key="target.key" class="ssh-monitor__watch-tag">
              {{ target.kind === "pid" ? `PID ${target.value}` : `名称: ${target.value}` }}
              <button type="button" aria-label="移除监控目标" @click="removeWatchTarget(target.key)">×</button>
            </span>
          </div>

          <monitor-line-chart
            v-if="processChartSeries.length > 0"
            :series="processChartSeries"
            :timestamps="timestamps"
            :min-y="0"
            :max-y="processChartMetric === 'cpu' ? undefined : undefined"
            :unit="processChartMetric === 'rss' ? 'MiB' : processChartMetric === 'cpu' ? '%' : ''"
            :limit-value="singleProcessFdLimit"
            :limit-label="singleProcessFdLimit ? `软上限 ${singleProcessFdLimit}` : ''"
          />

          <div v-if="watchedTargets.length === 0 && resolvedWatchedProcesses.length === 0" class="ssh-monitor__hint">
            点击「选择进程」或输入进程名/PID，可同时监测目标进程的 FD 占用（含软上限告警与 FD 分布诊断）、RSS 内存、进程 CPU% 与线程数；开启后台持久化后也会同步持续记录。
          </div>

          <div v-else class="ssh-monitor__proc-list">
            <div v-for="proc in resolvedWatchedProcesses" :key="proc.pid" class="ssh-monitor__proc-card">
              <div class="ssh-monitor__proc-head">
                <div class="ssh-monitor__proc-id">
                  <span class="mon-chart__dot" :style="{ backgroundColor: proc.color }" />
                  <strong>{{ proc.comm || `PID ${proc.pid}` }}</strong>
                  <code>#{{ proc.pid }}</code>
                  <span v-if="proc.matchedPattern" class="ssh-monitor__proc-match">匹配: {{ proc.matchedPattern }}</span>
                </div>
                <n-button size="tiny" secondary @click="inspectFds(proc.pid)">
                  FD 分布
                </n-button>
              </div>
              <div v-if="proc.cmdline" class="ssh-monitor__proc-cmd" :title="proc.cmdline">{{ proc.cmdline }}</div>
              <div class="ssh-monitor__proc-metrics">
                <div>
                  <span>FD 占用</span>
                  <strong v-if="proc.fdReadable" :class="usageLevelClass(proc.fdPercent)">
                    {{ proc.fdCount }}
                    <template v-if="proc.fdSoftLimit > 0">
                      / {{ proc.fdSoftLimit }} ({{ proc.fdPercent !== null ? proc.fdPercent.toFixed(1) : "0" }}%)
                    </template>
                  </strong>
                  <strong v-else class="is-muted">无权限读取</strong>
                </div>
                <div>
                  <span>RSS 内存</span>
                  <strong>{{ formatKiB(proc.rssKiB) }}</strong>
                </div>
                <div>
                  <span>进程 CPU</span>
                  <strong>{{ proc.cpuPercent !== null ? `${proc.cpuPercent.toFixed(1)}%` : "--" }}</strong>
                </div>
                <div>
                  <span>线程</span>
                  <strong>{{ proc.threads }}</strong>
                </div>
              </div>
              <div v-if="proc.fdReadable && proc.fdPercent !== null" class="ssh-monitor__proc-bar">
                <div
                  class="ssh-monitor__proc-fill"
                  :class="usageLevelClass(proc.fdPercent)"
                  :style="{ width: `${Math.max(0, Math.min(100, proc.fdPercent))}%` }"
                />
              </div>
            </div>

            <div v-for="missing in missingTargets" :key="missing.key" class="ssh-monitor__proc-missing">
              <span>{{ missing.kind === "pid" ? `PID ${missing.value}` : `进程名 “${missing.value}”` }}</span>
              <small>未运行（等待启动或重启自动匹配）</small>
            </div>
          </div>
        </section>
      </template>
    </div>

    <!-- Persistence & Background Collector Modal -->
    <n-modal
      v-model:show="showPersistModal"
      class="terminal-dialog ssh-monitor-dialog--persist"
      preset="card"
      title="后台持续采集与数据持久化"
    >
      <div class="ssh-monitor-persist">
        <div class="ssh-monitor-persist__row">
          <div>
            <strong>开启后台持续采集</strong>
            <p class="ssh-monitor-persist__hint">
              关闭浏览器或重启 Space Station 后，后端仍会自动保持采样并写入 <code>ssh-monitor.db</code>（SQLite）。需为该主机配置已保存凭据或 SSH Agent。
            </p>
          </div>
          <n-switch v-model:value="persistDraft.enabled" />
        </div>

        <div class="ssh-monitor-persist__grid">
          <div class="ssh-monitor-persist__field">
            <label>后台采样间隔（1–3600 秒）</label>
            <n-input-number v-model:value="persistDraft.intervalSeconds" :min="1" :max="3600" :step="1" size="small">
              <template #suffix>秒</template>
            </n-input-number>
            <div class="ssh-monitor-persist__presets">
              <button
                v-for="sec in [2, 5, 15, 60, 300]"
                :key="sec"
                type="button"
                class="ssh-monitor__chip-btn"
                :class="{ active: persistDraft.intervalSeconds === sec }"
                @click="persistDraft.intervalSeconds = sec"
              >
                {{ sec >= 60 ? `${sec / 60}分` : `${sec}秒` }}
              </button>
            </div>
          </div>
          <div class="ssh-monitor-persist__field">
            <label>历史保留时长（1–720 小时）</label>
            <n-input-number v-model:value="persistDraft.retentionHours" :min="1" :max="720" :step="1" size="small">
              <template #suffix>小时</template>
            </n-input-number>
            <div class="ssh-monitor-persist__presets">
              <button
                v-for="opt in retentionPresets"
                :key="opt.hours"
                type="button"
                class="ssh-monitor__chip-btn"
                :class="{ active: persistDraft.retentionHours === opt.hours }"
                @click="persistDraft.retentionHours = opt.hours"
              >
                {{ opt.label }}
              </button>
            </div>
          </div>
        </div>

        <div class="ssh-monitor-persist__stats">
          <div>
            <span>已持久化样本</span>
            <strong>{{ storageStats.sampleCount.toLocaleString() }} 条</strong>
          </div>
          <div>
            <span>最近后台采样</span>
            <strong>{{ collectorStatus.lastSampleMs ? formatDateTime(collectorStatus.lastSampleMs) : "暂无" }}</strong>
          </div>
          <div>
            <span>最早记录</span>
            <strong>{{ storageStats.oldestSampleMs ? formatDateTime(storageStats.oldestSampleMs) : "--" }}</strong>
          </div>
          <div>
            <span>后台监测进程</span>
            <strong>{{ watchedTargets.length }} 个目标（自动同步）</strong>
          </div>
        </div>

        <div v-if="collectorStatus.lastError" class="ssh-monitor__alert is-error">
          <span>后台采集提示：{{ collectorStatus.lastError }}</span>
        </div>

        <div class="ssh-monitor-persist__footer">
          <n-popconfirm @positive-click="handleClearPersistedHistory">
            <template #trigger>
              <n-button size="small" type="error" secondary :disabled="storageStats.sampleCount === 0">
                清空历史数据
              </n-button>
            </template>
            确认永久删除该主机的 {{ storageStats.sampleCount }} 条历史监测数据？
          </n-popconfirm>
          <div class="ssh-monitor-persist__footer-right">
            <n-button size="small" secondary @click="showPersistModal = false">取消</n-button>
            <n-button size="small" type="primary" :loading="savingPersist" @click="savePersistSettings">
              保存设置
            </n-button>
          </div>
        </div>
      </div>
    </n-modal>

    <!-- Process Picker Modal -->
    <n-modal
      v-model:show="showProcessPicker"
      class="terminal-dialog ssh-monitor-dialog--picker"
      preset="card"
      title="选择要监测的进程"
    >
      <div class="ssh-monitor-modal">
        <div class="ssh-monitor-modal__bar">
          <n-input
            v-model:value="processQuery"
            size="small"
            clearable
            placeholder="按 PID、进程名或命令行筛选…"
            @keydown.enter="loadProcessList"
          />
          <n-button size="small" secondary :loading="loadingProcesses" @click="loadProcessList">刷新</n-button>
        </div>
        <div v-if="loadingProcesses && processList.length === 0" class="ssh-monitor-modal__state">
          <n-spin size="small" />
          <span>正在读取远程进程列表…</span>
        </div>
        <div v-else-if="filteredProcessList.length === 0" class="ssh-monitor-modal__state">
          没有匹配的进程
        </div>
        <div v-else class="ssh-monitor-modal__list">
          <div v-for="item in filteredProcessList" :key="item.pid" class="ssh-monitor-modal__row">
            <div class="ssh-monitor-modal__main">
              <div class="ssh-monitor-modal__title">
                <strong>{{ item.comm || `PID ${item.pid}` }}</strong>
                <code>PID {{ item.pid }}</code>
                <span>RSS {{ formatKiB(item.rssKiB) }}</span>
                <span>线程 {{ item.threads }}</span>
                <span>FD {{ item.fdReadable ? item.fdCount : "无权限" }}</span>
              </div>
              <div v-if="item.cmdline" class="ssh-monitor-modal__cmd">{{ item.cmdline }}</div>
            </div>
            <div class="ssh-monitor-modal__btns">
              <n-button size="tiny" secondary @click="watchByPid(item.pid)">盯 PID</n-button>
              <n-button v-if="item.comm" size="tiny" type="primary" secondary @click="watchByPattern(item.comm)">
                按名监测
              </n-button>
            </div>
          </div>
        </div>
      </div>
    </n-modal>

    <!-- FD Detail Modal -->
    <n-modal
      v-model:show="showFdDetail"
      class="terminal-dialog ssh-monitor-dialog--fd"
      preset="card"
      :title="`进程 FD 分布 · PID ${fdDetailPid}`"
    >
      <div class="ssh-monitor-modal">
        <div v-if="loadingFdDetail" class="ssh-monitor-modal__state">
          <n-spin size="small" />
          <span>正在读取 /proc/{{ fdDetailPid }}/fd …</span>
        </div>
        <div v-else-if="fdDetailError" class="ssh-monitor__alert is-error">
          {{ fdDetailError }}
        </div>
        <div v-else-if="fdDetail && (!fdDetail.found || fdDetail.permissionDenied)" class="ssh-monitor__alert">
          {{ fdDetail.message || "无法读取 FD 详情" }}
        </div>
        <template v-else-if="fdDetail">
          <div class="ssh-monitor-fd__summary">
            <strong>{{ fdDetail.comm || `PID ${fdDetail.pid}` }}</strong>
            <span>总计 {{ fdDetail.total }} 个 FD</span>
            <span v-if="(fdDetail.softLimit ?? -1) > 0">
              软上限 {{ fdDetail.softLimit }} / 硬上限 {{ fdDetail.hardLimit }}
            </span>
            <span v-if="fdDetail.truncated">（仅抽样前 {{ fdDetail.sampled }} 个）</span>
          </div>
          <div v-if="fdDetail.categories" class="ssh-monitor-fd__cats">
            <div class="ssh-monitor-fd__cat"><span>Socket</span><strong>{{ fdDetail.categories.socket }}</strong></div>
            <div class="ssh-monitor-fd__cat"><span>Pipe</span><strong>{{ fdDetail.categories.pipe }}</strong></div>
            <div class="ssh-monitor-fd__cat"><span>Anon Inode</span><strong>{{ fdDetail.categories.anon_inode }}</strong></div>
            <div class="ssh-monitor-fd__cat"><span>普通文件</span><strong>{{ fdDetail.categories.file }}</strong></div>
            <div class="ssh-monitor-fd__cat"><span>设备</span><strong>{{ fdDetail.categories.device }}</strong></div>
            <div class="ssh-monitor-fd__cat" :class="{ 'is-warn': fdDetail.categories.deleted > 0 }">
              <span>已删除仍占用</span>
              <strong>{{ fdDetail.categories.deleted }}</strong>
            </div>
          </div>
          <div v-if="fdDetail.topTargets?.length" class="ssh-monitor-fd__targets">
            <div v-for="t in fdDetail.topTargets" :key="t.target" class="ssh-monitor-fd__target-row">
              <code>{{ t.target }}</code>
              <strong>× {{ t.count }}</strong>
            </div>
          </div>
        </template>
      </div>
    </n-modal>
  </section>
</template>

<script setup lang="ts">
import axios from "axios";
import { SparklesOutline } from "@vicons/ionicons5";
import { NButton, NDatePicker, NIcon, NInput, NInputNumber, NModal, NPopconfirm, NSelect, NSpin, NSwitch, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, reactive, ref, watch } from "vue";
import {
  clearSshMonitorHistory,
  fetchSshMonitorConfig,
  fetchSshMonitorFdDetail,
  fetchSshMonitorHistory,
  fetchSshMonitorProcesses,
  fetchSshMonitorSample,
  saveSshMonitorConfig,
  type SshHost,
  type SshMonitorCollectorStatus,
  type SshMonitorConfig,
  type SshMonitorCpuTicks,
  type SshMonitorFdDetailResponse,
  type SshMonitorHistoryPoint,
  type SshMonitorHistoryProcessPoint,
  type SshMonitorProcessListItem,
  type SshMonitorSampleResponse,
  type SshMonitorStorageStats,
} from "@/api";
import MonitorLineChart, { type MonitorChartSeries } from "./MonitorLineChart.vue";

interface WatchTarget {
  key: string;
  kind: "pid" | "pattern";
  value: string;
}

type ViewRange = "live" | "15m" | "1h" | "6h" | "24h" | "7d" | "custom";

const MAX_LIVE_POINTS = 90;
const CORE_PALETTE = ["#56b8c8", "#e5a94c", "#c678dd", "#66bd83", "#e06c75", "#61afef", "#d19a66", "#98c379"];

const rangeOptions: Array<{ label: string; value: ViewRange }> = [
  { label: "实时", value: "live" },
  { label: "近 15 分钟", value: "15m" },
  { label: "近 1 小时", value: "1h" },
  { label: "近 6 小时", value: "6h" },
  { label: "近 24 小时", value: "24h" },
  { label: "近 7 天", value: "7d" },
  { label: "自定义时间段", value: "custom" },
];

const rangeMinutesMap: Record<Exclude<ViewRange, "live" | "custom">, number> = {
  "15m": 15,
  "1h": 60,
  "6h": 360,
  "24h": 1440,
  "7d": 10080,
};

const retentionPresets = [
  { label: "6小时", hours: 6 },
  { label: "24小时", hours: 24 },
  { label: "3天", hours: 72 },
  { label: "7天", hours: 168 },
  { label: "30天", hours: 720 },
];

const props = defineProps<{
  host: SshHost;
  active: boolean;
}>();

const emit = defineEmits<{
  requestCredentials: [];
  askAi: [prompt: string];
}>();

const message = useMessage();

const viewRange = ref<ViewRange>("live");
const liveIntervalSeconds = ref<number>(2);
const customDateRange = ref<[number, number] | null>(null);
const paused = ref(false);
const loading = ref(false);
const errorMessage = ref("");
const unsupportedMessage = ref("");
const needsCredentials = ref(false);
const showSystemFdChart = ref(true);

const selectedCores = ref<string[]>(loadSavedCores(props.host.id));
const watchedTargets = ref<WatchTarget[]>(loadSavedWatchTargets(props.host.id));
const watchInput = ref("");
const processChartMetric = ref<"fd" | "rss" | "cpu">("fd");

// Backend persistence config & status
const persistConfig = reactive<SshMonitorConfig>({
  hostId: props.host.id,
  enabled: false,
  intervalSeconds: 5,
  retentionHours: 24,
  pids: [],
  processPatterns: [],
  updatedAtMs: 0,
});
const collectorStatus = reactive<SshMonitorCollectorStatus>({
  running: false,
  lastSampleMs: 0,
  lastError: "",
  consecutiveErrors: 0,
  hostMeta: {},
});
const storageStats = reactive<SshMonitorStorageStats>({
  sampleCount: 0,
  oldestSampleMs: 0,
  newestSampleMs: 0,
});

const showPersistModal = ref(false);
const savingPersist = ref(false);
const persistDraft = reactive({
  enabled: false,
  intervalSeconds: 5,
  retentionHours: 24,
});

// Unified rendered series (populated either from Live polling OR from SQLite History)
const timestamps = ref<string[]>([]);
const totalCpuHistory = ref<Array<number | null>>([]);
const coreHistories = reactive<Record<string, Array<number | null>>>({});
const memPercentHistory = ref<Array<number | null>>([]);
const swapPercentHistory = ref<Array<number | null>>([]);
const systemFdHistory = ref<Array<number | null>>([]);
const processFdHistories = reactive<Record<string, Array<number | null>>>({});
const processRssHistories = reactive<Record<string, Array<number | null>>>({});
const processCpuHistories = reactive<Record<string, Array<number | null>>>({});

// Current latest snapshot summary (unified across live & history modes)
const hostSummary = reactive({
  hostname: "",
  kernel: "",
  arch: "",
  uptimeSeconds: 0,
  load1: 0,
  load5: 0,
  load15: 0,
});
const currentCpuBreakdown = ref<{ user: number; system: number; iowait: number } | null>(null);
const currentCoreUsage = reactive<Record<string, number | null>>({});
const currentMemory = ref<{
  totalKiB: number;
  usedKiB: number;
  availableKiB: number;
  cachedKiB: number;
  swapTotalKiB: number;
  swapUsedKiB: number;
} | null>(null);
const currentSystemFd = ref<{ allocated: number; max: number } | null>(null);
const latestProcesses = ref<SshMonitorHistoryProcessPoint[]>([]);

// Live delta calculation state
let prevTotalCpu: SshMonitorCpuTicks | null = null;
const prevCoreTicks = new Map<string, SshMonitorCpuTicks>();
const prevProcTicks = new Map<number, number>();
let prevSystemTotalTicks = 0;

// Modals
const showProcessPicker = ref(false);
const loadingProcesses = ref(false);
const processList = ref<SshMonitorProcessListItem[]>([]);
const processQuery = ref("");

const showFdDetail = ref(false);
const loadingFdDetail = ref(false);
const fdDetailPid = ref(0);
const fdDetail = ref<SshMonitorFdDetailResponse | null>(null);
const fdDetailError = ref("");

let pollTimer: number | null = null;
let inFlight = false;
let disposed = false;

function storageKeyCores(hostId: string) {
  return `space-station:ssh-monitor:cores:${hostId}`;
}

function storageKeyWatch(hostId: string) {
  return `space-station:ssh-monitor:watch:${hostId}`;
}

function loadSavedCores(hostId: string): string[] {
  try {
    const raw = localStorage.getItem(storageKeyCores(hostId));
    const parsed = raw ? JSON.parse(raw) : [];
    return Array.isArray(parsed) ? parsed.filter((x): x is string => typeof x === "string") : [];
  } catch {
    return [];
  }
}

function loadSavedWatchTargets(hostId: string): WatchTarget[] {
  try {
    const raw = localStorage.getItem(storageKeyWatch(hostId));
    const parsed = raw ? JSON.parse(raw) : [];
    if (!Array.isArray(parsed)) return [];
    return parsed.filter(
      (item): item is WatchTarget =>
        Boolean(item && typeof item.key === "string" && (item.kind === "pid" || item.kind === "pattern") && typeof item.value === "string"),
    );
  } catch {
    return [];
  }
}

watch(selectedCores, (val) => {
  localStorage.setItem(storageKeyCores(props.host.id), JSON.stringify(val));
}, { deep: true });

watch(watchedTargets, (val) => {
  localStorage.setItem(storageKeyWatch(props.host.id), JSON.stringify(val));
}, { deep: true });

const rangeLabel = computed(() => rangeOptions.find((o) => o.value === viewRange.value)?.label ?? "实时");

const hasAnyData = computed(() => timestamps.value.length > 0 || currentMemory.value !== null);

const statusClass = computed(() => {
  if (errorMessage.value) return "is-error";
  if (paused.value || !props.active) return "is-paused";
  if (hasAnyData.value) return "is-live";
  return "is-connecting";
});

const currentTotalCpu = computed<number | null>(() => {
  for (let i = totalCpuHistory.value.length - 1; i >= 0; i -= 1) {
    if (totalCpuHistory.value[i] !== null) return totalCpuHistory.value[i];
  }
  return null;
});

const currentMemPercent = computed<number | null>(() => {
  const mem = currentMemory.value;
  if (!mem || mem.totalKiB <= 0) return null;
  return (mem.usedKiB / mem.totalKiB) * 100;
});

const coreIds = computed(() =>
  Object.keys(currentCoreUsage).sort((a, b) => {
    const na = Number(a.replace(/^cpu/, ""));
    const nb = Number(b.replace(/^cpu/, ""));
    if (Number.isFinite(na) && Number.isFinite(nb)) return na - nb;
    return a.localeCompare(b);
  }),
);

const coreList = computed(() =>
  coreIds.value.map((id) => ({
    id,
    shortLabel: id.replace(/^cpu/, "C"),
    usage: currentCoreUsage[id] ?? null,
  })),
);

function coreColor(coreId: string): string {
  const idx = Math.max(0, coreIds.value.indexOf(coreId));
  return CORE_PALETTE[idx % CORE_PALETTE.length];
}

const cpuChartSeries = computed<MonitorChartSeries[]>(() => {
  const series: MonitorChartSeries[] = [
    {
      id: "total",
      label: "总 CPU",
      color: "#8fbfbc",
      values: totalCpuHistory.value,
    },
  ];
  for (const coreId of selectedCores.value) {
    if (!coreHistories[coreId]) continue;
    series.push({
      id: coreId,
      label: coreId.replace(/^cpu/, "Core "),
      color: coreColor(coreId),
      values: coreHistories[coreId],
    });
  }
  return series;
});

const memoryChartSeries = computed<MonitorChartSeries[]>(() => {
  const series: MonitorChartSeries[] = [
    {
      id: "mem",
      label: "内存已用",
      color: "#61afef",
      values: memPercentHistory.value,
    },
  ];
  if ((currentMemory.value?.swapTotalKiB ?? 0) > 0) {
    series.push({
      id: "swap",
      label: "Swap",
      color: "#e5a94c",
      values: swapPercentHistory.value,
      dashed: true,
    });
  }
  return series;
});

const systemFdChartSeries = computed<MonitorChartSeries[]>(() => [
  {
    id: "sys-fd",
    label: "系统已分配 FD",
    color: "#c678dd",
    values: systemFdHistory.value,
  },
]);

const resolvedWatchedProcesses = computed(() =>
  latestProcesses.value.map((proc, index) => {
    const fdPercent =
      proc.fdReadable && proc.fdSoftLimit > 0 ? Math.min(100, (proc.fdCount / proc.fdSoftLimit) * 100) : null;
    return {
      ...proc,
      color: CORE_PALETTE[index % CORE_PALETTE.length],
      fdPercent,
      cpuPercent: proc.cpuPct,
    };
  }),
);

const missingTargets = computed(() => {
  const procs = latestProcesses.value;
  return watchedTargets.value.filter((target) => {
    if (target.kind === "pid") {
      const pidNum = Number(target.value);
      return !procs.some((p) => p.pid === pidNum);
    }
    const lower = target.value.toLowerCase();
    return !procs.some(
      (p) =>
        (p.matchedPattern ?? "").toLowerCase() === lower ||
        `${p.comm} ${p.cmdline ?? ""}`.toLowerCase().includes(lower),
    );
  });
});

const processChartSeries = computed<MonitorChartSeries[]>(() =>
  resolvedWatchedProcesses.value.map((proc) => {
    const key = String(proc.pid);
    const values =
      processChartMetric.value === "rss"
        ? (processRssHistories[key] ?? [])
        : processChartMetric.value === "cpu"
          ? (processCpuHistories[key] ?? [])
          : (processFdHistories[key] ?? []);
    return {
      id: key,
      label: `${proc.comm || "PID"} #${proc.pid}`,
      color: proc.color,
      values,
    };
  }),
);

const singleProcessFdLimit = computed<number | null>(() => {
  if (processChartMetric.value !== "fd") return null;
  const watched = resolvedWatchedProcesses.value;
  if (watched.length === 1 && watched[0].fdReadable && watched[0].fdSoftLimit > 0) {
    return watched[0].fdSoftLimit;
  }
  return null;
});

const filteredProcessList = computed(() => {
  const q = processQuery.value.trim().toLowerCase();
  if (!q) return processList.value;
  return processList.value.filter((item) =>
    `${item.pid} ${item.comm} ${item.cmdline}`.toLowerCase().includes(q),
  );
});

function usageLevelClass(percent: number | null): string {
  if (percent === null) return "";
  if (percent >= 90) return "is-danger";
  if (percent >= 70) return "is-warn";
  return "is-ok";
}

function formatKiB(kib: number): string {
  if (!Number.isFinite(kib) || kib <= 0) return "0 B";
  if (kib >= 1024 * 1024) return `${(kib / (1024 * 1024)).toFixed(2)} GiB`;
  if (kib >= 1024) return `${(kib / 1024).toFixed(1)} MiB`;
  return `${Math.round(kib)} KiB`;
}

function formatUptime(seconds: number): string {
  const total = Math.max(0, Math.floor(seconds));
  const days = Math.floor(total / 86400);
  const hours = Math.floor((total % 86400) / 3600);
  const mins = Math.floor((total % 3600) / 60);
  if (days > 0) return `${days}天 ${hours}小时`;
  if (hours > 0) return `${hours}小时 ${mins}分`;
  return `${mins}分钟`;
}

function formatTimestampLabel(ms: number, includeDate: boolean): string {
  const d = new Date(ms);
  const pad = (n: number) => String(n).padStart(2, "0");
  const time = `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
  if (!includeDate) return time;
  return `${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
}

function formatDateTime(ms: number): string {
  if (!ms) return "--";
  const d = new Date(ms);
  const pad = (n: number) => String(n).padStart(2, "0");
  return `${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}

function pushPoint(arr: Array<number | null>, value: number | null, maxLen = MAX_LIVE_POINTS) {
  arr.push(value);
  if (arr.length > maxLen) arr.splice(0, arr.length - maxLen);
}

function resetRenderedSeries() {
  timestamps.value = [];
  totalCpuHistory.value = [];
  memPercentHistory.value = [];
  swapPercentHistory.value = [];
  systemFdHistory.value = [];
  for (const key of Object.keys(coreHistories)) delete coreHistories[key];
  for (const key of Object.keys(processFdHistories)) delete processFdHistories[key];
  for (const key of Object.keys(processRssHistories)) delete processRssHistories[key];
  for (const key of Object.keys(processCpuHistories)) delete processCpuHistories[key];
  for (const key of Object.keys(currentCoreUsage)) delete currentCoreUsage[key];
  currentCpuBreakdown.value = null;
  currentMemory.value = null;
  currentSystemFd.value = null;
  latestProcesses.value = [];
}

function clearLiveHistory() {
  resetRenderedSeries();
  prevTotalCpu = null;
  prevCoreTicks.clear();
  prevProcTicks.clear();
  prevSystemTotalTicks = 0;
}

function computeCpuDelta(prev: SshMonitorCpuTicks | undefined | null, curr: SshMonitorCpuTicks) {
  if (!prev) return null;
  const dTotal = curr.total - prev.total;
  if (dTotal <= 0) return null;
  const dIdle = Math.max(0, curr.idle - prev.idle);
  const dIowait = Math.max(0, curr.iowait - prev.iowait);
  const dUser = Math.max(0, curr.user - prev.user);
  const dSys = Math.max(0, curr.system - prev.system);
  const busy = Math.max(0, dTotal - dIdle - dIowait);
  return {
    usage: Math.max(0, Math.min(100, (busy / dTotal) * 100)),
    user: Math.max(0, Math.min(100, (dUser / dTotal) * 100)),
    system: Math.max(0, Math.min(100, (dSys / dTotal) * 100)),
    iowait: Math.max(0, Math.min(100, (dIowait / dTotal) * 100)),
  };
}

function applyLiveSample(sample: SshMonitorSampleResponse) {
  if (!sample.supported) {
    unsupportedMessage.value = sample.message || "当前主机不支持 Linux /proc 实时监测。";
    return;
  }
  unsupportedMessage.value = "";

  if (sample.host) {
    hostSummary.hostname = sample.host.hostname;
    hostSummary.kernel = sample.host.kernel;
    hostSummary.arch = sample.host.arch;
    hostSummary.uptimeSeconds = sample.host.uptimeSeconds;
    hostSummary.load1 = sample.host.load1;
    hostSummary.load5 = sample.host.load5;
    hostSummary.load15 = sample.host.load15;
  }

  timestamps.value.push(formatTimestampLabel(sample.timestampMs, false));
  if (timestamps.value.length > MAX_LIVE_POINTS) timestamps.value.splice(0, timestamps.value.length - MAX_LIVE_POINTS);
  const currentLen = timestamps.value.length;

  let totalDeltaTicks = 0;
  if (sample.cpu?.total) {
    if (prevTotalCpu) totalDeltaTicks = Math.max(0, sample.cpu.total.total - prevTotalCpu.total);
    const delta = computeCpuDelta(prevTotalCpu, sample.cpu.total);
    pushPoint(totalCpuHistory.value, delta ? delta.usage : null);
    if (delta) currentCpuBreakdown.value = { user: delta.user, system: delta.system, iowait: delta.iowait };
    prevTotalCpu = sample.cpu.total;
  } else {
    pushPoint(totalCpuHistory.value, null);
  }

  const numCores = Math.max(1, sample.cpu?.cores?.length ?? 1);
  for (const core of sample.cpu?.cores ?? []) {
    const delta = computeCpuDelta(prevCoreTicks.get(core.id), core);
    prevCoreTicks.set(core.id, core);
    if (!coreHistories[core.id]) coreHistories[core.id] = new Array(Math.max(0, currentLen - 1)).fill(null);
    const usage = delta ? delta.usage : null;
    currentCoreUsage[core.id] = usage;
    pushPoint(coreHistories[core.id], usage);
  }

  if (sample.memory && sample.memory.totalKiB > 0) {
    currentMemory.value = {
      totalKiB: sample.memory.totalKiB,
      usedKiB: sample.memory.usedKiB,
      availableKiB: sample.memory.availableKiB,
      cachedKiB: sample.memory.cachedKiB + sample.memory.buffersKiB,
      swapTotalKiB: sample.memory.swapTotalKiB,
      swapUsedKiB: sample.memory.swapUsedKiB,
    };
    pushPoint(memPercentHistory.value, (sample.memory.usedKiB / sample.memory.totalKiB) * 100);
    pushPoint(
      swapPercentHistory.value,
      sample.memory.swapTotalKiB > 0 ? (sample.memory.swapUsedKiB / sample.memory.swapTotalKiB) * 100 : 0,
    );
  } else {
    pushPoint(memPercentHistory.value, null);
    pushPoint(swapPercentHistory.value, null);
  }

  if (sample.systemFd) {
    currentSystemFd.value = { allocated: sample.systemFd.allocated, max: sample.systemFd.max };
    pushPoint(systemFdHistory.value, sample.systemFd.allocated);
  } else {
    pushPoint(systemFdHistory.value, null);
  }

  const nextProcs: SshMonitorHistoryProcessPoint[] = [];
  const seenKeys = new Set<string>();
  for (const proc of sample.processes ?? []) {
    const key = String(proc.pid);
    seenKeys.add(key);

    if (!processFdHistories[key]) processFdHistories[key] = new Array(Math.max(0, currentLen - 1)).fill(null);
    if (!processRssHistories[key]) processRssHistories[key] = new Array(Math.max(0, currentLen - 1)).fill(null);
    if (!processCpuHistories[key]) processCpuHistories[key] = new Array(Math.max(0, currentLen - 1)).fill(null);

    let procCpuPct: number | null = null;
    const prevTick = prevProcTicks.get(proc.pid);
    if (prevTick !== undefined && prevSystemTotalTicks > 0 && totalDeltaTicks > 0) {
      const dProc = Math.max(0, proc.cpuTicks - prevTick);
      procCpuPct = Math.min(numCores * 100, (dProc / totalDeltaTicks) * numCores * 100);
    }
    prevProcTicks.set(proc.pid, proc.cpuTicks);

    pushPoint(processFdHistories[key], proc.fdReadable ? proc.fdCount : null);
    pushPoint(processRssHistories[key], Number((proc.rssKiB / 1024).toFixed(2)));
    pushPoint(processCpuHistories[key], procCpuPct !== null ? Number(procCpuPct.toFixed(1)) : null);

    nextProcs.push({
      pid: proc.pid,
      comm: proc.comm,
      cmdline: proc.cmdline,
      matchedPattern: proc.matchedPattern,
      fdReadable: proc.fdReadable,
      fdCount: proc.fdCount,
      fdSoftLimit: proc.fdSoftLimit,
      fdHardLimit: proc.fdHardLimit,
      rssKiB: proc.rssKiB,
      threads: proc.threads,
      cpuPct: procCpuPct,
    });
  }
  latestProcesses.value = nextProcs;

  for (const key of Object.keys(processFdHistories)) {
    if (!seenKeys.has(key)) {
      pushPoint(processFdHistories[key], null);
      if (processRssHistories[key]) pushPoint(processRssHistories[key], null);
      if (processCpuHistories[key]) pushPoint(processCpuHistories[key], null);
    }
  }
  if (sample.cpu?.total) prevSystemTotalTicks = sample.cpu.total.total;
}

function applyHistoryPoints(points: SshMonitorHistoryPoint[]) {
  resetRenderedSeries();
  if (points.length === 0) return;

  const includeDate =
    viewRange.value === "24h" ||
    viewRange.value === "7d" ||
    (viewRange.value === "custom" &&
      points.length > 1 &&
      points[points.length - 1].tsMs - points[0].tsMs >= 12 * 3600 * 1000);
  const allCoreIds = new Set<string>();
  const allProcPids = new Set<string>();
  for (const pt of points) {
    for (const cid of Object.keys(pt.cores ?? {})) allCoreIds.add(cid);
    for (const pr of pt.processes ?? []) allProcPids.add(String(pr.pid));
  }

  for (const cid of allCoreIds) coreHistories[cid] = [];
  for (const pidKey of allProcPids) {
    processFdHistories[pidKey] = [];
    processRssHistories[pidKey] = [];
    processCpuHistories[pidKey] = [];
  }

  for (const pt of points) {
    timestamps.value.push(formatTimestampLabel(pt.tsMs, includeDate));
    totalCpuHistory.value.push(pt.cpuTotal);
    for (const cid of allCoreIds) {
      const val = pt.cores && typeof pt.cores[cid] === "number" ? pt.cores[cid] : null;
      coreHistories[cid].push(val);
      if (val !== null) currentCoreUsage[cid] = val;
    }
    memPercentHistory.value.push(pt.memTotalKiB > 0 ? (pt.memUsedKiB / pt.memTotalKiB) * 100 : null);
    swapPercentHistory.value.push(pt.swapTotalKiB > 0 ? (pt.swapUsedKiB / pt.swapTotalKiB) * 100 : 0);
    systemFdHistory.value.push(pt.sysFdAlloc);

    const procMap = new Map<string, SshMonitorHistoryProcessPoint>();
    for (const pr of pt.processes ?? []) procMap.set(String(pr.pid), pr);
    for (const pidKey of allProcPids) {
      const pr = procMap.get(pidKey);
      processFdHistories[pidKey].push(pr && pr.fdReadable ? pr.fdCount : null);
      processRssHistories[pidKey].push(pr ? Number((pr.rssKiB / 1024).toFixed(2)) : null);
      processCpuHistories[pidKey].push(pr ? pr.cpuPct : null);
    }
  }

  const last = points[points.length - 1];
  if (last.cpuUser !== null && last.cpuSys !== null && last.cpuIowait !== null) {
    currentCpuBreakdown.value = { user: last.cpuUser, system: last.cpuSys, iowait: last.cpuIowait };
  }
  currentMemory.value = {
    totalKiB: last.memTotalKiB,
    usedKiB: last.memUsedKiB,
    availableKiB: last.memAvailKiB,
    cachedKiB: last.memCachedKiB,
    swapTotalKiB: last.swapTotalKiB,
    swapUsedKiB: last.swapUsedKiB,
  };
  currentSystemFd.value = { allocated: last.sysFdAlloc, max: last.sysFdMax };
  hostSummary.load1 = last.load1;
  hostSummary.load5 = last.load5;
  hostSummary.load15 = last.load15;
  hostSummary.uptimeSeconds = last.uptimeSec;
  if (collectorStatus.hostMeta?.hostname) hostSummary.hostname = collectorStatus.hostMeta.hostname;
  if (collectorStatus.hostMeta?.kernel) hostSummary.kernel = collectorStatus.hostMeta.kernel;
  if (collectorStatus.hostMeta?.arch) hostSummary.arch = collectorStatus.hostMeta.arch;
  latestProcesses.value = last.processes ?? [];
}

function applyConfigResponse(res: {
  config: SshMonitorConfig;
  status: SshMonitorCollectorStatus;
  storage: SshMonitorStorageStats;
}) {
  Object.assign(persistConfig, res.config);
  Object.assign(collectorStatus, res.status);
  Object.assign(storageStats, res.storage);
  if (res.status.hostMeta?.hostname && !hostSummary.hostname) {
    hostSummary.hostname = res.status.hostMeta.hostname;
    hostSummary.kernel = res.status.hostMeta.kernel ?? "";
    hostSummary.arch = res.status.hostMeta.arch ?? "";
  }
}

async function loadBackendConfig(mergeTargets = false) {
  try {
    const res = await fetchSshMonitorConfig(props.host.id);
    if (disposed) return;
    applyConfigResponse(res);
    if (mergeTargets && watchedTargets.value.length === 0) {
      const merged: WatchTarget[] = [];
      for (const pid of res.config.pids ?? []) {
        merged.push({ key: `pid:${pid}`, kind: "pid", value: String(pid) });
      }
      for (const pat of res.config.processPatterns ?? []) {
        merged.push({ key: `pattern:${pat.toLowerCase()}`, kind: "pattern", value: pat });
      }
      if (merged.length > 0) watchedTargets.value = merged;
    }
  } catch {
    // ignore transient config load errors
  }
}

function extractPidsAndPatterns() {
  const pids = watchedTargets.value
    .filter((t) => t.kind === "pid")
    .map((t) => Number(t.value))
    .filter((n) => Number.isInteger(n) && n > 0);
  const processPatterns = watchedTargets.value
    .filter((t) => t.kind === "pattern")
    .map((t) => t.value);
  return { pids, processPatterns };
}

async function syncWatchTargetsToBackendIfEnabled() {
  if (!persistConfig.enabled) return;
  try {
    const { pids, processPatterns } = extractPidsAndPatterns();
    const res = await saveSshMonitorConfig({
      hostId: props.host.id,
      pids,
      processPatterns,
    });
    applyConfigResponse(res);
  } catch {
    // non-fatal
  }
}

async function refreshNow() {
  if (inFlight || disposed) return;
  inFlight = true;
  if (!hasAnyData.value) loading.value = true;
  try {
    if (viewRange.value === "live") {
      const { pids, processPatterns } = extractPidsAndPatterns();
      const sample = await fetchSshMonitorSample({
        hostId: props.host.id,
        pids,
        processPatterns,
      });
      if (disposed) return;
      errorMessage.value = "";
      needsCredentials.value = false;
      applyLiveSample(sample);
    } else if (viewRange.value === "custom") {
      if (!customDateRange.value) return;
      const [fromMs, toMs] = customDateRange.value;
      const hist = await fetchSshMonitorHistory({
        hostId: props.host.id,
        fromMs,
        toMs,
        maxPoints: 300,
      });
      if (disposed) return;
      errorMessage.value = "";
      unsupportedMessage.value = "";
      needsCredentials.value = false;
      applyConfigResponse(hist);
      applyHistoryPoints(hist.points ?? []);
    } else {
      const rangeMinutes = rangeMinutesMap[viewRange.value];
      const hist = await fetchSshMonitorHistory({
        hostId: props.host.id,
        rangeMinutes,
        maxPoints: 240,
      });
      if (disposed) return;
      errorMessage.value = "";
      unsupportedMessage.value = "";
      needsCredentials.value = false;
      applyConfigResponse(hist);
      applyHistoryPoints(hist.points ?? []);
    }
  } catch (error) {
    if (disposed) return;
    const msg = axios.isAxiosError(error)
      ? String(error.response?.data?.message || error.message || "采样失败")
      : error instanceof Error
        ? error.message
        : "采样失败";
    errorMessage.value = msg;
    needsCredentials.value = /凭据|密码|认证|credential/i.test(msg);
  } finally {
    loading.value = false;
    inFlight = false;
  }
}

function stopPolling() {
  if (pollTimer !== null) {
    window.clearInterval(pollTimer);
    pollTimer = null;
  }
}

function startPolling() {
  stopPolling();
  if (!props.active || paused.value) return;
  void refreshNow();
  if (viewRange.value === "custom") return;
  const safeSeconds = Math.max(1, Math.min(300, Math.round(liveIntervalSeconds.value || 2)));
  const period =
    viewRange.value === "live"
      ? safeSeconds * 1000
      : Math.max(5000, persistConfig.intervalSeconds * 1000);
  pollTimer = window.setInterval(() => {
    if (props.active && !paused.value) void refreshNow();
  }, period);
}

function togglePaused() {
  paused.value = !paused.value;
  if (paused.value) stopPolling();
  else startPolling();
}

async function openPersistModal() {
  await loadBackendConfig(false);
  persistDraft.enabled = persistConfig.enabled;
  persistDraft.intervalSeconds = persistConfig.intervalSeconds;
  persistDraft.retentionHours = persistConfig.retentionHours;
  showPersistModal.value = true;
}

async function savePersistSettings() {
  savingPersist.value = true;
  try {
    const { pids, processPatterns } = extractPidsAndPatterns();
    const res = await saveSshMonitorConfig({
      hostId: props.host.id,
      enabled: persistDraft.enabled,
      intervalSeconds: persistDraft.intervalSeconds,
      retentionHours: persistDraft.retentionHours,
      pids,
      processPatterns,
    });
    applyConfigResponse(res);
    showPersistModal.value = false;
    message.success(
      persistDraft.enabled
        ? `已开启后台持续采集（每 ${persistDraft.intervalSeconds} 秒采样，保留 ${persistDraft.retentionHours} 小时）`
        : "已停止该主机的后台持续采集",
    );
    if (viewRange.value !== "live") void refreshNow();
  } catch (error) {
    message.error(error instanceof Error ? error.message : "保存持久化配置失败");
  } finally {
    savingPersist.value = false;
  }
}

async function handleClearPersistedHistory() {
  try {
    const res = await clearSshMonitorHistory(props.host.id);
    storageStats.sampleCount = 0;
    storageStats.oldestSampleMs = 0;
    storageStats.newestSampleMs = 0;
    if (viewRange.value !== "live") resetRenderedSeries();
    message.success(`已清空 ${res.deleted} 条历史监测数据`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "清空历史数据失败");
  }
}

function toggleCore(coreId: string) {
  if (selectedCores.value.includes(coreId)) {
    selectedCores.value = selectedCores.value.filter((id) => id !== coreId);
  } else {
    selectedCores.value = [...selectedCores.value, coreId];
  }
}

function pinTopHotCores() {
  const sorted = [...coreList.value]
    .filter((c) => c.usage !== null)
    .sort((a, b) => (b.usage ?? 0) - (a.usage ?? 0))
    .slice(0, 2)
    .map((c) => c.id);
  if (sorted.length > 0) selectedCores.value = sorted;
}

function pinAllCores() {
  selectedCores.value = [...coreIds.value];
}

function clearPinnedCores() {
  selectedCores.value = [];
}

function addWatchTarget(kind: "pid" | "pattern", rawValue: string) {
  const value = rawValue.trim();
  if (!value) return;
  const key = `${kind}:${value.toLowerCase()}`;
  if (watchedTargets.value.some((t) => t.key === key)) {
    message.info("该监测目标已存在");
    return;
  }
  watchedTargets.value = [...watchedTargets.value, { key, kind, value }];
  void syncWatchTargetsToBackendIfEnabled();
  if (props.active && !paused.value && viewRange.value === "live") void refreshNow();
}

function addManualWatchTarget() {
  const trimmed = watchInput.value.trim();
  if (!trimmed) return;
  if (/^\d+$/.test(trimmed)) addWatchTarget("pid", trimmed);
  else addWatchTarget("pattern", trimmed);
  watchInput.value = "";
}

function removeWatchTarget(key: string) {
  watchedTargets.value = watchedTargets.value.filter((t) => t.key !== key);
  void syncWatchTargetsToBackendIfEnabled();
}

async function openProcessPicker() {
  showProcessPicker.value = true;
  await loadProcessList();
}

async function loadProcessList() {
  loadingProcesses.value = true;
  try {
    const res = await fetchSshMonitorProcesses({ hostId: props.host.id });
    processList.value = res.processes ?? [];
  } catch (error) {
    message.error(error instanceof Error ? error.message : "读取进程列表失败");
  } finally {
    loadingProcesses.value = false;
  }
}

function watchByPid(pid: number) {
  addWatchTarget("pid", String(pid));
  showProcessPicker.value = false;
}

function watchByPattern(comm: string) {
  addWatchTarget("pattern", comm);
  showProcessPicker.value = false;
}

async function inspectFds(pid: number) {
  fdDetailPid.value = pid;
  fdDetail.value = null;
  fdDetailError.value = "";
  showFdDetail.value = true;
  loadingFdDetail.value = true;
  try {
    fdDetail.value = await fetchSshMonitorFdDetail({ hostId: props.host.id, pid });
  } catch (error) {
    fdDetailError.value = error instanceof Error ? error.message : "读取 FD 详情失败";
  } finally {
    loadingFdDetail.value = false;
  }
}

function exportCsv() {
  if (timestamps.value.length === 0) return;
  const cores = selectedCores.value;
  const watched = resolvedWatchedProcesses.value;
  const headers = [
    "time",
    "cpu_total_pct",
    ...cores.map((c) => `${c}_pct`),
    "mem_used_pct",
    "system_fd_allocated",
    ...watched.flatMap((p) => [`pid_${p.pid}_fd`, `pid_${p.pid}_rss_mib`, `pid_${p.pid}_cpu_pct`]),
  ];
  const rows = [headers.join(",")];
  for (let i = 0; i < timestamps.value.length; i += 1) {
    const cols: string[] = [
      timestamps.value[i] ?? "",
      totalCpuHistory.value[i]?.toFixed(2) ?? "",
      ...cores.map((c) => coreHistories[c]?.[i]?.toFixed(2) ?? ""),
      memPercentHistory.value[i]?.toFixed(2) ?? "",
      systemFdHistory.value[i] !== null && systemFdHistory.value[i] !== undefined ? String(systemFdHistory.value[i]) : "",
      ...watched.flatMap((p) => {
        const k = String(p.pid);
        return [
          processFdHistories[k]?.[i] !== null && processFdHistories[k]?.[i] !== undefined
            ? String(processFdHistories[k][i])
            : "",
          processRssHistories[k]?.[i]?.toFixed(2) ?? "",
          processCpuHistories[k]?.[i]?.toFixed(2) ?? "",
        ];
      }),
    ];
    rows.push(cols.join(","));
  }
  const blob = new Blob([`${rows.join("\n")}\n`], { type: "text/csv;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url;
  link.download = `monitor-${(props.host.name || props.host.host).replace(/[^a-zA-Z0-9._-]+/g, "_")}-${viewRange.value}.csv`;
  link.click();
  URL.revokeObjectURL(url);
}

function handleAskAi() {
  if (!hasAnyData.value) return;
  const lines: string[] = [
    `请帮我分析这台 Linux 设备的监测数据（视角：${rangeLabel.value}）并给出排查建议：`,
    `- 主机：${hostSummary.hostname || props.host.host} (${hostSummary.arch || "Linux"} ${hostSummary.kernel || ""})，运行时间 ${formatUptime(hostSummary.uptimeSeconds)}`,
    `- 系统负载：${hostSummary.load1.toFixed(2)} / ${hostSummary.load5.toFixed(2)} / ${hostSummary.load15.toFixed(2)}`,
    `- 当前总 CPU：${currentTotalCpu.value !== null ? `${currentTotalCpu.value.toFixed(1)}%` : "未知"}` +
      (currentCpuBreakdown.value
        ? `（user ${currentCpuBreakdown.value.user.toFixed(1)}%, sys ${currentCpuBreakdown.value.system.toFixed(1)}%, iowait ${currentCpuBreakdown.value.iowait.toFixed(1)}%）`
        : ""),
  ];
  const hotCores = [...coreList.value]
    .filter((c) => c.usage !== null)
    .sort((a, b) => (b.usage ?? 0) - (a.usage ?? 0))
    .slice(0, 4);
  if (hotCores.length) {
    lines.push(`- 热点核心：${hotCores.map((c) => `${c.id}=${c.usage!.toFixed(1)}%`).join(", ")}`);
  }
  if (currentMemory.value) {
    lines.push(
      `- 内存：已用 ${formatKiB(currentMemory.value.usedKiB)} / ${formatKiB(currentMemory.value.totalKiB)} (${currentMemPercent.value?.toFixed(1)}%)，可用 ${formatKiB(currentMemory.value.availableKiB)}，Swap ${formatKiB(currentMemory.value.swapUsedKiB)}/${formatKiB(currentMemory.value.swapTotalKiB)}`,
    );
  }
  if (currentSystemFd.value) {
    lines.push(`- 系统已分配 FD：${currentSystemFd.value.allocated}`);
  }
  if (resolvedWatchedProcesses.value.length > 0) {
    lines.push("- 重点监测进程：");
    for (const p of resolvedWatchedProcesses.value) {
      const fdStr = p.fdReadable
        ? `${p.fdCount}${p.fdSoftLimit > 0 ? `/${p.fdSoftLimit} (${p.fdPercent?.toFixed(1)}%)` : ""}`
        : "无权限";
      lines.push(
        `  * ${p.comm} (PID ${p.pid}): FD=${fdStr}, RSS=${formatKiB(p.rssKiB)}, CPU=${p.cpuPercent !== null ? `${p.cpuPercent.toFixed(1)}%` : "--"}, Threads=${p.threads}`,
      );
    }
  }
  lines.push("请指出是否存在单核瓶颈、内存压力或 FD 泄露风险，并给出最直接的只读排查命令。");
  emit("askAi", lines.join("\n"));
}

watch(viewRange, (next, prev) => {
  if (next === prev) return;
  errorMessage.value = "";
  unsupportedMessage.value = "";
  if (next === "live") {
    clearLiveHistory();
  } else {
    if (next === "custom" && !customDateRange.value) {
      const now = Date.now();
      customDateRange.value = [now - 3600 * 1000, now];
    }
    resetRenderedSeries();
  }
  if (props.active && !paused.value) startPolling();
});

watch(
  () => [props.active, liveIntervalSeconds.value] as const,
  ([isActive]) => {
    if (isActive) {
      void loadBackendConfig(true);
      if (!paused.value) startPolling();
    } else {
      stopPolling();
    }
  },
  { immediate: true },
);

onBeforeUnmount(() => {
  disposed = true;
  stopPolling();
});
</script>

<style scoped>
.ssh-monitor {
  min-width: 0;
  min-height: 0;
  height: 100%;
  display: flex;
  flex-direction: column;
  background: #11171c;
  color: #dce6eb;
  overflow: hidden;
}
.ssh-monitor__header {
  flex: 0 0 auto;
  padding: 7px 12px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
  background: #171e23;
  border-bottom: 1px solid #28353f;
}
.ssh-monitor__title-group {
  min-width: 0;
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 13px;
}
.ssh-monitor__range {
  width: 118px;
}
.ssh-monitor__interval-input {
  display: inline-flex;
  align-items: center;
}
.ssh-monitor__interval-num {
  width: 74px;
}
.ssh-monitor__custom-range {
  flex: 0 0 auto;
  padding: 6px 12px;
  display: flex;
  align-items: center;
  gap: 6px;
  background: #141c22;
  border-bottom: 1px solid #26343e;
}
.ssh-monitor__date-picker {
  flex: 1 1 auto;
  min-width: 0;
}
.ssh-monitor__dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #7c8e99;
  flex: 0 0 auto;
}
.ssh-monitor__dot.is-live { background: #66bd83; box-shadow: 0 0 6px rgba(102, 189, 131, 0.5); }
.ssh-monitor__dot.is-connecting { background: #e5a94c; }
.ssh-monitor__dot.is-error { background: #e06c75; }
.ssh-monitor__persist-dot {
  display: inline-block;
  width: 6px;
  height: 6px;
  margin-right: 5px;
  border-radius: 50%;
  background: #7d929e;
}
.ssh-monitor__persist-dot.active {
  background: #66bd83;
  box-shadow: 0 0 6px rgba(102, 189, 131, 0.7);
}
.ssh-monitor__controls {
  display: flex;
  align-items: center;
  gap: 5px;
  flex-wrap: wrap;
}
.ssh-monitor__interval {
  width: 72px;
}
.ssh-monitor__body {
  flex: 1 1 auto;
  min-height: 0;
  overflow-y: auto;
  padding: 10px;
  display: flex;
  flex-direction: column;
  gap: 10px;
}
.ssh-monitor__overview {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 7px;
}
.ssh-monitor__kpi {
  padding: 8px 10px;
  border-radius: 8px;
  background: #151d23;
  border: 1px solid #26343e;
  display: flex;
  flex-direction: column;
  gap: 2px;
  min-width: 0;
}
.ssh-monitor__kpi span {
  font-size: 10.5px;
  color: #8298a5;
}
.ssh-monitor__kpi strong {
  font: 600 13px/1.25 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #edf5f8;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.ssh-monitor__kpi strong.is-warn { color: #e5b567; }
.ssh-monitor__kpi strong.is-danger { color: #f08a95; }
.ssh-monitor__kpi small {
  font: 10.5px/1.2 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #778e9b;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.ssh-monitor__section-label {
  padding: 2px 2px 0;
  font-size: 11px;
  font-weight: 700;
  letter-spacing: 0.04em;
  color: #7e97a6;
  text-transform: uppercase;
}
.ssh-monitor__loading {
  margin: auto 0;
  padding: 32px 0;
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 10px;
  font-size: 12.5px;
  color: #93a9b5;
}
.ssh-monitor__alert {
  padding: 10px 12px;
  border-radius: 8px;
  background: #1b2730;
  border: 1px solid #324653;
  font-size: 12.5px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}
.ssh-monitor__alert.is-error {
  background: rgba(208, 48, 80, 0.14);
  border-color: rgba(208, 48, 80, 0.4);
  color: #ffb2bc;
}
.ssh-monitor__alert-actions {
  display: flex;
  gap: 6px;
  flex: 0 0 auto;
}
.ssh-monitor__card {
  padding: 10px 12px;
  border-radius: 9px;
  background: #151d23;
  border: 1px solid #26343e;
  display: flex;
  flex-direction: column;
  gap: 9px;
}
.ssh-monitor__card-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
}
.ssh-monitor__card-title {
  display: flex;
  align-items: baseline;
  gap: 8px;
  flex-wrap: wrap;
}
.ssh-monitor__card-title h4 {
  margin: 0;
  font-size: 13px;
  color: #eef5f8;
}
.ssh-monitor__big-val {
  font: 700 15px/1 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #8fbfbc;
}
.ssh-monitor__big-val.is-warn,
.ssh-monitor__proc-metrics strong.is-warn { color: #e5b567; }
.ssh-monitor__big-val.is-danger,
.ssh-monitor__proc-metrics strong.is-danger { color: #f08a95; }
.ssh-monitor__sub {
  font-size: 11px;
  color: #89a0ad;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.ssh-monitor__mini-actions {
  display: flex;
  align-items: center;
  gap: 5px;
}
.ssh-monitor__chip-btn {
  height: 22px;
  padding: 0 7px;
  border-radius: 5px;
  border: 1px solid #334552;
  background: #1d2830;
  color: #bfd0d8;
  font-size: 11px;
  cursor: pointer;
}
.ssh-monitor__chip-btn:hover {
  border-color: #77b0ac;
  color: #ffffff;
}
.ssh-monitor__chip-btn.active {
  background: #274847;
  border-color: #6ea9a5;
  color: #e9ffff;
}
.ssh-monitor__cores {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(74px, 1fr));
  gap: 5px;
}
.ssh-monitor__core-tile {
  padding: 5px 6px;
  border-radius: 6px;
  border: 1px solid #293742;
  background: #10161b;
  color: #d8e4ea;
  cursor: pointer;
  display: grid;
  grid-template-columns: auto 1fr;
  align-items: center;
  gap: 4px;
  text-align: left;
}
.ssh-monitor__core-tile:hover { border-color: #5b8794; }
.ssh-monitor__core-tile.active { background: #1a2830; }
.ssh-monitor__core-tile.is-warm .ssh-monitor__core-val { color: #e5b567; }
.ssh-monitor__core-tile.is-hot .ssh-monitor__core-val { color: #f08a95; }
.ssh-monitor__core-name {
  font: 600 10.5px/1 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #8ba2af;
}
.ssh-monitor__core-val {
  justify-self: end;
  font: 600 11px/1 ui-monospace, SFMono-Regular, Menlo, monospace;
}
.ssh-monitor__core-bar {
  grid-column: 1 / -1;
  height: 3px;
  border-radius: 999px;
  background: #1f2c35;
  overflow: hidden;
}
.ssh-monitor__core-fill {
  display: block;
  height: 100%;
  background: #6ea9a5;
  transition: width 0.25s ease;
}
.ssh-monitor__kv-grid {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 6px;
}
.ssh-monitor__kv {
  padding: 6px 8px;
  border-radius: 6px;
  background: #10161b;
  border: 1px solid #23313b;
  display: flex;
  flex-direction: column;
  gap: 2px;
}
.ssh-monitor__kv span { font-size: 11px; color: #8399a6; }
.ssh-monitor__kv strong {
  font: 600 12px/1.2 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #e4eff4;
}
.ssh-monitor__watch-form {
  display: flex;
  align-items: center;
  gap: 6px;
}
.ssh-monitor__watch-tags {
  display: flex;
  flex-wrap: wrap;
  gap: 5px;
}
.ssh-monitor__watch-tag {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  padding: 2px 8px;
  border-radius: 999px;
  background: #1f3038;
  border: 1px solid #38515e;
  font-size: 11.5px;
  color: #cce6e4;
}
.ssh-monitor__watch-tag button {
  border: 0;
  padding: 0;
  background: transparent;
  color: #8fa9b6;
  cursor: pointer;
  font-size: 13px;
  line-height: 1;
}
.ssh-monitor__watch-tag button:hover { color: #ffffff; }
.ssh-monitor__hint {
  font-size: 12px;
  color: #869ca8;
  line-height: 1.5;
}
.ssh-monitor__proc-list {
  display: flex;
  flex-direction: column;
  gap: 7px;
}
.ssh-monitor__proc-card {
  padding: 8px 10px;
  border-radius: 8px;
  background: #10161b;
  border: 1px solid #25343f;
  display: flex;
  flex-direction: column;
  gap: 6px;
}
.ssh-monitor__proc-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}
.ssh-monitor__proc-id {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
  font-size: 12.5px;
}
.mon-chart__dot {
  display: inline-block;
  width: 8px;
  height: 8px;
  border-radius: 50%;
  flex: 0 0 auto;
}
.ssh-monitor__proc-id code {
  padding: 1px 5px;
  border-radius: 4px;
  background: #1d2a33;
  color: #9bc7c4;
  font-size: 11px;
}
.ssh-monitor__proc-match { font-size: 11px; color: #7f97a4; }
.ssh-monitor__proc-cmd {
  font: 11px/1.35 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #7d93a0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.ssh-monitor__proc-metrics {
  display: grid;
  grid-template-columns: repeat(4, minmax(0, 1fr));
  gap: 6px;
}
.ssh-monitor__proc-metrics > div {
  display: flex;
  flex-direction: column;
  gap: 2px;
}
.ssh-monitor__proc-metrics span { font-size: 10.5px; color: #8197a4; }
.ssh-monitor__proc-metrics strong {
  font: 600 12px/1.2 ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #e4eff4;
}
.ssh-monitor__proc-metrics strong.is-muted { color: #8b9ba6; font-weight: 500; }
.ssh-monitor__proc-bar {
  height: 4px;
  border-radius: 999px;
  background: #1f2c35;
  overflow: hidden;
}
.ssh-monitor__proc-fill {
  height: 100%;
  background: #66bd83;
  transition: width 0.25s ease;
}
.ssh-monitor__proc-fill.is-warn { background: #e5b567; }
.ssh-monitor__proc-fill.is-danger { background: #e06c75; }
.ssh-monitor__proc-missing {
  padding: 7px 10px;
  border-radius: 7px;
  border: 1px dashed #32434f;
  display: flex;
  align-items: center;
  justify-content: space-between;
  font-size: 12px;
  color: #8ea3b0;
}
.ssh-monitor-persist {
  display: flex;
  flex-direction: column;
  gap: 14px;
}
.ssh-monitor-persist__row {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 14px;
}
.ssh-monitor-persist__hint {
  margin: 4px 0 0;
  font-size: 12px;
  opacity: 0.75;
  line-height: 1.5;
}
.ssh-monitor-persist__grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 10px;
}
.ssh-monitor-persist__field {
  display: flex;
  flex-direction: column;
  gap: 5px;
  font-size: 12px;
}
.ssh-monitor-persist__presets {
  display: flex;
  flex-wrap: wrap;
  gap: 4px;
}
.ssh-monitor-persist__stats {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 8px;
  padding: 10px;
  border-radius: 8px;
  background: rgba(16, 24, 30, 0.5);
  border: 1px solid rgba(130, 155, 170, 0.2);
}
.ssh-monitor-persist__stats > div {
  display: flex;
  flex-direction: column;
  gap: 2px;
}
.ssh-monitor-persist__stats span {
  font-size: 11px;
  opacity: 0.7;
}
.ssh-monitor-persist__stats strong {
  font-size: 12.5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.ssh-monitor-persist__footer {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}
.ssh-monitor-persist__footer-right {
  display: flex;
  gap: 8px;
}
.ssh-monitor-modal {
  display: flex;
  flex-direction: column;
  gap: 10px;
}
.ssh-monitor-modal__bar { display: flex; gap: 8px; }
.ssh-monitor-modal__state {
  padding: 24px 0;
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 8px;
  font-size: 12.5px;
  opacity: 0.78;
}
:global(.ssh-monitor-dialog--persist) {
  width: min(500px, calc(100vw - 24px));
}
:global(.ssh-monitor-dialog--picker) {
  width: min(680px, calc(100vw - 24px));
}
:global(.ssh-monitor-dialog--fd) {
  width: min(620px, calc(100vw - 24px));
}
.ssh-monitor-modal__list {
  max-height: 55dvh;
  overflow-y: auto;
  display: flex;
  flex-direction: column;
  gap: 6px;
}
.ssh-monitor-modal__row {
  padding: 8px 10px;
  border-radius: 7px;
  border: 1px solid rgba(130, 155, 170, 0.22);
  background: rgba(16, 24, 30, 0.5);
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}
.ssh-monitor-modal__main { min-width: 0; flex: 1 1 auto; }
.ssh-monitor-modal__title {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 8px;
  font-size: 12.5px;
}
.ssh-monitor-modal__title code,
.ssh-monitor-modal__title span {
  font-size: 11px;
  opacity: 0.8;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.ssh-monitor-modal__cmd {
  margin-top: 2px;
  font: 11px/1.35 ui-monospace, SFMono-Regular, Menlo, monospace;
  opacity: 0.65;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.ssh-monitor-modal__btns { display: flex; gap: 5px; flex: 0 0 auto; }
.ssh-monitor-fd__summary { display: flex; flex-wrap: wrap; gap: 10px; font-size: 12.5px; }
.ssh-monitor-fd__cats {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 6px;
}
.ssh-monitor-fd__cat {
  padding: 7px 9px;
  border-radius: 7px;
  border: 1px solid rgba(130, 155, 170, 0.22);
  background: rgba(16, 24, 30, 0.5);
  display: flex;
  justify-content: space-between;
  align-items: center;
  font-size: 12px;
}
.ssh-monitor-fd__cat.is-warn strong { color: #f08a95; }
.ssh-monitor-fd__targets {
  max-height: 40dvh;
  overflow-y: auto;
  display: flex;
  flex-direction: column;
  gap: 4px;
}
.ssh-monitor-fd__target-row {
  padding: 5px 8px;
  border-radius: 5px;
  background: rgba(16, 24, 30, 0.55);
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  font-size: 11.5px;
}
.ssh-monitor-fd__target-row code {
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
@media (max-width: 680px) {
  .ssh-monitor__overview {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }
  .ssh-monitor__kv-grid {
    grid-template-columns: 1fr;
  }
  .ssh-monitor__proc-metrics {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }
}
@media (max-width: 640px) {
  .ssh-monitor__custom-range {
    flex-direction: column;
    align-items: stretch;
  }
  .ssh-monitor__date-picker {
    width: 100%;
  }
  .ssh-monitor-persist__grid {
    grid-template-columns: 1fr;
  }
  .ssh-monitor-persist__stats {
    grid-template-columns: 1fr;
  }
  .ssh-monitor-fd__cats {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }
  .ssh-monitor-persist__footer {
    flex-wrap: wrap;
  }
}
@media (max-width: 420px) {
  .ssh-monitor-fd__cats {
    grid-template-columns: 1fr;
  }
}
</style>
