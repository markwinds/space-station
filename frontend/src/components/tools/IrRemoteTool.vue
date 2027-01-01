<template>
  <div class="ir-page">
    <!-- ==================== INLINE SUB-VIEWS (Mobile-Friendly, No Floating Modals) ==================== -->

    <!-- Sub-view: Bind Remote from Library -->
    <div v-if="subView === 'bind'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="subView = null">← 返回</button>
        <div class="subview-title">为「{{ activeDevice?.name || "" }}」添加遥控器</div>
      </div>
      <div class="form-stack">
        <div class="field">
          <label class="field-label">从公用遥控器库选择模板（支持搜索）</label>
          <n-select v-model:value="bindForm.templateId" filterable :options="sortedTemplateOptions" />
        </div>
        <div class="field">
          <label class="field-label">本设备显示名称（可选，留空用模板名）</label>
          <n-input v-model:value="bindForm.customName" placeholder="例如：主卧空调、客厅电视" />
        </div>
        <div class="subview-footer">
          <n-button block type="primary" :loading="bindingSaving" @click="handleBindTemplate">确认添加</n-button>
        </div>
      </div>
    </div>

    <!-- Sub-view: Copy AC State -->
    <div v-else-if="subView === 'copy'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="subView = null">← 返回</button>
        <div class="subview-title">复制空调状态到其他设备</div>
      </div>
      <div class="form-stack">
        <div class="field">
          <label class="field-label">目标设备遥控器</label>
          <n-select
            v-model:value="copyForm.targetBindingId"
            filterable
            :options="otherAcBindings.map((b) => ({ label: `${deviceNameByMac(b.deviceMac)} - ${b.name}`, value: b.id }))"
          />
        </div>
        <div class="field">
          <n-checkbox v-model:checked="copyForm.alsoSend">复制后立即向目标设备发射红外</n-checkbox>
        </div>
        <div class="subview-footer">
          <n-button block type="primary" :loading="copyingState" @click="handleCopyState">确认复制</n-button>
        </div>
      </div>
    </div>

    <!-- Sub-view: Create Remote Template -->
    <div v-else-if="subView === 'createTpl'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="subView = null">← 返回</button>
        <div class="subview-title">新建公用遥控器模板</div>
      </div>
      <div class="form-stack">
        <div class="field">
          <label class="field-label">模板名称</label>
          <n-input v-model:value="tplForm.name" placeholder="例如：康佳电视、小米电视、格力电风扇" />
        </div>
        <div class="field">
          <label class="field-label">遥控器类型</label>
          <div class="seg-2">
            <button type="button" class="seg-btn" :class="{ active: tplForm.kind === 'custom' }" @click="tplForm.kind = 'custom'">
              通用自定义按键
            </button>
            <button type="button" class="seg-btn" :class="{ active: tplForm.kind === 'ac' }" @click="tplForm.kind = 'ac'">
              空调面板
            </button>
          </div>
        </div>
        <div v-if="tplForm.kind === 'ac'" class="field">
          <label class="field-label">空调品牌 / 协议（A-Z 排序，支持中英文搜索）</label>
          <n-select v-model:value="tplForm.protocol" filterable :options="acProtocolOptions" />
        </div>
        <div class="subview-footer">
          <n-button block type="primary" :loading="creatingTpl" @click="handleCreateTemplate">创建模板</n-button>
        </div>
      </div>
    </div>

    <!-- Sub-view: Add / Save Button to Template -->
    <div v-else-if="subView === 'addBtn'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="subView = null">← 返回</button>
        <div class="subview-title">保存按键到遥控器模板</div>
      </div>
      <div class="form-stack">
        <div class="field">
          <label class="field-label">目标模板（空调模板也可挂扩展键）</label>
          <n-select v-model:value="btnForm.templateId" filterable :options="sortedTemplateOptions" />
        </div>

        <div class="field">
          <label class="field-label">按键名称</label>
          <n-input v-model:value="btnForm.label" placeholder="例如：电源、返回、静音、辅热" />
        </div>

        <div class="field">
          <label class="field-label">按钮大小（3 列网格）</label>
          <div class="seg-3">
            <button type="button" class="seg-btn" :class="{ active: btnForm.span === 1 }" @click="btnForm.span = 1">小 (1格)</button>
            <button type="button" class="seg-btn" :class="{ active: btnForm.span === 2 }" @click="btnForm.span = 2">中 (2格)</button>
            <button type="button" class="seg-btn" :class="{ active: btnForm.span === 3 }" @click="btnForm.span = 3">大 (通栏)</button>
          </div>
        </div>

        <div class="field">
          <label class="field-label">按钮颜色</label>
          <div class="seg-5">
            <button
              v-for="c in btnColorOptions"
              :key="c.value"
              type="button"
              class="seg-btn"
              :class="{ active: btnForm.color === c.value }"
              @click="btnForm.color = c.value"
            >
              {{ c.label }}
            </button>
          </div>
        </div>

        <div class="field">
          <label class="field-label">图标（可选）</label>
          <div class="icon-picker">
            <button
              v-for="ic in btnIconChoices"
              :key="ic.value"
              type="button"
              class="icon-opt"
              :class="{ active: btnForm.icon === ic.value }"
              :title="ic.tip"
              @click="btnForm.icon = ic.value"
            >
              {{ ic.label }}
            </button>
          </div>
        </div>

        <div class="field">
          <label class="field-label">发送类型</label>
          <div class="seg-2">
            <button type="button" class="seg-btn" :class="{ active: btnForm.type === 'raw' }" @click="btnForm.type = 'raw'">
              Raw 原始波形
            </button>
            <button type="button" class="seg-btn" :class="{ active: btnForm.type === 'key' }" @click="btnForm.type = 'key'">
              标准协议码
            </button>
          </div>
        </div>

        <template v-if="btnForm.type === 'key'">
          <div class="field">
            <label class="field-label">协议</label>
            <n-select v-model:value="btnForm.protocol" filterable :options="keyProtocolOptions" />
          </div>
          <div class="field">
            <label class="field-label">十六进制码</label>
            <n-input v-model:value="btnForm.code" placeholder="0x20DF10EF" />
          </div>
          <div class="field">
            <label class="field-label">位数 (bits)</label>
            <n-input-number v-model:value="btnForm.bits" :min="8" :max="128" style="width: 100%" />
          </div>
        </template>
        <template v-else>
          <div class="field">
            <label class="field-label">载波频率 (kHz)</label>
            <n-input-number v-model:value="btnForm.freqKhz" :min="20" :max="60" style="width: 100%" />
          </div>
          <div class="field">
            <label class="field-label">微秒脉冲数组（逗号分隔）</label>
            <n-input v-model:value="btnForm.timingsText" type="textarea" :rows="4" placeholder="9000, 4500, 560, ..." />
          </div>
        </template>

        <div class="subview-footer">
          <n-button block type="primary" :loading="savingBtn" @click="handleSaveButton">保存按键</n-button>
        </div>
      </div>
    </div>

    <!-- Sub-view: Rename Device -->
    <div v-else-if="subView === 'renameDev'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="subView = null">← 返回</button>
        <div class="subview-title">修改设备别名</div>
      </div>
      <div class="form-stack">
        <div class="field">
          <label class="field-label">设备 MAC（唯一标识）</label>
          <n-input :value="renameForm.deviceId" disabled />
        </div>
        <div class="field">
          <label class="field-label">显示别名</label>
          <n-input v-model:value="renameForm.alias" placeholder="例如：客厅、主卧、书房" @keyup.enter="handleRenameDevice" />
        </div>
        <div class="subview-footer">
          <n-button block type="primary" :loading="renamingDevice" @click="handleRenameDevice">保存别名</n-button>
        </div>
      </div>
    </div>

    <!-- ==================== MAIN 3-TAB INTERFACE ==================== -->
    <template v-else>
      <div class="ir-main-tabs">
        <button class="main-tab" :class="{ active: activeTab === 'control' }" @click="activeTab = 'control'">
          遥控操作
        </button>
        <button class="main-tab" :class="{ active: activeTab === 'library' }" @click="activeTab = 'library'">
          遥控器库 ({{ templates.length }})
        </button>
        <button class="main-tab" :class="{ active: activeTab === 'devices' }" @click="activeTab = 'devices'">
          设备 ({{ onlineDevicesCount }}/{{ devices.length }})
        </button>
      </div>

      <!-- ==================== TAB 1: CONTROL ==================== -->
      <template v-if="activeTab === 'control'">
        <div class="ir-card ir-strip-card">
          <div class="h-scroll">
            <button
              v-for="dev in devices"
              :key="dev.deviceId"
              class="ir-device-pill"
              :class="{ online: dev.online, offline: !dev.online, active: selectedDeviceId === dev.deviceId }"
              @click="selectedDeviceId = dev.deviceId"
            >
              <span class="dot" />
              <span class="name">{{ dev.name || dev.mac || dev.deviceId }}</span>
              <span v-if="dev.learnMode" class="learn-pill">学习中</span>
              <span
                v-else-if="dev.online && dev.rssi"
                class="signal-inline"
                :class="getSignalInfo(dev.rssi).levelClass"
                :title="`Wi-Fi 信号${getSignalInfo(dev.rssi).label} (${dev.rssi} dBm)`"
              >
                <svg class="signal-bars" viewBox="0 0 16 12" aria-hidden="true">
                  <rect x="0" y="9" width="2.8" height="3" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 1 }" />
                  <rect x="4.4" y="6.5" width="2.8" height="5.5" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 2 }" />
                  <rect x="8.8" y="3.5" width="2.8" height="8.5" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 3 }" />
                  <rect x="13.2" y="0.5" width="2.8" height="11.5" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 4 }" />
                </svg>
                <span class="signal-val">{{ dev.rssi }}dBm</span>
              </span>
              <span v-else-if="!dev.online" class="meta">离线</span>
            </button>
            <div v-if="devices.length === 0" class="ir-device-pill offline">
              <span class="dot" />
              <span>暂无 ESP32 设备，插电连网后将自动出现</span>
            </div>
          </div>
        </div>

        <div v-if="activeDevice" class="ir-remote-tabs-wrap">
          <div class="h-scroll">
            <button
              v-for="bnd in deviceBindings"
              :key="bnd.id"
              class="ir-tab"
              :class="{ active: bnd.id === activeBinding?.id }"
              @click="activeBindingId = bnd.id"
            >
              <span>{{ bnd.name }}</span>
              <span class="tab-proto">{{ bnd.protocol.toUpperCase() }}</span>
            </button>
            <button class="ir-tab add-tab" @click="openBindView">+ 添加遥控器</button>
          </div>
        </div>

        <div v-if="activeDevice && !activeBinding" class="ir-card ir-empty-card">
          <div class="ir-empty">「{{ activeDevice.name }}」还没有绑定遥控器。</div>
          <n-button type="primary" size="small" @click="openBindView">从公用遥控器库添加</n-button>
        </div>

        <!-- AC Remote Panel -->
        <div v-if="activeBinding && activeBinding.kind === 'ac'" class="ir-card ir-ac-panel">
          <div class="ac-header">
            <div class="ac-header-left">
              <div class="ac-title">{{ activeBinding.name }}</div>
              <div class="ac-subtitle">
                {{ activeDevice?.name }} · {{ activeBinding.protocol.toUpperCase() }}
                <span v-if="activeBinding.protocol === 'gree'">({{ acState.model.toUpperCase() }})</span>
              </div>
            </div>
            <div class="ac-header-actions">
              <n-button v-if="otherAcBindings.length > 0" size="tiny" secondary @click="openCopyStateView">
                复制状态
              </n-button>
              <n-popconfirm @positive-click="handleUnbind(activeBinding.id)">
                <template #trigger>
                  <n-button size="tiny" quaternary type="error">移除</n-button>
                </template>
                从「{{ activeDevice?.name }}」移除此遥控器？
              </n-popconfirm>
            </div>
          </div>

          <div
            class="ac-screen"
            :class="{
              off: !acState.power,
              heat: acState.power && acState.mode === 'heat',
              cool: acState.power && acState.mode === 'cool',
            }"
          >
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

          <div class="ac-primary-controls">
            <button
              class="ac-circle-btn"
              :class="{ on: acState.power }"
              :disabled="sending"
              @click="sendAcPatch({ power: !acState.power })"
            >
              {{ acState.power ? "关机" : "开机" }}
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
                睡眠
              </button>
              <button class="ac-chip" :class="{ active: acState.quiet }" :disabled="sending" @click="sendAcPatch({ quiet: !acState.quiet })">
                静音
              </button>
            </div>
          </div>

          <div v-if="activeBinding.buttons.length > 0" class="ac-section">
            <div class="ac-section-title">扩展按键（来自遥控器库）</div>
            <div class="custom-btn-grid">
              <button
                v-for="btn in activeBinding.buttons"
                :key="btn.id"
                class="custom-btn-trigger compact"
                :class="[`color-${btn.color || 'default'}`]"
                :style="{ gridColumn: `span ${btn.span || 1}` }"
                :disabled="sending"
                @click="handleSendCustomButton(btn)"
              >
                <span class="custom-btn-label">
                  <span v-if="btn.icon" class="btn-icon">{{ btn.icon }}</span>{{ btn.label }}
                </span>
              </button>
            </div>
          </div>
        </div>

        <!-- Custom Remote Panel -->
        <div v-else-if="activeBinding && activeBinding.kind === 'custom'" class="ir-card">
          <div class="ac-header">
            <div class="ac-header-left">
              <div class="ac-title">{{ activeBinding.name }}</div>
              <div class="ac-subtitle">{{ activeDevice?.name }} · {{ activeBinding.buttons.length }} 个按键</div>
            </div>
            <div class="ac-header-actions">
              <n-button size="tiny" secondary @click="openManualAddButton(activeBinding.templateId)">+ 按键</n-button>
              <n-popconfirm @positive-click="handleUnbind(activeBinding.id)">
                <template #trigger>
                  <n-button size="tiny" quaternary type="error">移除</n-button>
                </template>
                从「{{ activeDevice?.name }}」移除此遥控器？
              </n-popconfirm>
            </div>
          </div>

          <div v-if="activeBinding.buttons.length === 0" class="ir-empty">
            此模板暂无按键，可点击右上角「+ 按键」或前往「遥控器库」学习抓包录入。
          </div>
          <div v-else class="custom-btn-grid">
            <button
              v-for="btn in activeBinding.buttons"
              :key="btn.id"
              class="custom-btn-trigger"
              :class="[`color-${btn.color || 'default'}`]"
              :style="{ gridColumn: `span ${btn.span || 1}` }"
              :disabled="sending"
              @click="handleSendCustomButton(btn)"
            >
              <span class="custom-btn-label">
                <span v-if="btn.icon" class="btn-icon">{{ btn.icon }}</span>{{ btn.label }}
              </span>
              <span class="custom-btn-meta">
                {{ btn.type === "raw" ? `RAW ${btn.freqKhz || 38}kHz` : `${btn.protocol.toUpperCase()} ${btn.code}` }}
              </span>
            </button>
          </div>
        </div>
      </template>

      <!-- ==================== TAB 2: REMOTE LIBRARY & LEARNING ==================== -->
      <template v-else-if="activeTab === 'library'">
        <div class="ir-card">
          <div class="section-header">
            <div class="section-title">
              云端红外学习 / 协议识别
              <span v-if="learnDevice?.learnMode" class="learn-live">● 正在监听 {{ learnDevice.name }}</span>
            </div>
            <div class="inline-actions">
              <n-select
                v-if="onlineDevices.length > 0"
                v-model:value="learnDeviceId"
                size="tiny"
                style="width: 120px"
                :options="onlineDevices.map((d) => ({ label: d.name, value: d.deviceId }))"
              />
              <n-button
                size="small"
                :type="learnDevice?.learnMode ? 'warning' : 'primary'"
                secondary
                :disabled="!learnDevice"
                @click="handleToggleLearn"
              >
                {{ learnDevice?.learnMode ? "关闭学习" : "开启学习" }}
              </n-button>
            </div>
          </div>

          <div v-if="captures.length === 0" class="ir-empty">
            开启学习后，对着 ESP32 的红外接收头（GPIO 5）按任意遥控器；原始脉冲会上传至 dd 云端（内置 110+ 协议 + 康佳 + 自动分析）解码，并打印完整数据与时间戳。
          </div>
          <div v-else class="capture-list">
            <div v-for="(cap, idx) in captures" :key="idx" class="capture-item capture-item-full">
              <div class="capture-top">
                <div class="capture-info">
                  <div class="capture-proto">
                    <span class="capture-time">{{ formatTime(cap.capturedAt || "") }}</span>
                    <strong>{{ cap.protocol || "UNKNOWN" }}</strong>
                    <span v-if="cap.code"> · {{ cap.code }} ({{ cap.bits || 0 }}b)</span>
                    <span v-if="cap.timings?.length"> · {{ cap.timings.length }}段</span>
                  </div>
                  <div v-if="cap.description" class="capture-desc">{{ cap.description }}</div>
                </div>
                <div class="capture-actions">
                  <n-button size="tiny" quaternary @click="copyCaptureData(cap)">复制</n-button>
                  <n-button size="tiny" secondary @click="handleReplayCapture(cap)">试发</n-button>
                  <n-button size="tiny" type="primary" secondary @click="openSaveCapture(cap)">存为按键</n-button>
                </div>
              </div>
              <pre class="capture-raw">{{ formatCaptureDump(cap) }}</pre>
            </div>
          </div>
        </div>

        <div class="ir-card">
          <div class="section-header">
            <div class="section-title">公用遥控器模板库</div>
            <div class="inline-actions">
              <n-button size="tiny" secondary :type="tplSortAlpha ? 'primary' : 'default'" @click="tplSortAlpha = !tplSortAlpha">
                {{ tplSortAlpha ? "A-Z" : "默认" }}
              </n-button>
              <n-button size="small" type="primary" secondary @click="openCreateTplView">+ 新建</n-button>
            </div>
          </div>

          <div class="tpl-search-bar">
            <n-input v-model:value="tplSearch" size="small" clearable placeholder="搜索遥控器名称或协议（如：格力 / 康佳 / 三菱 / NEC）" />
          </div>

          <div v-if="filteredTemplates.length === 0" class="ir-empty">没有匹配的遥控器模板</div>
          <div v-else class="tpl-list">
            <div v-for="tpl in filteredTemplates" :key="tpl.id" class="tpl-item">
              <div class="tpl-main">
                <div class="tpl-name">
                  <span>{{ tpl.name }}</span>
                  <span class="tpl-badge">{{ tpl.kind === "ac" ? "空调" : "自定义" }}</span>
                  <span class="tpl-badge proto">{{ tpl.protocol.toUpperCase() }}</span>
                </div>
                <div class="tpl-sub">
                  {{ tpl.buttons.length }} 个按键 · 已绑定 {{ countTemplateBindings(tpl.id) }} 台设备
                </div>
                <div v-if="tpl.buttons.length > 0" class="tpl-btn-tags">
                  <span v-for="btn in tpl.buttons" :key="btn.id" class="tpl-btn-chip">
                    <span v-if="btn.icon">{{ btn.icon }}</span>
                    {{ btn.label }}
                    <n-popconfirm @positive-click="handleDeleteTemplateButton(tpl.id, btn.id)">
                      <template #trigger>
                        <button class="chip-x">×</button>
                      </template>
                      确认删除按键「{{ btn.label }}」？
                    </n-popconfirm>
                  </span>
                </div>
              </div>
              <div class="tpl-actions">
                <n-button size="tiny" secondary @click="openManualAddButton(tpl.id)">+ 按键</n-button>
                <n-popconfirm v-if="!tpl.isBuiltin" @positive-click="handleDeleteTemplate(tpl.id)">
                  <template #trigger>
                    <n-button size="tiny" quaternary type="error">删除</n-button>
                  </template>
                  删除模板「{{ tpl.name }}」及其所有设备绑定？
                </n-popconfirm>
              </div>
            </div>
          </div>
        </div>
      </template>

      <!-- ==================== TAB 3: DEVICES & LOGS ==================== -->
      <template v-else>
        <div class="ir-card">
          <div class="section-header">
            <div class="section-title">ESP32 红外设备（按 MAC 唯一标识）</div>
          </div>
          <div v-if="devices.length === 0" class="ir-empty">暂无已注册设备</div>
          <div v-else class="device-mgr-list">
            <div v-for="(dev, idx) in devices" :key="dev.deviceId" class="device-mgr-row">
              <div class="device-mgr-info">
                <div class="device-mgr-title">
                  <span class="status-dot" :class="{ online: dev.online }" />
                  <strong>{{ dev.name }}</strong>
                  <span class="meta-pill" :class="{ 'pill-online': dev.online }">{{ dev.online ? "在线" : "离线" }}</span>
                  <span v-if="dev.learnMode" class="learn-pill">学习中</span>
                  <span
                    v-if="dev.online && dev.rssi"
                    class="meta-pill signal-pill"
                    :class="getSignalInfo(dev.rssi).levelClass"
                    :title="`Wi-Fi 信号${getSignalInfo(dev.rssi).label} (${dev.rssi} dBm)`"
                  >
                    <svg class="signal-bars" viewBox="0 0 16 12" aria-hidden="true">
                      <rect x="0" y="9" width="2.8" height="3" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 1 }" />
                      <rect x="4.4" y="6.5" width="2.8" height="5.5" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 2 }" />
                      <rect x="8.8" y="3.5" width="2.8" height="8.5" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 3 }" />
                      <rect x="13.2" y="0.5" width="2.8" height="11.5" rx="0.9" :class="{ on: getSignalInfo(dev.rssi).bars >= 4 }" />
                    </svg>
                    <span>{{ getSignalInfo(dev.rssi).label }} · {{ dev.rssi }} dBm</span>
                  </span>
                  <span v-if="dev.firmware" class="meta-pill">v{{ dev.firmware }}</span>
                </div>
                <div class="device-mgr-sub">
                  MAC: {{ dev.mac || dev.deviceId }}
                  <span v-if="dev.ip"> · IP: {{ dev.ip }}</span>
                </div>
              </div>
              <div class="device-mgr-actions">
                <n-button
                  v-if="dev.online"
                  size="tiny"
                  :type="dev.learnMode ? 'warning' : 'default'"
                  secondary
                  @click="handleToggleDeviceLearn(dev)"
                >
                  {{ dev.learnMode ? "停学习" : "学习" }}
                </n-button>
                <n-button size="tiny" secondary :disabled="!dev.online || sending" @click="handleTestLed(dev.deviceId)">闪灯</n-button>
                <n-button size="tiny" secondary @click="openRenameDeviceView(dev)">改名</n-button>
                <n-button size="tiny" secondary :disabled="idx === 0 || savingOrder" @click="moveDevice(idx, 0)">置顶</n-button>
                <n-button size="tiny" secondary :disabled="idx === 0 || savingOrder" @click="moveDevice(idx, idx - 1)">↑</n-button>
                <n-button size="tiny" secondary :disabled="idx === devices.length - 1 || savingOrder" @click="moveDevice(idx, idx + 1)">↓</n-button>
                <n-popconfirm @positive-click="handleDeleteDevice(dev.deviceId)">
                  <template #trigger>
                    <n-button size="tiny" quaternary type="error">删除</n-button>
                  </template>
                  删除设备「{{ dev.name }}」及其绑定状态？
                </n-popconfirm>
              </div>
            </div>
          </div>
        </div>

        <div class="ir-card">
          <div class="section-header">
            <div class="section-title">收发与识别日志（最近 {{ logs.length }} 条）</div>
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
      </template>
    </template>
  </div>
