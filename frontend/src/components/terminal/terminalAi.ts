import type { AiTerminalContextPayload } from "@/api";
import type { WebTerminalHandle } from "./WebTerminal.types";

export type TerminalAiMode = "ssh" | "serial";
export type TerminalAiContextMode = "auto" | "selection" | "tail50" | "tail100" | "tail200" | "none";

export interface TerminalAiSnapshotMeta {
  title?: string;
  protocol?: string;
  target?: string;
  baudRate?: number;
  receiveMode?: string;
  sendMode?: string;
  lineEnding?: string;
}

export interface TerminalAiExtractedContext {
  source: "selection" | "tail" | "none";
  text: string;
  lineCount: number;
  charCount: number;
  redactedCount: number;
  meta: TerminalAiSnapshotMeta;
}

export interface AssistantSegmentText {
  type: "text";
  html: string;
}

export interface AssistantSegmentCode {
  type: "code";
  language: string;
  code: string;
  isCommand: boolean;
  dangerReason: string;
}

export type AssistantSegment = AssistantSegmentText | AssistantSegmentCode;

export interface TerminalAiQuickPrompt {
  label: string;
  prompt: string;
}

const MAX_CONTEXT_CHARS = 18000;

export function quickPromptsForMode(mode: TerminalAiMode): TerminalAiQuickPrompt[] {
  if (mode === "serial") {
    return [
      { label: "分析启动日志", prompt: "请分析当前串口输出中的启动流程、报错或卡死原因，并给出排查建议。" },
      { label: "解析 HEX 报文", prompt: "请解析当前串口输出中的十六进制报文结构，检查帧头、长度、字段含义及校验和。" },
      { label: "排查通信异常", prompt: "当前串口通信存在异常，请根据输出判断可能的原因（波特率、接线、流控、协议或指令格式）并给出验证步骤。" },
      { label: "生成调试/AT 指令", prompt: "请根据当前设备上下文给出常用的只读状态查询和诊断指令。" },
    ];
  }
  return [
    { label: "诊断当前报错", prompt: "请分析终端输出中的报错原因，给出最可能的根因和修复步骤。" },
    { label: "解释终端输出", prompt: "请用简洁的语言解释当前终端输出的关键信息与状态。" },
    { label: "排查 CPU/内存/磁盘", prompt: "请给我一组安全的只读命令，快速排查系统 CPU、内存、磁盘和关键进程占用。" },
    { label: "排查端口与网络", prompt: "请给我一组排查端口监听、进程对应关系以及网络连通性的常用命令。" },
  ];
}

