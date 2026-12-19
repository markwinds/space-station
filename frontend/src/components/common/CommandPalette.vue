<template>
  <teleport to="body">
    <transition name="cmdp-fade">
      <div
        v-if="visible"
        class="cmdp-backdrop"
        role="dialog"
        aria-modal="true"
        aria-label="全局命令面板"
        @mousedown.self="close"
      >
        <div class="cmdp-dialog" @keydown="handleDialogKeydown">
          <div class="cmdp-input-row">
            <n-icon size="18" class="cmdp-search-icon"><SearchOutline /></n-icon>
            <input
              ref="inputRef"
              v-model="query"
              type="text"
              class="cmdp-input"
              placeholder="搜索工具、SSH 主机、文档笔记、2FA 验证码或快捷操作…"
              autocomplete="off"
              spellcheck="false"
            />
            <span v-if="loadingData" class="cmdp-loading-dot" title="同步索引中" />
            <button v-if="query" type="button" class="cmdp-clear-btn" aria-label="清空" @click="query = ''">
              <n-icon size="15"><CloseCircleOutline /></n-icon>
            </button>
            <kbd class="cmdp-kbd">ESC</kbd>
          </div>

          <div class="cmdp-scope-bar" role="tablist" aria-label="结果分类">
            <button
              v-for="tab in scopeTabs"
              :key="tab.id"
              type="button"
              role="tab"
              class="cmdp-scope-chip"
              :class="{ 'is-active': activeScope === tab.id }"
              :aria-selected="activeScope === tab.id"
              @click="activeScope = tab.id"
            >
              <span>{{ tab.label }}</span>
              <em v-if="tab.count > 0">{{ tab.count }}</em>
            </button>
          </div>

          <div ref="listRef" class="cmdp-list">
            <div v-if="groupedSections.length === 0" class="cmdp-empty">
              未找到匹配「{{ query }}」的内容
            </div>

            <template v-for="section in groupedSections" :key="section.key">
              <div class="cmdp-section-label">{{ section.label }}</div>
              <button
                v-for="item in section.items"
                :key="item.uid"
                :data-cmdp-index="item.flatIndex"
                type="button"
                class="cmdp-item"
                :class="{ 'is-selected': selectedIndex === item.flatIndex }"
                @mouseenter="selectedIndex = item.flatIndex"
                @click="executeItem(item)"
              >
                <span class="cmdp-item-icon">
                  <n-icon size="17"><component :is="item.icon" /></n-icon>
                </span>
                <span class="cmdp-item-main">
                  <span class="cmdp-item-title">
                    {{ item.title }}
                    <span v-if="item.badge" class="cmdp-item-badge">{{ item.badge }}</span>
                  </span>
                  <small v-if="item.subtitle" class="cmdp-item-sub">{{ item.subtitle }}</small>
                </span>
                <span v-if="item.code" class="cmdp-totp-pill">
                  <code>{{ formatTotpCode(item.code) }}</code>
                  <small>{{ item.remaining }}s</small>
                </span>
                <span v-else-if="item.hint" class="cmdp-item-hint">{{ item.hint }}</span>
              </button>
            </template>
          </div>

          <footer class="cmdp-footer">
            <div class="cmdp-footer-keys">
              <span><kbd>↑</kbd><kbd>↓</kbd> 选择</span>
              <span><kbd>↵</kbd> 执行</span>
              <span><kbd>ESC</kbd> 关闭</span>
            </div>
            <span class="cmdp-footer-shortcut">{{ shortcutLabel }} 随时呼出</span>
          </footer>
        </div>
      </div>
    </transition>
  </teleport>
</template>

<script setup lang="ts">
import {
  ArchiveOutline,
  CloseCircleOutline,
  DocumentTextOutline,
  HomeOutline,
  KeyOutline,
  SearchOutline,
  TerminalOutline,
} from "@vicons/ionicons5";
import { NIcon, useMessage } from "naive-ui";
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { useRouter } from "vue-router";
import {
  fetchAuthenticatorEntries,
  fetchDocsTree,
  fetchSshHosts,
  searchDocs,
  type AuthenticatorEntry,
  type DocMeta,
  type DocSearchResult,
  type SshHost,
} from "@/api";
import { isToolAvailable, tools } from "@/tools";

type ScopeId = "all" | "tools" | "ssh" | "docs" | "totp" | "actions";