</template>

<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import {
  NButton,
  NCheckbox,
  NInput,
  NInputNumber,
  NPopconfirm,
  NSelect,
  useMessage,
} from "naive-ui";
import {
  addIrTemplateButton,
  bindIrTemplate,
  clearIrLogs,
  copyIrBindingState,
  createIrTemplate,
  deleteIrBinding,
  deleteIrDevice,
  deleteIrTemplate,
  deleteIrTemplateButton,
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
  type IrDeviceBinding,
  type IrDeviceInfo,
  type IrLogEntry,
  type IrRemoteTemplate,
} from "@/api";

const message = useMessage();

type SubView = null | "bind" | "copy" | "createTpl" | "addBtn" | "renameDev";
const subView = ref<SubView>(null);

const activeTab = ref<"control" | "library" | "devices">("control");
const devices = ref<IrDeviceInfo[]>([]);
const templates = ref<IrRemoteTemplate[]>([]);
const bindings = ref<IrDeviceBinding[]>([]);
const logs = ref<IrLogEntry[]>([]);
const captures = ref<IrCapturePayload[]>([]);

const selectedDeviceId = ref<string>("");
const activeBindingId = ref<string>("");
const learnDeviceId = ref<string>("");
const tplSearch = ref<string>("");
const tplSortAlpha = ref<boolean>(false);
const sending = ref(false);
const savingOrder = ref(false);

