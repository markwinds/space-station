import { readdir, readFile, writeFile } from "node:fs/promises";
import path from "node:path";
import ts from "typescript";
import { baseParse, NodeTypes } from "@vue/compiler-dom";
import { parse as parseSfc } from "@vue/compiler-sfc";

const frontendRoot = path.resolve(import.meta.dirname, "..");
const repositoryRoot = path.resolve(frontendRoot, "..");
const hasHan = /\p{Script=Han}/u;

const TARGET_LOCALES = {
  zhTW: { tl: "zh-TW", file: "src/i18n/zhTW.generated.ts", exportName: "zhTWMessages" },
  en: { tl: "en", file: "src/i18n/english.generated.ts", exportName: "englishMessages" },
  de: { tl: "de", file: "src/i18n/german.generated.ts", exportName: "germanMessages" },
  fr: { tl: "fr", file: "src/i18n/french.generated.ts", exportName: "frenchMessages" },
  es: { tl: "es", file: "src/i18n/spanish.generated.ts", exportName: "spanishMessages" },
  it: { tl: "it", file: "src/i18n/italian.generated.ts", exportName: "italianMessages" },
  pt: { tl: "pt", file: "src/i18n/portuguese.generated.ts", exportName: "portugueseMessages" },
  ru: { tl: "ru", file: "src/i18n/russian.generated.ts", exportName: "russianMessages" },
  ja: { tl: "ja", file: "src/i18n/japanese.generated.ts", exportName: "japaneseMessages" },
  ko: { tl: "ko", file: "src/i18n/korean.generated.ts", exportName: "koreanMessages" },
};

const localesArg = process.argv.find((arg) => arg.startsWith("--locales="));
const requestedLocaleKeys = localesArg
  ? localesArg.slice("--locales=".length).split(",").map((s) => s.trim()).filter((k) => k in TARGET_LOCALES)
  : Object.keys(TARGET_LOCALES);

const phrases = new Set([
  "中文",
  "英文",
  "切换语言",
  "轻量工具舱",
  "拖放到此分屏",
  "松开即可上传并插入图片",
]);

async function walk(directory, extensions) {
  const result = [];
  for (const entry of await readdir(directory, { withFileTypes: true })) {
    if (["node_modules", "dist", "out", ".git"].includes(entry.name)) continue;
    const fullPath = path.join(directory, entry.name);
    if (entry.isDirectory()) result.push(...await walk(fullPath, extensions));
    else if (extensions.some((extension) => entry.name.endsWith(extension))) result.push(fullPath);
  }
  return result;
}

function addPhrase(value) {
  const normalized = value.replace(/\s+/g, " ").trim();
  if (!normalized || !hasHan.test(normalized) || normalized.length > 500) return;
  phrases.add(normalized);
}

function collectTypeScript(source, filename) {
  const sourceFile = ts.createSourceFile(filename, source, ts.ScriptTarget.Latest, true, ts.ScriptKind.TSX);
  const visit = (node) => {
    if (ts.isStringLiteralLike(node) || ts.isNoSubstitutionTemplateLiteral(node)) addPhrase(node.text);
    else if (ts.isTemplateHead(node) || ts.isTemplateMiddle(node) || ts.isTemplateTail(node)) addPhrase(node.text);
    ts.forEachChild(node, visit);
  };
  visit(sourceFile);
}

function collectTemplate(source, filename) {
  let root;
  try {
    root = baseParse(source, {
      comments: false,
      isVoidTag: (tag) => ["area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr"].includes(tag),
    });
  } catch (error) {
    throw new Error(`Unable to parse template in ${filename}: ${error.message}`, { cause: error });
  }
  const visit = (node) => {
    if (node.type === NodeTypes.TEXT) addPhrase(node.content);
    if (node.type === NodeTypes.INTERPOLATION) collectTypeScript(node.content.content, filename);
    if (node.type === NodeTypes.ELEMENT) {
      for (const property of node.props) {
        if (property.type === NodeTypes.ATTRIBUTE && property.value) addPhrase(property.value.content);
        if (property.type === NodeTypes.DIRECTIVE && property.exp) collectTypeScript(property.exp.content, filename);
      }
      node.children.forEach(visit);
    } else if (node.type === NodeTypes.ROOT) {
      node.children.forEach(visit);
    } else if (node.type === NodeTypes.IF) {
      node.branches.forEach((branch) => branch.children.forEach(visit));
    } else if (node.type === NodeTypes.FOR) {
      node.children.forEach(visit);
    }
  };
  visit(root);
}

