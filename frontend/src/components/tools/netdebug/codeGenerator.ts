import { applyParamsToUrl, substitutePreview, type NetDebugRequestDraft } from "./types";

export type CodeSnippetTarget = "curl" | "fetch" | "axios" | "python";

function shellSingleQuote(str: string): string {
  return `'${str.replace(/'/g, "'\\''")}'`;
}

function buildResolvedRequest(draft: NetDebugRequestDraft, vars: Record<string, string>) {
  const sub = (s: string) => substitutePreview(s, vars);
  const method = draft.method.toUpperCase();
  const params = draft.params.map((p) => ({ ...p, key: sub(p.key), value: sub(p.value) }));

  // Auth
  const headers: Array<{ key: string; value: string }> = draft.headers
    .filter((h) => h.enabled && h.key.trim())
    .map((h) => ({ key: sub(h.key.trim()), value: sub(h.value) }));

  const hasHeader = (name: string) => headers.some((h) => h.key.toLowerCase() === name.toLowerCase());

  if (draft.auth.type === "bearer" && draft.auth.token) {
    if (!hasHeader("Authorization")) {
      headers.push({ key: "Authorization", value: `Bearer ${sub(draft.auth.token)}` });
    }
  } else if (draft.auth.type === "basic" && (draft.auth.username || draft.auth.password)) {
    if (!hasHeader("Authorization")) {
      const creds = `${sub(draft.auth.username || "")}:${sub(draft.auth.password || "")}`;
      headers.push({ key: "Authorization", value: `Basic ${btoa(unescape(encodeURIComponent(creds)))}` });
    }
  } else if (draft.auth.type === "apikey" && draft.auth.apiKeyName) {
    const k = sub(draft.auth.apiKeyName);
    const v = sub(draft.auth.apiKeyValue || "");
    if (draft.auth.apiKeyIn === "query") {
      params.push({ id: "auth_apikey", key: k, value: v, enabled: true });
    } else if (!hasHeader(k)) {
      headers.push({ key: k, value: v });
    }
  }

  let url = sub(draft.url.trim());
  if (url && !url.includes("://")) url = `http://${url}`;
  if (params.length > 0) {
    url = applyParamsToUrl(url, params);
  }

  let rawBody = "";
  const urlencodedPairs: Array<{ key: string; value: string }> = [];
  const formFields: Array<{ key: string; value: string; isFile: boolean; fileName?: string }> = [];

  if (draft.body.mode === "raw") {
    rawBody = sub(draft.body.raw || "");
    if (rawBody && !hasHeader("Content-Type")) {
      const ctMap: Record<string, string> = {
        json: "application/json",
        xml: "application/xml",
        html: "text/html",
        javascript: "application/javascript",
        text: "text/plain",
      };
      headers.push({ key: "Content-Type", value: ctMap[draft.body.rawType] || "text/plain" });
    }
  } else if (draft.body.mode === "urlencoded") {
    for (const item of draft.body.urlencoded) {
      if (item.enabled && (item.key || item.value)) {
        urlencodedPairs.push({ key: sub(item.key), value: sub(item.value) });
      }
    }
    if (!hasHeader("Content-Type")) {
      headers.push({ key: "Content-Type", value: "application/x-www-form-urlencoded" });
    }
  } else if (draft.body.mode === "formdata") {
    for (const item of draft.body.formdata) {
      if (item.enabled && item.key) {
        formFields.push({
          key: sub(item.key),
          value: sub(item.value),
          isFile: item.type === "file",
          fileName: item.fileName || "file.bin",
        });
      }
    }
  }

  return { method, url, headers, rawBody, urlencodedPairs, formFields };
}

