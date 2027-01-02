<template>
  <div class="ir-page">
    <!-- ==================== INLINE SUB-VIEWS (Mobile-Friendly, No Floating Modals) ==================== -->

    <!-- Sub-view: Smart Remote Enrollment Wizard (1-to-3 Keys Auto-Build) -->
    <div v-if="subView === 'wizard'" class="ir-card subview-card wizard-card">
      <div class="subview-header">
        <button class="back-btn" @click="closeSubView">← 返回</button>
        <div class="subview-title">🎯 智能录入新遥控器</div>
      </div>

      <!-- Mode Switcher: IR Remote Capture vs Photo / Model Lookup -->
      <div class="seg-2 wizard-mode-seg">
        <button
          type="button"
          class="seg-btn"
          :class="{ active: wizardMode === 'ir' }"
          @click="switchWizardMode('ir')"
        >
          📡 按遥控器录入
        </button>
        <button
          type="button"
          class="seg-btn"
          :class="{ active: wizardMode === 'model' }"
          @click="switchWizardMode('model')"
        >
          📷 拍照 / 输型号
        </button>
      </div>

      <!-- ===== Mode A: IR Remote Capture ===== -->
      <template v-if="wizardMode === 'ir'">
        <!-- Listening Hero -->
        <div class="wizard-hero" :class="{ active: wizardListening }">
          <div class="wizard-pulse-wrap">
            <span class="wizard-pulse-ring" />
            <span class="wizard-pulse-core">📡</span>
          </div>
          <div class="wizard-hero-text">
            <div class="wizard-hero-title">
              {{ wizardListening ? "正在聆听红外信号…" : "未连接可用接收设备" }}
            </div>
            <div class="wizard-hero-sub">
              对着 ESP32 按原装遥控器<strong>任意 1~3 个键</strong>，自动识别品牌并匹配整套遥控器
            </div>
          </div>
        </div>
      </template>

      <!-- ===== Mode B: Model / Photo Smart Identify ===== -->
      <template v-else>
        <div class="model-id-box">
          <div class="field">
            <label class="field-label">输入空调 / 电视 / 遥控器型号或品牌</label>
            <n-input
              v-model:value="idQuery"
              clearable
              placeholder="例如：YAP0F20、格力 KFR-35GW、美的 RG57、康佳 KK-Y"
              @keyup.enter="handleRunIdentify"
            />
          </div>

          <div class="field">
            <label class="field-label">上传铭牌或遥控器照片（可选，需配置支持视觉的 AI 模型）</label>
            <input
              ref="idPhotoInputRef"
              type="file"
              accept="image/*"
              style="display: none"
              @change="handleIdPhotoSelected"
            />
            <div v-if="idPhotoPreview" class="id-photo-preview-wrap">
              <img :src="idPhotoPreview" alt="预览" class="id-photo-preview" />
              <n-button size="tiny" quaternary type="error" @click="clearIdPhoto">移除照片</n-button>
            </div>
            <div v-else class="id-photo-trigger" @click="triggerIdPhotoSelect">
              <span>📷</span>
              <span>点击拍照或从相册选择照片（自动压缩上传）</span>
            </div>
          </div>

          <div class="id-ai-row">
            <template v-if="aiProfiles.length > 0">
              <n-checkbox v-model:checked="idUseAi" size="small">使用 AI 智能识别</n-checkbox>
              <n-select
                v-if="idUseAi"
                v-model:value="idProfileId"
                size="tiny"
                style="width: 170px"
                :options="aiProfiles.map((p) => ({ label: p.name || p.model, value: p.id }))"
              />
            </template>
            <span v-else class="id-ai-hint">
              未配置 AI 模型，当前使用纯本地离线型号库（可在「设置 → AI」配置模型开启拍照识图）
            </span>
          </div>

          <n-button
            block
            type="primary"
            :loading="idRunning"
            :disabled="!idQuery.trim() && !idPhotoPreview"
            @click="handleRunIdentify"
          >
            🔍 开始识别并匹配遥控器
          </n-button>

          <div v-if="idReason" class="id-reason-bar">
            <span class="id-mode-badge">{{ idResultMode === "ai" ? "AI 识别" : "本地型号库" }}</span>
            <span>{{ idReason }}</span>
          </div>
        </div>
      </template>

      <!-- Receiver Device & Target Binding Row -->
      <div class="wizard-config-bar">
        <div class="wizard-cfg-item">
          <span class="wizard-cfg-label">{{ wizardMode === "ir" ? "接收/试发设备" : "试发/绑定设备" }}</span>
          <n-select
            v-if="onlineDevices.length > 0"
            v-model:value="wizardDeviceId"
            size="small"
            style="width: 148px"
            :options="onlineDevices.map((d) => ({ label: d.name, value: d.deviceId }))"
            @update:value="handleWizardDeviceChange"
          />
          <span v-else class="wizard-offline-hint">暂无在线 ESP32</span>
        </div>
        <n-checkbox v-model:checked="wizardAutoBind" size="small">
          生成后自动绑定到当前设备
        </n-checkbox>
      </div>

      <!-- Captured Signals Strip (IR Mode Only) -->
      <div v-if="wizardMode === 'ir'" class="wizard-section">
        <div class="wizard-section-head">
          <span class="wizard-section-title">
            已采集按键 ({{ wizardCaptures.length }})
          </span>
          <div class="inline-actions">
            <button
              v-if="wizardCaptures.length > 0"
              type="button"
              class="text-link-btn"
              @click="wizardShowRaw = !wizardShowRaw"
            >
              {{ wizardShowRaw ? "收起波形" : "查看波形/时间戳" }}
            </button>
            <button
              v-if="wizardCaptures.length > 0"
              type="button"
              class="text-link-btn danger"
              @click="resetWizardSession"
            >
              清空重来
            </button>
          </div>
        </div>

        <div v-if="wizardCaptures.length === 0" class="wizard-empty-hint">
          等待按下原装遥控器…（空调按任意键即识别；电视/风扇多按 1~2 个不同键可精准收窄候选）
        </div>
        <div v-else class="wizard-chips">
          <div v-for="(cap, idx) in wizardCaptures" :key="idx" class="wizard-chip">
            <span class="wizard-chip-idx">#{{ idx + 1 }}</span>
            <span class="wizard-chip-proto">{{ cap.protocol || "UNKNOWN" }}</span>
            <span v-if="cap.code" class="wizard-chip-code">{{ cap.code }}</span>
            <span v-else class="wizard-chip-code">{{ cap.timings?.length || 0 }}脉冲</span>
          </div>
        </div>

        <div v-if="wizardShowRaw && wizardCaptures.length > 0" class="wizard-raw-list">
          <pre v-for="(cap, idx) in wizardCaptures" :key="`raw-${idx}`" class="capture-raw">{{ formatCaptureDump(cap) }}</pre>
        </div>
      </div>

      <!-- Smart Match Candidates -->
      <div v-if="wizardCaptures.length > 0 || (wizardMode === 'model' && (wizardMatches.length > 0 || idReason))" class="wizard-section">
        <div class="wizard-section-head">
          <span class="wizard-section-title">
            智能匹配候选
            <span v-if="wizardMatching" class="wizard-matching-tag">匹配中…</span>
            <span v-else class="wizard-count-tag">({{ wizardMatches.length }})</span>
          </span>
          <span v-if="wizardMatches.length > 1" class="wizard-narrow-tip">再按一个不同键可继续缩小范围</span>
        </div>

        <!-- Matched Candidate Cards -->
        <div v-if="wizardMatches.length > 0" class="candidate-list">
          <div
            v-for="(m, idx) in wizardMatches"
            :key="m.presetId"
            class="candidate-card"
            :class="{ top: idx === 0 }"
          >
            <div class="candidate-top">
              <div class="candidate-title-wrap">
                <div class="candidate-title">
                  <span v-if="idx === 0" class="candidate-best">推荐</span>
                  <strong>{{ m.name }}</strong>
                </div>
                <div class="candidate-badges">
                  <span class="tpl-badge">{{ categoryLabelMap[m.category] || "自定义" }}</span>
                  <span class="tpl-badge proto">{{ m.protocol.toUpperCase() }}</span>
                  <span class="candidate-hit-pill" :class="{ exact: m.exactHits > 0 }">
                    {{
                      m.kind === "ac"
                        ? "100% 识别空调协议"
                        : m.exactHits > 0
                          ? `精确命中 ${m.exactHits}/${m.totalSignals} 键`
                          : `同品牌地址匹配`
                    }}
                  </span>
                  <span class="candidate-meta-pill">
                    {{ m.kind === "ac" ? "完整空调面板" : `${m.buttonCount} 个预置按键` }}
                  </span>
                </div>
                <div v-if="m.matchedKeys && m.matchedKeys.length > 0" class="candidate-matched-keys">
                  命中：{{ m.matchedKeys.join("、") }}
                </div>
              </div>
            </div>

            <!-- Live Test Send Buttons -->
            <div v-if="m.kind === 'custom' && m.testButtons && m.testButtons.length > 0" class="candidate-test-row">
              <span class="candidate-test-label">试发验证：</span>
              <button
                v-for="tb in m.testButtons"
                :key="tb.id"
                type="button"
                class="test-send-pill"
                :disabled="sending"
                @click="handleWizardTestKey(tb)"
              >
                <span v-if="tb.icon">{{ tb.icon }}</span>
                <span>{{ tb.label }}</span>
              </button>
            </div>
            <div v-else-if="m.kind === 'ac'" class="candidate-test-row">
              <span class="candidate-test-label">试发验证：</span>
              <button
                type="button"
                class="test-send-pill"
                :disabled="sending"
                @click="handleWizardTestAc(m)"
              >
                ❄️ 试发 26°C 制冷
              </button>
            </div>

            <div class="candidate-actions">
              <n-button
                block
                :type="idx === 0 ? 'primary' : 'default'"
                :secondary="idx !== 0"
                :loading="wizardBuildingId === m.presetId"
                @click="handleWizardQuickBuild(m)"
              >
                就是它，一键生成遥控器
              </n-button>
            </div>
          </div>
        </div>

        <!-- Zero Matches Fallback -->
        <div v-else-if="!wizardMatching && !idRunning" class="wizard-nomatch-card">
          <div class="wizard-nomatch-title">暂未匹配到现成型号</div>
          <div class="wizard-nomatch-sub">
            <template v-if="wizardMode === 'ir'">
              可能是小众品牌或非标编码。你可以清空重试，或直接将已采集的 {{ wizardCaptures.length }} 个按键转为自定义遥控器，后续逐键补录即可。
            </template>
            <template v-else>
              未找到对应预置方案。建议切回「📡 按遥控器录入」直接抓包识别，或换个关键词/更清晰的照片重试。
            </template>
          </div>
          <div class="wizard-nomatch-actions">
            <template v-if="wizardMode === 'ir'">
              <n-button secondary @click="resetWizardSession">清空重试</n-button>
              <n-button type="primary" :loading="wizardConverting" @click="handleWizardConvertCustom">
                转为自定义遥控器（带入 {{ wizardCaptures.length }} 键）
              </n-button>
            </template>
            <template v-else>
              <n-button type="primary" secondary @click="switchWizardMode('ir')">切到按遥控器录入</n-button>
            </template>
          </div>
        </div>
      </div>
    </div>

    <!-- Sub-view: Bind Remote from Library -->
    <div v-else-if="subView === 'bind'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="closeSubView">← 返回</button>
        <div class="subview-title">为「{{ activeDevice?.name || "" }}」添加遥控器</div>
      </div>
      <div class="form-stack">
        <div class="bind-wizard-cta" @click="openWizardView()">
          <div class="bind-wizard-cta-left">
            <span class="bind-wizard-ico">🎯</span>
            <div>
              <div class="bind-wizard-title">不确定型号？智能录入新遥控器</div>
              <div class="bind-wizard-sub">按原装遥控器 1~3 个键，自动识别并生成整套遥控器</div>
            </div>
          </div>
          <span class="bind-wizard-arrow">→</span>
        </div>

        <div class="field">
          <label class="field-label">或从公用遥控器库直接选择（支持搜索）</label>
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
        <button class="back-btn" @click="closeSubView">← 返回</button>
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

    <!-- Sub-view: Create Remote Template (Manual Secondary Entry) -->
    <div v-else-if="subView === 'createTpl'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="closeSubView">← 返回</button>
        <div class="subview-title">手动新建遥控器模板</div>
      </div>
      <div class="form-stack">
        <div class="field">
          <label class="field-label">模板名称</label>
          <n-input v-model:value="tplForm.name" placeholder="例如：客厅组合遥控、投影仪、格力电风扇" />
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

    <!-- Sub-view: Add or In-Place Edit Single Button (With Integrated 1-Key IR Capture) -->
    <div v-else-if="subView === 'addBtn'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="closeSubView">← 返回</button>
        <div class="subview-title">{{ editingButtonId ? "编辑按键（原地覆盖）" : "添加单个按键" }}</div>
      </div>
      <div class="form-stack">
        <div class="locked-tpl-bar">
          <span class="locked-tpl-label">目标遥控器</span>
          <strong class="locked-tpl-name">{{ targetTemplateName }}</strong>
        </div>

        <!-- Integrated 1-Key IR Capture Box -->
        <div class="single-capture-box" :class="{ listening: btnCapturing, captured: !!btnCapturedSummary }">
          <div class="single-capture-top">
            <div class="single-capture-info">
              <div class="single-capture-title">
                <span v-if="btnCapturing">📡 正在等待按键信号…</span>
                <span v-else-if="btnCapturedSummary">✅ 已采集：{{ btnCapturedSummary }}</span>
                <span v-else>📡 从原装遥控器采集信号</span>
              </div>
              <div class="single-capture-sub">
                <span v-if="btnCapturing">请对着 ESP32 按一下原装遥控器对应的按键，收到后自动填入</span>
                <span v-else-if="btnCapturedSummary">可直接填写下方名称保存，或点右侧重新采集</span>
                <span v-else>点击开始后按 1 下原装遥控器即可自动录入协议与波形</span>
              </div>
            </div>
            <n-button
              size="small"
              :type="btnCapturing ? 'warning' : 'primary'"
              :secondary="!btnCapturing"
              :disabled="onlineDevices.length === 0"
              @click="toggleSingleKeyCapture"
            >
              {{ btnCapturing ? "停止" : btnCapturedSummary ? "重新采集" : "开始采集" }}
            </n-button>
          </div>
          <div v-if="btnCapturedRawDump" class="single-capture-extra">
            <button type="button" class="text-link-btn" @click="btnShowRaw = !btnShowRaw">
              {{ btnShowRaw ? "收起完整波形与时间戳" : "查看完整波形与时间戳" }}
            </button>
            <pre v-if="btnShowRaw" class="capture-raw">{{ btnCapturedRawDump }}</pre>
          </div>
        </div>

        <div class="field">
          <label class="field-label">按键名称</label>
          <n-input v-model:value="btnForm.label" placeholder="例如：电源、返回、静音、信号源、自清洁" />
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

        <!-- Collapsible Manual / Advanced Protocol Details -->
        <div class="advanced-toggle-row">
          <button type="button" class="text-link-btn" @click="btnShowManual = !btnShowManual">
            {{ btnShowManual ? "收起协议 / 手动码值设置 ▲" : "展开协议 / 手动码值设置 ▼" }}
          </button>
        </div>

        <template v-if="btnShowManual">
          <div class="field">
            <label class="field-label">发送类型</label>
            <div class="seg-2">
              <button type="button" class="seg-btn" :class="{ active: btnForm.type === 'key' }" @click="btnForm.type = 'key'">
                标准协议码
              </button>
              <button type="button" class="seg-btn" :class="{ active: btnForm.type === 'raw' }" @click="btnForm.type = 'raw'">
                Raw 原始波形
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
              <n-input v-model:value="btnForm.code" placeholder="例如：0x0262 或 0x20DF10EF" />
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
        </template>

        <div class="subview-footer">
          <n-button block type="primary" :loading="savingBtn" @click="handleSaveButton">保存按键</n-button>
        </div>
      </div>
    </div>

    <!-- Sub-view: Rename Device -->
    <div v-else-if="subView === 'renameDev'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="closeSubView">← 返回</button>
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

    <!-- Sub-view: Wireless Remote CLI Terminal -->
    <div v-else-if="subView === 'cli'" class="ir-card subview-card">
      <div class="subview-header">
        <button class="back-btn" @click="closeSubView">← 返回</button>
        <div class="subview-title">>_ 远程命令 · {{ cliDeviceName }}</div>
      </div>
      <div class="form-stack">
        <div class="cli-quick-row">
          <button
            v-for="q in cliQuickCommands"
            :key="q.cmd"
            type="button"
            class="test-send-pill"
            :disabled="cliSending"
            @click="runQuickCli(q.cmd)"
          >
            {{ q.label }}
          </button>
        </div>

        <div class="cli-terminal">
          <div v-if="cliHistory.length === 0" class="cli-empty">
            点击上方快捷命令，或在下方输入任意 ESP32 串口命令（如 show、set heartbeat 5、reboot）通过 Wi-Fi 无线执行。
          </div>
          <div v-for="(item, idx) in cliHistory" :key="idx" class="cli-entry">
            <div class="cli-cmd-line">
              <span class="cli-prompt">$</span>
              <span>{{ item.command }}</span>
              <span class="cli-ts">{{ item.time }}</span>
            </div>
            <pre class="cli-out-line">{{ item.pending ? "等待设备回显..." : item.output || "(无输出)" }}</pre>
          </div>
        </div>

        <div class="cli-input-row">
          <n-input
            v-model:value="cliInput"
            placeholder="输入命令，例如：show / set heartbeat 5 / reboot"
            @keyup.enter="handleSendCli"
          />
          <n-button type="primary" :loading="cliSending" @click="handleSendCli">发送</n-button>
        </div>
      </div>
    </div>

    <!-- ==================== MAIN 3-TAB INTERFACE ==================== -->
    <template v-else>
      <div class="ir-main-tabs">
        <button class="main-tab" :class="{ active: activeTab === 'control' }" @click="activeTab = 'control'">
          遥控
        </button>
        <button class="main-tab" :class="{ active: activeTab === 'automation' }" @click="switchToAutomationTab">
          场景{{ activeSchedulesCount > 0 ? ` (${activeSchedulesCount})` : "" }}
        </button>
        <button class="main-tab" :class="{ active: activeTab === 'library' }" @click="activeTab = 'library'">
          模板 ({{ templates.length }})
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
          <div class="empty-cta-row">
            <n-button type="primary" size="small" @click="openWizardView()">🎯 智能录入遥控器</n-button>
            <n-button secondary size="small" @click="openBindView">从库中选择</n-button>
          </div>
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
              <div class="ac-title">
                {{ activeBinding.name }}
                <span v-if="repeatingBtnId && repeatCount > 0" class="repeat-live-badge">
                  连发 ×{{ repeatCount }}
                </span>
              </div>
              <div class="ac-subtitle">
                {{ activeDevice?.name }} · {{ activeBinding.buttons.length }} 个按键
                <span v-if="!customEditMode && activeBinding.buttons.length > 0"> · 长按可连发</span>
              </div>
            </div>
            <div class="ac-header-actions">
              <n-button
                v-if="activeBinding.buttons.length > 0"
                size="tiny"
                :type="customEditMode ? 'primary' : 'default'"
                secondary
                @click="customEditMode = !customEditMode"
              >
                {{ customEditMode ? "完成" : "编辑" }}
              </n-button>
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
            此模板暂无按键，可点击右上角「+ 按键」录入。
          </div>
          <div v-else class="custom-btn-grid">
            <template v-for="(btn, bIdx) in activeBinding.buttons" :key="btn.id">
              <!-- Edit Mode Tile: Reorder / In-Place Edit & Recapture / Delete -->
              <div
                v-if="customEditMode"
                class="custom-btn-edit-tile"
                :class="[`color-${btn.color || 'default'}`]"
                :style="{ gridColumn: `span ${btn.span || 1}` }"
              >
                <div class="edit-tile-bar">
                  <button
                    type="button"
                    class="edit-mini-btn"
                    :disabled="bIdx === 0"
                    title="前移"
                    @click="handleMoveTemplateButton(activeBinding.templateId, bIdx, bIdx - 1)"
                  >←</button>
                  <button
                    type="button"
                    class="edit-mini-btn"
                    :disabled="bIdx === activeBinding.buttons.length - 1"
                    title="后移"
                    @click="handleMoveTemplateButton(activeBinding.templateId, bIdx, bIdx + 1)"
                  >→</button>
                  <button
                    type="button"
                    class="edit-mini-btn primary"
                    title="编辑或重新采集"
                    @click="openEditButton(activeBinding.templateId, btn)"
                  >✎</button>
                  <n-popconfirm @positive-click="handleDeleteTemplateButton(activeBinding.templateId, btn.id)">
                    <template #trigger>
                      <button type="button" class="edit-mini-btn danger" title="删除">×</button>
                    </template>
                    确认删除按键「{{ btn.label }}」？
                  </n-popconfirm>
                </div>
                <div class="edit-tile-body" @click="openEditButton(activeBinding.templateId, btn)">
                  <span v-if="btn.icon" class="btn-icon">{{ btn.icon }}</span>{{ btn.label }}
                </div>
              </div>

              <!-- Normal Mode Button: Tap-on-Release or Long-Press Auto-Repeat (Scroll-Safe) -->
              <button
                v-else
                class="custom-btn-trigger"
                :class="[
                  `color-${btn.color || 'default'}`,
                  {
                    pressed: pressingBtnId === btn.id,
                    repeating: repeatingBtnId === btn.id,
                    flashing: flashingBtnId === btn.id,
                  },
                ]"
                :style="{ gridColumn: `span ${btn.span || 1}` }"
                :title="btn.type === 'raw' ? `RAW ${btn.freqKhz || 38}kHz` : `${btn.protocol.toUpperCase()} ${btn.code}`"
                @contextmenu.prevent
                @touchstart.passive="(e) => onBtnTouchStart(btn, e)"
                @touchmove.passive="onBtnTouchMove"
                @touchend="(e) => onBtnTouchEnd(btn, e)"
                @touchcancel="cancelButtonPress"
                @mousedown="(e) => onBtnMouseDown(btn, e)"
                @mouseup="() => onBtnMouseUp(btn)"
                @mouseleave="cancelButtonPress"
              >
                <span class="custom-btn-label">
                  <span v-if="btn.icon" class="btn-icon">{{ btn.icon }}</span>{{ btn.label }}
                </span>
              </button>
            </template>
          </div>
        </div>
      </template>

      <!-- ==================== TAB 2: SCENES & CLOUD SCHEDULES ==================== -->
      <template v-else-if="activeTab === 'automation'">
        <div class="ir-card">
          <div class="seg-2 wizard-mode-seg">
            <button
              type="button"
              class="seg-btn"
              :class="{ active: autoSubTab === 'scenes' }"
              @click="autoSubTab = 'scenes'"
            >
              ⚡ 一键场景 ({{ scenes.length }})
            </button>
            <button
              type="button"
              class="seg-btn"
              :class="{ active: autoSubTab === 'schedules' }"
              @click="autoSubTab = 'schedules'"
            >
              ⏱ 云端定时 ({{ activeSchedulesCount }})
            </button>
          </div>

          <!-- Sub-Tab A: One-Tap Scenes -->
          <div v-if="autoSubTab === 'scenes'" class="form-stack">
            <div class="auto-block">
              <div class="section-header">
                <div class="auto-block-title">{{ editingSceneId ? "编辑场景" : "场景列表" }}</div>
                <n-button
                  size="tiny"
                  type="primary"
                  secondary
                  @click="showNewSceneForm ? cancelSceneEditor() : startNewSceneEditor()"
                >
                  {{ showNewSceneForm ? "取消" : "+ 新建场景" }}
                </n-button>
              </div>

              <div v-if="showNewSceneForm" class="auto-form-card">
                <div class="field">
                  <label class="field-label">场景名称</label>
                  <n-input v-model:value="sceneForm.name" size="small" placeholder="例如：晚安、回家、观影模式" />
                </div>
                <div class="field">
                  <label class="field-label">图标</label>
                  <div class="scene-icon-row">
                    <button
                      v-for="ic in ['🌙', '🏠', '☀️', '🎬', '❄️', '🔥', '⏻', '⚡']"
                      :key="ic"
                      type="button"
                      class="icon-opt"
                      :class="{ active: sceneForm.icon === ic }"
                      @click="sceneForm.icon = ic"
                    >
                      {{ ic }}
                    </button>
                  </div>
                </div>

                <div class="scene-builder-box">
                  <div class="field">
                    <label class="field-label">第 1 步：选择设备遥控器</label>
                    <n-select
                      v-model:value="sceneStepBindingId"
                      size="small"
                      filterable
                      placeholder="选择一台已绑定的遥控器..."
                      :options="bindings.map((b) => ({ label: `${deviceNameByMac(b.deviceMac)} - ${b.name}`, value: b.id }))"
                    />
                  </div>

                  <template v-if="sceneStepBinding">
                    <template v-if="sceneStepBinding.kind === 'ac'">
                      <div class="field">
                        <label class="field-label">第 2 步：设置空调状态</label>
                        <div class="seg-4">
                          <button type="button" class="seg-btn" :class="{ active: !sceneStepAc.power }" @click="sceneStepAc.power = false">关机</button>
                          <button type="button" class="seg-btn" :class="{ active: sceneStepAc.power && sceneStepAc.mode === 'cool' }" @click="sceneStepAc.power = true; sceneStepAc.mode = 'cool'">制冷</button>
                          <button type="button" class="seg-btn" :class="{ active: sceneStepAc.power && sceneStepAc.mode === 'heat' }" @click="sceneStepAc.power = true; sceneStepAc.mode = 'heat'">制热</button>
                          <button type="button" class="seg-btn" :class="{ active: sceneStepAc.power && sceneStepAc.mode === 'dry' }" @click="sceneStepAc.power = true; sceneStepAc.mode = 'dry'">除湿</button>
                        </div>
                      </div>
                      <div v-if="sceneStepAc.power" class="scene-ac-temp-row">
                        <span class="field-label" style="margin: 0">温度 (°C)</span>
                        <n-input-number v-model:value="sceneStepAc.temp" :min="16" :max="30" size="small" style="width: 110px" />
                        <n-checkbox v-model:checked="sceneStepAc.sleep" size="small">睡眠</n-checkbox>
                      </div>
                      <n-button size="small" secondary block @click="appendSceneStepAction">+ 加入此空调动作</n-button>
                    </template>
                    <template v-else>
                      <div class="field">
                        <label class="field-label">第 2 步：选择要按的按键</label>
                        <div class="scene-add-row">
                          <n-select
                            v-model:value="sceneStepButtonId"
                            size="small"
                            filterable
                            placeholder="选择按键..."
                            :options="sceneStepBinding.buttons.map((btn) => ({ label: `${btn.icon ? `${btn.icon} ` : ''}${btn.label}`, value: btn.id }))"
                          />
                          <n-button size="small" secondary :disabled="!sceneStepButtonId" @click="appendSceneStepAction">+ 加入</n-button>
                        </div>
                      </div>
                    </template>
                  </template>
                </div>

                <div class="field">
                  <label class="field-label">已加入的动作顺序 ({{ sceneForm.actions.length }})</label>
                  <div v-if="sceneForm.actions.length === 0" class="wizard-empty-hint">
                    请从上方添加至少 1 个设备动作，执行时将按顺序依次发射
                  </div>
                  <div v-else class="scene-seq-list">
                    <div v-for="(act, aIdx) in sceneForm.actions" :key="aIdx" class="scene-seq-item">
                      <span class="scene-seq-idx">{{ aIdx + 1 }}</span>
                      <span class="scene-seq-label">{{ act.label }}</span>
                      <div class="scene-seq-ops">
                        <button type="button" class="edit-mini-btn" :disabled="aIdx === 0" @click="moveSceneAction(aIdx, aIdx - 1)">↑</button>
                        <button type="button" class="edit-mini-btn" :disabled="aIdx === sceneForm.actions.length - 1" @click="moveSceneAction(aIdx, aIdx + 1)">↓</button>
                        <button type="button" class="edit-mini-btn danger" @click="sceneForm.actions.splice(aIdx, 1)">×</button>
                      </div>
                    </div>
                  </div>
                </div>

                <n-button block size="small" type="primary" :loading="savingScene" @click="handleSaveScene">
                  {{ editingSceneId ? "保存场景修改" : "保存一键场景" }}
                </n-button>
              </div>

              <div v-if="scenes.length === 0 && !showNewSceneForm" class="ir-empty">
                还没有一键场景，点右上角「+ 新建场景」即可组合多台设备动作（如晚安、回家）。
              </div>
              <div v-else-if="scenes.length > 0" class="auto-list">
                <div v-for="scn in scenes" :key="scn.id" class="auto-item">
                  <div class="auto-item-info">
                    <div class="auto-item-title">
                      <span class="scene-card-ico">{{ scn.icon }}</span>
                      <strong>{{ scn.name }}</strong>
                      <span class="tpl-badge">{{ scn.actions.length }} 个动作</span>
                    </div>
                    <div class="auto-item-sub">
                      {{ scn.actions.map((a) => a.label).join(" → ") }}
                    </div>
                  </div>
                  <div class="auto-item-actions">
                    <n-button size="tiny" type="primary" @click="handleRunScene(scn)">▶ 执行</n-button>
                    <n-button size="tiny" secondary @click="startEditScene(scn)">编辑</n-button>
                    <n-popconfirm @positive-click="handleDeleteScene(scn.id)">
                      <template #trigger>
                        <n-button size="tiny" quaternary type="error">删除</n-button>
                      </template>
                      删除场景「{{ scn.name }}」？
                    </n-popconfirm>
                  </div>
                </div>
              </div>
            </div>
          </div>

          <!-- Sub-Tab B: Cloud Schedules & Quick Countdown -->
          <div v-else class="form-stack">
            <div v-if="allAcBindings.length > 0" class="auto-block">
              <div class="auto-block-title">⏱ 快速倒计时关空调</div>
              <div class="field">
                <n-select
                  v-model:value="quickOffBindingId"
                  size="small"
                  :options="allAcBindings.map((b) => ({ label: `${deviceNameByMac(b.deviceMac)} - ${b.name}`, value: b.id }))"
                />
              </div>
              <div class="quick-delay-row">
                <button
                  v-for="mins in [30, 60, 120, 180]"
                  :key="mins"
                  type="button"
                  class="test-send-pill"
                  :disabled="savingSchedule"
                  @click="handleQuickCountdownOff(mins)"
                >
                  {{ mins < 60 ? `${mins} 分钟后关` : `${mins / 60} 小时后关` }}
                </button>
              </div>
            </div>

            <div class="auto-block">
              <div class="section-header">
                <div class="auto-block-title">🗓 定时任务列表 ({{ schedules.length }})</div>
                <n-button size="tiny" type="primary" secondary @click="showNewScheduleForm = !showNewScheduleForm">
                  {{ showNewScheduleForm ? "取消" : "+ 新建定时" }}
                </n-button>
              </div>

              <div v-if="showNewScheduleForm" class="auto-form-card">
                <div class="field">
                  <label class="field-label">定时名称</label>
                  <n-input v-model:value="scheduleForm.name" size="small" placeholder="例如：下班前开客厅空调、睡前关机" />
                </div>
                <div class="field">
                  <label class="field-label">重复周期</label>
                  <div class="seg-4">
                    <button
                      v-for="opt in scheduleKindOptions"
                      :key="opt.value"
                      type="button"
                      class="seg-btn"
                      :class="{ active: scheduleForm.kind === opt.value }"
                      @click="scheduleForm.kind = opt.value"
                    >
                      {{ opt.label }}
                    </button>
                  </div>
                </div>
                <div class="field">
                  <label class="field-label">执行时间（本地时间 HH:MM）</label>
                  <input v-model="scheduleForm.timeHhmm" type="time" class="native-time-input" />
                </div>
                <div class="field">
                  <label class="field-label">执行目标</label>
                  <div class="seg-2">
                    <button
                      type="button"
                      class="seg-btn"
                      :class="{ active: scheduleForm.targetType === 'ac' }"
                      @click="scheduleForm.targetType = 'ac'"
                    >
                      控制空调
                    </button>
                    <button
                      type="button"
                      class="seg-btn"
                      :class="{ active: scheduleForm.targetType === 'scene' }"
                      @click="scheduleForm.targetType = 'scene'"
                    >
                      执行一键场景
                    </button>
                  </div>
                </div>
                <template v-if="scheduleForm.targetType === 'ac'">
                  <div class="field">
                    <label class="field-label">目标空调</label>
                    <n-select
                      v-model:value="scheduleForm.bindingId"
                      size="small"
                      :options="allAcBindings.map((b) => ({ label: `${deviceNameByMac(b.deviceMac)} - ${b.name}`, value: b.id }))"
                    />
                  </div>
                  <div class="field">
                    <label class="field-label">开关与模式</label>
                    <div class="seg-3">
                      <button type="button" class="seg-btn" :class="{ active: !scheduleForm.acPower }" @click="scheduleForm.acPower = false">关机</button>
                      <button type="button" class="seg-btn" :class="{ active: scheduleForm.acPower && scheduleForm.acMode === 'cool' }" @click="scheduleForm.acPower = true; scheduleForm.acMode = 'cool'">制冷</button>
                      <button type="button" class="seg-btn" :class="{ active: scheduleForm.acPower && scheduleForm.acMode === 'heat' }" @click="scheduleForm.acPower = true; scheduleForm.acMode = 'heat'">制热</button>
                    </div>
                  </div>
                  <div v-if="scheduleForm.acPower" class="field">
                    <label class="field-label">目标温度 (°C)</label>
                    <n-input-number v-model:value="scheduleForm.acTemp" :min="16" :max="30" size="small" style="width: 100%" />
                  </div>
                </template>
                <template v-else>
                  <div class="field">
                    <label class="field-label">选择场景</label>
                    <n-select
                      v-model:value="scheduleForm.sceneId"
                      size="small"
                      :options="scenes.map((s) => ({ label: `${s.icon} ${s.name}`, value: s.id }))"
                    />
                  </div>
                </template>
                <n-button block size="small" type="primary" :loading="savingSchedule" @click="handleCreateSchedule">
                  保存定时任务
                </n-button>
              </div>

              <div v-if="schedules.length === 0 && !showNewScheduleForm" class="ir-empty">暂无云端定时任务</div>
              <div v-else-if="schedules.length > 0" class="auto-list">
                <div v-for="sch in schedules" :key="sch.id" class="auto-item">
                  <div class="auto-item-info">
                    <div class="auto-item-title">
                      <strong>{{ sch.name }}</strong>
                      <span class="tpl-badge">{{ scheduleKindLabel(sch.kind) }}</span>
                      <span v-if="sch.timeHhmm" class="tpl-badge proto">{{ sch.timeHhmm }}</span>
                    </div>
                    <div class="auto-item-sub">
                      <span v-if="sch.enabled && sch.nextRunAt">下次执行：{{ formatDateTime(sch.nextRunAt) }}</span>
                      <span v-else>已停用 / 已完成</span>
                    </div>
                  </div>
                  <div class="auto-item-actions">
                    <n-switch
                      :value="sch.enabled"
                      size="small"
                      @update:value="(v) => handleToggleSchedule(sch.id, v)"
                    />
                    <n-popconfirm @positive-click="handleDeleteSchedule(sch.id)">
                      <template #trigger>
                        <n-button size="tiny" quaternary type="error">删除</n-button>
                      </template>
                      删除定时「{{ sch.name }}」？
                    </n-popconfirm>
                  </div>
                </div>
              </div>
            </div>
          </div>
        </div>
      </template>

      <!-- ==================== TAB 3: REMOTE LIBRARY & SMART ENROLLMENT ==================== -->
      <template v-else-if="activeTab === 'library'">
        <!-- Smart Enrollment Hero Banner -->
        <div class="ir-card wizard-banner-card">
          <div class="wizard-banner-body">
            <div class="wizard-banner-icon">🎯</div>
            <div class="wizard-banner-text">
              <div class="wizard-banner-title">智能录入新遥控器</div>
              <div class="wizard-banner-desc">
                对着 ESP32 按原装遥控器 1~3 个键，自动识别品牌并一键生成整套遥控器
              </div>
            </div>
          </div>
          <n-button block type="primary" @click="openWizardView()">
            开始录入 / 拍照识别遥控器
          </n-button>
        </div>

        <div class="ir-card">
          <div class="section-header">
            <div class="section-title">公用遥控器模板库</div>
            <div class="inline-actions">
              <n-button size="tiny" secondary :type="tplSortAlpha ? 'primary' : 'default'" @click="tplSortAlpha = !tplSortAlpha">
                {{ tplSortAlpha ? "A-Z" : "默认" }}
              </n-button>
              <n-button size="tiny" quaternary @click="openCreateTplView">+ 手动新建</n-button>
            </div>
          </div>

          <div class="category-filter-bar h-scroll">
            <button
              v-for="cat in categoryFilterOptions"
              :key="cat.value"
              type="button"
              class="cat-pill"
              :class="{ active: tplCategoryFilter === cat.value }"
              @click="tplCategoryFilter = cat.value"
            >
              {{ cat.label }}
            </button>
          </div>

          <div class="tpl-search-bar">
            <n-input v-model:value="tplSearch" size="small" clearable placeholder="搜索品牌、遥控器名称或协议（如：格力 / 康佳 / 索尼 / NEC）" />
          </div>

          <div v-if="filteredTemplates.length === 0" class="ir-empty">没有匹配的遥控器模板</div>
          <div v-else class="tpl-list">
            <div v-for="tpl in filteredTemplates" :key="tpl.id" class="tpl-item">
              <div class="tpl-main">
                <div class="tpl-name">
                  <span>{{ tpl.name }}</span>
                  <span class="tpl-badge">{{ categoryLabelMap[tpl.category || (tpl.kind === "ac" ? "ac" : "custom")] || "自定义" }}</span>
                  <span class="tpl-badge proto">{{ tpl.protocol.toUpperCase() }}</span>
                </div>
                <div class="tpl-sub">
                  {{ tpl.kind === "ac" ? `完整空调面板${tpl.buttons.length ? ` + ${tpl.buttons.length} 扩展键` : ""}` : `${tpl.buttons.length} 个按键` }}
                  · 已绑定 {{ countTemplateBindings(tpl.id) }} 台设备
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

      <!-- ==================== TAB 4: DEVICES, OTA & LOGS ==================== -->
      <template v-else>
        <!-- Quick Preferences Card (Button Sound Toggle) -->
        <div class="ir-card pref-inline-card">
          <div class="pref-inline-info">
            <span class="pref-inline-title">{{ soundEnabled ? "🔊 按键音效已开启" : "🔇 按键音效已静音" }}</span>
            <span class="pref-inline-sub">点按遥控器按钮时的清脆反馈音</span>
          </div>
          <n-switch :value="soundEnabled" size="small" @update:value="toggleSound" />
        </div>

        <!-- Signed Wi-Fi OTA Firmware Management Card -->
        <div class="ir-card ota-card">
          <div class="section-header">
            <div class="section-title">🛡️ 无线固件升级 (ECDSA 签名 OTA)</div>
            <div class="inline-actions">
              <input
                ref="fwFileInputRef"
                type="file"
                accept=".ssfw"
                style="display: none"
                @change="handleFirmwareFileSelected"
              />
              <n-button size="tiny" type="primary" secondary :loading="fwUploading" @click="triggerFwFileSelect">
                上传 .ssfw 签名包
              </n-button>
            </div>
          </div>

          <div v-if="firmwareInfo.hasFirmware" class="ota-meta-box">
            <div class="ota-meta-top">
              <div class="ota-ver-row">
                <span class="ota-ver-badge">v{{ firmwareInfo.version }}</span>
                <span class="ota-sig-badge">✓ ECDSA 签名</span>
                <span class="ota-size-text">{{ (firmwareInfo.size / 1024).toFixed(0) }} KB</span>
              </div>
              <div class="ota-auto-row">
                <span class="ota-auto-label">自动升级</span>
                <n-switch
                  :value="firmwareInfo.autoUpgrade"
                  size="small"
                  :loading="fwSettingSaving"
                  @update:value="handleToggleAutoUpgrade"
                />
              </div>
            </div>
            <div class="ota-meta-sub">
              SHA-256: {{ firmwareInfo.sha256.slice(0, 16) }}… · 上传于 {{ formatTime(firmwareInfo.uploadedAt) }}
            </div>
            <div v-if="outdatedOnlineCount > 0" class="ota-batch-row">
              <n-popconfirm @positive-click="handleTriggerOta('all', true)">
                <template #trigger>
                  <n-button size="small" type="primary" block :loading="otaTriggering === 'all'">
                    ⬆️ 一键升级 {{ outdatedOnlineCount }} 台旧版在线设备至 v{{ firmwareInfo.version }}
                  </n-button>
                </template>
                向所有低于 v{{ firmwareInfo.version }} 的在线 ESP32 推送无线升级？
              </n-popconfirm>
            </div>
          </div>
          <div v-else class="ota-empty-box">
            尚未上传固件包。在电脑终端运行 <code>esp-pkg</code> 生成带 ECDSA 签名的 <code>.ssfw</code> 文件，点击右上角上传即可无线升级家里所有 ESP32。
          </div>
        </div>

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
                  <span v-if="dev.online && hasNewerFirmware(dev)" class="ota-update-pill">
                    可升 v{{ firmwareInfo.version }}
                  </span>
                </div>
                <div class="device-mgr-sub">
                  MAC: {{ dev.mac || dev.deviceId }}
                  <span v-if="dev.ip"> · IP: {{ dev.ip }}</span>
                </div>
                <div v-if="otaStatusByDevice[dev.deviceId]" class="ota-progress-box" :class="otaStatusByDevice[dev.deviceId].state">
                  <div class="ota-progress-head">
                    <span>{{ otaStatusByDevice[dev.deviceId].message }}</span>
                    <span>{{ otaStatusByDevice[dev.deviceId].progress }}%</span>
                  </div>
                  <div class="ota-progress-track">
                    <div class="ota-progress-fill" :style="{ width: `${otaStatusByDevice[dev.deviceId].progress}%` }" />
                  </div>
                </div>
              </div>
              <div class="device-mgr-actions">
                <n-button
                  v-if="dev.online"
                  size="tiny"
                  secondary
                  @click="openCliView(dev)"
                >
                  &gt;_ 命令
                </n-button>
                <n-popconfirm
                  v-if="dev.online && firmwareInfo.hasFirmware"
                  @positive-click="handleTriggerOta(dev.deviceId, false)"
                >
                  <template #trigger>
                    <n-button
                      size="tiny"
                      :type="hasNewerFirmware(dev) ? 'primary' : 'default'"
                      :secondary="!hasNewerFirmware(dev)"
                      :loading="otaTriggering === dev.deviceId"
                    >
                      ⬆️ {{ hasNewerFirmware(dev) ? "升级" : "重刷" }}
                    </n-button>
                  </template>
                  将「{{ dev.name }}」(v{{ dev.firmware }}) 无线刷入签名固件 v{{ firmwareInfo.version }}？
                </n-popconfirm>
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
  NSwitch,
  useMessage,
} from "naive-ui";
import {
  addIrTemplateButton,
  bindIrTemplate,
  clearIrLogs,
  copyIrBindingState,
  createIrScene,
  createIrSchedule,
  createIrTemplate,
  deleteIrBinding,
  deleteIrDevice,
  deleteIrScene,
  deleteIrSchedule,
  deleteIrTemplate,
  deleteIrTemplateButton,
  fetchAiProfiles,
  fetchIrState,
  identifyIrByModelOrImage,
  matchIrPresets,
  quickBuildIrRemote,
  renameIrDevice,
  reorderIrDevices,
  runIrScene,
  sendIrCliCommand,
  sendIrCommand,
  setIrFirmwareAutoUpgrade,
  setIrLearnMode,
  triggerIrOta,
  updateIrScene,
  updateIrSchedule,
  updateIrTemplate,
  uploadIrFirmwarePackage,
  type AiProfile,
  type IrAcFan,
  type IrAcMode,
  type IrAcState,
  type IrCapturePayload,
  type IrCustomButton,
  type IrDeviceBinding,
  type IrDeviceInfo,
  type IrFirmwareInfo,
  type IrLogEntry,
  type IrOtaStatusEvent,
  type IrPresetMatch,
  type IrPresetTestButton,
  type IrRemoteTemplate,
  type IrScene,
  type IrSceneAction,
  type IrSchedule,
} from "@/api";

