<template>
  <div class="cert-shell">
    <div class="cert-tabs-bar" role="tablist" aria-label="证书功能">
      <button
        v-for="tab in tabs"
        :key="tab.key"
        type="button"
        role="tab"
        :aria-selected="activeTab === tab.key"
        class="cert-tab-btn"
        :class="{ active: activeTab === tab.key }"
        @click="activeTab = tab.key"
      >
        {{ tab.label }}
      </button>
    </div>

    <!-- TAB 1: GENERATE -->
    <div v-show="activeTab === 'generate'" class="cert-split">
      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>一键场景预设</h3>
            <p>按常见用途自动填充算法、扩展用途与有效期</p>
          </div>
        </div>

        <div class="preset-row">
          <button
            v-for="preset in generatePresets"
            :key="preset.key"
            type="button"
            class="preset-pill"
            :class="{ active: activeGeneratePreset === preset.key }"
            @click="applyGeneratePreset(preset.key)"
          >
            <strong>{{ preset.label }}</strong>
            <small>{{ preset.desc }}</small>
          </button>
        </div>

        <div class="form-grid two-col">
          <label class="field">
            <span>通用名称 CN</span>
            <n-input v-model:value="generateForm.subject.commonName" placeholder="example.com" />
          </label>
          <label class="field">
            <div class="field-head">
              <span>有效天数</span>
              <div class="mini-pills">
                <button type="button" :class="{ active: generateForm.validDays === 90 }" @click="generateForm.validDays = 90">90天</button>
                <button type="button" :class="{ active: generateForm.validDays === 365 }" @click="generateForm.validDays = 365">1年</button>
                <button type="button" :class="{ active: generateForm.validDays === 825 }" @click="generateForm.validDays = 825">825天</button>
                <button type="button" :class="{ active: generateForm.validDays === 3650 }" @click="generateForm.validDays = 3650">10年</button>
              </div>
            </div>
            <n-input-number v-model:value="generateForm.validDays" :min="1" :max="generateForm.isCa ? 36500 : 3650" />
          </label>
        </div>

        <div class="form-grid two-col">
          <label class="field">
            <span>密钥算法</span>
            <n-select v-model:value="generateForm.keyAlgorithm" :options="keyAlgorithmOptions" />
          </label>
          <label v-if="generateForm.keyAlgorithm === 'rsa'" class="field">
            <span>RSA 位数</span>
            <n-select v-model:value="generateForm.keyBits" :options="rsaBitsOptions" />
          </label>
          <label v-else-if="generateForm.keyAlgorithm === 'ec'" class="field">
            <span>EC 曲线</span>
            <n-select v-model:value="generateForm.ecCurve" :options="curveOptions" />
          </label>
          <div v-else class="field">
            <span>参数</span>
            <div class="static-field">Ed25519（固定 256-bit，现代高性能）</div>
          </div>
        </div>

        <div v-if="!generateForm.isCa" class="form-grid two-col">
          <label class="field">
            <span>SAN 域名（每行一个）</span>
            <n-input v-model:value="generateSan.dns" type="textarea" :autosize="{ minRows: 3, maxRows: 6 }" placeholder="example.com&#10;*.example.com" />
          </label>
          <label class="field">
            <span>SAN IP（每行一个）</span>
            <n-input v-model:value="generateSan.ips" type="textarea" :autosize="{ minRows: 3, maxRows: 6 }" placeholder="127.0.0.1&#10;192.168.1.10" />
          </label>
        </div>

        <div class="collapse-box">
          <button type="button" class="collapse-trigger" @click="showGenerateAdvanced = !showGenerateAdvanced">
            <span>高级选项（主题 O/OU/国家、CA 标志、Key Usage、序列号）</span>
            <small>{{ generateForm.isCa ? "CA 证书" : "叶子证书" }}</small>
            <n-icon size="15" :class="{ rotated: showGenerateAdvanced }"><ChevronDownOutline /></n-icon>
          </button>

          <div v-if="showGenerateAdvanced" class="collapse-body">
            <div class="form-grid three-col">
              <label class="field"><span>组织 O</span><n-input v-model:value="generateForm.subject.organization" size="small" placeholder="Space Station" /></label>
              <label class="field"><span>组织单元 OU</span><n-input v-model:value="generateForm.subject.organizationalUnit" size="small" placeholder="Platform" /></label>
              <label class="field"><span>国家 C</span><n-input v-model:value="generateForm.subject.country" size="small" maxlength="2" placeholder="CN" /></label>
              <label class="field"><span>省/州 ST</span><n-input v-model:value="generateForm.subject.state" size="small" placeholder="Shanghai" /></label>
              <label class="field"><span>城市 L</span><n-input v-model:value="generateForm.subject.locality" size="small" placeholder="Shanghai" /></label>
              <label class="field"><span>序列号（留空随机）</span><n-input v-model:value="generateForm.serialNumber" size="small" placeholder="十进制正整数" /></label>
            </div>

            <div class="switch-bar">
              <label class="inline-switch">
                <n-switch v-model:value="generateForm.isCa" size="small" />
                <span>生成 CA 证书（CA:TRUE）</span>
              </label>
            </div>

            <div class="form-grid two-col">
              <label class="field"><span>SAN Email</span><n-input v-model:value="generateSan.emails" size="small" type="textarea" :autosize="{ minRows: 2 }" placeholder="admin@example.com" /></label>
              <label class="field"><span>SAN URI</span><n-input v-model:value="generateSan.uris" size="small" type="textarea" :autosize="{ minRows: 2 }" placeholder="spiffe://example/service" /></label>
              <label class="field"><span>Key Usage</span><n-select v-model:value="generateForm.keyUsage" size="small" multiple :options="keyUsageOptions" /></label>
              <label class="field"><span>Extended Key Usage</span><n-select v-model:value="generateForm.extendedKeyUsage" size="small" multiple :options="extendedKeyUsageOptions" :disabled="generateForm.isCa" /></label>
            </div>
          </div>
        </div>

        <div class="action-bar">
          <n-button type="primary" size="large" :loading="generating" @click="generate">生成一整套</n-button>
          <n-button quaternary @click="clearGenerateResult">清空结果</n-button>
        </div>

        <n-alert v-if="generateMessage" :type="generateMessage.type" :show-icon="false">
          {{ generateMessage.text }}
        </n-alert>
      </section>

      <!-- Generate Result Panel -->
      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>生成结果</h3>
            <p v-if="generateResult?.summary">
              {{ generateResult.summary.publicKeyAlgorithm }} {{ generateResult.summary.publicKeyBits ? `${generateResult.summary.publicKeyBits}b` : "" }}
              · {{ generateResult.summary.isCa ? "CA" : "叶子证书" }}
              <template v-if="generateResult.summary.daysRemaining !== undefined"> · 有效 {{ generateResult.summary.daysRemaining }} 天</template>
            </p>
            <p v-else>点击左侧「生成一整套」后，可一键复制、下载或直接流转到签发 / P12</p>
          </div>
          <div v-if="generateOutputItems.length" class="head-actions">
            <n-button v-if="canUseGeneratedAsCa" size="small" secondary type="primary" @click="useGeneratedAsCa">用作 CA 签发</n-button>
            <n-button v-else size="small" secondary @click="useGeneratedCsr">去 CA 签名</n-button>
            <n-button size="small" secondary @click="useGeneratedForP12">合成 P12</n-button>
            <n-button size="small" tertiary @click="useGeneratedCertificateForParse">解析详情</n-button>
            <n-button size="small" type="primary" @click="downloadGeneratedBundleZip">打包 ZIP</n-button>
          </div>
        </div>

        <template v-if="generateOutputItems.length">
          <div class="pem-tabs">
            <button
              v-for="item in generateOutputItems"
              :key="item.key"
              type="button"
              :class="{ active: activeGenerateOutputKey === item.key }"
              @click="activeGenerateOutputKey = item.key"
            >
              {{ item.title }}
            </button>
          </div>

          <div v-if="activeGenerateOutput" class="pem-viewer">
            <div class="pem-viewer-bar">
              <code>{{ activeGenerateOutput.filename }}</code>
              <div class="pem-viewer-actions">
                <button type="button" class="pem-dark-btn" @click="copyPem(activeGenerateOutput.value)">复制</button>
                <button type="button" class="pem-dark-btn" @click="downloadPem(activeGenerateOutput)">下载</button>
              </div>
            </div>
            <pre class="pem-code">{{ activeGenerateOutput.value }}</pre>
          </div>
        </template>
        <div v-else class="empty-stage">
          <strong>结果会显示在这里</strong>
          <small>包含证书 PEM、私钥 PEM、CSR PEM 与公钥 PEM</small>
        </div>
      </section>
    </div>

    <!-- TAB 2: CA SIGN -->
    <div v-show="activeTab === 'sign'" class="cert-split">
      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>CA 签发配置</h3>
            <p>支持直接拖拽 .crt / .key / .csr 文件到对应输入框</p>
          </div>
          <div class="head-actions">
            <n-button size="tiny" secondary :disabled="!canUseGeneratedAsCa" @click="useGeneratedAsCa">填入生成的 CA</n-button>
            <n-button size="tiny" secondary :disabled="!generateResult" @click="useGeneratedCsr">填入生成的 CSR</n-button>
          </div>
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'sign-ca-cert' }" @dragover.prevent="dragOverKey = 'sign-ca-cert'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (signForm.caCertificatePem = t))">
          <div class="field-head">
            <span>CA 证书 PEM</span>
            <button type="button" class="mini-btn" @click="caCertFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="signForm.caCertificatePem" class="pem-input" type="textarea" :autosize="{ minRows: 4, maxRows: 8 }" placeholder="粘贴或拖入 CA 证书 (.crt/.pem)" />
          <input ref="caCertFileInput" class="hidden-file-input" type="file" accept=".pem,.crt,.cer,.txt" @change="importPemFile($event, 'caCertificatePem')" />
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'sign-ca-key' }" @dragover.prevent="dragOverKey = 'sign-ca-key'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (signForm.caPrivateKeyPem = t))">
          <div class="field-head">
            <span>CA 私钥 PEM</span>
            <button type="button" class="mini-btn" @click="caKeyFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="signForm.caPrivateKeyPem" class="pem-input" type="textarea" :autosize="{ minRows: 4, maxRows: 8 }" placeholder="粘贴或拖入与 CA 证书匹配的私钥 (.key/.pem)" />
          <input ref="caKeyFileInput" class="hidden-file-input" type="file" accept=".pem,.key,.txt" @change="importPemFile($event, 'caPrivateKeyPem')" />
          <n-input v-model:value="signForm.caPrivateKeyPassword" size="small" type="password" show-password-on="click" placeholder="CA 私钥密码（无加密可留空）" />
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'sign-csr' }" @dragover.prevent="dragOverKey = 'sign-csr'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (signForm.csrPem = t))">
          <div class="field-head">
            <span>待签名 CSR PEM</span>
            <div class="head-actions">
              <button type="button" class="mini-btn" :disabled="!signForm.csrPem || parsingCsr" @click="parseCurrentCsr(true)">识别 CSR</button>
              <button type="button" class="mini-btn" @click="csrFileInput?.click()">导入文件</button>
            </div>
          </div>
          <n-input v-model:value="signForm.csrPem" class="pem-input" type="textarea" :autosize="{ minRows: 4, maxRows: 8 }" placeholder="粘贴或拖入 CSR (.csr/.pem)，将自动识别 SAN 与用途" />
          <input ref="csrFileInput" class="hidden-file-input" type="file" accept=".csr,.pem,.txt" @change="importPemFile($event, 'csrPem')" />
        </div>

        <div class="form-grid two-col">
          <label class="field">
            <span>有效天数</span>
            <n-input-number v-model:value="signForm.validDays" :min="1" :max="signForm.isCa ? 36500 : 3650" />
          </label>
          <label class="field">
            <span>签发类型</span>
            <div class="switch-bar">
              <label class="inline-switch">
                <n-switch v-model:value="signForm.isCa" size="small" />
                <span>{{ signForm.isCa ? "二级中间 CA" : "叶子证书" }}</span>
              </label>
            </div>
          </label>
        </div>

        <div v-if="!signForm.isCa" class="form-grid two-col">
          <label class="field">
            <span>签发 SAN 域名</span>
            <n-input v-model:value="signSan.dns" type="textarea" :autosize="{ minRows: 2, maxRows: 5 }" placeholder="每行一个域名" />
          </label>
          <label class="field">
            <span>签发 SAN IP</span>
            <n-input v-model:value="signSan.ips" type="textarea" :autosize="{ minRows: 2, maxRows: 5 }" placeholder="每行一个 IP" />
          </label>
        </div>

        <div class="collapse-box">
          <button type="button" class="collapse-trigger" @click="showSignAdvanced = !showSignAdvanced">
            <span>高级选项（序列号、pathLen、Key Usage、EKU、Email/URI）</span>
            <n-icon size="15" :class="{ rotated: showSignAdvanced }"><ChevronDownOutline /></n-icon>
          </button>
          <div v-if="showSignAdvanced" class="collapse-body">
            <div class="form-grid two-col">
              <label class="field"><span>序列号（留空随机）</span><n-input v-model:value="signForm.serialNumber" size="small" placeholder="十进制正整数" /></label>
              <label v-if="signForm.isCa" class="field"><span>CA 路径深度 pathLen</span><n-input-number v-model:value="signForm.pathLen" size="small" :min="0" :max="10" /></label>
              <label class="field"><span>SAN Email</span><n-input v-model:value="signSan.emails" size="small" type="textarea" :autosize="{ minRows: 2 }" /></label>
              <label class="field"><span>SAN URI</span><n-input v-model:value="signSan.uris" size="small" type="textarea" :autosize="{ minRows: 2 }" /></label>
              <label class="field"><span>Key Usage</span><n-select v-model:value="signForm.keyUsage" size="small" multiple :options="keyUsageOptions" /></label>
              <label class="field"><span>Extended Key Usage</span><n-select v-model:value="signForm.extendedKeyUsage" size="small" multiple :options="extendedKeyUsageOptions" :disabled="signForm.isCa" /></label>
            </div>
          </div>
        </div>

        <div class="action-bar">
          <n-button
            type="primary"
            size="large"
            :loading="signing"
            :disabled="!signForm.caCertificatePem.trim() || !signForm.caPrivateKeyPem.trim() || !signForm.csrPem.trim()"
            @click="sign"
          >
            签发证书
          </n-button>
          <n-button quaternary @click="clearSignResult">清空结果</n-button>
        </div>

        <n-alert v-if="signMessage" :type="signMessage.type" :show-icon="false">
          {{ signMessage.text }}
        </n-alert>
      </section>

      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>签发结果</h3>
            <p>提供单张证书与 Nginx/TLS 常用的 fullchain 完整链</p>
          </div>
          <div v-if="signOutputItems.length" class="head-actions">
            <n-button v-if="canUseSignedForP12" size="small" secondary type="primary" @click="useSignedForP12">合成 P12</n-button>
            <n-button size="small" tertiary @click="useSignedCertificateForParse">解析详情</n-button>
          </div>
        </div>

        <template v-if="signOutputItems.length">
          <div class="pem-tabs">
            <button
              v-for="item in signOutputItems"
              :key="item.key"
              type="button"
              :class="{ active: activeSignOutputKey === item.key }"
              @click="activeSignOutputKey = item.key"
            >
              {{ item.title }}
            </button>
          </div>

          <div v-if="activeSignOutput" class="pem-viewer">
            <div class="pem-viewer-bar">
              <code>{{ activeSignOutput.filename }}</code>
              <div class="pem-viewer-actions">
                <button type="button" class="pem-dark-btn" @click="copyPem(activeSignOutput.value)">复制</button>
                <button type="button" class="pem-dark-btn" @click="downloadPem(activeSignOutput)">下载</button>
              </div>
            </div>
            <pre class="pem-code">{{ activeSignOutput.value }}</pre>
          </div>
        </template>
        <div v-else class="empty-stage">
          <strong>签发后的证书会显示在这里</strong>
          <small>自动生成签发证书 PEM 与完整证书链 fullchain.pem</small>
        </div>
      </section>
    </div>

    <!-- TAB 3: P12 -->
    <div v-show="activeTab === 'p12'" class="cert-split">
      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>合成 P12 / PFX</h3>
            <p>将证书、私钥与可选 CA 链打包为单一 PKCS#12 文件</p>
          </div>
          <div class="head-actions">
            <n-button size="tiny" secondary :disabled="!generateResult" @click="useGeneratedForP12">使用生成结果</n-button>
            <n-button size="tiny" secondary :disabled="!canUseSignedForP12" @click="useSignedForP12">使用签发结果</n-button>
          </div>
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'p12-cert' }" @dragover.prevent="dragOverKey = 'p12-cert'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (p12Form.certificatePem = t))">
          <div class="field-head">
            <span>证书 PEM</span>
            <button type="button" class="mini-btn" @click="p12CertFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="p12Form.certificatePem" class="pem-input" type="textarea" :autosize="{ minRows: 4, maxRows: 8 }" placeholder="粘贴或拖入证书 PEM" />
          <input ref="p12CertFileInput" class="hidden-file-input" type="file" accept=".pem,.crt,.cer,.txt" @change="importP12PemFile($event, 'certificatePem')" />
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'p12-key' }" @dragover.prevent="dragOverKey = 'p12-key'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (p12Form.privateKeyPem = t))">
          <div class="field-head">
            <span>私钥 PEM</span>
            <button type="button" class="mini-btn" @click="p12KeyFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="p12Form.privateKeyPem" class="pem-input" type="textarea" :autosize="{ minRows: 4, maxRows: 8 }" placeholder="粘贴或拖入私钥 PEM" />
          <input ref="p12KeyFileInput" class="hidden-file-input" type="file" accept=".pem,.key,.txt" @change="importP12PemFile($event, 'privateKeyPem')" />
          <n-input v-model:value="p12Form.privateKeyPassword" size="small" type="password" show-password-on="click" placeholder="输入私钥密码（如果私钥受密码保护）" />
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'p12-ca' }" @dragover.prevent="dragOverKey = 'p12-ca'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (p12Form.caCertificatePem = t))">
          <div class="field-head">
            <span>CA 链 PEM（可选）</span>
            <button type="button" class="mini-btn" @click="p12CaFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="p12Form.caCertificatePem" class="pem-input" type="textarea" :autosize="{ minRows: 3, maxRows: 6 }" placeholder="可选，可粘贴一张或多张 CA 证书" />
          <input ref="p12CaFileInput" class="hidden-file-input" type="file" accept=".pem,.crt,.cer,.txt" @change="importP12PemFile($event, 'caCertificatePem')" />
        </div>

        <div class="form-grid three-col">
          <label class="field"><span>友好名称</span><n-input v-model:value="p12Form.friendlyName" placeholder="space-station" /></label>
          <label class="field"><span>导出密码</span><n-input v-model:value="p12Form.password" type="password" show-password-on="click" placeholder="可留空" /></label>
          <label class="field"><span>加密模式</span><n-select v-model:value="p12Form.encryptionMode" :options="p12EncryptionOptions" /></label>
        </div>

        <div class="action-bar">
          <n-button type="primary" size="large" :loading="creatingP12" :disabled="!p12Form.certificatePem || !p12Form.privateKeyPem" @click="createP12Now">合成并下载 P12</n-button>
          <n-button quaternary @click="clearP12">清空</n-button>
        </div>

        <n-alert v-if="p12Message" :type="p12Message.type" :show-icon="false">
          {{ p12Message.text }}
        </n-alert>
      </section>

      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>导出状态</h3>
            <p>需要从已有 P12 拆出 PEM？直接切到「智能解析」拖入 .p12 文件即可一键转 PEM</p>
          </div>
        </div>
        <div v-if="p12Result?.ok" class="p12-done-box">
          <strong>{{ p12Result.filename }}</strong>
          <small>已生成并自动下载（{{ p12Result.encryptionMode === "modern" ? "AES-256 / SHA-256" : "兼容模式 3DES / SHA-1" }}）</small>
          <div class="head-actions">
            <n-button size="small" type="primary" @click="redownloadP12">再次下载</n-button>
            <n-button size="small" secondary @click="inspectCreatedP12">立即解析校验</n-button>
          </div>
        </div>
        <div v-else class="empty-stage">
          <strong>P12 结果会下载到本地</strong>
          <small>生成后会自动验证密码和证书链完整性</small>
        </div>
      </section>
    </div>

    <!-- TAB 4: SMART PARSE -->
    <div v-show="activeTab === 'parse'" class="cert-split">
      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>智能解析（PEM / DER / CSR / P12）</h3>
            <p>自动识别单张证书、多证书完整链、DER 二进制证书、CSR 及 P12 文件</p>
          </div>
          <div class="head-actions">
            <n-button size="tiny" secondary :disabled="!generateResult" @click="useGeneratedCertificateForParse">解析生成结果</n-button>
            <n-button size="tiny" secondary :disabled="!signResult" @click="useSignedCertificateForParse">解析签发结果</n-button>
          </div>
        </div>

        <div
          class="smart-dropzone"
          :class="{ dragging: dragOverKey === 'smart-parse' }"
          @dragover.prevent="dragOverKey = 'smart-parse'"
          @dragleave="dragOverKey = ''"
          @drop.prevent="handleSmartParseDrop"
          @click="smartFileInput?.click()"
        >
          <strong>拖入任意证书文件，或点击选择</strong>
          <small>支持 .pem / .crt / .cer / .der / .csr / .p12 / .pfx</small>
          <input ref="smartFileInput" class="hidden-file-input" type="file" accept=".pem,.crt,.cer,.der,.csr,.p12,.pfx,.txt" @change="handleSmartFileSelect" />
        </div>

        <div v-if="parseP12Base64" class="p12-password-bar">
          <div class="field-head">
            <span>已加载 P12：<strong>{{ parseP12Filename }}</strong></span>
            <button type="button" class="mini-btn" @click="clearP12Input">移除</button>
          </div>
          <div class="inline-row">
            <n-input v-model:value="parseP12Password" type="password" show-password-on="click" placeholder="输入 P12 密码（无密码可留空）" @keyup.enter="parseP12Now" />
            <n-button type="primary" :loading="parsingP12" @click="parseP12Now">解析 P12</n-button>
          </div>
        </div>

        <label class="field">
          <span>或直接粘贴证书 / 证书链 / CSR PEM</span>
          <n-input
            v-model:value="parseTextInput"
            class="pem-input"
            type="textarea"
            :autosize="{ minRows: isMobile ? 6 : 12, maxRows: 20 }"
            placeholder="粘贴 -----BEGIN CERTIFICATE----- 或 -----BEGIN CERTIFICATE REQUEST-----"
          />
        </label>

        <div class="action-bar">
          <n-button type="primary" :loading="parsing || parsingP12" :disabled="!parseTextInput.trim() && !parseP12Base64" @click="runSmartParse">智能解析</n-button>
          <n-button quaternary @click="clearParseResult">清空</n-button>
        </div>

        <n-alert v-if="parseMessage" :type="parseMessage.type" :show-icon="false">
          {{ parseMessage.text }}
        </n-alert>
      </section>

      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>解析结果</h3>
            <p v-if="parseResult?.ok && (parseResult.chainCount ?? 1) > 1">共识别到 {{ parseResult.chainCount }} 张证书构成的完整链</p>
            <p v-else-if="parseP12Result?.ok">P12 已拆包，支持一键导出证书、私钥与 CA 链 PEM</p>
            <p v-else>展示有效期状态、指纹、SAN 与扩展字段</p>
          </div>
          <div v-if="parseP12Result?.ok" class="head-actions">
            <n-button v-if="parseP12Result.certificatePem" size="tiny" secondary @click="copyPem(parseP12Result.certificatePem)">复制证书</n-button>
            <n-button v-if="parseP12Result.privateKeyPem" size="tiny" secondary @click="copyPem(parseP12Result.privateKeyPem)">复制私钥</n-button>
            <n-button size="tiny" type="primary" @click="downloadP12ExtractedZip">导出 PEM ZIP</n-button>
          </div>
        </div>

        <!-- P12 Parse Result -->
        <div v-if="parseP12Result?.ok" class="parse-cards-stack">
          <div class="summary-strip">
            <span>名称 <strong>{{ parseP12Result.friendlyName || "-" }}</strong></span>
            <span>私钥 <strong>{{ parseP12Result.hasPrivateKey ? `${parseP12Result.privateKeyAlgorithm} ${parseP12Result.privateKeyBits}b` : "无" }}</strong></span>
            <span>证书 <strong>{{ parseP12Result.certificateCount }}</strong></span>
            <span>CA 链 <strong>{{ parseP12Result.caCertificateCount }}</strong></span>
          </div>
          <CertificateInfoCard
            v-for="(cert, idx) in parseP12Result.certificates"
            :key="`p12-${idx}-${cert.serialNumberHex}`"
            :cert="cert"
            :badge="cert.role === 'certificate' ? '主证书' : `CA ${idx}`"
          />
        </div>

        <!-- CSR Parse Result -->
        <div v-else-if="parseCsrResult?.ok" class="parse-cards-stack">
          <div class="summary-strip">
            <span>类型 <strong>CSR 签名请求</strong></span>
            <span>公钥 <strong>{{ parseCsrResult.publicKeyAlgorithm }} {{ parseCsrResult.publicKeyBits }}b</strong></span>
            <span class="check-tag" :class="parseCsrResult.signatureValid ? 'ok' : 'fail'">
              {{ parseCsrResult.signatureValid ? "自签名校验通过" : "自签名校验失败" }}
            </span>
          </div>
          <div class="csr-info-box">
            <span>Subject</span><code>{{ parseCsrResult.subject.raw || "-" }}</code>
            <span>签名算法</span><code>{{ parseCsrResult.signatureAlgorithm || "-" }}</code>
            <span>SAN DNS</span><code>{{ joinValues(parseCsrResult.san.dns) }}</code>
            <span>SAN IP</span><code>{{ joinValues(parseCsrResult.san.ips) }}</code>
            <span>Key Usage</span><code>{{ parseCsrResult.keyUsageText || "-" }}</code>
            <span>Extended Key Usage</span><code>{{ parseCsrResult.extendedKeyUsageText || "-" }}</code>
          </div>
        </div>

        <!-- X.509 Certificate / Chain Parse Result -->
        <div v-else-if="parseResult?.ok" class="parse-cards-stack">
          <CertificateInfoCard
            v-for="(cert, idx) in (parseResult.certificates?.length ? parseResult.certificates : [parseResult])"
            :key="`cert-${idx}-${cert.serialNumberHex}`"
            :cert="cert"
            :badge="(parseResult.chainCount ?? 1) > 1 ? (idx === 0 ? '主证书' : `链中证书 #${idx + 1}`) : undefined"
          />
        </div>

        <div v-else class="empty-stage">
          <strong>证书详情会显示在这里</strong>
          <small>支持显示到期倒计时、SHA-256 指纹与完整 SAN 列表</small>
        </div>
      </section>
    </div>

    <!-- TAB 5: VERIFY & REMOTE INSPECT -->
    <div v-show="activeTab === 'verify'" class="cert-split">
      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>在线拉取域名 TLS 证书</h3>
            <p>直连目标服务器获取当前线上部署的协议版本与完整证书链</p>
          </div>
        </div>

        <div class="inline-row">
          <n-input v-model:value="remoteHost" placeholder="输入域名或地址，例如 example.com 或 example.com:8443" @keyup.enter="runRemoteInspect" />
          <n-button type="primary" :loading="inspectingRemote" :disabled="!remoteHost.trim()" @click="runRemoteInspect">拉取证书</n-button>
        </div>

        <n-alert v-if="remoteError" type="error" :show-icon="false">{{ remoteError }}</n-alert>

        <div v-if="remoteResult?.ok" class="parse-cards-stack">
          <div class="summary-strip">
            <span>目标 <strong>{{ remoteResult.host }}:{{ remoteResult.port }}</strong></span>
            <span>协议 <strong>{{ remoteResult.tlsVersion }}</strong></span>
            <span>套件 <code>{{ remoteResult.cipher }}</code></span>
            <button type="button" class="mini-btn" @click="downloadRemoteFullchain">下载 fullchain</button>
          </div>
          <CertificateInfoCard
            v-for="(cert, idx) in remoteResult.certificates"
            :key="`remote-${idx}-${cert.serialNumberHex}`"
            :cert="cert"
            :badge="idx === 0 ? '站点证书' : `证书链 #${idx + 1}`"
          />
        </div>
      </section>

      <section class="cert-panel">
        <div class="panel-head">
          <div>
            <h3>证书 / 私钥 / CA 链配套校验</h3>
            <p>排查 Nginx / mTLS 配置时快速确认证书、私钥和 CA 是否匹配</p>
          </div>
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'verify-cert' }" @dragover.prevent="dragOverKey = 'verify-cert'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (verifyForm.certificatePem = t))">
          <div class="field-head">
            <span>证书 PEM</span>
            <button type="button" class="mini-btn" @click="verifyCertFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="verifyForm.certificatePem" class="pem-input" type="textarea" :autosize="{ minRows: 3, maxRows: 6 }" placeholder="粘贴或拖入证书 PEM（支持直接粘 fullchain）" />
          <input ref="verifyCertFileInput" class="hidden-file-input" type="file" accept=".pem,.crt,.cer,.txt" @change="importVerifyPemFile($event, 'certificatePem')" />
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'verify-key' }" @dragover.prevent="dragOverKey = 'verify-key'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (verifyForm.privateKeyPem = t))">
          <div class="field-head">
            <span>私钥 PEM（可选）</span>
            <button type="button" class="mini-btn" @click="verifyKeyFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="verifyForm.privateKeyPem" class="pem-input" type="textarea" :autosize="{ minRows: 3, maxRows: 6 }" placeholder="粘贴或拖入待核对私钥 PEM" />
          <input ref="verifyKeyFileInput" class="hidden-file-input" type="file" accept=".pem,.key,.txt" @change="importVerifyPemFile($event, 'privateKeyPem')" />
          <n-input v-model:value="verifyForm.privateKeyPassword" size="small" type="password" show-password-on="click" placeholder="私钥密码（无加密可留空）" />
        </div>

        <div class="drop-field" :class="{ dragging: dragOverKey === 'verify-ca' }" @dragover.prevent="dragOverKey = 'verify-ca'" @dragleave="dragOverKey = ''" @drop.prevent="handleDropPem($event, (t) => (verifyForm.caCertificatePem = t))">
          <div class="field-head">
            <span>CA 证书链 PEM（可选）</span>
            <button type="button" class="mini-btn" @click="verifyCaFileInput?.click()">导入文件</button>
          </div>
          <n-input v-model:value="verifyForm.caCertificatePem" class="pem-input" type="textarea" :autosize="{ minRows: 3, maxRows: 6 }" placeholder="粘贴或拖入根 CA / 中间 CA 证书 PEM" />
          <input ref="verifyCaFileInput" class="hidden-file-input" type="file" accept=".pem,.crt,.cer,.txt" @change="importVerifyPemFile($event, 'caCertificatePem')" />
        </div>

        <div class="action-bar">
          <n-button type="primary" :loading="verifying" :disabled="!verifyForm.certificatePem.trim()" @click="runVerify">开始校验</n-button>
          <n-button quaternary @click="clearVerify">清空</n-button>
        </div>

        <n-alert v-if="verifyError" type="error" :show-icon="false">{{ verifyError }}</n-alert>

        <div v-if="verifyResult?.ok" class="verify-result-box">
          <div class="verify-overall" :class="verifyResult.overallValid ? 'ok' : 'fail'">
            {{ verifyResult.overallValid ? "全部校验项通过" : "存在未通过的校验项" }}
          </div>
          <div v-for="item in verifyResult.checks" :key="item.key" class="verify-check-row" :class="item.passed ? 'ok' : 'fail'">
            <span class="verify-mark">{{ item.passed ? "✓" : "✕" }}</span>
            <div>
              <strong>{{ item.label }}</strong>
              <small>{{ item.detail }}</small>
            </div>
          </div>
        </div>
      </section>
    </div>
  </div>
