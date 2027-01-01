import { defineAsyncComponent } from "vue";
import { createRouter, createWebHistory } from "vue-router";
import HomeView from "@/views/HomeView.vue";
import ToolView from "@/views/ToolView.vue";
import { findTool, isLocalAccess, tools } from "@/tools";
import { recordRecentTool } from "@/toolPreferences";

function reloadOnChunkError(error: unknown) {
  const message = error instanceof Error ? error.message : String(error);
  if (!/Failed to fetch dynamically imported module|Importing a module script failed|error loading dynamically imported module/i.test(message)) {
    return;
  }

  const reloadKey = "space-station:chunk-reload";
  if (sessionStorage.getItem(reloadKey) === "1") {
    return;
  }
  sessionStorage.setItem(reloadKey, "1");
  window.location.reload();
}

function lazyTool(loader: () => Promise<any>) {
  return defineAsyncComponent({
    loader,
    onError(error, _retry, fail) {
      reloadOnChunkError(error);
      fail();
    },
  });
}

const JsonFormatterTool = lazyTool(() => import("@/components/tools/JsonFormatterTool.vue"));
const CodecLabTool = lazyTool(() => import("@/components/tools/CodecLabTool.vue"));
const TimeManagerTool = lazyTool(() => import("@/components/tools/TimeManagerTool.vue"));
const HabitTool = lazyTool(() => import("@/components/tools/HabitTool.vue"));
const TransferTool = lazyTool(() => import("@/components/tools/TransferTool.vue"));
const NetworkScanTool = lazyTool(() => import("@/components/tools/NetworkScanTool.vue"));
const NetDebugTool = lazyTool(() => import("@/components/tools/NetDebugTool.vue"));
const WebhookMockTool = lazyTool(() => import("@/components/tools/WebhookMockTool.vue"));
const WatchdogTool = lazyTool(() => import("@/components/tools/WatchdogTool.vue"));
const SshTool = lazyTool(() => import("@/components/tools/SshTool.vue"));
const SerialTool = lazyTool(() => import("@/components/tools/SerialTool.vue"));
const IrRemoteTool = lazyTool(() => import("@/components/tools/IrRemoteTool.vue"));
const AuthenticatorTool = lazyTool(() => import("@/components/tools/AuthenticatorTool.vue"));
const TerminalPluginTool = lazyTool(() => import("@/components/tools/TerminalPluginTool.vue"));
const TextCompareTool = lazyTool(() => import("@/components/tools/TextCompareTool.vue"));
const ScreenshotTool = lazyTool(() => import("@/components/tools/ScreenshotTool.vue"));
const FileManagerTool = lazyTool(() => import("@/components/tools/FileManagerTool.vue"));
const DocsTool = lazyTool(() => import("@/components/tools/DocsTool.vue"));
const ClipboardTool = lazyTool(() => import("@/components/tools/ClipboardTool.vue"));
const VehicleLabTool = lazyTool(() => import("@/components/tools/VehicleLabTool.vue"));
const CertificateTool = lazyTool(() => import("@/components/tools/CertificateTool.vue"));
const RuntimeSettings = lazyTool(() => import("@/components/settings/RuntimeSettings.vue"));