const bindingSaving = ref(false);
const bindForm = reactive({ templateId: "", customName: "" });

const copyingState = ref(false);
const copyForm = reactive({ targetBindingId: "", alsoSend: true });

const creatingTpl = ref(false);
const tplForm = reactive({ name: "", kind: "custom" as "ac" | "custom", protocol: "gree" });

const savingBtn = ref(false);
const btnForm = reactive({
  templateId: "",
  label: "",
  type: "raw" as "key" | "raw",
  protocol: "nec",
  code: "",
  bits: 32,
  freqKhz: 38,
  timingsText: "",
  span: 1,
  icon: "",
  color: "default",
});

const renamingDevice = ref(false);
const renameForm = reactive({ deviceId: "", alias: "" });

const btnColorOptions = [
  { label: "默认", value: "default" },
  { label: "蓝", value: "blue" },
  { label: "红", value: "red" },
  { label: "橙", value: "orange" },
  { label: "绿", value: "green" },
];

const btnIconChoices = [
  { label: "无", value: "", tip: "无图标" },
  { label: "⏻", value: "⏻", tip: "电源" },
  { label: "🔙", value: "🔙", tip: "返回" },
  { label: "🏠", value: "🏠", tip: "主页" },
  { label: "☰", value: "☰", tip: "菜单" },
  { label: "⚙️", value: "⚙️", tip: "设置" },
  { label: "❌", value: "❌", tip: "退出" },
  { label: "📺", value: "📺", tip: "信号源/TV" },
  { label: "🔍", value: "🔍", tip: "搜索" },
  { label: "ℹ️", value: "ℹ️", tip: "信息" },
  { label: "⬆️", value: "⬆️", tip: "上" },
  { label: "⬇️", value: "⬇️", tip: "下" },
  { label: "⬅️", value: "⬅️", tip: "左" },
  { label: "➡️", value: "➡️", tip: "右" },
  { label: "⏺", value: "⏺", tip: "确认/OK" },
  { label: "🔊", value: "🔊", tip: "音量+" },
  { label: "🔉", value: "🔉", tip: "音量-" },
  { label: "🔇", value: "🔇", tip: "静音" },
  { label: "⏯", value: "⏯", tip: "播放/暂停" },
  { label: "⏮", value: "⏮", tip: "上一曲/频道-" },
  { label: "⏭", value: "⏭", tip: "下一曲/频道+" },
  { label: "⏪", value: "⏪", tip: "快退" },
  { label: "⏩", value: "⏩", tip: "快进" },
  { label: "📡", value: "📡", tip: "频道" },
  { label: "❄️", value: "❄️", tip: "制冷" },
  { label: "🔥", value: "🔥", tip: "制热/辅热" },
  { label: "💧", value: "💧", tip: "除湿" },
  { label: "🌀", value: "🌀", tip: "风速/风扇" },
  { label: "↕️", value: "↕️", tip: "上下扫风" },
  { label: "↔️", value: "↔️", tip: "左右扫风" },
  { label: "🌙", value: "🌙", tip: "睡眠" },
  { label: "🤫", value: "🤫", tip: "静音运行" },
  { label: "⚡", value: "⚡", tip: "强力" },
  { label: "💡", value: "💡", tip: "灯光" },
  { label: "⏱", value: "⏱", tip: "定时" },
  { label: "✨", value: "✨", tip: "自清洁" },
];

