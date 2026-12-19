export type FormatLanguage = "json" | "xml" | "html" | "sql" | "css" | "yaml";
export type IndentStyle = "2" | "4" | "tab";
export type SqlKeywordCase = "upper" | "lower" | "preserve";

export interface FormatOptions {
  indent: IndentStyle;
  sortJsonKeys?: boolean;
  sqlKeywordCase?: SqlKeywordCase;
}

export interface FormatResult {
  ok: boolean;
  output: string;
  error?: string;
  stats?: string;
}

export interface LanguageMeta {
  id: FormatLanguage;
  label: string;
  badge: string;
  color: string;
  ext: string;
  mime: string;
  monacoLang: string;
  description: string;
}

export const FORMAT_LANGUAGES: LanguageMeta[] = [
  {
    id: "json",
    label: "JSON",
    badge: "JSON",
    color: "#2563eb",
    ext: "json",
    mime: "application/json",
    monacoLang: "json",
    description: "校验、无损大数格式化、压缩、键排序、转义与互转",
  },
  {
    id: "xml",
    label: "XML",
    badge: "XML",
    color: "#ea580c",
    ext: "xml",
    mime: "application/xml",
    monacoLang: "xml",
    description: "严格语法校验、缩进格式化、压缩与转 JSON",
  },
  {
    id: "html",
    label: "HTML",
    badge: "HTML",
    color: "#db2777",
    ext: "html",
    mime: "text/html",
    monacoLang: "html",
    description: "智能识别自闭合与保留区块标签的格式化与压缩",
  },
  {
    id: "sql",
    label: "SQL",
    badge: "SQL",
    color: "#0d9488",
    ext: "sql",
    mime: "text/plain",
    monacoLang: "sql",
    description: "SQL 语句分行缩进、关键字大小写转换与单行压缩",
  },
  {
    id: "css",
    label: "CSS",
    badge: "CSS",
    color: "#7c3aed",
    ext: "css",
    mime: "text/css",
    monacoLang: "css",
    description: "样式表缩进美化与去除注释压缩",
  },
  {
    id: "yaml",
    label: "YAML",
    badge: "YAML",
    color: "#0284c7",
    ext: "yaml",
    mime: "text/yaml",
    monacoLang: "yaml",
    description: "YAML 规范化缩进校验与转 JSON",
  },
];

export const FORMAT_EXAMPLES: Record<FormatLanguage, string> = {
  json: `{"service":"space-station","version":"1.0.0","enabled":true,"bigId":9007199254740993,"modules":["net-debug","network-scan","formatter"],"runtime":{"frontend":"Vue 3 + Monaco","backend":"C++20 + Drogon","ports":{"https":443,"http":80}}}`,
  xml: `<?xml version="1.0" encoding="UTF-8"?><station name="space-station" active="true"><!-- 核心服务配置 --><modules><module id="1"><name>网络调试</name><protocols>HTTP,WS,SSE,TCP,UDP</protocols></module><module id="2"><name>代码格式化</name><note><![CDATA[支持 <JSON> & <XML>]]></note></module></modules></station>`,
  html: `<!DOCTYPE html><html lang="zh-CN"><head><meta charset="UTF-8"><title>Space Station</title><link rel="stylesheet" href="/style.css"></head><body><main class="app"><header><h1>Space Station</h1></header><section><p>轻量工具舱</p><img src="/logo.png" alt="Logo"><br><pre><code>const keep = "  spaces  ";</code></pre></section></main></body></html>`,
  sql: `select u.id, u.username, count(o.id) as order_count, sum(o.amount) as total_amount from users u left join orders o on o.user_id = u.id where u.status = 'active' and o.created_at >= '2026-01-01' group by u.id, u.username having count(o.id) > 3 order by total_amount desc limit 20;`,
  css: `/* Space Station Theme */ .workspace{display:flex;height:100dvh;background:#ffffff;color:#1e293b;}@media (max-width:768px){.workspace{flex-direction:column;padding:12px 16px;}}.btn:hover{background:#1d4ed8;color:#fff;}`,
  yaml: `service: space-station\nversion: 1.0.0\nenabled: true\nmodules:\n  - net-debug\n  - network-scan\n  - formatter\nruntime:\n  frontend: Vue 3\n  backend: Drogon\n  port: 443`,
};

function indentUnit(style: IndentStyle): string {
  if (style === "tab") return "\t";
  return style === "4" ? "    " : "  ";
}

function getLineColumn(text: string, index: number) {
  const before = text.slice(0, index);
  const lines = before.split("\n");
  return { line: lines.length, column: lines[lines.length - 1].length + 1 };
}