</template>

<script setup lang="ts">
import { ChevronDownOutline } from "@vicons/ionicons5";
import { NAlert, NButton, NIcon, NInput, NInputNumber, NSelect, NSwitch, useMessage } from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import CertificateInfoCard from "@/components/tools/cert/CertificateInfoCard.vue";
import {
  createP12,
  generateCertificateBundle,
  inspectRemoteCertificate,
  parseCertificate,
  parseCsr,
  parseP12,
  signCertificateRequest,
  verifyCertificateMatch,
  type CreateP12Request,
  type CreateP12Response,
  type GenerateCertificateRequest,
  type GenerateCertificateResponse,
  type InspectRemoteCertificateResponse,
  type ParsedCertificateResponse,
  type ParsedCsrResponse,
  type ParsedP12Response,
  type SignCertificateRequest,
  type SignCertificateResponse,
  type VerifyCertificateRequest,
  type VerifyCertificateResponse,
} from "@/api";
import { writeClipboard } from "@/utils/clipboard";
import { createZipBlob } from "@/utils/zip";

const isMobile = ref(typeof window !== "undefined" && window.matchMedia("(max-width: 760px)").matches);
let mobileMql: MediaQueryList | null = null;
const onMobileChange = (e: MediaQueryListEvent) => {
  isMobile.value = e.matches;
};
const toast = useMessage();