interface PaletteItem {
  uid: string;
  scope: Exclude<ScopeId, "all">;
  title: string;
  subtitle?: string;
  badge?: string;
  hint?: string;
  code?: string;
  remaining?: number;
  keywords: string;
  icon: unknown;
  run: () => void | Promise<void>;
}

interface IndexedPaletteItem extends PaletteItem {
  flatIndex: number;
}

const router = useRouter();
const message = useMessage();

const visible = ref(false);
const query = ref("");
const activeScope = ref<ScopeId>("all");
const selectedIndex = ref(0);
const loadingData = ref(false);

const inputRef = ref<HTMLInputElement | null>(null);
const listRef = ref<HTMLElement | null>(null);

const sshHosts = ref<SshHost[]>([]);
const docsList = ref<DocMeta[]>([]);
const docSearchHits = ref<DocSearchResult[]>([]);
const totpEntries = ref<AuthenticatorEntry[]>([]);

let docSearchTimer: number | undefined;
let totpTickTimer: number | undefined;

const isMac =
  typeof navigator !== "undefined" && /Mac|iPhone|iPad|iPod/i.test(navigator.platform || navigator.userAgent);
const shortcutLabel = isMac ? "⌘K" : "Ctrl+K";

function normalizeText(value: string): string {
  return value.trim().toLowerCase();
}

function matchesQuery(item: PaletteItem, normalizedQuery: string): boolean {
  if (!normalizedQuery) return true;
  const tokens = normalizedQuery.split(/\s+/).filter(Boolean);
  const haystack = `${item.title} ${item.subtitle || ""} ${item.badge || ""} ${item.keywords}`.toLowerCase();
  return tokens.every((tok) => haystack.includes(tok));
}

function formatTotpCode(code: string): string {
  if (code.length === 6) return `${code.slice(0, 3)} ${code.slice(3)}`;
  if (code.length === 8) return `${code.slice(0, 4)} ${code.slice(4)}`;
  return code;
}

async function copyToClipboard(text: string): Promise<boolean> {
  try {
    if (navigator.clipboard?.writeText) {
      await navigator.clipboard.writeText(text);
      return true;
    }
  } catch {
    // fallback below
  }
  try {
    const textarea = document.createElement("textarea");
    textarea.value = text;
    textarea.style.position = "fixed";
    textarea.style.opacity = "0";
    document.body.appendChild(textarea);
    textarea.select();
    const ok = document.execCommand("copy");
    textarea.remove();
    return ok;
  } catch {
    return false;
  }
}

const toolItems = computed<PaletteItem[]>(() =>
  tools
    .filter((tool) => isToolAvailable(tool))
    .map((tool) => ({
      uid: `tool:${tool.id}`,
      scope: "tools",
      title: tool.title,
      subtitle: tool.description,
      badge: tool.category,
      hint: "打开",
      keywords: `${tool.id} ${tool.category} ${tool.path}`,
      icon: tool.icon,
      run: () => {
        void router.push(tool.path);
      },
    })),
);

const actionItems = computed<PaletteItem[]>(() => {
  const items: PaletteItem[] = [
    {
      uid: "action:home",
      scope: "actions",
      title: "返回工作台首页",
      subtitle: "查看全部工具、喜爱与最近使用",
      hint: "跳转",
      keywords: "home dashboard 首页 工作台",
      icon: HomeOutline,
      run: () => {
        void router.push("/");
      },
    },
    {
      uid: "action:backup",
      scope: "actions",
      title: "加密备份与迁移",
      subtitle: "一键导出或恢复加密 .ssbak 数据包与本机快照",
      badge: "AES-256-GCM",
      hint: "打开",
      keywords: "backup restore export import snapshot 备份 恢复 迁移 快照",
      icon: ArchiveOutline,
      run: () => {
        void router.push({ path: "/settings/runtime", hash: "#backup" });
      },
    },
  ];
  return items;
});