export function detectFormatLanguage(text: string): FormatLanguage | null {
  const trimmed = text.trim();
  if (!trimmed) return null;
  if (trimmed.startsWith("{") || trimmed.startsWith("[")) {
    try {
      JSON.parse(trimmed);
      return "json";
    } catch {
      if (/^[\[{][\s\S]*[\]}]$/.test(trimmed)) return "json";
    }
  }
  if (/^<!DOCTYPE\s+html/i.test(trimmed) || /^<html[\s>]/i.test(trimmed) || /<(div|span|section|body|head|p|a|table|form)\b/i.test(trimmed)) {
    return "html";
  }
  if (trimmed.startsWith("<?xml") || (/^<[a-zA-Z_][\w:.-]*(\s|>|\/)/.test(trimmed) && /<\/[a-zA-Z_][\w:.-]*>\s*$/.test(trimmed))) {
    return "xml";
  }
  if (/^\s*(SELECT|INSERT\s+INTO|UPDATE|DELETE\s+FROM|CREATE\s+(TABLE|INDEX|VIEW)|ALTER\s+TABLE|WITH\s+\w+\s+AS)\b/i.test(trimmed)) {
    return "sql";
  }
  if (/[.#@a-zA-Z][\w\s,.:>+~[\]=*()-]*\{[^}]*:[^}]*\}/.test(trimmed) && !trimmed.startsWith("{")) {
    return "css";
  }
  if (/^[a-zA-Z0-9_-]+\s*:\s*/m.test(trimmed) && !trimmed.includes("{")) {
    return "yaml";
  }
  return null;
}

// ============================================================
// 1. JSON Formatter (lossless for BigInt numbers) + Utilities
// ============================================================

function formatValidJsonLexical(input: string, indent: string, pretty: boolean): string {
  let output = "";
  let depth = 0;
  let inString = false;
  let escaped = false;

  const peekNext = (start: number) => {
    for (let i = start; i < input.length; i++) {
      const ch = input[i];
      if (ch !== " " && ch !== "\t" && ch !== "\r" && ch !== "\n") return ch;
    }
    return "";
  };

  for (let i = 0; i < input.length; i++) {
    const ch = input[i];
    if (inString) {
      output += ch;
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === '"') inString = false;
      continue;
    }
    if (ch === " " || ch === "\t" || ch === "\r" || ch === "\n") continue;
    if (ch === '"') {
      inString = true;
      output += ch;
    } else if (ch === "{" || ch === "[") {
      const closing = ch === "{" ? "}" : "]";
      if (peekNext(i + 1) === closing) {
        output += ch + closing;
        i = input.indexOf(closing, i + 1);
      } else {
        depth += 1;
        output += pretty ? `${ch}\n${indent.repeat(depth)}` : ch;
      }
    } else if (ch === "}" || ch === "]") {
      depth = Math.max(0, depth - 1);
      output += pretty ? `\n${indent.repeat(depth)}${ch}` : ch;
    } else if (ch === ",") {
      output += pretty ? `,\n${indent.repeat(depth)}` : ",";
    } else if (ch === ":") {
      output += pretty ? ": " : ":";
    } else {
      output += ch;
    }
  }
  return output;
}

function sortObjectKeysDeep(val: unknown): unknown {
  if (Array.isArray(val)) return val.map(sortObjectKeysDeep);
  if (val !== null && typeof val === "object") {
    const sorted: Record<string, unknown> = {};
    for (const k of Object.keys(val as Record<string, unknown>).sort((a, b) => a.localeCompare(b))) {
      sorted[k] = sortObjectKeysDeep((val as Record<string, unknown>)[k]);
    }
    return sorted;
  }
  return val;
}

function measureJsonStats(val: unknown): { nodes: number; maxDepth: number } {
  let nodes = 0;
  let maxDepth = 0;
  const walk = (v: unknown, depth: number) => {
    nodes++;
    if (depth > maxDepth) maxDepth = depth;
    if (Array.isArray(v)) {
      for (const item of v) walk(item, depth + 1);
    } else if (v !== null && typeof v === "object") {
      for (const item of Object.values(v as Record<string, unknown>)) walk(item, depth + 1);
    }
  };
  walk(val, 1);
  return { nodes, maxDepth };
}

export function formatJson(input: string, mode: "pretty" | "minify", options: FormatOptions): FormatResult {
  if (!input.trim()) return { ok: true, output: "" };
  try {
    const parsed = JSON.parse(input);
    const { nodes, maxDepth } = measureJsonStats(parsed);
    const unit = indentUnit(options.indent);
    let output: string;
    if (options.sortJsonKeys) {
      const sorted = sortObjectKeysDeep(parsed);
      output = mode === "pretty" ? JSON.stringify(sorted, null, unit) : JSON.stringify(sorted);
    } else {
      output = formatValidJsonLexical(input, unit, mode === "pretty");
    }
    return { ok: true, output, stats: `${nodes} 个节点 · 深度 ${maxDepth}` };
  } catch (err) {
    const msg = err instanceof Error ? err.message : "JSON 语法错误";
    const match = msg.match(/position\s+(\d+)/i);
    if (match) {
      const { line, column } = getLineColumn(input, Number(match[1]));
      return { ok: false, output: "", error: `${msg}（第 ${line} 行，第 ${column} 列）` };
    }
    return { ok: false, output: "", error: msg };
  }
}

export function repairRelaxedJson(input: string): string {
  // Strip single-line // comments and /* */ block comments outside strings, convert single quotes, remove trailing commas
  let out = "";
  let inDouble = false;
  let inSingle = false;
  let escaped = false;

  for (let i = 0; i < input.length; i++) {
    const ch = input[i];
    const next = input[i + 1];

    if (inDouble) {
      out += ch;
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === '"') inDouble = false;
      continue;
    }
    if (inSingle) {
      if (escaped) {
        out += ch === "'" ? "'" : `\\${ch}`;
        escaped = false;
      } else if (ch === "\\") {
        escaped = true;
      } else if (ch === "'") {
        out += '"';
        inSingle = false;
      } else if (ch === '"') {
        out += '\\"';
      } else {
        out += ch;
      }
      continue;
    }

    if (ch === "/" && next === "/") {
      i += 2;
      while (i < input.length && input[i] !== "\n") i++;
      out += "\n";
      continue;
    }
    if (ch === "/" && next === "*") {
      i += 2;
      while (i < input.length && !(input[i] === "*" && input[i + 1] === "/")) i++;
      i += 1;
      continue;
    }
    if (ch === '"') {
      inDouble = true;
      out += ch;
    } else if (ch === "'") {
      inSingle = true;
      out += '"';
    } else {
      out += ch;
    }
  }

  // Remove trailing commas before } or ]
  out = out.replace(/,(\s*[}\]])/g, "$1");
  return out;
}

