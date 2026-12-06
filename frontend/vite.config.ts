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

export default defineConfig(({ mode }) => ({
  build: {
    // esbuild 0.25 can drop xterm 6's local DECRQM enum declaration when
    // minifying the combined chunk, causing Vim's mode query to crash the
    // terminal parser with `ReferenceError: i is not defined`.
    minify: "terser",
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
