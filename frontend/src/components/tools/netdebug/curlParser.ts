import {
  createEmptyRequestDraft,
  nextRowId,
  parseParamsFromUrl,
  type NetDebugFormField,
  type NetDebugKeyValue,
  type NetDebugRequestDraft,
} from "./types";

function tokenizeShell(command: string): string[] {
  // Join backslash-newline continuations and strip Windows ^ continuations
  const normalized = command
    .replace(/\\\r?\n/g, " ")
    .replace(/\^\r?\n/g, " ")
    .trim();

  const tokens: string[] = [];
  let current = "";
  let inSingle = false;
  let inDouble = false;
  let inDollarSingle = false;
  let hasToken = false;

  for (let i = 0; i < normalized.length; i++) {
    const ch = normalized[i];

    if (inDollarSingle) {
      if (ch === "\\" && i + 1 < normalized.length) {
        const next = normalized[++i];
        if (next === "n") current += "\n";
        else if (next === "r") current += "\r";
        else if (next === "t") current += "\t";
        else if (next === "'" || next === '"' || next === "\\") current += next;
        else current += `\\${next}`;
      } else if (ch === "'") {
        inDollarSingle = false;
      } else {
        current += ch;
      }
      hasToken = true;
      continue;
    }

    if (inSingle) {
      if (ch === "'") {
        inSingle = false;
      } else {
        current += ch;
      }
      hasToken = true;
      continue;
    }

    if (inDouble) {
      if (ch === "\\" && i + 1 < normalized.length) {
        const next = normalized[i + 1];
        if (next === '"' || next === "\\" || next === "$" || next === "`") {
          current += next;
          i++;
        } else {
          current += ch;
        }
      } else if (ch === '"') {
        inDouble = false;
      } else {
        current += ch;
      }
      hasToken = true;
      continue;
    }

    if (ch === "$" && normalized[i + 1] === "'") {
      inDollarSingle = true;
      hasToken = true;
      i++;
      continue;
    }
    if (ch === "'") {
      inSingle = true;
      hasToken = true;
      continue;
    }
    if (ch === '"') {
      inDouble = true;
      hasToken = true;
      continue;
    }
    if (ch === "\\" && i + 1 < normalized.length) {
      current += normalized[++i];
      hasToken = true;
      continue;
    }
    if (/\s/.test(ch)) {
      if (hasToken) {
        tokens.push(current);
        current = "";
        hasToken = false;
      }
      continue;
    }
    current += ch;
    hasToken = true;
  }

  if (hasToken) {
    tokens.push(current);
  }
  return tokens;
}