export function escapeJsonString(input: string): string {
  return JSON.stringify(input);
}

export function unescapeJsonString(input: string): string {
  const trimmed = input.trim();
  if (trimmed.startsWith('"') && trimmed.endsWith('"')) {
    const unescaped = JSON.parse(trimmed);
    if (typeof unescaped === "string") return unescaped;
  }
  return JSON.parse(`"${trimmed.replace(/(?<!\\)"/g, '\\"')}"`);
}

// ============================================================
// 2. XML Formatter & Validator + XML <-> JSON Conversion
// ============================================================

function serializeXmlNode(node: Node, depth: number, unit: string, pretty: boolean): string {
  const pad = pretty ? unit.repeat(depth) : "";
  const nl = pretty ? "\n" : "";

  if (node.nodeType === Node.PROCESSING_INSTRUCTION_NODE) {
    const pi = node as ProcessingInstruction;
    return `${pad}<?${pi.target}${pi.data ? ` ${pi.data}` : ""}?>`;
  }
  if (node.nodeType === Node.COMMENT_NODE) {
    return `${pad}<!--${node.nodeValue ?? ""}-->`;
  }
  if (node.nodeType === Node.CDATA_SECTION_NODE) {
    return `${pad}<![CDATA[${node.nodeValue ?? ""}]]>`;
  }
  if (node.nodeType === Node.TEXT_NODE) {
    const text = (node.nodeValue ?? "").trim();
    if (!text) return "";
    return `${pad}${escapeXmlText(text)}`;
  }
  if (node.nodeType === Node.ELEMENT_NODE) {
    const el = node as Element;
    let attrs = "";
    for (let i = 0; i < el.attributes.length; i++) {
      const a = el.attributes[i];
      attrs += ` ${a.name}="${escapeXmlAttr(a.value)}"`;
    }

    const meaningfulChildren: Node[] = [];
    for (let i = 0; i < el.childNodes.length; i++) {
      const child = el.childNodes[i];
      if (child.nodeType === Node.TEXT_NODE && !(child.nodeValue ?? "").trim()) continue;
      meaningfulChildren.push(child);
    }

    if (meaningfulChildren.length === 0) {
      return `${pad}<${el.tagName}${attrs}/>`;
    }

    if (
      meaningfulChildren.length === 1 &&
      (meaningfulChildren[0].nodeType === Node.TEXT_NODE || meaningfulChildren[0].nodeType === Node.CDATA_SECTION_NODE)
    ) {
      const only = meaningfulChildren[0];
      const inner =
        only.nodeType === Node.CDATA_SECTION_NODE
          ? `<![CDATA[${only.nodeValue ?? ""}]]>`
          : escapeXmlText((only.nodeValue ?? "").trim());
      return `${pad}<${el.tagName}${attrs}>${inner}</${el.tagName}>`;
    }

    const innerLines = meaningfulChildren
      .map((child) => serializeXmlNode(child, depth + 1, unit, pretty))
      .filter(Boolean);
    return `${pad}<${el.tagName}${attrs}>${nl}${innerLines.join(nl)}${nl}${pad}</${el.tagName}>`;
  }
  return "";
}

