<template>
  <n-config-provider :locale="naiveLocale" :date-locale="naiveDateLocale">
    <n-dialog-provider>
      <n-message-provider>
      <div class="app-shell">
        <div class="ios-pwa-statusbar-plate" aria-hidden="true" />
        <header v-if="isHome" class="app-topbar">
          <router-link class="brand-block" to="/">
            <div class="brand-mark">
              <img src="/pwa-icon-192.png" alt="Space Station" />
            </div>
            <div>
              <h1>Space Station</h1>
              <p>轻量工具舱</p>
            </div>
          </router-link>
          <nav class="topbar-actions" aria-label="全局操作">
            <n-dropdown
              trigger="click"
              placement="bottom-end"
              :options="localeMenuOptions"
              :menu-props="() => ({ style: 'max-height: min(70vh, 420px); overflow-y: auto;' })"
              @select="handleLocaleSelect"
            >
              <button class="topbar-action locale-action" type="button" aria-label="切换语言" title="切换语言">
                <n-icon class="topbar-action-icon" size="18" aria-hidden="true">
                  <LanguageOutline />
                </n-icon>
                <span class="topbar-action-label" data-i18n-ignore="true">{{ currentLocaleOption.shortLabel }}</span>
              </button>
            </n-dropdown>
            <router-link class="topbar-action" to="/settings/runtime" aria-label="运行配置" title="运行配置">
              <n-icon class="topbar-action-icon" size="18" aria-hidden="true">
                <SettingsOutline />
              </n-icon>
              <span class="topbar-action-label">运行配置</span>
            </router-link>
          </nav>
        </header>

        <main
          :key="isFullscreen ? 'fullscreen' : 'page'"
          class="workspace"
          :class="{
            'workspace--without-topbar': !isHome,
            'workspace--fullscreen': isFullscreen,
          }"
        >
          <router-view />
        </main>
      </div>
      </n-message-provider>
    </n-dialog-provider>
  </n-config-provider>
</template>

<script setup lang="ts">
import { LanguageOutline, SettingsOutline } from "@vicons/ionicons5";
import { NConfigProvider, NDialogProvider, NDropdown, NIcon, NMessageProvider } from "naive-ui";
import { computed, h, onBeforeUnmount, onMounted, watch } from "vue";
import { RouterLink, RouterView, useRoute } from "vue-router";
import {
  appLocale,
  appLocaleOptions,
  currentLocaleOption,
  naiveDateLocale,
  naiveLocale,
  setAppLocale,
  type AppLocale,
} from "@/i18n";

const route = useRoute();
const isHome = computed(() => route.name === "home");
const isFullscreen = computed(() => route.meta.hideChrome === true);

function resolveStatusBarBg(routeName: unknown): string {
  if (routeName === "ssh") return "#151a1f";
  if (routeName === "serial") return "#151d23";
  if (routeName === "file-manager") return "#fafbfc";
  if (routeName === "net-debug" || routeName === "network-scan" || routeName === "json-formatter") return "#f1f5f9";
  return "#ffffff";
}

function isStandalonePwa(): boolean {
  if (typeof window === "undefined") return false;
  return (
    window.matchMedia?.("(display-mode: standalone)")?.matches ||
    Boolean((window.navigator as Navigator & { standalone?: boolean }).standalone)
  );
}

function syncStandaloneClass() {
  if (typeof document === "undefined") return;
  document.documentElement.classList.toggle("is-pwa-standalone", isStandalonePwa());
}

let standaloneMql: MediaQueryList | null = null;
onMounted(() => {
  syncStandaloneClass();
  standaloneMql = window.matchMedia?.("(display-mode: standalone)") ?? null;
  standaloneMql?.addEventListener?.("change", syncStandaloneClass);
});

onBeforeUnmount(() => {
  standaloneMql?.removeEventListener?.("change", syncStandaloneClass);
});

syncStandaloneClass();

function applySurfaceChrome(bg: string) {
  document.documentElement.style.setProperty("--pwa-statusbar-bg", bg);
  document.documentElement.style.backgroundColor = bg;
  if (document.body) document.body.style.backgroundColor = bg;
  const themeMeta = document.querySelector<HTMLMetaElement>('meta[name="theme-color"]');
  if (themeMeta) {
    themeMeta.content = bg;
  } else {
    const meta = document.createElement("meta");
    meta.name = "theme-color";
    meta.content = bg;
    document.head.appendChild(meta);
  }
}

watch(
  () => route.name,
  (name) => {
    applySurfaceChrome(resolveStatusBarBg(name));
  },
  { immediate: true },
);

const localeMenuOptions = computed(() =>
  appLocaleOptions.map((option) => ({
    key: option.value,
    label: () =>
      h(
        "span",
        {
          "data-i18n-ignore": "true",
          style: {
            display: "inline-flex",
            alignItems: "center",
            justifyContent: "space-between",
            gap: "12px",
            minWidth: "108px",
            fontWeight: appLocale.value === option.value ? "700" : "500",
          },
        },
        [
          h("span", option.label),
          h(
            "span",
            { style: { fontSize: "11px", opacity: appLocale.value === option.value ? "1" : "0.45" } },
            appLocale.value === option.value ? "✓" : option.shortLabel,
          ),
        ],
      ),
  })),
);

function handleLocaleSelect(key: string | number) {
  setAppLocale(String(key) as AppLocale);
}
</script>