const modeOptions: { label: string; value: IrAcMode }[] = [
  { label: "制冷", value: "cool" },
  { label: "制热", value: "heat" },
  { label: "除湿", value: "dry" },
  { label: "送风", value: "fan" },
  { label: "自动", value: "auto" },
];
const modeLabelMap: Record<IrAcMode, string> = { cool: "制冷", heat: "制热", dry: "除湿", fan: "送风", auto: "自动" };
const fanOptions: { label: string; value: IrAcFan }[] = [
  { label: "自动", value: "auto" },
  { label: "1档", value: "1" },
  { label: "2档", value: "2" },
  { label: "3档", value: "3" },
  { label: "4档", value: "4" },
  { label: "5档", value: "5" },
];
const fanLabelMap: Record<IrAcFan, string> = {
  auto: "自动", low: "低风", mid: "中风", high: "高风",
  "1": "1档", "2": "2档", "3": "3档", "4": "4档", "5": "5档",
};

const acProtocolOptions = [
  { label: "Carrier 开利空调 (CARRIER_AC64)", value: "carrier_ac64" },
  { label: "Coolix / 美的系 (COOLIX)", value: "coolix" },
  { label: "Daikin 大金空调 (DAIKIN)", value: "daikin" },
  { label: "Delonghi 德龙空调 (DELONGHI_AC)", value: "delonghi_ac" },
  { label: "Electra 空调 (ELECTRA_AC)", value: "electra_ac" },
  { label: "Fujitsu 富士通空调 (FUJITSU_AC)", value: "fujitsu_ac" },
  { label: "Gree 格力空调 - YAP0F20 128位 (KELVINATOR)", value: "kelvinator" },
  { label: "Gree 格力空调 - 通用 64位 (GREE)", value: "gree" },
  { label: "Haier 海尔空调 (HAIER_AC)", value: "haier" },
  { label: "Haier 海尔空调 176位 (HAIER_AC176)", value: "haier_ac176" },
  { label: "Hitachi 日立空调 (HITACHI_AC)", value: "hitachi_ac" },
  { label: "Kelon 科龙 / 海信空调 (KELON)", value: "kelon" },
  { label: "LG 空调 (LG)", value: "lg" },
  { label: "Midea 美的空调 (MIDEA)", value: "midea" },
  { label: "Mitsubishi 三菱电机空调 (MITSUBISHI_AC)", value: "mitsubishi_ac" },
  { label: "Mitsubishi Heavy 三菱重工 (MITSUBISHI_HEAVY_152)", value: "mitsubishi_heavy_152" },
  { label: "Panasonic 松下空调 (PANASONIC_AC)", value: "panasonic" },
  { label: "Samsung 三星空调 (SAMSUNG_AC)", value: "samsung_ac" },
  { label: "Sharp 夏普空调 (SHARP_AC)", value: "sharp_ac" },
  { label: "TCL 空调 112位 (TCL112AC)", value: "tcl" },
  { label: "Toshiba 东芝空调 (TOSHIBA_AC)", value: "toshiba_ac" },
  { label: "Whirlpool 惠而浦空调 (WHIRLPOOL_AC)", value: "whirlpool_ac" },
].sort((a, b) => a.label.localeCompare(b.label, "en"));