function escapeXmlText(s: string): string {
  return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

function escapeXmlAttr(s: string): string {
  return escapeXmlText(s).replace(/"/g, "&quot;");
}

export function formatXml(input: string, mode: "pretty" | "minify", options: FormatOptions): FormatResult {
  const trimmed = input.trim();
  if (!trimmed) return { ok: true, output: "" };

  const parser = new DOMParser();
  const doc = parser.parseFromString(trimmed, "application/xml");
  const parseErr = doc.querySelector("parsererror");
  if (parseErr) {
    const msg = (parseErr.textContent || "XML 解析失败").replace(/\s+/g, " ").trim();
    return { ok: false, output: "", error: msg };
  }

  // Preserve leading XML declaration if present (DOMParser strips <?xml ...?> from childNodes)
  const declMatch = trimmed.match(/^<\?xml\s+[^?]*\?>/i);
  const unit = indentUnit(options.indent);
  const pretty = mode === "pretty";
  const parts: string[] = [];
  if (declMatch) parts.push(declMatch[0]);

  let elementCount = 0;
  const countEls = (n: Node) => {
    if (n.nodeType === Node.ELEMENT_NODE) elementCount++;
    for (let i = 0; i < n.childNodes.length; i++) countEls(n.childNodes[i]);
  };
  countEls(doc);

  for (let i = 0; i < doc.childNodes.length; i++) {
    const rendered = serializeXmlNode(doc.childNodes[i], 0, unit, pretty);
    if (rendered) parts.push(rendered);
  }
  return {
    ok: true,
    output: parts.join(pretty ? "\n" : ""),
    stats: `${elementCount} 个元素节点`,
  };
}

function xmlElementToObj(el: Element): unknown {
  const obj: Record<string, unknown> = {};
  if (el.attributes.length > 0) {
    const attrs: Record<string, string> = {};
    for (let i = 0; i < el.attributes.length; i++) {
      const a = el.attributes[i];
      attrs[`@${a.name}`] = a.value;
    }
    Object.assign(obj, attrs);
  }

  const childElements: Element[] = [];
  let textContent = "";
  for (let i = 0; i < el.childNodes.length; i++) {
    const c = el.childNodes[i];
    if (c.nodeType === Node.ELEMENT_NODE) childElements.push(c as Element);
    else if (c.nodeType === Node.TEXT_NODE || c.nodeType === Node.CDATA_SECTION_NODE) {
      textContent += c.nodeValue ?? "";
    }
  }
  const cleanText = textContent.trim();

  if (childElements.length === 0) {
    if (Object.keys(obj).length === 0) return cleanText;
    if (cleanText) obj["#text"] = cleanText;
    return obj;
  }

  for (const child of childElements) {
    const val = xmlElementToObj(child);
    if (child.tagName in obj) {
      const existing = obj[child.tagName];
      if (Array.isArray(existing)) existing.push(val);
      else obj[child.tagName] = [existing, val];
    } else {
      obj[child.tagName] = val;
    }
  }
  if (cleanText) obj["#text"] = cleanText;
  return obj;
}

export function xmlToJson(xmlInput: string, indent: IndentStyle): FormatResult {
  const trimmed = xmlInput.trim();
  if (!trimmed) return { ok: false, output: "", error: "请输入 XML 内容" };
  const doc = new DOMParser().parseFromString(trimmed, "application/xml");
  const parseErr = doc.querySelector("parsererror");
  if (parseErr) return { ok: false, output: "", error: (parseErr.textContent || "XML 格式错误").trim() };
  const root = doc.documentElement;
  const result = { [root.tagName]: xmlElementToObj(root) };
  return { ok: true, output: JSON.stringify(result, null, indentUnit(indent)) };
}

function jsonValueToXml(tag: string, value: unknown, depth: number, unit: string): string {
  const safeTag = /^[a-zA-Z_][\w:.-]*$/.test(tag) ? tag : "item";
  const pad = unit.repeat(depth);
  if (value === null || value === undefined) return `${pad}<${safeTag}/>`;
  if (typeof value !== "object") {
    return `${pad}<${safeTag}>${escapeXmlText(String(value))}</${safeTag}>`;
  }
  if (Array.isArray(value)) {
    return value.map((item) => jsonValueToXml(safeTag, item, depth, unit)).join("\n");
  }
  const entries = Object.entries(value as Record<string, unknown>);
  const attrs: string[] = [];
  const children: string[] = [];
  let textVal = "";
  for (const [k, v] of entries) {
    if (k.startsWith("@")) {
      attrs.push(` ${k.slice(1)}="${escapeXmlAttr(String(v ?? ""))}"`);
    } else if (k === "#text") {
      textVal = escapeXmlText(String(v ?? ""));
    } else {
      children.push(jsonValueToXml(k, v, depth + 1, unit));
    }
  }
  const attrStr = attrs.join("");
  if (children.length === 0) {
    return textVal ? `${pad}<${safeTag}${attrStr}>${textVal}</${safeTag}>` : `${pad}<${safeTag}${attrStr}/>`;
  }
  return `${pad}<${safeTag}${attrStr}>\n${children.join("\n")}\n${pad}</${safeTag}>`;
}

export function jsonToXml(jsonInput: string, indent: IndentStyle): FormatResult {
  try {
    const parsed = JSON.parse(jsonInput);
    const unit = indentUnit(indent);
    let body = "";
    if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) {
      const keys = Object.keys(parsed);
      if (keys.length === 1) {
        body = jsonValueToXml(keys[0], parsed[keys[0]], 0, unit);
      } else {
        body = jsonValueToXml("root", parsed, 0, unit);
      }
    } else {
      body = jsonValueToXml("root", parsed, 0, unit);
    }
    return { ok: true, output: `<?xml version="1.0" encoding="UTF-8"?>\n${body}` };
  } catch (err) {
    return { ok: false, output: "", error: err instanceof Error ? err.message : "JSON 语法错误" };
  }
}

// ============================================================
// 3. HTML Formatter & Minifier
// ============================================================

const VOID_HTML_TAGS = new Set([
  "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr",
]);
const RAW_HTML_TAGS = new Set(["pre", "code", "script", "style", "textarea"]);

export function formatHtml(input: string, mode: "pretty" | "minify", options: FormatOptions): FormatResult {
  const trimmed = input.trim();
  if (!trimmed) return { ok: true, output: "" };

  if (mode === "minify") {
    const minified = trimmed
      .replace(/<!--[\s\S]*?-->/g, "")
      .replace(/>\s+</g, "><")
      .replace(/\s{2,}/g, " ")
      .trim();
    return { ok: true, output: minified };
  }

  const unit = indentUnit(options.indent);
  const tokens: Array<{ type: "tag" | "text" | "raw"; value: string }> = [];
  let i = 0;
  while (i < trimmed.length) {
    if (trimmed.startsWith("<!--", i)) {
      const end = trimmed.indexOf("-->", i + 4);
      const sliceEnd = end === -1 ? trimmed.length : end + 3;
      tokens.push({ type: "raw", value: trimmed.slice(i, sliceEnd) });
      i = sliceEnd;
      continue;
    }
    if (trimmed[i] === "<") {
      const close = trimmed.indexOf(">", i + 1);
      if (close === -1) {
        tokens.push({ type: "text", value: trimmed.slice(i) });
        break;
      }
      const tagText = trimmed.slice(i, close + 1);
      const tagNameMatch = tagText.match(/^<\s*([a-zA-Z0-9-]+)/);
      const tagName = tagNameMatch ? tagNameMatch[1].toLowerCase() : "";
      if (tagName && RAW_HTML_TAGS.has(tagName) && !tagText.endsWith("/>")) {
        const closeTagRe = new RegExp(`</\\s*${tagName}\\s*>`, "i");
        const rest = trimmed.slice(close + 1);
        const m = closeTagRe.exec(rest);
        if (m) {
          const fullRaw = trimmed.slice(i, close + 1 + m.index + m[0].length);
          tokens.push({ type: "raw", value: fullRaw });
          i = close + 1 + m.index + m[0].length;
          continue;
        }
      }
      tokens.push({ type: "tag", value: tagText });
      i = close + 1;
      continue;
    }
    const nextLt = trimmed.indexOf("<", i);
    const sliceEnd = nextLt === -1 ? trimmed.length : nextLt;
    const text = trimmed.slice(i, sliceEnd).replace(/\s+/g, " ").trim();
    if (text) tokens.push({ type: "text", value: text });
    i = sliceEnd;
  }

  const lines: string[] = [];
  let depth = 0;

  for (let idx = 0; idx < tokens.length; idx++) {
    const tok = tokens[idx];
    if (tok.type === "raw") {
      lines.push(`${unit.repeat(depth)}${tok.value}`);
      continue;
    }
    if (tok.type === "text") {
      lines.push(`${unit.repeat(depth)}${tok.value}`);
      continue;
    }
    const tag = tok.value;
    if (/^<!/i.test(tag)) {
      lines.push(`${unit.repeat(depth)}${tag}`);
      continue;
    }
    if (/^<\//.test(tag)) {
      depth = Math.max(0, depth - 1);
      lines.push(`${unit.repeat(depth)}${tag}`);
      continue;
    }
    const nameMatch = tag.match(/^<\s*([a-zA-Z0-9-]+)/);
    const name = nameMatch ? nameMatch[1].toLowerCase() : "";
    const selfClosing = tag.endsWith("/>") || VOID_HTML_TAGS.has(name);

    // Inline short <tag>text</tag> on one line
    if (
      !selfClosing &&
      idx + 2 < tokens.length &&
      tokens[idx + 1].type === "text" &&
      tokens[idx + 1].value.length <= 72 &&
      tokens[idx + 2].type === "tag" &&
      new RegExp(`^</\\s*${name}\\s*>$`, "i").test(tokens[idx + 2].value)
    ) {
      lines.push(`${unit.repeat(depth)}${tag}${tokens[idx + 1].value}${tokens[idx + 2].value}`);
      idx += 2;
      continue;
    }

    lines.push(`${unit.repeat(depth)}${tag}`);
    if (!selfClosing) depth += 1;
  }

  return { ok: true, output: lines.join("\n"), stats: `${lines.length} 行` };
}

// ============================================================
// 4. SQL Formatter & Minifier
// ============================================================

const SQL_KEYWORDS = new Set([
  "SELECT", "FROM", "WHERE", "AND", "OR", "NOT", "IN", "IS", "NULL", "AS", "ON", "JOIN", "INNER", "LEFT", "RIGHT",
  "FULL", "OUTER", "CROSS", "GROUP", "BY", "ORDER", "HAVING", "LIMIT", "OFFSET", "UNION", "ALL", "DISTINCT",
  "INSERT", "INTO", "VALUES", "UPDATE", "SET", "DELETE", "CREATE", "TABLE", "INDEX", "VIEW", "DROP", "ALTER",
  "ADD", "COLUMN", "PRIMARY", "KEY", "FOREIGN", "REFERENCES", "DEFAULT", "UNIQUE", "CHECK", "CASE", "WHEN",
  "THEN", "ELSE", "END", "BETWEEN", "LIKE", "ILIKE", "EXISTS", "ASC", "DESC", "WITH", "RETURNING", "ON", "CONFLICT",
  "DO", "NOTHING", "COUNT", "SUM", "AVG", "MIN", "MAX", "COALESCE",
]);

const SQL_CLAUSE_BREAKS = [
  "LEFT OUTER JOIN", "RIGHT OUTER JOIN", "FULL OUTER JOIN", "INNER JOIN", "LEFT JOIN", "RIGHT JOIN", "CROSS JOIN",
  "GROUP BY", "ORDER BY", "UNION ALL", "INSERT INTO", "DELETE FROM", "SELECT", "FROM", "WHERE", "HAVING",
  "LIMIT", "OFFSET", "VALUES", "UPDATE", "SET", "UNION", "JOIN", "RETURNING",
];

interface SqlToken {
  type: "word" | "string" | "comment" | "punct" | "ws";
  value: string;
}

function tokenizeSql(sql: string): SqlToken[] {
  const tokens: SqlToken[] = [];
  let i = 0;
  while (i < sql.length) {
    const ch = sql[i];
    const next = sql[i + 1];
    if (/\s/.test(ch)) {
      let j = i + 1;
      while (j < sql.length && /\s/.test(sql[j])) j++;
      tokens.push({ type: "ws", value: sql.slice(i, j) });
      i = j;
      continue;
    }
    if (ch === "-" && next === "-") {
      let j = i + 2;
      while (j < sql.length && sql[j] !== "\n") j++;
      tokens.push({ type: "comment", value: sql.slice(i, j) });
      i = j;
      continue;
    }
    if (ch === "/" && next === "*") {
      const end = sql.indexOf("*/", i + 2);
      const j = end === -1 ? sql.length : end + 2;
      tokens.push({ type: "comment", value: sql.slice(i, j) });
      i = j;
      continue;
    }
    if (ch === "'" || ch === '"' || ch === "`") {
      const quote = ch;
      let j = i + 1;
      while (j < sql.length) {
        if (sql[j] === "\\" && j + 1 < sql.length) {
          j += 2;
          continue;
        }
        if (sql[j] === quote) {
          if (sql[j + 1] === quote) {
            j += 2;
            continue;
          }
          j++;
          break;
        }
        j++;
      }
      tokens.push({ type: "string", value: sql.slice(i, j) });
      i = j;
      continue;
    }
    if (/[a-zA-Z0-9_$]/.test(ch)) {
      let j = i + 1;
      while (j < sql.length && /[a-zA-Z0-9_$]/.test(sql[j])) j++;
      tokens.push({ type: "word", value: sql.slice(i, j) });
      i = j;
      continue;
    }
    tokens.push({ type: "punct", value: ch });
    i++;
  }
  return tokens;
}

export function formatSql(input: string, mode: "pretty" | "minify", options: FormatOptions): FormatResult {
  const trimmed = input.trim();
  if (!trimmed) return { ok: true, output: "" };

  const kwCase = options.sqlKeywordCase || "upper";
  const applyCase = (w: string) => {
    if (!SQL_KEYWORDS.has(w.toUpperCase())) return w;
    if (kwCase === "upper") return w.toUpperCase();
    if (kwCase === "lower") return w.toLowerCase();
    return w;
  };

  const tokens = tokenizeSql(trimmed).filter((t) => t.type !== "ws");

  if (mode === "minify") {
    const out: string[] = [];
    for (let i = 0; i < tokens.length; i++) {
      const t = tokens[i];
      if (t.type === "comment") continue;
      const val = t.type === "word" ? applyCase(t.value) : t.value;
      if (out.length > 0) {
        const prev = out[out.length - 1];
        const noSpaceBefore = t.value === "," || t.value === ";" || t.value === ")" || t.value === ".";
        const noSpaceAfter = prev === "(" || prev === ".";
        if (!noSpaceBefore && !noSpaceAfter) out.push(" ");
      }
      out.push(val);
    }
    return { ok: true, output: out.join("") };
  }

  const unit = indentUnit(options.indent);
  let out = "";
  let parenDepth = 0;
  let inSelectList = false;

  const peekWords = (start: number, count: number): string => {
    const parts: string[] = [];
    for (let k = 0; k < count && start + k < tokens.length; k++) {
      if (tokens[start + k].type !== "word") return "";
      parts.push(tokens[start + k].value.toUpperCase());
    }
    return parts.join(" ");
  };

  for (let i = 0; i < tokens.length; i++) {
    const tok = tokens[i];
    if (tok.type === "comment") {
      out += (out && !out.endsWith("\n") ? "\n" : "") + unit.repeat(parenDepth) + tok.value + "\n";
      continue;
    }

    // Check multi-word SQL clause breaks
    let matchedClause = "";
    let matchedLen = 0;
    for (const clause of SQL_CLAUSE_BREAKS) {
      const wordCount = clause.split(" ").length;
      if (peekWords(i, wordCount) === clause) {
        matchedClause = clause;
        matchedLen = wordCount;
        break;
      }
    }

    if (matchedClause) {
      const formattedClause = matchedClause
        .split(" ")
        .map((w, idx) => applyCase(tokens[i + idx].value))
        .join(" ");
      inSelectList = matchedClause === "SELECT";
      if (out && !out.endsWith("\n") && !out.endsWith("(")) {
        out += `\n${unit.repeat(parenDepth)}`;
      }
      out += formattedClause;
      if (matchedClause === "SELECT") {
        out += `\n${unit.repeat(parenDepth + 1)}`;
      } else {
        out += " ";
      }
      i += matchedLen - 1;
      continue;
    }

    if (tok.type === "word") {
      const upper = tok.value.toUpperCase();
      const val = applyCase(tok.value);
      if (upper === "AND" || upper === "OR") {
        out = out.trimEnd() + `\n${unit.repeat(parenDepth + 1)}${val} `;
      } else {
        if (out && !out.endsWith(" ") && !out.endsWith("\n") && !out.endsWith("(") && !out.endsWith(".")) {
          out += " ";
        }
        out += val;
      }
      continue;
    }

    if (tok.value === ",") {
      out = out.trimEnd() + ",";
      out += inSelectList ? `\n${unit.repeat(parenDepth + 1)}` : " ";
    } else if (tok.value === ";") {
      out = out.trimEnd() + ";\n\n";
      inSelectList = false;
    } else if (tok.value === "(") {
      parenDepth++;
      out += "(";
    } else if (tok.value === ")") {
      parenDepth = Math.max(0, parenDepth - 1);
      out = out.trimEnd() + ")";
    } else if (tok.value === ".") {
      out = out.trimEnd() + ".";
    } else {
      if (out && !out.endsWith(" ") && !out.endsWith("\n") && !out.endsWith("(") && !out.endsWith(".")) {
        out += " ";
      }
      out += tok.value;
    }
  }

  const finalOut = out.replace(/[ \t]+\n/g, "\n").trim();
  return { ok: true, output: finalOut, stats: `${finalOut.split("\n").length} 行` };
}

// ============================================================
// 5. CSS Formatter & Minifier
// ============================================================

export function formatCss(input: string, mode: "pretty" | "minify", options: FormatOptions): FormatResult {
  const trimmed = input.trim();
  if (!trimmed) return { ok: true, output: "" };

  if (mode === "minify") {
    let out = "";
    let inStr: string | null = null;
    for (let i = 0; i < trimmed.length; i++) {
      const ch = trimmed[i];
      if (inStr) {
        out += ch;
        if (ch === "\\" && i + 1 < trimmed.length) out += trimmed[++i];
        else if (ch === inStr) inStr = null;
        continue;
      }
      if (ch === '"' || ch === "'") {
        inStr = ch;
        out += ch;
        continue;
      }
      if (ch === "/" && trimmed[i + 1] === "*") {
        const end = trimmed.indexOf("*/", i + 2);
        i = end === -1 ? trimmed.length : end + 1;
        continue;
      }
      out += ch;
    }
    const min = out
      .replace(/\s+/g, " ")
      .replace(/\s*([{}:;,>~])\s*/g, "$1")
      .replace(/;}/g, "}")
      .trim();
    return { ok: true, output: min };
  }

  const unit = indentUnit(options.indent);
  let out = "";
  let depth = 0;
  let inStr: string | null = null;

  for (let i = 0; i < trimmed.length; i++) {
    const ch = trimmed[i];
    if (inStr) {
      out += ch;
      if (ch === "\\" && i + 1 < trimmed.length) out += trimmed[++i];
      else if (ch === inStr) inStr = null;
      continue;
    }
    if (ch === '"' || ch === "'") {
      inStr = ch;
      out += ch;
      continue;
    }
    if (ch === "/" && trimmed[i + 1] === "*") {
      const end = trimmed.indexOf("*/", i + 2);
      const comment = trimmed.slice(i, end === -1 ? trimmed.length : end + 2);
      out = out.trimEnd() + (out ? `\n${unit.repeat(depth)}` : "") + comment + `\n${unit.repeat(depth)}`;
      i = end === -1 ? trimmed.length : end + 1;
      continue;
    }
    if (/\s/.test(ch)) {
      if (out && !out.endsWith(" ") && !out.endsWith("\n")) out += " ";
      continue;
    }
    if (ch === "{") {
      depth++;
      out = out.trimEnd() + ` {\n${unit.repeat(depth)}`;
    } else if (ch === "}") {
      depth = Math.max(0, depth - 1);
      out = out.trimEnd() + `\n${unit.repeat(depth)}}\n${depth === 0 ? "\n" : ""}${unit.repeat(depth)}`;
    } else if (ch === ";") {
      out = out.trimEnd() + `;\n${unit.repeat(depth)}`;
    } else if (ch === ":") {
      out = out.trimEnd() + ": ";
    } else if (ch === ",") {
      out = out.trimEnd() + (depth === 0 ? `,\n${unit.repeat(depth)}` : ", ");
    } else {
      out += ch;
    }
  }

  const finalOut = out.replace(/[ \t]+\n/g, "\n").replace(/\n{3,}/g, "\n\n").trim();
  return { ok: true, output: finalOut, stats: `${finalOut.split("\n").length} 行` };
}