export function generateCodeSnippet(
  draft: NetDebugRequestDraft,
  target: CodeSnippetTarget,
  vars: Record<string, string>,
): string {
  const req = buildResolvedRequest(draft, vars);

  if (target === "curl") {
    const lines: string[] = [`curl -X ${req.method} ${shellSingleQuote(req.url || "http://localhost")}`];
    if (!draft.settings.verifyTls) lines.push("  -k");
    if (draft.settings.followRedirects) lines.push("  -L");
    if (draft.settings.proxy.trim()) lines.push(`  -x ${shellSingleQuote(draft.settings.proxy.trim())}`);
    for (const h of req.headers) {
      lines.push(`  -H ${shellSingleQuote(`${h.key}: ${h.value}`)}`);
    }
    if (draft.body.mode === "raw" && req.rawBody) {
      lines.push(`  --data-raw ${shellSingleQuote(req.rawBody)}`);
    } else if (draft.body.mode === "urlencoded") {
      for (const p of req.urlencodedPairs) {
        lines.push(`  --data-urlencode ${shellSingleQuote(`${p.key}=${p.value}`)}`);
      }
    } else if (draft.body.mode === "formdata") {
      for (const f of req.formFields) {
        if (f.isFile) {
          lines.push(`  -F ${shellSingleQuote(`${f.key}=@${f.fileName}`)}`);
        } else {
          lines.push(`  -F ${shellSingleQuote(`${f.key}=${f.value}`)}`);
        }
      }
    } else if (draft.body.mode === "binary") {
      lines.push(`  --data-binary ${shellSingleQuote(`@${draft.body.binaryFileName || "file.bin"}`)}`);
    }
    return lines.join(" \\\n");
  }

  if (target === "fetch") {
    const lines: string[] = [];
    const headerObj: Record<string, string> = {};
    for (const h of req.headers) {
      if (draft.body.mode === "formdata" && h.key.toLowerCase() === "content-type") continue;
      headerObj[h.key] = h.value;
    }

    let bodyExpr: string | null = null;
    if (draft.body.mode === "raw" && req.rawBody) {
      bodyExpr = JSON.stringify(req.rawBody);
    } else if (draft.body.mode === "urlencoded") {
      const pairs = req.urlencodedPairs.map((p) => [p.key, p.value]);
      lines.push(`const params = new URLSearchParams(${JSON.stringify(pairs, null, 2)});`);
      bodyExpr = "params";
    } else if (draft.body.mode === "formdata") {
      lines.push("const formData = new FormData();");
      for (const f of req.formFields) {
        if (f.isFile) {
          lines.push(`// formData.append(${JSON.stringify(f.key)}, fileInput.files[0]);`);
        } else {
          lines.push(`formData.append(${JSON.stringify(f.key)}, ${JSON.stringify(f.value)});`);
        }
      }
      bodyExpr = "formData";
    }

    lines.push(`const response = await fetch(${JSON.stringify(req.url)}, {`);
    lines.push(`  method: ${JSON.stringify(req.method)},`);
    if (Object.keys(headerObj).length > 0) {
      lines.push(`  headers: ${JSON.stringify(headerObj, null, 2).replace(/\n/g, "\n  ")},`);
    }
    if (bodyExpr) {
      lines.push(`  body: ${bodyExpr},`);
    }
    lines.push("});");
    lines.push("const text = await response.text();");
    lines.push("console.log(response.status, text);");
    return lines.join("\n");
  }

  if (target === "axios") {
    const headerObj: Record<string, string> = {};
    for (const h of req.headers) headerObj[h.key] = h.value;
    const configLines: string[] = [
      "import axios from 'axios';",
      "",
      "const response = await axios({",
      `  method: ${JSON.stringify(req.method.toLowerCase())},`,
      `  url: ${JSON.stringify(req.url)},`,
    ];
    if (Object.keys(headerObj).length > 0) {
      configLines.push(`  headers: ${JSON.stringify(headerObj, null, 2).replace(/\n/g, "\n  ")},`);
    }
    if (draft.body.mode === "raw" && req.rawBody) {
      if (draft.body.rawType === "json") {
        try {
          const parsed = JSON.parse(req.rawBody);
          configLines.push(`  data: ${JSON.stringify(parsed, null, 2).replace(/\n/g, "\n  ")},`);
        } catch {
          configLines.push(`  data: ${JSON.stringify(req.rawBody)},`);
        }
      } else {
        configLines.push(`  data: ${JSON.stringify(req.rawBody)},`);
      }
    } else if (draft.body.mode === "urlencoded") {
      const obj = Object.fromEntries(req.urlencodedPairs.map((p) => [p.key, p.value]));
      configLines.push(`  data: new URLSearchParams(${JSON.stringify(obj, null, 2).replace(/\n/g, "\n  ")}),`);
    }
    configLines.push("});");
    configLines.push("console.log(response.status, response.data);");
    return configLines.join("\n");
  }

  // python requests
  const pyLines: string[] = ["import requests", ""];
  pyLines.push(`url = ${JSON.stringify(req.url)}`);
  if (req.headers.length > 0) {
    const headerObj: Record<string, string> = {};
    for (const h of req.headers) headerObj[h.key] = h.value;
    pyLines.push(`headers = ${JSON.stringify(headerObj, null, 2)}`);
  }
  const kwargs: string[] = [];
  if (req.headers.length > 0) kwargs.push("headers=headers");
  if (draft.body.mode === "raw" && req.rawBody) {
    if (draft.body.rawType === "json") {
      pyLines.push(`payload = ${JSON.stringify(req.rawBody)}`);
      kwargs.push("data=payload.encode('utf-8')");
    } else {
      pyLines.push(`payload = ${JSON.stringify(req.rawBody)}`);
      kwargs.push("data=payload");
    }
  } else if (draft.body.mode === "urlencoded") {
    const obj = Object.fromEntries(req.urlencodedPairs.map((p) => [p.key, p.value]));
    pyLines.push(`payload = ${JSON.stringify(obj, null, 2)}`);
    kwargs.push("data=payload");
  } else if (draft.body.mode === "formdata") {
    const textObj = Object.fromEntries(req.formFields.filter((f) => !f.isFile).map((f) => [f.key, f.value]));
    if (Object.keys(textObj).length > 0) {
      pyLines.push(`data = ${JSON.stringify(textObj, null, 2)}`);
      kwargs.push("data=data");
    }
    const fileFields = req.formFields.filter((f) => f.isFile);
    if (fileFields.length > 0) {
      pyLines.push(
        `files = {${fileFields.map((f) => `${JSON.stringify(f.key)}: open(${JSON.stringify(f.fileName)}, 'rb')`).join(", ")}}`,
      );
      kwargs.push("files=files");
    }
  }
  if (!draft.settings.verifyTls) kwargs.push("verify=False");
  if (!draft.settings.followRedirects) kwargs.push("allow_redirects=False");
  kwargs.push(`timeout=${Math.max(1, Math.round(draft.settings.timeoutMs / 1000))}`);
  pyLines.push(`response = requests.request(${JSON.stringify(req.method)}, url${kwargs.length ? ", " + kwargs.join(", ") : ""})`);
  pyLines.push("print(response.status_code, response.text)");
  return pyLines.join("\n");
}
