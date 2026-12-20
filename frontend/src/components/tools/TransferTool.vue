<template>
  <div class="transfer-shell">
    <!-- Top Mode & Status Bar -->
    <section class="transfer-topbar">
      <div class="mode-switch" role="tablist" aria-label="差分传输模式">
        <button
          type="button"
          role="tab"
          :aria-selected="activeTab === 'client'"
          class="mode-btn"
          :class="{ active: activeTab === 'client' }"
          @click="activeTab = 'client'"
        >
          <n-icon size="16"><CloudUploadOutline /></n-icon>
          <span>客户端发送</span>
          <span v-if="activeJobCount" class="mode-badge">{{ activeJobCount }}</span>
        </button>
        <button
          type="button"
          role="tab"
          :aria-selected="activeTab === 'server'"
          class="mode-btn"
          :class="{ active: activeTab === 'server' }"
          @click="activeTab = 'server'"
        >
          <n-icon size="16"><ServerOutline /></n-icon>
          <span>服务端接收</span>
          <span class="status-dot" :class="{ running: state.serverRunning }" />
        </button>
      </div>

      <div class="topbar-status">
        <div class="server-pill" :class="{ running: state.serverRunning }" @click="activeTab = 'server'">
          <span class="status-dot" :class="{ running: state.serverRunning }" />
          <span>{{ state.serverRunning ? "本机接收端运行中" : "本机接收端已停止" }}</span>
          <code v-if="state.serverRunning && serverEndpointSummary">{{ serverEndpointSummary }}</code>
        </div>
        <n-button
          v-if="state.serverRunning"
          size="small"
          tertiary
          type="error"
          :loading="serverBusy"
          @click="stopServer"
        >
          停止接收端
        </n-button>
        <n-button
          v-else
          size="small"
          secondary
          type="primary"
          :loading="serverBusy"
          @click="saveAndStartServer"
        >
          启动接收端
        </n-button>
      </div>
    </section>

    <n-alert v-if="errorMessage" type="error" closable @close="errorMessage = ''">
      {{ errorMessage }}
    </n-alert>

    <!-- CLIENT WORKSPACE -->
    <div v-show="activeTab === 'client'" class="client-layout">
      <!-- Left: Task Composer -->
      <section class="composer-panel">
        <div class="panel-card">
          <div class="card-head">
            <div>
              <h3>连接目标</h3>
              <p>只上传变化块与压缩增量，大文件更新节省带宽</p>
            </div>
            <div class="preset-actions">
              <button type="button" class="mini-link-btn" title="填入本机服务端地址与端口" @click="fillLocalServerTarget">
                填入本机
              </button>
              <button type="button" class="mini-link-btn" title="将当前目标保存为常用预设" @click="openSavePresetModal">
                保存预设
              </button>
            </div>
          </div>

          <div v-if="presets.length" class="preset-chips">
            <div
              v-for="preset in presets"
              :key="preset.id"
              class="preset-chip"
              :class="{ active: isPresetActive(preset) }"
              @click="applyPreset(preset)"
            >
              <span>{{ preset.name }}</span>
              <small>{{ preset.host }}:{{ preset.port }}</small>
              <button type="button" aria-label="删除预设" @click.stop="removePreset(preset.id)">×</button>
            </div>
          </div>

          <div class="field-row target-row">
            <label class="field-block">
              <span>对端地址</span>
              <n-input v-model:value="client.host" size="medium" placeholder="127.0.0.1 或服务器域名" />
            </label>
            <label class="field-block port-block">
              <span>端口</span>
              <n-input-number v-model:value="client.port" size="medium" :min="1" :max="65535" :show-button="false" />
            </label>
          </div>

          <div class="connection-bar">
            <label class="inline-switch">
              <n-switch :value="client.tlsEnabled" size="small" @update:value="handleClientTlsToggle" />
              <span>TLS 1.3 / mTLS</span>
            </label>
            <div class="connection-test-group">
              <span v-if="testResult" class="test-pill" :class="testResult.ok ? 'ok' : 'fail'">
                {{ testResult.ok ? `已连通 · ${testResult.latencyMs} ms` : testResult.message }}
              </span>
              <n-button size="small" secondary :loading="testingConnection" :disabled="!client.host.trim()" @click="runTestConnection">
                测试连接
              </n-button>
            </div>
          </div>

          <!-- Collapsible Advanced & TLS Settings -->
          <div class="advanced-section">
            <button type="button" class="advanced-toggle" @click="showClientAdvanced = !showClientAdvanced">
              <span>高级参数与证书</span>
              <small>
                {{ chunkSizeKiB }} KiB · {{ compressionShortLabel(client.compressionMode) }}
                <template v-if="client.tlsEnabled"> · {{ clientTlsReady ? "已配证书" : "未配证书" }}</template>
              </small>
              <n-icon size="15" :class="{ rotated: showClientAdvanced }"><ChevronDownOutline /></n-icon>
            </button>

            <div v-if="showClientAdvanced" class="advanced-body">
              <div class="field-row two-col">
                <label class="field-block">
                  <div class="field-label-row">
                    <span>块大小（KiB）</span>
                    <div class="quick-pills">
                      <button type="button" :class="{ active: chunkSizeKiB === 256 }" @click="chunkSizeKiB = 256">256K</button>
                      <button type="button" :class="{ active: chunkSizeKiB === 1024 }" @click="chunkSizeKiB = 1024">1M</button>
                      <button type="button" :class="{ active: chunkSizeKiB === 4096 }" @click="chunkSizeKiB = 4096">4M</button>
                    </div>
                  </div>
                  <n-input-number v-model:value="chunkSizeKiB" size="small" :min="64" :max="16384" :step="64" />
                </label>
                <label class="field-block">
                  <span>压缩方式</span>
                  <n-select v-model:value="client.compressionMode" size="small" :options="compressionOptions" />
                </label>
              </div>

              <div v-if="client.tlsEnabled" class="tls-fields">
                <div class="tls-head">
                  <span>mTLS 证书路径</span>
                  <button
                    v-if="hasDefaultTls"
                    type="button"
                    class="mini-link-btn"
                    @click="fillDefaultClientTls()"
                  >
                    填入默认证书
                  </button>
                </div>
                <div class="path-input-row">
                  <n-input v-model:value="client.certificatePath" size="small" placeholder="客户端证书（如 data/tls/client.crt）" />
                  <n-button v-if="localAccess" size="small" tertiary @click="openPicker('client-cert')">浏览</n-button>
                </div>
                <div class="path-input-row">
                  <n-input v-model:value="client.privateKeyPath" size="small" placeholder="客户端私钥（如 data/tls/client.key）" />
                  <n-button v-if="localAccess" size="small" tertiary @click="openPicker('client-key')">浏览</n-button>
                </div>
                <div class="path-input-row">
                  <n-input v-model:value="client.serverCaPath" size="small" placeholder="服务端 CA（如 data/tls/root.crt）" />
                  <n-button v-if="localAccess" size="small" tertiary @click="openPicker('client-ca')">浏览</n-button>
                </div>
                <n-input v-model:value="client.serverName" size="small" placeholder="服务端名称（可选，证书 SAN 中的域名或 IP）" />
              </div>
            </div>
          </div>
        </div>

        <!-- File Queue Card -->
        <div class="panel-card">
          <div class="card-head">
            <div>
              <h3>待传输文件 <small v-if="clientFiles.length">({{ clientFiles.length }})</small></h3>
              <p>支持一次添加多个大文件，按顺序通过同一连接差分发送</p>
            </div>
            <div class="preset-actions">
              <n-button v-if="localAccess" size="small" secondary type="primary" @click="openPicker('client-files')">
                选择文件
              </n-button>
              <button type="button" class="mini-link-btn" @click="batchInputMode = !batchInputMode">
                {{ batchInputMode ? "列表视图" : "批量粘贴" }}
              </button>
              <button v-if="clientFiles.length" type="button" class="mini-link-btn danger" @click="clearClientFiles">
                清空
              </button>
            </div>
          </div>

          <template v-if="batchInputMode">
            <n-input
              v-model:value="clientFilesText"
              type="textarea"
              :autosize="{ minRows: 5, maxRows: 10 }"
              placeholder="每行输入一个待传输文件路径，例如：&#10;/data/releases/app.tar.zst"
            />
          </template>
          <template v-else>
            <div class="path-input-row">
              <n-input
                v-model:value="singleFileDraft"
                size="small"
                placeholder="输入本机文件路径后按回车添加…"
                @keyup.enter="appendSingleFile"
              />
              <n-button size="small" secondary :disabled="!singleFileDraft.trim()" @click="appendSingleFile">添加</n-button>
            </div>

            <div v-if="clientFiles.length" class="queued-file-list">
              <div v-for="(filePath, index) in clientFiles" :key="`${filePath}-${index}`" class="queued-file-row">
                <n-icon size="16" class="queued-file-icon"><DocumentOutline /></n-icon>
                <div class="queued-file-meta" :title="filePath">
                  <strong>{{ baseName(filePath) }}</strong>
                  <small>{{ filePath }}</small>
                </div>
                <button type="button" class="row-remove-btn" aria-label="移除文件" @click="removeClientFile(index)">×</button>
              </div>
            </div>
            <div v-else class="queued-empty">
              <span>尚未添加文件</span>
              <small>{{ localAccess ? "点击右上角「选择文件」或在上方输入路径" : "在上方输入服务器上的文件路径，或切换批量粘贴" }}</small>
            </div>
          </template>

          <n-button
            type="primary"
            size="large"
            block
            :loading="clientStarting"
            :disabled="!canStartClient"
            @click="startClient()"
          >
            <template #icon><n-icon><SendOutline /></n-icon></template>
            开始差分传输{{ clientFiles.length ? `（${clientFiles.length} 个文件）` : "" }}
          </n-button>
        </div>
      </section>

      <!-- Right: Live Jobs & History -->
      <section class="jobs-panel">
        <div class="jobs-panel-head">
          <div class="jobs-title-group">
            <h3>传输任务</h3>
            <span v-if="state.jobs.length" class="count-pill">{{ state.jobs.length }}</span>
          </div>
          <div class="jobs-head-actions">
            <n-button v-if="hasFinishedJobs" size="tiny" tertiary @click="clearFinishedJobs">清空已完成</n-button>
            <n-button size="tiny" tertiary @click="refresh()">
              <template #icon><n-icon><RefreshOutline /></n-icon></template>
              刷新
            </n-button>
          </div>
        </div>

        <div v-if="state.jobs.length" class="transfer-jobs">
          <article v-for="job in state.jobs" :key="job.id" class="job-card" :class="`is-${job.status}`">
            <header class="job-card-head">
              <div class="job-identity">
                <n-tag size="small" :type="jobType(job.status)" :bordered="false" round>
                  {{ jobStatus(job.status) }}
                </n-tag>
                <strong class="job-target">
                  <n-icon v-if="job.tlsEnabled" size="13" class="lock-icon"><LockClosedOutline /></n-icon>
                  {{ job.targetHost ? `${job.targetHost}:${job.targetPort}` : `任务 ${job.id}` }}
                </strong>
                <small v-if="job.createdAt" class="job-time">{{ formatClock(job.createdAt) }}</small>
                <small v-if="job.durationMs" class="job-duration">· {{ formatDuration(job.durationMs) }}</small>
              </div>
              <div class="job-actions">
                <n-button
                  v-if="job.status === 'running' || job.status === 'queued'"
                  size="tiny"
                  type="error"
                  secondary
                  @click="cancelJob(job.id)"
                >
                  取消
                </n-button>
                <template v-else>
                  <n-button
                    v-if="job.requestFiles?.length"
                    size="tiny"
                    tertiary
                    title="使用相同文件重新发送"
                    @click="retryJob(job)"
                  >
                    重试
                  </n-button>
                  <n-button size="tiny" quaternary @click="deleteJob(job.id)">删除</n-button>
                </template>
              </div>
            </header>

            <div v-if="jobTotals(job).totalSize > 0" class="job-summary-strip">
              <span>总大小 <strong>{{ formatBytes(jobTotals(job).totalSize) }}</strong></span>
              <span>复用 <strong class="metric-emerald">{{ formatBytes(jobTotals(job).matchedBytes) }}</strong></span>
              <span>实际发送 <strong class="metric-blue">{{ formatBytes(jobTotals(job).wireBytes) }}</strong></span>
              <span v-if="jobTotals(job).savedPct > 0" class="saved-badge">
                总省流量 {{ jobTotals(job).savedPct.toFixed(1) }}%
              </span>
            </div>

            <n-alert v-if="job.error && !job.files.some((f) => f.error === job.error)" type="error" :show-icon="false" class="job-error">
              {{ job.error }}
            </n-alert>

            <div class="job-files">
              <div v-for="file in job.files" :key="file.fileId" class="transfer-file">
                <div class="transfer-file-top">
                  <div class="transfer-file-name" :title="file.path">
                    <strong>{{ baseName(file.path) }}</strong>
                    <small>{{ file.path }}</small>
                  </div>
                  <div class="transfer-file-stage">
                    <span class="stage-pill" :class="`stage-${file.stage}`">{{ stageText(file.stage) }}</span>
                    <strong>{{ filePercentage(file) }}%</strong>
                  </div>
                </div>

                <!-- Dual-color Segmented Progress Bar: Emerald = Reused, Blue = Uploaded -->
                <div class="segmented-bar" :class="{ failed: file.stage === 'failed', cancelled: file.stage === 'cancelled' }">
                  <div class="seg-matched" :style="{ width: `${matchedPercent(file)}%` }" :title="`服务端复用 ${formatBytes(file.matchedBytes)}`" />
                  <div class="seg-uploaded" :style="{ width: `${uploadedPercent(file)}%` }" :title="`增量上传 ${formatBytes(file.uploadedBytes)}`" />
                </div>

                <div class="file-metrics">
                  <span class="metric-chip">大小 {{ formatBytes(file.fileSize) }}</span>
                  <span class="metric-chip emerald">
                    复用 {{ formatBytes(file.matchedBytes) }}
                    <template v-if="file.fileSize"> ({{ Math.round((file.matchedBytes / file.fileSize) * 100) }}%)</template>
                  </span>
                  <span class="metric-chip blue">实际发送 {{ formatBytes(file.wireBytes) }}</span>
                  <span v-if="file.stage === 'completed' && totalSavedPercent(file) > 0" class="metric-chip saved">
                    省流量 {{ totalSavedPercent(file).toFixed(1) }}%
                  </span>
                  <span v-if="file.bytesPerSec && file.bytesPerSec > 0" class="metric-chip">
                    {{ formatBytes(file.bytesPerSec) }}/s
                  </span>
                  <span v-if="file.durationMs && file.durationMs > 0" class="metric-chip">
                    {{ formatDuration(file.durationMs) }}
                  </span>
                  <span v-if="file.compressionMode !== 'none'" class="metric-chip">
                    {{ compressionModeText(file.compressionMode) }} · {{ compressionEffect(file) }}
                  </span>
                </div>

                <n-alert v-if="file.error" type="error" :show-icon="false" class="file-error">
                  {{ file.error }}
                </n-alert>
              </div>
            </div>
          </article>
        </div>

        <div v-else class="jobs-empty-card">
          <n-icon size="38" class="jobs-empty-icon"><SwapHorizontalOutline /></n-icon>
          <strong>暂无传输任务</strong>
          <p>在左侧选择目标主机与待传输文件，点击「开始差分传输」后可在此实时查看复用比例、压缩节省与速率。</p>
        </div>
      </section>
    </div>

    <!-- SERVER WORKSPACE -->
    <div v-show="activeTab === 'server'" class="server-layout">
      <div class="panel-card">
        <div class="card-head">
          <div>
            <h3>监听与运行状态</h3>
            <p>{{ state.serverRunning ? "服务正在监听中；如需修改配置请先停止服务" : "配置监听端口与传输目录后点击启动" }}</p>
          </div>
          <div class="server-head-actions">
            <n-button
              type="primary"
              :loading="serverBusy"
              :disabled="state.serverRunning"
              @click="saveAndStartServer"
            >
              保存并启动
            </n-button>
            <n-button :loading="serverBusy" :disabled="!state.serverRunning" type="error" secondary @click="stopServer">
              停止服务
            </n-button>
            <n-button :disabled="state.serverRunning" tertiary @click="saveServer()">仅保存</n-button>
          </div>
        </div>

        <div class="field-row server-listen-row">
          <label class="field-block">
            <span>监听地址</span>
            <n-input v-model:value="server.listenAddress" :disabled="state.serverRunning" placeholder="0.0.0.0" />
          </label>
          <label class="field-block">
            <span>TLS 端口</span>
            <n-input-number v-model:value="server.tlsPort" :disabled="state.serverRunning || !server.tlsEnabled" :min="1" :max="65535" />
          </label>
          <label class="field-block">
            <span>普通端口</span>
            <n-input-number v-model:value="server.plainPort" :disabled="state.serverRunning || !server.plainEnabled" :min="1" :max="65535" />
          </label>
        </div>

        <div class="switch-row">
          <label class="inline-switch">
            <n-switch v-model:value="server.tlsEnabled" :disabled="state.serverRunning" size="small" />
            <span>启用 TLS 1.3 / mTLS</span>
          </label>
          <label class="inline-switch">
            <n-switch v-model:value="server.plainEnabled" :disabled="state.serverRunning" size="small" />
            <span>启用普通端口（无加密）</span>
          </label>
          <label class="inline-switch">
            <n-switch v-model:value="server.overwrite" :disabled="state.serverRunning" size="small" />
            <span>覆盖同名目标文件</span>
          </label>
        </div>

        <n-alert v-if="server.plainEnabled" type="warning" :show-icon="false">
          普通端口没有 TLS 和客户端证书保护，只应在可信局域网中临时使用。
        </n-alert>
      </div>

      <div class="server-two-col">
        <div class="panel-card">
          <div class="card-head">
            <div>
              <h3>存储与差分复用目录</h3>
              <p>服务端会从历史目录中扫描相同数据块，避免重复传输</p>
            </div>
          </div>

          <label class="field-block">
            <span>上传文件保存目录</span>
            <div class="path-input-row">
              <n-input v-model:value="server.destinationRoot" :disabled="state.serverRunning" placeholder="data/transfer/incoming" />
              <n-button v-if="localAccess" size="medium" tertiary :disabled="state.serverRunning" @click="openPicker('server-dest')">浏览</n-button>
            </div>
          </label>

          <div class="field-block">
            <div class="field-label-row">
              <span>可读取文件片段目录（Basis 目录）</span>
              <n-button v-if="localAccess" size="tiny" secondary :disabled="state.serverRunning" @click="openPicker('server-basis')">
                + 选择目录
              </n-button>
            </div>
            <div class="path-input-row">
              <n-input
                v-model:value="basisRootDraft"
                size="small"
                :disabled="state.serverRunning"
                placeholder="输入历史目录路径后按回车添加…"
                @keyup.enter="appendBasisRoot"
              />
              <n-button size="small" secondary :disabled="state.serverRunning || !basisRootDraft.trim()" @click="appendBasisRoot">添加</n-button>
            </div>
            <div v-if="basisRootsList.length" class="basis-list">
              <div v-for="(root, idx) in basisRootsList" :key="`${root}-${idx}`" class="basis-item">
                <n-icon size="15"><FolderOutline /></n-icon>
                <span :title="root">{{ root }}</span>
                <button v-if="!state.serverRunning" type="button" class="row-remove-btn" aria-label="移除目录" @click="removeBasisRoot(idx)">×</button>
              </div>
            </div>
            <small v-else class="field-hint">未配置额外目录时，仅与上传目录中的同名旧文件做差分。</small>
          </div>

          <div class="field-block">
            <div class="field-label-row">
              <span>同名文件停止扩展扫描阈值</span>
              <strong class="threshold-val">{{ sameNameThresholdPercent }}%</strong>
            </div>
            <n-slider v-model:value="sameNameThresholdPercent" :disabled="state.serverRunning" :min="0" :max="100" :step="5" />
            <small class="field-hint">当同名旧文件块复用率超过该比例时，不再继续扫描其他历史文件以加速响应。</small>
          </div>
        </div>

        <div v-if="server.tlsEnabled" class="panel-card">
          <div class="card-head">
            <div>
              <h3>TLS 1.3 / mTLS 证书</h3>
              <p>要求客户端携带受信任 CA 签发的证书进行双向认证</p>
            </div>
            <button
              v-if="hasDefaultTls && !state.serverRunning"
              type="button"
              class="mini-link-btn"
              @click="fillDefaultServerTls"
            >
              填入默认证书
            </button>
          </div>

          <label class="field-block">
            <span>服务端证书</span>
            <div class="path-input-row">
              <n-input v-model:value="server.certificatePath" :disabled="state.serverRunning" placeholder="data/tls/server.crt" />
              <n-button v-if="localAccess" size="medium" tertiary :disabled="state.serverRunning" @click="openPicker('server-cert')">浏览</n-button>
            </div>
          </label>
          <label class="field-block">
            <span>服务端私钥</span>
            <div class="path-input-row">
              <n-input v-model:value="server.privateKeyPath" :disabled="state.serverRunning" placeholder="data/tls/server.key" />
              <n-button v-if="localAccess" size="medium" tertiary :disabled="state.serverRunning" @click="openPicker('server-key')">浏览</n-button>
            </div>
          </label>
          <label class="field-block">
            <span>客户端 CA 证书</span>
            <div class="path-input-row">
              <n-input v-model:value="server.clientCaPath" :disabled="state.serverRunning" placeholder="data/tls/root.crt" />
              <n-button v-if="localAccess" size="medium" tertiary :disabled="state.serverRunning" @click="openPicker('server-ca')">浏览</n-button>
            </div>
          </label>
        </div>
      </div>
    </div>

    <!-- Save Preset Modal -->
    <n-modal v-model:show="showPresetModal" preset="card" title="保存目标预设" style="width: min(400px, 92vw)">
      <label class="field-block">
        <span>预设名称</span>
        <n-input v-model:value="presetNameDraft" autofocus placeholder="例如：生产服务器 / NAS 备份" @keyup.enter="confirmSavePreset" />
      </label>
      <template #footer>
        <div class="modal-footer-actions">
          <n-button size="small" @click="showPresetModal = false">取消</n-button>
          <n-button size="small" type="primary" :disabled="!presetNameDraft.trim()" @click="confirmSavePreset">保存</n-button>
        </div>
      </template>
    </n-modal>

    <!-- Local Path Picker Modal -->
    <LocalPathPickerModal
      v-model:show="pickerState.show"
      :mode="pickerState.mode"
      :multiple="pickerState.multiple"
      :title="pickerState.title"
      @select="handlePickerSelect"
    />
  </div>
