<template>
  <div class="wh-workspace" :class="{ 'is-mobile': isMobile }">
    <div v-if="isMobile && showSidebar" class="wh-backdrop" @click="showSidebar = false" />

    <!-- Left Sidebar: Endpoints -->
    <aside class="wh-sidebar" :class="{ 'is-open': !isMobile || showSidebar }">
      <div class="wh-sidebar-head">
        <router-link class="wh-home-link" to="/" title="返回工作台">
          <n-icon size="16"><ChevronBackOutline /></n-icon>
          <span>工作台</span>
        </router-link>
        <div class="wh-brand-right">
          <span class="wh-ws-dot" :class="wsConnected ? 'is-on' : 'is-off'" :title="wsConnected ? '实时监听已连接' : '重连中'" />
          <n-button size="tiny" type="primary" @click="openCreateModal">
            <template #icon><n-icon><AddOutline /></n-icon></template>
            新建
          </n-button>
        </div>
      </div>

      <div class="wh-sidebar-title">
        <strong>Webhook & Mock 端点</strong>
        <span>{{ endpoints.length }}</span>
      </div>

      <div v-if="loadingEndpoints" class="wh-sidebar-empty">
        <n-spin size="small" />
      </div>

      <div v-else-if="endpoints.length === 0" class="wh-sidebar-empty">
        <p>还没有抓包端点</p>
        <n-button size="small" type="primary" secondary @click="quickCreateEndpoint">
          一键生成端点
        </n-button>
      </div>

      <div v-else class="wh-ep-list">
        <div
          v-for="ep in endpoints"
          :key="ep.id"
          class="wh-ep-item"
          :class="{ 'is-active': ep.id === activeEndpointId, 'is-paused': !ep.enabled }"
          @click="selectEndpoint(ep.id)"
        >
          <div class="wh-ep-main">
            <div class="wh-ep-name-row">
              <span class="wh-ep-dot" :class="ep.enabled ? 'is-on' : 'is-off'" />
              <strong>{{ ep.name }}</strong>
              <span class="wh-ep-count">{{ ep.requestCount }}</span>
            </div>
            <code class="wh-ep-slug">/hook/{{ ep.slug }}</code>
          </div>
          <n-popconfirm @positive-click="handleDeleteEndpoint(ep.id)">
            <template #trigger>
              <button type="button" class="wh-ep-del" title="删除端点" @click.stop>
                <n-icon size="14"><TrashOutline /></n-icon>
              </button>
            </template>
            确认删除端点「{{ ep.name }}」及其全部抓包记录？
          </n-popconfirm>
        </div>
      </div>
    </aside>

    <!-- Main Area -->
    <main class="wh-main">
      <!-- Empty welcome state -->
      <template v-if="!activeEndpoint">
        <header class="wh-topbar wh-topbar--empty">
          <div class="wh-topbar-left">
            <button
              v-if="isMobile"
              type="button"
              class="wh-icon-btn"
              aria-label="打开端点列表"
              @click="showSidebar = !showSidebar"
            >
              <n-icon size="18"><MenuOutline /></n-icon>
            </button>
            <router-link v-if="isMobile" class="wh-icon-btn" to="/" title="返回工作台" aria-label="返回工作台">
              <n-icon size="17"><HomeOutline /></n-icon>
            </router-link>
            <strong class="wh-empty-bar-title">Webhook & Mock</strong>
          </div>
          <div class="wh-topbar-right">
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
        <div class="wh-welcome">
          <div class="wh-welcome-card">
            <n-icon size="40" class="wh-welcome-icon"><RadioOutline /></n-icon>
            <h2>Webhook 抓包盒 & 本地 Mock Server</h2>
            <p>
              生成专属接收地址 <code>/hook/&lt;slug&gt;</code>，毫秒级实时查看回调请求头、Query、JSON/二进制 Body，并可按路径与方法自定义 Mock 响应、状态码、延迟与动态模板变量。
            </p>
            <div class="wh-welcome-actions">
              <n-button type="primary" @click="quickCreateEndpoint">
                <template #icon><n-icon><AddOutline /></n-icon></template>
                一键生成新端点
              </n-button>
              <n-button secondary @click="openCreateModal">自定义名称与路径</n-button>
            </div>
          </div>
        </div>
      </template>

      <template v-else>
        <!-- Top Endpoint Bar -->
        <header class="wh-topbar">
          <div class="wh-topbar-left">
            <button
              v-if="isMobile"
              type="button"
              class="wh-icon-btn"
              aria-label="切换侧栏"
              @click="showSidebar = !showSidebar"
            >
              <n-icon size="18"><MenuOutline /></n-icon>
            </button>
            <router-link v-if="isMobile" class="wh-icon-btn" to="/" title="返回工作台" aria-label="返回工作台">
              <n-icon size="17"><HomeOutline /></n-icon>
            </router-link>

            <div class="wh-url-box">
              <span class="wh-url-badge" :class="activeEndpoint.enabled ? 'is-on' : 'is-off'">
                {{ activeEndpoint.enabled ? "监听中" : "已暂停" }}
              </span>
              <code class="wh-url-code" :title="activeEndpointUrl">{{ activeEndpointUrl }}</code>
              <button
                type="button"
                class="wh-url-copy"
                :class="{ 'is-done': copiedKey === 'url' }"
                @click="copyWithFeedback(activeEndpointUrl, 'url')"
              >
                <n-icon size="13"><component :is="copiedKey === 'url' ? CheckmarkOutline : CopyOutline" /></n-icon>
                <span>{{ copiedKey === "url" ? "已复制" : "复制" }}</span>
              </button>
            </div>
          </div>

          <div class="wh-topbar-right">
            <n-button size="tiny" secondary @click="copyQuickCurl">
              <template #icon><n-icon><TerminalOutline /></n-icon></template>
              复制 cURL
            </n-button>
            <n-button size="tiny" type="primary" secondary :loading="sendingTest" @click="sendTestRequest">
              <template #icon><n-icon><FlashOutline /></n-icon></template>
              发测试请求
            </n-button>
            <n-switch
              :value="activeEndpoint.enabled"
              size="small"
              @update:value="toggleEndpointEnabled"
            >
              <template #checked>开启</template>
              <template #unchecked>暂停</template>
            </n-switch>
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

        <!-- Mode Switch Subbar -->
        <div class="wh-modebar">
          <div class="wh-mode-tabs">
            <button
              type="button"
              class="wh-mode-tab"
              :class="{ 'is-active': activeMode === 'inspect' }"
              @click="activeMode = 'inspect'"
            >
              <n-icon size="15"><PulseOutline /></n-icon>
              <span>实时抓包</span>
              <em>{{ requests.length }}</em>
            </button>
            <button
              type="button"
              class="wh-mode-tab"
              :class="{ 'is-active': activeMode === 'mock' }"
              @click="activeMode = 'mock'"
            >
              <n-icon size="15"><OptionsOutline /></n-icon>
              <span>Mock 规则与响应</span>
              <em>{{ draftRules.length }}</em>
            </button>
          </div>

          <div v-if="activeMode === 'inspect'" class="wh-mode-actions">
            <n-select
              v-model:value="methodFilter"
              size="tiny"
              class="wh-method-select"
              :options="METHOD_FILTER_OPTIONS"
            />
            <n-input
              v-model:value="searchQuery"
              size="tiny"
              clearable
              class="wh-req-search"
              placeholder="筛选路径、Body、IP…"
            >
              <template #prefix><n-icon size="13"><SearchOutline /></n-icon></template>
            </n-input>
            <n-popconfirm v-if="requests.length > 0" @positive-click="handleClearRequests">
              <template #trigger>
                <n-button size="tiny" quaternary type="error">
                  <template #icon><n-icon><TrashOutline /></n-icon></template>
                  清空
                </n-button>
              </template>
              确认清空当前端点的全部 {{ requests.length }} 条抓包记录？
            </n-popconfirm>
          </div>

          <div v-else class="wh-mode-actions">
            <span v-if="mockDirty" class="wh-dirty-pill">有未保存修改</span>
            <n-button size="tiny" secondary :disabled="!mockDirty" @click="resetMockDraft">撤销</n-button>
            <n-button size="tiny" type="primary" :loading="savingMock" :disabled="!mockDirty" @click="saveMockConfig">
              <template #icon><n-icon><SaveOutline /></n-icon></template>
              保存 Mock 配置
            </n-button>
          </div>
        </div>

        <!-- MODE 1: Live Request Inspector -->
        <div v-if="activeMode === 'inspect'" class="wh-inspector-split">
          <!-- Request Stream List -->
          <section class="wh-stream-col">
            <div v-if="loadingRequests && requests.length === 0" class="wh-pane-empty">
              <n-spin size="small" />
              <span>正在加载请求记录…</span>
            </div>

            <div v-else-if="filteredRequests.length === 0" class="wh-pane-empty">
              <n-icon size="28" class="wh-muted-icon"><RadioOutline /></n-icon>
              <strong>{{ requests.length === 0 ? "等待请求进入…" : "没有匹配的请求" }}</strong>
              <p>
                {{
                  requests.length === 0
                    ? "复制上方地址给回调方或终端执行 cURL，也可以直接点「发测试请求」体验实时抓包。"
                    : "尝试调整方法筛选或清空关键词。"
                }}
              </p>
            </div>

            <div v-else class="wh-req-list">
              <div
                v-for="req in filteredRequests"
                :key="req.id"
                class="wh-req-row"
                :class="{ 'is-selected': req.id === selectedRequestId }"
                @click="selectedRequestId = req.id"
              >
                <div class="wh-req-top">
                  <span class="wh-method-tag" :class="`m-${req.method.toLowerCase()}`">{{ req.method }}</span>
                  <span class="wh-req-path" :title="req.subpath + (req.queryString ? '?' + req.queryString : '')">
                    {{ req.subpath || "/" }}{{ req.queryString ? `?${req.queryString}` : "" }}
                  </span>
                  <span class="wh-status-pill" :class="statusClass(req.responseStatus)">{{ req.responseStatus }}</span>
                </div>
                <div class="wh-req-meta">
                  <span>{{ req.clientIp || "-" }}</span>
                  <span>·</span>
                  <span>{{ formatBytes(req.bodySize) }}</span>
                  <span v-if="req.matchedRuleName" class="wh-rule-chip">{{ req.matchedRuleName }}</span>
                  <span class="wh-req-time">{{ formatRelativeTime(req.createdAtMs) }}</span>
                </div>
              </div>
            </div>
          </section>

          <!-- Request Detail Inspector -->
          <section class="wh-detail-col">
            <div v-if="!selectedRequest" class="wh-pane-empty">
              <span>从左侧选择一条请求查看完整报文与 Mock 响应详情</span>
            </div>

            <div v-else class="wh-detail-inner">
              <header class="wh-detail-head">
                <div class="wh-detail-line">
                  <span class="wh-method-tag" :class="`m-${selectedRequest.method.toLowerCase()}`">
                    {{ selectedRequest.method }}
                  </span>
                  <code class="wh-detail-path">
                    {{ selectedRequest.path }}{{ selectedRequest.queryString ? `?${selectedRequest.queryString}` : "" }}
                  </code>
                </div>
                <div class="wh-detail-actions">
                  <n-button size="tiny" secondary @click="copyRequestAsCurl(selectedRequest)">
                    <template #icon><n-icon><TerminalOutline /></n-icon></template>
                    复制为 cURL
                  </n-button>
                  <n-popconfirm @positive-click="handleDeleteRequest(selectedRequest.id)">
                    <template #trigger>
                      <n-button size="tiny" quaternary type="error" title="删除此条记录">
                        <template #icon><n-icon><TrashOutline /></n-icon></template>
                      </n-button>
                    </template>
                    确认删除这条抓包记录？
                  </n-popconfirm>
                </div>
              </header>

              <div class="wh-detail-summary">
                <span><strong>状态：</strong><em class="wh-status-pill" :class="statusClass(selectedRequest.responseStatus)">{{ selectedRequest.responseStatus }}</em></span>
                <span><strong>来源 IP：</strong>{{ selectedRequest.clientIp || "-" }}</span>
                <span><strong>时间：</strong>{{ formatExactTime(selectedRequest.createdAtMs) }}</span>
                <span><strong>Body 大小：</strong>{{ formatBytes(selectedRequest.bodySize) }}</span>
                <span v-if="selectedRequest.responseDelayMs > 0"><strong>模拟延迟：</strong>{{ selectedRequest.responseDelayMs }} ms</span>
                <span v-if="selectedRequest.matchedRuleName"><strong>命中规则：</strong>{{ selectedRequest.matchedRuleName }}</span>
              </div>

              <div class="wh-detail-tabs">
                <button
                  type="button"
                  class="wh-subtab"
                  :class="{ 'is-active': detailTab === 'body' }"
                  @click="detailTab = 'body'"
                >
                  Body
                </button>
                <button
                  type="button"
                  class="wh-subtab"
                  :class="{ 'is-active': detailTab === 'headers' }"
                  @click="detailTab = 'headers'"
                >
                  Headers ({{ selectedRequest.headers.length }})
                </button>
                <button
                  type="button"
                  class="wh-subtab"
                  :class="{ 'is-active': detailTab === 'query' }"
                  @click="detailTab = 'query'"
                >
                  Query ({{ selectedRequest.queryParams.length }})
                </button>
                <button
                  type="button"
                  class="wh-subtab"
                  :class="{ 'is-active': detailTab === 'response' }"
                  @click="detailTab = 'response'"
                >
                  Mock 响应
                </button>
              </div>

              <!-- Body Tab -->
              <div v-if="detailTab === 'body'" class="wh-detail-panel">
                <div v-if="!selectedRequest.body" class="wh-sub-empty">此请求没有 Body 内容</div>
                <template v-else>
                  <div class="wh-body-toolbar">
                    <div class="wh-body-badges">
                      <span v-if="selectedRequest.contentType" class="wh-mini-pill">{{ selectedRequest.contentType }}</span>
                      <span v-if="selectedRequest.bodyIsBase64" class="wh-mini-pill is-warn">二进制 Base64</span>
                      <span v-if="canPrettyJson(selectedRequest.body)" class="wh-mini-pill is-json">JSON</span>
                    </div>
                    <div class="wh-body-btns">
                      <n-button
                        v-if="canPrettyJson(selectedRequest.body)"
                        size="tiny"
                        quaternary
                        @click="prettyBody = !prettyBody"
                      >
                        {{ prettyBody ? "查看原始" : "格式化 JSON" }}
                      </n-button>
                      <n-button size="tiny" secondary @click="copyText(selectedRequest.body)">
                        <template #icon><n-icon><CopyOutline /></n-icon></template>
                        复制 Body
                      </n-button>
                    </div>
                  </div>
                  <pre class="wh-code-block">{{ displayRequestBody }}</pre>
                </template>
              </div>

              <!-- Headers Tab -->
              <div v-else-if="detailTab === 'headers'" class="wh-detail-panel">
                <div v-if="selectedRequest.headers.length === 0" class="wh-sub-empty">无请求头</div>
                <table v-else class="wh-kv-table">
                  <tbody>
                    <tr v-for="(hdr, idx) in selectedRequest.headers" :key="`${hdr.key}-${idx}`">
                      <th>{{ hdr.key }}</th>
                      <td>
                        <code>{{ hdr.value }}</code>
                        <button type="button" class="wh-inline-copy" title="复制值" @click="copyText(hdr.value)">
                          <n-icon size="13"><CopyOutline /></n-icon>
                        </button>
                      </td>
                    </tr>
                  </tbody>
                </table>
              </div>

              <!-- Query Tab -->
              <div v-else-if="detailTab === 'query'" class="wh-detail-panel">
                <div v-if="selectedRequest.queryParams.length === 0" class="wh-sub-empty">无 Query 查询参数</div>
                <table v-else class="wh-kv-table">
                  <tbody>
                    <tr v-for="(qp, idx) in selectedRequest.queryParams" :key="`${qp.key}-${idx}`">
                      <th>{{ qp.key }}</th>
                      <td>
                        <code>{{ qp.value }}</code>
                        <button type="button" class="wh-inline-copy" title="复制值" @click="copyText(qp.value)">
                          <n-icon size="13"><CopyOutline /></n-icon>
                        </button>
                      </td>
                    </tr>
                  </tbody>
                </table>
              </div>

              <!-- Mock Response Tab -->
              <div v-else class="wh-detail-panel">
                <div class="wh-resp-meta">
                  <span>返回状态：<strong class="wh-status-pill" :class="statusClass(selectedRequest.responseStatus)">{{ selectedRequest.responseStatus }}</strong></span>
                  <span>匹配方式：<strong>{{ selectedRequest.matchedRuleName || "默认兜底响应" }}</strong></span>
                  <span v-if="selectedRequest.responseDelayMs > 0">延迟：<strong>{{ selectedRequest.responseDelayMs }} ms</strong></span>
                </div>
                <div v-if="selectedRequest.responseHeaders.length > 0" class="wh-resp-section">
                  <h4>自定义响应头</h4>
                  <table class="wh-kv-table">
                    <tbody>
                      <tr v-for="(hdr, idx) in selectedRequest.responseHeaders" :key="`${hdr.key}-${idx}`">
                        <th>{{ hdr.key }}</th>
                        <td><code>{{ hdr.value }}</code></td>
                      </tr>
                    </tbody>
                  </table>
                </div>
                <div class="wh-resp-section">
                  <div class="wh-body-toolbar">
                    <h4>返回 Body</h4>
                    <n-button v-if="selectedRequest.responseBody" size="tiny" secondary @click="copyText(selectedRequest.responseBody)">
                      <template #icon><n-icon><CopyOutline /></n-icon></template>
                      复制
                    </n-button>
                  </div>
                  <pre class="wh-code-block">{{ selectedRequest.responseBody || "(空响应体)" }}</pre>
                </div>
              </div>
            </div>
          </section>
        </div>

        <!-- MODE 2: Mock Server Rules & Default Response Editor -->
        <div v-else class="wh-mock-scroll">
          <div class="wh-mock-container">
            <!-- Section A: Endpoint Basics -->
            <section class="wh-card">
              <header class="wh-card-head">
                <h3>端点基础设置</h3>
              </header>
              <div class="wh-grid-3">
                <div class="wh-field">
                  <label>端点名称</label>
                  <n-input v-model:value="draftBase.name" size="small" placeholder="例如：订单服务 Mock" />
                </div>
                <div class="wh-field">
                  <label>路径 Slug（/hook/&lt;slug&gt;）</label>
                  <n-input v-model:value="draftBase.slug" size="small" placeholder="3~64 位字母数字短横线" />
                </div>
                <div class="wh-field">
                  <label>保留最近记录条数</label>
                  <n-input-number v-model:value="draftBase.maxRequests" size="small" :min="10" :max="1000" :show-button="false" />
                </div>
              </div>
              <div class="wh-switch-row">
                <n-switch v-model:value="draftBase.corsEnabled" size="small" />
                <span>自动放行 CORS 跨域（自动响应 OPTIONS 预检并注入 Access-Control-Allow-Origin）</span>
              </div>
            </section>

            <!-- Section B: Mock Routing Rules -->
            <section class="wh-card">
              <header class="wh-card-head">
                <div>
                  <h3>Mock 路由规则（按顺序匹配第一条命中的启用规则）</h3>
                  <small>路径匹配 /hook/{{ draftBase.slug }} 之后的子路径，支持精确匹配、<code>:id</code> 路径参数与 <code>*</code> 通配符</small>
                </div>
                <n-button size="small" type="primary" secondary @click="addMockRule">
                  <template #icon><n-icon><AddOutline /></n-icon></template>
                  新增规则
                </n-button>
              </header>

              <div v-if="draftRules.length === 0" class="wh-rules-empty">
                暂未配置自定义路由规则，所有请求将使用下方「默认兜底响应」。点击「新增规则」可为不同方法/路径返回定制 Mock 数据。
              </div>

              <div v-else class="wh-rules-list">
                <div
                  v-for="(rule, idx) in draftRules"
                  :key="rule.id"
                  class="wh-rule-card"
                  :class="{ 'is-disabled': !rule.enabled }"
                >
                  <div class="wh-rule-head">
                    <div class="wh-rule-head-left">
                      <n-switch v-model:value="rule.enabled" size="small" />
                      <n-input v-model:value="rule.name" size="tiny" class="wh-rule-name-input" placeholder="规则名称" />
                    </div>
                    <div class="wh-rule-head-right">
                      <n-button size="tiny" quaternary :disabled="idx === 0" title="上移优先级" @click="moveRule(idx, -1)">
                        <template #icon><n-icon><ArrowUpOutline /></n-icon></template>
                      </n-button>
                      <n-button size="tiny" quaternary :disabled="idx === draftRules.length - 1" title="下移优先级" @click="moveRule(idx, 1)">
                        <template #icon><n-icon><ArrowDownOutline /></n-icon></template>
                      </n-button>
                      <n-button size="tiny" quaternary type="error" title="删除规则" @click="removeRule(idx)">
                        <template #icon><n-icon><TrashOutline /></n-icon></template>
                      </n-button>
                    </div>
                  </div>

                  <div class="wh-rule-match-row">
                    <n-select v-model:value="rule.method" size="small" class="wh-rule-method" :options="RULE_METHOD_OPTIONS" />
                    <n-input v-model:value="rule.pathPattern" size="small" class="wh-rule-path" placeholder="子路径模式，如 /users/:id 或 /v1/*" />
                    <n-input-number v-model:value="rule.statusCode" size="small" class="wh-rule-status" :min="100" :max="599" :show-button="false">
                      <template #prefix>HTTP</template>
                    </n-input-number>
                    <n-input-number v-model:value="rule.delayMs" size="small" class="wh-rule-delay" :min="0" :max="15000" :show-button="false">
                      <template #suffix>ms</template>
                    </n-input-number>
                  </div>

                  <div class="wh-rule-ct-row">
                    <n-input v-model:value="rule.contentType" size="small" placeholder="Content-Type，如 application/json; charset=utf-8" />
                    <n-button size="tiny" secondary @click="rule.headers.push({ key: '', value: '' })">
                      + 响应头
                    </n-button>
                  </div>

                  <div v-if="rule.headers.length > 0" class="wh-kv-editor">
                    <div v-for="(h, hIdx) in rule.headers" :key="hIdx" class="wh-kv-edit-row">
                      <n-input v-model:value="h.key" size="tiny" placeholder="Header Key" />
                      <n-input v-model:value="h.value" size="tiny" placeholder="Header Value (支持 {{param.id}})" />
                      <n-button size="tiny" quaternary type="error" @click="rule.headers.splice(hIdx, 1)">×</n-button>
                    </div>
                  </div>

                  <div class="wh-field">
                    <div class="wh-tpl-bar">
                      <span>响应 Body</span>
                      <div class="wh-tpl-chips">
                        <button
                          v-for="v in TEMPLATE_VARS"
                          :key="v"
                          type="button"
                          class="wh-tpl-chip"
                          @click="rule.body += v"
                        >
                          {{ v }}
                        </button>
                      </div>
                    </div>
                    <textarea v-model="rule.body" class="wh-body-textarea" rows="4" placeholder='{"ok": true}' />
                  </div>
                </div>
              </div>
            </section>

            <!-- Section C: Default Fallback Response -->
            <section class="wh-card">
              <header class="wh-card-head">
                <div>
                  <h3>默认兜底响应</h3>
                  <small>当没有命中上方路由规则时，Mock Server 将返回以下响应（同样支持模板变量）</small>
                </div>
                <n-button size="tiny" secondary @click="draftBase.defaultHeaders.push({ key: '', value: '' })">
                  + 响应头
                </n-button>
              </header>

              <div class="wh-rule-match-row">
                <n-input-number v-model:value="draftBase.defaultStatus" size="small" class="wh-rule-status" :min="100" :max="599" :show-button="false">
                  <template #prefix>HTTP</template>
                </n-input-number>
                <n-input-number v-model:value="draftBase.defaultDelayMs" size="small" class="wh-rule-delay" :min="0" :max="15000" :show-button="false">
                  <template #suffix>ms</template>
                </n-input-number>
                <n-input v-model:value="draftBase.defaultContentType" size="small" class="wh-rule-path" placeholder="Content-Type" />
              </div>

              <div v-if="draftBase.defaultHeaders.length > 0" class="wh-kv-editor">
                <div v-for="(h, hIdx) in draftBase.defaultHeaders" :key="hIdx" class="wh-kv-edit-row">
                  <n-input v-model:value="h.key" size="tiny" placeholder="Header Key" />
                  <n-input v-model:value="h.value" size="tiny" placeholder="Header Value" />
                  <n-button size="tiny" quaternary type="error" @click="draftBase.defaultHeaders.splice(hIdx, 1)">×</n-button>
                </div>
              </div>

              <div class="wh-field">
                <div class="wh-tpl-bar">
                  <span>默认响应 Body</span>
                  <div class="wh-tpl-chips">
                    <button
                      v-for="v in TEMPLATE_VARS"
                      :key="v"
                      type="button"
                      class="wh-tpl-chip"
                      @click="draftBase.defaultBody += v"
                    >
                      {{ v }}
                    </button>
                  </div>
                </div>
                <textarea v-model="draftBase.defaultBody" class="wh-body-textarea" rows="5" />
              </div>
            </section>
          </div>
        </div>
      </template>
    </main>

    <!-- Create Endpoint Modal -->
    <n-modal v-model:show="createModalVisible" preset="card" class="wh-create-modal" title="新建 Webhook / Mock 端点" :bordered="false">
      <div class="wh-modal-form">
        <div class="wh-field">
          <label>端点名称（可选）</label>
          <n-input v-model:value="createDraft.name" placeholder="例如：微信支付回调、前端用户 API Mock" />
        </div>
        <div class="wh-field">
          <label>自定义路径 Slug（留空自动生成随机短链）</label>
          <n-input v-model:value="createDraft.slug" placeholder="例如：pay-callback（仅支持字母、数字、-、_）">
            <template #prefix>/hook/</template>
          </n-input>
        </div>
        <div class="wh-modal-actions">
          <n-button size="small" quaternary @click="createModalVisible = false">取消</n-button>
          <n-button size="small" type="primary" :loading="creatingEndpoint" @click="submitCreateEndpoint">
            创建端点
          </n-button>
        </div>
      </div>
    </n-modal>
  </div>