const keyProtocolOptions = [
  { label: "NEC", value: "nec" },
  { label: "Sony", value: "sony" },
  { label: "Samsung", value: "samsung" },
  { label: "LG", value: "lg" },
  { label: "RC5", value: "rc5" },
  { label: "RC6", value: "rc6" },
  { label: "Panasonic", value: "panasonic" },
];

const onlineDevices = computed(() => devices.value.filter((d) => d.online));
const onlineDevicesCount = computed(() => onlineDevices.value.length);

const filteredTemplates = computed(() => {
  const q = tplSearch.value.trim().toLowerCase();
  let list = templates.value;
  if (q) {
    list = list.filter(
      (t) =>
        t.name.toLowerCase().includes(q) ||
        t.protocol.toLowerCase().includes(q) ||
        (t.model || "").toLowerCase().includes(q),
    );
  }
  if (tplSortAlpha.value) {
    return [...list].sort((a, b) => a.name.localeCompare(b.name, "zh-CN"));
  }
  return list;
});

const sortedTemplateOptions = computed(() =>
  [...templates.value]
    .sort((a, b) => a.name.localeCompare(b.name, "zh-CN"))
    .map((t) => ({ label: `${t.name} [${t.kind === "ac" ? "空调" : "自定义"} · ${t.protocol.toUpperCase()}]`, value: t.id })),
);

const activeDevice = computed(() => devices.value.find((d) => d.deviceId === selectedDeviceId.value) ?? devices.value[0] ?? null);
const learnDevice = computed(() => onlineDevices.value.find((d) => d.deviceId === learnDeviceId.value) ?? onlineDevices.value[0] ?? null);

const deviceBindings = computed(() => {
  if (!activeDevice.value) return [];
  return bindings.value.filter((b) => b.deviceMac === activeDevice.value!.deviceId);
});

const activeBinding = computed(() => {
  return deviceBindings.value.find((b) => b.id === activeBindingId.value) ?? deviceBindings.value[0] ?? null;
});

const otherAcBindings = computed(() => {
  if (!activeBinding.value || activeBinding.value.kind !== "ac") return [];
  return bindings.value.filter((b) => b.kind === "ac" && b.id !== activeBinding.value!.id);
});

const acState = computed<IrAcState>(() => {
  return (
    activeBinding.value?.state ?? {
      power: false, mode: "cool", temp: 26, fan: "auto",
      swingV: true, swingH: false, turbo: false, light: true, sleep: false, quiet: false, model: "yap0f",
    }
  );
});

watch(selectedDeviceId, () => {
  const first = deviceBindings.value[0];
  activeBindingId.value = first ? first.id : "";
});

function deviceNameByMac(mac: string) {
  return devices.value.find((d) => d.deviceId === mac)?.name || mac;
}

function countTemplateBindings(tplId: string) {
  return bindings.value.filter((b) => b.templateId === tplId).length;
}

function formatTime(iso: string) {
  try {
    return iso ? new Date(iso).toLocaleTimeString("zh-CN", { hour12: false }) : "";
  } catch {
    return iso;
  }
}

function formatCaptureDump(cap: IrCapturePayload) {
  const lines: string[] = [];
  if (cap.protocol && cap.protocol !== "UNKNOWN") {
    lines.push(`协议: ${cap.protocol} | 位数: ${cap.bits || 0} | 频率: ${cap.freqKhz || 38}kHz`);
    if (cap.code) lines.push(`编码: ${cap.code}`);
    if (cap.acState) lines.push(`解析状态: ${JSON.stringify(cap.acState)}`);
  } else {
    lines.push(`协议: UNKNOWN | 频率: ${cap.freqKhz || 38}kHz | 脉冲段数: ${cap.timings?.length || 0}`);
  }
  if (cap.timings && cap.timings.length > 0) {
    lines.push(`原始脉冲(µs): [${cap.timings.join(", ")}]`);
  }
  return lines.join("\n");
}

async function copyCaptureData(cap: IrCapturePayload) {
  try {
    await navigator.clipboard.writeText(JSON.stringify(cap, null, 2));
    message.success("已复制完整抓包数据");
  } catch {
    message.warning("复制失败，请手动选中文本框复制");
  }
}

let ws: WebSocket | null = null;
let wsReconnectTimer: number | null = null;
let wsPingTimer: number | null = null;
let unmounted = false;