</template>

<script setup lang="ts">
import {
  ChevronDownOutline,
  CloudUploadOutline,
  DocumentOutline,
  FolderOutline,
  LockClosedOutline,
  RefreshOutline,
  SendOutline,
  ServerOutline,
  SwapHorizontalOutline,
} from "@vicons/ionicons5";
import {
  NAlert,
  NButton,
  NIcon,
  NInput,
  NInputNumber,
  NModal,
  NSelect,
  NSlider,
  NSwitch,
  NTag,
  useDialog,
  useMessage,
} from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import LocalPathPickerModal from "@/components/tools/transfer/LocalPathPickerModal.vue";
import { appLocale } from "@/i18n";
import { isLocalAccess } from "@/tools";
import { createClientId } from "@/utils/id";
import {
  cancelTransferClientJob,
  clearFinishedTransferJobs,
  deleteTransferClientJob,
  fetchTransferState,
  saveTransferServerConfig,
  startTransferClientJob,
  startTransferServer,
  stopTransferServer,
  testTransferConnection,
  type TransferClientRequest,
  type TransferFileProgress,
  type TransferJob,
  type TransferServerConfig,
  type TransferState,
} from "@/api";

interface TransferPreset {
  id: string;
  name: string;
  host: string;
  port: number;
  tlsEnabled: boolean;
  certificatePath: string;
  privateKeyPath: string;
  serverCaPath: string;
  serverName: string;
  chunkSizeKiB: number;
  compressionMode: "none" | "chunk" | "stream";
}

