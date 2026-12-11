import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import zlib from "node:zlib";

const DRAWIO_VERSION = "32.8.3";
const DRAWIO_TARBALL_URL = `https://github.com/jgraph/drawio/archive/refs/tags/v${DRAWIO_VERSION}.tar.gz`;

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const frontendDir = path.resolve(__dirname, "..");
const targetDir = path.join(frontendDir, "public", "drawio");

const args = process.argv.slice(2);
const ensureOnly = args.includes("--ensure");
const positionalArg = args.find((arg) => !arg.startsWith("-"));

const requiredFiles = [
  "index.html",
  "js/bootstrap.js",
  "js/app.min.js",
  "js/shapes-14-6-5.min.js",
  "js/stencils.min.js",
  "js/extensions.min.js",
  "js/PreConfig.js",
  "js/PostConfig.js",
];

if (ensureOnly && requiredFiles.every((rel) => fs.existsSync(path.join(targetDir, rel)))) {
  process.exit(0);
}

let tempDir = "";
let sourceDir = positionalArg || "";

function resolveSourceDir() {
  if (sourceDir && fs.existsSync(path.join(sourceDir, "js", "app.min.js"))) {
    return sourceDir;
  }
  const defaultLocal = "/tmp/drawio-src/src/main/webapp";
  if (!sourceDir && fs.existsSync(path.join(defaultLocal, "js", "app.min.js"))) {
    return defaultLocal;
  }

  tempDir = fs.mkdtempSync(path.join(os.tmpdir(), "space-station-drawio-"));
  const tarballPath = path.join(tempDir, `drawio-${DRAWIO_VERSION}.tar.gz`);
  console.log(`Downloading draw.io v${DRAWIO_VERSION} from ${DRAWIO_TARBALL_URL} ...`);
  execFileSync("curl", ["-fsSL", DRAWIO_TARBALL_URL, "-o", tarballPath], { stdio: "inherit" });
  execFileSync("tar", ["-xzf", tarballPath, "-C", tempDir], { stdio: "inherit" });
  const extracted = path.join(tempDir, `drawio-${DRAWIO_VERSION}`, "src", "main", "webapp");
  if (!fs.existsSync(path.join(extracted, "js", "app.min.js"))) {
    throw new Error(`Extracted draw.io webapp not found at: ${extracted}`);
  }
  return extracted;
}

