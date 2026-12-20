<template>
  <aside class="ssh-sidebar">
    <div class="ssh-brand-row">
      <router-link class="ssh-home" to="/" aria-label="返回首页" title="返回首页">
        <img src="/pwa-icon-192.png" alt="Space Station" />
      </router-link>
      <div>
        <strong>远程终端</strong>
        <small>{{ hosts.length }} 台主机</small>
      </div>
      <n-button v-if="tabs.length" class="ssh-mobile-return" secondary size="small" @click="emit('return-terminal')">
        返回终端
      </n-button>
      <n-button type="primary" size="small" aria-label="添加主机" @click="emit('add-host')">
        <template #icon><n-icon><AddOutline /></n-icon></template>
        添加
      </n-button>
      <n-button class="ssh-sidebar-collapse" quaternary circle size="small" aria-label="收起主机侧栏" title="收起主机侧栏" @click="emit('collapse')">
        <template #icon><n-icon><SidebarToggleIcon /></n-icon></template>
      </n-button>
    </div>

    <!-- Keep credential autofill from treating the host filter as a username. -->
    <form role="search" autocomplete="off" @submit.prevent>
      <n-input
        v-model:value="keyword"
        :input-props="{ type: 'search', name: 'host-search', autocomplete: 'off', 'aria-label': '搜索主机' }"
        clearable
        size="small"
        placeholder="搜索名称、地址或分组"
      />
    </form>

    <div class="ssh-host-view-switch" role="tablist" aria-label="主机视图">
      <button
        v-for="option in hostViewOptions"
        :key="option.value"
        type="button"
        role="tab"
        :aria-selected="hostView === option.value"
        :class="{ active: hostView === option.value }"
        @click="setHostView(option.value)"
      >
        <span>{{ option.label }}</span>
        <small>{{ option.count }}</small>
      </button>
    </div>

    <div class="ssh-config-actions">
      <div class="ssh-host-sort" role="group" aria-label="主机排序方式">
        <button
          type="button"
          :class="{ active: hostSort.mode === 'added' }"
          :aria-pressed="hostSort.mode === 'added'"
          aria-label="按添加时间排序"
          title="按添加时间排序"
          @click="setHostSortMode('added')"
        >
          <n-icon size="16"><TimeOutline /></n-icon>
        </button>
        <button
          type="button"
          class="ssh-host-sort-alpha"
          :class="{ active: hostSort.mode === 'name' }"
          :aria-pressed="hostSort.mode === 'name'"
          aria-label="按名称排序"
          title="按名称排序"
          @click="setHostSortMode('name')"
        >A–Z</button>
        <button
          type="button"
          class="ssh-host-sort-direction"
          :aria-label="hostSortToggleLabel"
          :title="hostSortToggleLabel"
          @click="toggleHostSortDirection"
        >
          <n-icon size="15"><component :is="hostSortDirection === 'asc' ? ArrowUpOutline : ArrowDownOutline" /></n-icon>
        </button>
      </div>
      <n-dropdown trigger="click" :options="configurationActionOptions" @select="handleConfigurationAction">
        <n-button secondary size="small">管理</n-button>
      </n-dropdown>
      <input ref="configurationInput" type="file" accept="application/json,.json" @change="handleImportFile" />
    </div>

    <section v-if="tabs.length" class="ssh-mobile-sessions" aria-label="已打开会话">
      <div class="ssh-mobile-sessions-title">
        <strong>已打开会话</strong>
        <span>{{ tabs.length }}</span>
      </div>
      <div class="ssh-mobile-session-list">
        <div v-for="tab in tabs" :key="`mobile-${tab.id}`" class="ssh-mobile-session">
          <button type="button" @click="emit('resume-mobile-session', tab)">
            <span class="ssh-status-dot" :class="tab.status" />
            <span class="ssh-tab-title">{{ tabTitle(tab) }}</span>
            <span v-if="tab.pinned" class="ssh-tab-pin" aria-label="已固定">●</span>
          </button>
          <button class="ssh-mobile-session-more" type="button" aria-label="会话菜单" @click.stop="emit('open-tab-menu', $event, tab.id)">⋯</button>
          <button class="ssh-mobile-session-close" type="button" aria-label="关闭会话" @click="emit('close-tab', tab.id)">×</button>
        </div>
      </div>
    </section>

    <n-scrollbar class="ssh-host-scroll" trigger="none" :theme-overrides="hostScrollbarTheme">
      <div class="ssh-host-list">
        <div v-if="loading" class="ssh-empty">正在载入主机…</div>
        <div v-else-if="filteredHosts.length === 0" class="ssh-empty">
          {{ hostEmptyText }}
          <n-button v-if="hostView === 'all' && !keyword.trim()" text type="primary" @click="emit('add-host')">添加第一台</n-button>
        </div>
        <section v-for="section in hostSections" :key="section.key" class="ssh-host-section">
          <button
            class="ssh-host-section-title"
            type="button"
            :aria-expanded="!isHostSectionCollapsed(section.key)"
            @click="toggleHostSection(section.key)"
          >
            <span>{{ section.label }}</span>
            <span class="ssh-host-section-meta">
              <small>{{ section.hosts.length }}</small>
              <n-icon class="ssh-host-section-chevron" :class="{ collapsed: isHostSectionCollapsed(section.key) }" size="14"><ChevronDownOutline /></n-icon>
            </span>
          </button>
          <div v-show="!isHostSectionCollapsed(section.key)" class="ssh-host-section-items">
            <div
              v-for="host in section.hosts"
              :key="`${section.key}-${host.id}`"
              class="ssh-host"
              @contextmenu.prevent="emit('edit-host', host)"
            >
              <button class="ssh-host-main" type="button" @click="emit('connect-host', host)">
                <span class="ssh-host-icon">{{ host.name.slice(0, 1).toUpperCase() }}</span>
                <span class="ssh-host-copy">
                  <strong>{{ host.name }} <span class="ssh-protocol-badge">{{ hostProtocolLabel(host) }}</span></strong>
                  <small>
                    <template v-if="hostUsername(host)">{{ hostUsername(host) }}@</template>{{ host.host }}:{{ host.port }}
                    <template v-if="jumpHostName(host)"> · 经 {{ jumpHostName(host) }}</template>
                    <template v-else-if="proxyName(host)"> · 代理 {{ proxyName(host) }}</template>
                  </small>
                </span>
              </button>
              <button
                class="ssh-favorite-button"
                :class="{ active: host.favorite }"
                type="button"
                :aria-label="host.favorite ? '取消收藏' : '收藏主机'"
                :title="host.favorite ? '取消收藏' : '收藏主机'"
                @click="emit('toggle-favorite', host)"
              >
                <n-icon size="16"><component :is="host.favorite ? Star : StarOutline" /></n-icon>
              </button>
              <n-button class="ssh-edit-button" secondary circle size="small" aria-label="编辑主机" @click="emit('edit-host', host)">
                <template #icon><n-icon><CreateOutline /></n-icon></template>
              </n-button>
            </div>
          </div>
        </section>
      </div>
    </n-scrollbar>
  </aside>