type PickerTarget =
  | "client-files"
  | "client-cert"
  | "client-key"
  | "client-ca"
  | "server-dest"
  | "server-basis"
  | "server-cert"
  | "server-key"
  | "server-ca";

const CLIENT_STORAGE_KEY = "space-station:transfer-client-draft";
const PRESETS_STORAGE_KEY = "space-station:transfer-presets";

const message = useMessage();
const dialog = useDialog();
const localAccess = isLocalAccess();

const activeTab = ref<"client" | "server">("client");
const errorMessage = ref("");
const serverBusy = ref(false);
const clientStarting = ref(false);
const testingConnection = ref(false);
const testResult = ref<{ ok: boolean; latencyMs?: number; message?: string } | null>(null);
const showClientAdvanced = ref(false);
const batchInputMode = ref(false);
const singleFileDraft = ref("");
const basisRootDraft = ref("");
const clientFilesText = ref("");
const basisRootsList = ref<string[]>([]);
const chunkSizeKiB = ref(1024);
const sameNameThresholdPercent = ref(50);

const presets = ref<TransferPreset[]>(loadPresets());
const showPresetModal = ref(false);
const presetNameDraft = ref("");

const pickerState = reactive<{
  show: boolean;
  mode: "file" | "directory";
  multiple: boolean;
  title: string;
  target: PickerTarget;
}>({
  show: false,
  mode: "file",
  multiple: false,
  title: "选择本机文件",
  target: "client-files",
});

