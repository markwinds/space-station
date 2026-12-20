<template>
  <div class="cl-workspace" :class="{ 'is-mobile': isMobile }">
    <div v-if="isMobile && showSidebar" class="cl-backdrop" @click="showSidebar = false" />

    <!-- Left Sidebar -->
    <aside class="cl-sidebar" :class="{ 'is-open': !isMobile || showSidebar }">
      <div class="cl-sidebar-top">
        <router-link class="cl-home-link" to="/" title="返回工作台">
          <n-icon size="16"><ChevronBackOutline /></n-icon>
          <span>工作台</span>
        </router-link>
        <span class="cl-local-pill" title="全部运算在浏览器本地完成">纯本地</span>
      </div>

      <div class="cl-sidebar-heading">编解码 · 加密 · 嵌入式</div>

      <nav class="cl-nav">
        <button
          v-for="tab in LAB_MODULES"
          :key="tab.id"
          type="button"
          class="cl-nav-item"
          :class="{ 'is-active': activeModule === tab.id }"
          @click="selectModule(tab.id)"
        >
          <span class="cl-nav-badge" :style="{ color: tab.color, background: `${tab.color}16` }">{{ tab.badge }}</span>
          <span class="cl-nav-text">
            <strong>{{ tab.title }}</strong>
            <small>{{ tab.sub }}</small>
          </span>
        </button>
      </nav>
    </aside>

    <!-- Main Workbench -->
    <main class="cl-main">
      <header class="cl-topbar">
        <div class="cl-topbar-left">
          <router-link v-if="isMobile" class="cl-top-home-btn" to="/" title="返回工作台" aria-label="返回工作台">
            <n-icon size="18"><ChevronBackOutline /></n-icon>
          </router-link>
          <button
            v-if="isMobile"
            type="button"
            class="cl-menu-btn"
            aria-label="切换工具菜单"
            @click="showSidebar = !showSidebar"
          >
            <n-icon size="18"><MenuOutline /></n-icon>
          </button>
          <div class="cl-topbar-title">
            <h2>{{ currentModuleMeta.title }}</h2>
            <small>{{ currentModuleMeta.desc }}</small>
          </div>
        </div>
        <button type="button" class="ss-cmdp-trigger" title="快速搜索工具 (⌘K)" aria-label="快速搜索工具" @click="openCommandPalette">
          <n-icon size="14"><SearchOutline /></n-icon>
          <kbd>⌘K</kbd>
        </button>
      </header>

      <div class="cl-scroll">
        <div class="cl-container">
          <!-- ==================== 1. CODEC ==================== -->
          <template v-if="activeModule === 'codec'">
            <div class="cl-card">
              <div class="cl-codec-modes">
                <button
                  v-for="m in CODEC_MODES"
                  :key="m.id"
                  type="button"
                  class="cl-pill-btn"
                  :class="{ 'is-active': codecMode === m.id }"
                  @click="codecMode = m.id"
                >
                  {{ m.label }}
                </button>
              </div>

              <div class="cl-codec-opts">
                <label v-if="codecMode === 'base64' || codecMode === 'base64url'" class="cl-check-opt">
                  <input v-model="codecHexBytes" type="checkbox" />
                  <span>按 Hex 字节流编解码（如 <code>DE AD BE EF</code>）</span>
                </label>
                <label v-if="codecMode === 'hex'" class="cl-check-opt">
                  <input v-model="codecHexSpaced" type="checkbox" />
                  <span>空格分隔字节</span>
                </label>
                <label v-if="codecMode === 'hex'" class="cl-check-opt">
                  <input v-model="codecHexUpper" type="checkbox" />
                  <span>大写 HEX</span>
                </label>
                <label v-if="codecMode === 'url'" class="cl-check-opt">
                  <input v-model="codecUrlFull" type="checkbox" />
                  <span>保留 URL 结构字符（encodeURI）</span>
                </label>
              </div>

              <div class="cl-dual-grid">
                <div class="cl-pane">
                  <div class="cl-pane-head">
                    <span>原文 / 输入</span>
                    <div class="cl-pane-actions">
                      <button type="button" class="cl-link-btn" @click="codecInput = ''">清空</button>
                      <button type="button" class="cl-link-btn" @click="copyText(codecInput)">复制</button>
                    </div>
                  </div>
                  <textarea
                    v-model="codecInput"
                    class="cl-textarea"
                    rows="7"
                    placeholder="输入待编码或待解码的内容…"
                  />
                </div>

                <div class="cl-pane">
                  <div class="cl-pane-head">
                    <span>输出结果</span>
                    <div class="cl-pane-actions">
                      <button type="button" class="cl-link-btn" @click="swapCodecIo">互换输入输出</button>
                      <button type="button" class="cl-link-btn" @click="copyText(codecOutput)">复制结果</button>
                    </div>
                  </div>
                  <textarea
                    v-model="codecOutput"
                    class="cl-textarea cl-textarea--out"
                    rows="7"
                    readonly
                    placeholder="点击下方「编码」或「解码」查看结果…"
                  />
                </div>
              </div>

              <div v-if="codecError" class="cl-error-box">{{ codecError }}</div>

              <div class="cl-action-bar">
                <n-button type="primary" size="small" @click="runCodecEncode">编码 Encode →</n-button>
                <n-button type="primary" secondary size="small" @click="runCodecDecode">← 解码 Decode</n-button>
              </div>
            </div>

            <!-- URL Parameter Breakdown -->
            <div v-if="codecMode === 'url' && parsedUrlInfo" class="cl-card">
              <div class="cl-section-title">URL 结构与参数解析</div>
              <div v-if="parsedUrlInfo.host" class="cl-kv-grid">
                <div><span>协议</span><code>{{ parsedUrlInfo.protocol }}</code></div>
                <div><span>主机</span><code>{{ parsedUrlInfo.host }}</code></div>
                <div><span>路径</span><code>{{ parsedUrlInfo.pathname }}</code></div>
                <div v-if="parsedUrlInfo.hash"><span>Hash</span><code>{{ parsedUrlInfo.hash }}</code></div>
              </div>
              <div v-if="parsedUrlInfo.params.length" class="cl-table-scroll">
                <table class="cl-table">
                  <thead>
                    <tr><th>参数名</th><th>解码后的值</th><th /></tr>
                  </thead>
                  <tbody>
                    <tr v-for="(p, idx) in parsedUrlInfo.params" :key="idx">
                      <td><code>{{ p.key }}</code></td>
                      <td><code>{{ p.value }}</code></td>
                      <td class="cl-td-act">
                        <button type="button" class="cl-link-btn" @click="copyText(p.value)">复制</button>
                      </td>
                    </tr>
                  </tbody>
                </table>
              </div>
            </div>
          </template>

          <!-- ==================== 2. HASH / HMAC / CRC ==================== -->
          <template v-else-if="activeModule === 'hash'">
            <div class="cl-card">
              <div class="cl-row-between">
                <div class="cl-inline-group">
                  <button
                    type="button"
                    class="cl-pill-btn"
                    :class="{ 'is-active': hashInputMode === 'utf8' }"
                    @click="hashInputMode = 'utf8'"
                  >
                    UTF-8 文本
                  </button>
                  <button
                    type="button"
                    class="cl-pill-btn"
                    :class="{ 'is-active': hashInputMode === 'hex' }"
                    @click="hashInputMode = 'hex'"
                  >
                    Hex 字节流（串口/协议帧）
                  </button>
                  <span class="cl-byte-badge">{{ hashByteLen }} 字节</span>
                </div>
                <label class="cl-check-opt">
                  <input v-model="hashUppercase" type="checkbox" />
                  <span>大写输出</span>
                </label>
              </div>

              <textarea
                v-model="hashInput"
                class="cl-textarea"
                rows="4"
                :placeholder="hashInputMode === 'hex' ? '例如：01 03 00 00 00 0A（支持空格、0x、逗号分隔）' : '输入任意文本，实时计算全部哈希与 CRC 校验…'"
              />

              <div class="cl-hmac-row">
                <span class="cl-field-label">HMAC 密钥（可选）</span>
                <n-input v-model:value="hmacSecret" size="small" placeholder="填写后自动计算 HMAC-SHA256 / SHA384 / SHA512" />
              </div>

              <div v-if="hashError" class="cl-error-box">{{ hashError }}</div>
            </div>

            <div class="cl-two-col">
              <!-- Standard Crypto Hashes -->
              <div class="cl-card">
                <div class="cl-section-title">摘要与 HMAC</div>
                <div class="cl-result-list">
                  <div v-for="row in hashDigestRows" :key="row.label" class="cl-result-row">
                    <span class="cl-result-label">{{ row.label }}</span>
                    <code class="cl-result-val">{{ row.value }}</code>
                    <button type="button" class="cl-copy-mini" title="复制" @click="copyText(row.value)">
                      <n-icon size="14"><CopyOutline /></n-icon>
                    </button>
                  </div>
                </div>
              </div>

              <!-- Embedded CRC & Checksum -->
              <div class="cl-card">
                <div class="cl-section-title">嵌入式 CRC 与帧校验</div>
                <div class="cl-result-list">
                  <div v-for="row in crcResultRows" :key="row.label" class="cl-result-row">
                    <span class="cl-result-label">{{ row.label }}</span>
                    <code class="cl-result-val">{{ row.value }}</code>
                    <button type="button" class="cl-copy-mini" title="复制" @click="copyText(row.value)">
                      <n-icon size="14"><CopyOutline /></n-icon>
                    </button>
                  </div>
                </div>
              </div>
            </div>
          </template>

          <!-- ==================== 3. AES ==================== -->
          <template v-else-if="activeModule === 'aes'">
            <div class="cl-card">
              <div class="cl-grid-3">
                <div class="cl-field">
                  <label>加密模式</label>
                  <n-select v-model:value="aesForm.mode" size="small" :options="AES_MODE_OPTIONS" />
                </div>
                <div class="cl-field">
                  <label>密文编码格式</label>
                  <n-select v-model:value="aesForm.cipherEncoding" size="small" :options="CIPHER_ENC_OPTIONS" />
                </div>
                <div v-if="aesForm.mode === 'AES-GCM'" class="cl-field">
                  <label>AAD 附加认证数据（可选）</label>
                  <n-input v-model:value="aesForm.aad" size="small" placeholder="可选 UTF-8 认证数据" />
                </div>
              </div>

              <div class="cl-grid-2">
                <div class="cl-field">
                  <div class="cl-row-between">
                    <label>密钥 Key（16 / 24 / 32 字节）</label>
                    <div class="cl-inline-group">
                      <button type="button" class="cl-link-btn" @click="genRandomAesKey(16)">随机128位</button>
                      <button type="button" class="cl-link-btn" @click="genRandomAesKey(32)">随机256位</button>
                    </div>
                  </div>
                  <div class="cl-input-with-fmt">
                    <n-select v-model:value="aesForm.keyFormat" size="small" class="cl-fmt-sel" :options="KEY_FMT_OPTIONS" />
                    <n-input v-model:value="aesForm.key" size="small" placeholder="输入密钥" />
                  </div>
                </div>

                <div class="cl-field">
                  <div class="cl-row-between">
                    <label>IV / Nonce（GCM 推荐 12B，CBC 必须 16B）</label>
                    <button type="button" class="cl-link-btn" @click="genRandomAesIv">随机生成</button>
                  </div>
                  <div class="cl-input-with-fmt">
                    <n-select v-model:value="aesForm.ivFormat" size="small" class="cl-fmt-sel" :options="KEY_FMT_OPTIONS" />
                    <n-input v-model:value="aesForm.iv" size="small" placeholder="输入 IV / Nonce" />
                  </div>
                </div>
              </div>

              <div class="cl-dual-grid">
                <div class="cl-pane">
                  <div class="cl-pane-head">
                    <span>明文 (Plaintext)</span>
                    <button type="button" class="cl-link-btn" @click="copyText(aesForm.plaintext)">复制</button>
                  </div>
                  <textarea v-model="aesForm.plaintext" class="cl-textarea" rows="6" placeholder="输入待加密的明文…" />
                </div>
                <div class="cl-pane">
                  <div class="cl-pane-head">
                    <span>密文 (Ciphertext · {{ aesForm.cipherEncoding.toUpperCase() }})</span>
                    <button type="button" class="cl-link-btn" @click="copyText(aesForm.ciphertext)">复制</button>
                  </div>
                  <textarea v-model="aesForm.ciphertext" class="cl-textarea" rows="6" placeholder="输入待解密的密文…" />
                </div>
              </div>

              <div v-if="aesError" class="cl-error-box">{{ aesError }}</div>

              <div class="cl-action-bar">
                <n-button type="primary" size="small" @click="runAesEncrypt">加密 Encrypt →</n-button>
                <n-button type="primary" secondary size="small" @click="runAesDecrypt">← 解密 Decrypt</n-button>
              </div>
            </div>
          </template>

          <!-- ==================== 4. JWT ==================== -->
          <template v-else-if="activeModule === 'jwt'">
            <div class="cl-card">
              <div class="cl-pane-head">
                <span>JWT Token（支持自动去除 Bearer 前缀）</span>
                <div class="cl-pane-actions">
                  <button type="button" class="cl-link-btn" @click="fillSampleJwt">填入示例</button>
                  <button type="button" class="cl-link-btn" @click="copyText(jwtInput)">复制 Token</button>
                </div>
              </div>
              <textarea
                v-model="jwtInput"
                class="cl-textarea"
                rows="4"
                placeholder="粘贴 eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9..."
              />
              <div v-if="jwtError" class="cl-error-box">{{ jwtError }}</div>

              <div v-if="decodedJwt" class="cl-jwt-status-row">
                <span class="cl-tag cl-tag--blue">算法：{{ decodedJwt.alg }}</span>
                <span v-if="decodedJwt.expMs !== undefined" class="cl-tag" :class="decodedJwt.isExpired ? 'cl-tag--red' : 'cl-tag--green'">
                  {{ decodedJwt.isExpired ? "已过期" : "有效" }} · exp: {{ formatDateTime(decodedJwt.expMs) }}
                </span>
                <span v-if="decodedJwt.iatMs !== undefined" class="cl-tag cl-tag--gray">
                  iat: {{ formatDateTime(decodedJwt.iatMs) }}
                </span>
                <span v-if="jwtVerifyStatus" class="cl-tag" :class="jwtVerifyStatus.className">
                  {{ jwtVerifyStatus.text }}
                </span>
              </div>
            </div>

            <div class="cl-dual-grid">
              <div class="cl-card">
                <div class="cl-pane-head">
                  <span>Header (JSON)</span>
                  <button type="button" class="cl-link-btn" @click="copyText(jwtHeaderEdit)">复制</button>
                </div>
                <textarea v-model="jwtHeaderEdit" class="cl-textarea" rows="6" />
              </div>
              <div class="cl-card">
                <div class="cl-pane-head">
                  <span>Payload (JSON · 可编辑后重新签发)</span>
                  <button type="button" class="cl-link-btn" @click="copyText(jwtPayloadEdit)">复制</button>
                </div>
                <textarea v-model="jwtPayloadEdit" class="cl-textarea" rows="6" />
              </div>
            </div>

            <div class="cl-card">
              <div class="cl-section-title">HMAC 签名校验与重新签发（HS256 / HS384 / HS512）</div>
              <div class="cl-jwt-sign-row">
                <n-select v-model:value="jwtSignAlg" size="small" class="cl-fmt-sel" :options="JWT_ALG_OPTIONS" />
                <n-input v-model:value="jwtSecret" size="small" placeholder="输入 HMAC Secret 密钥自动验证或重新签发" />
                <n-button size="small" type="primary" secondary @click="resignJwt">用上方 Payload 重新签发</n-button>
              </div>
            </div>
          </template>

          <!-- ==================== 5. TIME & CRON ==================== -->
          <template v-else-if="activeModule === 'time'">
            <div class="cl-card">
              <div class="cl-live-clock">
                <div class="cl-clock-item" @click="copyText(String(Math.floor(liveNowMs / 1000)))" title="点击复制">
                  <span>当前 Unix 秒</span>
                  <strong>{{ Math.floor(liveNowMs / 1000) }}</strong>
                </div>
                <div class="cl-clock-item" @click="copyText(String(liveNowMs))" title="点击复制">
                  <span>当前 Unix 毫秒</span>
                  <strong>{{ liveNowMs }}</strong>
                </div>
                <div class="cl-clock-item" @click="copyText(new Date(liveNowMs).toISOString())" title="点击复制">
                  <span>UTC ISO-8601</span>
                  <strong>{{ new Date(liveNowMs).toISOString() }}</strong>
                </div>
                <n-button size="tiny" secondary @click="clockPaused = !clockPaused">
                  {{ clockPaused ? "恢复" : "暂停" }}
                </n-button>
              </div>

              <div class="cl-time-convert-row">
                <n-input
                  v-model:value="timeInput"
                  size="small"
                  placeholder="输入时间戳（秒或毫秒）或日期字符串（如 2026-12-20 01:30:00）"
                />
                <n-button size="small" secondary @click="timeInput = String(Math.floor(Date.now() / 1000))">填入当前秒</n-button>
              </div>

              <div v-if="parsedTimeResult" class="cl-result-list">
                <div v-for="row in parsedTimeResult" :key="row.label" class="cl-result-row">
                  <span class="cl-result-label">{{ row.label }}</span>
                  <code class="cl-result-val">{{ row.value }}</code>
                  <button type="button" class="cl-copy-mini" @click="copyText(row.value)">
                    <n-icon size="14"><CopyOutline /></n-icon>
                  </button>
                </div>
              </div>
            </div>

            <div class="cl-card">
              <div class="cl-section-title">Cron 表达式解析与触发时间推演（支持 5 位与 6 位含秒）</div>
              <div class="cl-cron-presets">
                <button
                  v-for="p in CRON_PRESETS"
                  :key="p.expr"
                  type="button"
                  class="cl-preset-chip"
                  @click="cronExpr = p.expr"
                >
                  {{ p.label }} (<code>{{ p.expr }}</code>)
                </button>
              </div>

              <n-input v-model:value="cronExpr" size="small" placeholder="例如：*/15 * * * * 或 0 0 9 * * 1-5" />

              <div v-if="cronError" class="cl-error-box">{{ cronError }}</div>
              <template v-else-if="cronEval">
                <div class="cl-cron-summary">
                  <strong>语义概览：</strong>{{ cronEval.summary }}（{{ cronEval.hasSeconds ? "6 位含秒" : "标准 5 位" }}）
                </div>
                <div class="cl-cron-runs">
                  <div v-for="(d, idx) in cronEval.nextRuns" :key="idx" class="cl-cron-run-row">
                    <span class="cl-cron-idx">#{{ idx + 1 }}</span>
                    <code>{{ formatDateTime(d.getTime()) }}</code>
                    <small>{{ formatWeekday(d) }}</small>
                  </div>
                </div>
              </template>
            </div>
          </template>

          <!-- ==================== 6. EMBEDDED / BITWISE / IEEE-754 ==================== -->
          <template v-else-if="activeModule === 'embedded'">
            <!-- Radix + 32-bit Register Bit Toggle -->
            <div class="cl-card">
              <div class="cl-row-between">
                <div class="cl-section-title">多进制联动 & 32-bit 寄存器位图</div>
                <div class="cl-inline-group">
                  <n-button size="tiny" secondary @click="setRegValue(0)">清零</n-button>
                  <n-button size="tiny" secondary @click="setRegValue((~regUint32) >>> 0)">~取反</n-button>
                  <n-button size="tiny" secondary @click="setRegValue((regUint32 << 1) >>> 0)">&lt;&lt;1</n-button>
                  <n-button size="tiny" secondary @click="setRegValue(regUint32 >>> 1)">&gt;&gt;1</n-button>
                  <n-button size="tiny" secondary @click="bswapReg32">字节序翻转</n-button>
                </div>
              </div>

              <div class="cl-grid-4">
                <div class="cl-field">
                  <label>HEX（十六进制）</label>
                  <n-input :value="regHexDisplay" size="small" @update:value="onRegHexInput" @blur="regHexDraft = null" />
                </div>
                <div class="cl-field">
                  <label>UINT32（无符号）</label>
                  <n-input :value="regUintDisplay" size="small" @update:value="onRegUintInput" @blur="regUintDraft = null" />
                </div>
                <div class="cl-field">
                  <label>INT32（有符号）</label>
                  <n-input :value="regIntDisplay" size="small" @update:value="onRegIntInput" @blur="regIntDraft = null" />
                </div>
                <div class="cl-field">
                  <label>OCT（八进制）</label>
                  <n-input :value="'0o' + regUint32.toString(8)" size="small" readonly />
                </div>
              </div>

              <!-- Interactive 32-bit grid grouped by 4 bytes -->
              <div class="cl-bit-bytes">
                <div v-for="byteIdx in [3, 2, 1, 0]" :key="byteIdx" class="cl-byte-group">
                  <div class="cl-byte-header">
                    <span>Byte {{ byteIdx }}</span>
                    <code>0x{{ ((regUint32 >>> (byteIdx * 8)) & 0xff).toString(16).padStart(2, "0").toUpperCase() }}</code>
                  </div>
                  <div class="cl-byte-bits">
                    <button
                      v-for="bitOffset in [7, 6, 5, 4, 3, 2, 1, 0]"
                      :key="bitOffset"
                      type="button"
                      class="cl-bit-cell"
                      :class="{ 'is-one': isBitSet(byteIdx * 8 + bitOffset) }"
                      @click="toggleBit(byteIdx * 8 + bitOffset)"
                    >
                      <small>{{ byteIdx * 8 + bitOffset }}</small>
                      <strong>{{ isBitSet(byteIdx * 8 + bitOffset) ? 1 : 0 }}</strong>
                    </button>
                  </div>
                </div>
              </div>

              <div class="cl-bitmask-line">
                <span>C 位掩码表达式：</span>
                <code>{{ cBitmaskExpression }}</code>
                <button type="button" class="cl-link-btn" @click="copyText(cBitmaskExpression)">复制</button>
              </div>
            </div>

            <!-- IEEE-754 Float32 / Float64 & Modbus Byte Orders -->
            <div class="cl-card">
              <div class="cl-section-title">IEEE-754 浮点数与大小端 / Modbus 字节序转换</div>

              <div class="cl-grid-2">
                <div class="cl-field">
                  <label>Float32 数值 → 字节序</label>
                  <n-input v-model:value="float32Input" size="small" placeholder="例如：100.0、-3.14159" />
                </div>
                <div class="cl-field">
                  <label>4 字节 Hex → 还原 Float32</label>
                  <div class="cl-input-with-fmt">
                    <n-select v-model:value="float32HexOrder" size="small" class="cl-fmt-sel" :options="BYTE_ORDER_OPTIONS" />
                    <n-input v-model:value="float32HexInput" size="small" placeholder="例如：00 00 C8 42" />
                    <n-button size="small" secondary @click="applyHexToFloat32">解码</n-button>
                  </div>
                </div>
              </div>

              <div v-if="float32Error" class="cl-error-box">{{ float32Error }}</div>

              <template v-if="float32Info">
                <div class="cl-ieee-bits">
                  <div class="cl-ieee-seg is-sign">
                    <small>Sign (1)</small>
                    <code>{{ float32Info.sign }}</code>
                  </div>
                  <div class="cl-ieee-seg is-exp">
                    <small>Exponent (8 · 2^{{ float32Info.exponentValue }})</small>
                    <code>{{ float32Info.exponentBits }}</code>
                  </div>
                  <div class="cl-ieee-seg is-man">
                    <small>Mantissa (23)</small>
                    <code>{{ float32Info.mantissaBits }}</code>
                  </div>
                </div>

                <div class="cl-result-list">
                  <div class="cl-result-row">
                    <span class="cl-result-label">ABCD (Big-Endian 大端)</span>
                    <code class="cl-result-val">{{ float32Info.bytesABCD }}</code>
                    <button type="button" class="cl-copy-mini" @click="copyText(float32Info.bytesABCD)"><n-icon size="14"><CopyOutline /></n-icon></button>
                  </div>
                  <div class="cl-result-row">
                    <span class="cl-result-label">DCBA (Little-Endian 小端)</span>
                    <code class="cl-result-val">{{ float32Info.bytesDCBA }}</code>
                    <button type="button" class="cl-copy-mini" @click="copyText(float32Info.bytesDCBA)"><n-icon size="14"><CopyOutline /></n-icon></button>
                  </div>
                  <div class="cl-result-row">
                    <span class="cl-result-label">CDAB (Modbus 字交换)</span>
                    <code class="cl-result-val">{{ float32Info.bytesCDAB }}</code>
                    <button type="button" class="cl-copy-mini" @click="copyText(float32Info.bytesCDAB)"><n-icon size="14"><CopyOutline /></n-icon></button>
                  </div>
                  <div class="cl-result-row">
                    <span class="cl-result-label">BADC (字节交换)</span>
                    <code class="cl-result-val">{{ float32Info.bytesBADC }}</code>
                    <button type="button" class="cl-copy-mini" @click="copyText(float32Info.bytesBADC)"><n-icon size="14"><CopyOutline /></n-icon></button>
                  </div>
                  <div class="cl-result-row">
                    <span class="cl-result-label">Float64 大端 / 小端</span>
                    <code class="cl-result-val">BE: {{ float64Info.bigEndian }}  |  LE: {{ float64Info.littleEndian }}</code>
                    <button type="button" class="cl-copy-mini" @click="copyText(float64Info.littleEndian)"><n-icon size="14"><CopyOutline /></n-icon></button>
                  </div>
                </div>
              </template>
            </div>
          </template>

          <!-- ==================== 7. IP / CIDR ==================== -->
          <template v-else-if="activeModule === 'cidr'">
            <div class="cl-card">
              <div class="cl-section-title">IPv4 / CIDR 子网计算器</div>
              <div class="cl-cidr-input-row">
                <n-input v-model:value="cidrInput" size="small" placeholder="例如：192.168.10.25/24 或 10.0.0.1/16" />
                <div class="cl-inline-group">
                  <button v-for="p in [8, 16, 20, 24, 26, 28, 30]" :key="p" type="button" class="cl-preset-chip" @click="setCidrPrefix(p)">
                    /{{ p }}
                  </button>
                </div>
              </div>

              <div v-if="cidrError" class="cl-error-box">{{ cidrError }}</div>

              <template v-else-if="cidrInfo">
                <div class="cl-kv-grid">
                  <div><span>网络地址</span><code>{{ cidrInfo.networkAddress }}/{{ cidrInfo.prefix }}</code></div>
                  <div><span>广播地址</span><code>{{ cidrInfo.broadcastAddress }}</code></div>
                  <div><span>可用主机范围</span><code>{{ cidrInfo.firstHost }} ~ {{ cidrInfo.lastHost }}</code></div>
                  <div><span>可用主机数 / 总数</span><code>{{ cidrInfo.usableHosts.toLocaleString() }} / {{ cidrInfo.totalAddresses.toLocaleString() }}</code></div>
                  <div><span>子网掩码</span><code>{{ cidrInfo.subnetMask }}</code></div>
                  <div><span>通配符反掩码</span><code>{{ cidrInfo.wildcardMask }}</code></div>
                  <div><span>地址分类</span><code>{{ cidrInfo.ipClass }} · {{ cidrInfo.scope }}</code></div>
                  <div><span>32 位整数 / Hex</span><code>{{ cidrInfo.ipInt }} (0x{{ cidrInfo.ipInt.toString(16).padStart(8, "0").toUpperCase() }})</code></div>
                </div>

                <div class="cl-result-list">
                  <div class="cl-result-row">
                    <span class="cl-result-label">IP 二进制</span>
                    <code class="cl-result-val">{{ cidrInfo.ipBinary }}</code>
                  </div>
                  <div class="cl-result-row">
                    <span class="cl-result-label">掩码二进制</span>
                    <code class="cl-result-val">{{ cidrInfo.maskBinary }}</code>
                  </div>
                </div>
              </template>
            </div>

            <div v-if="cidrInfo && cidrInfo.prefix < 32" class="cl-card">
              <div class="cl-row-between">
                <div class="cl-section-title">子网快速拆分</div>
                <div class="cl-inline-group">
                  <span class="cl-field-label">拆分为前缀</span>
                  <n-select v-model:value="splitTargetPrefix" size="tiny" class="cl-fmt-sel" :options="splitPrefixOptions" />
                </div>
              </div>
              <div v-if="subnetSplits.length" class="cl-table-scroll">
                <table class="cl-table">
                  <thead>
                    <tr><th>子网 CIDR</th><th>可用 IP 范围</th><th>广播地址</th><th>主机数</th></tr>
                  </thead>
                  <tbody>
                    <tr v-for="row in subnetSplits" :key="row.cidr">
                      <td><code>{{ row.cidr }}</code></td>
                      <td><code>{{ row.range }}</code></td>
                      <td><code>{{ row.broadcast }}</code></td>
                      <td><code>{{ row.usableHosts.toLocaleString() }}</code></td>
                    </tr>
                  </tbody>
                </table>
              </div>
            </div>
          </template>
        </div>
      </div>
    </main>
  </div>