</template>

<script setup lang="ts">
import {
  AddOutline,
  ArrowDownOutline,
  ArrowUpOutline,
  ChevronDownOutline,
  CreateOutline,
  Star,
  StarOutline,
  TimeOutline,
} from "@vicons/ionicons5";
import { NButton, NDropdown, NIcon, NInput, NScrollbar } from "naive-ui";
import { computed, reactive, ref } from "vue";
import type { SshCredentialProfile, SshHost, SshProxyProfile } from "@/api";
import SidebarToggleIcon from "@/components/common/SidebarToggleIcon.vue";
import {
  effectiveHostUsername,
  hostProtocolLabel,
  tabTitle,
  type HostSortConfiguration,
  type HostSortMode,
  type HostView,
  type TerminalTab,
} from "./sshTypes";

const props = defineProps<{
  hosts: SshHost[];
  credentials: SshCredentialProfile[];
  proxies: SshProxyProfile[];
  tabs: TerminalTab[];
  loading: boolean;
}>();

const emit = defineEmits<{
  collapse: [];
  "return-terminal": [];
  "add-host": [];
  "edit-host": [host: SshHost];
  "connect-host": [host: SshHost];
  "toggle-favorite": [host: SshHost];
  "open-credentials": [];
  "open-proxies": [];
  "open-port-forwards": [];
  "open-settings": [];
  "export-config": [];
  "import-config": [file: File];
  "resume-mobile-session": [tab: TerminalTab];
  "open-tab-menu": [event: MouseEvent, tabId: string];
  "close-tab": [tabId: string];
}>();