</template>

<script setup lang="ts">
import {
  AddOutline,
  ArrowDownOutline,
  ArrowUpOutline,
  CheckmarkOutline,
  ChevronBackOutline,
  CopyOutline,
  FlashOutline,
  HomeOutline,
  MenuOutline,
  OptionsOutline,
  PulseOutline,
  RadioOutline,
  SaveOutline,
  SearchOutline,
  TerminalOutline,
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
  useDialog,
  useMessage,
} from "naive-ui";
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import { RouterLink } from "vue-router";
import { writeClipboard } from "@/utils/clipboard";
import {
  clearWebhookRequests,
  createWebhookEndpoint,
  deleteWebhookEndpoint,
  deleteWebhookRequest,
  fetchWebhookEndpoints,
  fetchWebhookRequests,
  updateWebhookEndpoint,
  type WebhookCapturedRequest,
  type WebhookEndpoint,
  type WebhookKeyValue,
  type WebhookMockRule,
} from "@/api";

const METHOD_FILTER_OPTIONS = [
  { label: "全部方法", value: "ALL" },
  { label: "GET", value: "GET" },
  { label: "POST", value: "POST" },
  { label: "PUT", value: "PUT" },
  { label: "PATCH", value: "PATCH" },
  { label: "DELETE", value: "DELETE" },
  { label: "OPTIONS", value: "OPTIONS" },
];