type TabKey = "generate" | "sign" | "p12" | "parse" | "verify";
type MessageState = { type: "success" | "warning" | "error"; text: string };
type SanText = { dns: string; ips: string; emails: string; uris: string };
type PemItem = { key: string; title: string; value: string; filename: string };
type PemInputField = "caCertificatePem" | "caPrivateKeyPem" | "csrPem";
type P12PemInputField = "certificatePem" | "privateKeyPem" | "caCertificatePem";

const tabs: Array<{ key: TabKey; label: string }> = [
  { key: "generate", label: "生成证书" },
  { key: "sign", label: "CA 签名" },
  { key: "p12", label: "P12 合成" },
  { key: "parse", label: "智能解析" },
  { key: "verify", label: "校验与在线查看" },
];

const generatePresets = [
  { key: "server", label: "HTTPS 服务端", desc: "TLS 站点 / 域名" },
  { key: "rootCa", label: "根 CA 证书", desc: "自建私有 CA" },
  { key: "client", label: "mTLS 客户端", desc: "双向认证身份" },
  { key: "localhost", label: "本机开发", desc: "localhost + 127.0.0.1" },
] as const;

const activeTab = ref<TabKey>("generate");
const activeGeneratePreset = ref<string>("server");
const showGenerateAdvanced = ref(false);
const showSignAdvanced = ref(false);
const dragOverKey = ref("");