try {
  sourceDir = resolveSourceDir();

  fs.rmSync(targetDir, { recursive: true, force: true });
  fs.mkdirSync(targetDir, { recursive: true });

  function copyFile(relPath) {
    const src = path.join(sourceDir, relPath);
    if (!fs.existsSync(src)) return;
    const dst = path.join(targetDir, relPath);
    fs.mkdirSync(path.dirname(dst), { recursive: true });
    fs.copyFileSync(src, dst);
  }

  function copyDir(relDir, filterFn = () => true) {
    const srcDir = path.join(sourceDir, relDir);
    if (!fs.existsSync(srcDir)) return;
    for (const entry of fs.readdirSync(srcDir, { withFileTypes: true })) {
      const childRel = path.join(relDir, entry.name);
      if (!filterFn(childRel, entry)) continue;
      if (entry.isDirectory()) {
        copyDir(childRel, filterFn);
      } else {
        copyFile(childRel);
      }
    }
  }

  // Core HTML and JS
  copyFile("index.html");
  copyFile("favicon.ico");
  copyFile("js/bootstrap.js");
  copyFile("js/main.js");
  copyFile("js/app.min.js");
  copyFile("js/shapes-14-6-5.min.js");
  copyFile("js/PostConfig.js");

  // Slim stencils.min.js: keep only core diagram stencil bundles (arrows, basic, flowchart, bpmn, networks, sitemap)
  const fullStencilsPath = path.join(sourceDir, "js", "stencils.min.js");
  if (fs.existsSync(fullStencilsPath)) {
    const fullStencils = fs.readFileSync(fullStencilsPath, "utf8");
    const keepStencils = new Set([
      "arrows.xml",
      "basic.xml",
      "flowchart.xml",
      "bpmn.xml",
      "networks.xml",
      "sitemap.xml",
    ]);
    const re = /f\['([^']+)'\]\s*=\s*'([^']*)';/g;
    const keptLines = [];
    let match;
    while ((match = re.exec(fullStencils)) !== null) {
      if (keepStencils.has(match[1])) {
        keptLines.push(`f['${match[1]}'] = '${match[2]}';`);
      }
    }
    const footerIdx = fullStencils.indexOf("\nvar l = mxStencilRegistry.loadStencil;");
    if (footerIdx >= 0) {
      const slimStencils = `(function() {\nvar f = Object.create(null);\n${keptLines.join("\n")}\n${fullStencils.slice(footerIdx + 1)}`;
      fs.writeFileSync(path.join(targetDir, "js", "stencils.min.js"), slimStencils, "utf8");
    }
  }

  // Stub extensions.min.js (optional Visio/Gliffy/Miro/ELK/Mermaid importers omitted in slim build)
  fs.writeFileSync(
    path.join(targetDir, "js", "extensions.min.js"),
    "/* Slim offline draw.io build: optional importers omitted */\n",
    "utf8",
  );

  // Custom offline PreConfig.js (zero external cloud / math / stencil CDN calls)
  fs.writeFileSync(
    path.join(targetDir, "js", "PreConfig.js"),
    `window.DRAWIO_PUBLIC_BUILD = true;
window.EXPORT_URL = null;
window.DRAWIO_BASE_URL = window.location.pathname.replace(/\\/[^/]*$/, "");
window.DRAWIO_VIEWER_URL = null;
window.DRAWIO_LIGHTBOX_URL = null;
window.DRAW_MATH_URL = "";
window.DRAWIO_CONFIG = {
  defaultLibraries: "general;flowchart;basic;arrows2;uml;er",
  enabledLibraries: ["general", "misc", "advanced", "basic", "arrows2", "flowchart", "uml", "er"],
  defaultFonts: ["PingFang SC", "Microsoft YaHei", "Helvetica", "Arial", "Courier New"],
  override: true
};
urlParams["sync"] = "manual";
urlParams["offline"] = "1";
urlParams["math"] = "0";
`,
    "utf8",
  );

  // Styles (exclude large custom webfont packs; system CJK/Latin fonts are crisp and zero-weight)
  copyDir("styles", (_rel, entry) => entry.name !== "fonts");

  // Localization (English fallback + Simplified/Traditional Chinese)
  copyFile("resources/dia.txt");
  copyFile("resources/dia_zh.txt");
  copyFile("resources/dia_zh-tw.txt");

  // mxGraph core CSS and UI handle images
  copyDir("mxgraph/css");
  copyDir("mxgraph/images");

  // Core UI images (exclude heavy cloud/vendor sidebar preview thumbnails & text examples)
  copyDir("images", (_rel, entry) => {
    if (entry.isDirectory() && entry.name === "text-examples") return false;
    if (!entry.isDirectory() && entry.name.startsWith("sidebar-")) return false;
    return true;
  });

  // Summarize output size
  let fileCount = 0;
  let rawBytes = 0;
  let gzipBytes = 0;
  function walk(dir) {
    for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
      const full = path.join(dir, entry.name);
      if (entry.isDirectory()) walk(full);
      else {
        const buf = fs.readFileSync(full);
        fileCount += 1;
        rawBytes += buf.length;
        gzipBytes += zlib.gzipSync(buf, { level: 9 }).length;
      }
    }
  }
  walk(targetDir);
  console.log(
    `Prepared slim offline draw.io in ${targetDir}: ${fileCount} files, raw ${(rawBytes / 1024 / 1024).toFixed(2)} MB, gzip ${(gzipBytes / 1024 / 1024).toFixed(2)} MB`,
  );
} finally {
  if (tempDir) {
    fs.rmSync(tempDir, { recursive: true, force: true });
  }
}