const sshItems = computed<PaletteItem[]>(() =>
  [...sshHosts.value]
    .sort((a, b) => Number(Boolean(b.favorite)) - Number(Boolean(a.favorite)))
    .map((host) => ({
      uid: `ssh:${host.id}`,
      scope: "ssh",
      title: host.name || host.host,
      subtitle: `${host.username ? `${host.username}@` : ""}${host.host}:${host.port || (host.protocol === "telnet" ? 23 : 22)}${host.group ? ` · ${host.group}` : ""}`,
      badge: (host.protocol || "ssh").toUpperCase(),
      hint: "连接",
      keywords: `ssh telnet terminal host 远程 主机 ${host.name} ${host.host} ${host.username} ${host.group || ""}`,
      icon: TerminalOutline,
      run: () => {
        void router.push({ path: "/tools/ssh", query: { hostId: host.id } });
      },
    })),
);

const docItems = computed<PaletteItem[]>(() => {
  const q = normalizeText(query.value);
  const hitById = new Map(docSearchHits.value.map((hit) => [hit.id, hit]));
  const combined: PaletteItem[] = [];
  const seen = new Set<string>();

  if (q.length >= 2 && docSearchHits.value.length > 0) {
    for (const hit of docSearchHits.value) {
      seen.add(hit.id);
      combined.push({
        uid: `doc:${hit.id}`,
        scope: "docs",
        title: hit.title || "未命名文档",
        subtitle: hit.snippet || "文档正文匹配",
        badge: "正文匹配",
        hint: "打开",
        keywords: `docs markdown note 文档 笔记 ${hit.title} ${hit.snippet}`,
        icon: DocumentTextOutline,
        run: () => {
          void router.push({ path: "/tools/docs", query: { doc: hit.id } });
        },
      });
    }
  }

  for (const doc of docsList.value) {
    if (seen.has(doc.id)) continue;
    const hit = hitById.get(doc.id);
    combined.push({
      uid: `doc:${doc.id}`,
      scope: "docs",
      title: doc.title || "未命名文档",
      subtitle: hit?.snippet || (doc.pinned ? "已置顶文档" : "文档笔记"),
      badge: doc.pinned ? "置顶" : undefined,
      hint: "打开",
      keywords: `docs markdown note 文档 笔记 ${doc.title}`,
      icon: DocumentTextOutline,
      run: () => {
        void router.push({ path: "/tools/docs", query: { doc: doc.id } });
      },
    });
  }

  return combined;
});

const totpItems = computed<PaletteItem[]>(() =>
  totpEntries.value.map((entry) => ({
    uid: `totp:${entry.id}`,
    scope: "totp",
    title: entry.issuer ? `${entry.issuer} · ${entry.name}` : entry.name,
    subtitle: entry.account || "点击或按回车直接复制动态验证码",
    code: entry.code,
    remaining: entry.remaining,
    keywords: `totp 2fa otp auth 验证码 认证器 ${entry.name} ${entry.issuer} ${entry.account}`,
    icon: KeyOutline,
    run: async () => {
      const ok = await copyToClipboard(entry.code);
      if (ok) {
        message.success(`已复制验证码：${formatTotpCode(entry.code)} (${entry.issuer || entry.name})`);
      } else {
        message.warning("复制失败，请前往认证器页面手动复制");
        void router.push("/tools/authenticator");
      }
    },
  })),
);

const allMatchedByScope = computed(() => {
  const q = normalizeText(query.value);
  return {
    tools: toolItems.value.filter((i) => matchesQuery(i, q)),
    actions: actionItems.value.filter((i) => matchesQuery(i, q)),
    ssh: sshItems.value.filter((i) => matchesQuery(i, q)),
    docs: docItems.value.filter((i) => {
      if (!q) return true;
      if (q.length >= 2 && docSearchHits.value.some((h) => `doc:${h.id}` === i.uid)) return true;
      return matchesQuery(i, q);
    }),
    totp: totpItems.value.filter((i) => matchesQuery(i, q)),
  };
});

const scopeTabs = computed(() => {
  const m = allMatchedByScope.value;
  const total = m.tools.length + m.actions.length + m.ssh.length + m.docs.length + m.totp.length;
  return [
    { id: "all" as ScopeId, label: "全部", count: total },
    { id: "tools" as ScopeId, label: "工具", count: m.tools.length },
    { id: "ssh" as ScopeId, label: "主机", count: m.ssh.length },
    { id: "docs" as ScopeId, label: "文档", count: m.docs.length },
    { id: "totp" as ScopeId, label: "认证器", count: m.totp.length },
    { id: "actions" as ScopeId, label: "操作", count: m.actions.length },
  ];
});