async function loadState() {
  try {
    const data = await fetchIrState(80);
    devices.value = data.devices || [];
    templates.value = data.templates || [];
    bindings.value = data.bindings || [];
    logs.value = data.logs || [];
    if (!selectedDeviceId.value && devices.value.length > 0) selectedDeviceId.value = devices.value[0].deviceId;
    if (!learnDeviceId.value && onlineDevices.value.length > 0) learnDeviceId.value = onlineDevices.value[0].deviceId;
    if (!activeBindingId.value && deviceBindings.value.length > 0) activeBindingId.value = deviceBindings.value[0].id;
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
      if (socket.readyState === WebSocket.OPEN) socket.send('{"type":"ping"}');
    }, 20000);
  };

  socket.onmessage = (ev) => {
    try {
      const msg = JSON.parse(ev.data);
      if (msg.type === "devices" && Array.isArray(msg.devices)) {
        devices.value = msg.devices;
        if (!selectedDeviceId.value && devices.value.length > 0) selectedDeviceId.value = devices.value[0].deviceId;
        if (!learnDeviceId.value && onlineDevices.value.length > 0) learnDeviceId.value = onlineDevices.value[0].deviceId;
      } else if (msg.type === "templates_changed") {
        if (Array.isArray(msg.templates)) templates.value = msg.templates;
        if (Array.isArray(msg.bindings)) bindings.value = msg.bindings;
      } else if (msg.type === "bindings_changed" && Array.isArray(msg.bindings)) {
        bindings.value = msg.bindings;
      } else if (msg.type === "log" && msg.entry) {
        logs.value = [msg.entry, ...logs.value].slice(0, 80);
      } else if (msg.type === "logs_cleared") {
        logs.value = [];
      } else if (msg.type === "rx_capture" && msg.capture) {
        captures.value = [msg.capture, ...captures.value].slice(0, 20);
        message.info(`云端识别：${msg.capture.protocol || "UNKNOWN"}`);
      } else if (msg.type === "tx_ack" && msg.payload && msg.payload.ok === false) {
        message.error(msg.payload.message || "设备发射失败");
      }
    } catch {
      // ignore
    }
  };

  socket.onclose = () => {
    if (wsPingTimer) {
      window.clearInterval(wsPingTimer);
      wsPingTimer = null;
    }
    if (!unmounted) wsReconnectTimer = window.setTimeout(connectWs, 3000);
  };
}

async function sendAcPatch(patch: Partial<IrAcState>) {
  if (!activeBinding.value) return;
  const nextState: IrAcState = { ...acState.value, ...patch };
  activeBinding.value.state = nextState;
  sending.value = true;
  try {
    const res = await sendIrCommand({
      bindingId: activeBinding.value.id,
      deviceId: activeBinding.value.deviceMac,
      type: "ac",
      protocol: activeBinding.value.protocol,
      state: nextState,
    });
    if (res.binding) {
      const idx = bindings.value.findIndex((b) => b.id === res.binding!.id);
      if (idx >= 0) bindings.value[idx] = res.binding;
    }
    message.success(nextState.power ? `已发送：${modeLabelMap[nextState.mode]} ${nextState.temp}°C` : "已发送：关机");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "发送失败");
  } finally {
    sending.value = false;
  }
}

async function handleSendCustomButton(btn: IrCustomButton) {
  if (!activeBinding.value) return;
  sending.value = true;
  try {
    const payload: Record<string, unknown> = {
      bindingId: activeBinding.value.id,
      deviceId: activeBinding.value.deviceMac,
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

function openBindView() {
  bindForm.templateId = sortedTemplateOptions.value[0]?.value || "";
  bindForm.customName = "";
  subView.value = "bind";
}

async function handleBindTemplate() {
  if (!activeDevice.value || !bindForm.templateId) return;
  bindingSaving.value = true;
  try {
    const res = await bindIrTemplate(activeDevice.value.deviceId, bindForm.templateId, bindForm.customName.trim());
    activeBindingId.value = res.binding.id;
    subView.value = null;
    message.success("已绑定遥控器");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "绑定失败");
  } finally {
    bindingSaving.value = false;
  }
}

async function handleUnbind(bindingId: string) {
  try {
    await deleteIrBinding(bindingId);
    message.success("已移除");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "移除失败");
  }
}

function openCopyStateView() {
  copyForm.targetBindingId = otherAcBindings.value[0]?.id || "";
  copyForm.alsoSend = true;
  subView.value = "copy";
}

async function handleCopyState() {
  if (!activeBinding.value || !copyForm.targetBindingId) return;
  copyingState.value = true;
  try {
    await copyIrBindingState(activeBinding.value.id, copyForm.targetBindingId, copyForm.alsoSend);
    subView.value = null;
    message.success(copyForm.alsoSend ? "已复制状态并下发至目标设备" : "已复制状态");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "复制失败");
  } finally {
    copyingState.value = false;
  }
}

function openCreateTplView() {
  tplForm.name = "";
  tplForm.kind = "custom";
  tplForm.protocol = "gree";
  subView.value = "createTpl";
}

async function handleCreateTemplate() {
  if (!tplForm.name.trim()) {
    message.warning("请输入模板名称");
    return;
  }
  creatingTpl.value = true;
  try {
    await createIrTemplate({
      name: tplForm.name.trim(),
      kind: tplForm.kind,
      protocol: tplForm.kind === "ac" ? tplForm.protocol : "nec",
    });
    subView.value = null;
    message.success("模板已创建");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "创建失败");
  } finally {
    creatingTpl.value = false;
  }
}

async function handleDeleteTemplate(id: string) {
  try {
    await deleteIrTemplate(id);
    message.success("已删除模板");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除失败");
  }
}

function openManualAddButton(templateId: string) {
  btnForm.templateId = templateId || templates.value[0]?.id || "";
  btnForm.label = "";
  btnForm.type = "key";
  btnForm.protocol = "nec";
  btnForm.code = "";
  btnForm.bits = 32;
  btnForm.freqKhz = 38;
  btnForm.timingsText = "";
  btnForm.span = 1;
  btnForm.icon = "";
  btnForm.color = "default";
  subView.value = "addBtn";
}

function openSaveCapture(cap: IrCapturePayload) {
  const defaultCustom = templates.value.find((t) => t.kind === "custom")?.id || templates.value[0]?.id || "";
  btnForm.templateId = defaultCustom;
  btnForm.label = "";
  btnForm.span = 1;
  btnForm.icon = "";
  btnForm.color = "default";
  if (cap.kind === "key" && cap.code && cap.protocol && cap.protocol !== "UNKNOWN") {
    btnForm.type = "key";
    btnForm.protocol = cap.protocol.toLowerCase();
    btnForm.code = cap.code;
    btnForm.bits = cap.bits || 32;
  } else {
    btnForm.type = "raw";
    btnForm.freqKhz = cap.freqKhz || 38;
    btnForm.timingsText = (cap.timings || []).join(", ");
  }
  subView.value = "addBtn";
}

async function handleSaveButton() {
  if (!btnForm.templateId || !btnForm.label.trim()) {
    message.warning("请选择目标模板并输入按键名称");
    return;
  }
  savingBtn.value = true;
  try {
    const common = {
      label: btnForm.label.trim(),
      span: btnForm.span,
      icon: btnForm.icon,
      color: btnForm.color,
    };
    if (btnForm.type === "key") {
      await addIrTemplateButton(btnForm.templateId, {
        ...common,
        type: "key",
        protocol: btnForm.protocol,
        code: btnForm.code.trim(),
        bits: btnForm.bits,
      });
    } else {
      const timings = btnForm.timingsText
        .split(/[\s,]+/)
        .map((s) => Number.parseInt(s, 10))
        .filter((n) => Number.isFinite(n) && n > 0);
      await addIrTemplateButton(btnForm.templateId, {
        ...common,
        type: "raw",
        protocol: "raw",
        freqKhz: btnForm.freqKhz,
        timings,
      });
    }
    subView.value = null;
    message.success("按键已保存到公用模板");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存失败");
  } finally {
    savingBtn.value = false;
  }
}

async function handleDeleteTemplateButton(tplId: string, btnId: string) {
  try {
    await deleteIrTemplateButton(tplId, btnId);
    message.success("按键已删除");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除失败");
  }
}

async function handleToggleLearn() {
  if (!learnDevice.value) return;
  await handleToggleDeviceLearn(learnDevice.value);
}