export function redactSensitiveText(input: string): { text: string; count: number } {
  let count = 0;
  let text = input;

  // PEM private key blocks
  text = text.replace(
    /-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----[\s\S]*?-----END [A-Z0-9 ]*PRIVATE KEY-----/g,
    () => {
      count += 1;
      return "[REDACTED_PRIVATE_KEY]";
    },
  );

  // Authorization Bearer / Basic headers
  text = text.replace(
    /\b(Authorization\s*:\s*(?:Bearer|Basic)\s+)([^\s'"`]+)/gi,
    (_m, prefix: string) => {
      count += 1;
      return `${prefix}[REDACTED]`;
    },
  );

  // Key=value / JSON-like secrets
  text = text.replace(
    /((?:password|passwd|pwd|secret|api[_-]?key|access[_-]?token|refresh[_-]?token|private[_-]?key)\s*[:=]\s*["']?)([^\s"',;}{]{4,})/gi,
    (_m, prefix: string) => {
      count += 1;
      return `${prefix}[REDACTED]`;
    },
  );

  // Common API key prefixes (sk-..., ghp_..., glpat-...)
  text = text.replace(/\b(?:sk-[A-Za-z0-9_-]{16,}|ghp_[A-Za-z0-9]{20,}|glpat-[A-Za-z0-9_-]{16,})\b/g, () => {
    count += 1;
    return "[REDACTED_TOKEN]";
  });

  return { text, count };
}

function countNonEmptyLines(text: string): number {
  if (!text) return 0;
  return text.split(/\r?\n/).length;
}

function takeTailLines(bufferText: string, maxLines: number): string {
  const lines = bufferText.replace(/\r\n/g, "\n").split("\n");
  while (lines.length > 0 && lines[lines.length - 1].trim() === "") {
    lines.pop();
  }
  const sliced = lines.slice(-maxLines);
  let joined = sliced.join("\n");
  if (joined.length > MAX_CONTEXT_CHARS) {
    joined = joined.slice(joined.length - MAX_CONTEXT_CHARS);
  }
  return joined;
}

export function extractTerminalContext(
  handle: WebTerminalHandle | undefined,
  mode: TerminalAiContextMode,
  redact: boolean,
  meta: TerminalAiSnapshotMeta,
): TerminalAiExtractedContext {
  if (!handle || mode === "none") {
    return { source: "none", text: "", lineCount: 0, charCount: 0, redactedCount: 0, meta };
  }

  const selection = (handle.getTerminal()?.getSelection() ?? "").trim();
  let source: "selection" | "tail" | "none" = "none";
  let raw = "";

  if (mode === "selection") {
    if (selection) {
      source = "selection";
      raw = selection.slice(0, MAX_CONTEXT_CHARS);
    }
  } else if (mode === "auto" && selection) {
    source = "selection";
    raw = selection.slice(0, MAX_CONTEXT_CHARS);
  } else {
    const maxLines = mode === "tail50" ? 50 : mode === "tail200" ? 200 : 100;
    const bufferText = handle.getBufferText();
    raw = takeTailLines(bufferText, maxLines);
    source = raw ? "tail" : "none";
  }

  if (!raw) {
    return { source: "none", text: "", lineCount: 0, charCount: 0, redactedCount: 0, meta };
  }

  let finalText = raw;
  let redactedCount = 0;
  if (redact) {
    const redacted = redactSensitiveText(raw);
    finalText = redacted.text;
    redactedCount = redacted.count;
  }

  return {
    source,
    text: finalText,
    lineCount: countNonEmptyLines(finalText),
    charCount: finalText.length,
    redactedCount,
    meta,
  };
}

export function toTerminalContextPayload(extracted: TerminalAiExtractedContext): AiTerminalContextPayload | undefined {
  const hasMeta = Boolean(
    extracted.meta.title ||
      extracted.meta.protocol ||
      extracted.meta.target ||
      extracted.meta.baudRate ||
      extracted.meta.receiveMode ||
      extracted.meta.sendMode,
  );
  if (extracted.source === "none" && !hasMeta) return undefined;
  return {
    ...(extracted.source !== "none"
      ? {
          source: extracted.source,
          text: extracted.text,
          lineCount: extracted.lineCount,
        }
      : {}),
    ...extracted.meta,
  };
}

const DANGER_PATTERNS: Array<{ pattern: RegExp; reason: string }> = [
  { pattern: /\brm\s+-[a-zA-Z]*[rf][a-zA-Z]*\s+/, reason: "递归/强制删除文件" },
  { pattern: /\bmkfs(?:\.[a-z0-9]+)?\b/, reason: "格式化文件系统" },
  { pattern: /\bdd\s+.*\bof=\/dev\//, reason: "直接覆写块设备" },
  { pattern: />\s*\/dev\/(?:sd|nvme|mmcblk|vd|hd)/, reason: "重定向覆写磁盘设备" },
  { pattern: /\b(?:reboot|shutdown|poweroff|halt|init\s+[06])\b/, reason: "重启或关机将中断连接" },
  { pattern: /\bchmod\s+-R\s+777\s+\//, reason: "递归修改根目录权限" },
  { pattern: /\b(?:flash_erase|mtd\s+erase|uboot.*erase|erase\s+all)\b/i, reason: "擦除设备闪存" },
  { pattern: /\biptables\s+-F\b|\bufw\s+reset\b/, reason: "清空防火墙规则可能导致失联" },
  { pattern: /:\(\)\s*\{\s*:\|:\s*&\s*\}\s*;:/, reason: "Fork 炸弹" },
];

export function detectDangerousCommand(code: string): string {
  for (const item of DANGER_PATTERNS) {
    if (item.pattern.test(code)) return item.reason;
  }
  return "";
}

const NON_COMMAND_LANGS = new Set([
  "json",
  "yaml",
  "yml",
  "xml",
  "html",
  "css",
  "markdown",
  "md",
  "diff",
  "log",
  "terminal",
  "csv",
  "tsv",
  "mermaid",
]);

function escapeHtml(text: string): string {
  return text
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function renderInlineMarkdown(line: string): string {
  let html = escapeHtml(line);
  html = html.replace(/`([^`]+)`/g, "<code>$1</code>");
  html = html.replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>");
  html = html.replace(/\*([^*]+)\*/g, "<em>$1</em>");
  return html;
}

function renderProseBlock(raw: string): string {
  const lines = raw.replace(/\r\n/g, "\n").split("\n");
  const out: string[] = [];
  let inList = false;

  const closeList = () => {
    if (inList) {
      out.push("</ul>");
      inList = false;
    }
  };

  for (const rawLine of lines) {
    const trimmed = rawLine.trim();
    if (!trimmed) {
      closeList();
      continue;
    }
    const headingMatch = trimmed.match(/^(#{1,4})\s+(.*)$/);
    if (headingMatch) {
      closeList();
      const level = Math.min(headingMatch[1].length + 2, 6);
      out.push(`<h${level}>${renderInlineMarkdown(headingMatch[2])}</h${level}>`);
      continue;
    }
    const listMatch = trimmed.match(/^(?:[-*+]|(\d+)\.)\s+(.*)$/);
    if (listMatch) {
      if (!inList) {
        out.push("<ul>");
        inList = true;
      }
      out.push(`<li>${renderInlineMarkdown(listMatch[2])}</li>`);
      continue;
    }
    closeList();
    out.push(`<p>${renderInlineMarkdown(rawLine)}</p>`);
  }
  closeList();
  return out.join("");
}

export function parseAssistantContent(markdown: string): AssistantSegment[] {
  if (!markdown) return [];
  const segments: AssistantSegment[] = [];
  const fenceRegex = /```([a-zA-Z0-9_+-]*)\n([\s\S]*?)(?:```|$)/g;
  let lastIndex = 0;
  let match: RegExpExecArray | null;

  while ((match = fenceRegex.exec(markdown)) !== null) {
    const before = markdown.slice(lastIndex, match.index);
    if (before.trim()) {
      segments.push({ type: "text", html: renderProseBlock(before) });
    }
    const language = (match[1] || "").trim().toLowerCase();
    const code = match[2].replace(/\n$/, "");
    if (code.trim()) {
      const isCommand = !NON_COMMAND_LANGS.has(language);
      segments.push({
        type: "code",
        language: language || "shell",
        code,
        isCommand,
        dangerReason: isCommand ? detectDangerousCommand(code) : "",
      });
    }
    lastIndex = fenceRegex.lastIndex;
  }

  const tail = markdown.slice(lastIndex);
  if (tail.trim()) {
    segments.push({ type: "text", html: renderProseBlock(tail) });
  }
  return segments;
}

export function buildSnippetNameFromCommand(command: string): string {
  const firstLine = command
    .split(/\r?\n/)
    .map((line) => line.trim())
    .find((line) => line.length > 0 && !line.startsWith("#")) ?? command.trim();
  const compact = firstLine.replace(/\s+/g, " ");
  return compact.length > 26 ? `${compact.slice(0, 26)}…` : compact || "AI 命令";
}

export function extractTerminalOutputDelta(beforeText: string, afterText: string, maxChars = 12000): string {
  const afterNormalized = afterText.replace(/\r\n/g, "\n");
  if (!afterNormalized.trim()) return "";
  if (!beforeText.trim()) {
    return truncateMiddle(afterNormalized.trim(), maxChars);
  }

  const beforeLines = beforeText.replace(/\r\n/g, "\n").split("\n");
  const afterLines = afterNormalized.split("\n");

  // Fast path: unchanged prefix lines (common when scrollback has not evicted lines).
  let commonPrefix = 0;
  const minLen = Math.min(beforeLines.length, afterLines.length);
  while (commonPrefix < minLen && beforeLines[commonPrefix] === afterLines[commonPrefix]) {
    commonPrefix += 1;
  }

  let deltaLines: string[];
  if (commonPrefix >= Math.max(1, beforeLines.length - 1)) {
    // Include the last prompt line if the command was echoed on the same line.
    const startIdx = Math.max(0, commonPrefix - (commonPrefix === beforeLines.length ? 0 : 1));
    deltaLines = afterLines.slice(startIdx);
  } else {
    // Scrollback shifted: anchor on the last few non-empty lines of beforeLines.
    const anchorSize = Math.min(6, beforeLines.length);
    const anchor = beforeLines.slice(beforeLines.length - anchorSize);
    let anchorEnd = -1;
    for (let i = afterLines.length - anchorSize; i >= 0; i -= 1) {
      let matched = true;
      for (let j = 0; j < anchorSize; j += 1) {
        if (afterLines[i + j] !== anchor[j]) {
          matched = false;
          break;
        }
      }
      if (matched) {
        anchorEnd = i + anchorSize;
        break;
      }
    }
    if (anchorEnd >= 0) {
      deltaLines = afterLines.slice(anchorEnd);
    } else {
      deltaLines = afterLines.slice(-120);
    }
  }

  const joined = deltaLines.join("\n").replace(/^\n+|\n+$/g, "");
  return truncateMiddle(joined, maxChars);
}

function truncateMiddle(text: string, maxChars: number): string {
  if (text.length <= maxChars) return text;
  const headSize = Math.floor(maxChars * 0.45);
  const tailSize = maxChars - headSize;
  const omitted = text.length - headSize - tailSize;
  return `${text.slice(0, headSize)}\n\n[... 中间省略 ${omitted} 字符 ...]\n\n${text.slice(text.length - tailSize)}`;
}

export function buildRunAndObserveMessage(
  command: string,
  capturedOutput: string,
  mode: TerminalAiMode,
): string {
  const lang = mode === "serial" ? "text" : "bash";
  if (!capturedOutput.trim()) {
    return (
      `我已执行命令：\n\`\`\`${lang}\n${command}\n\`\`\`\n\n` +
      `终端在等待时间内没有返回新增文本输出（可能命令静默成功、无匹配结果，或仍在后台执行）。请结合上下文给出下一步建议。`
    );
  }
  const lineCount = capturedOutput.split(/\r?\n/).length;
  return (
    `我已执行命令：\n\`\`\`${lang}\n${command}\n\`\`\`\n\n` +
    `终端新增输出（共 ${lineCount} 行）：\n\`\`\`terminal\n${capturedOutput}\n\`\`\`\n\n` +
    `请根据上述实际输出继续分析：如果已定位原因请直接给出结论与修复方案；若仍需进一步排查，请给出下一条安全的只读诊断命令。`
  );
}