const RULE_METHOD_OPTIONS = [
  { label: "ANY", value: "ANY" },
  { label: "GET", value: "GET" },
  { label: "POST", value: "POST" },
  { label: "PUT", value: "PUT" },
  { label: "PATCH", value: "PATCH" },
  { label: "DELETE", value: "DELETE" },
  { label: "OPTIONS", value: "OPTIONS" },
  { label: "HEAD", value: "HEAD" },
];

const TEMPLATE_VARS = [
  "{{method}}",
  "{{subpath}}",
  "{{param.id}}",
  "{{query.q}}",
  "{{header.user-agent}}",
  "{{clientIp}}",
  "{{isoTime}}",
  "{{uuid}}",
];

const message = useMessage();
const dialog = useDialog();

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

const endpoints = ref<WebhookEndpoint[]>([]);
const loadingEndpoints = ref(true);
const activeEndpointId = ref("");
const activeMode = ref<"inspect" | "mock">("inspect");

const requests = ref<WebhookCapturedRequest[]>([]);
const loadingRequests = ref(false);
const selectedRequestId = ref("");
const methodFilter = ref("ALL");
const searchQuery = ref("");
const detailTab = ref<"body" | "headers" | "query" | "response">("body");
const prettyBody = ref(true);

const sendingTest = ref(false);
const copiedKey = ref("");
let copiedTimer: number | undefined;