const compressionOptions = [
  { label: "连续流压缩（高压缩率，推荐）", value: "stream" },
  { label: "逐块压缩（独立块校验）", value: "chunk" },
  { label: "不压缩（适合 zip / zst / 视频）", value: "none" },
];

let pollTimer: number | undefined;
let unmounted = false;
let refreshing = false;

const state = reactive<TransferState>({
  server: defaultServer(),
  serverRunning: false,
  jobs: [],
});
const server = reactive<TransferServerConfig>(defaultServer());
const client = reactive<Omit<TransferClientRequest, "files" | "chunkSize">>({
  host: "",
  port: 9443,
  tlsEnabled: true,
  certificatePath: "",
  privateKeyPath: "",
  serverCaPath: "",
  serverName: "",
  compressionMode: "stream",
});

restoreClientDraft();

const clientFiles = computed(() => splitLines(clientFilesText.value));
const canStartClient = computed(() => Boolean(client.host.trim() && client.port && Number(chunkSizeKiB.value) > 0 && clientFiles.value.length));
const activeJobCount = computed(() => state.jobs.filter((j) => j.status === "queued" || j.status === "running").length);
const hasFinishedJobs = computed(() => state.jobs.some((j) => j.status !== "queued" && j.status !== "running"));
const clientTlsReady = computed(() => Boolean(client.certificatePath.trim() && client.privateKeyPath.trim() && client.serverCaPath.trim()));
const hasDefaultTls = computed(() => Boolean(state.defaultTls?.certificatePath || state.defaultTls?.privateKeyPath));

const serverEndpointSummary = computed(() => {
  const parts: string[] = [];
  if (state.server.tlsEnabled) parts.push(`TLS :${state.server.tlsPort}`);
  if (state.server.plainEnabled) parts.push(`Plain :${state.server.plainPort}`);
  return parts.join(" · ");
});

watch(
  [
    () => client.host,
    () => client.port,
    () => client.tlsEnabled,
    () => client.certificatePath,
    () => client.privateKeyPath,
    () => client.serverCaPath,
    () => client.serverName,
    () => client.compressionMode,
    chunkSizeKiB,
  ],
  () => {
    persistClientDraft();
    testResult.value = null;
  },
);

watch(clientFilesText, () => {
  persistClientDraft();
});

watch(activeJobCount, () => {
  scheduleNextPoll();
});

function scheduleNextPoll() {
  if (pollTimer !== undefined) {
    window.clearTimeout(pollTimer);
    pollTimer = undefined;
  }
  if (unmounted) return;
  const delay = activeJobCount.value > 0 ? 600 : 5000;
  pollTimer = window.setTimeout(async () => {
    if (document.visibilityState !== "hidden") {
      await refresh(false);
    }
    scheduleNextPoll();
  }, delay);
}

onMounted(async () => {
  await refresh(true);
  scheduleNextPoll();
});

onBeforeUnmount(() => {
  unmounted = true;
  if (pollTimer !== undefined) {
    window.clearTimeout(pollTimer);
    pollTimer = undefined;
  }
});

function persistClientDraft() {
  try {
    localStorage.setItem(
      CLIENT_STORAGE_KEY,
      JSON.stringify({
        host: client.host,
        port: client.port,
        tlsEnabled: client.tlsEnabled,
        certificatePath: client.certificatePath,
        privateKeyPath: client.privateKeyPath,
        serverCaPath: client.serverCaPath,
        serverName: client.serverName,
        compressionMode: client.compressionMode,
        chunkSizeKiB: chunkSizeKiB.value,
        filesText: clientFilesText.value,
      }),
    );
  } catch {
    // ignore storage errors
  }
}

function restoreClientDraft() {
  try {
    const raw = JSON.parse(localStorage.getItem(CLIENT_STORAGE_KEY) ?? "null");
    if (!raw || typeof raw !== "object") return;
    if (typeof raw.host === "string") client.host = raw.host;
    if (typeof raw.port === "number" && raw.port >= 1 && raw.port <= 65535) client.port = raw.port;
    if (typeof raw.tlsEnabled === "boolean") client.tlsEnabled = raw.tlsEnabled;
    if (typeof raw.certificatePath === "string") client.certificatePath = raw.certificatePath;
    if (typeof raw.privateKeyPath === "string") client.privateKeyPath = raw.privateKeyPath;
    if (typeof raw.serverCaPath === "string") client.serverCaPath = raw.serverCaPath;
    if (typeof raw.serverName === "string") client.serverName = raw.serverName;
    if (raw.compressionMode === "stream" || raw.compressionMode === "chunk" || raw.compressionMode === "none") {
      client.compressionMode = raw.compressionMode;
    }
    if (typeof raw.chunkSizeKiB === "number" && raw.chunkSizeKiB >= 64) chunkSizeKiB.value = raw.chunkSizeKiB;
    if (typeof raw.filesText === "string") clientFilesText.value = raw.filesText;
  } catch {
    // ignore parse errors
  }
}