function collectCpp(source) {
  for (const match of source.matchAll(/"((?:\\.|[^"\\])*)"/gs)) {
    const raw = match[1];
    if (!hasHan.test(raw)) continue;
    addPhrase(raw.replace(/\\[rnt]/g, " ").replace(/\\x[0-9a-fA-F]{2}/g, ""));
  }
}

async function translateRaw(query, targetLang, attempt = 0) {
  const url = new URL("https://translate.googleapis.com/translate_a/single");
  Object.entries({ client: "gtx", sl: "zh-CN", tl: targetLang, dt: "t" }).forEach(([key, value]) => url.searchParams.set(key, value));
  try {
    const response = await fetch(url, {
      method: "POST",
      headers: { "Content-Type": "application/x-www-form-urlencoded;charset=UTF-8" },
      body: new URLSearchParams({ q: query }),
      signal: AbortSignal.timeout(25_000),
    });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    const data = await response.json();
    return data[0].map((part) => part[0]).join("");
  } catch (error) {
    if (attempt >= 6) throw error;
    const isRateLimit = String(error?.message ?? "").includes("429");
    const delayMs = isRateLimit ? 3000 * (attempt + 1) : 800 * (2 ** attempt);
    await new Promise((resolve) => setTimeout(resolve, delayMs));
    return translateRaw(query, targetLang, attempt + 1);
  }
}

async function translateBatch(items, targetLang) {
  if (items.length === 1) {
    return [(await translateRaw(items[0], targetLang)).trim()];
  }
  const joined = await translateRaw(items.join("\n"), targetLang);
  const lines = joined.split("\n").map((line) => line.trim());
  if (lines.length === items.length && lines.every((line) => line.length > 0)) {
    return lines;
  }
  // Bisect on mismatch so only the offending phrase is isolated without N individual requests.
  const mid = Math.floor(items.length / 2);
  const left = await translateBatch(items.slice(0, mid), targetLang);
  const right = await translateBatch(items.slice(mid), targetLang);
  return [...left, ...right];
}