const createModalVisible = ref(false);
const creatingEndpoint = ref(false);
const createDraft = reactive({ name: "", slug: "" });

const savingMock = ref(false);
const draftBase = reactive({
  name: "",
  slug: "",
  corsEnabled: true,
  defaultStatus: 200,
  defaultDelayMs: 0,
  defaultContentType: "application/json; charset=utf-8",
  defaultHeaders: [] as WebhookKeyValue[],
  defaultBody: "",
  maxRequests: 200,
});
const draftRules = ref<WebhookMockRule[]>([]);
const mockSnapshotJson = ref("");

const nowTick = ref(Date.now());
let clockTimer: number | undefined;

const activeEndpoint = computed(() => endpoints.value.find((e) => e.id === activeEndpointId.value) ?? null);

const activeEndpointUrl = computed(() => {
  if (!activeEndpoint.value) return "";
  return `${window.location.origin}/hook/${activeEndpoint.value.slug}`;
});

const filteredRequests = computed(() => {
  const q = searchQuery.value.trim().toLowerCase();
  return requests.value.filter((r) => {
    if (methodFilter.value !== "ALL" && r.method !== methodFilter.value) return false;
    if (!q) return true;
    const hay = `${r.path} ${r.queryString} ${r.body} ${r.clientIp} ${r.matchedRuleName}`.toLowerCase();
    return hay.includes(q);
  });
});

const selectedRequest = computed(
  () => filteredRequests.value.find((r) => r.id === selectedRequestId.value) ?? null,
);

const displayRequestBody = computed(() => {
  const req = selectedRequest.value;
  if (!req || !req.body) return "";
  if (prettyBody.value && !req.bodyIsBase64) {
    try {
      const parsed = JSON.parse(req.body);
      return JSON.stringify(parsed, null, 2);
    } catch {
      // not JSON
    }
  }
  return req.body;
});

function serializeCurrentMockDraft(): string {
  return JSON.stringify({
    name: draftBase.name,
    slug: draftBase.slug,
    corsEnabled: draftBase.corsEnabled,
    defaultStatus: draftBase.defaultStatus,
    defaultDelayMs: draftBase.defaultDelayMs,
    defaultContentType: draftBase.defaultContentType,
    defaultHeaders: draftBase.defaultHeaders,
    defaultBody: draftBase.defaultBody,
    maxRequests: draftBase.maxRequests,
    rules: draftRules.value,
  });
}

const mockDirty = computed(() => {
  if (!activeEndpoint.value) return false;
  return serializeCurrentMockDraft() !== mockSnapshotJson.value;
});

function syncDraftFromEndpoint(ep: WebhookEndpoint | null) {
  if (!ep) return;
  draftBase.name = ep.name;
  draftBase.slug = ep.slug;
  draftBase.corsEnabled = ep.corsEnabled;
  draftBase.defaultStatus = ep.defaultStatus;
  draftBase.defaultDelayMs = ep.defaultDelayMs;
  draftBase.defaultContentType = ep.defaultContentType;
  draftBase.defaultHeaders = (ep.defaultHeaders || []).map((h) => ({ ...h }));
  draftBase.defaultBody = ep.defaultBody || "";
  draftBase.maxRequests = ep.maxRequests || 200;
  draftRules.value = (ep.rules || []).map((r) => ({
    ...r,
    headers: (r.headers || []).map((h) => ({ ...h })),
  }));
  mockSnapshotJson.value = serializeCurrentMockDraft();
}

function resetMockDraft() {
  syncDraftFromEndpoint(activeEndpoint.value);
}

async function loadEndpoints(preserveSelection = true) {
  loadingEndpoints.value = true;
  try {
    const res = await fetchWebhookEndpoints();
    endpoints.value = res.endpoints || [];
    if (preserveSelection && activeEndpointId.value && endpoints.value.some((e) => e.id === activeEndpointId.value)) {
      syncDraftFromEndpoint(activeEndpoint.value);
    } else if (endpoints.value.length > 0) {
      await selectEndpoint(endpoints.value[0].id);
    } else {
      activeEndpointId.value = "";
      requests.value = [];
      selectedRequestId.value = "";
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "加载端点列表失败");
  } finally {
    loadingEndpoints.value = false;
  }
}