async function handleToggleDeviceLearn(dev: IrDeviceInfo) {
  try {
    const next = !dev.learnMode;
    await setIrLearnMode(dev.deviceId, next);
    message.success(next ? `已在「${dev.name}」开启学习模式` : `已关闭「${dev.name}」学习模式`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "切换失败");
  }
}

async function handleReplayCapture(cap: IrCapturePayload) {
  sending.value = true;
  try {
    const targetDev = learnDevice.value?.deviceId || activeDevice.value?.deviceId || "";
    if (cap.timings && cap.timings.length > 0) {
      await sendIrCommand({
        deviceId: targetDev,
        type: "raw",
        protocol: cap.protocol || "raw",
        freqKhz: cap.freqKhz || 38,
        timings: cap.timings,
      });
    } else if (cap.code) {
      await sendIrCommand({
        deviceId: targetDev,
        type: "key",
        protocol: (cap.protocol || "nec").toLowerCase(),
        code: cap.code,
        bits: cap.bits || 32,
      });
    }
    message.success("已试发捕获信号");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "试发失败");
  } finally {
    sending.value = false;
  }
}

async function handleTestLed(deviceId: string) {
  sending.value = true;
  try {
    await sendIrCommand({ deviceId, type: "test_led" });
    message.success("已发送闪灯指令");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "发送失败");
  } finally {
    sending.value = false;
  }
}

function openRenameDeviceView(dev: IrDeviceInfo) {
  renameForm.deviceId = dev.mac || dev.deviceId;
  renameForm.alias = dev.name || "";
  subView.value = "renameDev";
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
    subView.value = null;
    message.success("别名已更新");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "修改失败");
  } finally {
    renamingDevice.value = false;
  }
}

async function handleDeleteDevice(deviceId: string) {
  try {
    await deleteIrDevice(deviceId);
    message.success("设备已删除");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除失败");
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

function getSignalInfo(rssi?: number): { bars: number; label: string; levelClass: string } {
  if (typeof rssi !== "number" || rssi === 0) {
    return { bars: 0, label: "无", levelClass: "sig-none" };
  }
  if (rssi >= -55) {
    return { bars: 4, label: "强", levelClass: "sig-excellent" };
  }
  if (rssi >= -67) {
    return { bars: 3, label: "良", levelClass: "sig-good" };
  }
  if (rssi >= -77) {
    return { bars: 2, label: "中", levelClass: "sig-fair" };
  }
  return { bars: 1, label: "弱", levelClass: "sig-weak" };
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
  width: 100%;
  max-width: 720px;
  min-width: 0;
  margin: 0 auto;
  display: flex;
  flex-direction: column;
  gap: 12px;
  padding-bottom: 36px;
  box-sizing: border-box;
  overflow-x: hidden;
  touch-action: manipulation;
}

.ir-page button {
  touch-action: manipulation;
  -webkit-tap-highlight-color: transparent;
}

.ir-page :deep(input),
.ir-page :deep(textarea),
.ir-page :deep(.n-input__input-el),
.ir-page :deep(.n-input__textarea-el) {
  font-size: 16px !important;
}

/* Inline Sub-View (replaces modals cleanly on mobile & desktop) */
.subview-card {
  display: flex;
  flex-direction: column;
  gap: 16px;
}

.subview-header {
  display: flex;
  align-items: center;
  gap: 10px;
  padding-bottom: 10px;
  border-bottom: 1px solid var(--ss-border, rgba(15, 23, 42, 0.08));
}

.back-btn {
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.14));
  background: rgba(148, 163, 184, 0.1);
  color: inherit;
  border-radius: 10px;
  padding: 6px 12px;
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
  flex-shrink: 0;
}

.subview-title {
  font-size: 16px;
  font-weight: 600;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.form-stack {
  display: flex;
  flex-direction: column;
  gap: 14px;
}

.field {
  display: flex;
  flex-direction: column;
  gap: 6px;
  min-width: 0;
}

.field-label {
  font-size: 13px;
  font-weight: 600;
  opacity: 0.78;
}

.seg-2 {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 8px;
}

.seg-3 {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 8px;
}

.seg-5 {
  display: grid;
  grid-template-columns: repeat(5, minmax(0, 1fr));
  gap: 6px;
}

.seg-btn {
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.14));
  background: rgba(148, 163, 184, 0.08);
  color: inherit;
  border-radius: 10px;
  padding: 9px 4px;
  font-size: 13px;
  font-weight: 500;
  cursor: pointer;
  text-align: center;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.seg-btn.active {
  background: #2563eb;
  color: #fff;
  border-color: #2563eb;
}

.subview-footer {
  margin-top: 6px;
}

.icon-picker {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(38px, 1fr));
  gap: 6px;
}

.icon-opt {
  height: 36px;
  padding: 0;
  border-radius: 9px;
  border: 1px solid rgba(148, 163, 184, 0.3);
  background: rgba(148, 163, 184, 0.06);
  color: inherit;
  cursor: pointer;
  font-size: 16px;
  display: inline-flex;
  align-items: center;
  justify-content: center;
}

.icon-opt.active {
  background: #2563eb;
  color: #fff;
  border-color: #2563eb;
}

/* Main Tabs */
.ir-main-tabs {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 6px;
  padding: 4px;
  border-radius: 14px;
  background: rgba(148, 163, 184, 0.14);
}

.main-tab {
  border: none;
  background: transparent;
  color: inherit;
  padding: 8px 4px;
  border-radius: 10px;
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.main-tab.active {
  background: var(--ss-surface, #ffffff);
  color: #2563eb;
  box-shadow: 0 2px 6px rgba(15, 23, 42, 0.08);
}

.ir-card {
  width: 100%;
  min-width: 0;
  box-sizing: border-box;
  background: var(--ss-surface, #ffffff);
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.08));
  border-radius: 16px;
  padding: 16px;
  box-shadow: 0 2px 10px rgba(15, 23, 42, 0.03);
}

.ir-strip-card {
  padding: 10px 12px;
}

.ir-remote-tabs-wrap {
  width: 100%;
  min-width: 0;
  overflow: hidden;
}

.h-scroll {
  display: flex;
  align-items: center;
  gap: 8px;
  width: 100%;
  min-width: 0;
  overflow-x: auto;
  -webkit-overflow-scrolling: touch;
  scrollbar-width: none;
}

.h-scroll::-webkit-scrollbar {
  display: none;
}

.ir-device-pill {
  flex: 0 0 auto;
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 6px 12px;
  border-radius: 999px;
  font-size: 13px;
  color: inherit;
  background: rgba(148, 163, 184, 0.14);
  cursor: pointer;
  border: 1px solid transparent;
  white-space: nowrap;
}

.ir-device-pill.online .dot {
  background: #10b981;
  box-shadow: 0 0 0 3px rgba(16, 185, 129, 0.22);
}

.ir-device-pill.offline .dot {
  background: #94a3b8;
}

.ir-device-pill.active {
  border-color: rgba(37, 99, 235, 0.5);
  background: rgba(37, 99, 235, 0.12);
  font-weight: 600;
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

.signal-inline {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  font-size: 11px;
  font-weight: 500;
}

.signal-inline .signal-val {
  opacity: 0.85;
}

.signal-pill {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  font-weight: 600;
}

.signal-bars {
  width: 14px;
  height: 11px;
  flex-shrink: 0;
  display: inline-block;
}

.signal-bars rect {
  fill: rgba(148, 163, 184, 0.32);
}

.sig-excellent {
  color: #10b981;
}
.sig-excellent .signal-bars rect.on {
  fill: #10b981;
}
.signal-pill.sig-excellent {
  background: rgba(16, 185, 129, 0.14);
}

.sig-good {
  color: #22c55e;
}
.sig-good .signal-bars rect.on {
  fill: #22c55e;
}
.signal-pill.sig-good {
  background: rgba(34, 197, 94, 0.14);
}

.sig-fair {
  color: #f59e0b;
}
.sig-fair .signal-bars rect.on {
  fill: #f59e0b;
}
.signal-pill.sig-fair {
  background: rgba(245, 158, 11, 0.15);
}

.sig-weak {
  color: #ef4444;
}
.sig-weak .signal-bars rect.on {
  fill: #ef4444;
}
.signal-pill.sig-weak {
  background: rgba(239, 68, 68, 0.14);
}

.sig-none {
  color: #94a3b8;
}

.ir-tab {
  flex: 0 0 auto;
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 8px 14px;
  border-radius: 12px;
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.1));
  background: var(--ss-surface, #fff);
  color: inherit;
  font-size: 13px;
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

.ir-empty-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 10px;
  padding: 24px 16px;
}

.ac-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  margin-bottom: 14px;
}