function loadPresets(): TransferPreset[] {
  try {
    const parsed = JSON.parse(localStorage.getItem(PRESETS_STORAGE_KEY) ?? "[]");
    return Array.isArray(parsed) ? parsed : [];
  } catch {
    return [];
  }
}

function savePresets() {
  try {
    localStorage.setItem(PRESETS_STORAGE_KEY, JSON.stringify(presets.value));
  } catch {
    // ignore
  }
}

function openSavePresetModal() {
  presetNameDraft.value = client.host.trim() || "新预设";
  showPresetModal.value = true;
}

function confirmSavePreset() {
  const name = presetNameDraft.value.trim();
  if (!name) return;
  presets.value.push({
    id: createClientId("preset"),
    name,
    host: client.host.trim(),
    port: client.port,
    tlsEnabled: client.tlsEnabled,
    certificatePath: client.certificatePath,
    privateKeyPath: client.privateKeyPath,
    serverCaPath: client.serverCaPath,
    serverName: client.serverName,
    chunkSizeKiB: chunkSizeKiB.value,
    compressionMode: client.compressionMode,
  });
  savePresets();
  showPresetModal.value = false;
  message.success(`已保存预设「${name}」`);
}

function applyPreset(preset: TransferPreset) {
  client.host = preset.host;
  client.port = preset.port;
  client.tlsEnabled = preset.tlsEnabled;
  client.certificatePath = preset.certificatePath;
  client.privateKeyPath = preset.privateKeyPath;
  client.serverCaPath = preset.serverCaPath;
  client.serverName = preset.serverName;
  client.compressionMode = preset.compressionMode;
  chunkSizeKiB.value = preset.chunkSizeKiB;
  message.info(`已切换到预设「${preset.name}」`);
}

function removePreset(id: string) {
  const target = presets.value.find((item) => item.id === id);
  dialog.warning({
    title: "删除目标预设",
    content: `确定要删除预设「${target?.name || "该预设"}」吗？`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: () => {
      presets.value = presets.value.filter((item) => item.id !== id);
      savePresets();
    },
  });
}

function isPresetActive(preset: TransferPreset) {
  return client.host === preset.host && client.port === preset.port && client.tlsEnabled === preset.tlsEnabled;
}

function handleClientTlsToggle(enabled: boolean) {
  client.tlsEnabled = enabled;
  if (enabled && client.port === state.server.plainPort) client.port = state.server.tlsPort;
  else if (!enabled && client.port === state.server.tlsPort) client.port = state.server.plainPort;
}

function fillLocalServerTarget() {
  client.host = "127.0.0.1";
  if (state.server.tlsEnabled) {
    client.tlsEnabled = true;
    client.port = state.server.tlsPort;
    fillDefaultClientTls(true);
  } else {
    client.tlsEnabled = false;
    client.port = state.server.plainPort;
  }
  message.info("已填入本机服务端连接信息");
}

function fillDefaultClientTls(silent = false) {
  const tls = state.defaultTls;
  if (!tls) return;
  if (tls.certificatePath) client.certificatePath = tls.certificatePath;
  if (tls.privateKeyPath) client.privateKeyPath = tls.privateKeyPath;
  if (tls.trustedRootCertificatePath) client.serverCaPath = tls.trustedRootCertificatePath;
  if (!silent) message.success("已填入应用默认 TLS 证书");
}

function fillDefaultServerTls() {
  const tls = state.defaultTls;
  if (!tls) return;
  if (tls.certificatePath) server.certificatePath = tls.certificatePath;
  if (tls.privateKeyPath) server.privateKeyPath = tls.privateKeyPath;
  if (tls.trustedRootCertificatePath) server.clientCaPath = tls.trustedRootCertificatePath;
  message.success("已填入应用默认 TLS 证书");
}

function openPicker(target: PickerTarget) {
  pickerState.target = target;
  if (target === "client-files") {
    pickerState.mode = "file";
    pickerState.multiple = true;
    pickerState.title = "选择待传输文件";
  } else if (target === "server-dest" || target === "server-basis") {
    pickerState.mode = "directory";
    pickerState.multiple = false;
    pickerState.title = target === "server-dest" ? "选择上传保存目录" : "选择可复用历史目录";
  } else {
    pickerState.mode = "file";
    pickerState.multiple = false;
    pickerState.title = "选择证书文件";
  }
  pickerState.show = true;
}

function handlePickerSelect(paths: string[]) {
  if (!paths.length) return;
  const target = pickerState.target;
  if (target === "client-files") {
    const existing = new Set(clientFiles.value);
    const merged = [...clientFiles.value];
    for (const p of paths) {
      if (!existing.has(p)) {
        merged.push(p);
        existing.add(p);
      }
    }
    clientFilesText.value = merged.join("\n");
  } else if (target === "client-cert") {
    client.certificatePath = paths[0];
  } else if (target === "client-key") {
    client.privateKeyPath = paths[0];
  } else if (target === "client-ca") {
    client.serverCaPath = paths[0];
  } else if (target === "server-dest") {
    server.destinationRoot = paths[0];
  } else if (target === "server-basis") {
    if (!basisRootsList.value.includes(paths[0])) basisRootsList.value.push(paths[0]);
  } else if (target === "server-cert") {
    server.certificatePath = paths[0];
  } else if (target === "server-key") {
    server.privateKeyPath = paths[0];
  } else if (target === "server-ca") {
    server.clientCaPath = paths[0];
  }
}

function appendSingleFile() {
  const path = singleFileDraft.value.trim();
  if (!path) return;
  const list = [...clientFiles.value];
  if (!list.includes(path)) list.push(path);
  clientFilesText.value = list.join("\n");
  singleFileDraft.value = "";
}

function removeClientFile(index: number) {
  const list = [...clientFiles.value];
  list.splice(index, 1);
  clientFilesText.value = list.join("\n");
}

function clearClientFiles() {
  if (!clientFiles.value.length) return;
  dialog.warning({
    title: "清空待传输列表",
    content: `确定要清空当前 ${clientFiles.value.length} 个待传输文件吗？`,
    positiveText: "确认清空",
    negativeText: "取消",
    onPositiveClick: () => {
      clientFilesText.value = "";
    },
  });
}

function appendBasisRoot() {
  const path = basisRootDraft.value.trim();
  if (!path) return;
  if (!basisRootsList.value.includes(path)) basisRootsList.value.push(path);
  basisRootDraft.value = "";
}

function removeBasisRoot(index: number) {
  basisRootsList.value.splice(index, 1);
}

function extractError(error: unknown, fallback: string) {
  if (typeof error === "object" && error && "response" in error) {
    const response = (error as { response?: { data?: { message?: string } } }).response;
    if (response?.data?.message) return response.data.message;
  }
  return error instanceof Error ? error.message : fallback;
}

function defaultServer(): TransferServerConfig {
  return {
    configVersion: 1,
    listenAddress: "0.0.0.0",
    tlsEnabled: true,
    tlsPort: 9443,
    plainEnabled: false,
    plainPort: 9080,
    certificatePath: "",
    privateKeyPath: "",
    clientCaPath: "",
    destinationRoot: "data/transfer/incoming",
    basisRoots: [],
    sameNameMatchThreshold: 0.5,
    overwrite: true,
  };
}

function splitLines(value: string) {
  return value.split(/\r?\n/).map((item) => item.trim()).filter(Boolean);
}