async function selectEndpoint(id: string, force = false) {
  if (id === activeEndpointId.value && !force) {
    if (isMobile.value) showSidebar.value = false;
    return;
  }
  const proceed = async () => {
    activeEndpointId.value = id;
    if (isMobile.value) showSidebar.value = false;
    syncDraftFromEndpoint(activeEndpoint.value);
    await loadRequests(id);
  };
  if (!force && mockDirty.value) {
    dialog.warning({
      title: "未保存的 Mock 配置",
      content: "当前端点的 Mock 规则有未保存修改，切换端点将丢弃这些修改，确定继续吗？",
      positiveText: "放弃修改并切换",
      negativeText: "取消",
      onPositiveClick: () => {
        void proceed();
      },
    });
    return;
  }
  await proceed();
}

async function loadRequests(endpointId: string) {
  if (!endpointId) return;
  loadingRequests.value = true;
  try {
    const res = await fetchWebhookRequests(endpointId);
    requests.value = res.requests || [];
    selectedRequestId.value = requests.value[0]?.id || "";
  } catch (error) {
    message.error(error instanceof Error ? error.message : "加载抓包记录失败");
  } finally {
    loadingRequests.value = false;
  }
}

function openCreateModal() {
  createDraft.name = "";
  createDraft.slug = "";
  createModalVisible.value = true;
}

async function quickCreateEndpoint() {
  creatingEndpoint.value = true;
  try {
    const res = await createWebhookEndpoint({});
    if (res.endpoint) {
      upsertEndpoint(res.endpoint);
      await selectEndpoint(res.endpoint.id, true);
      message.success(`已创建端点 /hook/${res.endpoint.slug}`);
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "创建失败");
  } finally {
    creatingEndpoint.value = false;
  }
}

async function submitCreateEndpoint() {
  creatingEndpoint.value = true;
  try {
    const res = await createWebhookEndpoint({
      name: createDraft.name.trim() || undefined,
      slug: createDraft.slug.trim() || undefined,
    });
    createModalVisible.value = false;
    if (res.endpoint) {
      upsertEndpoint(res.endpoint);
      await selectEndpoint(res.endpoint.id, true);
      message.success(`已创建端点 /hook/${res.endpoint.slug}`);
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "创建失败");
  } finally {
    creatingEndpoint.value = false;
  }
}

function upsertEndpoint(ep: WebhookEndpoint) {
  const idx = endpoints.value.findIndex((e) => e.id === ep.id);
  if (idx >= 0) {
    endpoints.value[idx] = ep;
  } else {
    endpoints.value = [ep, ...endpoints.value];
  }
}

async function handleDeleteEndpoint(id: string) {
  try {
    await deleteWebhookEndpoint(id);
    endpoints.value = endpoints.value.filter((e) => e.id !== id);
    if (activeEndpointId.value === id) {
      if (endpoints.value.length > 0) {
        await selectEndpoint(endpoints.value[0].id, true);
      } else {
        activeEndpointId.value = "";
        requests.value = [];
        selectedRequestId.value = "";
      }
    }
    message.success("端点已删除");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "删除失败");
  }
}

async function toggleEndpointEnabled(nextEnabled: boolean) {
  if (!activeEndpoint.value) return;
  try {
    const res = await updateWebhookEndpoint(activeEndpoint.value.id, { enabled: nextEnabled });
    if (res.endpoint) upsertEndpoint(res.endpoint);
    message.success(nextEnabled ? "端点已开启监听" : "端点已暂停");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "更新状态失败");
  }
}

async function saveMockConfig() {
  if (!activeEndpoint.value || savingMock.value) return;
  savingMock.value = true;
  try {
    const res = await updateWebhookEndpoint(activeEndpoint.value.id, {
      name: draftBase.name.trim(),
      slug: draftBase.slug.trim(),
      corsEnabled: draftBase.corsEnabled,
      defaultStatus: draftBase.defaultStatus,
      defaultDelayMs: draftBase.defaultDelayMs,
      defaultContentType: draftBase.defaultContentType.trim(),
      defaultHeaders: draftBase.defaultHeaders.filter((h) => h.key.trim()),
      defaultBody: draftBase.defaultBody,
      maxRequests: draftBase.maxRequests,
      rules: draftRules.value.map((r) => ({
        ...r,
        headers: r.headers.filter((h) => h.key.trim()),
      })),
    });
    if (res.endpoint) {
      upsertEndpoint(res.endpoint);
      syncDraftFromEndpoint(res.endpoint);
    }
    message.success("Mock 配置已保存并实时生效");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "保存失败");
  } finally {
    savingMock.value = false;
  }
}

function addMockRule() {
  draftRules.value.push({
    id: `rule-${Date.now().toString(36)}`,
    name: `规则 ${draftRules.value.length + 1}`,
    enabled: true,
    method: "GET",
    pathPattern: "/items/:id",
    statusCode: 200,
    delayMs: 0,
    contentType: "application/json; charset=utf-8",
    headers: [],
    body: '{\n  "ok": true,\n  "id": "{{param.id}}",\n  "time": "{{isoTime}}"\n}',
  });
}

function moveRule(idx: number, delta: number) {
  const target = idx + delta;
  if (target < 0 || target >= draftRules.value.length) return;
  const copy = [...draftRules.value];
  const [item] = copy.splice(idx, 1);
  copy.splice(target, 0, item);
  draftRules.value = copy;
}

function removeRule(idx: number) {
  draftRules.value.splice(idx, 1);
}

async function handleClearRequests() {
  if (!activeEndpoint.value) return;
  try {
    await clearWebhookRequests(activeEndpoint.value.id);
    requests.value = [];
    selectedRequestId.value = "";
    activeEndpoint.value.requestCount = 0;
    message.success("已清空抓包记录");
  } catch (error) {
    message.error(error instanceof Error ? error.message : "清空失败");
  }
}

async function handleDeleteRequest(id: string) {
  try {
    await deleteWebhookRequest(id);
    requests.value = requests.value.filter((r) => r.id !== id);
    if (selectedRequestId.value === id) {
      selectedRequestId.value = filteredRequests.value[0]?.id || "";
    }
    if (activeEndpoint.value && activeEndpoint.value.requestCount > 0) {
      activeEndpoint.value.requestCount -= 1;
    }
  } catch (error) {
    message.error(error instanceof Error ? error.message : "删除失败");
  }
}

async function sendTestRequest() {
  if (!activeEndpoint.value || sendingTest.value) return;
  sendingTest.value = true;
  try {
    const resp = await fetch(`${activeEndpointUrl.value}/test-event?from=space-station`, {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        "X-Demo-Trigger": "webhook-ui",
      },
      body: JSON.stringify({
        event: "ping",
        message: "Hello from Space Station Webhook Inspector",
        sentAt: new Date().toISOString(),
      }),
    });
    activeMode.value = "inspect";
    message.success(`测试请求已发送，Mock 返回 HTTP ${resp.status}`);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "发送测试请求失败");
  } finally {
    sendingTest.value = false;
  }
}

async function copyText(text: string): Promise<boolean> {
  const ok = await writeClipboard(text);
  if (ok) {
    message.success("已复制到剪贴板");
  } else {
    message.error("复制失败，请手动复制");
  }
  return ok;
}

async function copyWithFeedback(text: string, key: string) {
  const ok = await copyText(text);
  if (!ok) return;
  copiedKey.value = key;
  if (copiedTimer !== undefined) window.clearTimeout(copiedTimer);
  copiedTimer = window.setTimeout(() => {
    if (copiedKey.value === key) copiedKey.value = "";
  }, 1500);
}

function copyQuickCurl() {
  if (!activeEndpointUrl.value) return;
  const insecureFlag = window.location.protocol === "https:" ? "-k " : "";
  const cmd = `curl ${insecureFlag}-X POST '${activeEndpointUrl.value}/callback?env=dev' \\\n  -H 'Content-Type: application/json' \\\n  -d '{"event":"order.paid","id":1001}'`;
  void copyText(cmd);
}

function copyRequestAsCurl(req: WebhookCapturedRequest) {
  const url = `${window.location.origin}${req.path}${req.queryString ? `?${req.queryString}` : ""}`;
  const insecureFlag = window.location.protocol === "https:" ? "-k " : "";
  const lines = [`curl ${insecureFlag}-X ${req.method} '${url.replace(/'/g, "'\\''")}'`];
  const skipHeaders = new Set(["host", "content-length", "connection", "accept-encoding"]);
  for (const h of req.headers) {
    if (skipHeaders.has(h.key.toLowerCase())) continue;
    lines.push(`  -H '${h.key}: ${h.value.replace(/'/g, "'\\''")}'`);
  }
  if (req.body && !req.bodyIsBase64) {
    lines.push(`  --data-raw '${req.body.replace(/'/g, "'\\''")}'`);
  }
  void copyText(lines.join(" \\\n"));
}