.ac-header-left {
  min-width: 0;
}

.ac-title {
  font-size: 17px;
  font-weight: 600;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.ac-subtitle {
  font-size: 12px;
  opacity: 0.65;
  margin-top: 2px;
}

.ac-header-actions {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-shrink: 0;
}

.ac-screen {
  border-radius: 16px;
  padding: 18px 20px;
  background: linear-gradient(135deg, #1e293b, #334155);
  color: #f8fafc;
  margin-bottom: 16px;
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
  width: 76px;
  height: 76px;
  border-radius: 50%;
  border: none;
  font-size: 15px;
  font-weight: 600;
  cursor: pointer;
  color: #fff;
  background: #64748b;
  flex-shrink: 0;
}

.ac-circle-btn.on {
  background: #ef4444;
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
  width: 56px;
  height: 56px;
  border-radius: 14px;
  border: none;
  background: var(--ss-surface, #fff);
  color: inherit;
  font-size: 28px;
  font-weight: 600;
  cursor: pointer;
}

.ac-step-label {
  font-size: 14px;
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

.ac-grid-6 {
  display: grid;
  grid-template-columns: repeat(6, minmax(0, 1fr));
  gap: 5px;
}

.ac-grid-5 {
  display: grid;
  grid-template-columns: repeat(5, minmax(0, 1fr));
  gap: 6px;
}

.ac-grid-3 {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 8px;
}

.ac-chip {
  padding: 10px 2px;
  border-radius: 12px;
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.1));
  background: rgba(148, 163, 184, 0.08);
  color: inherit;
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
  white-space: nowrap;
}

.ac-chip.active {
  background: #2563eb;
  color: #fff;
  border-color: #2563eb;
}

.custom-btn-grid {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 8px;
}

.custom-btn-trigger {
  width: 100%;
  min-height: 58px;
  padding: 10px 8px;
  border-radius: 12px;
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.1));
  background: rgba(148, 163, 184, 0.1);
  color: inherit;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 3px;
  cursor: pointer;
  text-align: center;
}

.custom-btn-trigger.compact {
  min-height: 44px;
}

.custom-btn-trigger.color-blue {
  background: rgba(37, 99, 235, 0.14);
  border-color: rgba(37, 99, 235, 0.35);
  color: #1d4ed8;
}

.custom-btn-trigger.color-red {
  background: rgba(239, 68, 68, 0.14);
  border-color: rgba(239, 68, 68, 0.35);
  color: #dc2626;
}

.custom-btn-trigger.color-orange {
  background: rgba(249, 115, 22, 0.14);
  border-color: rgba(249, 115, 22, 0.35);
  color: #c2410c;
}

.custom-btn-trigger.color-green {
  background: rgba(16, 185, 129, 0.14);
  border-color: rgba(16, 185, 129, 0.35);
  color: #047857;
}

.btn-icon {
  margin-right: 4px;
}

.custom-btn-label {
  font-size: 13px;
  font-weight: 600;
}

.custom-btn-meta {
  font-size: 11px;
  opacity: 0.65;
  word-break: break-all;
}

.section-header {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  margin-bottom: 12px;
}

.section-title {
  font-size: 14px;
  font-weight: 600;
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 8px;
}

.inline-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}

.learn-live {
  font-size: 12px;
  color: #f59e0b;
}

.learn-pill {
  font-size: 11px;
  font-weight: 600;
  padding: 1px 7px;
  border-radius: 999px;
  background: #f59e0b;
  color: #ffffff;
}

.pill-online {
  background: rgba(16, 185, 129, 0.16);
  color: #059669;
}

.ir-empty {
  font-size: 13px;
  opacity: 0.65;
  text-align: center;
  padding: 14px 8px;
}

.tpl-search-bar {
  margin-bottom: 10px;
}

.capture-list,
.tpl-list,
.device-mgr-list,
.log-list {
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.capture-item,
.tpl-item,
.device-mgr-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 10px 12px;
  border-radius: 12px;
  background: rgba(148, 163, 184, 0.08);
  min-width: 0;
}

.capture-item-full {
  flex-direction: column;
  align-items: stretch;
}

.capture-top {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.capture-info,
.tpl-main,
.device-mgr-info {
  min-width: 0;
  flex: 1 1 200px;
}

.capture-time {
  font-size: 11px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  opacity: 0.65;
  padding: 1px 6px;
  border-radius: 6px;
  background: rgba(148, 163, 184, 0.18);
}

.capture-raw {
  margin: 4px 0 0;
  padding: 8px 10px;
  border-radius: 8px;
  background: rgba(15, 23, 42, 0.06);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11px;
  line-height: 1.45;
  white-space: pre-wrap;
  word-break: break-all;
  max-height: 120px;
  overflow-y: auto;
  user-select: text;
}

.capture-proto,
.tpl-name,
.device-mgr-title {
  font-size: 14px;
  font-weight: 600;
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 6px;
}

.capture-desc,
.tpl-sub,
.device-mgr-sub {
  font-size: 12px;
  opacity: 0.68;
  margin-top: 3px;
  word-break: break-word;
}

.tpl-badge,
.meta-pill {
  font-size: 11px;
  font-weight: 500;
  padding: 1px 7px;
  border-radius: 999px;
  background: rgba(148, 163, 184, 0.2);
}

.tpl-badge.proto {
  background: rgba(37, 99, 235, 0.14);
  color: #2563eb;
}

.tpl-btn-tags {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
  margin-top: 8px;
}

.tpl-btn-chip {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 2px 8px;
  border-radius: 8px;
  font-size: 12px;
  background: var(--ss-surface, #fff);
  border: 1px solid var(--ss-border, rgba(15, 23, 42, 0.1));
}

.chip-x {
  border: none;
  background: transparent;
  color: inherit;
  opacity: 0.5;
  cursor: pointer;
  padding: 0 2px;
}

.capture-actions,
.tpl-actions,
.device-mgr-actions {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.status-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #94a3b8;
}

.status-dot.online {
  background: #10b981;
}

.log-list {
  max-height: 260px;
  overflow-y: auto;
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
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.log-time {
  opacity: 0.55;
  flex-shrink: 0;
}
</style>
