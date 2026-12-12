<template>
  <n-config-provider :locale="naiveLocale" :date-locale="naiveDateLocale">
    <n-dialog-provider>
      <n-message-provider>
      <div class="app-shell">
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
import { computed, h } from "vue";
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