async function refresh(updateDraft = false) {
  if (refreshing && !updateDraft) return;
  refreshing = true;
  try {
    const next = await fetchTransferState();
    if (unmounted) return;
    Object.assign(state, next);
    if (updateDraft) {
      Object.assign(server, next.server);
      basisRootsList.value = [...next.server.basisRoots];
      sameNameThresholdPercent.value = Math.round(next.server.sameNameMatchThreshold * 100);
      if (client.tlsEnabled && !client.certificatePath && next.defaultTls?.certificatePath) {
        fillDefaultClientTls(true);
      }
    }
  } catch (error) {
    if (updateDraft && !unmounted) errorMessage.value = extractError(error, "读取传输状态失败。");
  } finally {
    refreshing = false;
  }
}

async function runTestConnection() {
  testingConnection.value = true;
  testResult.value = null;
  errorMessage.value = "";
  try {
    const res = await testTransferConnection({
      host: client.host.trim(),
      port: client.port,
      tlsEnabled: client.tlsEnabled,
      certificatePath: client.certificatePath,
      privateKeyPath: client.privateKeyPath,
      serverCaPath: client.serverCaPath,
      serverName: client.serverName,
    });
    testResult.value = { ok: true, latencyMs: res.latencyMs };
    message.success(`连接成功（延迟 ${res.latencyMs} ms）`);
  } catch (error) {
    const msg = extractError(error, "连接测试失败");
    testResult.value = { ok: false, message: msg };
    message.error(msg);
  } finally {
    testingConnection.value = false;
  }
}

async function saveServer(silent = false, keepBusy = false): Promise<boolean> {
  if (!server.tlsEnabled && !server.plainEnabled) {
    message.warning("请至少启用 TLS 端口或普通端口中的一个");
    return false;
  }
  serverBusy.value = true;
  errorMessage.value = "";
  try {
    server.basisRoots = [...basisRootsList.value];
    const threshold = Number.isFinite(Number(sameNameThresholdPercent.value)) ? Number(sameNameThresholdPercent.value) : 50;
    server.sameNameMatchThreshold = Math.max(0, Math.min(100, threshold)) / 100;
    const saved = await saveTransferServerConfig({ ...server });
    Object.assign(server, saved);
    if (!silent) message.success("传输服务端配置已保存");
    await refresh();
    return true;
  } catch (error) {
    errorMessage.value = extractError(error, "保存服务端配置失败");
    return false;
  } finally {
    if (!keepBusy) serverBusy.value = false;
  }
}

async function saveAndStartServer() {
  if (!server.tlsEnabled && !server.plainEnabled) {
    message.warning("请至少启用 TLS 端口或普通端口中的一个");
    return;
  }
  serverBusy.value = true;
  try {
    if (!(await saveServer(true, true))) return;
    await startTransferServer();
    message.success("差分传输服务端已启动");
    await refresh();
  } catch (error) {
    errorMessage.value = extractError(error, "启动差分传输服务端失败");
  } finally {
    serverBusy.value = false;
  }
}

async function stopServer() {
  serverBusy.value = true;
  errorMessage.value = "";
  try {
    await stopTransferServer();
    message.success("差分传输服务端已停止");
    await refresh();
  } catch (error) {
    errorMessage.value = extractError(error, "停止服务端失败");
  } finally {
    serverBusy.value = false;
  }
}

async function startClient(overrideFiles?: string[]) {
  const files = overrideFiles ?? clientFiles.value;
  if (!client.host.trim() || !client.port || !files.length) return;
  clientStarting.value = true;
  errorMessage.value = "";
  try {
    const safeChunkKiB = Math.max(64, Math.min(16384, Number(chunkSizeKiB.value) || 1024));
    await startTransferClientJob({
      ...client,
      host: client.host.trim(),
      chunkSize: safeChunkKiB * 1024,
      files,
    });
    message.success("传输任务已启动");
    await refresh();
    scheduleNextPoll();
  } catch (error) {
    errorMessage.value = extractError(error, "创建传输任务失败");
  } finally {
    clientStarting.value = false;
  }
}

async function cancelJob(id: string) {
  try {
    await cancelTransferClientJob(id);
    message.info("正在取消任务…");
    await refresh();
  } catch (error) {
    message.error(extractError(error, "取消任务失败"));
  }
}

function deleteJob(id: string) {
  dialog.warning({
    title: "删除任务记录",
    content: "确定要删除这条传输任务记录吗？",
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        await deleteTransferClientJob(id);
        await refresh();
      } catch (error) {
        message.error(extractError(error, "删除记录失败"));
      }
    },
  });
}

function clearFinishedJobs() {
  dialog.warning({
    title: "清空已完成任务",
    content: "确定要清空全部已完成的传输任务记录吗？",
    positiveText: "确认清空",
    negativeText: "取消",
    onPositiveClick: async () => {
      try {
        const res = await clearFinishedTransferJobs();
        if (res.removed) message.success(`已清理 ${res.removed} 条历史任务`);
        await refresh();
      } catch (error) {
        message.error(extractError(error, "清理历史记录失败"));
      }
    },
  });
}

async function retryJob(job: TransferJob) {
  if (!job.requestFiles?.length) return;
  if (job.targetHost) client.host = job.targetHost;
  if (job.targetPort) client.port = job.targetPort;
  if (typeof job.tlsEnabled === "boolean") client.tlsEnabled = job.tlsEnabled;
  if (job.compressionMode) client.compressionMode = job.compressionMode;
  if (job.chunkSize) chunkSizeKiB.value = Math.round(job.chunkSize / 1024);
  await startClient(job.requestFiles);
}

function baseName(path: string) {
  return path.split(/[\\/]/).filter(Boolean).pop() ?? path;
}

function filePercentage(file: TransferFileProgress) {
  if (file.stage === "completed") return 100;
  if (!file.fileSize) return 0;
  return Math.min(99, Math.round(((file.matchedBytes + file.uploadedBytes) / file.fileSize) * 100));
}

function matchedPercent(file: TransferFileProgress) {
  if (!file.fileSize) return 0;
  return Math.min(100, (file.matchedBytes / file.fileSize) * 100);
}

function uploadedPercent(file: TransferFileProgress) {
  if (!file.fileSize) return 0;
  const remaining = Math.max(0, 100 - matchedPercent(file));
  return Math.min(remaining, (file.uploadedBytes / file.fileSize) * 100);
}

function totalSavedPercent(file: TransferFileProgress) {
  if (!file.fileSize) return 0;
  return Math.max(0, (1 - file.wireBytes / file.fileSize) * 100);
}

function jobTotals(job: TransferJob) {
  let totalSize = 0;
  let matchedBytes = 0;
  let wireBytes = 0;
  for (const f of job.files) {
    totalSize += f.fileSize;
    matchedBytes += f.matchedBytes;
    wireBytes += f.wireBytes;
  }
  const savedPct = totalSize > 0 && job.status === "completed" ? Math.max(0, (1 - wireBytes / totalSize) * 100) : 0;
  return { totalSize, matchedBytes, wireBytes, savedPct };
}

function formatBytes(value: number) {
  if (value < 1024) return `${value} B`;
  if (value < 1024 ** 2) return `${(value / 1024).toFixed(1)} KiB`;
  if (value < 1024 ** 3) return `${(value / 1024 ** 2).toFixed(1)} MiB`;
  return `${(value / 1024 ** 3).toFixed(2)} GiB`;
}

function formatDuration(ms: number) {
  if (ms < 1000) return `${ms} ms`;
  if (ms < 60_000) return `${(ms / 1000).toFixed(1)} s`;
  const mins = Math.floor(ms / 60_000);
  const secs = Math.round((ms % 60_000) / 1000);
  return `${mins}m ${secs}s`;
}

function formatClock(timestamp: number) {
  return new Intl.DateTimeFormat(appLocale.value, {
    month: "2-digit",
    day: "2-digit",
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
  }).format(timestamp);
}