const keyword = ref("");
const configurationInput = ref<HTMLInputElement | null>(null);
const hostView = ref<HostView>((() => {
  const stored = localStorage.getItem("space-station:ssh-host-view");
  return stored === "favorites" || stored === "recent" ? stored : "all";
})());

function loadHostSortConfiguration(): HostSortConfiguration {
  const stored = localStorage.getItem("space-station:ssh-host-sort");
  if (stored === "name") return { mode: "name", addedDirection: "desc", nameDirection: "asc" };
  if (stored === "added" || !stored) return { mode: "added", addedDirection: "desc", nameDirection: "asc" };
  try {
    const value = JSON.parse(stored) as Partial<HostSortConfiguration>;
    return {
      mode: value.mode === "name" ? "name" : "added",
      addedDirection: value.addedDirection === "asc" ? "asc" : "desc",
      nameDirection: value.nameDirection === "desc" ? "desc" : "asc",
    };
  } catch {
    return { mode: "added", addedDirection: "desc", nameDirection: "asc" };
  }
}

const hostSort = reactive<HostSortConfiguration>(loadHostSortConfiguration());
const collapsedHostSectionsKey = "space-station:ssh-collapsed-host-sections";
const collapsedHostSections = ref<Set<string>>((() => {
  try {
    const value = JSON.parse(localStorage.getItem(collapsedHostSectionsKey) || "[]");
    return new Set<string>(Array.isArray(value) ? value.filter((item): item is string => typeof item === "string") : []);
  } catch {
    return new Set<string>();
  }
})());

const hostScrollbarTheme = {
  width: "7px",
  borderRadius: "999px",
  color: "#527c7a",
  colorHover: "#83b3af",
  railColor: "#151b20",
};

const configurationActionOptions = [
  { label: "凭据管理", key: "credentials" },
  { label: "代理管理", key: "proxies" },
  { label: "端口转发", key: "port-forwards" },
  { label: "终端设置", key: "terminal-settings" },
  { type: "divider" as const, key: "configuration-divider" },
  { label: "导出配置", key: "export" },
  { label: "导入配置", key: "import" },
];

const hostSortDirection = computed(() => hostSort.mode === "name" ? hostSort.nameDirection : hostSort.addedDirection);
const hostSortToggleLabel = computed(() => {
  if (hostSort.mode === "name") return hostSort.nameDirection === "asc" ? "切换为名称倒序（Z 到 A）" : "切换为名称正序（A 到 Z）";
  return hostSort.addedDirection === "asc" ? "切换为添加时间倒序（最新优先）" : "切换为添加时间正序（最早优先）";
});

function setHostView(value: HostView) {
  hostView.value = value;
  localStorage.setItem("space-station:ssh-host-view", value);
}

function persistHostSortConfiguration() {
  localStorage.setItem("space-station:ssh-host-sort", JSON.stringify(hostSort));
}

function setHostSortMode(mode: HostSortMode) {
  hostSort.mode = mode;
  persistHostSortConfiguration();
}

function toggleHostSortDirection() {
  if (hostSort.mode === "name") hostSort.nameDirection = hostSort.nameDirection === "asc" ? "desc" : "asc";
  else hostSort.addedDirection = hostSort.addedDirection === "asc" ? "desc" : "asc";
  persistHostSortConfiguration();
}