</template>

<script setup lang="ts">
import { ChevronBackOutline, CopyOutline, MenuOutline, SearchOutline } from "@vicons/ionicons5";
import { NButton, NIcon, NInput, NSelect, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import { RouterLink } from "vue-router";
import { writeClipboard } from "@/utils/clipboard";
import {
  base64ToBytes,
  bytesToBase64,
  bytesToHex,
  bytesToUtf8,
  decodeHtmlEntities,
  decodeUnicodeEscape,
  encodeHtmlEntities,
  encodeUnicodeEscape,
  parseHexToBytes,
  parseUrlDetails,
  utf8ToBytes,
} from "@/components/tools/codec/codecUtils";
import {
  aesDecrypt,
  aesEncrypt,
  computeEmbeddedChecksums,
  decodeJwt,
  decodeKeyMaterial,
  digestBytes,
  hmacBytes,
  md5Bytes,
  randomBytesHex,
  signJwtHmac,
  verifyJwtHmac,
  type AesMode,
  type CipherEncoding,
  type DecodedJwt,
  type KeyInputFormat,
} from "@/components/tools/codec/cryptoUtils";
import {
  calculateCidr,
  decodeFloat32FromHex,
  encodeFloat32,
  encodeFloat64Hex,
  evaluateCron,
  splitSubnet,
  type ByteOrder4,
} from "@/components/tools/codec/embeddedUtils";

type LabModuleId = "codec" | "hash" | "aes" | "jwt" | "time" | "embedded" | "cidr";

const LAB_MODULES: Array<{ id: LabModuleId; badge: string; color: string; title: string; sub: string; desc: string }> = [
  {
    id: "codec",
    badge: "B64",
    color: "#2563eb",
    title: "常用编解码",
    sub: "Base64 · Hex · URL · Unicode",
    desc: "Base64 / Base64URL、Hex 字节流、URL 参数解析、Unicode 转义与 HTML 实体互转",
  },
  {
    id: "hash",
    badge: "CRC",
    color: "#0f766e",
    title: "哈希与 CRC 校验",
    sub: "MD5 · SHA · HMAC · Modbus",
    desc: "支持 UTF-8 与 Hex 帧输入，实时输出 MD5/SHA/HMAC 及 Modbus/CCITT/XMODEM/CRC32/XOR",
  },
  {
    id: "aes",
    badge: "AES",
    color: "#7c3aed",
    title: "AES 对称加解密",
    sub: "AES-GCM · AES-CBC",
    desc: "基于 WebCrypto 原生 AES-128/192/256 GCM 与 CBC 双向加解密，支持随机密钥与 AAD",
  },
  {
    id: "jwt",
    badge: "JWT",
    color: "#db2777",
    title: "JWT 解析与验签",
    sub: "Header · Payload · HS256",
    desc: "拆解 JWT 载荷、校验过期时间，支持 HS256/384/512 本地验签与修改后重签",
  },
  {
    id: "time",
    badge: "CRON",
    color: "#ea580c",
    title: "时间戳与 Cron",
    sub: "Unix · ISO · 未来触发时间",
    desc: "秒/毫秒时间戳与日期双向转换，5/6 位 Cron 表达式语义解读与未来 10 次触发推演",
  },
  {
    id: "embedded",
    badge: "BIT",
    color: "#0284c7",
    title: "进制 · 位图 · 浮点",
    sub: "32-bit 寄存器 · IEEE-754",
    desc: "多进制同步换算、32 位交互式位翻转面板、IEEE-754 浮点与 Modbus ABCD/DCBA/CDAB 字节序",
  },
  {
    id: "cidr",
    badge: "IP",
    color: "#16a34a",
    title: "IP / CIDR 子网",
    sub: "掩码 · 网段 · 子网拆分",
    desc: "计算网络地址、广播地址、可用主机范围、通配符掩码、二进制视图与快速子网拆分",
  },
];

const CODEC_MODES = [
  { id: "base64", label: "Base64" },
  { id: "base64url", label: "Base64URL" },
  { id: "hex", label: "Hex 十六进制" },
  { id: "url", label: "URL 编解码" },
  { id: "unicode", label: "Unicode 转义" },
  { id: "html", label: "HTML 实体" },
] as const;

const AES_MODE_OPTIONS = [
  { label: "AES-GCM (推荐 · 认证加密)", value: "AES-GCM" },
  { label: "AES-CBC (PKCS7 填充)", value: "AES-CBC" },
];
const CIPHER_ENC_OPTIONS = [
  { label: "Base64", value: "base64" },
  { label: "Hex", value: "hex" },
];
const KEY_FMT_OPTIONS = [
  { label: "Hex", value: "hex" },
  { label: "UTF-8", value: "utf8" },
  { label: "Base64", value: "base64" },
];
const JWT_ALG_OPTIONS = [
  { label: "HS256", value: "HS256" },
  { label: "HS384", value: "HS384" },
  { label: "HS512", value: "HS512" },
];
const BYTE_ORDER_OPTIONS = [
  { label: "ABCD (大端)", value: "ABCD" },
  { label: "DCBA (小端)", value: "DCBA" },
  { label: "CDAB (字交换)", value: "CDAB" },
  { label: "BADC (字节交换)", value: "BADC" },
];
const CRON_PRESETS = [
  { label: "每 5 分钟", expr: "*/5 * * * *" },
  { label: "每小时整点", expr: "0 * * * *" },
  { label: "每天 00:00", expr: "0 0 * * *" },
  { label: "工作日 09:00", expr: "0 9 * * 1-5" },
  { label: "每 15 秒 (6位)", expr: "*/15 * * * * *" },
];

const message = useMessage();
const isMobile = ref(typeof window !== "undefined" && window.innerWidth <= 900);
const showSidebar = ref(false);
let mobileMql: MediaQueryList | null = null;

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

const activeModule = ref<LabModuleId>("codec");
const currentModuleMeta = computed(() => LAB_MODULES.find((m) => m.id === activeModule.value) ?? LAB_MODULES[0]);

function selectModule(id: LabModuleId) {
  activeModule.value = id;
  if (isMobile.value) showSidebar.value = false;
}

async function copyText(text: string) {
  if (!text) return;
  if (await writeClipboard(text)) {
    message.success("已复制");
  } else {
    message.error("复制失败");
  }
}

// ==================== 1. CODEC ====================
const codecMode = ref<(typeof CODEC_MODES)[number]["id"]>("base64");
const codecInput = ref("Hello Space Station 你好！");
const codecOutput = ref("");
const codecError = ref("");
const codecHexBytes = ref(false);
const codecHexSpaced = ref(true);
const codecHexUpper = ref(true);
const codecUrlFull = ref(false);

const parsedUrlInfo = computed(() => parseUrlDetails(codecInput.value));

watch(codecMode, () => {
  codecOutput.value = "";
  codecError.value = "";
});

function runCodecEncode() {
  codecError.value = "";
  try {
    const src = codecInput.value;
    if (codecMode.value === "base64" || codecMode.value === "base64url") {
      const bytes = codecHexBytes.value ? parseHexToBytes(src) : utf8ToBytes(src);
      codecOutput.value = bytesToBase64(bytes, codecMode.value === "base64url");
    } else if (codecMode.value === "hex") {
      codecOutput.value = bytesToHex(utf8ToBytes(src), codecHexSpaced.value ? " " : "", codecHexUpper.value);
    } else if (codecMode.value === "url") {
      codecOutput.value = codecUrlFull.value ? encodeURI(src) : encodeURIComponent(src);
    } else if (codecMode.value === "unicode") {
      codecOutput.value = encodeUnicodeEscape(src);
    } else if (codecMode.value === "html") {
      codecOutput.value = encodeHtmlEntities(src);
    }
  } catch (e) {
    codecError.value = e instanceof Error ? e.message : "编码失败";
  }
}

function runCodecDecode() {
  codecError.value = "";
  try {
    const src = codecInput.value;
    if (codecMode.value === "base64" || codecMode.value === "base64url") {
      const bytes = base64ToBytes(src);
      codecOutput.value = codecHexBytes.value ? bytesToHex(bytes, " ", true) : bytesToUtf8(bytes);
    } else if (codecMode.value === "hex") {
      codecOutput.value = bytesToUtf8(parseHexToBytes(src));
    } else if (codecMode.value === "url") {
      codecOutput.value = decodeURIComponent(src);
    } else if (codecMode.value === "unicode") {
      codecOutput.value = decodeUnicodeEscape(src);
    } else if (codecMode.value === "html") {
      codecOutput.value = decodeHtmlEntities(src);
    }
  } catch (e) {
    codecError.value = e instanceof Error ? e.message : "解码失败（请检查输入格式）";
  }
}

function swapCodecIo() {
  const prevOut = codecOutput.value;
  codecOutput.value = codecInput.value;
  codecInput.value = prevOut;
}

// ==================== 2. HASH / HMAC / CRC ====================
const hashInputMode = ref<"utf8" | "hex">("utf8");
const hashInput = ref("123456789");
const hashUppercase = ref(false);
const hmacSecret = ref("");
const hashError = ref("");
const hashByteLen = ref(0);
const hashDigestRows = ref<Array<{ label: string; value: string }>>([]);
const crcResultRows = ref<Array<{ label: string; value: string }>>([]);
let hashSeq = 0;

async function recomputeHashes() {
  const seq = ++hashSeq;
  hashError.value = "";
  let data: Uint8Array;
  try {
    data = hashInputMode.value === "hex" ? parseHexToBytes(hashInput.value) : utf8ToBytes(hashInput.value);
  } catch (e) {
    if (seq !== hashSeq) return;
    hashError.value = e instanceof Error ? e.message : "输入解析失败";
    hashByteLen.value = 0;
    return;
  }
  hashByteLen.value = data.length;
  const upper = hashUppercase.value;

  const md5 = bytesToHex(md5Bytes(data), "", upper);
  const [sha1, sha256, sha384, sha512] = await Promise.all([
    digestBytes("SHA-1", data),
    digestBytes("SHA-256", data),
    digestBytes("SHA-384", data),
    digestBytes("SHA-512", data),
  ]);
  if (seq !== hashSeq) return;

  const rows: Array<{ label: string; value: string }> = [
    { label: "MD5", value: md5 },
    { label: "SHA-1", value: bytesToHex(sha1, "", upper) },
    { label: "SHA-256", value: bytesToHex(sha256, "", upper) },
    { label: "SHA-384", value: bytesToHex(sha384, "", upper) },
    { label: "SHA-512", value: bytesToHex(sha512, "", upper) },
  ];

  if (hmacSecret.value.length > 0) {
    const keyBytes = utf8ToBytes(hmacSecret.value);
    const [h256, h384, h512] = await Promise.all([
      hmacBytes("SHA-256", keyBytes, data),
      hmacBytes("SHA-384", keyBytes, data),
      hmacBytes("SHA-512", keyBytes, data),
    ]);
    if (seq !== hashSeq) return;
    rows.push(
      { label: "HMAC-SHA256", value: bytesToHex(h256, "", upper) },
      { label: "HMAC-SHA384", value: bytesToHex(h384, "", upper) },
      { label: "HMAC-SHA512", value: bytesToHex(h512, "", upper) },
    );
  }
  hashDigestRows.value = rows;

  const crc = computeEmbeddedChecksums(data);
  crcResultRows.value = [
    { label: "CRC-16/MODBUS (小端帧序)", value: crc.crc16ModbusLe },
    { label: "CRC-16/MODBUS (大端值)", value: crc.crc16ModbusBe },
    { label: "CRC-16/CCITT-FALSE", value: crc.crc16CcittFalse },
    { label: "CRC-16/XMODEM", value: crc.crc16Xmodem },
    { label: "CRC-32 (IEEE 802.3)", value: crc.crc32Ieee },
    { label: "CRC-8 (标准 0x07)", value: crc.crc8Std },
    { label: "CRC-8/MAXIM (1-Wire)", value: crc.crc8Maxim },
    { label: "XOR 异或校验 (8-bit)", value: crc.xor8 },
    { label: "Checksum 累加和 (8-bit)", value: crc.sum8 },
  ];
}

watch([hashInput, hashInputMode, hashUppercase, hmacSecret], () => {
  void recomputeHashes();
}, { immediate: true });

// ==================== 3. AES ====================
const aesForm = reactive({
  mode: "AES-GCM" as AesMode,
  cipherEncoding: "base64" as CipherEncoding,
  keyFormat: "hex" as KeyInputFormat,
  key: "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",
  ivFormat: "hex" as KeyInputFormat,
  iv: "0102030405060708090a0b0c",
  aad: "",
  plaintext: "Space Station AES-256-GCM 测试数据",
  ciphertext: "",
});
const aesError = ref("");

function genRandomAesKey(bytesLen: number) {
  aesForm.keyFormat = "hex";
  aesForm.key = randomBytesHex(bytesLen);
}

function genRandomAesIv() {
  aesForm.ivFormat = "hex";
  aesForm.iv = randomBytesHex(aesForm.mode === "AES-GCM" ? 12 : 16);
}

async function runAesEncrypt() {
  aesError.value = "";
  try {
    aesForm.ciphertext = await aesEncrypt({
      mode: aesForm.mode,
      plaintext: aesForm.plaintext,
      keyBytes: decodeKeyMaterial(aesForm.key, aesForm.keyFormat),
      ivBytes: decodeKeyMaterial(aesForm.iv, aesForm.ivFormat),
      aadText: aesForm.aad || undefined,
      outputEncoding: aesForm.cipherEncoding,
    });
  } catch (e) {
    aesError.value = e instanceof Error ? e.message : "加密失败";
  }
}

async function runAesDecrypt() {
  aesError.value = "";
  try {
    aesForm.plaintext = await aesDecrypt({
      mode: aesForm.mode,
      ciphertext: aesForm.ciphertext,
      inputEncoding: aesForm.cipherEncoding,
      keyBytes: decodeKeyMaterial(aesForm.key, aesForm.keyFormat),
      ivBytes: decodeKeyMaterial(aesForm.iv, aesForm.ivFormat),
      aadText: aesForm.aad || undefined,
    });
  } catch (e) {
    aesError.value = e instanceof Error ? e.message : "解密失败";
  }
}

// ==================== 4. JWT ====================
const jwtInput = ref("");
const jwtHeaderEdit = ref('{\n  "alg": "HS256",\n  "typ": "JWT"\n}');
const jwtPayloadEdit = ref('{\n  "sub": "1001",\n  "name": "Mark",\n  "role": "admin"\n}');
const jwtSecret = ref("space-station-secret");
const jwtSignAlg = ref<"HS256" | "HS384" | "HS512">("HS256");
const jwtError = ref("");
const decodedJwt = ref<DecodedJwt | null>(null);
const jwtVerifyStatus = ref<{ text: string; className: string } | null>(null);
let jwtSeq = 0;

async function fillSampleJwt() {
  const nowSec = Math.floor(Date.now() / 1000);
  const token = await signJwtHmac(
    { typ: "JWT" },
    { sub: "user_42", name: "Space Station", iat: nowSec, exp: nowSec + 3600 },
    jwtSecret.value || "space-station-secret",
    "HS256",
  );
  jwtInput.value = token;
}

async function updateJwtInspection() {
  const seq = ++jwtSeq;
  jwtError.value = "";
  jwtVerifyStatus.value = null;
  if (!jwtInput.value.trim()) {
    decodedJwt.value = null;
    return;
  }
  try {
    const dec = decodeJwt(jwtInput.value);
    decodedJwt.value = dec;
    jwtHeaderEdit.value = JSON.stringify(dec.header, null, 2);
    jwtPayloadEdit.value = JSON.stringify(dec.payload, null, 2);
    if (dec.alg === "HS256" || dec.alg === "HS384" || dec.alg === "HS512") {
      jwtSignAlg.value = dec.alg;
    }
    if (jwtSecret.value) {
      const res = await verifyJwtHmac(jwtInput.value, jwtSecret.value);
      if (seq !== jwtSeq) return;
      if (!res.supported) {
        jwtVerifyStatus.value = { text: `算法 ${res.alg} 仅支持解析（非 HMAC）`, className: "cl-tag--gray" };
      } else if (res.valid) {
        jwtVerifyStatus.value = { text: `✓ ${res.alg} 签名验证通过`, className: "cl-tag--green" };
      } else {
        jwtVerifyStatus.value = { text: `✕ ${res.alg} 签名不匹配`, className: "cl-tag--red" };
      }
    }
  } catch (e) {
    if (seq !== jwtSeq) return;
    decodedJwt.value = null;
    jwtError.value = e instanceof Error ? e.message : "JWT 解析失败";
  }
}

async function resignJwt() {
  jwtError.value = "";
  try {
    const h = JSON.parse(jwtHeaderEdit.value);
    const p = JSON.parse(jwtPayloadEdit.value);
    if (!jwtSecret.value) throw new Error("请输入签名 Secret 密钥");
    jwtInput.value = await signJwtHmac(h, p, jwtSecret.value, jwtSignAlg.value);
    message.success("已重新签发 JWT");
  } catch (e) {
    jwtError.value = e instanceof Error ? e.message : "签发失败（请检查 JSON 格式）";
  }
}

watch([jwtInput, jwtSecret], () => {
  void updateJwtInspection();
});

// ==================== 5. TIME & CRON ====================
const liveNowMs = ref(Date.now());
const clockPaused = ref(false);
let clockTimer: number | undefined;
const timeInput = ref(String(Math.floor(Date.now() / 1000)));
const cronExpr = ref("*/15 * * * *");

const parsedTimeResult = computed(() => {
  const raw = timeInput.value.trim();
  if (!raw) return null;
  let ms: number;
  if (/^-?\d+$/.test(raw)) {
    const n = Number(raw);
    ms = Math.abs(n) < 1e11 ? n * 1000 : n;
  } else {
    ms = Date.parse(raw);
  }
  if (!Number.isFinite(ms)) return null;
  const d = new Date(ms);
  return [
    { label: "本地时间", value: formatDateTime(ms) + " " + formatWeekday(d) },
    { label: "UTC ISO-8601", value: d.toISOString() },
    { label: "Unix 秒 (10位)", value: String(Math.floor(ms / 1000)) },
    { label: "Unix 毫秒 (13位)", value: String(Math.trunc(ms)) },
  ];
});

const cronEval = ref<ReturnType<typeof evaluateCron> | null>(null);
const cronError = ref("");

watch(
  cronExpr,
  (expr) => {
    cronError.value = "";
    try {
      cronEval.value = evaluateCron(expr, 10, new Date());
    } catch (e) {
      cronEval.value = null;
      cronError.value = e instanceof Error ? e.message : "Cron 解析失败";
    }
  },
  { immediate: true },
);

function formatDateTime(ms: number): string {
  const d = new Date(ms);
  const pad = (n: number) => String(n).padStart(2, "0");
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}

function formatWeekday(d: Date): string {
  return ["周日", "周一", "周二", "周三", "周四", "周五", "周六"][d.getDay()];
}

// ==================== 6. EMBEDDED / BITWISE / IEEE-754 ====================
const regUint32 = ref<number>(0x1234abcd >>> 0);
const regInt32 = computed(() => regUint32.value | 0);
const regHexText = computed(() => "0x" + regUint32.value.toString(16).padStart(8, "0").toUpperCase());
const regHexDraft = ref<string | null>(null);
const regUintDraft = ref<string | null>(null);
const regIntDraft = ref<string | null>(null);
const regHexDisplay = computed(() => regHexDraft.value ?? regHexText.value);
const regUintDisplay = computed(() => regUintDraft.value ?? String(regUint32.value));
const regIntDisplay = computed(() => regIntDraft.value ?? String(regInt32.value));

function clearRegDrafts() {
  regHexDraft.value = null;
  regUintDraft.value = null;
  regIntDraft.value = null;
}

function setRegValue(v: number) {
  clearRegDrafts();
  regUint32.value = v >>> 0;
}

function isBitSet(bit: number): boolean {
  return ((regUint32.value >>> bit) & 1) === 1;
}

function toggleBit(bit: number) {
  clearRegDrafts();
  regUint32.value = (regUint32.value ^ (1 << bit)) >>> 0;
}

function bswapReg32() {
  clearRegDrafts();
  const v = regUint32.value;
  regUint32.value = (((v & 0xff) << 24) | ((v & 0xff00) << 8) | ((v >>> 8) & 0xff00) | ((v >>> 24) & 0xff)) >>> 0;
}

function onRegHexInput(val: string) {
  regHexDraft.value = val;
  regUintDraft.value = null;
  regIntDraft.value = null;
  const cleaned = val.trim().replace(/^0x/i, "").replace(/[\s_]+/g, "");
  if (!cleaned) {
    regUint32.value = 0;
    return;
  }
  if (/^[0-9a-fA-F]{1,8}$/.test(cleaned)) {
    regUint32.value = parseInt(cleaned, 16) >>> 0;
  }
}

function onRegUintInput(val: string) {
  regUintDraft.value = val;
  regHexDraft.value = null;
  regIntDraft.value = null;
  const cleaned = val.trim();
  if (!cleaned) {
    regUint32.value = 0;
    return;
  }
  if (/^\d+$/.test(cleaned)) {
    const n = Number(cleaned);
    if (n >= 0 && n <= 0xffffffff) regUint32.value = n >>> 0;
  }
}

function onRegIntInput(val: string) {
  regIntDraft.value = val;
  regHexDraft.value = null;
  regUintDraft.value = null;
  const cleaned = val.trim();
  if (!cleaned || cleaned === "-") return;
  if (/^-?\d+$/.test(cleaned)) {
    const n = Number(cleaned);
    if (n >= -2147483648 && n <= 2147483647) regUint32.value = n >>> 0;
  }
}

const cBitmaskExpression = computed(() => {
  const bits: string[] = [];
  for (let b = 31; b >= 0; b--) {
    if (isBitSet(b)) bits.push(`(1U << ${b})`);
  }
  return bits.length ? bits.join(" | ") : "0U";
});

const float32Input = ref("100.0");
const float32HexInput = ref("00 00 C8 42");
const float32HexOrder = ref<ByteOrder4>("DCBA");
const float32Error = ref("");

const float32Info = computed(() => {
  const num = Number(float32Input.value.trim());
  if (float32Input.value.trim() === "" || Number.isNaN(num)) return null;
  return encodeFloat32(num);
});

const float64Info = computed(() => {
  const num = Number(float32Input.value.trim());
  return encodeFloat64Hex(Number.isFinite(num) ? num : 0);
});

function applyHexToFloat32() {
  float32Error.value = "";
  try {
    const dec = decodeFloat32FromHex(float32HexInput.value, float32HexOrder.value);
    float32Input.value = String(dec.value);
  } catch (e) {
    float32Error.value = e instanceof Error ? e.message : "解析 Float32 Hex 失败";
  }
}

// ==================== 7. IP / CIDR ====================
const cidrInput = ref("192.168.10.25/24");
const splitTargetPrefix = ref(26);

const cidrState = computed(() => {
  try {
    return { info: calculateCidr(cidrInput.value), error: "" };
  } catch (e) {
    return { info: null, error: e instanceof Error ? e.message : "CIDR 格式无效" };
  }
});

const cidrInfo = computed(() => cidrState.value.info);
const cidrError = computed(() => cidrState.value.error);

const splitPrefixOptions = computed(() => {
  const base = cidrInfo.value?.prefix ?? 24;
  const opts: Array<{ label: string; value: number }> = [];
  for (let p = base + 1; p <= Math.min(32, base + 8); p++) {
    const cnt = Math.pow(2, p - base);
    opts.push({ label: `/${p} (${cnt} 个子网)`, value: p });
  }
  return opts;
});

watch(cidrInfo, (info) => {
  if (info && splitTargetPrefix.value <= info.prefix) {
    splitTargetPrefix.value = Math.min(32, info.prefix + 2);
  }
});

const subnetSplits = computed(() => {
  if (!cidrInfo.value || splitTargetPrefix.value <= cidrInfo.value.prefix) return [];
  return splitSubnet(cidrInput.value, splitTargetPrefix.value, 64);
});

function setCidrPrefix(prefix: number) {
  const ip = cidrInput.value.split("/")[0]?.trim() || "192.168.10.25";
  cidrInput.value = `${ip}/${prefix}`;
}

function handleMobileChange(e: MediaQueryListEvent) {
  isMobile.value = e.matches;
  if (!e.matches) showSidebar.value = false;
}

onMounted(() => {
  mobileMql = window.matchMedia("(max-width: 900px)");
  isMobile.value = mobileMql.matches;
  mobileMql.addEventListener("change", handleMobileChange);
  runCodecEncode();
  void fillSampleJwt();
  clockTimer = window.setInterval(() => {
    if (!clockPaused.value) liveNowMs.value = Date.now();
  }, 1000);
});

onBeforeUnmount(() => {
  mobileMql?.removeEventListener("change", handleMobileChange);
  if (clockTimer !== undefined) window.clearInterval(clockTimer);
});
</script>

<style scoped>
.cl-workspace {
  position: relative;
  display: flex;
  width: 100%;
  height: 100dvh;
  padding-top: env(safe-area-inset-top, 0px);
  background: #ffffff;
  color: #172632;
  overflow: hidden;
  box-sizing: border-box;
}

.cl-backdrop {
  position: fixed;
  inset: 0;
  z-index: 40;
  background: rgba(15, 23, 42, 0.36);
}

.cl-sidebar {
  width: 248px;
  flex: 0 0 248px;
  display: flex;
  flex-direction: column;
  background: #ffffff;
  border-right: 1px solid #e2e8f0;
  z-index: 50;
}

.cl-workspace.is-mobile .cl-sidebar {
  position: fixed;
  top: 0;
  bottom: 0;
  left: 0;
  padding-top: env(safe-area-inset-top, 0px);
  padding-bottom: env(safe-area-inset-bottom, 0px);
  transform: translateX(-100%);
  transition: transform 180ms ease;
}

.cl-workspace.is-mobile .cl-sidebar.is-open {
  transform: translateX(0);
}

.cl-sidebar-top {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 12px 12px 10px;
  border-bottom: 1px solid #eef2f6;
}

.cl-home-link {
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

.cl-home-link:hover {
  background: #f1f5f9;
}

.cl-local-pill {
  padding: 2px 7px;
  border-radius: 999px;
  background: rgba(22, 163, 74, 0.12);
  color: #15803d;
  font-size: 11px;
  font-weight: 700;
}

.cl-sidebar-heading {
  padding: 12px 14px 6px;
  font-size: 11.5px;
  font-weight: 700;
  color: #64748b;
  letter-spacing: 0.03em;
}

.cl-nav {
  flex: 1;
  overflow-y: auto;
  padding: 4px 8px 16px;
  display: grid;
  align-content: start;
  gap: 4px;
}

.cl-nav-item {
  width: 100%;
  display: flex;
  align-items: center;
  gap: 10px;
  padding: 9px 10px;
  border: 1px solid transparent;
  border-radius: 9px;
  background: transparent;
  text-align: left;
  cursor: pointer;
  transition: 120ms ease;
}

.cl-nav-item:hover {
  background: #f8fafc;
}

.cl-nav-item.is-active {
  background: #eff6ff;
  border-color: rgba(37, 99, 235, 0.28);
}

.cl-nav-badge {
  width: 38px;
  height: 28px;
  display: inline-grid;
  place-items: center;
  flex: 0 0 auto;
  border-radius: 7px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 10.5px;
  font-weight: 800;
}

.cl-nav-text {
  min-width: 0;
  display: grid;
  gap: 1px;
}

.cl-nav-text strong {
  font-size: 13px;
  color: #1e293b;
}

.cl-nav-text small {
  font-size: 11px;
  color: #64748b;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.cl-main {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
  background: #f1f5f9;
}

.cl-topbar {
  padding: 11px 18px;
  background: #ffffff;
  border-bottom: 1px solid #e2e8f0;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.cl-topbar-left {
  display: flex;
  align-items: center;
  gap: 10px;
  min-width: 0;
  flex: 1;
}

.cl-topbar-title {
  min-width: 0;
}

.cl-topbar h2 {
  margin: 0;
  font-size: 16px;
  color: #0f172a;
}

.cl-topbar small {
  display: block;
  margin-top: 2px;
  font-size: 12px;
  color: #64748b;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.cl-menu-btn,
.cl-top-home-btn {
  width: 34px;
  height: 34px;
  display: inline-grid;
  place-items: center;
  flex: 0 0 auto;
  border: 1px solid #dbe4ee;
  border-radius: 7px;
  background: #f8fafc;
  color: #334155;
  text-decoration: none;
  cursor: pointer;
}

.cl-menu-btn:hover,
.cl-top-home-btn:hover {
  border-color: rgba(37, 99, 235, 0.35);
  color: #1d4ed8;
  background: #eff6ff;
}

.cl-scroll {
  flex: 1;
  overflow-y: auto;
  -webkit-overflow-scrolling: touch;
  padding: 16px 18px calc(28px + env(safe-area-inset-bottom, 0px));
}

.cl-container {
  max-width: 1060px;
  margin: 0 auto;
  display: grid;
  gap: 14px;
}

.cl-card {
  padding: 15px 17px;
  border-radius: 12px;
  border: 1px solid #e2e8f0;
  background: #ffffff;
  display: grid;
  gap: 12px;
}

.cl-section-title {
  font-size: 13.5px;
  font-weight: 700;
  color: #1e293b;
}

.cl-codec-modes,
.cl-codec-opts,
.cl-inline-group,
.cl-action-bar,
.cl-cron-presets,
.cl-jwt-status-row {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.cl-row-between {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.cl-pill-btn {
  padding: 5px 12px;
  border: 1px solid #d5dfe8;
  border-radius: 999px;
  background: #f8fafc;
  color: #334155;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
  transition: 130ms ease;
}

.cl-pill-btn:hover {
  border-color: #3b82f6;
  color: #1d4ed8;
}

.cl-pill-btn.is-active {
  border-color: var(--ss-primary, #2563eb);
  background: var(--ss-primary, #2563eb);
  color: #ffffff;
}

.cl-check-opt {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  font-size: 12.5px;
  color: #475569;
  cursor: pointer;
}

.cl-byte-badge {
  padding: 2px 8px;
  border-radius: 999px;
  background: #eff6ff;
  color: #1d4ed8;
  font-size: 11.5px;
  font-weight: 600;
}

.cl-dual-grid,
.cl-two-col,
.cl-grid-2 {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 12px;
}

.cl-grid-3 {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 12px;
}

.cl-grid-4 {
  display: grid;
  grid-template-columns: repeat(4, minmax(0, 1fr));
  gap: 10px;
}

.cl-pane,
.cl-field {
  display: grid;
  gap: 6px;
  min-width: 0;
}

.cl-field label,
.cl-field-label {
  font-size: 12px;
  font-weight: 600;
  color: #475569;
}

.cl-pane-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  font-size: 12.5px;
  font-weight: 600;
  color: #334155;
}

.cl-pane-actions {
  display: inline-flex;
  gap: 10px;
}

.cl-link-btn {
  padding: 0;
  border: 0;
  background: transparent;
  color: #2563eb;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.cl-link-btn:hover {
  text-decoration: underline;
}

.cl-textarea {
  width: 100%;
  padding: 10px 12px;
  border: 1px solid #d5dfe8;
  border-radius: 9px;
  background: #fbfdff;
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  font-size: 12.5px;
  line-height: 1.55;
  resize: vertical;
  outline: none;
}

.cl-textarea:focus {
  border-color: #2563eb;
  background: #ffffff;
  box-shadow: 0 0 0 2px rgba(37, 99, 235, 0.12);
}

.cl-textarea--out {
  background: #f6f9fc;
}

.cl-error-box {
  padding: 8px 12px;
  border-radius: 8px;
  background: rgba(239, 68, 68, 0.09);
  color: #b91c1c;
  font-size: 12.5px;
  font-weight: 600;
}

.cl-hmac-row,
.cl-time-convert-row,
.cl-cidr-input-row {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}

.cl-hmac-row > :last-child,
.cl-time-convert-row > :first-child,
.cl-cidr-input-row > :first-child {
  flex: 1;
  min-width: 200px;
}

.cl-result-list {
  display: grid;
  gap: 7px;
}

.cl-result-row {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: 7px 10px;
  border-radius: 8px;
  background: #f8fafc;
  border: 1px solid #eef2f6;
}

.cl-result-label {
  min-width: 148px;
  font-size: 12px;
  font-weight: 600;
  color: #475569;
  flex: 0 0 auto;
}

.cl-result-val {
  flex: 1;
  min-width: 0;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12.5px;
  color: #0f172a;
  word-break: break-all;
}

.cl-copy-mini {
  width: 26px;
  height: 26px;
  display: inline-grid;
  place-items: center;
  border: 0;
  border-radius: 6px;
  background: transparent;
  color: #64748b;
  cursor: pointer;
  flex: 0 0 auto;
}

.cl-copy-mini:hover {
  background: #e2e8f0;
  color: #0f172a;
}

.cl-input-with-fmt {
  display: flex;
  align-items: center;
  gap: 6px;
}

.cl-fmt-sel {
  width: 116px;
  flex: 0 0 auto;
}

.cl-jwt-sign-row {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.cl-jwt-sign-row > :nth-child(2) {
  flex: 1;
  min-width: 180px;
}

.cl-tag {
  padding: 2px 9px;
  border-radius: 999px;
  font-size: 11.5px;
  font-weight: 700;
}

.cl-tag--blue { background: rgba(37, 99, 235, 0.12); color: #1d4ed8; }
.cl-tag--green { background: rgba(22, 163, 74, 0.13); color: #15803d; }
.cl-tag--red { background: rgba(220, 38, 38, 0.13); color: #b91c1c; }
.cl-tag--gray { background: rgba(100, 116, 139, 0.14); color: #475569; }

.cl-live-clock {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}

.cl-clock-item {
  flex: 1;
  min-width: 160px;
  padding: 9px 12px;
  border-radius: 9px;
  background: #f6f9fc;
  border: 1px solid #e2e8f0;
  cursor: pointer;
}

.cl-clock-item:hover {
  border-color: #3b82f6;
}

.cl-clock-item span {
  display: block;
  font-size: 11px;
  color: #64748b;
}

.cl-clock-item strong {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 14px;
  color: #0f172a;
}

.cl-preset-chip {
  padding: 3px 9px;
  border: 1px solid #d5dfe8;
  border-radius: 999px;
  background: #f8fafc;
  color: #334155;
  font-size: 11.5px;
  cursor: pointer;
}

.cl-preset-chip:hover {
  border-color: #2563eb;
  color: #1d4ed8;
}

.cl-cron-summary {
  padding: 8px 12px;
  border-radius: 8px;
  background: #eff6ff;
  color: #1e3a8a;
  font-size: 13px;
}

.cl-cron-runs {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 6px;
}

.cl-cron-run-row {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 6px 10px;
  border-radius: 7px;
  background: #f8fafc;
  font-size: 12.5px;
}

.cl-cron-idx {
  font-weight: 700;
  color: #64748b;
  width: 24px;
}

.cl-cron-run-row small {
  margin-left: auto;
  color: #64748b;
}

/* 32-bit Register Bit Grid */
.cl-bit-bytes {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 10px;
}

.cl-byte-group {
  padding: 9px 10px;
  border-radius: 9px;
  border: 1px solid #e2e8f0;
  background: #f8fafc;
  display: grid;
  gap: 6px;
}

.cl-byte-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  font-size: 11.5px;
  color: #64748b;
}

.cl-byte-header code {
  font-weight: 700;
  color: #1d4ed8;
}

.cl-byte-bits {
  display: grid;
  grid-template-columns: repeat(8, minmax(0, 1fr));
  gap: 4px;
}

.cl-bit-cell {
  display: grid;
  justify-items: center;
  padding: 4px 0;
  border: 1px solid #d5dfe8;
  border-radius: 6px;
  background: #ffffff;
  color: #64748b;
  cursor: pointer;
  transition: 100ms ease;
}

.cl-bit-cell small {
  font-size: 9.5px;
  opacity: 0.72;
}

.cl-bit-cell strong {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 13px;
}

.cl-bit-cell.is-one {
  border-color: #2563eb;
  background: #2563eb;
  color: #ffffff;
}

.cl-bitmask-line {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
  padding: 7px 10px;
  border-radius: 8px;
  background: #f6f9fc;
  font-size: 12px;
  color: #475569;
}

.cl-bitmask-line code {
  flex: 1;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  color: #0f172a;
  word-break: break-all;
}

/* IEEE-754 color segments */
.cl-ieee-bits {
  display: flex;
  gap: 8px;
  flex-wrap: wrap;
}

.cl-ieee-seg {
  padding: 7px 10px;
  border-radius: 8px;
  display: grid;
  gap: 2px;
}

.cl-ieee-seg small {
  font-size: 11px;
  font-weight: 600;
}

.cl-ieee-seg code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 13px;
  font-weight: 700;
  letter-spacing: 0.04em;
}

.cl-ieee-seg.is-sign { background: rgba(220, 38, 38, 0.1); color: #b91c1c; }
.cl-ieee-seg.is-exp { background: rgba(217, 119, 6, 0.12); color: #b45309; }
.cl-ieee-seg.is-man { background: rgba(37, 99, 235, 0.1); color: #1d4ed8; flex: 1; }

/* KV Grid & Tables */
.cl-kv-grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 8px;
}

.cl-kv-grid > div {
  display: grid;
  gap: 2px;
  padding: 8px 10px;
  border-radius: 8px;
  background: #f8fafc;
  border: 1px solid #eef2f6;
}

.cl-kv-grid span {
  font-size: 11.5px;
  color: #64748b;
}

.cl-kv-grid code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12.5px;
  font-weight: 600;
  color: #0f172a;
  word-break: break-all;
}

.cl-table-scroll {
  width: 100%;
  overflow-x: auto;
  -webkit-overflow-scrolling: touch;
}

.cl-table {
  width: 100%;
  min-width: 480px;
  border-collapse: collapse;
  font-size: 12.5px;
}

.cl-table th,
.cl-table td {
  padding: 7px 8px;
  border-bottom: 1px solid #eef2f6;
  text-align: left;
  word-break: break-all;
}

.cl-table th {
  font-size: 11.5px;
  color: #64748b;
  background: #f8fafc;
}

.cl-td-act {
  width: 56px;
  text-align: right !important;
}

@media (max-width: 900px) {
  .cl-topbar {
    padding: 9px 12px;
  }

  .cl-scroll {
    padding: 12px 12px calc(24px + env(safe-area-inset-bottom, 0px));
  }

  .cl-dual-grid,
  .cl-two-col,
  .cl-grid-2,
  .cl-grid-3,
  .cl-grid-4,
  .cl-bit-bytes,
  .cl-kv-grid,
  .cl-cron-runs {
    grid-template-columns: 1fr;
  }

  .cl-result-label {
    min-width: 100px;
  }
}

@media (max-width: 640px) {
  .cl-menu-btn,
  .cl-top-home-btn {
    width: 36px;
    height: 36px;
  }

  .cl-pill-btn {
    min-height: 36px;
    padding: 6px 13px;
  }

  .cl-preset-chip {
    min-height: 34px;
    padding: 5px 11px;
  }

  .cl-link-btn {
    min-height: 32px;
    padding: 0 4px;
  }

  .cl-copy-mini {
    width: 34px;
    height: 34px;
  }

  .cl-bit-cell {
    min-height: 38px;
  }

  .cl-result-row {
    flex-wrap: wrap;
    align-items: flex-start;
    gap: 4px 8px;
  }

  .cl-result-label {
    width: 100%;
    min-width: 0;
  }

  .cl-result-val {
    flex: 1 1 calc(100% - 44px);
  }
}
</style>