function compressionShortLabel(mode: "none" | "chunk" | "stream") {
  if (mode === "stream") return "连续流压缩";
  if (mode === "chunk") return "逐块压缩";
  return "不压缩";
}

function compressionModeText(mode: TransferFileProgress["compressionMode"]) {
  return mode === "stream" ? "连续流压缩" : mode === "chunk" ? "逐块压缩" : "未压缩";
}

function compressionEffect(file: TransferFileProgress) {
  const difference = file.uploadedBytes - file.wireBytes;
  return difference >= 0 ? `压缩省 ${formatBytes(difference)}` : `增 ${formatBytes(-difference)}`;
}

function stageText(stage: TransferFileProgress["stage"]) {
  return ({
    hashing: "计算签名",
    scanning: "服务端扫描",
    uploading: "上传增量",
    verifying: "最终校验",
    completed: "已完成",
    failed: "失败",
    cancelled: "已取消",
  } as const)[stage];
}

function jobStatus(status: string) {
  return ({
    queued: "排队中",
    running: "传输中",
    completed: "已完成",
    failed: "失败",
    cancelled: "已取消",
  } as Record<string, string>)[status] ?? status;
}

function jobType(status: string): "default" | "info" | "success" | "error" | "warning" {
  if (status === "completed") return "success";
  if (status === "failed") return "error";
  if (status === "cancelled") return "warning";
  if (status === "running") return "info";
  return "default";
}
</script>

<style scoped>
.transfer-shell {
  display: grid;
  gap: 16px;
}

.transfer-topbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  flex-wrap: wrap;
  gap: 12px;
  padding: 10px 14px;
  border: 1px solid rgba(40, 62, 82, 0.12);
  border-radius: 12px;
  background: rgba(255, 255, 255, 0.9);
  box-shadow: 0 6px 20px rgba(24, 42, 58, 0.05);
}

.mode-switch {
  display: inline-flex;
  padding: 3px;
  gap: 4px;
  border-radius: 9px;
  background: #edf2f6;
}

.mode-btn {
  height: 34px;
  padding: 0 14px;
  display: inline-flex;
  align-items: center;
  gap: 7px;
  border: 0;
  border-radius: 7px;
  background: transparent;
  color: #4b5f6f;
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
  transition: 140ms ease;
}

.mode-btn:hover {
  color: #162a38;
}

.mode-btn.active {
  background: #ffffff;
  color: #153243;
  box-shadow: 0 2px 8px rgba(21, 50, 67, 0.1);
}

.mode-badge {
  min-width: 18px;
  height: 18px;
  padding: 0 5px;
  border-radius: 999px;
  background: #2563eb;
  color: #ffffff;
  font-size: 11px;
  display: inline-grid;
  place-items: center;
}

.status-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #a0b0bc;
  flex: 0 0 auto;
}

.status-dot.running {
  background: #16a34a;
  box-shadow: 0 0 0 3px rgba(22, 163, 74, 0.22);
}

.topbar-status {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}

.server-pill {
  display: inline-flex;
  align-items: center;
  gap: 7px;
  padding: 5px 11px;
  border-radius: 999px;
  background: #f1f5f8;
  color: #4f6372;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.server-pill.running {
  background: #e9f8ef;
  color: #156235;
}

.server-pill code {
  padding: 1px 6px;
  border-radius: 4px;
  background: rgba(255, 255, 255, 0.72);
  font-size: 11px;
}

.client-layout {
  display: grid;
  grid-template-columns: minmax(360px, 460px) minmax(0, 1fr);
  gap: 16px;
  align-items: start;
}

.composer-panel,
.jobs-panel,
.server-layout {
  display: grid;
  gap: 14px;
  min-width: 0;
}

.panel-card {
  padding: 16px 18px;
  display: grid;
  gap: 14px;
  border: 1px solid rgba(40, 62, 82, 0.12);
  border-radius: 12px;
  background: rgba(255, 255, 255, 0.94);
  box-shadow: 0 8px 24px rgba(24, 42, 58, 0.05);
}

.card-head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 12px;
  flex-wrap: wrap;
}

.card-head h3 {
  margin: 0;
  font-size: 15px;
  font-weight: 700;
  color: #172a38;
}

.card-head h3 small {
  color: #6b7f8e;
  font-weight: 600;
}

.card-head p {
  margin: 3px 0 0;
  font-size: 12px;
  color: #708290;
}

