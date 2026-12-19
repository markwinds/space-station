import {
  createEmptyRequestDraft,
  nextRowId,
  parseParamsFromUrl,
  type NetDebugCollection,
  type NetDebugEnvironment,
  type NetDebugRequestDraft,
} from "./types";

export interface ParsedImportBundle {
  collections: Array<{ id: string; name: string; parentId: string }>;
  requests: Array<NetDebugRequestDraft & { collectionId: string }>;
  environments: Array<{ name: string; isGlobal: boolean; variables: NetDebugEnvironment["variables"] }>;
}

function parsePostmanAuth(auth: any): NetDebugRequestDraft["auth"] {
  const base = createEmptyRequestDraft().auth;
  if (!auth || typeof auth !== "object") return base;
  const toMap = (arr: any): Record<string, string> => {
    const m: Record<string, string> = {};
    if (Array.isArray(arr)) {
      for (const item of arr) {
        if (item && typeof item.key === "string") m[item.key] = String(item.value ?? "");
      }
    } else if (arr && typeof arr === "object") {
      for (const [k, v] of Object.entries(arr)) m[k] = String(v ?? "");
    }
    return m;
  };
  if (auth.type === "bearer") {
    const m = toMap(auth.bearer);
    return { ...base, type: "bearer", token: m.token || "" };
  }
  if (auth.type === "basic") {
    const m = toMap(auth.basic);
    return { ...base, type: "basic", username: m.username || "", password: m.password || "" };
  }
  if (auth.type === "apikey") {
    const m = toMap(auth.apikey);
    return {
      ...base,
      type: "apikey",
      apiKeyName: m.key || "X-API-Key",
      apiKeyValue: m.value || "",
      apiKeyIn: m.in === "query" ? "query" : "header",
    };
  }
  return base;
}