const generating = ref(false);
const signing = ref(false);
const parsing = ref(false);
const parsingCsr = ref(false);
const creatingP12 = ref(false);
const parsingP12 = ref(false);
const verifying = ref(false);
const inspectingRemote = ref(false);

const generateResult = ref<GenerateCertificateResponse | null>(null);
const activeGenerateOutputKey = ref("cert");
const signResult = ref<SignCertificateResponse | null>(null);
const activeSignOutputKey = ref("cert");
const parseResult = ref<ParsedCertificateResponse | null>(null);
const parseCsrResult = ref<ParsedCsrResponse | null>(null);
const parseP12Result = ref<ParsedP12Response | null>(null);
const p12Result = ref<CreateP12Response | null>(null);
const verifyResult = ref<VerifyCertificateResponse | null>(null);
const remoteResult = ref<InspectRemoteCertificateResponse | null>(null);

const generatedResultIsCa = ref(false);
const signedResultPrivateKeyPem = ref("");
const signedResultCaCertificatePem = ref("");
const signedResultFriendlyName = ref("");

const generateMessage = ref<MessageState | null>(null);
const signMessage = ref<MessageState | null>(null);
const parseMessage = ref<MessageState | null>(null);
const p12Message = ref<MessageState | null>(null);
const verifyError = ref("");
const remoteError = ref("");

const caCertFileInput = ref<HTMLInputElement | null>(null);
const caKeyFileInput = ref<HTMLInputElement | null>(null);
const csrFileInput = ref<HTMLInputElement | null>(null);
const p12CertFileInput = ref<HTMLInputElement | null>(null);
const p12KeyFileInput = ref<HTMLInputElement | null>(null);
const p12CaFileInput = ref<HTMLInputElement | null>(null);
const verifyCertFileInput = ref<HTMLInputElement | null>(null);
const verifyKeyFileInput = ref<HTMLInputElement | null>(null);
const verifyCaFileInput = ref<HTMLInputElement | null>(null);
const smartFileInput = ref<HTMLInputElement | null>(null);

const parseTextInput = ref("");
const parseP12Base64 = ref("");
const parseP12Filename = ref("");
const parseP12Password = ref("");
const remoteHost = ref("");

let csrParseTimer: ReturnType<typeof setTimeout> | null = null;
let lastParsedCsr = "";
let applyingPreset = false;

onMounted(() => {
  mobileMql = window.matchMedia("(max-width: 760px)");
  isMobile.value = mobileMql.matches;
  mobileMql.addEventListener("change", onMobileChange);
});

onBeforeUnmount(() => {
  mobileMql?.removeEventListener("change", onMobileChange);
  if (csrParseTimer) clearTimeout(csrParseTimer);
});