function connectWebSocket() {
  if (unmounted) return;
  cleanupWebSocket();

  const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  const socket = new WebSocket(`${protocol}//${window.location.host}/api/tools/webhook/ws`);
  ws = socket;

  socket.onopen = () => {
    wsConnected.value = true;
    const wasReconnect = reconnectAttempt > 0;
    reconnectAttempt = 0;
    if (wasReconnect && activeEndpointId.value) {
      void loadRequests(activeEndpointId.value);
    }
    wsPingTimer = window.setInterval(() => {
      if (socket.readyState === WebSocket.OPEN) socket.send("ping");
    }, 25000);
  };

  socket.onmessage = (event) => {
    try {
      const msg = JSON.parse(String(event.data || "{}"));
      if (msg.type === "captured" && msg.request) {
        const req = msg.request as WebhookCapturedRequest;
        const ep = endpoints.value.find((e) => e.id === req.endpointId);
        if (ep) {
          ep.requestCount = Math.min(ep.maxRequests || 200, (ep.requestCount || 0) + 1);
        }
        if (req.endpointId === activeEndpointId.value) {
          if (!requests.value.some((r) => r.id === req.id)) {
            requests.value = [req, ...requests.value].slice(0, ep?.maxRequests || 200);
            if (!selectedRequestId.value || requests.value[1]?.id === selectedRequestId.value) {
              selectedRequestId.value = req.id;
            }
          }
        }
      } else if (msg.type === "endpoint_saved" && msg.endpoint) {
        const ep = msg.endpoint as WebhookEndpoint;
        upsertEndpoint(ep);
        if (ep.id === activeEndpointId.value && !mockDirty.value) {
          syncDraftFromEndpoint(ep);
        }
      } else if (msg.type === "endpoint_deleted" && msg.id) {
        endpoints.value = endpoints.value.filter((e) => e.id !== msg.id);
        if (activeEndpointId.value === msg.id) {
          if (endpoints.value.length > 0) {
            void selectEndpoint(endpoints.value[0].id, true);
          } else {
            activeEndpointId.value = "";
            requests.value = [];
            selectedRequestId.value = "";
          }
        }
      } else if (msg.type === "requests_cleared" && msg.endpointId) {
        const ep = endpoints.value.find((e) => e.id === msg.endpointId);
        if (ep) ep.requestCount = 0;
        if (msg.endpointId === activeEndpointId.value) {
          requests.value = [];
          selectedRequestId.value = "";
        }
      } else if (msg.type === "request_deleted" && msg.id) {
        const wasPresentLocally = msg.endpointId === activeEndpointId.value && requests.value.some((r) => r.id === msg.id);
        const ep = endpoints.value.find((e) => e.id === msg.endpointId);
        if (ep && ep.requestCount > 0 && (msg.endpointId !== activeEndpointId.value || wasPresentLocally)) {
          ep.requestCount -= 1;
        }
        if (msg.endpointId === activeEndpointId.value) {
          requests.value = requests.value.filter((r) => r.id !== msg.id);
          if (selectedRequestId.value === msg.id) {
            selectedRequestId.value = filteredRequests.value[0]?.id || "";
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

  socket.onerror = () => {
    socket.close();
  };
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

function canPrettyJson(text: string): boolean {
  const t = text.trim();
  if (!t || (t[0] !== "{" && t[0] !== "[")) return false;
  try {
    JSON.parse(t);
    return true;
  } catch {
    return false;
  }
}

function statusClass(code: number): string {
  if (code >= 200 && code < 300) return "s-2xx";
  if (code >= 300 && code < 400) return "s-3xx";
  if (code >= 400 && code < 500) return "s-4xx";
  return "s-5xx";
}

function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return "0 B";
  const units = ["B", "KB", "MB"];
  let v = bytes;
  let i = 0;
  while (v >= 1024 && i < units.length - 1) {
    v /= 1024;
    i += 1;
  }
  return `${v >= 100 || i === 0 ? v.toFixed(0) : v.toFixed(1)} ${units[i]}`;
}

function formatRelativeTime(tsMs: number): string {
  const diff = Math.max(0, Math.floor((nowTick.value - tsMs) / 1000));
  if (diff < 5) return "刚刚";
  if (diff < 60) return `${diff}s 前`;
  const min = Math.floor(diff / 60);
  if (min < 60) return `${min}m 前`;
  const hr = Math.floor(min / 60);
  if (hr < 24) return `${hr}h 前`;
  return new Date(tsMs).toLocaleDateString();
}

function formatExactTime(tsMs: number): string {
  return new Date(tsMs).toLocaleString();
}

watch(filteredRequests, (next) => {
  if (!next.some((r) => r.id === selectedRequestId.value)) {
    selectedRequestId.value = next[0]?.id || "";
  }
});

function handleMobileChange(event: MediaQueryListEvent) {
  isMobile.value = event.matches;
  if (!event.matches) showSidebar.value = false;
}

onMounted(() => {
  mobileMql = window.matchMedia("(max-width: 900px)");
  isMobile.value = mobileMql.matches;
  mobileMql.addEventListener("change", handleMobileChange);
  void loadEndpoints(false);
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
  if (copiedTimer !== undefined) window.clearTimeout(copiedTimer);
});
</script>

<style scoped>
.wh-workspace {
  position: relative;
  display: flex;
  width: 100%;
  height: 100dvh;
  padding-top: env(safe-area-inset-top, 0px);
  background: #ffffff;
  color: #172632;
  overflow: hidden;
}

.wh-backdrop {
  position: fixed;
  inset: 0;
  z-index: 40;
  background: rgba(15, 23, 42, 0.36);
}

/* Sidebar */
.wh-sidebar {
  width: 252px;
  flex: 0 0 252px;
  display: flex;
  flex-direction: column;
  background: #ffffff;
  border-right: 1px solid #e2e8f0;
  z-index: 50;
}

.wh-workspace.is-mobile .wh-sidebar {
  position: fixed;
  top: 0;
  bottom: 0;
  left: 0;
  padding-top: env(safe-area-inset-top, 0px);
  transform: translateX(-100%);
  transition: transform 180ms ease;
}

.wh-workspace.is-mobile .wh-sidebar.is-open {
  transform: translateX(0);
}

.wh-sidebar-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 12px 12px 10px;
  border-bottom: 1px solid #eef2f6;
}

.wh-home-link {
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

.wh-home-link:hover {
  background: #f1f5f9;
  color: #0f172a;
}

.wh-brand-right {
  display: inline-flex;
  align-items: center;
  gap: 8px;
}

.wh-ws-dot {
  width: 8px;
  height: 8px;
  border-radius: 50%;
}

.wh-ws-dot.is-on {
  background: #16a34a;
  box-shadow: 0 0 0 3px rgba(22, 163, 74, 0.18);
}

.wh-ws-dot.is-off {
  background: #d97706;
}

.wh-sidebar-title {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 10px 14px 6px;
  font-size: 12px;
  color: #64748b;
}

.wh-sidebar-title strong {
  font-weight: 700;
  color: #334155;
}

.wh-sidebar-empty {
  padding: 28px 14px;
  text-align: center;
  color: #64748b;
  font-size: 13px;
  display: grid;
  justify-items: center;
  gap: 10px;
}

.wh-ep-list {
  flex: 1;
  overflow-y: auto;
  padding: 4px 8px 12px;
  display: grid;
  align-content: start;
  gap: 4px;
}

.wh-ep-item {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 6px;
  padding: 9px 10px;
  border-radius: 9px;
  border: 1px solid transparent;
  cursor: pointer;
  transition: 120ms ease;
}

.wh-ep-item:hover {
  background: #f8fafc;
}

.wh-ep-item.is-active {
  background: #eff6ff;
  border-color: rgba(37, 99, 235, 0.28);
}

.wh-ep-item.is-paused {
  opacity: 0.72;
}

.wh-ep-main {
  min-width: 0;
  flex: 1;
  display: grid;
  gap: 2px;
}

.wh-ep-name-row {
  display: flex;
  align-items: center;
  gap: 6px;
  min-width: 0;
}

.wh-ep-name-row strong {
  font-size: 13px;
  color: #1e293b;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.wh-ep-dot {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  flex: 0 0 auto;
}

.wh-ep-dot.is-on {
  background: #16a34a;
}

.wh-ep-dot.is-off {
  background: #94a3b8;
}

.wh-ep-count {
  margin-left: auto;
  padding: 0 6px;
  border-radius: 999px;
  background: rgba(15, 23, 42, 0.07);
  color: #475569;
  font-size: 11px;
  font-weight: 600;
}

.wh-ep-slug {
  font-size: 11.5px;
  color: #64748b;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.wh-ep-del {
  opacity: 0;
  width: 24px;
  height: 24px;
  display: grid;
  place-items: center;
  border: 0;
  border-radius: 6px;
  background: transparent;
  color: #94a3b8;
  cursor: pointer;
}

.wh-ep-item:hover .wh-ep-del,
.wh-ep-item.is-active .wh-ep-del {
  opacity: 1;
}

.wh-ep-del:hover {
  background: rgba(239, 68, 68, 0.1);
  color: #dc2626;
}

/* Main Area */
.wh-main {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
  background: #f1f5f9;
}

.wh-empty-bar-title {
  font-size: 14.5px;
  color: #0f172a;
}

.wh-welcome {
  flex: 1;
  display: grid;
  place-items: center;
  padding: 24px;
}

.wh-welcome-card {
  max-width: 520px;
  padding: 32px;
  border-radius: 16px;
  border: 1px solid #e2e8f0;
  background: #ffffff;
  text-align: center;
  display: grid;
  justify-items: center;
  gap: 12px;
  box-shadow: 0 12px 32px rgba(15, 23, 42, 0.06);
}

.wh-welcome-icon {
  color: #2563eb;
}

.wh-welcome-card h2 {
  margin: 0;
  font-size: 20px;
  color: #0f172a;
}

.wh-welcome-card p {
  margin: 0;
  font-size: 13.5px;
  color: #526577;
  line-height: 1.65;
}

.wh-welcome-card code {
  padding: 1px 6px;
  border-radius: 5px;
  background: #eff6ff;
  color: #1d4ed8;
}

.wh-welcome-actions {
  display: flex;
  gap: 10px;
  flex-wrap: wrap;
  justify-content: center;
  margin-top: 6px;
}

/* Top Endpoint Bar */
.wh-topbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
  padding: 10px 14px;
  background: #ffffff;
  border-bottom: 1px solid #e2e8f0;
}

.wh-topbar-left,
.wh-topbar-right {
  display: flex;
  align-items: center;
  gap: 8px;
  min-width: 0;
  flex-wrap: wrap;
}

.wh-topbar-left {
  flex: 1;
}

.wh-icon-btn {
  width: 30px;
  height: 30px;
  display: grid;
  place-items: center;
  border: 1px solid #dbe4ee;
  border-radius: 7px;
  background: #f8fafc;
  color: #334155;
  cursor: pointer;
}

.wh-url-box {
  display: flex;
  align-items: center;
  gap: 8px;
  min-width: 0;
  max-width: 100%;
  padding: 4px 6px 4px 8px;
  border-radius: 9px;
  border: 1px solid #dbe4ee;
  background: #f8fafc;
}

.wh-url-badge {
  padding: 1px 7px;
  border-radius: 999px;
  font-size: 11px;
  font-weight: 700;
  flex: 0 0 auto;
}

.wh-url-badge.is-on {
  background: rgba(22, 163, 74, 0.14);
  color: #15803d;
}

.wh-url-badge.is-off {
  background: rgba(100, 116, 139, 0.16);
  color: #475569;
}

.wh-url-code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12.5px;
  color: #0f172a;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.wh-url-copy {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 3px 8px;
  border: 0;
  border-radius: 6px;
  background: #2563eb;
  color: #ffffff;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
  flex: 0 0 auto;
}

.wh-url-copy.is-done {
  background: #16a34a;
}

/* Mode Bar */
.wh-modebar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
  padding: 7px 14px;
  background: #f8fafc;
  border-bottom: 1px solid #e2e8f0;
}

.wh-mode-tabs {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 3px;
  border-radius: 9px;
  background: #e9eff5;
}

.wh-mode-tab {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 4px 12px;
  border: 0;
  border-radius: 7px;
  background: transparent;
  color: #475569;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
}

.wh-mode-tab.is-active {
  background: #ffffff;
  color: #0f172a;
  box-shadow: 0 1px 3px rgba(15, 23, 42, 0.08);
}

.wh-mode-tab em {
  font-style: normal;
  padding: 0 5px;
  border-radius: 999px;
  background: rgba(37, 99, 235, 0.1);
  color: #1d4ed8;
  font-size: 11px;
}

.wh-mode-actions {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.wh-method-select {
  width: 108px;
}

.wh-req-search {
  width: 190px;
}

.wh-dirty-pill {
  padding: 2px 8px;
  border-radius: 999px;
  background: rgba(217, 119, 6, 0.14);
  color: #b45309;
  font-size: 11.5px;
  font-weight: 600;
}

/* Inspector Split */
.wh-inspector-split {
  flex: 1;
  min-height: 0;
  display: grid;
  grid-template-columns: 340px minmax(0, 1fr);
}

.wh-stream-col {
  border-right: 1px solid #e2e8f0;
  background: #ffffff;
  overflow-y: auto;
}

.wh-detail-col {
  background: #f8fafc;
  overflow-y: auto;
}

.wh-pane-empty {
  height: 100%;
  min-height: 220px;
  padding: 32px 20px;
  display: grid;
  place-content: center;
  justify-items: center;
  gap: 8px;
  color: #64748b;
  text-align: center;
  font-size: 13px;
}

.wh-pane-empty p {
  margin: 0;
  max-width: 280px;
  line-height: 1.55;
}

.wh-muted-icon {
  color: #94a3b8;
}

.wh-req-list {
  display: grid;
}

.wh-req-row {
  display: grid;
  gap: 5px;
  padding: 10px 12px;
  border-bottom: 1px solid #f1f5f9;
  cursor: pointer;
  transition: background 100ms ease;
}

.wh-req-row:hover {
  background: #f8fafc;
}

.wh-req-row.is-selected {
  background: #eff6ff;
  box-shadow: inset 3px 0 0 #2563eb;
}

.wh-req-top {
  display: flex;
  align-items: center;
  gap: 7px;
  min-width: 0;
}

.wh-method-tag {
  padding: 1px 6px;
  border-radius: 5px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11px;
  font-weight: 700;
  flex: 0 0 auto;
}

.wh-method-tag.m-get { background: rgba(22, 163, 74, 0.13); color: #15803d; }
.wh-method-tag.m-post { background: rgba(37, 99, 235, 0.13); color: #1d4ed8; }
.wh-method-tag.m-put { background: rgba(217, 119, 6, 0.14); color: #b45309; }
.wh-method-tag.m-patch { background: rgba(124, 58, 237, 0.13); color: #6d28d9; }
.wh-method-tag.m-delete { background: rgba(220, 38, 38, 0.13); color: #b91c1c; }
.wh-method-tag.m-options,
.wh-method-tag.m-head { background: rgba(100, 116, 139, 0.14); color: #475569; }

.wh-req-path {
  flex: 1;
  min-width: 0;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12.5px;
  color: #1e293b;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.wh-status-pill {
  padding: 0 6px;
  border-radius: 5px;
  font-style: normal;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11px;
  font-weight: 700;
}

.wh-status-pill.s-2xx { background: rgba(22, 163, 74, 0.13); color: #15803d; }
.wh-status-pill.s-3xx { background: rgba(37, 99, 235, 0.13); color: #1d4ed8; }
.wh-status-pill.s-4xx { background: rgba(217, 119, 6, 0.15); color: #b45309; }
.wh-status-pill.s-5xx { background: rgba(220, 38, 38, 0.15); color: #b91c1c; }

.wh-req-meta {
  display: flex;
  align-items: center;
  gap: 5px;
  font-size: 11.5px;
  color: #64748b;
  flex-wrap: wrap;
}

.wh-rule-chip {
  padding: 0 5px;
  border-radius: 4px;
  background: rgba(15, 118, 110, 0.1);
  color: #0f766e;
  font-size: 10.5px;
  font-weight: 600;
}

.wh-req-time {
  margin-left: auto;
}

/* Detail Inspector */
.wh-detail-inner {
  padding: 14px 16px 24px;
  display: grid;
  gap: 12px;
}

.wh-detail-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
  padding: 10px 12px;
  border-radius: 10px;
  background: #ffffff;
  border: 1px solid #e2e8f0;
}

.wh-detail-line {
  display: flex;
  align-items: center;
  gap: 8px;
  min-width: 0;
  flex: 1;
}

.wh-detail-path {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 13px;
  color: #0f172a;
  word-break: break-all;
}

.wh-detail-actions {
  display: flex;
  align-items: center;
  gap: 6px;
}

.wh-detail-summary {
  display: flex;
  flex-wrap: wrap;
  gap: 12px;
  padding: 8px 12px;
  border-radius: 9px;
  background: #ffffff;
  border: 1px solid #e2e8f0;
  font-size: 12px;
  color: #475569;
}

.wh-detail-summary strong {
  color: #64748b;
  font-weight: 600;
}

.wh-detail-tabs {
  display: flex;
  align-items: center;
  gap: 6px;
  border-bottom: 1px solid #e2e8f0;
  padding-bottom: 6px;
  overflow-x: auto;
  scrollbar-width: none;
}

.wh-detail-tabs::-webkit-scrollbar {
  display: none;
}

.wh-subtab {
  padding: 5px 12px;
  border: 0;
  border-radius: 7px;
  background: transparent;
  color: #475569;
  font-size: 12.5px;
  font-weight: 600;
  cursor: pointer;
  white-space: nowrap;
  flex-shrink: 0;
}

.wh-subtab.is-active {
  background: #2563eb;
  color: #ffffff;
}

.wh-detail-panel {
  display: grid;
  gap: 10px;
  padding: 12px;
  border-radius: 10px;
  background: #ffffff;
  border: 1px solid #e2e8f0;
}

.wh-sub-empty {
  padding: 24px 12px;
  text-align: center;
  color: #94a3b8;
  font-size: 13px;
}

.wh-body-toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
}

.wh-body-toolbar h4 {
  margin: 0;
  font-size: 13px;
  color: #334155;
}

.wh-body-badges,
.wh-body-btns {
  display: flex;
  align-items: center;
  gap: 6px;
}

.wh-mini-pill {
  padding: 1px 7px;
  border-radius: 5px;
  background: #f1f5f9;
  color: #475569;
  font-size: 11px;
  font-weight: 600;
}

.wh-mini-pill.is-json {
  background: rgba(37, 99, 235, 0.1);
  color: #1d4ed8;
}

.wh-mini-pill.is-warn {
  background: rgba(217, 119, 6, 0.14);
  color: #b45309;
}

.wh-code-block {
  margin: 0;
  padding: 12px;
  border-radius: 8px;
  background: #0f172a;
  color: #e2e8f0;
  font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  font-size: 12.5px;
  line-height: 1.6;
  white-space: pre-wrap;
  word-break: break-word;
  max-height: 55dvh;
  overflow: auto;
}

.wh-kv-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 12.5px;
}

.wh-kv-table tr {
  border-bottom: 1px solid #f1f5f9;
}

.wh-kv-table tr:last-child {
  border-bottom: 0;
}

.wh-kv-table th {
  width: 210px;
  padding: 7px 10px 7px 4px;
  text-align: left;
  font-weight: 600;
  color: #475569;
  vertical-align: top;
  word-break: break-word;
}

.wh-kv-table td {
  padding: 7px 4px;
  color: #0f172a;
  word-break: break-all;
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 8px;
}

.wh-kv-table code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}

.wh-inline-copy {
  opacity: 0.4;
  border: 0;
  background: transparent;
  color: #475569;
  cursor: pointer;
  flex: 0 0 auto;
}

.wh-kv-table tr:hover .wh-inline-copy {
  opacity: 1;
}

.wh-resp-meta {
  display: flex;
  flex-wrap: wrap;
  gap: 14px;
  font-size: 12.5px;
  color: #475569;
}

.wh-resp-section {
  display: grid;
  gap: 6px;
}

.wh-resp-section h4 {
  margin: 0;
  font-size: 12.5px;
  color: #475569;
}

/* Mock Config Editor */
.wh-mock-scroll {
  flex: 1;
  overflow-y: auto;
  padding: 16px;
}

.wh-mock-container {
  max-width: 960px;
  margin: 0 auto;
  display: grid;
  gap: 14px;
}

.wh-card {
  padding: 16px 18px;
  border-radius: 12px;
  border: 1px solid #e2e8f0;
  background: #ffffff;
  display: grid;
  gap: 12px;
}

.wh-card-head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
}

.wh-card-head h3 {
  margin: 0;
  font-size: 14.5px;
  color: #0f172a;
}

.wh-card-head small {
  display: block;
  margin-top: 2px;
  font-size: 12px;
  color: #64748b;
}

.wh-grid-3 {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 12px;
}

.wh-field {
  display: grid;
  gap: 5px;
  min-width: 0;
}

.wh-field label {
  font-size: 12px;
  font-weight: 600;
  color: #475569;
}

.wh-switch-row {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12.5px;
  color: #334155;
}

.wh-rules-empty {
  padding: 20px;
  border-radius: 9px;
  border: 1px dashed #cbd5e1;
  background: #f8fafc;
  color: #64748b;
  font-size: 13px;
  text-align: center;
}

.wh-rules-list {
  display: grid;
  gap: 12px;
}

.wh-rule-card {
  display: grid;
  gap: 10px;
  padding: 12px 14px;
  border-radius: 10px;
  border: 1px solid #dbe4ee;
  background: #fafcff;
}

.wh-rule-card.is-disabled {
  opacity: 0.62;
}

.wh-rule-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
}

.wh-rule-head-left,
.wh-rule-head-right {
  display: flex;
  align-items: center;
  gap: 6px;
}

.wh-rule-head-left {
  flex: 1;
  min-width: 0;
}

.wh-rule-name-input {
  width: 200px;
  max-width: 100%;
}

.wh-rule-match-row {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}

.wh-rule-method {
  width: 100px;
}

.wh-rule-path {
  flex: 1;
  min-width: 180px;
}

.wh-rule-status {
  width: 122px;
}

.wh-rule-delay {
  width: 112px;
}

.wh-rule-ct-row {
  display: flex;
  align-items: center;
  gap: 8px;
}

.wh-kv-editor {
  display: grid;
  gap: 6px;
}

.wh-kv-edit-row {
  display: grid;
  grid-template-columns: 1fr 1.5fr auto;
  gap: 6px;
  align-items: center;
}

.wh-tpl-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  flex-wrap: wrap;
  font-size: 12px;
  font-weight: 600;
  color: #475569;
}

.wh-tpl-chips {
  display: flex;
  flex-wrap: wrap;
  gap: 4px;
}

.wh-tpl-chip {
  padding: 1px 6px;
  border: 1px solid #d5e0eb;
  border-radius: 5px;
  background: #ffffff;
  color: #2563eb;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11px;
  cursor: pointer;
}

.wh-tpl-chip:hover {
  background: #eff6ff;
  border-color: #3b82f6;
}

.wh-body-textarea {
  width: 100%;
  padding: 9px 11px;
  border: 1px solid #d5dfe8;
  border-radius: 8px;
  background: #ffffff;
  color: #0f172a;
  font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  font-size: 12.5px;
  line-height: 1.55;
  resize: vertical;
  outline: none;
}

.wh-body-textarea:focus {
  border-color: #2563eb;
  box-shadow: 0 0 0 2px rgba(37, 99, 235, 0.12);
}

.wh-create-modal {
  width: min(440px, 92vw);
}

.wh-modal-form {
  display: grid;
  gap: 12px;
}

.wh-modal-actions {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

@media (hover: none) {
  .wh-ep-del {
    opacity: 1;
    width: 34px;
    height: 34px;
  }

  .wh-inline-copy {
    opacity: 1;
    min-width: 30px;
    min-height: 30px;
  }
}

@media (max-width: 900px) {
  .wh-inspector-split {
    grid-template-columns: 1fr;
    grid-template-rows: minmax(170px, 38%) minmax(0, 1fr);
  }

  .wh-stream-col,
  .wh-detail-col {
    -webkit-overflow-scrolling: touch;
  }

  .wh-stream-col {
    border-right: 0;
    border-bottom: 1px solid #e2e8f0;
  }

  .wh-grid-3 {
    grid-template-columns: 1fr;
  }

  .wh-kv-table th {
    width: 120px;
  }

  .wh-rule-name-input {
    min-width: 140px;
    flex: 1;
    width: auto;
  }

  .wh-icon-btn {
    width: 34px;
    height: 34px;
  }
}
</style>
