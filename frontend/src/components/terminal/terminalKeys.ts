import type { Terminal } from "@xterm/xterm";

export type TerminalModifier = "ctrl" | "alt";

export type TerminalSpecialKey =
  | "escape"
  | "tab"
  | "arrowLeft"
  | "arrowDown"
  | "arrowUp"
  | "arrowRight"
  | "home"
  | "end"
  | "pageUp"
  | "pageDown"
  | "pipe"
  | "slash"
  | "dash"
  | "tilde";

export interface ModifierTarget {
  ctrlModifier: boolean;
  altModifier: boolean;
}

export function controlCharacter(data: string): string {
  if (data.length !== 1) return data;
  if (data === "/") return "\x1f";
  if (data === "?") return "\x7f";
  const code = data.toUpperCase().charCodeAt(0);
  return code >= 64 && code <= 95 ? String.fromCharCode(code - 64) : data;
}

export function applyTerminalModifiers(target: ModifierTarget, data: string): string {
  const useCtrl = target.ctrlModifier;
  const useAlt = target.altModifier;
  target.ctrlModifier = false;
  target.altModifier = false;
  const result = useCtrl ? controlCharacter(data) : data;
  return useAlt ? `\x1b${result}` : result;
}

const ARROW_KEY_FINALS: Partial<Record<TerminalSpecialKey, string>> = {
  arrowLeft: "D",
  arrowDown: "B",
  arrowUp: "A",
  arrowRight: "C",
};

const SPECIAL_KEY_MAP: Partial<Record<TerminalSpecialKey, string>> = {
  escape: "\x1b",
  tab: "\t",
  home: "\x1b[H",
  end: "\x1b[F",
  pageUp: "\x1b[5~",
  pageDown: "\x1b[6~",
  pipe: "|",
  slash: "/",
  dash: "-",
  tilde: "~",
};

export function buildSpecialKeySequence(
  target: ModifierTarget,
  key: TerminalSpecialKey,
  terminal?: Terminal,
): string {
  const useCtrl = target.ctrlModifier;
  const useAlt = target.altModifier;
  target.ctrlModifier = false;
  target.altModifier = false;

  const arrowFinal = ARROW_KEY_FINALS[key];
  if (arrowFinal) {
    if (useCtrl || useAlt) {
      const modifier = useCtrl && useAlt ? 7 : useCtrl ? 5 : 3;
      return `\x1b[1;${modifier}${arrowFinal}`;
    }
    return terminal?.modes.applicationCursorKeysMode ? `\x1bO${arrowFinal}` : `\x1b[${arrowFinal}`;
  }

  let data = SPECIAL_KEY_MAP[key] || "";
  if (useCtrl) data = controlCharacter(data);
  if (useAlt) data = `\x1b${data}`;
  return data;
}