const message = useMessage();

const SOUND_STORAGE_KEY = "space_station_ir_sound";
const soundEnabled = ref<boolean>(
  typeof localStorage === "undefined" ? true : localStorage.getItem(SOUND_STORAGE_KEY) !== "0",
);
let audioCtx: AudioContext | null = null;

function playClickSound() {
  if (!soundEnabled.value || typeof window === "undefined") return;
  try {
    const AudioCtor =
      window.AudioContext || (window as unknown as { webkitAudioContext?: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtor) return;
    if (!audioCtx) audioCtx = new AudioCtor();
    if (audioCtx.state === "suspended") void audioCtx.resume();

    const now = audioCtx.currentTime;
    const osc = audioCtx.createOscillator();
    const gain = audioCtx.createGain();
    osc.type = "triangle";
    osc.frequency.setValueAtTime(1150, now);
    osc.frequency.exponentialRampToValueAtTime(380, now + 0.018);

    gain.gain.setValueAtTime(0.16, now);
    gain.gain.exponentialRampToValueAtTime(0.001, now + 0.022);

    osc.connect(gain);
    gain.connect(audioCtx.destination);
    osc.start(now);
    osc.stop(now + 0.025);
  } catch {
    // ignore audio restrictions
  }
}

function toggleSound() {
  soundEnabled.value = !soundEnabled.value;
  try {
    localStorage.setItem(SOUND_STORAGE_KEY, soundEnabled.value ? "1" : "0");
  } catch {
    // ignore
  }
  if (soundEnabled.value) playClickSound();
}

function triggerHaptic(ms = 15) {
  playClickSound();
  try {
    if (typeof navigator !== "undefined" && typeof navigator.vibrate === "function") {
      navigator.vibrate(ms);
    }
  } catch {
    // ignore unsupported environments
  }
}

type SubView = null | "wizard" | "bind" | "copy" | "createTpl" | "addBtn" | "renameDev" | "cli";
const subView = ref<SubView>(null);

const activeTab = ref<"control" | "automation" | "library" | "devices">("control");
const devices = ref<IrDeviceInfo[]>([]);
const templates = ref<IrRemoteTemplate[]>([]);
const bindings = ref<IrDeviceBinding[]>([]);
const logs = ref<IrLogEntry[]>([]);
const captures = ref<IrCapturePayload[]>([]);
const scenes = ref<IrScene[]>([]);
const schedules = ref<IrSchedule[]>([]);

// --- Edit Mode, In-Place Edit, Long-Press Repeat & Real tx_ack State ---
const customEditMode = ref<boolean>(false);
const editingButtonId = ref<string>("");
let holdDelayTimer: number | null = null;
let holdRepeatTimer: number | null = null;
const pendingTxMap = new Map<string, { label: string; timer: number }>();

// --- Automation (Scenes & Schedules) Form State ---
const autoSubTab = ref<"scenes" | "schedules">("scenes");
const quickOffBindingId = ref<string>("");
const showNewScheduleForm = ref<boolean>(false);
const savingSchedule = ref<boolean>(false);
const scheduleForm = reactive({
  name: "",
  kind: "daily" as "once" | "daily" | "weekdays" | "weekends",
  timeHhmm: "18:30",
  targetType: "ac" as "ac" | "scene",
  bindingId: "",
  acPower: true,
  acMode: "heat" as IrAcMode,
  acTemp: 23,
  sceneId: "",
});
const scheduleKindOptions: Array<{ label: string; value: "once" | "daily" | "weekdays" | "weekends" }> = [
  { label: "每天", value: "daily" },
  { label: "工作日", value: "weekdays" },
  { label: "周末", value: "weekends" },
  { label: "仅一次", value: "once" },
];
const showNewSceneForm = ref<boolean>(false);
const editingSceneId = ref<string>("");
const savingScene = ref<boolean>(false);
const sceneStepBindingId = ref<string>("");
const sceneStepButtonId = ref<string>("");
const sceneStepAc = reactive({
  power: true,
  mode: "cool" as IrAcMode,
  temp: 26,
  sleep: false,
});
const sceneForm = reactive({
  name: "",
  icon: "🌙",
  actions: [] as IrSceneAction[],
});

const selectedDeviceId = ref<string>("");
const activeBindingId = ref<string>("");
const learnDeviceId = ref<string>("");
const tplSearch = ref<string>("");
const tplCategoryFilter = ref<string>("all");
const tplSortAlpha = ref<boolean>(false);
const sending = ref(false);
const savingOrder = ref(false);

// --- Smart Enrollment Wizard State ---
const wizardMode = ref<"ir" | "model">("ir");
const wizardDeviceId = ref<string>("");
const wizardActiveLearnDevId = ref<string>("");
const wizardListening = ref<boolean>(false);
const wizardAutoBind = ref<boolean>(true);
const wizardCaptures = ref<IrCapturePayload[]>([]);
const wizardMatches = ref<IrPresetMatch[]>([]);
const wizardMatching = ref<boolean>(false);
const wizardShowRaw = ref<boolean>(false);
const wizardBuildingId = ref<string>("");
const wizardConverting = ref<boolean>(false);

// --- Model / Photo Identification State ---
const aiProfiles = ref<AiProfile[]>([]);
const idQuery = ref<string>("");
const idPhotoPreview = ref<string>("");
const idPhotoInputRef = ref<HTMLInputElement | null>(null);
const idUseAi = ref<boolean>(false);
const idProfileId = ref<string>("");
const idRunning = ref<boolean>(false);
const idReason = ref<string>("");
const idResultMode = ref<"local" | "ai">("local");

// --- Single-Key Capture State inside addBtn ---
const btnCapturing = ref<boolean>(false);
const btnCaptureDeviceId = ref<string>("");
const btnCapturedSummary = ref<string>("");
const btnCapturedRawDump = ref<string>("");
const btnShowRaw = ref<boolean>(false);
const btnShowManual = ref<boolean>(false);

const categoryLabelMap: Record<string, string> = {
  ac: "空调",
  tv: "电视",
  fan: "风扇",
  stb: "机顶盒",
  custom: "自定义",
};

const categoryFilterOptions = [
  { label: "全部", value: "all" },
  { label: "❄️ 空调", value: "ac" },
  { label: "📺 电视", value: "tv" },
  { label: "🌀 风扇", value: "fan" },
  { label: "📡 机顶盒", value: "stb" },
  { label: "✨ 自定义", value: "custom" },
];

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

// --- Signed OTA & Wireless CLI State ---
const firmwareInfo = ref<IrFirmwareInfo>({
  hasFirmware: false,
  version: "",
  size: 0,
  sha256: "",
  uploadedAt: "",
  autoUpgrade: false,
});
const fwFileInputRef = ref<HTMLInputElement | null>(null);
const fwUploading = ref(false);
const fwSettingSaving = ref(false);
const otaTriggering = ref<string>("");
const otaStatusByDevice = reactive<Record<string, IrOtaStatusEvent>>({});

interface CliHistoryEntry {
  requestId: string;
  command: string;
  output: string;
  pending: boolean;
  time: string;
}
const cliDeviceId = ref<string>("");
const cliDeviceName = ref<string>("");
const cliInput = ref<string>("");
const cliSending = ref(false);
const cliHistory = ref<CliHistoryEntry[]>([]);
const cliQuickCommands = [
  { label: "状态 show", cmd: "show" },
  { label: "测试格力 23°C", cmd: "test gree heat 23" },
  { label: "心跳 5s", cmd: "set heartbeat 5" },
  { label: "重连", cmd: "reconnect" },
  { label: "重启", cmd: "reboot" },
];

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
  { label: "Konka (康佳 16位)", value: "konka" },
  { label: "Sony", value: "sony" },
  { label: "Samsung", value: "samsung" },
  { label: "LG", value: "lg" },
  { label: "RC5", value: "rc5" },
  { label: "RC6", value: "rc6" },
  { label: "Panasonic", value: "panasonic" },
];