const groupedSections = computed(() => {
  const m = allMatchedByScope.value;
  const hasQuery = Boolean(normalizeText(query.value));
  const limit = (arr: PaletteItem[], defaultMax: number) =>
    activeScope.value === "all" && !hasQuery ? arr.slice(0, defaultMax) : arr.slice(0, activeScope.value === "all" ? 8 : 30);

  const rawSections: Array<{ key: string; label: string; items: PaletteItem[] }> = [];
  if (activeScope.value === "all" || activeScope.value === "tools") {
    const list = limit(m.tools, 6);
    if (list.length) rawSections.push({ key: "tools", label: "工具导航", items: list });
  }
  if (activeScope.value === "all" || activeScope.value === "ssh") {
    const list = limit(m.ssh, 5);
    if (list.length) rawSections.push({ key: "ssh", label: "远程主机（一键直连）", items: list });
  }
  if (activeScope.value === "all" || activeScope.value === "totp") {
    const list = limit(m.totp, 4);
    if (list.length) rawSections.push({ key: "totp", label: "认证器（回车复制验证码）", items: list });
  }
  if (activeScope.value === "all" || activeScope.value === "docs") {
    const list = limit(m.docs, 5);
    if (list.length) rawSections.push({ key: "docs", label: "文档笔记", items: list });
  }
  if (activeScope.value === "all" || activeScope.value === "actions") {
    const list = limit(m.actions, 6);
    if (list.length) rawSections.push({ key: "actions", label: "快捷操作", items: list });
  }

  let idx = 0;
  return rawSections.map((sec) => ({
    key: sec.key,
    label: sec.label,
    items: sec.items.map<IndexedPaletteItem>((item) => ({ ...item, flatIndex: idx++ })),
  }));
});

const flatItems = computed<IndexedPaletteItem[]>(() =>
  groupedSections.value.flatMap((section) => section.items),
);

watch([query, activeScope], () => {
  selectedIndex.value = 0;
});

watch(query, (nextVal) => {
  if (!visible.value) return;
  if (docSearchTimer !== undefined) window.clearTimeout(docSearchTimer);
  const trimmed = nextVal.trim();
  if (trimmed.length < 2) {
    docSearchHits.value = [];
    return;
  }
  docSearchTimer = window.setTimeout(async () => {
    try {
      docSearchHits.value = await searchDocs(trimmed);
    } catch {
      docSearchHits.value = [];
    }
  }, 180);
});

async function refreshLiveIndex() {
  loadingData.value = true;
  try {
    const [hostsRes, docsRes, totpRes] = await Promise.allSettled([
      fetchSshHosts(),
      fetchDocsTree(),
      fetchAuthenticatorEntries(),
    ]);
    if (hostsRes.status === "fulfilled") {
      sshHosts.value = hostsRes.value.hosts || [];
    }
    if (docsRes.status === "fulfilled") {
      docsList.value = docsRes.value.docs || [];
    }
    if (totpRes.status === "fulfilled") {
      totpEntries.value = totpRes.value.entries || [];
    }
  } finally {
    loadingData.value = false;
  }
}

function startTotpTicker() {
  stopTotpTicker();
  totpTickTimer = window.setInterval(() => {
    if (!visible.value || totpEntries.value.length === 0) return;
    let needsRefresh = false;
    totpEntries.value = totpEntries.value.map((entry) => {
      const nextRemaining = entry.remaining - 1;
      if (nextRemaining <= 0) {
        needsRefresh = true;
        return { ...entry, remaining: 0 };
      }
      return { ...entry, remaining: nextRemaining };
    });
    if (needsRefresh) {
      void fetchAuthenticatorEntries()
        .then((res) => {
          totpEntries.value = res.entries || [];
        })
        .catch(() => {});
    }
  }, 1000);
}

function stopTotpTicker() {
  if (totpTickTimer !== undefined) {
    window.clearInterval(totpTickTimer);
    totpTickTimer = undefined;
  }
}

function open() {
  visible.value = true;
  query.value = "";
  activeScope.value = "all";
  selectedIndex.value = 0;
  docSearchHits.value = [];
  void refreshLiveIndex();
  startTotpTicker();
  void nextTick(() => {
    inputRef.value?.focus();
    inputRef.value?.select();
  });
}

function close() {
  visible.value = false;
  stopTotpTicker();
  if (docSearchTimer !== undefined) {
    window.clearTimeout(docSearchTimer);
    docSearchTimer = undefined;
  }
}