// ============================================================
// 6. YAML Parser / Formatter + YAML <-> JSON Conversion
// ============================================================

function parseYamlScalar(raw: string): unknown {
  const s = raw.trim();
  if (s === "" || s === "null" || s === "~") return null;
  if (s === "true") return true;
  if (s === "false") return false;
  if ((s.startsWith('"') && s.endsWith('"')) || (s.startsWith("'") && s.endsWith("'"))) {
    if (s.startsWith('"')) {
      try {
        return JSON.parse(s);
      } catch {
        return s.slice(1, -1);
      }
    }
    return s.slice(1, -1).replace(/''/g, "'");
  }
  if ((s.startsWith("[") && s.endsWith("]")) || (s.startsWith("{") && s.endsWith("}"))) {
    try {
      return JSON.parse(s);
    } catch {
      return s;
    }
  }
  if (/^-?(?:0|[1-9]\d*)(?:\.\d+)?$/.test(s)) {
    const num = Number(s);
    if (Number.isSafeInteger(num) || s.includes(".")) return num;
  }
  return s;
}

function stripYamlComment(line: string): string {
  let inSingle = false;
  let inDouble = false;
  for (let i = 0; i < line.length; i++) {
    const ch = line[i];
    if (ch === '"' && !inSingle) inDouble = !inDouble;
    else if (ch === "'" && !inDouble) inSingle = !inSingle;
    else if (ch === "#" && !inSingle && !inDouble && (i === 0 || /\s/.test(line[i - 1]))) {
      return line.slice(0, i);
    }
  }
  return line;
}

