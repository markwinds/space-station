import {
  CalendarOutline,
  CheckmarkCircleOutline,
  ClipboardOutline,
  CodeSlashOutline,
  ConstructOutline,
  CubeOutline,
  GitCompareOutline,
  KeyOutline,
  KeypadOutline,
  SwapHorizontalOutline,
  TerminalOutline,
  HardwareChipOutline,
  ExtensionPuzzleOutline,
  CameraOutline,
  CarSportOutline,
  DocumentTextOutline,
  FolderOpenOutline,
  PaperPlaneOutline,
  PulseOutline,
  RadioOutline,
  ScanOutline,
  WifiOutline,
} from "@vicons/ionicons5";

export type ToolId = "docs" | "clipboard" | "jsonFormatter" | "codecLab" | "textCompare" | "screenshot" | "fileManager" | "certificate" | "authenticator" | "timeManager" | "habits" | "vehicleLab" | "transfer" | "networkScan" | "netDebug" | "webhookMock" | "watchdog" | "ssh" | "serial" | "irRemote" | "terminalPlugins" | "runtime";

export interface ToolDefinition {
  id: ToolId;
  title: string;
  description: string;
  category: string;
  icon: unknown;
  path: string;
  disabled?: boolean;
}

export const tools: ToolDefinition[] = [
  {
    id: "docs",
    title: "文档笔记",
    description: "类 Typora 实时 Markdown 编辑，支持图片标注与离线 draw.io 画图",
    category: "Notes",
    icon: DocumentTextOutline,
    path: "/tools/docs",
  },
  {
    id: "clipboard",
    title: "跨设备剪切板",
    description: "多端实时同步文本、截图与临时文件，支持阅后即焚、定时过期与扫码打开",
    category: "Sync",
    icon: ClipboardOutline,
    path: "/tools/clipboard",
  },
  {
    id: "fileManager",
    title: "文件管理器",
    description: "浏览和管理运行 Space Station 的本机文件",
    category: "Local",
    icon: FolderOpenOutline,
    path: "/tools/files",
  },
  {
    id: "screenshot",
    title: "浏览器截屏",
    description: "捕获页面并裁剪、打码和添加常用标注",
    category: "Capture",
    icon: CameraOutline,
    path: "/tools/screenshot",
  },
  {
    id: "textCompare",
    title: "文件对比",
    description: "比较文本和二进制文件差异",
    category: "Compare",
    icon: GitCompareOutline,
    path: "/tools/file-compare",
  },
  {
    id: "jsonFormatter",
    title: "代码格式化",
    description: "校验、美化、压缩与互转 JSON、XML、HTML、SQL、CSS 与 YAML",
    category: "Formatter",
    icon: CodeSlashOutline,
    path: "/tools/json-formatter",
  },
  {
    id: "codecLab",
    title: "编解码与换算",
    description: "Base64/Hex/URL、MD5/SHA/CRC、AES、JWT、Cron、32位寄存器、IEEE-754 与 CIDR 子网",
    category: "Codec",
    icon: ConstructOutline,
    path: "/tools/codec-lab",
  },
  {
    id: "certificate",
    title: "证书助手",
    description: "生成、签发和解析 X.509 证书",
    category: "Security",
    icon: KeyOutline,
    path: "/tools/certificate",
  },
  {
    id: "authenticator",
    title: "认证器",
    description: "生成和管理 TOTP 动态验证码",
    category: "Security",
    icon: KeypadOutline,
    path: "/tools/authenticator",
  },
  {
    id: "timeManager",
    title: "时间管理器",
    description: "多计划表、树状任务、过滤器和日历视图",
    category: "Planning",
    icon: CalendarOutline,
    path: "/tools/time-manager",
  },
  {
    id: "habits",
    title: "习惯养成",
    description: "培养行动、减少干扰并回顾长期变化",
    category: "Wellbeing",
    icon: CheckmarkCircleOutline,
    path: "/tools/habits",
  },
  {
    id: "vehicleLab",
    title: "车感训练",
    description: "从第一性原理理解车辆转向轨迹、扫掠区与窄路停车技巧",
    category: "Simulation",
    icon: CarSportOutline,
    path: "/tools/vehicle-lab",
  },
  {
    id: "transfer",
    title: "差分传输",
    description: "使用块匹配和 SHA-256 传输多个文件",
    category: "Transfer",
    icon: SwapHorizontalOutline,
    path: "/tools/transfer",
  },
  {
    id: "networkScan",
    title: "网络扫描",
    description: "发现网段内可达主机、延时和常用服务",
    category: "Network",
    icon: ScanOutline,
    path: "/tools/network-scan",
  },
  {
    id: "netDebug",
    title: "网络调试",
    description: "类 Postman 多协议调试台，支持 HTTP、WebSocket、SSE、TCP/TLS/UDP 与环境变量",
    category: "Network",
    icon: PaperPlaneOutline,
    path: "/tools/net-debug",
  },
  {
    id: "webhookMock",
    title: "Webhook 与 Mock",
    description: "实时抓包回调请求并自定义多路由 Mock 响应、状态码、延迟与动态模板",
    category: "Network",
    icon: RadioOutline,
    path: "/tools/webhook-mock",
  },
  {
    id: "watchdog",
    title: "服务监控哨兵",
    description: "定时探活 HTTP/TCP/TLS 证书到期状态，展示可用率心跳与 Webhook 故障告警",
    category: "Network",
    icon: PulseOutline,
    path: "/tools/watchdog",
  },
  {
    id: "ssh",
    title: "远程终端",
    description: "管理 SSH 与 Telnet 主机并打开远程终端",
    category: "Remote",
    icon: TerminalOutline,
    path: "/tools/ssh",
  },
  {
    id: "serial",
    title: "串口终端",
    description: "连接浏览器、服务器串口或局域网 TCP 透传模块",
    category: "Device",
    icon: HardwareChipOutline,
    path: "/tools/serial",
  },
  {
    id: "irRemote",
    title: "红外遥控",
    description: "通过 ESP32 长连接远程控制格力等空调与通用红外家电，支持红外抓包学习",
    category: "Device",
    icon: WifiOutline,
    path: "/tools/ir-remote",
  },
  {
    id: "terminalPlugins",
    title: "终端插件",
    description: "管理串口与 SSH 的后端 JavaScript 自动化",
    category: "Automation",
    icon: ExtensionPuzzleOutline,
    path: "/tools/terminal-plugins",
  },
  {
    id: "runtime",
    title: "运行配置",
    description: "管理数据目录、日志级别和后端端口",
    category: "Settings",
    icon: CubeOutline,
    path: "/settings/runtime",
  },
];

export function isLocalAccess() {
  const hostname = window.location.hostname.toLowerCase();
  return hostname === "localhost" || hostname.endsWith(".localhost") || hostname === "::1" ||
    hostname === "[::1]" || /^127(?:\.\d{1,3}){3}$/.test(hostname);
}

export function isToolAvailable(tool: ToolDefinition) {
  return !tool.disabled && (tool.id !== "fileManager" || isLocalAccess());
}

export function findTool(id: ToolId) {
  return tools.find((tool) => tool.id === id);
}