const generateForm = reactive<GenerateCertificateRequest>({
  subject: {
    commonName: "example.com",
    organization: "Space Station",
    organizationalUnit: "Platform",
    country: "CN",
    state: "Shanghai",
    locality: "Shanghai",
  },
  san: {},
  isCa: false,
  validDays: 825,
  keyAlgorithm: "ec",
  keyBits: 2048,
  ecCurve: "prime256v1",
  keyUsage: ["critical", "digitalSignature", "keyEncipherment"],
  extendedKeyUsage: ["serverAuth"],
});

const generateSan = reactive<SanText>({
  dns: "example.com\n*.example.com",
  ips: "",
  emails: "",
  uris: "",
});

const signForm = reactive<SignCertificateRequest>({
  caCertificatePem: "",
  caPrivateKeyPem: "",
  caPrivateKeyPassword: "",
  csrPem: "",
  san: {},
  isCa: false,
  pathLen: 0,
  validDays: 825,
  keyUsage: ["critical", "digitalSignature", "keyEncipherment"],
  extendedKeyUsage: ["serverAuth", "clientAuth"],
});

const signSan = reactive<SanText>({ dns: "", ips: "", emails: "", uris: "" });

const p12Form = reactive<CreateP12Request>({
  certificatePem: "",
  privateKeyPem: "",
  privateKeyPassword: "",
  caCertificatePem: "",
  password: "",
  friendlyName: "space-station",
  encryptionMode: "compat",
});

const verifyForm = reactive<VerifyCertificateRequest>({
  certificatePem: "",
  privateKeyPem: "",
  privateKeyPassword: "",
  caCertificatePem: "",
});

const keyAlgorithmOptions = [
  { label: "ECDSA（推荐，轻量高效）", value: "ec" },
  { label: "RSA（通用兼容）", value: "rsa" },
  { label: "Ed25519（现代高安全）", value: "ed25519" },
];

const rsaBitsOptions = [
  { label: "2048 bits", value: 2048 },
  { label: "3072 bits", value: 3072 },
  { label: "4096 bits", value: 4096 },
];

const curveOptions = [
  { label: "prime256v1 / P-256", value: "prime256v1" },
  { label: "secp384r1 / P-384", value: "secp384r1" },
  { label: "secp521r1 / P-521", value: "secp521r1" },
];

const p12EncryptionOptions = [
  { label: "兼容模式 (3DES / SHA1)", value: "compat" },
  { label: "现代模式 (AES-256 / SHA256)", value: "modern" },
];

const keyUsageOptions = [
  { label: "critical", value: "critical" },
  { label: "digitalSignature", value: "digitalSignature" },
  { label: "keyEncipherment", value: "keyEncipherment" },
  { label: "dataEncipherment", value: "dataEncipherment" },
  { label: "keyAgreement", value: "keyAgreement" },
  { label: "keyCertSign", value: "keyCertSign" },
  { label: "cRLSign", value: "cRLSign" },
];

const extendedKeyUsageOptions = [
  { label: "serverAuth", value: "serverAuth" },
  { label: "clientAuth", value: "clientAuth" },
  { label: "codeSigning", value: "codeSigning" },
  { label: "emailProtection", value: "emailProtection" },
  { label: "timeStamping", value: "timeStamping" },
  { label: "OCSPSigning", value: "OCSPSigning" },
];

function applyGeneratePreset(key: (typeof generatePresets)[number]["key"]) {
  activeGeneratePreset.value = key;
  applyingPreset = true;
  try {
    if (key === "rootCa") {
      generateForm.subject.commonName = "Space Station Root CA";
      generateForm.isCa = true;
      generateForm.validDays = 3650;
      generateForm.keyAlgorithm = "ec";
      generateForm.ecCurve = "prime256v1";
      generateForm.keyUsage = ["critical", "keyCertSign", "cRLSign"];
      generateForm.extendedKeyUsage = [];
      generateSan.dns = "";
      generateSan.ips = "";
    } else if (key === "client") {
      generateForm.subject.commonName = "client-identity";
      generateForm.isCa = false;
      generateForm.validDays = 365;
      generateForm.keyAlgorithm = "ec";
      generateForm.ecCurve = "prime256v1";
      generateForm.keyUsage = ["critical", "digitalSignature"];
      generateForm.extendedKeyUsage = ["clientAuth"];
      generateSan.dns = "";
      generateSan.ips = "";
    } else if (key === "localhost") {
      generateForm.subject.commonName = "localhost";
      generateForm.isCa = false;
      generateForm.validDays = 825;
      generateForm.keyAlgorithm = "ec";
      generateForm.ecCurve = "prime256v1";
      generateForm.keyUsage = ["critical", "digitalSignature", "keyEncipherment"];
      generateForm.extendedKeyUsage = ["serverAuth", "clientAuth"];
      generateSan.dns = "localhost";
      generateSan.ips = "127.0.0.1\n::1";
    } else {
      generateForm.subject.commonName = "example.com";
      generateForm.isCa = false;
      generateForm.validDays = 825;
      generateForm.keyAlgorithm = "ec";
      generateForm.ecCurve = "prime256v1";
      generateForm.keyUsage = ["critical", "digitalSignature", "keyEncipherment"];
      generateForm.extendedKeyUsage = ["serverAuth"];
      generateSan.dns = "example.com\n*.example.com";
      generateSan.ips = "";
    }
  } finally {
    applyingPreset = false;
  }
}

watch(() => signForm.csrPem, (value) => scheduleCsrParse(value));

watch(
  () => generateForm.isCa,
  (isCa) => {
    if (applyingPreset) return;
    if (isCa) {
      if (!generateForm.validDays || generateForm.validDays < 3650) generateForm.validDays = 3650;
      generateForm.keyUsage = ["critical", "keyCertSign", "cRLSign"];
    } else {
      if (!generateForm.validDays || generateForm.validDays > 3650) generateForm.validDays = 825;
      generateForm.keyUsage = ["critical", "digitalSignature", "keyEncipherment"];
    }
  },
  { flush: "sync" },
);

watch(() => signForm.isCa, (isCa) => {
  if (isCa) {
    signForm.keyUsage = ["critical", "keyCertSign", "cRLSign"];
    signForm.extendedKeyUsage = [];
    if (!signForm.validDays || signForm.validDays < 1825) signForm.validDays = 1825;
  } else {
    signForm.keyUsage = ["critical", "digitalSignature", "keyEncipherment"];
    signForm.extendedKeyUsage = ["serverAuth", "clientAuth"];
  }
});

const generateOutputItems = computed<PemItem[]>(() => {
  if (!generateResult.value?.ok) return [];
  return [
    { key: "cert", title: "证书 PEM", value: generateResult.value.certificatePem, filename: "certificate.pem" },
    { key: "key", title: "私钥 PEM", value: generateResult.value.privateKeyPem, filename: "private-key.pem" },
    { key: "csr", title: "CSR PEM", value: generateResult.value.csrPem, filename: "request.csr" },
    { key: "pub", title: "公钥 PEM", value: generateResult.value.publicKeyPem, filename: "public-key.pem" },
  ];
});

const activeGenerateOutput = computed(() =>
  generateOutputItems.value.find((i) => i.key === activeGenerateOutputKey.value) ?? generateOutputItems.value[0],
);

const signOutputItems = computed<PemItem[]>(() => {
  if (!signResult.value?.ok) return [];
  const list: PemItem[] = [
    { key: "cert", title: "签发证书", value: signResult.value.certificatePem, filename: "signed-certificate.pem" },
  ];
  if (signResult.value.fullchainPem) {
    list.push({ key: "chain", title: "完整链 fullchain", value: signResult.value.fullchainPem, filename: "fullchain.pem" });
  }
  return list;
});

const activeSignOutput = computed(() =>
  signOutputItems.value.find((i) => i.key === activeSignOutputKey.value) ?? signOutputItems.value[0],
);

const canUseGeneratedAsCa = computed(() => Boolean(generateResult.value?.ok && generatedResultIsCa.value));
const canUseSignedForP12 = computed(() =>
  Boolean(signResult.value?.ok && signedResultPrivateKeyPem.value && signedResultCaCertificatePem.value),
);

function extractCertError(error: unknown, fallback: string) {
  if (typeof error === "object" && error && "response" in error) {
    const data = (error as { response?: { data?: { error?: string; message?: string } } }).response?.data;
    if (data?.error) return data.error;
    if (data?.message) return data.message;
  }
  return error instanceof Error ? error.message : fallback;
}

async function generate() {
  generating.value = true;
  generateMessage.value = null;
  try {
    const rawDays = Number(generateForm.validDays);
    const defaultDays = generateForm.isCa ? 3650 : 825;
    const validDays = Number.isFinite(rawDays) && rawDays >= 1 ? Math.min(rawDays, generateForm.isCa ? 36500 : 3650) : defaultDays;
    const payload: GenerateCertificateRequest = {
      ...generateForm,
      validDays,
      subject: { ...generateForm.subject },
      san: generateForm.isCa ? {} : buildSan(generateSan),
      keyUsage: generateForm.keyUsage,
      extendedKeyUsage: generateForm.isCa ? [] : generateForm.extendedKeyUsage,
      serialNumber: generateForm.serialNumber || undefined,
    };
    generateResult.value = await generateCertificateBundle(payload);
    generatedResultIsCa.value = Boolean(generateResult.value.ok && payload.isCa);
    activeGenerateOutputKey.value = "cert";
    generateMessage.value = generateResult.value.ok
      ? { type: "success", text: "证书、私钥、公钥和 CSR 已生成。" }
      : { type: "error", text: generateResult.value.error || "生成失败。" };
  } catch (error) {
    generateResult.value = null;
    generatedResultIsCa.value = false;
    generateMessage.value = { type: "error", text: extractCertError(error, "生成失败。") };
  } finally {
    generating.value = false;
  }
}