function parseSimpleYaml(input: string): unknown {
  const rawLines = input.replace(/\r\n/g, "\n").split("\n");
  const lines: Array<{ indent: number; text: string; lineNo: number }> = [];
  for (let i = 0; i < rawLines.length; i++) {
    const noComment = stripYamlComment(rawLines[i]).replace(/\s+$/, "");
    if (!noComment.trim() || noComment.trim() === "---" || noComment.trim() === "...") continue;
    const indent = noComment.search(/\S/);
    lines.push({ indent, text: noComment.trim(), lineNo: i + 1 });
  }
  if (lines.length === 0) return null;

  let pos = 0;
  const parseBlock = (minIndent: number): unknown => {
    if (pos >= lines.length) return null;
    if (lines[pos].text.startsWith("- ") || lines[pos].text === "-") {
      const arr: unknown[] = [];
      const baseIndent = lines[pos].indent;
      while (pos < lines.length && lines[pos].indent === baseIndent && (lines[pos].text.startsWith("- ") || lines[pos].text === "-")) {
        const rest = lines[pos].text === "-" ? "" : lines[pos].text.slice(2).trim();
        pos++;
        if (!rest) {
          arr.push(pos < lines.length && lines[pos].indent > baseIndent ? parseBlock(lines[pos].indent) : null);
        } else {
          const colon = rest.indexOf(":");
          if (colon > 0 && !rest.startsWith('"') && !rest.startsWith("'") && (colon === rest.length - 1 || rest[colon + 1] === " ")) {
            const k = rest.slice(0, colon).trim();
            const vStr = rest.slice(colon + 1).trim();
            const itemObj: Record<string, unknown> = {};
            itemObj[k] = vStr ? parseYamlScalar(vStr) : pos < lines.length && lines[pos].indent > baseIndent ? parseBlock(lines[pos].indent) : null;
            if (pos < lines.length && lines[pos].indent > baseIndent) {
              const extra = parseBlock(lines[pos].indent);
              if (extra && typeof extra === "object" && !Array.isArray(extra)) {
                Object.assign(itemObj, extra);
              }
            }
            arr.push(itemObj);
          } else {
            arr.push(parseYamlScalar(rest));
          }
        }
      }
      return arr;
    }

    const obj: Record<string, unknown> = {};
    const baseIndent = lines[pos].indent;
    if (baseIndent < minIndent) return obj;
    while (pos < lines.length && lines[pos].indent === baseIndent) {
      const cur = lines[pos];
      if (cur.text.startsWith("- ")) break;
      const colon = cur.text.indexOf(":");
      if (colon <= 0) {
        throw new Error(`第 ${cur.lineNo} 行缺少键值对冒号：${cur.text}`);
      }
      const key = cur.text.slice(0, colon).trim().replace(/^['"]|['"]$/g, "");
      const valStr = cur.text.slice(colon + 1).trim();
      pos++;
      if (valStr === "|" || valStr === ">") {
        const blockLines: string[] = [];
        const blockIndent = pos < lines.length ? lines[pos].indent : baseIndent + 2;
        while (pos < lines.length && lines[pos].indent >= blockIndent && lines[pos].indent > baseIndent) {
          blockLines.push(lines[pos].text);
          pos++;
        }
        obj[key] = blockLines.join(valStr === "|" ? "\n" : " ");
      } else if (valStr) {
        obj[key] = parseYamlScalar(valStr);
      } else if (pos < lines.length && lines[pos].indent > baseIndent) {
        obj[key] = parseBlock(lines[pos].indent);
      } else {
        obj[key] = null;
      }
    }
    return obj;
  };

  return parseBlock(lines[0].indent);
}

function serializeYaml(value: unknown, depth: number, unit: string): string {
  const pad = unit.repeat(depth);
  if (value === null || value === undefined) return "null";
  if (typeof value === "boolean" || typeof value === "number") return String(value);
  if (typeof value === "string") {
    if (
      value === "" ||
      /[:#\n\r\t]|^\s|\s$|^(true|false|null|~|\d+(\.\d+)?)$/i.test(value) ||
      /^[\[{&*!|>'"%@`]/.test(value)
    ) {
      return JSON.stringify(value);
    }
    return value;
  }
  if (Array.isArray(value)) {
    if (value.length === 0) return "[]";
    return value
      .map((item) => {
        if (item !== null && typeof item === "object") {
          const nested = serializeYaml(item, depth + 1, unit);
          const trimmedFirst = nested.trimStart();
          return `${pad}- ${trimmedFirst}`;
        }
        return `${pad}- ${serializeYaml(item, depth + 1, unit)}`;
      })
      .join("\n");
  }
  const entries = Object.entries(value as Record<string, unknown>);
  if (entries.length === 0) return "{}";
  return entries
    .map(([k, v]) => {
      const keyStr = /[:#\s]/.test(k) ? JSON.stringify(k) : k;
      if (v !== null && typeof v === "object" && ((Array.isArray(v) && v.length > 0) || (!Array.isArray(v) && Object.keys(v).length > 0))) {
        return `${pad}${keyStr}:\n${serializeYaml(v, depth + 1, unit)}`;
      }
      return `${pad}${keyStr}: ${serializeYaml(v, depth + 1, unit)}`;
    })
    .join("\n");
}

export function formatYaml(input: string, mode: "pretty" | "minify", options: FormatOptions): FormatResult {
  if (!input.trim()) return { ok: true, output: "" };
  try {
    const parsed = parseSimpleYaml(input);
    const unit = options.indent === "4" ? "    " : "  "; // YAML requires spaces, never tabs
    const output = mode === "minify" ? JSON.stringify(parsed) : serializeYaml(parsed, 0, unit);
    return { ok: true, output, stats: `${output.split("\n").length} 行` };
  } catch (err) {
    return { ok: false, output: "", error: err instanceof Error ? err.message : "YAML 解析失败" };
  }
}

export function yamlToJson(yamlInput: string, indent: IndentStyle): FormatResult {
  try {
    const parsed = parseSimpleYaml(yamlInput);
    return { ok: true, output: JSON.stringify(parsed, null, indentUnit(indent)) };
  } catch (err) {
    return { ok: false, output: "", error: err instanceof Error ? err.message : "YAML 转换失败" };
  }
}

export function jsonToYaml(jsonInput: string, indent: IndentStyle): FormatResult {
  try {
    const parsed = JSON.parse(jsonInput);
    const unit = indent === "4" ? "    " : "  ";
    return { ok: true, output: serializeYaml(parsed, 0, unit) };
  } catch (err) {
    return { ok: false, output: "", error: err instanceof Error ? err.message : "JSON 语法错误" };
  }
}

// Unified entrypoint
export function formatCode(
  lang: FormatLanguage,
  input: string,
  mode: "pretty" | "minify",
  options: FormatOptions,
): FormatResult {
  switch (lang) {
    case "json":
      return formatJson(input, mode, options);
    case "xml":
      return formatXml(input, mode, options);
    case "html":
      return formatHtml(input, mode, options);
    case "sql":
      return formatSql(input, mode, options);
    case "css":
      return formatCss(input, mode, options);
    case "yaml":
      return formatYaml(input, mode, options);
  }
}
