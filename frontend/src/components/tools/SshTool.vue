<template>
  <n-config-provider :theme="terminalDarkTheme" :theme-overrides="terminalDarkThemeOverrides" abstract>
    <n-dialog-provider>
      <n-message-provider>
        <ssh-tool-content />
      </n-message-provider>
    </n-dialog-provider>
  </n-config-provider>
</template>

<script setup lang="ts">
import { NConfigProvider, NDialogProvider, NMessageProvider } from "naive-ui";
import { terminalDarkTheme, terminalDarkThemeOverrides } from "../terminal/terminalUiTheme";
import SshToolContent from "./SshToolContent.vue";
</script>
