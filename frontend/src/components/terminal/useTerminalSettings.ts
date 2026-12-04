import { useMessage } from "naive-ui";
import { computed, nextTick, reactive, ref } from "vue";
import type { WebTerminalHandle } from "./WebTerminal.types";
import {
  defaultTerminalPreferences,
  loadTerminalPreferences,
  normalizeTerminalPreferences,
  saveTerminalPreferences,
  terminalThemePalette,
  type TerminalPreferences,
} from "./terminalPreferences";
import { describeTerminalClipboardError, useTerminalClipboardPermission } from "./useTerminalClipboardPermission";

export interface UseTerminalSettingsOptions {
  getTerminalHandles: () => Array<WebTerminalHandle | undefined>;
  getActiveTerminalHandle: () => WebTerminalHandle | undefined;
  saveSuccessMessage?: string;
}

export function useTerminalSettings(options: UseTerminalSettingsOptions) {
  const message = useMessage();
  const terminalSettings = reactive<TerminalPreferences>(loadTerminalPreferences());
  const terminalSettingsDraft = reactive<TerminalPreferences>({ ...terminalSettings });
  const showTerminalSettings = ref(false);
  let clipboardWarningShown = false;
  let clipboardFallbackHintShown = false;

  const {
    clipboardPermissionState,
    clipboardPermissionLabel,
    refreshClipboardPermission,
    requestClipboardPermission,
    canReadClipboardAutomatically,
    markClipboardReadFailed,
    disposeClipboardPermission,
  } = useTerminalClipboardPermission();

  const currentTerminalTheme = computed(() =>
    terminalThemePalette(showTerminalSettings.value ? terminalSettingsDraft.themeId : terminalSettings.themeId),
  );

  function openTerminalSettings() {
    Object.assign(terminalSettingsDraft, terminalSettings);
    showTerminalSettings.value = true;
    void refreshClipboardPermission();
  }

  function resetTerminalAppearanceDraft() {
    Object.assign(terminalSettingsDraft, {
      themeId: defaultTerminalPreferences.themeId,
      fontFamily: defaultTerminalPreferences.fontFamily,
      fontSize: defaultTerminalPreferences.fontSize,
      lineHeight: defaultTerminalPreferences.lineHeight,
      letterSpacing: defaultTerminalPreferences.letterSpacing,
    });
  }

  function applySettingsToHandles() {
    const theme = terminalThemePalette(terminalSettings.themeId);
    options.getTerminalHandles().forEach((handle) => handle?.setAppearance({
      fontFamily: terminalSettings.fontFamily,
      fontSize: terminalSettings.fontSize,
      lineHeight: terminalSettings.lineHeight,
      letterSpacing: terminalSettings.letterSpacing,
      theme,
    }));
  }

  function saveTerminalSettings() {
    Object.assign(terminalSettings, saveTerminalPreferences(normalizeTerminalPreferences(terminalSettingsDraft)));
    Object.assign(terminalSettingsDraft, terminalSettings);
    applySettingsToHandles();
    showTerminalSettings.value = false;
    message.success(options.saveSuccessMessage ?? "终端设置已同步应用到 SSH 与串口；回滚行数对新终端生效");
  }

  function replaceTerminalSettings(next: Partial<TerminalPreferences>) {
    Object.assign(terminalSettings, saveTerminalPreferences(normalizeTerminalPreferences(next)));
    Object.assign(terminalSettingsDraft, terminalSettings);
    applySettingsToHandles();
  }

  function setShowCommandComposer(visible: boolean) {
    if (terminalSettings.showCommandComposer === visible) return;
    terminalSettings.showCommandComposer = visible;
    terminalSettingsDraft.showCommandComposer = visible;
    saveTerminalPreferences(terminalSettings);
  }

  function toggleCommandComposer() {
    setShowCommandComposer(!terminalSettings.showCommandComposer);
    nextTick(() => {
      const handle = options.getActiveTerminalHandle();
      handle?.fit();
      handle?.focus();
    });
  }

  function warnClipboardAccess(content: string) {
    if (clipboardWarningShown) return;
    clipboardWarningShown = true;
    message.warning(content);
  }

  function notifyClipboardFallbackHint(content: string) {
    if (clipboardFallbackHintShown) return;
    clipboardFallbackHintShown = true;
    message.info(content);
  }

  async function requestClipboardAccess() {
    try {
      const state = await requestClipboardPermission();
      clipboardFallbackHintShown = false;
      message.success(
        state === "granted"
          ? "剪贴板读取权限已允许，右键可以自动粘贴"
          : "剪贴板读取成功；此浏览器仍会使用原生右键菜单按次粘贴",
      );
    } catch (error) {
      await refreshClipboardPermission();
      message.error(describeTerminalClipboardError(error));
    }
  }

  return {
    terminalSettings,
    terminalSettingsDraft,
    showTerminalSettings,
    currentTerminalTheme,
    clipboardPermissionState,
    clipboardPermissionLabel,
    openTerminalSettings,
    resetTerminalAppearanceDraft,
    saveTerminalSettings,
    replaceTerminalSettings,
    setShowCommandComposer,
    toggleCommandComposer,
    warnClipboardAccess,
    notifyClipboardFallbackHint,
    requestClipboardAccess,
    refreshClipboardPermission,
    canReadClipboardAutomatically,
    markClipboardReadFailed,
    disposeClipboardPermission,
  };
}
