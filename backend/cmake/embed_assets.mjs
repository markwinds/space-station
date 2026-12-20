import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";

const inputDir = process.argv[2];
const outputCpp = process.argv[3];

if (!inputDir || !outputCpp) {
  console.error("Usage: node embed_assets.mjs <input_dir> <output_cpp>");
  process.exit(1);
}

const contentTypeByExt = new Map([
  [".html", "text/html; charset=utf-8"],
  [".js", "application/javascript; charset=utf-8"],
  [".mjs", "application/javascript; charset=utf-8"],
  [".css", "text/css; charset=utf-8"],
  [".svg", "image/svg+xml"],
  [".json", "application/json; charset=utf-8"],
  [".webmanifest", "application/manifest+json; charset=utf-8"],
  [".xml", "application/xml; charset=utf-8"],
  [".txt", "text/plain; charset=utf-8"],
  [".png", "image/png"],
  [".jpg", "image/jpeg"],
  [".jpeg", "image/jpeg"],
  [".gif", "image/gif"],
  [".webp", "image/webp"],
  [".ico", "image/x-icon"],
  [".woff", "font/woff"],
  [".woff2", "font/woff2"],
  [".ttf", "font/ttf"],
  [".wasm", "application/wasm"],
]);

const textCompressibleExts = new Set([
  ".html",
  ".js",
  ".mjs",
  ".css",
  ".svg",
  ".json",
  ".webmanifest",
  ".xml",
  ".txt",
]);

const binaryCompressibleExts = new Set([".ttf", ".wasm"]);

const parsedEnvQuality = Number.parseInt(process.env.SPACESTATION_BROTLI_QUALITY || "", 10);
const hasEnvQuality = Number.isInteger(parsedEnvQuality) && parsedEnvQuality >= 0 && parsedEnvQuality <= 11;

function resolveBrotliQuality(rel) {
  if (hasEnvQuality) return parsedEnvQuality;
  if (
    rel === "index.html" ||
    rel === "sw.js" ||
    rel === "manifest.webmanifest" ||
    rel.startsWith("assets/")
  ) {
    return 11;
  }
  return 9;
}

function resolveBrotliMode(ext) {
  if (ext === ".ttf") return zlib.constants.BROTLI_MODE_FONT;
  if (textCompressibleExts.has(ext)) return zlib.constants.BROTLI_MODE_TEXT;
  return zlib.constants.BROTLI_MODE_GENERIC;
}

function collectFiles(rootDir, currentDir = rootDir, list = []) {
  if (!fs.existsSync(currentDir)) return list;
  for (const entry of fs.readdirSync(currentDir, { withFileTypes: true })) {
    const fullPath = path.join(currentDir, entry.name);
    if (entry.isDirectory()) {
      collectFiles(rootDir, fullPath, list);
    } else if (entry.isFile()) {
      const rel = path.relative(rootDir, fullPath).split(path.sep).join("/");
      list.push(rel);
    }
  }
  return list;
}

const startedAt = Date.now();
const files = collectFiles(inputDir).sort();
const chunks = [];
chunks.push(
  '#include "embedded_assets.hpp"\n#include <string_view>\n#include <unordered_map>\n\nnamespace spacestation {\nnamespace {\n',
);

let rawTotal = 0;
let embeddedTotal = 0;
let brotliCount = 0;
let gzipCount = 0;
let rawCount = 0;

