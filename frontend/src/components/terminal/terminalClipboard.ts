import type { Terminal } from "@xterm/xterm";
import { writeClipboard } from "@/utils/clipboard";

export interface TerminalClipboardOptions {
  copyOnSelect: () => boolean;
  pasteOnRightClick: () => boolean;
  canPaste?: () => boolean;
  canReadClipboard?: () => boolean;
  onCopyError?: () => void;
  onPasteUnavailable?: () => void;
  onPasteError?: (error: unknown) => void;
}

export function attachTerminalClipboard(terminal: Terminal, element: HTMLElement, options: TerminalClipboardOptions) {
  let latestSelection = "";
  let disposed = false;
  const selectionDisposable = terminal.onSelectionChange(() => { latestSelection = terminal.getSelection(); });
  const focusBeforeNativeContextMenu = (event: PointerEvent) => {
    if (event.button !== 2 || !options.pasteOnRightClick()) return;
    if (options.canPaste && !options.canPaste()) return;
    terminal.focus();
  };
  const copySelection = (event: MouseEvent) => {
    if (event.button !== 0) return;
    document.removeEventListener("mouseup", copySelection);
    if (disposed || !options.copyOnSelect()) return;
    const selection = terminal.getSelection() || latestSelection;
    if (!selection) return;
    void writeClipboard(selection).then((copied) => {
      if (!copied && !disposed) options.onCopyError?.();
    }).catch(() => {
      if (!disposed) options.onCopyError?.();
    });
  };
  const beginMouseSelection = (event: MouseEvent) => {
    if (event.button !== 0) return;
    const screen = element.querySelector<HTMLElement>(".xterm-screen");
    if (screen && event.target instanceof Node && !screen.contains(event.target)) return;
    document.removeEventListener("mouseup", copySelection);
    // xterm registers its document-level mouseup listener from its own earlier
    // mousedown handler. Registering here puts copying after selection commit.
    document.addEventListener("mouseup", copySelection);
  };
  const pasteClipboard = (event: MouseEvent) => {
    if (!options.pasteOnRightClick()) return;
    if (options.canPaste && !options.canPaste()) { options.onPasteUnavailable?.(); return; }
    if (!navigator.clipboard?.readText || (options.canReadClipboard && !options.canReadClipboard())) {
      options.onPasteUnavailable?.();
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    void navigator.clipboard.readText().then((text) => {
      if (disposed || !text) return;
      terminal.paste(text);
      terminal.focus();
    }).catch((error) => {
      if (!disposed) options.onPasteError?.(error);
    });
  };
  element.addEventListener("mousedown", beginMouseSelection);
  element.addEventListener("pointerdown", focusBeforeNativeContextMenu, true);
  element.addEventListener("contextmenu", pasteClipboard, true);
  return () => {
    disposed = true;
    selectionDisposable.dispose();
    element.removeEventListener("mousedown", beginMouseSelection);
    document.removeEventListener("mouseup", copySelection);
    element.removeEventListener("pointerdown", focusBeforeNativeContextMenu, true);
    element.removeEventListener("contextmenu", pasteClipboard, true);
  };
}