function scrollSelectedIntoView() {
  void nextTick(() => {
    const el = listRef.value?.querySelector<HTMLElement>(`[data-cmdp-index="${selectedIndex.value}"]`);
    el?.scrollIntoView({ block: "nearest" });
  });
}

function handleDialogKeydown(event: KeyboardEvent) {
  if (event.key === "Escape") {
    event.preventDefault();
    close();
    return;
  }
  const total = flatItems.value.length;
  if (total === 0) return;

  if (event.key === "ArrowDown") {
    event.preventDefault();
    selectedIndex.value = (selectedIndex.value + 1) % total;
    scrollSelectedIntoView();
  } else if (event.key === "ArrowUp") {
    event.preventDefault();
    selectedIndex.value = (selectedIndex.value - 1 + total) % total;
    scrollSelectedIntoView();
  } else if (event.key === "Enter") {
    event.preventDefault();
    const target = flatItems.value[selectedIndex.value];
    if (target) executeItem(target);
  }
}

function executeItem(item: PaletteItem) {
  close();
  void item.run();
}

function handleGlobalKeydown(event: KeyboardEvent) {
  const key = event.key.toLowerCase();
  if (key !== "k") return;

  const insideTerminal =
    event.target instanceof Element && Boolean(event.target.closest(".xterm"));

  // macOS: Cmd+K everywhere; non-macOS: Ctrl+K outside terminal, or Ctrl+Shift+K everywhere
  const triggerMac = event.metaKey && !event.ctrlKey && !event.altKey;
  const triggerCtrl =
    event.ctrlKey && !event.metaKey && !event.altKey && (!insideTerminal || event.shiftKey);

  if (triggerMac || triggerCtrl) {
    event.preventDefault();
    event.stopPropagation();
    if (visible.value) close();
    else open();
  }
}

function handleOpenEvent() {
  open();
}

onMounted(() => {
  window.addEventListener("keydown", handleGlobalKeydown, true);
  window.addEventListener("space-station:open-command-palette", handleOpenEvent);
});

onBeforeUnmount(() => {
  window.removeEventListener("keydown", handleGlobalKeydown, true);
  window.removeEventListener("space-station:open-command-palette", handleOpenEvent);
  stopTotpTicker();
  if (docSearchTimer !== undefined) window.clearTimeout(docSearchTimer);
});

defineExpose({ open, close });
</script>

<style scoped>
.cmdp-backdrop {
  position: fixed;
  inset: 0;
  z-index: 3000;
  display: flex;
  align-items: flex-start;
  justify-content: center;
  padding: min(12vh, 96px) 16px 24px;
  background: rgba(15, 23, 35, 0.45);
  backdrop-filter: blur(4px);
}

.cmdp-dialog {
  width: min(640px, 100%);
  max-height: min(74vh, 580px);
  display: flex;
  flex-direction: column;
  overflow: hidden;
  border-radius: 14px;
  border: 1px solid rgba(48, 67, 86, 0.18);
  background: rgba(255, 255, 255, 0.98);
  color: #182734;
  box-shadow: 0 24px 64px rgba(10, 20, 34, 0.28);
}

.cmdp-input-row {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: 13px 16px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
}

.cmdp-search-icon {
  color: #5b7285;
  flex: 0 0 auto;
}

.cmdp-input {
  flex: 1;
  min-width: 0;
  border: 0;
  outline: none;
  background: transparent;
  color: inherit;
  font-size: 15px;
}

.cmdp-input::placeholder {
  color: #8295a7;
}

.cmdp-loading-dot {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  background: #3b82f6;
  animation: cmdp-pulse 1s infinite ease-in-out;
}

@keyframes cmdp-pulse {
  0%, 100% { opacity: 0.3; transform: scale(0.85); }
  50% { opacity: 1; transform: scale(1.1); }
}

.cmdp-clear-btn {
  display: inline-grid;
  place-items: center;
  padding: 2px;
  border: 0;
  background: transparent;
  color: #8295a7;
  cursor: pointer;
}

.cmdp-clear-btn:hover {
  color: #334e64;
}

.cmdp-kbd {
  display: inline-flex;
  align-items: center;
  justify-content: center;
  min-width: 24px;
  padding: 2px 6px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 6px;
  background: rgba(241, 245, 249, 0.9);
  color: #52677a;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 11px;
  font-weight: 600;
}