if (files.length > 0) {
  const entries = [];
  for (let i = 0; i < files.length; i += 1) {
    const rel = files[i];
    const full = path.join(inputDir, rel);
    const ext = path.extname(rel).toLowerCase();
    const raw = fs.readFileSync(full);
    rawTotal += raw.length;

    const etag = crypto.createHash("sha256").update(raw).digest("hex").slice(0, 16);
    let payload = raw;
    let encodingEnum = "EmbeddedAssetEncoding::Identity";

    const isCompressible = textCompressibleExts.has(ext) || binaryCompressibleExts.has(ext);
    if (isCompressible && raw.length >= 512) {
      const brotli = zlib.brotliCompressSync(raw, {
        params: {
          [zlib.constants.BROTLI_PARAM_QUALITY]: resolveBrotliQuality(rel),
          [zlib.constants.BROTLI_PARAM_MODE]: resolveBrotliMode(ext),
          [zlib.constants.BROTLI_PARAM_SIZE_HINT]: raw.length,
        },
      });
      const gzip = zlib.gzipSync(raw, { level: 9 });

      if (brotli.length + 32 < raw.length && brotli.length <= gzip.length) {
        payload = brotli;
        encodingEnum = "EmbeddedAssetEncoding::Brotli";
        brotliCount += 1;
      } else if (gzip.length + 32 < raw.length) {
        payload = gzip;
        encodingEnum = "EmbeddedAssetEncoding::Gzip";
        gzipCount += 1;
      } else {
        rawCount += 1;
      }
    } else {
      rawCount += 1;
    }

    embeddedTotal += payload.length;
    const hexBytes = Array.from(payload, (b) => `0x${b.toString(16).padStart(2, "0")}`).join(",");
    chunks.push(`const unsigned char asset_${i}[] = {${hexBytes}};\n`);
    entries.push({
      index: i,
      rel,
      size: payload.length,
      contentType: contentTypeByExt.get(ext) || "application/octet-stream",
      encodingEnum,
      etag,
    });
  }

  chunks.push(
    "struct EmbeddedEntry { std::string_view path; const unsigned char* data; size_t size; std::string_view content_type; EmbeddedAssetEncoding encoding; std::string_view etag; };\n",
  );
  chunks.push("const EmbeddedEntry kEntries[] = {\n");
  for (const entry of entries) {
    chunks.push(
      `    EmbeddedEntry{ "/${entry.rel}", asset_${entry.index}, ${entry.size}, "${entry.contentType}", ${entry.encodingEnum}, "${entry.etag}" },\n`,
    );
  }
  chunks.push("};\n");
} else {
  chunks.push(
    'const char kFallbackIndex[] = R"rawliteral(<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><title>Space Station</title></head><body><h1>Space Station</h1><p>Frontend assets not built yet.</p></body></html>)rawliteral";\n',
  );
  chunks.push(
    "struct EmbeddedEntry { std::string_view path; const unsigned char* data; size_t size; std::string_view content_type; EmbeddedAssetEncoding encoding; std::string_view etag; };\n",
  );
  chunks.push(
    'const EmbeddedEntry kEntries[] = { EmbeddedEntry{ "/index.html", reinterpret_cast<const unsigned char*>(kFallbackIndex), sizeof(kFallbackIndex) - 1, "text/html; charset=utf-8", EmbeddedAssetEncoding::Identity, "fallback" } };\n',
  );
}

chunks.push(
  `} // namespace

const EmbeddedAssetStore kEmbeddedAssets = [] {
    EmbeddedAssetStore store;
    store.reserve(sizeof(kEntries) / sizeof(kEntries[0]));
    for (const auto& entry : kEntries)
    {
        store.emplace(std::string(entry.path), EmbeddedAsset{entry.data, entry.size, entry.content_type, entry.encoding, entry.etag});
    }
    return store;
}();

} // namespace spacestation
`,
);

fs.mkdirSync(path.dirname(outputCpp), { recursive: true });
fs.writeFileSync(outputCpp, chunks.join(""), "utf8");

const elapsedMs = Date.now() - startedAt;
const toMb = (bytes) => `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
console.log(
  `[embed_assets] ${files.length} files: ${toMb(rawTotal)} raw -> ${toMb(embeddedTotal)} embedded (${brotliCount} br, ${gzipCount} gzip, ${rawCount} raw) in ${elapsedMs}ms`,
);