async function sign() {
  signing.value = true;
  signMessage.value = null;
  signedResultPrivateKeyPem.value = "";
  signedResultCaCertificatePem.value = "";
  signedResultFriendlyName.value = "";
  try {
    const rawDays = Number(signForm.validDays);
    const validDays = Number.isFinite(rawDays) && rawDays >= 1 ? Math.min(rawDays, signForm.isCa ? 36500 : 3650) : 825;
    const payload: SignCertificateRequest = {
      ...signForm,
      caPrivateKeyPassword: signForm.caPrivateKeyPassword || undefined,
      san: signForm.isCa ? {} : buildSan(signSan),
      keyUsage: signForm.keyUsage,
      extendedKeyUsage: signForm.isCa ? [] : signForm.extendedKeyUsage,
      validDays,
      pathLen: signForm.isCa ? signForm.pathLen : undefined,
      serialNumber: signForm.serialNumber || undefined,
    };
    signResult.value = await signCertificateRequest(payload);
    activeSignOutputKey.value = "cert";
    if (signResult.value.ok) {
      signedResultCaCertificatePem.value = payload.caCertificatePem;
      if (generateResult.value?.ok && generateResult.value.csrPem.trim() === payload.csrPem.trim()) {
        signedResultPrivateKeyPem.value = generateResult.value.privateKeyPem;
        signedResultFriendlyName.value = generateForm.subject.commonName || "signed-certificate";
      }
    }
    signMessage.value = signResult.value.ok
      ? { type: "success", text: "证书已由 CA 签发。" }
      : { type: "error", text: signResult.value.error || "签发失败。" };
  } catch (error) {
    signResult.value = null;
    signMessage.value = { type: "error", text: extractCertError(error, "签发失败，请检查 CA 证书、私钥与 CSR。") };
  } finally {
    signing.value = false;
  }
}

async function createP12Now() {
  creatingP12.value = true;
  p12Message.value = null;
  try {
    p12Result.value = await createP12({
      certificatePem: p12Form.certificatePem,
      privateKeyPem: p12Form.privateKeyPem,
      privateKeyPassword: p12Form.privateKeyPassword || undefined,
      caCertificatePem: p12Form.caCertificatePem || undefined,
      password: p12Form.password || undefined,
      friendlyName: p12Form.friendlyName || "certificate",
      encryptionMode: p12Form.encryptionMode,
    });
    if (!p12Result.value.ok) {
      p12Message.value = { type: "error", text: p12Result.value.error || "P12 合成失败。" };
      return;
    }
    const filename = p12Result.value.filename || "certificate.p12";
    downloadBase64(p12Result.value.p12Base64, filename, "application/x-pkcs12");
    p12Message.value = { type: "success", text: `${filename} 已生成并下载。` };
  } catch (error) {
    p12Result.value = null;
    p12Message.value = { type: "error", text: extractCertError(error, "P12 合成失败。") };
  } finally {
    creatingP12.value = false;
  }
}

function redownloadP12() {
  if (!p12Result.value?.ok) return;
  downloadBase64(p12Result.value.p12Base64, p12Result.value.filename || "certificate.p12", "application/x-pkcs12");
}

function inspectCreatedP12() {
  if (!p12Result.value?.ok) return;
  parseP12Base64.value = p12Result.value.p12Base64;
  parseP12Filename.value = p12Result.value.filename || "certificate.p12";
  parseP12Password.value = p12Form.password || "";
  activeTab.value = "parse";
  void parseP12Now();
}

async function handleSmartFile(file: File) {
  const lower = file.name.toLowerCase();
  if (lower.endsWith(".p12") || lower.endsWith(".pfx")) {
    parseP12Base64.value = arrayBufferToBase64(await file.arrayBuffer());
    parseP12Filename.value = file.name;
    parseTextInput.value = "";
    parseMessage.value = { type: "success", text: `${file.name} 已载入，正在尝试解析…` };
    await parseP12Now();
    return;
  }
  const buffer = await file.arrayBuffer();
  const text = new TextDecoder("utf-8", { fatal: false }).decode(buffer);
  if (text.includes("-----BEGIN ")) {
    parseP12Base64.value = "";
    parseP12Filename.value = "";
    parseTextInput.value = text;
    await runSmartParse();
    return;
  }
  // Treat as DER binary certificate
  parseP12Base64.value = "";
  parseP12Filename.value = "";
  parseTextInput.value = "";
  await parseDerCertificate(arrayBufferToBase64(buffer), file.name);
}

async function handleSmartFileSelect(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (file) await handleSmartFile(file);
}

async function handleSmartParseDrop(event: DragEvent) {
  dragOverKey.value = "";
  const file = event.dataTransfer?.files?.[0];
  if (file) await handleSmartFile(file);
}

async function parseDerCertificate(base64: string, filename: string) {
  parsing.value = true;
  parseMessage.value = null;
  parseP12Result.value = null;
  parseCsrResult.value = null;
  try {
    parseResult.value = await parseCertificate({ certificateBase64: base64 });
    parseMessage.value = parseResult.value.ok
      ? { type: "success", text: `DER 证书 ${filename} 已解析。` }
      : { type: "error", text: parseResult.value.error || "证书解析失败。" };
  } catch (error) {
    parseResult.value = null;
    parseMessage.value = { type: "error", text: extractCertError(error, "DER 证书解析失败。") };
  } finally {
    parsing.value = false;
  }
}

async function runSmartParse() {
  if (parseP12Base64.value && !parseTextInput.value.trim()) {
    await parseP12Now();
    return;
  }
  const text = parseTextInput.value.trim();
  if (!text) return;
  parsing.value = true;
  parseMessage.value = null;
  parseP12Result.value = null;
  parseResult.value = null;
  parseCsrResult.value = null;
  try {
    if (text.includes("-----BEGIN CERTIFICATE REQUEST-----") || text.includes("-----BEGIN NEW CERTIFICATE REQUEST-----")) {
      parseCsrResult.value = await parseCsr({ csrPem: text });
      parseMessage.value = parseCsrResult.value.ok
        ? { type: "success", text: "CSR 已解析。" }
        : { type: "error", text: parseCsrResult.value.error || "CSR 解析失败。" };
    } else {
      parseResult.value = await parseCertificate({ certificatePem: text });
      parseMessage.value = parseResult.value.ok
        ? { type: "success", text: (parseResult.value.chainCount ?? 1) > 1 ? `已解析 ${parseResult.value.chainCount} 张证书链。` : "证书已解析。" }
        : { type: "error", text: parseResult.value.error || "证书解析失败。" };
    }
  } catch (error) {
    parseMessage.value = { type: "error", text: extractCertError(error, "解析失败，请确认输入内容有效。") };
  } finally {
    parsing.value = false;
  }
}

async function parseP12Now() {
  if (!parseP12Base64.value) return;
  parsingP12.value = true;
  parseMessage.value = null;
  parseResult.value = null;
  parseCsrResult.value = null;
  try {
    parseP12Result.value = await parseP12({
      p12Base64: parseP12Base64.value,
      password: parseP12Password.value || undefined,
    });
    parseMessage.value = parseP12Result.value.ok
      ? { type: "success", text: "P12 已解析，可直接导出 PEM。" }
      : { type: "error", text: parseP12Result.value.error || "P12 解析失败，请输入正确密码。" };
  } catch (error) {
    parseP12Result.value = null;
    parseMessage.value = { type: "error", text: extractCertError(error, "P12 解析失败，请确认密码是否正确。") };
  } finally {
    parsingP12.value = false;
  }
}

function downloadP12ExtractedZip() {
  const res = parseP12Result.value;
  if (!res?.ok) return;
  const files: Array<{ filename: string; content: string }> = [];
  if (res.certificatePem) files.push({ filename: "certificate.pem", content: res.certificatePem });
  if (res.privateKeyPem) files.push({ filename: "private-key.pem", content: res.privateKeyPem });
  if (res.caChainPem) files.push({ filename: "ca-chain.pem", content: res.caChainPem });
  if (!files.length) return;
  downloadBlob(createZipBlob(files), `${res.friendlyName || "p12-extracted"}-pem.zip`);
  toast.success("已导出拆包 PEM 压缩包");
}

async function runVerify() {
  verifying.value = true;
  verifyError.value = "";
  verifyResult.value = null;
  try {
    const res = await verifyCertificateMatch({
      certificatePem: verifyForm.certificatePem,
      privateKeyPem: verifyForm.privateKeyPem || undefined,
      privateKeyPassword: verifyForm.privateKeyPassword || undefined,
      caCertificatePem: verifyForm.caCertificatePem || undefined,
    });
    if (!res.ok) verifyError.value = res.error || "校验失败";
    else verifyResult.value = res;
  } catch (error) {
    verifyError.value = extractCertError(error, "校验失败");
  } finally {
    verifying.value = false;
  }
}

function clearVerify() {
  verifyForm.certificatePem = "";
  verifyForm.privateKeyPem = "";
  verifyForm.privateKeyPassword = "";
  verifyForm.caCertificatePem = "";
  verifyResult.value = null;
  verifyError.value = "";
}