const router = createRouter({
  history: createWebHistory("/web/"),
  scrollBehavior: () => ({ left: 0, top: 0 }),
  routes: [
    {
      path: "/",
      name: "home",
      component: HomeView,
    },
    {
      path: "/tools/docs",
      name: "docs",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("docs"),
        component: DocsTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/clipboard",
      name: "clipboard",
      component: ToolView,
      props: {
        tool: findTool("clipboard"),
        component: ClipboardTool,
      },
    },
    {
      path: "/tools/files",
      name: "file-manager",
      component: ToolView,
      meta: { hideChrome: true, localOnly: true },
      props: {
        tool: findTool("fileManager"),
        component: FileManagerTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/screenshot",
      name: "screenshot",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("screenshot"),
        component: ScreenshotTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/file-compare",
      alias: "/tools/text-compare",
      name: "file-compare",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("textCompare"),
        component: TextCompareTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/json-formatter",
      alias: "/tools/formatter",
      name: "json-formatter",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("jsonFormatter"),
        component: JsonFormatterTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/codec-lab",
      name: "codec-lab",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("codecLab"),
        component: CodecLabTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/certificate",
      name: "certificate",
      component: ToolView,
      props: {
        tool: findTool("certificate"),
        component: CertificateTool,
      },
    },
    {
      path: "/tools/authenticator",
      name: "authenticator",
      component: ToolView,
      props: {
        tool: findTool("authenticator"),
        component: AuthenticatorTool,
      },
    },
    {
      path: "/tools/time-manager",
      name: "time-manager",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("timeManager"),
        component: TimeManagerTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/habits",
      name: "habits",
      component: ToolView,
      props: {
        tool: findTool("habits"),
        component: HabitTool,
      },
    },
    {
      path: "/tools/vehicle-lab",
      name: "vehicle-lab",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("vehicleLab"),
        component: VehicleLabTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/transfer",
      name: "transfer",
      component: ToolView,
      props: {
        tool: findTool("transfer"),
        component: TransferTool,
      },
    },
    {
      path: "/tools/network-scan",
      name: "network-scan",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("networkScan"),
        component: NetworkScanTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/net-debug",
      name: "net-debug",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("netDebug"),
        component: NetDebugTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/webhook-mock",
      name: "webhook-mock",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("webhookMock"),
        component: WebhookMockTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/watchdog",
      name: "watchdog",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("watchdog"),
        component: WatchdogTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/ssh",
      name: "ssh",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("ssh"),
        component: SshTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/serial",
      name: "serial",
      component: ToolView,
      meta: { hideChrome: true },
      props: {
        tool: findTool("serial"),
        component: SerialTool,
        hideHeader: true,
      },
    },
    {
      path: "/tools/ir-remote",
      name: "ir-remote",
      component: ToolView,
      props: {
        tool: findTool("irRemote"),
        component: IrRemoteTool,
      },
    },
    {
      path: "/tools/terminal-plugins",
      name: "terminal-plugins",
      component: ToolView,
      props: {
        tool: findTool("terminalPlugins"),
        component: TerminalPluginTool,
      },
    },
    {
      path: "/settings/runtime",
      name: "runtime-settings",
      component: ToolView,
      props: {
        tool: findTool("runtime"),
        component: RuntimeSettings,
      },
    },
    {
      path: "/:pathMatch(.*)*",
      redirect: "/",
    },
  ],
});

router.beforeEach((to) => {
  if (to.meta.localOnly === true && !isLocalAccess()) return { name: "home" };
  return true;
});

router.onError((error) => {
  reloadOnChunkError(error);
});

if (typeof window !== "undefined") {
  window.addEventListener("vite:preloadError", (event) => {
    event.preventDefault();
    reloadOnChunkError(new Error("Failed to fetch dynamically imported module"));
  });
}

router.afterEach((to) => {
  sessionStorage.removeItem("space-station:chunk-reload");
  const tool = tools.find((item) => item.id !== "runtime" && to.matched.some((record) => record.path === item.path));
  if (tool && !tool.disabled) recordRecentTool(tool.id);

  if (typeof document !== "undefined" && typeof window !== "undefined") {
    const active = document.activeElement as HTMLElement | null;
    if (active && active !== document.body && typeof active.blur === "function") {
      active.blur();
    }

    if (to.meta.hideChrome !== true) {
      const lockClasses = ["ssh-page-lock", "serial-page-lock", "time-manager-page-lock"];
      document.documentElement.classList.remove(...lockClasses);
      document.body.classList.remove(...lockClasses);
      document.documentElement.style.overflow = "";
      document.body.style.overflow = "";

      requestAnimationFrame(() => {
        const workspace = document.querySelector<HTMLElement>(".workspace");
        if (workspace) workspace.scrollTop = 0;
        window.scrollTo(0, 0);
      });
    }
  }
});

export default router;