function parsePostmanRequest(item: any, collectionId: string): NetDebugRequestDraft & { collectionId: string } {
  const req = item.request || {};
  const draft = createEmptyRequestDraft({
    name: typeof item.name === "string" && item.name.trim() ? item.name.trim() : "导入请求",
    method: typeof req.method === "string" ? req.method.toUpperCase() : "GET",
  });

  if (typeof req.url === "string") {
    draft.url = req.url;
    draft.params = parseParamsFromUrl(req.url);
  } else if (req.url && typeof req.url === "object") {
    draft.url = typeof req.url.raw === "string" ? req.url.raw : "";
    if (Array.isArray(req.url.query)) {
      draft.params = req.url.query.map((q: any) => ({
        id: nextRowId(),
        key: String(q.key ?? ""),
        value: String(q.value ?? ""),
        enabled: !q.disabled,
        description: typeof q.description === "string" ? q.description : "",
      }));
    } else {
      draft.params = parseParamsFromUrl(draft.url);
    }
  }

  if (Array.isArray(req.header)) {
    draft.headers = req.header.map((h: any) => ({
      id: nextRowId(),
      key: String(h.key ?? ""),
      value: String(h.value ?? ""),
      enabled: !h.disabled,
      description: typeof h.description === "string" ? h.description : "",
    }));
  }

  draft.auth = parsePostmanAuth(req.auth);

  if (req.body && typeof req.body === "object") {
    if (req.body.mode === "raw") {
      draft.body.mode = "raw";
      draft.body.raw = String(req.body.raw ?? "");
      const lang = req.body.options?.raw?.language;
      if (lang === "json" || lang === "xml" || lang === "html" || lang === "javascript" || lang === "text") {
        draft.body.rawType = lang;
      } else if (/^\s*[\[{]/.test(draft.body.raw)) {
        draft.body.rawType = "json";
      } else {
        draft.body.rawType = "text";
      }
    } else if (req.body.mode === "urlencoded" && Array.isArray(req.body.urlencoded)) {
      draft.body.mode = "urlencoded";
      draft.body.urlencoded = req.body.urlencoded.map((u: any) => ({
        id: nextRowId(),
        key: String(u.key ?? ""),
        value: String(u.value ?? ""),
        enabled: !u.disabled,
        description: typeof u.description === "string" ? u.description : "",
      }));
    } else if (req.body.mode === "formdata" && Array.isArray(req.body.formdata)) {
      draft.body.mode = "formdata";
      draft.body.formdata = req.body.formdata.map((f: any) => ({
        id: nextRowId(),
        key: String(f.key ?? ""),
        value: f.type === "file" ? "" : String(f.value ?? ""),
        enabled: !f.disabled,
        type: f.type === "file" ? "file" : "text",
        fileName: f.type === "file" ? String(f.src ?? "") : undefined,
        description: typeof f.description === "string" ? f.description : "",
      }));
    }
  }

  return { ...draft, collectionId };
}

export function parseImportJson(jsonText: string): ParsedImportBundle {
  let parsed: any;
  try {
    parsed = JSON.parse(jsonText);
  } catch {
    throw new Error("JSON 格式错误，无法解析。");
  }

  if (!parsed || typeof parsed !== "object") {
    throw new Error("导入内容必须是 JSON 对象。");
  }

  // Case 1: Space Station native export format
  if (parsed.format === "space-station-net-debug" || (Array.isArray(parsed.collections) && Array.isArray(parsed.requests))) {
    return {
      collections: Array.isArray(parsed.collections)
        ? parsed.collections.map((c: any) => ({
            id: String(c.id || nextRowId()),
            name: String(c.name || "导入目录"),
            parentId: String(c.parentId || ""),
          }))
        : [],
      requests: Array.isArray(parsed.requests) ? parsed.requests : [],
      environments: Array.isArray(parsed.environments) ? parsed.environments : [],
    };
  }

  // Case 2: Postman Collection v2.0 / v2.1
  if (parsed.info && Array.isArray(parsed.item)) {
    const bundle: ParsedImportBundle = { collections: [], requests: [], environments: [] };
    const rootId = nextRowId();
    bundle.collections.push({
      id: rootId,
      name: String(parsed.info.name || "Postman 导入集合"),
      parentId: "",
    });

    const walk = (items: any[], parentColId: string) => {
      for (const entry of items) {
        if (!entry || typeof entry !== "object") continue;
        if (Array.isArray(entry.item)) {
          const folderId = nextRowId();
          bundle.collections.push({
            id: folderId,
            name: String(entry.name || "未命名目录"),
            parentId: parentColId,
          });
          walk(entry.item, folderId);
        } else if (entry.request) {
          bundle.requests.push(parsePostmanRequest(entry, parentColId));
        }
      }
    };

    walk(parsed.item, rootId);

    if (Array.isArray(parsed.variable) && parsed.variable.length > 0) {
      bundle.environments.push({
        name: `${parsed.info.name || "Postman"} 变量`,
        isGlobal: false,
        variables: parsed.variable.map((v: any) => ({
          id: nextRowId(),
          key: String(v.key ?? ""),
          value: String(v.value ?? ""),
          enabled: !v.disabled,
          secret: false,
        })),
      });
    }
    return bundle;
  }

  // Case 3: Postman Environment JSON
  if (Array.isArray(parsed.values) && typeof parsed.name === "string") {
    return {
      collections: [],
      requests: [],
      environments: [
        {
          name: parsed.name,
          isGlobal: false,
          variables: parsed.values.map((v: any) => ({
            id: nextRowId(),
            key: String(v.key ?? ""),
            value: String(v.value ?? ""),
            enabled: v.enabled !== false,
            secret: v.type === "secret",
          })),
        },
      ],
    };
  }

  throw new Error("未识别的导入格式。支持 Postman Collection v2.1 / Environment JSON 或 Space Station 导出文件。");
}

export function buildExportBundle(
  collections: NetDebugCollection[],
  requests: NetDebugRequestDraft[],
  environments: NetDebugEnvironment[],
): string {
  return JSON.stringify(
    {
      format: "space-station-net-debug",
      version: 1,
      exportedAt: new Date().toISOString(),
      collections,
      requests,
      environments: environments.filter((e) => !e.isGlobal),
    },
    null,
    2,
  );
}