const vueFiles = await walk(path.join(frontendRoot, "src"), [".vue"]);
for (const filename of vueFiles) {
  const source = await readFile(filename, "utf8");
  const { descriptor } = parseSfc(source, { filename });
  if (descriptor.template) collectTemplate(descriptor.template.content, filename);
  if (descriptor.script) collectTypeScript(descriptor.script.content, filename);
  if (descriptor.scriptSetup) collectTypeScript(descriptor.scriptSetup.content, filename);
  for (const style of descriptor.styles) {
    for (const match of style.content.matchAll(/content\s*:\s*["']([^"']*\p{Script=Han}[^"']*)["']/gu)) addPhrase(match[1]);
  }
}

for (const filename of await walk(path.join(frontendRoot, "src"), [".ts"])) {
  if (filename.includes(`${path.sep}i18n${path.sep}`)) continue;
  collectTypeScript(await readFile(filename, "utf8"), filename);
}

for (const filename of await walk(path.join(repositoryRoot, "backend/src"), [".cpp", ".hpp"])) {
  collectCpp(await readFile(filename, "utf8"));
}

const sources = [...phrases].sort((left, right) => left.localeCompare(right, "zh-CN"));

const englishBuiltInOverrides = {
  "中文": "中文",
  "英文": "English",
  "切换语言": "Switch language",
  "轻量工具舱": "Lightweight Utility Bay",
  "拖放到此分屏": "Drop into this pane",
  "文件管理器": "File Manager",
  "浏览器截屏": "Browser Screenshot",
  "文件对比": "File Comparison",
  "JSON 格式化": "JSON Formatter",
  "证书助手": "Certificate Assistant",
  "认证器": "Authenticator",
  "时间管理器": "Time Manager",
  "习惯养成": "Habits",
  "差分传输": "Differential Transfer",
  "SSH 终端": "SSH Terminal",
  "串口终端": "Serial Terminal",
  "终端插件": "Terminal Plugins",
  "运行配置": "Runtime Settings",
  "捕获页面并裁剪、打码和添加常用标注": "Capture pages, then crop, redact, and annotate them",
  "经典": "Classic",
  "简洁耐看的经典终端配色": "A clean, timeless terminal color scheme",
  "请先再打开一个终端标签，再使用分屏": "Open another terminal tab to use split view",
};

for (const localeKey of requestedLocaleKeys) {
  const spec = TARGET_LOCALES[localeKey];
  const outputPath = path.join(frontendRoot, spec.file);

  const existingTranslations = new Map();
  try {
    const existingSource = await readFile(outputPath, "utf8");
    const jsonStart = existingSource.indexOf("{");
    const jsonEnd = existingSource.lastIndexOf("}");
    if (jsonStart >= 0 && jsonEnd > jsonStart) {
      const parsed = JSON.parse(existingSource.slice(jsonStart, jsonEnd + 1));
      for (const [k, v] of Object.entries(parsed)) {
        if (typeof v === "string") existingTranslations.set(k, v);
      }
    }
  } catch {
    // Fresh generation if file does not exist.
  }

  const translations = new Map();
  const pending = [];
  for (const source of sources) {
    if (existingTranslations.has(source)) translations.set(source, existingTranslations.get(source));
    else pending.push(source);
  }

  process.stdout.write(`[${localeKey}] ${sources.length} phrases (${translations.size} cached, ${pending.length} to translate)\n`);

  // Pack into larger batches via POST (up to 40 phrases and ~1800 chars each) to minimize request volume
  const batches = [];
  let current = [];
  let currentChars = 0;
  for (const phrase of pending) {
    if (phrase.includes("\n")) {
      if (current.length) {
        batches.push(current);
        current = [];
        currentChars = 0;
      }
      batches.push([phrase]);
      continue;
    }
    if (current.length >= 40 || (current.length > 0 && currentChars + phrase.length > 1800)) {
      batches.push(current);
      current = [];
      currentChars = 0;
    }
    current.push(phrase);
    currentChars += phrase.length + 1;
  }
  if (current.length) batches.push(current);

  const flushOutput = async () => {
    const entries = sources.filter((source) => translations.has(source)).map((source) => [source, translations.get(source)]);
    const generated = `// Generated by scripts/generate-translations.mjs.\n// Keep product-language overrides in src/i18n/localeOverrides.ts and english.overrides.ts.\nexport const ${spec.exportName}: Record<string, string> = ${JSON.stringify(Object.fromEntries(entries), null, 2)};\n`;
    await writeFile(outputPath, generated, "utf8");
  };

  let batchCursor = 0;
  let completedPhrases = 0;
  let completedBatches = 0;
  const workers = Array.from({ length: 2 }, async () => {
    while (batchCursor < batches.length) {
      const batch = batches[batchCursor++];
      const translated = await translateBatch(batch, spec.tl);
      for (let i = 0; i < batch.length; i += 1) {
        translations.set(batch[i], translated[i]);
      }
      completedPhrases += batch.length;
      completedBatches += 1;
      if (completedBatches % 10 === 0 || completedBatches === batches.length) {
        await flushOutput();
        process.stdout.write(`[${localeKey}] Translated ${Math.min(completedPhrases, pending.length)}/${pending.length}\n`);
      }
      await new Promise((resolve) => setTimeout(resolve, 250));
    }
  });
  await Promise.all(workers);

  if (localeKey === "en") {
    for (const [source, translation] of Object.entries(englishBuiltInOverrides)) {
      translations.set(source, translation);
    }
  }

  await flushOutput();
  process.stdout.write(`[${localeKey}] Wrote ${sources.length} translations to ${path.relative(repositoryRoot, outputPath)}\n`);
}