.preset-actions,
.server-head-actions {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.mini-link-btn {
  padding: 3px 8px;
  border: 1px solid #d5e1ea;
  border-radius: 6px;
  background: #f7fafc;
  color: #1d4ed8;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
}

.mini-link-btn:hover {
  background: #eff6ff;
  border-color: rgba(37, 99, 235, 0.35);
  color: #1e40af;
}

.mini-link-btn.danger {
  color: #b43c3c;
  border-color: #f0d0d0;
  background: #fdf6f6;
}

.preset-chips {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.preset-chip {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 4px 8px 4px 10px;
  border: 1px solid #d8e3ec;
  border-radius: 999px;
  background: #f5f9fc;
  color: #274052;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.preset-chip small {
  color: #788b98;
  font-weight: 500;
  font-size: 11px;
}

.preset-chip.active,
.preset-chip:hover {
  border-color: #2563eb;
  background: #eff6ff;
  color: #1d4ed8;
}

.preset-chip button {
  width: 24px;
  height: 24px;
  padding: 0;
  display: inline-grid;
  place-items: center;
  border: 0;
  border-radius: 50%;
  background: transparent;
  color: #64748b;
  font-size: 15px;
  line-height: 1;
  cursor: pointer;
}

.preset-chip button:hover {
  background: rgba(37, 99, 235, 0.14);
  color: #1e40af;
}

.field-row {
  display: grid;
  gap: 12px;
}

.target-row {
  grid-template-columns: minmax(0, 1fr) 110px;
}

.two-col {
  grid-template-columns: repeat(2, minmax(0, 1fr));
}

.server-listen-row {
  grid-template-columns: minmax(0, 1.4fr) repeat(2, minmax(120px, 1fr));
}

.field-block {
  display: grid;
  gap: 6px;
  min-width: 0;
}

.field-block > span,
.field-label-row > span {
  font-size: 12px;
  font-weight: 600;
  color: #425665;
}

.field-label-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
}

.field-hint {
  font-size: 11.5px;
  color: #7c8e9b;
}

.connection-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.inline-switch {
  display: inline-flex;
  align-items: center;
  gap: 8px;
  font-size: 12.5px;
  font-weight: 600;
  color: #2a3e4d;
  cursor: pointer;
}

.switch-row {
  display: flex;
  flex-wrap: wrap;
  gap: 18px;
}

.connection-test-group {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.test-pill {
  padding: 3px 9px;
  border-radius: 999px;
  font-size: 11.5px;
  font-weight: 600;
  max-width: 220px;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.test-pill.ok {
  background: #e9f8ef;
  color: #166534;
}

.test-pill.fail {
  background: #fdeeee;
  color: #b91c1c;
}

.advanced-section {
  border-top: 1px solid #e9eff4;
  padding-top: 10px;
}

.advanced-toggle {
  width: 100%;
  padding: 4px 2px;
  display: flex;
  align-items: center;
  gap: 8px;
  border: 0;
  background: transparent;
  color: #2f4656;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
}

.advanced-toggle small {
  margin-left: auto;
  color: #7b8d9a;
  font-weight: 500;
  font-size: 11.5px;
}

.advanced-toggle .rotated {
  transform: rotate(180deg);
}

.advanced-body {
  margin-top: 12px;
  display: grid;
  gap: 12px;
}

.quick-pills {
  display: inline-flex;
  gap: 4px;
}

.quick-pills button {
  padding: 1px 6px;
  border: 1px solid #d5e1ea;
  border-radius: 4px;
  background: #f6f9fb;
  color: #4f6474;
  font-size: 10.5px;
  font-weight: 600;
  cursor: pointer;
}

.quick-pills button.active {
  border-color: #2563eb;
  background: #eff6ff;
  color: #1d4ed8;
}

.tls-fields {
  display: grid;
  gap: 8px;
  padding: 10px 12px;
  border-radius: 8px;
  background: #f5f8fb;
  border: 1px solid #e3ebf2;
}

.tls-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  font-size: 12px;
  font-weight: 700;
  color: #364c5c;
}

.path-input-row {
  display: flex;
  align-items: center;
  gap: 6px;
}

.path-input-row > :first-child {
  flex: 1;
  min-width: 0;
}

.queued-file-list,
.basis-list {
  display: grid;
  gap: 6px;
  max-height: 220px;
  overflow-y: auto;
}

.queued-file-row,
.basis-item {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 7px 10px;
  border: 1px solid #e2eaf0;
  border-radius: 8px;
  background: #f9fbfd;
}

.queued-file-icon {
  color: #2563eb;
  flex: 0 0 auto;
}

.queued-file-meta {
  flex: 1;
  min-width: 0;
  display: grid;
}

.queued-file-meta strong {
  font-size: 12.5px;
  color: #192c3a;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.queued-file-meta small,
.basis-item span {
  font-size: 11px;
  color: #768896;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  flex: 1;
  min-width: 0;
}

.row-remove-btn {
  width: 22px;
  height: 22px;
  padding: 0;
  border: 0;
  border-radius: 5px;
  background: transparent;
  color: #8796a2;
  font-size: 15px;
  cursor: pointer;
  flex: 0 0 auto;
}

.row-remove-btn:hover {
  background: #fdecec;
  color: #c53030;
}

.queued-empty {
  padding: 20px 14px;
  border: 1px dashed #cfdce6;
  border-radius: 9px;
  background: #f9fbfd;
  text-align: center;
  display: grid;
  gap: 4px;
  color: #6b7d8b;
  font-size: 12.5px;
}

.queued-empty small {
  font-size: 11.5px;
  color: #8c9ca8;
}

.jobs-panel-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 2px 4px;
}

.jobs-title-group {
  display: flex;
  align-items: center;
  gap: 8px;
}

.jobs-title-group h3 {
  margin: 0;
  font-size: 15px;
  font-weight: 700;
  color: #172a38;
}

.count-pill {
  padding: 1px 8px;
  border-radius: 999px;
  background: #dde7f0;
  color: #29455a;
  font-size: 11.5px;
  font-weight: 700;
}

.jobs-head-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}

.transfer-jobs {
  display: grid;
  gap: 12px;
}

.job-card {
  padding: 14px 16px;
  display: grid;
  gap: 12px;
  border: 1px solid rgba(40, 62, 82, 0.12);
  border-left: 3px solid #cbd5e1;
  border-radius: 12px;
  background: rgba(255, 255, 255, 0.96);
  box-shadow: 0 6px 20px rgba(24, 42, 58, 0.05);
}

.job-card.is-running {
  border-left-color: #2563eb;
}

.job-card.is-completed {
  border-left-color: #16a34a;
}

.job-card.is-failed {
  border-left-color: #dc2626;
}

.job-card.is-cancelled {
  border-left-color: #d97706;
}

.job-card-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.job-identity {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
  min-width: 0;
}

.job-target {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  font-size: 13.5px;
  color: #172a38;
}

.lock-icon {
  color: #16a34a;
}

.job-time,
.job-duration {
  font-size: 11.5px;
  color: #7c8e9b;
}

.job-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}

.job-summary-strip {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 12px;
  padding: 7px 10px;
  border-radius: 8px;
  background: #f4f8fb;
  font-size: 12px;
  color: #546877;
}

.metric-emerald {
  color: #15803d;
}

.metric-blue {
  color: #1d4ed8;
}

.saved-badge {
  margin-left: auto;
  padding: 2px 8px;
  border-radius: 999px;
  background: #dcfce7;
  color: #166534;
  font-weight: 700;
  font-size: 11.5px;
}

.job-files {
  display: grid;
  gap: 12px;
}

.transfer-file {
  display: grid;
  gap: 7px;
  padding-top: 10px;
  border-top: 1px solid #edf2f6;
}

.transfer-file:first-child {
  padding-top: 0;
  border-top: 0;
}

.transfer-file-top {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 10px;
}

.transfer-file-name {
  min-width: 0;
  flex: 1;
  display: grid;
}

.transfer-file-name strong {
  font-size: 13px;
  color: #1a2d3a;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.transfer-file-name small {
  font-size: 11px;
  color: #8293a0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.transfer-file-stage {
  display: inline-flex;
  align-items: center;
  gap: 8px;
  flex: 0 0 auto;
  font-size: 12px;
  color: #1e3240;
}

.stage-pill {
  padding: 2px 7px;
  border-radius: 5px;
  background: #eef3f7;
  color: #465c6c;
  font-size: 11px;
  font-weight: 600;
}

.stage-pill.stage-uploading {
  background: #e0edff;
  color: #1d4ed8;
}

.stage-pill.stage-completed {
  background: #e2f7ea;
  color: #15803d;
}

.stage-pill.stage-failed {
  background: #fde8e8;
  color: #b91c1c;
}

.stage-pill.stage-cancelled {
  background: #fef3c7;
  color: #b45309;
}

.segmented-bar {
  height: 8px;
  border-radius: 999px;
  background: #e7eef4;
  overflow: hidden;
  display: flex;
}

.segmented-bar.failed {
  background: #fae2e2;
}

.seg-matched {
  height: 100%;
  background: linear-gradient(90deg, #16a34a, #22c55e);
  transition: width 220ms ease;
}

.seg-uploaded {
  height: 100%;
  background: linear-gradient(90deg, #2563eb, #3b82f6);
  transition: width 220ms ease;
}

.file-metrics {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.metric-chip {
  padding: 2px 7px;
  border-radius: 5px;
  background: #f2f6f9;
  color: #506372;
  font-size: 11px;
  font-weight: 500;
  font-variant-numeric: tabular-nums;
}

.metric-chip.emerald {
  background: #ebf9f0;
  color: #166534;
}

.metric-chip.blue {
  background: #eaf2ff;
  color: #1e40af;
}

.metric-chip.saved {
  background: #dcfce7;
  color: #15803d;
  font-weight: 700;
}

.jobs-empty-card {
  padding: 48px 24px;
  border: 1px dashed #cfdce6;
  border-radius: 12px;
  background: rgba(255, 255, 255, 0.72);
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  text-align: center;
  gap: 8px;
  color: #637685;
}

.jobs-empty-icon {
  color: #93a7b6;
}

.jobs-empty-card strong {
  font-size: 14.5px;
  color: #243847;
}

.jobs-empty-card p {
  margin: 0;
  max-width: 380px;
  font-size: 12.5px;
  line-height: 1.65;
  color: #7c8e9b;
}

.server-two-col {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 14px;
  align-items: start;
}

.threshold-val {
  color: #1d4ed8;
  font-size: 13px;
}

.modal-footer-actions {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

@media (max-width: 960px) {
  .client-layout,
  .server-two-col {
    grid-template-columns: 1fr;
  }
}

@media (max-width: 640px) {
  .target-row,
  .two-col,
  .server-listen-row {
    grid-template-columns: 1fr;
  }

  .transfer-topbar {
    padding: 10px 12px;
  }

  .panel-card {
    padding: 14px;
  }

  .saved-badge {
    margin-left: 0;
  }

  .preset-chip button {
    width: 28px;
    height: 28px;
  }
}
</style>