const onlineDevices = computed(() => devices.value.filter((d) => d.online));
const onlineDevicesCount = computed(() => onlineDevices.value.length);

const targetTemplateName = computed(() => {
  const tpl = templates.value.find((t) => t.id === btnForm.templateId);
  return tpl ? tpl.name : "未选择模板";
});

const filteredTemplates = computed(() => {
  const q = tplSearch.value.trim().toLowerCase();
  let list = templates.value;
  if (tplCategoryFilter.value !== "all") {
    list = list.filter((t) => (t.category || (t.kind === "ac" ? "ac" : "custom")) === tplCategoryFilter.value);
  }
  if (q) {
    list = list.filter(
      (t) =>
        t.name.toLowerCase().includes(q) ||
        (t.brand || "").toLowerCase().includes(q) ||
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
    if (data.firmware) firmwareInfo.value = data.firmware;
    if (data.scenes) scenes.value = data.scenes;
    if (data.schedules) schedules.value = data.schedules;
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
        for (const d of devices.value) {
          const st = otaStatusByDevice[d.deviceId];
          if (st && d.online && (st.state === "rebooting" || (st.version && d.firmware && compareVersions(d.firmware, st.version) >= 0))) {
            delete otaStatusByDevice[d.deviceId];
            if (st.state === "rebooting") {
              message.success(`「${d.name || d.deviceId}」已成功升级至 v${d.firmware}`);
            }
          }
        }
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
        const cap = msg.capture as IrCapturePayload;
        captures.value = [cap, ...captures.value].slice(0, 20);
        if (subView.value === "wizard") {
          void handleWizardCaptureReceived(cap);
        } else if (subView.value === "addBtn" && btnCapturing.value) {
          void handleSingleKeyCaptureReceived(cap);
        } else {
          message.info(`云端识别：${cap.protocol || "UNKNOWN"}${cap.code ? ` ${cap.code}` : ""}`);
        }
      } else if (msg.type === "tx_ack" && msg.payload) {
        const reqId = String(msg.payload.requestId || "");
        const pending = reqId ? pendingTxMap.get(reqId) : undefined;
        if (pending) {
          window.clearTimeout(pending.timer);
          pendingTxMap.delete(reqId);
          if (msg.payload.ok === false) {
            message.error(msg.payload.message || `发射失败：${pending.label}`);
          } else {
            message.success(`✓ 已发射：${pending.label}`, { duration: 1200 });
          }
        } else if (msg.payload.ok === false) {
          message.error(msg.payload.message || "设备发射失败");
        }
      } else if (msg.type === "scenes_changed" && Array.isArray(msg.scenes)) {
        scenes.value = msg.scenes;
      } else if (msg.type === "schedules_changed" && Array.isArray(msg.schedules)) {
        schedules.value = msg.schedules;
      } else if (msg.type === "firmware_changed" && msg.firmware) {
        firmwareInfo.value = msg.firmware;
      } else if (msg.type === "ota_status" && msg.deviceId) {
        const st: IrOtaStatusEvent = {
          deviceId: msg.deviceId,
          state: msg.state || "",
          progress: typeof msg.progress === "number" ? msg.progress : 0,
          version: msg.version || "",
          message: msg.message || "",
        };
        otaStatusByDevice[st.deviceId] = st;
        if (st.state === "rebooting") {
          message.success(`设备已验签通过，正在重启至 v${st.version}`);
        } else if (st.state === "error") {
          message.error(`OTA 失败：${st.message}`);
        }
      } else if (msg.type === "cli_result" && msg.deviceId) {
        const reqId = msg.requestId || "";
        const entry = cliHistory.value.find((e) => e.requestId && e.requestId === reqId);
        if (entry) {
          entry.output = msg.output || "";
          entry.pending = false;
        } else if (msg.deviceId === cliDeviceId.value) {
          cliHistory.value.push({
            requestId: reqId,
            command: msg.command || "",
            output: msg.output || "",
            pending: false,
            time: new Date().toLocaleTimeString("zh-CN", { hour12: false }),
          });
        }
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

function registerPendingTxAck(requestId: string | undefined, label: string, silent = false) {
  if (!requestId) {
    if (!silent) message.success(`已下发：${label}`, { duration: 1200 });
    return;
  }
  if (silent) return;
  const timer = window.setTimeout(() => {
    pendingTxMap.delete(requestId);
    message.warning(`已下发「${label}」，但设备未在 3.5s 内确认回执`, { duration: 2200 });
  }, 3500);
  pendingTxMap.set(requestId, { label, timer });
}

async function sendAcPatch(patch: Partial<IrAcState>) {
  if (!activeBinding.value) return;
  triggerHaptic(15);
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
    const label = nextState.power ? `${modeLabelMap[nextState.mode]} ${nextState.temp}°C` : "关机";
    registerPendingTxAck(res.requestId, label);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "发送失败");
  } finally {
    sending.value = false;
  }
}

async function handleSendCustomButton(btn: IrCustomButton, silent = false) {
  if (!activeBinding.value) return;
  triggerHaptic(15);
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
    const res = await sendIrCommand(payload);
    registerPendingTxAck(res.requestId, btn.label, silent);
  } catch (err) {
    if (!silent) message.error(err instanceof Error ? err.message : "发送失败");
  }
}

const pressingBtnId = ref<string>("");
const repeatingBtnId = ref<string>("");
const repeatCount = ref<number>(0);
const flashingBtnId = ref<string>("");
let flashTimer: number | null = null;
let pressActive = false;
let pressMoved = false;
let pressDidRepeat = false;
let pressStartX = 0;
let pressStartY = 0;
let lastTouchEndAt = 0;

function flashButton(btnId: string) {
  flashingBtnId.value = "";
  if (flashTimer !== null) window.clearTimeout(flashTimer);
  // Trigger reflow on next tick so repeated flashes re-animate crisply
  window.setTimeout(() => {
    flashingBtnId.value = btnId;
    flashTimer = window.setTimeout(() => {
      flashingBtnId.value = "";
      flashTimer = null;
    }, 220);
  }, 0);
}

function stopButtonHold() {
  if (holdDelayTimer !== null) {
    window.clearTimeout(holdDelayTimer);
    holdDelayTimer = null;
  }
  if (holdRepeatTimer !== null) {
    window.clearInterval(holdRepeatTimer);
    holdRepeatTimer = null;
  }
  pressingBtnId.value = "";
  repeatingBtnId.value = "";
  repeatCount.value = 0;
}

function cancelButtonPress() {
  pressActive = false;
  pressMoved = true;
  stopButtonHold();
}

function beginButtonPress(btn: IrCustomButton, x: number, y: number) {
  stopButtonHold();
  pressActive = true;
  pressMoved = false;
  pressDidRepeat = false;
  pressingBtnId.value = btn.id;
  pressStartX = x;
  pressStartY = y;

  holdDelayTimer = window.setTimeout(() => {
    if (!pressActive || pressMoved) return;
    pressDidRepeat = true;
    repeatingBtnId.value = btn.id;
    repeatCount.value = 1;
    flashButton(btn.id);
    void handleSendCustomButton(btn, true);
    holdRepeatTimer = window.setInterval(() => {
      if (!pressActive || pressMoved) {
        stopButtonHold();
        return;
      }
      repeatCount.value += 1;
      flashButton(btn.id);
      void handleSendCustomButton(btn, true);
    }, 240);
  }, 380);
}

function finishButtonPress(btn: IrCustomButton) {
  const shouldTap = pressActive && !pressMoved && !pressDidRepeat;
  const repeatedTimes = pressDidRepeat ? repeatCount.value : 0;
  pressActive = false;
  stopButtonHold();
  if (shouldTap) {
    flashButton(btn.id);
    void handleSendCustomButton(btn, false);
  } else if (repeatedTimes > 0) {
    message.success(`✓ 已连发 ${repeatedTimes} 次：${btn.label}`, { duration: 1200 });
  }
}

function onBtnTouchStart(btn: IrCustomButton, ev: TouchEvent) {
  const t = ev.touches[0];
  beginButtonPress(btn, t ? t.clientX : 0, t ? t.clientY : 0);
}

function onBtnTouchMove(ev: TouchEvent) {
  if (!pressActive) return;
  const t = ev.touches[0];
  if (!t) return;
  if (Math.abs(t.clientX - pressStartX) > 10 || Math.abs(t.clientY - pressStartY) > 10) {
    cancelButtonPress();
  }
}

function onBtnTouchEnd(btn: IrCustomButton, ev: TouchEvent) {
  lastTouchEndAt = Date.now();
  if (pressDidRepeat && ev.cancelable) ev.preventDefault();
  finishButtonPress(btn);
}

function onBtnMouseDown(btn: IrCustomButton, ev: MouseEvent) {
  if (Date.now() - lastTouchEndAt < 600) return;
  beginButtonPress(btn, ev.clientX, ev.clientY);
}

function onBtnMouseUp(btn: IrCustomButton) {
  if (Date.now() - lastTouchEndAt < 600) return;
  finishButtonPress(btn);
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

async function setWizardLearnDevice(targetDevId: string) {
  const prev = wizardActiveLearnDevId.value;
  if (prev && prev !== targetDevId) {
    wizardActiveLearnDevId.value = "";
    wizardListening.value = false;
    try {
      await setIrLearnMode(prev, false);
    } catch {
      // ignore
    }
  }
  if (!targetDevId) {
    wizardListening.value = false;
    return;
  }
  if (wizardActiveLearnDevId.value === targetDevId && wizardListening.value) return;
  try {
    await setIrLearnMode(targetDevId, true);
    wizardActiveLearnDevId.value = targetDevId;
    wizardListening.value = true;
  } catch (err) {
    wizardActiveLearnDevId.value = "";
    wizardListening.value = false;
    message.error(err instanceof Error ? err.message : "开启接收失败");
  }
}

async function closeSubView() {
  if (subView.value === "wizard") {
    await setWizardLearnDevice("");
  }
  if (subView.value === "addBtn" && btnCapturing.value && btnCaptureDeviceId.value) {
    btnCapturing.value = false;
    try {
      await setIrLearnMode(btnCaptureDeviceId.value, false);
    } catch {
      // ignore on exit
    }
  }
  subView.value = null;
}

async function openWizardView(initialMode?: "ir" | "model") {
  const targetDev =
    (activeDevice.value?.online ? activeDevice.value.deviceId : "") ||
    onlineDevices.value[0]?.deviceId ||
    "";
  wizardDeviceId.value = targetDev;
  wizardCaptures.value = [];
  wizardMatches.value = [];
  wizardShowRaw.value = false;
  wizardAutoBind.value = !!activeDevice.value;
  idQuery.value = "";
  idPhotoPreview.value = "";
  idReason.value = "";
  wizardMode.value = initialMode || (targetDev ? "ir" : "model");
  subView.value = "wizard";

  // Load configured AI profiles silently for optional vision/model identification
  void fetchAiProfiles()
    .then((list) => {
      aiProfiles.value = list || [];
      if (aiProfiles.value.length > 0 && !idProfileId.value) {
        idProfileId.value = aiProfiles.value[0].id;
      }
    })
    .catch(() => {});

  if (wizardMode.value === "ir" && targetDev) {
    await setWizardLearnDevice(targetDev);
  } else {
    await setWizardLearnDevice("");
  }
}

async function switchWizardMode(mode: "ir" | "model") {
  if (wizardMode.value === mode) return;
  wizardMode.value = mode;
  wizardMatches.value = [];
  idReason.value = "";
  if (mode === "ir") {
    await setWizardLearnDevice(wizardDeviceId.value);
  } else {
    await setWizardLearnDevice("");
  }
}

function triggerIdPhotoSelect() {
  idPhotoInputRef.value?.click();
}

function clearIdPhoto() {
  idPhotoPreview.value = "";
}

function handleIdPhotoSelected(ev: Event) {
  const input = ev.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  const reader = new FileReader();
  reader.onload = () => {
    const img = new Image();
    img.onload = () => {
      const maxDim = 1024;
      let w = img.width;
      let h = img.height;
      if (w > maxDim || h > maxDim) {
        const scale = maxDim / Math.max(w, h);
        w = Math.round(w * scale);
        h = Math.round(h * scale);
      }
      const canvas = document.createElement("canvas");
      canvas.width = w;
      canvas.height = h;
      const ctx = canvas.getContext("2d");
      if (ctx) {
        ctx.drawImage(img, 0, 0, w, h);
        idPhotoPreview.value = canvas.toDataURL("image/jpeg", 0.82);
        if (aiProfiles.value.length > 0) idUseAi.value = true;
      }
    };
    img.src = String(reader.result || "");
  };
  reader.readAsDataURL(file);
}

async function handleRunIdentify() {
  const q = idQuery.value.trim();
  const img = idPhotoPreview.value;
  if (!q && !img) return;
  idRunning.value = true;
  idReason.value = "";
  try {
    const wantAi = !!img || (idUseAi.value && aiProfiles.value.length > 0);
    const res = await identifyIrByModelOrImage({
      query: q,
      imageDataUrl: img || undefined,
      profileId: wantAi ? idProfileId.value : undefined,
      useAi: wantAi,
    });
    idResultMode.value = res.mode;
    idReason.value = res.reason || "";
    wizardMatches.value = res.matches || [];
  } catch (err) {
    message.error(err instanceof Error ? err.message : "识别失败");
  } finally {
    idRunning.value = false;
  }
}

async function handleWizardDeviceChange(nextDevId: string) {
  wizardDeviceId.value = nextDevId;
  if (wizardMode.value === "ir") {
    await setWizardLearnDevice(nextDevId);
  } else {
    await setWizardLearnDevice("");
  }
}

function resetWizardSession() {
  wizardCaptures.value = [];
  wizardMatches.value = [];
  wizardShowRaw.value = false;
}

async function handleWizardCaptureReceived(cap: IrCapturePayload) {
  // Deduplicate identical consecutive signal so accidental double-presses don't clutter
  const dup = wizardCaptures.value.some(
    (c) => c.protocol === cap.protocol && cap.code && c.code === cap.code,
  );
  if (!dup) {
    wizardCaptures.value = [...wizardCaptures.value, cap];
  }
  wizardMatching.value = true;
  try {
    const res = await matchIrPresets(wizardCaptures.value);
    wizardMatches.value = res.matches || [];
  } catch (err) {
    message.error(err instanceof Error ? err.message : "匹配码库失败");
  } finally {
    wizardMatching.value = false;
  }
}

async function handleWizardTestKey(tb: IrPresetTestButton) {
  const targetDev = wizardDeviceId.value || activeDevice.value?.deviceId || "";
  if (!targetDev) {
    message.warning("请先选择在线设备");
    return;
  }
  triggerHaptic(15);
  sending.value = true;
  try {
    await sendIrCommand({
      deviceId: targetDev,
      type: "key",
      protocol: tb.protocol,
      code: tb.code,
      bits: tb.bits,
    });
    message.success(`已试发「${tb.label}」，请观察电器是否有反应`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "试发失败");
  } finally {
    sending.value = false;
  }
}

async function handleWizardTestAc(m: IrPresetMatch) {
  const targetDev = wizardDeviceId.value || activeDevice.value?.deviceId || "";
  if (!targetDev) {
    message.warning("请先选择在线设备");
    return;
  }
  triggerHaptic(15);
  sending.value = true;
  try {
    await sendIrCommand({
      deviceId: targetDev,
      type: "ac",
      protocol: m.protocol,
      state: m.detectedAcState || {
        power: true,
        mode: "cool",
        temp: 26,
        fan: "auto",
        swingV: true,
        swingH: false,
        turbo: false,
        light: true,
        sleep: false,
        quiet: false,
        model: m.model || "yap0f",
      },
    });
    message.success(`已向「${m.name}」试发空调指令，请听空调是否嘀一声`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "试发失败");
  } finally {
    sending.value = false;
  }
}

async function handleWizardQuickBuild(m: IrPresetMatch) {
  wizardBuildingId.value = m.presetId;
  try {
    const bindDeviceId = wizardAutoBind.value ? (activeDevice.value?.deviceId || wizardDeviceId.value) : "";
    const res = await quickBuildIrRemote({
      presetId: m.presetId,
      deviceId: bindDeviceId,
      initialAcState: m.detectedAcState,
    });
    await closeSubView();
    if (res.binding) {
      activeBindingId.value = res.binding.id;
      activeTab.value = "control";
      message.success(`已生成并绑定「${m.name}」`);
    } else {
      activeTab.value = "library";
      message.success(`已生成遥控器「${m.name}」`);
    }
  } catch (err) {
    message.error(err instanceof Error ? err.message : "一键生成失败");
  } finally {
    wizardBuildingId.value = "";
  }
}

async function handleWizardConvertCustom() {
  wizardConverting.value = true;
  try {
    const firstProto = wizardCaptures.value[0]?.protocol || "RAW";
    const buttons: Array<Omit<IrCustomButton, "id">> = wizardCaptures.value.map((cap, idx) => {
      const isKey = cap.kind === "key" && !!cap.code && !!cap.protocol && cap.protocol !== "UNKNOWN";
      if (isKey) {
        return {
          label: `按键 ${idx + 1}`,
          type: "key",
          protocol: cap.protocol.toLowerCase(),
          code: cap.code,
          bits: cap.bits || 32,
          span: 1,
          icon: "",
          color: "default",
        };
      }
      return {
        label: `按键 ${idx + 1}`,
        type: "raw",
        protocol: "raw",
        freqKhz: cap.freqKhz || 38,
        timings: cap.timings || [],
        span: 1,
        icon: "",
        color: "default",
      };
    });
    const res = await createIrTemplate({
      name: `自定义遥控 (${firstProto})`,
      category: "custom",
      kind: "custom",
      protocol: firstProto.toLowerCase(),
      buttons,
    });
    const bindDeviceId = wizardAutoBind.value ? (activeDevice.value?.deviceId || wizardDeviceId.value) : "";
    let newBindingId = "";
    if (bindDeviceId && res.template) {
      const b = await bindIrTemplate(bindDeviceId, res.template.id, "");
      newBindingId = b.binding.id;
    }
    await closeSubView();
    if (newBindingId) {
      activeBindingId.value = newBindingId;
      activeTab.value = "control";
    } else {
      activeTab.value = "library";
    }
    message.success(`已创建自定义遥控器并导入 ${buttons.length} 个按键，可随时点击「+ 按键」继续补录`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "转换失败");
  } finally {
    wizardConverting.value = false;
  }
}

function openManualAddButton(templateId: string) {
  editingButtonId.value = "";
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
  btnCapturing.value = false;
  btnCaptureDeviceId.value = (activeDevice.value?.online ? activeDevice.value.deviceId : "") || onlineDevices.value[0]?.deviceId || "";
  btnCapturedSummary.value = "";
  btnCapturedRawDump.value = "";
  btnShowRaw.value = false;
  btnShowManual.value = false;
  subView.value = "addBtn";
}

function openEditButton(templateId: string, btn: IrCustomButton) {
  editingButtonId.value = btn.id;
  btnForm.templateId = templateId;
  btnForm.label = btn.label || "";
  btnForm.type = btn.type === "raw" ? "raw" : "key";
  btnForm.protocol = btn.protocol || "nec";
  btnForm.code = btn.code || "";
  btnForm.bits = btn.bits || 32;
  btnForm.freqKhz = btn.freqKhz || 38;
  btnForm.timingsText = (btn.timings || []).join(", ");
  btnForm.span = btn.span || 1;
  btnForm.icon = btn.icon || "";
  btnForm.color = btn.color || "default";
  btnCapturing.value = false;
  btnCaptureDeviceId.value = (activeDevice.value?.online ? activeDevice.value.deviceId : "") || onlineDevices.value[0]?.deviceId || "";
  btnCapturedSummary.value =
    btn.type === "raw" ? `当前：RAW ${btn.freqKhz || 38}kHz (${btn.timings?.length || 0}段)` : `当前：${(btn.protocol || "").toUpperCase()} ${btn.code || ""}`;
  btnCapturedRawDump.value = "";
  btnShowRaw.value = false;
  btnShowManual.value = false;
  subView.value = "addBtn";
}

async function handleMoveTemplateButton(templateId: string, fromIdx: number, toIdx: number) {
  const tpl = templates.value.find((t) => t.id === templateId);
  if (!tpl || toIdx < 0 || toIdx >= tpl.buttons.length || fromIdx === toIdx) return;
  const next = [...tpl.buttons];
  const [item] = next.splice(fromIdx, 1);
  next.splice(toIdx, 0, item);
  try {
    await updateIrTemplate(templateId, { buttons: next });
  } catch (err) {
    message.error(err instanceof Error ? err.message : "排序保存失败");
  }
}

async function toggleSingleKeyCapture() {
  const devId = btnCaptureDeviceId.value || onlineDevices.value[0]?.deviceId || "";
  if (!devId) {
    message.warning("当前没有在线的 ESP32 接收设备");
    return;
  }
  btnCaptureDeviceId.value = devId;
  const next = !btnCapturing.value;
  try {
    await setIrLearnMode(devId, next);
    btnCapturing.value = next;
  } catch (err) {
    message.error(err instanceof Error ? err.message : "切换采集状态失败");
  }
}

async function handleSingleKeyCaptureReceived(cap: IrCapturePayload) {
  if (cap.kind === "key" && cap.code && cap.protocol && cap.protocol !== "UNKNOWN") {
    btnForm.type = "key";
    btnForm.protocol = cap.protocol.toLowerCase();
    btnForm.code = cap.code;
    btnForm.bits = cap.bits || 32;
    btnCapturedSummary.value = `${cap.protocol} ${cap.code} (${cap.bits || 32}b)`;
  } else {
    btnForm.type = "raw";
    btnForm.freqKhz = cap.freqKhz || 38;
    btnForm.timingsText = (cap.timings || []).join(", ");
    btnCapturedSummary.value = `${cap.protocol || "RAW"} · ${cap.timings?.length || 0} 段脉冲`;
  }
  btnCapturedRawDump.value = `${cap.capturedAt ? `时间: ${formatTime(cap.capturedAt)}\n` : ""}${formatCaptureDump(cap)}`;
  btnCapturing.value = false;
  if (btnCaptureDeviceId.value) {
    try {
      await setIrLearnMode(btnCaptureDeviceId.value, false);
    } catch {
      // ignore
    }
  }
  message.success(`采集成功：${btnCapturedSummary.value}`);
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
    const nextBtnPayload: Omit<IrCustomButton, "id"> =
      btnForm.type === "key"
        ? {
            ...common,
            type: "key",
            protocol: btnForm.protocol,
            code: btnForm.code.trim(),
            bits: btnForm.bits,
          }
        : {
            ...common,
            type: "raw",
            protocol: "raw",
            freqKhz: btnForm.freqKhz,
            timings: btnForm.timingsText
              .split(/[\s,]+/)
              .map((s) => Number.parseInt(s, 10))
              .filter((n) => Number.isFinite(n) && n > 0),
          };

    if (editingButtonId.value) {
      const tpl = templates.value.find((t) => t.id === btnForm.templateId);
      if (!tpl) throw new Error("找不到目标遥控器模板");
      const updatedButtons = tpl.buttons.map((b) =>
        b.id === editingButtonId.value ? ({ ...nextBtnPayload, id: b.id } as IrCustomButton) : b,
      );
      await updateIrTemplate(btnForm.templateId, { buttons: updatedButtons });
      editingButtonId.value = "";
      await closeSubView();
      message.success("按键已原地更新");
    } else {
      await addIrTemplateButton(btnForm.templateId, nextBtnPayload);
      await closeSubView();
      message.success("按键已保存到公用模板");
    }
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存失败");
  } finally {
    savingBtn.value = false;
  }
}

// --- Scenes & Cloud Schedules Helpers ---
const allAcBindings = computed(() => bindings.value.filter((b) => b.kind === "ac"));
const activeSchedulesCount = computed(() => schedules.value.filter((s) => s.enabled).length);
const sceneStepBinding = computed(() => bindings.value.find((b) => b.id === sceneStepBindingId.value) ?? null);

watch(sceneStepBindingId, () => {
  const b = sceneStepBinding.value;
  sceneStepButtonId.value = b && b.kind === "custom" ? b.buttons[0]?.id || "" : "";
});

function scheduleKindLabel(kind: string) {
  if (kind === "daily") return "每天";
  if (kind === "weekdays") return "工作日";
  if (kind === "weekends") return "周末";
  return "一次性";
}

function formatDateTime(iso: string) {
  try {
    return iso ? new Date(iso).toLocaleString("zh-CN", { month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit", hour12: false }) : "";
  } catch {
    return iso;
  }
}

function switchToAutomationTab() {
  quickOffBindingId.value =
    (activeBinding.value?.kind === "ac" ? activeBinding.value.id : "") || allAcBindings.value[0]?.id || "";
  scheduleForm.bindingId = quickOffBindingId.value;
  scheduleForm.sceneId = scenes.value[0]?.id || "";
  activeTab.value = "automation";
}

function startNewSceneEditor() {
  editingSceneId.value = "";
  sceneForm.name = "";
  sceneForm.icon = "🌙";
  sceneForm.actions = [];
  sceneStepBindingId.value = activeBinding.value?.id || bindings.value[0]?.id || "";
  showNewSceneForm.value = true;
}

function startEditScene(scn: IrScene) {
  editingSceneId.value = scn.id;
  sceneForm.name = scn.name;
  sceneForm.icon = scn.icon || "⚡";
  sceneForm.actions = scn.actions.map((a) => ({ ...a }));
  sceneStepBindingId.value = activeBinding.value?.id || bindings.value[0]?.id || "";
  showNewSceneForm.value = true;
}

function cancelSceneEditor() {
  editingSceneId.value = "";
  showNewSceneForm.value = false;
}

function appendSceneStepAction() {
  const b = sceneStepBinding.value;
  if (!b) return;
  const devLabel = deviceNameByMac(b.deviceMac);
  if (b.kind === "ac") {
    const desc = sceneStepAc.power
      ? `${modeLabelMap[sceneStepAc.mode]} ${sceneStepAc.temp}°C${sceneStepAc.sleep ? " 睡眠" : ""}`
      : "关机";
    sceneForm.actions.push({
      bindingId: b.id,
      deviceId: b.deviceMac,
      label: `${devLabel} ${b.name} · ${desc}`,
      type: "ac",
      protocol: b.protocol,
      state: sceneStepAc.power
        ? { power: true, mode: sceneStepAc.mode, temp: sceneStepAc.temp, sleep: sceneStepAc.sleep }
        : { power: false },
    });
  } else {
    const btn = b.buttons.find((x) => x.id === sceneStepButtonId.value);
    if (!btn) return;
    sceneForm.actions.push({
      bindingId: b.id,
      deviceId: b.deviceMac,
      label: `${devLabel} ${b.name} · ${btn.label}`,
      type: btn.type,
      protocol: btn.protocol,
      code: btn.code,
      bits: btn.bits,
      freqKhz: btn.freqKhz,
      timings: btn.timings,
    });
  }
}

function moveSceneAction(fromIdx: number, toIdx: number) {
  if (toIdx < 0 || toIdx >= sceneForm.actions.length) return;
  const [item] = sceneForm.actions.splice(fromIdx, 1);
  sceneForm.actions.splice(toIdx, 0, item);
}

async function handleSaveScene() {
  if (!sceneForm.name.trim() || sceneForm.actions.length === 0) {
    message.warning("请输入场景名称并至少添加 1 个动作");
    return;
  }
  savingScene.value = true;
  try {
    if (editingSceneId.value) {
      await updateIrScene(editingSceneId.value, {
        name: sceneForm.name.trim(),
        icon: sceneForm.icon,
        actions: sceneForm.actions,
      });
      message.success("场景已更新");
    } else {
      await createIrScene({
        name: sceneForm.name.trim(),
        icon: sceneForm.icon,
        actions: sceneForm.actions,
      });
      message.success("一键场景已保存");
    }
    editingSceneId.value = "";
    sceneForm.name = "";
    sceneForm.actions = [];
    showNewSceneForm.value = false;
  } catch (err) {
    message.error(err instanceof Error ? err.message : "保存失败");
  } finally {
    savingScene.value = false;
  }
}

async function handleRunScene(scn: IrScene) {
  triggerHaptic(18);
  try {
    await runIrScene(scn.id);
    message.success(`已触发场景「${scn.icon} ${scn.name}」(${scn.actions.length} 个动作)`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "执行失败");
  }
}

async function handleDeleteScene(id: string) {
  try {
    await deleteIrScene(id);
    message.success("场景已删除");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除失败");
  }
}

async function handleQuickCountdownOff(mins: number) {
  const bnd = allAcBindings.value.find((b) => b.id === quickOffBindingId.value);
  if (!bnd) {
    message.warning("请先选择一台空调");
    return;
  }
  savingSchedule.value = true;
  try {
    const label = mins < 60 ? `${mins}分钟后关${bnd.name}` : `${mins / 60}小时后关${bnd.name}`;
    await createIrSchedule({
      name: label,
      kind: "once",
      delayMinutes: mins,
      tzOffsetMin: -new Date().getTimezoneOffset(),
      targetType: "ac",
      target: {
        bindingId: bnd.id,
        deviceId: bnd.deviceMac,
        type: "ac",
        protocol: bnd.protocol,
        state: { power: false },
      },
    });
    message.success(`已设定：${label}`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "创建倒计时失败");
  } finally {
    savingSchedule.value = false;
  }
}

async function handleCreateSchedule() {
  if (!scheduleForm.name.trim() || !scheduleForm.timeHhmm) {
    message.warning("请填写定时名称和执行时间");
    return;
  }
  let target: Record<string, unknown> = {};
  if (scheduleForm.targetType === "scene") {
    if (!scheduleForm.sceneId) {
      message.warning("请选择要执行的场景");
      return;
    }
    target = { sceneId: scheduleForm.sceneId };
  } else {
    const bnd = allAcBindings.value.find((b) => b.id === scheduleForm.bindingId);
    if (!bnd) {
      message.warning("请选择目标空调");
      return;
    }
    target = {
      bindingId: bnd.id,
      deviceId: bnd.deviceMac,
      type: "ac",
      protocol: bnd.protocol,
      state: scheduleForm.acPower
        ? { power: true, mode: scheduleForm.acMode, temp: scheduleForm.acTemp }
        : { power: false },
    };
  }
  savingSchedule.value = true;
  try {
    await createIrSchedule({
      name: scheduleForm.name.trim(),
      kind: scheduleForm.kind,
      timeHhmm: scheduleForm.timeHhmm,
      tzOffsetMin: -new Date().getTimezoneOffset(),
      targetType: scheduleForm.targetType,
      target,
    });
    scheduleForm.name = "";
    showNewScheduleForm.value = false;
    message.success("云端定时已保存");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "创建失败");
  } finally {
    savingSchedule.value = false;
  }
}

async function handleToggleSchedule(id: string, enabled: boolean) {
  try {
    await updateIrSchedule(id, { enabled });
  } catch (err) {
    message.error(err instanceof Error ? err.message : "切换失败");
  }
}

async function handleDeleteSchedule(id: string) {
  try {
    await deleteIrSchedule(id);
    message.success("定时任务已删除");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "删除失败");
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

function compareVersions(a: string, b: string): number {
  const parse = (s: string) =>
    s
      .replace(/^v/i, "")
      .split(".")
      .map((n) => Number.parseInt(n, 10) || 0);
  const pa = parse(a);
  const pb = parse(b);
  for (let i = 0; i < Math.max(pa.length, pb.length, 3); i++) {
    const va = pa[i] || 0;
    const vb = pb[i] || 0;
    if (va < vb) return -1;
    if (va > vb) return 1;
  }
  return 0;
}

function hasNewerFirmware(dev: IrDeviceInfo): boolean {
  if (!firmwareInfo.value.hasFirmware || !firmwareInfo.value.version || !dev.firmware) return false;
  return compareVersions(dev.firmware, firmwareInfo.value.version) < 0;
}

const outdatedOnlineCount = computed(
  () => devices.value.filter((d) => d.online && hasNewerFirmware(d)).length,
);

function triggerFwFileSelect() {
  fwFileInputRef.value?.click();
}

async function handleFirmwareFileSelected(ev: Event) {
  const input = ev.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  fwUploading.value = true;
  try {
    const res = await uploadIrFirmwarePackage(file);
    firmwareInfo.value = res.firmware;
    const autoCount = res.autoTriggered?.length || 0;
    message.success(
      autoCount > 0
        ? `已上传签名固件 v${res.firmware.version}，并自动向 ${autoCount} 台设备推送升级`
        : `已上传签名固件 v${res.firmware.version}（SHA-256 校验通过）`,
    );
  } catch (err) {
    message.error(err instanceof Error ? err.message : "上传失败");
  } finally {
    fwUploading.value = false;
  }
}

async function handleToggleAutoUpgrade(val: boolean) {
  fwSettingSaving.value = true;
  try {
    const res = await setIrFirmwareAutoUpgrade(val);
    firmwareInfo.value = res.firmware;
    message.success(val ? "已开启自动升级（发现更高版本自动推送）" : "已切换为手动升级模式");
  } catch (err) {
    message.error(err instanceof Error ? err.message : "设置失败");
  } finally {
    fwSettingSaving.value = false;
  }
}

async function handleTriggerOta(deviceId: string, onlyIfNewer: boolean) {
  otaTriggering.value = deviceId;
  try {
    const res = await triggerIrOta(deviceId, onlyIfNewer);
    const n = res.triggered?.length || 0;
    message.success(`已向 ${n} 台设备下发签名 OTA 升级 (v${res.version})`);
  } catch (err) {
    message.error(err instanceof Error ? err.message : "触发升级失败");
  } finally {
    otaTriggering.value = "";
  }
}

function openCliView(dev: IrDeviceInfo) {
  cliDeviceId.value = dev.deviceId;
  cliDeviceName.value = dev.name || dev.mac || dev.deviceId;
  cliInput.value = "";
  cliHistory.value = [];
  subView.value = "cli";
}

async function runQuickCli(cmd: string) {
  cliInput.value = cmd;
  await handleSendCli();
}

async function handleSendCli() {
  const cmd = cliInput.value.trim();
  if (!cmd || !cliDeviceId.value) return;
  cliSending.value = true;
  cliInput.value = "";
  const time = new Date().toLocaleTimeString("zh-CN", { hour12: false });
  try {
    const res = await sendIrCliCommand(cliDeviceId.value, cmd);
    cliHistory.value.push({
      requestId: res.requestId || "",
      command: cmd,
      output: "",
      pending: true,
      time,
    });
  } catch (err) {
    cliHistory.value.push({
      requestId: "",
      command: cmd,
      output: `错误: ${err instanceof Error ? err.message : "发送失败"}`,
      pending: false,
      time,
    });
  } finally {
    cliSending.value = false;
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
  stopButtonHold();
  for (const [, p] of pendingTxMap) window.clearTimeout(p.timer);
  pendingTxMap.clear();
  if (wizardActiveLearnDevId.value) {
    void setIrLearnMode(wizardActiveLearnDevId.value, false).catch(() => {});
  }
  if (btnCapturing.value && btnCaptureDeviceId.value) {
    void setIrLearnMode(btnCaptureDeviceId.value, false).catch(() => {});
  }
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
  user-select: none;
  -webkit-user-select: none;
  -webkit-touch-callout: none;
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
  grid-template-columns: repeat(4, minmax(0, 1fr));
  gap: 5px;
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
  font-size: 14px;
  font-weight: 600;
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

/* ==================== Smart Wizard & Single-Key Capture UI ==================== */
.wizard-banner-card {
  background: linear-gradient(135deg, rgba(37, 99, 235, 0.12), rgba(14, 165, 233, 0.08));
  border-color: rgba(37, 99, 235, 0.25);
  display: flex;
  flex-direction: column;
  gap: 12px;
}

.wizard-banner-body {
  display: flex;
  align-items: center;
  gap: 12px;
}

.wizard-banner-icon {
  width: 44px;
  height: 44px;
  border-radius: 14px;
  background: rgba(37, 99, 235, 0.15);
  display: flex;
  align-items: center;
  justify-content: center;
  font-size: 22px;
  flex-shrink: 0;
}

.wizard-banner-title {
  font-size: 15px;
  font-weight: 700;
}

.wizard-banner-desc {
  font-size: 12px;
  opacity: 0.78;
  margin-top: 2px;
  line-height: 1.45;
}

.empty-cta-row {
  display: flex;
  justify-content: center;
  gap: 10px;
  flex-wrap: wrap;
}

.bind-wizard-cta {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 12px 14px;
  border-radius: 12px;
  background: linear-gradient(135deg, rgba(37, 99, 235, 0.12), rgba(14, 165, 233, 0.08));
  border: 1px solid rgba(37, 99, 235, 0.26);
  cursor: pointer;
}

.bind-wizard-cta-left {
  display: flex;
  align-items: center;
  gap: 10px;
}

.bind-wizard-ico {
  font-size: 20px;
}

.bind-wizard-title {
  font-size: 13px;
  font-weight: 700;
}

.bind-wizard-sub {
  font-size: 11px;
  opacity: 0.75;
  margin-top: 2px;
}

.bind-wizard-arrow {
  font-size: 16px;
  font-weight: 700;
  color: #2563eb;
}

.wizard-hero {
  display: flex;
  align-items: center;
  gap: 14px;
  padding: 14px;
  border-radius: 14px;
  background: rgba(148, 163, 184, 0.1);
  border: 1px solid rgba(148, 163, 184, 0.22);
  margin-bottom: 12px;
}

.wizard-hero.active {
  background: linear-gradient(135deg, rgba(37, 99, 235, 0.12), rgba(16, 185, 129, 0.1));
  border-color: rgba(37, 99, 235, 0.3);
}

.wizard-pulse-wrap {
  position: relative;
  width: 44px;
  height: 44px;
  display: flex;
  align-items: center;
  justify-content: center;
  flex-shrink: 0;
}

.wizard-pulse-core {
  position: relative;
  z-index: 2;
  font-size: 22px;
}

.wizard-hero.active .wizard-pulse-ring {
  position: absolute;
  inset: 0;
  border-radius: 50%;
  background: rgba(37, 99, 235, 0.22);
  animation: wizard-sonar 1.8s ease-out infinite;
}

@keyframes wizard-sonar {
  0% {
    transform: scale(0.7);
    opacity: 0.9;
  }
  100% {
    transform: scale(1.45);
    opacity: 0;
  }
}

.wizard-hero-title {
  font-size: 14px;
  font-weight: 700;
}

.wizard-hero-sub {
  font-size: 12px;
  opacity: 0.8;
  margin-top: 3px;
  line-height: 1.45;
}

.wizard-config-bar {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 10px 12px;
  border-radius: 12px;
  background: rgba(148, 163, 184, 0.08);
  margin-bottom: 14px;
}

.wizard-cfg-item {
  display: flex;
  align-items: center;
  gap: 8px;
}

.wizard-cfg-label {
  font-size: 12px;
  opacity: 0.75;
}

.wizard-offline-hint {
  font-size: 12px;
  color: #ef4444;
}

.wizard-section {
  display: flex;
  flex-direction: column;
  gap: 10px;
  margin-bottom: 14px;
}

.wizard-section-head {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.wizard-section-title {
  font-size: 13px;
  font-weight: 700;
}

.wizard-matching-tag {
  font-size: 12px;
  font-weight: 500;
  color: #2563eb;
  margin-left: 4px;
}

.wizard-count-tag {
  opacity: 0.65;
  margin-left: 4px;
}

.wizard-narrow-tip {
  font-size: 11px;
  color: #2563eb;
}

.text-link-btn {
  border: none;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  padding: 2px 4px;
}

.text-link-btn.danger {
  color: #ef4444;
}

.wizard-empty-hint {
  font-size: 12px;
  opacity: 0.7;
  padding: 12px;
  border-radius: 10px;
  border: 1px dashed rgba(148, 163, 184, 0.35);
  text-align: center;
  line-height: 1.5;
}

.wizard-chips {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.wizard-chip {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  max-width: 100%;
  min-width: 0;
  box-sizing: border-box;
  padding: 5px 10px;
  border-radius: 999px;
  background: rgba(37, 99, 235, 0.1);
  border: 1px solid rgba(37, 99, 235, 0.2);
  font-size: 12px;
  overflow: hidden;
}

.wizard-chip-idx {
  font-weight: 700;
  color: #2563eb;
  flex-shrink: 0;
}

.wizard-chip-proto {
  font-weight: 600;
  flex-shrink: 0;
}

.wizard-chip-code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11px;
  opacity: 0.8;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.wizard-raw-list {
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.candidate-list {
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.candidate-card {
  padding: 14px;
  border-radius: 14px;
  border: 1px solid rgba(148, 163, 184, 0.25);
  background: rgba(148, 163, 184, 0.06);
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.candidate-card.top {
  border-color: rgba(37, 99, 235, 0.45);
  background: linear-gradient(180deg, rgba(37, 99, 235, 0.07), rgba(37, 99, 235, 0.02));
}

.candidate-title {
  display: flex;
  align-items: center;
  gap: 6px;
  font-size: 15px;
}

.candidate-best {
  font-size: 11px;
  font-weight: 700;
  padding: 1px 7px;
  border-radius: 999px;
  background: #2563eb;
  color: #fff;
}

.candidate-badges {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px;
  margin-top: 6px;
}

.candidate-hit-pill {
  font-size: 11px;
  font-weight: 600;
  padding: 2px 8px;
  border-radius: 999px;
  background: rgba(245, 158, 11, 0.15);
  color: #d97706;
}

.candidate-hit-pill.exact {
  background: rgba(16, 185, 129, 0.15);
  color: #059669;
}

.candidate-meta-pill {
  font-size: 11px;
  opacity: 0.72;
}

.candidate-matched-keys {
  font-size: 12px;
  opacity: 0.78;
  margin-top: 4px;
}

.candidate-test-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px;
}

.candidate-test-label {
  font-size: 12px;
  opacity: 0.72;
}

.test-send-pill {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 5px 10px;
  border-radius: 999px;
  border: 1px solid rgba(148, 163, 184, 0.35);
  background: var(--ss-surface, #ffffff);
  color: inherit;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.test-send-pill:active {
  transform: scale(0.96);
}

.wizard-nomatch-card {
  padding: 16px;
  border-radius: 14px;
  border: 1px dashed rgba(245, 158, 11, 0.5);
  background: rgba(245, 158, 11, 0.08);
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.wizard-nomatch-title {
  font-size: 14px;
  font-weight: 700;
}

.wizard-nomatch-sub {
  font-size: 12px;
  opacity: 0.8;
  line-height: 1.5;
}

.wizard-nomatch-actions {
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
  margin-top: 4px;
}

/* Locked Template + Integrated Single-Key Capture Box */
.locked-tpl-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 10px 12px;
  border-radius: 10px;
  background: rgba(148, 163, 184, 0.1);
  font-size: 13px;
}

.locked-tpl-label {
  opacity: 0.7;
  font-size: 12px;
}

.single-capture-box {
  padding: 12px 14px;
  border-radius: 12px;
  border: 1px solid rgba(37, 99, 235, 0.28);
  background: rgba(37, 99, 235, 0.06);
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.single-capture-box.listening {
  border-color: #f59e0b;
  background: rgba(245, 158, 11, 0.1);
}

.single-capture-box.captured {
  border-color: rgba(16, 185, 129, 0.45);
  background: rgba(16, 185, 129, 0.08);
}

.single-capture-top {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.single-capture-title {
  font-size: 13px;
  font-weight: 700;
}

.single-capture-sub {
  font-size: 11px;
  opacity: 0.78;
  margin-top: 2px;
}

.single-capture-extra {
  display: flex;
  flex-direction: column;
  align-items: flex-start;
  gap: 6px;
}

.advanced-toggle-row {
  display: flex;
  justify-content: center;
  padding-top: 2px;
}

/* Category Filter Pills */
.category-filter-bar {
  margin-bottom: 10px;
}

.cat-pill {
  flex: 0 0 auto;
  padding: 5px 12px;
  border-radius: 999px;
  border: 1px solid rgba(148, 163, 184, 0.28);
  background: rgba(148, 163, 184, 0.08);
  color: inherit;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  white-space: nowrap;
}

.cat-pill.active {
  background: #2563eb;
  color: #fff;
  border-color: #2563eb;
}

/* Semantic color aliases for preset buttons */
.custom-btn-trigger.color-primary {
  background: rgba(37, 99, 235, 0.12);
  border-color: rgba(37, 99, 235, 0.32);
  color: #2563eb;
}
.custom-btn-trigger.color-danger {
  background: rgba(239, 68, 68, 0.12);
  border-color: rgba(239, 68, 68, 0.32);
  color: #dc2626;
}
.custom-btn-trigger.color-warning {
  background: rgba(245, 158, 11, 0.14);
  border-color: rgba(245, 158, 11, 0.35);
  color: #d97706;
}
.custom-btn-trigger.color-success {
  background: rgba(16, 185, 129, 0.12);
  border-color: rgba(16, 185, 129, 0.32);
  color: #059669;
}

/* ==================== Signed OTA & Wireless CLI Terminal ==================== */
.ota-meta-box {
  display: flex;
  flex-direction: column;
  gap: 8px;
  padding: 12px;
  border-radius: 12px;
  background: rgba(148, 163, 184, 0.08);
}

.ota-meta-top {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.ota-ver-row {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}

.ota-ver-badge {
  font-size: 13px;
  font-weight: 700;
  padding: 2px 9px;
  border-radius: 999px;
  background: rgba(37, 99, 235, 0.14);
  color: #2563eb;
}

.ota-sig-badge {
  font-size: 11px;
  font-weight: 600;
  padding: 2px 8px;
  border-radius: 999px;
  background: rgba(16, 185, 129, 0.14);
  color: #059669;
}

.ota-size-text {
  font-size: 12px;
  opacity: 0.7;
}

.ota-auto-row {
  display: flex;
  align-items: center;
  gap: 6px;
}

.ota-auto-label {
  font-size: 12px;
  opacity: 0.8;
}

.ota-meta-sub {
  font-size: 11px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  opacity: 0.68;
  word-break: break-all;
}

.ota-batch-row {
  margin-top: 2px;
}

.ota-empty-box {
  font-size: 12px;
  opacity: 0.78;
  line-height: 1.55;
  padding: 12px;
  border-radius: 10px;
  border: 1px dashed rgba(148, 163, 184, 0.35);
}

.ota-empty-box code {
  padding: 1px 5px;
  border-radius: 5px;
  background: rgba(148, 163, 184, 0.18);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.ota-update-pill {
  font-size: 11px;
  font-weight: 700;
  padding: 1px 7px;
  border-radius: 999px;
  background: rgba(16, 185, 129, 0.16);
  color: #059669;
}

.ota-progress-box {
  margin-top: 8px;
  padding: 8px 10px;
  border-radius: 10px;
  background: rgba(37, 99, 235, 0.08);
  display: flex;
  flex-direction: column;
  gap: 5px;
}

.ota-progress-box.error {
  background: rgba(239, 68, 68, 0.1);
  color: #dc2626;
}

.ota-progress-box.rebooting {
  background: rgba(16, 185, 129, 0.12);
  color: #059669;
}

.ota-progress-head {
  display: flex;
  justify-content: space-between;
  gap: 8px;
  font-size: 11px;
  font-weight: 600;
}

.ota-progress-track {
  width: 100%;
  height: 6px;
  border-radius: 999px;
  background: rgba(148, 163, 184, 0.25);
  overflow: hidden;
}

.ota-progress-fill {
  height: 100%;
  border-radius: 999px;
  background: #2563eb;
  transition: width 0.25s ease;
}

.ota-progress-box.error .ota-progress-fill {
  background: #ef4444;
}

.ota-progress-box.rebooting .ota-progress-fill {
  background: #10b981;
}

.cli-quick-row {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.cli-terminal {
  min-height: 200px;
  max-height: 360px;
  overflow-y: auto;
  padding: 12px;
  border-radius: 12px;
  background: #0f172a;
  color: #e2e8f0;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12px;
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.cli-empty {
  color: #94a3b8;
  line-height: 1.5;
}

.cli-entry {
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.cli-cmd-line {
  display: flex;
  align-items: center;
  gap: 6px;
  color: #38bdf8;
  font-weight: 700;
}

.cli-prompt {
  color: #10b981;
}

.cli-ts {
  margin-left: auto;
  font-size: 10px;
  color: #64748b;
  font-weight: 400;
}

.cli-out-line {
  margin: 0;
  white-space: pre-wrap;
  word-break: break-word;
  color: #cbd5e1;
  line-height: 1.45;
  font-family: inherit;
}

.cli-input-row {
  display: flex;
  gap: 8px;
}

/* ==================== Model / Photo Identification ==================== */
.wizard-mode-seg {
  margin-bottom: 12px;
}

.model-id-box {
  display: flex;
  flex-direction: column;
  gap: 12px;
  margin-bottom: 12px;
}

.id-photo-trigger {
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 8px;
  padding: 16px 12px;
  border-radius: 12px;
  border: 1px dashed rgba(37, 99, 235, 0.4);
  background: rgba(37, 99, 235, 0.05);
  color: #2563eb;
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
}

.id-photo-preview-wrap {
  display: flex;
  align-items: center;
  gap: 12px;
  padding: 8px;
  border-radius: 12px;
  background: rgba(148, 163, 184, 0.1);
}

.id-photo-preview {
  width: 72px;
  height: 72px;
  object-fit: cover;
  border-radius: 8px;
  border: 1px solid rgba(148, 163, 184, 0.3);
}

.id-ai-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.id-ai-hint {
  font-size: 11px;
  opacity: 0.72;
  line-height: 1.45;
}

.id-reason-bar {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 8px 10px;
  border-radius: 10px;
  background: rgba(16, 185, 129, 0.1);
  font-size: 12px;
  line-height: 1.45;
}

.id-mode-badge {
  flex-shrink: 0;
  font-size: 11px;
  font-weight: 700;
  padding: 1px 7px;
  border-radius: 999px;
  background: #10b981;
  color: #fff;
}

/* ==================== Scenes, Schedules & Edit-Mode Tiles ==================== */
.scene-quick-pill {
  flex: 0 0 auto;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  padding: 6px 12px;
  border-radius: 999px;
  border: 1px solid rgba(37, 99, 235, 0.25);
  background: rgba(37, 99, 235, 0.08);
  color: inherit;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  white-space: nowrap;
}

.scene-quick-pill.manage {
  border-style: dashed;
  border-color: rgba(148, 163, 184, 0.5);
  background: rgba(148, 163, 184, 0.08);
}

.custom-btn-edit-tile {
  border-radius: 12px;
  border: 1px dashed rgba(37, 99, 235, 0.5);
  background: rgba(37, 99, 235, 0.06);
  padding: 6px;
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.edit-tile-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 4px;
}

.edit-mini-btn {
  flex: 1;
  height: 24px;
  border-radius: 6px;
  border: 1px solid rgba(148, 163, 184, 0.35);
  background: var(--ss-surface, #fff);
  color: inherit;
  font-size: 12px;
  font-weight: 700;
  cursor: pointer;
  padding: 0;
}

.edit-mini-btn:disabled {
  opacity: 0.3;
  cursor: not-allowed;
}

.edit-mini-btn.primary {
  color: #2563eb;
  border-color: rgba(37, 99, 235, 0.4);
}

.edit-mini-btn.danger {
  color: #dc2626;
  border-color: rgba(239, 68, 68, 0.4);
}

.edit-tile-body {
  text-align: center;
  font-size: 13px;
  font-weight: 600;
  padding: 4px 2px;
  cursor: pointer;
}

.auto-block {
  display: flex;
  flex-direction: column;
  gap: 10px;
  padding: 12px;
  border-radius: 14px;
  background: rgba(148, 163, 184, 0.08);
}

.auto-block-title {
  font-size: 13px;
  font-weight: 700;
}

.quick-delay-row,
.scene-icon-row {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.scene-icon-row .icon-opt {
  width: 36px;
}

.auto-form-card {
  display: flex;
  flex-direction: column;
  gap: 10px;
  padding: 12px;
  border-radius: 12px;
  background: var(--ss-surface, #fff);
  border: 1px solid rgba(148, 163, 184, 0.25);
}

.seg-4 {
  display: grid;
  grid-template-columns: repeat(4, minmax(0, 1fr));
  gap: 6px;
}

.native-time-input {
  width: 100%;
  box-sizing: border-box;
  padding: 8px 10px;
  border-radius: 8px;
  border: 1px solid rgba(148, 163, 184, 0.35);
  background: var(--ss-surface, #fff);
  color: inherit;
  font-size: 15px;
}

.scene-add-row {
  display: flex;
  gap: 8px;
}

.scene-picked-list {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.auto-list {
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.auto-item {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 10px 12px;
  border-radius: 12px;
  background: var(--ss-surface, #fff);
  border: 1px solid rgba(148, 163, 184, 0.2);
}

.auto-item-info {
  min-width: 0;
  flex: 1;
}

.auto-item-title {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px;
  font-size: 13px;
}

.auto-item-sub {
  font-size: 11px;
  opacity: 0.72;
  margin-top: 3px;
  line-height: 1.4;
}

.auto-item-actions {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-shrink: 0;
}

.scene-builder-box {
  display: flex;
  flex-direction: column;
  gap: 10px;
  padding: 10px;
  border-radius: 10px;
  background: rgba(37, 99, 235, 0.05);
  border: 1px dashed rgba(37, 99, 235, 0.3);
}

.scene-ac-temp-row {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}

.scene-seq-list {
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.scene-seq-item {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 7px 10px;
  border-radius: 10px;
  background: rgba(148, 163, 184, 0.1);
  font-size: 12px;
}

.scene-seq-idx {
  width: 20px;
  height: 20px;
  border-radius: 50%;
  background: #2563eb;
  color: #fff;
  font-size: 11px;
  font-weight: 700;
  display: inline-flex;
  align-items: center;
  justify-content: center;
  flex-shrink: 0;
}

.scene-seq-label {
  flex: 1;
  min-width: 0;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.scene-seq-ops {
  display: flex;
  gap: 4px;
  flex-shrink: 0;
}

.scene-seq-ops .edit-mini-btn {
  width: 24px;
  flex: none;
}

.scene-card-ico {
  font-size: 16px;
}

/* Tactile Press & Flash Animations for All Remote Buttons */
.ir-page button {
  transition: transform 0.12s cubic-bezier(0.22, 1, 0.36, 1), box-shadow 0.15s ease, filter 0.12s ease;
}

.ac-power-btn:active,
.ac-temp-btn:active,
.ac-pill:active,
.ac-toggle:active,
.custom-btn-trigger:active,
.custom-btn-trigger.pressed {
  transform: scale(0.93);
  filter: brightness(0.94);
}

.custom-btn-trigger.repeating {
  transform: scale(0.94);
  box-shadow: 0 0 0 2.5px rgba(37, 99, 235, 0.6);
}

.custom-btn-trigger.flashing {
  animation: ir-btn-pulse 0.22s ease-out;
}

@keyframes ir-btn-pulse {
  0% {
    box-shadow: 0 0 0 0 rgba(37, 99, 235, 0.55);
  }
  100% {
    box-shadow: 0 0 0 8px rgba(37, 99, 235, 0);
  }
}

.repeat-live-badge {
  display: inline-flex;
  align-items: center;
  margin-left: 6px;
  padding: 1px 8px;
  border-radius: 999px;
  background: #2563eb;
  color: #fff;
  font-size: 11px;
  font-weight: 700;
  vertical-align: middle;
}

.pref-inline-card {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  padding: 12px 14px;
}

.pref-inline-info {
  display: flex;
  flex-direction: column;
  gap: 2px;
}

.pref-inline-title {
  font-size: 13px;
  font-weight: 600;
}

.pref-inline-sub {
  font-size: 11px;
  opacity: 0.68;
}
</style>