function isHostSectionCollapsed(key: string) {
  return collapsedHostSections.value.has(key);
}

function toggleHostSection(key: string) {
  const next = new Set(collapsedHostSections.value);
  if (next.has(key)) next.delete(key);
  else next.add(key);
  collapsedHostSections.value = next;
  localStorage.setItem(collapsedHostSectionsKey, JSON.stringify(Array.from(next)));
}

function jumpHostName(host: SshHost) {
  if (!host.jumpHostId) return "";
  return props.hosts.find((candidate) => candidate.id === host.jumpHostId)?.name || "未知跳板机";
}

function proxyName(host: SshHost) {
  if (!host.proxyId) return "";
  return props.proxies.find((candidate) => candidate.id === host.proxyId)?.name || "";
}

function hostUsername(host: SshHost) {
  return effectiveHostUsername(host, props.credentials);
}

function sortHostList(source: SshHost[], recent = false) {
  const result = source.slice();
  if (hostSort.mode === "name") {
    const direction = hostSort.nameDirection === "asc" ? 1 : -1;
    return result.sort((left, right) => direction * (left.name.localeCompare(right.name, "zh-CN", { numeric: true, sensitivity: "base" })
      || left.host.localeCompare(right.host, "zh-CN", { numeric: true, sensitivity: "base" })));
  }
  if (recent) {
    const direction = hostSort.addedDirection === "asc" ? 1 : -1;
    return result.sort((left, right) => direction * (Date.parse(left.lastUsedAt || "") - Date.parse(right.lastUsedAt || "")));
  }
  return hostSort.addedDirection === "asc" ? result.reverse() : result;
}

const favoriteHosts = computed(() => sortHostList(props.hosts.filter((host) => host.favorite)));
const recentHosts = computed(() => sortHostList(props.hosts.filter((host) => host.lastUsedAt), true));
const hostViewOptions = computed(() => [
  { label: "全部", value: "all" as const, count: props.hosts.length },
  { label: "收藏", value: "favorites" as const, count: favoriteHosts.value.length },
  { label: "最近", value: "recent" as const, count: recentHosts.value.length },
]);
const hostEmptyText = computed(() => {
  if (keyword.value.trim()) return "没有匹配的主机";
  if (hostView.value === "favorites") return "暂无收藏主机";
  if (hostView.value === "recent") return "暂无最近使用的主机";
  return "暂无主机";
});
const filteredHosts = computed(() => {
  const query = keyword.value.trim().toLowerCase();
  const source = hostView.value === "favorites" ? favoriteHosts.value : hostView.value === "recent" ? recentHosts.value : sortHostList(props.hosts);
  if (!query) return source;
  return source.filter((host) => [host.name, host.host, hostUsername(host), host.group || "", jumpHostName(host), proxyName(host)].some((part) => part.toLowerCase().includes(query)));
});
const hostSections = computed(() => {
  const query = keyword.value.trim();
  if (query) return filteredHosts.value.length ? [{ key: "search", label: "搜索结果", hosts: filteredHosts.value }] : [];
  if (hostView.value === "favorites") return favoriteHosts.value.length ? [{ key: "favorites", label: "收藏主机", hosts: favoriteHosts.value }] : [];
  if (hostView.value === "recent") return recentHosts.value.length ? [{ key: "recent", label: "最近使用", hosts: recentHosts.value }] : [];

  const sections: Array<{ key: string; label: string; hosts: SshHost[] }> = [];
  const groups = new Map<string, SshHost[]>();
  for (const host of filteredHosts.value) {
    const group = host.group?.trim() || "未分组";
    const items = groups.get(group) || [];
    items.push(host);
    groups.set(group, items);
  }
  Array.from(groups.entries())
    .sort(([left], [right]) => left === "未分组" ? 1 : right === "未分组" ? -1 : left.localeCompare(right, "zh-CN"))
    .forEach(([label, items]) => sections.push({ key: `group:${label}`, label, hosts: items }));
  return sections;
});