export function parseCurlCommand(rawInput: string): NetDebugRequestDraft {
  const tokens = tokenizeShell(rawInput);
  if (tokens.length === 0) {
    throw new Error("请输入有效的 cURL 命令。");
  }

  let idx = 0;
  if (tokens[0].toLowerCase() === "curl") {
    idx = 1;
  }

  const draft = createEmptyRequestDraft({ name: "cURL 导入请求" });
  let methodExplicit = false;
  let forceGet = false;
  const headers: NetDebugKeyValue[] = [];
  const dataParts: string[] = [];
  const urlencodeParts: NetDebugKeyValue[] = [];
  const formParts: NetDebugFormField[] = [];
  let url = "";

  const takeValue = (flag: string): string => {
    if (idx + 1 >= tokens.length) {
      throw new Error(`参数 ${flag} 缺少对应的值。`);
    }
    return tokens[++idx];
  };

  for (; idx < tokens.length; idx++) {
    const token = tokens[idx];

    if (token === "-X" || token === "--request") {
      draft.method = takeValue(token).toUpperCase();
      methodExplicit = true;
    } else if (token.startsWith("-X") && token.length > 2) {
      draft.method = token.slice(2).toUpperCase();
      methodExplicit = true;
    } else if (token === "-H" || token === "--header") {
      const h = takeValue(token);
      const colon = h.indexOf(":");
      if (colon > 0) {
        headers.push({
          id: nextRowId(),
          key: h.slice(0, colon).trim(),
          value: h.slice(colon + 1).trim(),
          enabled: true,
        });
      }
    } else if (token === "-b" || token === "--cookie") {
      headers.push({
        id: nextRowId(),
        key: "Cookie",
        value: takeValue(token),
        enabled: true,
      });
    } else if (token === "-A" || token === "--user-agent") {
      headers.push({
        id: nextRowId(),
        key: "User-Agent",
        value: takeValue(token),
        enabled: true,
      });
    } else if (token === "-e" || token === "--referer") {
      headers.push({
        id: nextRowId(),
        key: "Referer",
        value: takeValue(token),
        enabled: true,
      });
    } else if (token === "-u" || token === "--user") {
      const cred = takeValue(token);
      const sep = cred.indexOf(":");
      draft.auth = {
        ...draft.auth,
        type: "basic",
        username: sep >= 0 ? cred.slice(0, sep) : cred,
        password: sep >= 0 ? cred.slice(sep + 1) : "",
      };
    } else if (
      token === "-d" ||
      token === "--data" ||
      token === "--data-raw" ||
      token === "--data-binary" ||
      token === "--data-ascii"
    ) {
      dataParts.push(takeValue(token));
    } else if (token === "--data-urlencode") {
      const pair = takeValue(token);
      const eq = pair.indexOf("=");
      urlencodeParts.push({
        id: nextRowId(),
        key: eq >= 0 ? pair.slice(0, eq) : pair,
        value: eq >= 0 ? pair.slice(eq + 1) : "",
        enabled: true,
      });
    } else if (token === "-F" || token === "--form" || token === "--form-string") {
      const item = takeValue(token);
      const eq = item.indexOf("=");
      const k = eq >= 0 ? item.slice(0, eq) : item;
      const v = eq >= 0 ? item.slice(eq + 1) : "";
      const isFile = token !== "--form-string" && v.startsWith("@");
      formParts.push({
        id: nextRowId(),
        key: k,
        value: isFile ? "" : v,
        enabled: true,
        type: isFile ? "file" : "text",
        fileName: isFile ? v.slice(1) : undefined,
      });
    } else if (token === "--url") {
      url = takeValue(token);
    } else if (token === "-I" || token === "--head") {
      draft.method = "HEAD";
      methodExplicit = true;
    } else if (token === "-G" || token === "--get") {
      forceGet = true;
    } else if (token === "-k" || token === "--insecure") {
      draft.settings.verifyTls = false;
    } else if (token === "-L" || token === "--location") {
      draft.settings.followRedirects = true;
    } else if (token === "-x" || token === "--proxy") {
      draft.settings.proxy = takeValue(token);
    } else if (token === "-m" || token === "--max-time") {
      const secs = Number(takeValue(token));
      if (Number.isFinite(secs) && secs > 0) {
        draft.settings.timeoutMs = Math.round(secs * 1000);
      }
    } else if (token === "--compressed" || token === "-s" || token === "--silent" || token === "-v" || token === "--verbose" || token === "-i" || token === "--include" || token === "--http2" || token === "--http1.1") {
      // Known flag without value
    } else if (token.startsWith("-")) {
      // Unknown option; skip value only if next token doesn't look like flag/URL
      if (
        idx + 1 < tokens.length &&
        !tokens[idx + 1].startsWith("-") &&
        !/^https?:\/\//i.test(tokens[idx + 1])
      ) {
        idx++;
      }
    } else if (!url) {
      url = token;
    }
  }

  if (!url) {
    throw new Error("未在 cURL 命令中找到请求 URL。");
  }

  // Extract Bearer auth if Authorization header is Bearer
  const remainingHeaders: NetDebugKeyValue[] = [];
  let contentType = "";
  for (const h of headers) {
    const kl = h.key.toLowerCase();
    if (kl === "content-type") contentType = h.value.toLowerCase();
    if (kl === "authorization" && draft.auth.type === "none" && /^bearer\s+/i.test(h.value)) {
      draft.auth = {
        ...draft.auth,
        type: "bearer",
        token: h.value.replace(/^bearer\s+/i, "").trim(),
      };
      continue;
    }
    remainingHeaders.push(h);
  }
  draft.headers = remainingHeaders;

  if (forceGet && (dataParts.length > 0 || urlencodeParts.length > 0)) {
    const extra = [...dataParts, ...urlencodeParts.map((p) => `${encodeURIComponent(p.key)}=${encodeURIComponent(p.value)}`)].join("&");
    url += (url.includes("?") ? "&" : "?") + extra;
    if (!methodExplicit) draft.method = "GET";
  } else if (formParts.length > 0) {
    if (!methodExplicit) draft.method = "POST";
    draft.body.mode = "formdata";
    draft.body.formdata = formParts;
  } else if (urlencodeParts.length > 0 && dataParts.length === 0) {
    if (!methodExplicit) draft.method = "POST";
    draft.body.mode = "urlencoded";
    draft.body.urlencoded = urlencodeParts;
  } else if (dataParts.length > 0) {
    if (!methodExplicit) draft.method = "POST";
    const joined = dataParts.join("&");
    if (contentType.includes("application/x-www-form-urlencoded")) {
      draft.body.mode = "urlencoded";
      draft.body.urlencoded = parseParamsFromUrl(`?${joined}`);
    } else {
      draft.body.mode = "raw";
      draft.body.raw = joined;
      if (contentType.includes("json") || /^\s*[\[{]/.test(joined)) {
        draft.body.rawType = "json";
      } else if (contentType.includes("xml")) {
        draft.body.rawType = "xml";
      } else if (contentType.includes("html")) {
        draft.body.rawType = "html";
      } else if (contentType.includes("javascript")) {
        draft.body.rawType = "javascript";
      } else {
        draft.body.rawType = "text";
      }
    }
  }

  draft.url = url;
  draft.params = parseParamsFromUrl(url);

  // Derive a clean readable name from URL path
  try {
    const parsed = new URL(url.includes("://") ? url : `http://${url}`);
    const segs = parsed.pathname.split("/").filter(Boolean);
    draft.name = segs.length > 0 ? `${draft.method} /${segs.slice(-2).join("/")}` : `${draft.method} ${parsed.host}`;
  } catch {
    draft.name = `${draft.method} 导入请求`;
  }

  return draft;
}