async function runRemoteInspect() {
  const host = remoteHost.value.trim();
  if (!host) return;
  inspectingRemote.value = true;
  remoteError.value = "";
  remoteResult.value = null;
  try {
    const res = await inspectRemoteCertificate(host);
    if (!res.ok) remoteError.value = res.error || "拉取证书失败";
    else remoteResult.value = res;
  } catch (error) {
    remoteError.value = extractCertError(error, "拉取远端证书失败");
  } finally {
    inspectingRemote.value = false;
  }
}

function downloadRemoteFullchain() {
  if (!remoteResult.value?.fullchainPem) return;
  const name = `${remoteResult.value.host.replace(/[^a-zA-Z0-9.-]+/g, "_")}-fullchain.pem`;
  downloadBlob(new Blob([remoteResult.value.fullchainPem], { type: "application/x-pem-file;charset=utf-8" }), name);
}

async function handleDropPem(event: DragEvent, setter: (text: string) => void) {
  dragOverKey.value = "";
  const file = event.dataTransfer?.files?.[0];
  if (!file) return;
  try {
    setter(await file.text());
    toast.success(`已导入 ${file.name}`);
  } catch {
    toast.error("读取文件失败");
  }
}

async function importPemFile(event: Event, field: PemInputField) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  try {
    signForm[field] = await file.text();
    toast.success(`已导入 ${file.name}`);
  } catch {
    signMessage.value = { type: "error", text: "文件读取失败。" };
  }
}

async function importP12PemFile(event: Event, field: P12PemInputField) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  try {
    p12Form[field] = await file.text();
    toast.success(`已导入 ${file.name}`);
  } catch {
    p12Message.value = { type: "error", text: "文件读取失败。" };
  }
}

async function importVerifyPemFile(event: Event, field: P12PemInputField) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  try {
    verifyForm[field] = await file.text();
    toast.success(`已导入 ${file.name}`);
  } catch {
    verifyError.value = "文件读取失败。";
  }
}

function scheduleCsrParse(value: string) {
  if (csrParseTimer) clearTimeout(csrParseTimer);
  if (!value.includes("-----BEGIN CERTIFICATE REQUEST-----") || !value.includes("-----END CERTIFICATE REQUEST-----") || value === lastParsedCsr) {
    return;
  }
  csrParseTimer = setTimeout(() => void parseCurrentCsr(), 250);
}

async function parseCurrentCsr(force = false) {
  const csrPem = signForm.csrPem;
  if (!csrPem || (!force && csrPem === lastParsedCsr)) return;
  parsingCsr.value = true;
  try {
    const result = await parseCsr({ csrPem });
    if (signForm.csrPem !== csrPem) return;
    if (!result.ok) {
      signMessage.value = { type: "error", text: result.error || "CSR 识别失败。" };
      return;
    }
    lastParsedCsr = csrPem;
    signSan.dns = result.san.dns.join("\n");
    signSan.ips = result.san.ips.join("\n");
    signSan.emails = result.san.emails.join("\n");
    signSan.uris = result.san.uris.join("\n");
    if (result.keyUsage.length) signForm.keyUsage = result.keyUsage;
    if (result.extendedKeyUsage.length) signForm.extendedKeyUsage = result.extendedKeyUsage;
    const cn = result.subject.commonName ? `（CN=${result.subject.commonName}）` : "";
    signMessage.value = { type: result.signatureValid ? "success" : "warning", text: `CSR 已识别${cn}，SAN 与用途已自动填入。` };
  } catch (error) {
    if (signForm.csrPem === csrPem) signMessage.value = { type: "error", text: extractCertError(error, "CSR 识别失败。") };
  } finally {
    if (signForm.csrPem === csrPem) parsingCsr.value = false;
  }
}

function useGeneratedAsCa() {
  if (!canUseGeneratedAsCa.value || !generateResult.value?.ok) return;
  signForm.caCertificatePem = generateResult.value.certificatePem;
  signForm.caPrivateKeyPem = generateResult.value.privateKeyPem;
  activeTab.value = "sign";
}

function useGeneratedCsr() {
  if (!generateResult.value?.ok) return;
  signForm.csrPem = generateResult.value.csrPem;
  activeTab.value = "sign";
  void parseCurrentCsr(true);
}

function useGeneratedForP12() {
  if (!generateResult.value?.ok) return;
  p12Form.certificatePem = generateResult.value.certificatePem;
  p12Form.privateKeyPem = generateResult.value.privateKeyPem;
  p12Form.privateKeyPassword = "";
  p12Form.caCertificatePem = "";
  p12Form.friendlyName = generateForm.subject.commonName || "certificate";
  activeTab.value = "p12";
}

function useSignedForP12() {
  if (!canUseSignedForP12.value || !signResult.value?.ok) return;
  p12Form.certificatePem = signResult.value.certificatePem;
  p12Form.privateKeyPem = signedResultPrivateKeyPem.value;
  p12Form.privateKeyPassword = "";
  p12Form.caCertificatePem = signedResultCaCertificatePem.value;
  p12Form.friendlyName = signedResultFriendlyName.value || "signed-certificate";
  activeTab.value = "p12";
}

function useGeneratedCertificateForParse() {
  if (!generateResult.value?.ok) return;
  parseP12Base64.value = "";
  parseTextInput.value = generateResult.value.certificatePem;
  activeTab.value = "parse";
  void runSmartParse();
}

function useSignedCertificateForParse() {
  if (!signResult.value?.ok) return;
  parseP12Base64.value = "";
  parseTextInput.value = signResult.value.fullchainPem || signResult.value.certificatePem;
  activeTab.value = "parse";
  void runSmartParse();
}

function clearGenerateResult() {
  generateResult.value = null;
  generatedResultIsCa.value = false;
  generateMessage.value = null;
}

function clearSignResult() {
  signResult.value = null;
  signedResultPrivateKeyPem.value = "";
  signedResultCaCertificatePem.value = "";
  signedResultFriendlyName.value = "";
  signMessage.value = null;
}

function clearP12() {
  p12Form.certificatePem = "";
  p12Form.privateKeyPem = "";
  p12Form.privateKeyPassword = "";
  p12Form.caCertificatePem = "";
  p12Form.password = "";
  p12Result.value = null;
  p12Message.value = null;
}

function clearP12Input() {
  parseP12Base64.value = "";
  parseP12Filename.value = "";
  parseP12Password.value = "";
  parseP12Result.value = null;
}

function clearParseResult() {
  parseTextInput.value = "";
  clearP12Input();
  parseResult.value = null;
  parseCsrResult.value = null;
  parseMessage.value = null;
}

function buildSan(source: SanText) {
  return {
    dns: parseLines(source.dns),
    ips: parseLines(source.ips),
    emails: parseLines(source.emails),
    uris: parseLines(source.uris),
  };
}

function parseLines(value: string) {
  return value.split(/\r?\n/).map((line) => line.trim()).filter(Boolean);
}

async function copyPem(value: string) {
  const copied = await writeClipboard(value);
  if (copied) toast.success("已复制到剪贴板");
  else toast.warning("当前浏览器不支持剪贴板写入");
}

function downloadPem(item: PemItem) {
  downloadBlob(new Blob([item.value], { type: "application/x-pem-file;charset=utf-8" }), item.filename);
  toast.success(`${item.title} 已下载`);
}

function downloadGeneratedBundleZip() {
  if (!generateOutputItems.value.length) return;
  downloadBlob(
    createZipBlob(generateOutputItems.value.map((item) => ({ filename: item.filename, content: item.value }))),
    "certificate-bundle.zip",
  );
  toast.success("证书压缩包已下载");
}

