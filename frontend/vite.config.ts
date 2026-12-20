import { readFileSync } from "node:fs";
import { fileURLToPath, URL } from "node:url";
import vue from "@vitejs/plugin-vue";
import { defineConfig, type Plugin } from "vite";
import { visualizer } from "rollup-plugin-visualizer";

function inlineAppleTouchIcon(): Plugin {
  const iconPath = fileURLToPath(new URL("./public/apple-touch-icon.png", import.meta.url));
  return {
    name: "inline-apple-touch-icon",
    transformIndexHtml(html) {
      const base64 = readFileSync(iconPath).toString("base64");
      return html.replace(
        /(<link\s+rel="apple-touch-icon"[^>]*\shref=")[^"]+(")/,
        `$1data:image/png;base64,${base64}$2`,
      );
    },
  };
}

function resolveManualChunk(id: string): string | undefined {
  const normalized = id.replace(/\\/g, "/");
  if (!normalized.includes("/node_modules/")) {
    return undefined;
  }
  if (
    normalized.includes("/node_modules/vue/") ||
    normalized.includes("/node_modules/@vue/") ||
    normalized.includes("/node_modules/vue-router/")
  ) {
    return "vendor-vue";
  }
  if (normalized.includes("/node_modules/axios/")) {
    return "vendor-axios";
  }
  if (
    normalized.includes("/node_modules/vueuc/") ||
    normalized.includes("/node_modules/vooks/") ||
    normalized.includes("/node_modules/seemly/") ||
    normalized.includes("/node_modules/css-render/") ||
    normalized.includes("/node_modules/@css-render/") ||
    normalized.includes("/node_modules/evtd/") ||
    normalized.includes("/node_modules/treemate/")
  ) {
    return "vendor-naive-runtime";
  }
  if (normalized.includes("/node_modules/@xterm/")) {
    return "vendor-xterm";
  }
  if (
    normalized.includes("/node_modules/@tiptap/") ||
    normalized.includes("/node_modules/prosemirror-") ||
    normalized.includes("/node_modules/lowlight/") ||
    normalized.includes("/node_modules/highlight.js/") ||
    normalized.includes("/node_modules/marked/")
  ) {
    return "vendor-tiptap";
  }
  if (normalized.includes("/node_modules/mind-elixir/")) {
    return "vendor-mind-elixir";
  }
  return undefined;
}

export default defineConfig(({ mode }) => ({
  build: {
    // esbuild 0.25 can drop xterm 6's local DECRQM enum declaration when
    // minifying the combined chunk, causing Vim's mode query to crash the
    // terminal parser with `ReferenceError: i is not defined`.
    minify: "terser",
    rollupOptions: {
      output: {
        manualChunks: resolveManualChunk,
      },
    },
  },
  plugins: [
    vue(),
    inlineAppleTouchIcon(),
    mode === "analyze" &&
      visualizer({
        filename: "bundle-stats.html",
        gzipSize: true,
        brotliSize: true,
        template: "treemap",
      }),
  ].filter(Boolean),
  base: "/web/",
  resolve: {
    alias: {
      "@": fileURLToPath(new URL("./src", import.meta.url)),
    },
  },
  server: {
    host: "127.0.0.1",
    port: 5173,
    proxy: {
      "/api": {
        target: "http://127.0.0.1:34827",
        changeOrigin: true,
        ws: true,
      },
    },
  },
}));