function handleConfigurationAction(key: string | number) {
  if (key === "credentials") emit("open-credentials");
  else if (key === "proxies") emit("open-proxies");
  else if (key === "port-forwards") emit("open-port-forwards");
  else if (key === "terminal-settings") emit("open-settings");
  else if (key === "export") emit("export-config");
  else if (key === "import") configurationInput.value?.click();
}

function handleImportFile(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  if (file) emit("import-config", file);
  input.value = "";
}
</script>

<style scoped>
.ssh-sidebar { box-sizing: border-box; min-width: 0; min-height: 0; height: 100%; padding: 14px; display: flex; flex-direction: column; gap: 14px; overflow: hidden; border-right: 1px solid #27313a; background: #171d22; }
.ssh-brand-row { display: flex; align-items: center; gap: 8px; }
.ssh-brand-row > div { min-width: 0; flex: 1 1 auto; }
.ssh-brand-row > :deep(.n-button) { flex: 0 0 auto; }
.ssh-brand-row strong, .ssh-brand-row small { display: block; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.ssh-brand-row small { margin-top: 2px; color: #7f8d99; font-size: 11px; }
.ssh-sidebar-collapse { background: transparent !important; color: #b9c6ce !important; font-size: 18px; }
.ssh-sidebar-collapse:hover, .ssh-sidebar-collapse:active { background: #30434e !important; color: #f4f9fb !important; }
.ssh-sidebar-collapse:focus-visible { outline: 2px solid #9bc7c4; outline-offset: 1px; }
.ssh-mobile-return { display: none; }
.ssh-home { width: 38px; height: 38px; flex: 0 0 38px; display: grid; place-items: center; border-radius: 9px; overflow: hidden; text-decoration: none; transition: transform 0.14s ease, box-shadow 0.14s ease; }
.ssh-home:hover { transform: scale(1.03); box-shadow: 0 0 0 2px rgba(155, 199, 196, 0.45); }
.ssh-home img { width: 100%; height: 100%; display: block; object-fit: cover; }
.ssh-host-scroll { min-height: 0; flex: 1 1 0; }
.ssh-host-list { min-height: 100%; padding-right: 9px; display: flex; flex-direction: column; gap: 12px; }
.ssh-host-view-switch { padding: 3px; display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 3px; border: 1px solid #34414a; border-radius: 8px; background: #11171b; }
.ssh-host-view-switch button { min-width: 0; min-height: 30px; padding: 0 7px; display: flex; align-items: center; justify-content: center; gap: 5px; border: 0; border-radius: 5px; background: transparent; color: #8796a0; font-size: 12px; cursor: pointer; }
.ssh-host-view-switch button:hover { color: #dce6eb; background: #202b32; }
.ssh-host-view-switch button.active { background: #30434b; color: #effafa; box-shadow: inset 0 0 0 1px #58736f; }
.ssh-host-view-switch small { min-width: 18px; color: #74848e; font-size: 10px; font-variant-numeric: tabular-nums; }
.ssh-host-view-switch button.active small { color: #a9ceca; }
.ssh-host-section { display: grid; gap: 5px; }
.ssh-host-section-title { width: 100%; min-height: 24px; padding: 0 5px; display: flex; align-items: center; justify-content: space-between; border: 0; border-radius: 5px; background: transparent; color: #a7b5be; font-size: 11px; font-weight: 800; letter-spacing: .04em; cursor: pointer; }
.ssh-host-section-title:hover { background: #202930; color: #d4dee4; }
.ssh-host-section-title small { min-width: 22px; padding: 1px 6px; border-radius: 999px; background: #26323a; color: #8797a2; font-size: 10px; text-align: center; }
.ssh-host-section-meta { display: flex; align-items: center; gap: 4px; }
.ssh-host-section-chevron { transition: transform .16s ease; }
.ssh-host-section-chevron.collapsed { transform: rotate(-90deg); }
.ssh-host-section-items { display: grid; gap: 5px; }
.ssh-host { width: 100%; flex: 0 0 auto; display: grid; grid-template-columns: minmax(0, 1fr) 28px 30px; align-items: center; gap: 4px; border-radius: 7px; background: transparent; color: inherit; }
.ssh-host:hover { background: #222b32; }
.ssh-host-main { min-width: 0; padding: 9px; display: grid; grid-template-columns: 34px minmax(0, 1fr); align-items: center; gap: 9px; border: 0; background: transparent; color: inherit; text-align: left; cursor: pointer; }
.ssh-host-icon { width: 34px; height: 34px; display: grid; place-items: center; border-radius: 7px; background: #293740; color: #9fc4c2; font-weight: 800; }
.ssh-host-copy { min-width: 0; }
.ssh-host-copy strong, .ssh-host-copy small { display: block; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.ssh-host-copy small { margin-top: 3px; color: #83919c; font-size: 11px; }
.ssh-protocol-badge { margin-left: 5px; padding: 1px 5px; border: 1px solid #526873; border-radius: 999px; color: #9fc4c2; font-size: 8px; font-weight: 800; letter-spacing: .04em; vertical-align: 1px; }
.ssh-edit-button { color: #c8d4dc; background: #2b3740; }
.ssh-edit-button:hover { color: #101418; background: #9bc7c4; }
.ssh-favorite-button { width: 28px; height: 28px; padding: 0; display: grid; place-items: center; border: 0; border-radius: 999px; background: transparent; color: #697984; cursor: pointer; }
.ssh-favorite-button:hover { background: #303c45; color: #d6b35e; }
.ssh-favorite-button.active { color: #e0b84e; }
.ssh-empty { padding: 28px 8px; display: grid; justify-items: center; gap: 8px; color: #7f8d99; font-size: 13px; }
.ssh-config-actions { display: flex; flex-wrap: wrap; gap: 6px; margin-top: -7px; }
.ssh-host-sort { height: 30px; padding: 2px; display: inline-flex; align-items: stretch; gap: 2px; border: 1px solid #41515d; border-radius: 6px; background: #1c252b; }
.ssh-host-sort button { min-width: 28px; height: 24px; padding: 0 6px; display: grid; place-items: center; border: 0; border-radius: 4px; background: transparent; color: #83939d; cursor: pointer; }
.ssh-host-sort button:hover { background: #304049; color: #f0f7f9; }
.ssh-host-sort button.active { background: #47625f; color: #f2fffe; box-shadow: inset 0 0 0 1px #70928e; }
.ssh-host-sort button:focus-visible { outline: 2px solid #9bc7c4; outline-offset: 1px; }
.ssh-host-sort .ssh-host-sort-alpha { min-width: 36px; font: 700 10px/1 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; letter-spacing: -.03em; }
.ssh-host-sort .ssh-host-sort-direction { position: relative; margin-left: 2px; color: #b6c4cc; }
.ssh-host-sort .ssh-host-sort-direction::before { position: absolute; top: 4px; bottom: 4px; left: -2px; width: 1px; background: #3c4a53; content: ""; }
.ssh-config-actions > :deep(.n-button), .ssh-config-actions > :deep(.n-dropdown) { flex: 0 0 auto; }
.ssh-config-actions :deep(.n-button) { color: #d5dfe5; background: #26323a; border-color: #41515d; }
.ssh-config-actions :deep(.n-button:not(.n-button--disabled):hover) { color: #101418; background: #9bc7c4; border-color: #9bc7c4; }
.ssh-config-actions :deep(.n-button:not(.n-button--disabled):focus) { color: #ffffff; background: #34434e; border-color: #78909d; }
.ssh-config-actions :deep(.n-button:not(.n-button--disabled):active) { color: #102027; background: #82b2af; border-color: #aed8d5; }
.ssh-config-actions :deep(.n-button:focus-visible) { box-shadow: 0 0 0 2px #171d22, 0 0 0 4px #9bc7c4; }
.ssh-config-actions :deep(.n-button.n-button--disabled) { color: #8999a3; background: #202b32; border-color: #394852; opacity: 1; }
.ssh-config-actions input { display: none; }
.ssh-mobile-sessions { display: none; }
.ssh-status-dot { width: 7px; height: 7px; flex: 0 0 auto; border-radius: 50%; background: #87909a; }
.ssh-status-dot.connecting, .ssh-status-dot.reconnecting, .ssh-status-dot.authenticating { background: #e4b860; }
.ssh-status-dot.connected { background: #66bd83; }
.ssh-status-dot.error { background: #e06c75; }
.ssh-tab-title { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.ssh-tab-pin { flex: 0 0 auto; color: #d4a84c; font-size: 7px; }

@media (max-width: 760px) {
  .ssh-sidebar {
    width: 100%;
    padding:
      calc(10px + env(safe-area-inset-top, 0px))
      calc(10px + env(safe-area-inset-right, 0px))
      calc(10px + env(safe-area-inset-bottom, 0px))
      calc(10px + env(safe-area-inset-left, 0px));
    border-right: 0;
  }
  .ssh-sidebar-collapse { display: none !important; }
  .ssh-mobile-return { display: inline-flex; }
  .ssh-mobile-sessions { padding: 9px; display: grid; gap: 8px; border: 1px solid #34434d; border-radius: 8px; background: #1d262c; }
  .ssh-mobile-sessions-title { display: flex; align-items: center; justify-content: space-between; color: #b9c7cf; font-size: 12px; }
  .ssh-mobile-sessions-title span { min-width: 24px; padding: 1px 7px; border-radius: 999px; background: #30404a; color: #dce6eb; text-align: center; }
  .ssh-mobile-session-list { display: flex; gap: 7px; overflow-x: auto; scrollbar-width: none; }
  .ssh-mobile-session-list::-webkit-scrollbar { display: none; }
  .ssh-mobile-session { flex: 0 0 auto; display: flex; align-items: stretch; overflow: hidden; border: 1px solid #42535e; border-radius: 7px; background: #27343c; }
  .ssh-mobile-session > button { min-height: 34px; padding: 0 9px; display: flex; align-items: center; gap: 7px; border: 0; background: transparent; color: #e0e8ed; }
  .ssh-mobile-session > button:first-child { max-width: 150px; }
  .ssh-mobile-session .ssh-tab-title { max-width: 105px; }
  .ssh-mobile-session-more, .ssh-mobile-session-close { padding: 0 9px !important; border-left: 1px solid #42535e !important; color: #aebbc4 !important; font-size: 18px; }
  .ssh-mobile-session-more { font-weight: 800; letter-spacing: 1px; }
  .ssh-host-view-switch button { min-height: 38px; }
  .ssh-host { grid-template-columns: minmax(0, 1fr) 36px 36px; gap: 4px; }
  .ssh-favorite-button { width: 36px; height: 36px; }
  .ssh-edit-button { width: 36px !important; height: 36px !important; }
}

@media (max-width: 760px) and (display-mode: standalone) {
  .ssh-sidebar {
    padding-top: calc(64px + env(safe-area-inset-top, 0px));
  }
  .ssh-brand-row {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
    height: calc(52px + env(safe-area-inset-top, 0px));
    padding: env(safe-area-inset-top, 0px) 12px 0;
    background: #151a1f;
    border-bottom: 1px solid #27313a;
    box-sizing: border-box;
  }
}

@media (max-width: 760px) {
  :global(html.is-pwa-standalone) .ssh-sidebar {
    padding-top: calc(64px + env(safe-area-inset-top, 0px));
  }
  :global(html.is-pwa-standalone) .ssh-brand-row {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
    height: calc(52px + env(safe-area-inset-top, 0px));
    padding: env(safe-area-inset-top, 0px) 12px 0;
    background: #151a1f;
    border-bottom: 1px solid #27313a;
    box-sizing: border-box;
  }
}
</style>