.cmdp-scope-bar {
  display: flex;
  align-items: center;
  gap: 6px;
  padding: 8px 14px;
  overflow-x: auto;
  border-bottom: 1px solid rgba(48, 67, 86, 0.08);
  background: rgba(248, 250, 252, 0.85);
}

.cmdp-scope-chip {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  padding: 4px 10px;
  border: 1px solid transparent;
  border-radius: 999px;
  background: transparent;
  color: #5a6f82;
  font-size: 12px;
  font-weight: 600;
  white-space: nowrap;
  cursor: pointer;
  transition: 120ms ease;
}

.cmdp-scope-chip:hover {
  background: rgba(48, 67, 86, 0.08);
  color: #1d3345;
}

.cmdp-scope-chip.is-active {
  background: #1d4ed8;
  color: #ffffff;
}

.cmdp-scope-chip em {
  font-style: normal;
  font-size: 11px;
  opacity: 0.78;
}

.cmdp-list {
  flex: 1;
  min-height: 160px;
  overflow-y: auto;
  padding: 8px 8px 10px;
}

.cmdp-empty {
  padding: 40px 16px;
  text-align: center;
  font-size: 13.5px;
  color: #718598;
}

.cmdp-section-label {
  padding: 8px 10px 4px;
  font-size: 11px;
  font-weight: 700;
  letter-spacing: 0.04em;
  color: #6b7f92;
  text-transform: uppercase;
}

.cmdp-item {
  width: 100%;
  display: flex;
  align-items: center;
  gap: 11px;
  padding: 9px 10px;
  border: 0;
  border-radius: 9px;
  background: transparent;
  color: inherit;
  text-align: left;
  cursor: pointer;
  transition: background 90ms ease;
}

.cmdp-item.is-selected {
  background: rgba(37, 99, 235, 0.1);
}

.cmdp-item-icon {
  width: 32px;
  height: 32px;
  display: grid;
  place-items: center;
  flex: 0 0 auto;
  border-radius: 8px;
  background: rgba(48, 67, 86, 0.08);
  color: #2c4a62;
}

.cmdp-item.is-selected .cmdp-item-icon {
  background: #2563eb;
  color: #ffffff;
}

.cmdp-item-main {
  flex: 1;
  min-width: 0;
  display: grid;
  gap: 2px;
}

.cmdp-item-title {
  display: flex;
  align-items: center;
  gap: 6px;
  font-size: 13.5px;
  font-weight: 600;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.cmdp-item-badge {
  padding: 1px 6px;
  border-radius: 4px;
  font-size: 10.5px;
  font-weight: 700;
  background: rgba(37, 99, 235, 0.12);
  color: #1d4ed8;
  flex: 0 0 auto;
}

.cmdp-item-sub {
  font-size: 12px;
  color: #667b8e;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.cmdp-item-hint {
  flex: 0 0 auto;
  font-size: 11.5px;
  font-weight: 600;
  color: #6d8296;
}

.cmdp-totp-pill {
  flex: 0 0 auto;
  display: inline-flex;
  align-items: baseline;
  gap: 6px;
  padding: 4px 9px;
  border-radius: 7px;
  background: rgba(15, 118, 110, 0.11);
  color: #0f766e;
}

.cmdp-totp-pill code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 14px;
  font-weight: 700;
  letter-spacing: 0.06em;
}

.cmdp-totp-pill small {
  font-size: 11px;
  opacity: 0.8;
}

.cmdp-footer {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding: 8px 14px;
  border-top: 1px solid rgba(48, 67, 86, 0.1);
  background: rgba(248, 250, 252, 0.85);
  font-size: 11.5px;
  color: #6b7f92;
}

.cmdp-footer-keys {
  display: inline-flex;
  align-items: center;
  gap: 12px;
}

.cmdp-footer-keys kbd {
  margin-right: 3px;
  padding: 1px 5px;
  border: 1px solid rgba(48, 67, 86, 0.2);
  border-radius: 4px;
  background: #ffffff;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 10.5px;
}

.cmdp-fade-enter-active,
.cmdp-fade-leave-active {
  transition: opacity 130ms ease;
}

.cmdp-fade-enter-from,
.cmdp-fade-leave-to {
  opacity: 0;
}
</style>