function downloadBlob(blob: Blob, filename: string) {
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url;
  link.download = filename;
  document.body.appendChild(link);
  link.click();
  link.remove();
  window.setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function downloadBase64(base64: string, filename: string, contentType: string) {
  const binary = atob(base64);
  const bytes = new Uint8Array(binary.length);
  for (let i = 0; i < binary.length; ++i) bytes[i] = binary.charCodeAt(i);
  downloadBlob(new Blob([bytes], { type: contentType }), filename);
}

function arrayBufferToBase64(buffer: ArrayBuffer) {
  const bytes = new Uint8Array(buffer);
  let binary = "";
  const chunkSize = 0x8000;
  for (let i = 0; i < bytes.length; i += chunkSize) {
    binary += String.fromCharCode(...bytes.subarray(i, i + chunkSize));
  }
  return btoa(binary);
}

function joinValues(values?: string[]) {
  return values?.length ? values.join(", ") : "-";
}
</script>

<style scoped>
.cert-shell {
  display: grid;
  gap: 16px;
}

.cert-tabs-bar {
  display: flex;
  flex-wrap: wrap;
  gap: 4px;
  padding: 4px;
  border-radius: 10px;
  background: rgba(255, 255, 255, 0.85);
  border: 1px solid rgba(40, 62, 82, 0.12);
}

.cert-tab-btn {
  height: 36px;
  padding: 0 16px;
  border: 0;
  border-radius: 7px;
  background: transparent;
  color: #465b6b;
  font-size: 13px;
  font-weight: 700;
  cursor: pointer;
  transition: 140ms ease;
}

.cert-tab-btn:hover {
  color: #162a38;
  background: #edf2f6;
}

.cert-tab-btn.active {
  background: #2563eb;
  color: #ffffff;
}

.cert-split {
  display: grid;
  grid-template-columns: minmax(360px, 540px) minmax(0, 1fr);
  gap: 16px;
  align-items: start;
}

.cert-panel {
  padding: 16px 18px;
  display: grid;
  gap: 14px;
  min-width: 0;
  border: 1px solid rgba(40, 62, 82, 0.12);
  border-radius: 12px;
  background: rgba(255, 255, 255, 0.94);
  box-shadow: 0 8px 24px rgba(24, 42, 58, 0.05);
}

.panel-head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.panel-head h3 {
  margin: 0;
  font-size: 15px;
  font-weight: 700;
  color: #172a38;
}

.panel-head p {
  margin: 3px 0 0;
  font-size: 12px;
  color: #708290;
}

.head-actions {
  display: flex;
  align-items: center;
  gap: 6px;
  flex-wrap: wrap;
}

.preset-row {
  display: grid;
  grid-template-columns: repeat(4, minmax(0, 1fr));
  gap: 8px;
}

.preset-pill {
  padding: 8px 10px;
  display: grid;
  gap: 2px;
  text-align: left;
  border: 1px solid #d9e4ec;
  border-radius: 8px;
  background: #f7fafc;
  color: #233847;
  cursor: pointer;
  transition: 140ms ease;
}

.preset-pill strong {
  font-size: 12px;
}

.preset-pill small {
  font-size: 10.5px;
  color: #748795;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.preset-pill:hover,
.preset-pill.active {
  border-color: #2563eb;
  background: #eff6ff;
  color: #1d4ed8;
}

.form-grid {
  display: grid;
  gap: 12px;
}

.two-col {
  grid-template-columns: repeat(2, minmax(0, 1fr));
}

.three-col {
  grid-template-columns: repeat(3, minmax(0, 1fr));
}

.field {
  display: grid;
  gap: 6px;
  min-width: 0;
}

.field > span,
.field-head > span {
  font-size: 12px;
  font-weight: 600;
  color: #425665;
}

.field-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
}

.mini-pills {
  display: inline-flex;
  gap: 3px;
  flex-wrap: wrap;
}

.mini-pills button {
  padding: 2px 7px;
  border: 1px solid #d5e1ea;
  border-radius: 4px;
  background: #f6f9fb;
  color: #4f6474;
  font-size: 11px;
  font-weight: 600;
  cursor: pointer;
}

.mini-pills button.active {
  border-color: #2563eb;
  background: #eff6ff;
  color: #1d4ed8;
}

.static-field {
  height: 34px;
  padding: 0 11px;
  display: flex;
  align-items: center;
  border: 1px solid #e2e9ef;
  border-radius: 6px;
  background: #f6f9fb;
  color: #5b6e7c;
  font-size: 12px;
}

.collapse-box {
  border-top: 1px solid #e9eff4;
  padding-top: 10px;
}

.collapse-trigger {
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

.collapse-trigger small {
  margin-left: auto;
  color: #7b8d9a;
  font-size: 11.5px;
}

.collapse-trigger .rotated {
  transform: rotate(180deg);
}

.collapse-body {
  margin-top: 12px;
  display: grid;
  gap: 12px;
}

.switch-bar {
  display: flex;
  align-items: center;
  min-height: 34px;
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

.drop-field {
  display: grid;
  gap: 6px;
  padding: 8px 10px;
  border: 1px solid #e3ebf1;
  border-radius: 8px;
  background: #fafcfd;
  transition: 140ms ease;
}

.drop-field.dragging {
  border-color: #2563eb;
  background: #eff6ff;
}

.mini-btn {
  padding: 3px 9px;
  border: 1px solid #d5e1ea;
  border-radius: 5px;
  background: #ffffff;
  color: #1d4ed8;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
}

.mini-btn:hover:not(:disabled) {
  background: #eff6ff;
  border-color: rgba(37, 99, 235, 0.35);
}

.mini-btn:disabled {
  opacity: 0.45;
  cursor: default;
}

.action-bar {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}

.pem-tabs {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.pem-tabs button {
  height: 30px;
  padding: 0 12px;
  border: 1px solid #d6e2eb;
  border-radius: 7px;
  background: #f5f9fc;
  color: #3a5162;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.pem-tabs button.active {
  border-color: #2563eb;
  background: #2563eb;
  color: #ffffff;
}

.pem-viewer {
  border-radius: 9px;
  overflow: hidden;
  border: 1px solid #243645;
  background: #15212b;
}

.pem-viewer-bar {
  padding: 8px 12px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  background: #1d2d3b;
  color: #e2edf5;
  font-size: 12px;
}

.pem-viewer-actions {
  display: flex;
  gap: 6px;
}

.pem-dark-btn {
  padding: 3px 10px;
  border: 1px solid rgba(226, 237, 245, 0.28);
  border-radius: 5px;
  background: rgba(255, 255, 255, 0.12);
  color: #f8fafc;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
  transition: 120ms ease;
}

.pem-dark-btn:hover {
  background: rgba(255, 255, 255, 0.22);
  border-color: rgba(255, 255, 255, 0.45);
}

.pem-code {
  margin: 0;
  padding: 14px;
  max-height: 440px;
  overflow: auto;
  color: #e9f3fb;
  font-family: "SFMono-Regular", Consolas, Menlo, monospace;
  font-size: 12px;
  line-height: 1.6;
  white-space: pre-wrap;
  word-break: break-all;
}

.empty-stage {
  min-height: 240px;
  padding: 24px;
  border: 1px dashed #cfdce6;
  border-radius: 10px;
  background: #f9fbfd;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 6px;
  text-align: center;
  color: #5b6e7d;
}

.empty-stage small {
  color: #8496a3;
  font-size: 12px;
}

.smart-dropzone {
  padding: 18px 14px;
  border: 1.5px dashed #9cb7cb;
  border-radius: 10px;
  background: #f4f9fd;
  text-align: center;
  display: grid;
  gap: 4px;
  color: #21455f;
  cursor: pointer;
  transition: 140ms ease;
}

.smart-dropzone:hover,
.smart-dropzone.dragging {
  border-color: #2563eb;
  background: #eff6ff;
}

.smart-dropzone small {
  color: #6b8294;
  font-size: 11.5px;
}

.p12-password-bar {
  padding: 10px 12px;
  display: grid;
  gap: 8px;
  border-radius: 8px;
  border: 1px solid #d5e4ef;
  background: #f3f9fd;
}

.inline-row {
  display: flex;
  gap: 8px;
  align-items: center;
}

.inline-row > :first-child {
  flex: 1;
  min-width: 0;
}

.p12-done-box {
  padding: 24px 18px;
  border-radius: 10px;
  border: 1px solid #ccebd8;
  background: #f1fbf5;
  display: grid;
  gap: 10px;
  justify-items: start;
}

.p12-done-box strong {
  font-size: 15px;
  color: #14532d;
}

.p12-done-box small {
  color: #2e6b46;
  font-size: 12px;
}

.parse-cards-stack {
  display: grid;
  gap: 12px;
}

.summary-strip {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 10px 14px;
  padding: 9px 12px;
  border-radius: 8px;
  background: #f2f6fa;
  font-size: 12px;
  color: #4b6070;
}

.check-tag {
  padding: 2px 8px;
  border-radius: 999px;
  font-weight: 700;
  font-size: 11px;
}

.check-tag.ok {
  background: #dcfce7;
  color: #166534;
}

.check-tag.fail {
  background: #fde8e8;
  color: #b91c1c;
}

.csr-info-box {
  padding: 14px;
  border-radius: 10px;
  border: 1px solid #dde6ee;
  background: #ffffff;
  display: grid;
  grid-template-columns: 124px minmax(0, 1fr);
  gap: 8px 12px;
}

.csr-info-box span {
  font-size: 12px;
  font-weight: 600;
  color: #657886;
}

.csr-info-box code {
  font-family: "SFMono-Regular", Consolas, Menlo, monospace;
  font-size: 12px;
  color: #1d303d;
  word-break: break-all;
}

.verify-result-box {
  display: grid;
  gap: 8px;
}

.verify-overall {
  padding: 9px 12px;
  border-radius: 8px;
  font-size: 13px;
  font-weight: 700;
}

.verify-overall.ok {
  background: #e6f8ed;
  color: #15733d;
}

.verify-overall.fail {
  background: #fde8e8;
  color: #b91c1c;
}

.verify-check-row {
  padding: 10px 12px;
  border-radius: 8px;
  border: 1px solid #e2eaf0;
  background: #fafcfd;
  display: flex;
  align-items: flex-start;
  gap: 10px;
}

.verify-check-row > div {
  display: grid;
  gap: 2px;
}

.verify-check-row strong {
  font-size: 12.5px;
  color: #1a2d3a;
}

.verify-check-row small {
  font-size: 12px;
  color: #5b6e7d;
}

.verify-mark {
  width: 22px;
  height: 22px;
  border-radius: 50%;
  display: inline-grid;
  place-items: center;
  font-size: 12px;
  font-weight: 800;
  flex: 0 0 auto;
}

.verify-check-row.ok .verify-mark {
  background: #dcfce7;
  color: #15803d;
}

.verify-check-row.fail .verify-mark {
  background: #fde8e8;
  color: #b91c1c;
}

@media (max-width: 960px) {
  .cert-split {
    grid-template-columns: 1fr;
  }

  .preset-row {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }
}

@media (max-width: 640px) {
  .two-col,
  .three-col,
  .csr-info-box {
    grid-template-columns: 1fr;
  }

  .cert-panel {
    padding: 14px;
  }

  .mini-pills button,
  .mini-btn {
    min-height: 30px;
    padding: 4px 10px;
    font-size: 12px;
  }

  .pem-dark-btn {
    min-height: 30px;
    padding: 4px 10px;
  }
}
</style>
