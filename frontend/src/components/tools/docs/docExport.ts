function escapeHtml(text: string): string {
  return text
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function sanitizeFilename(name: string, fallback: string): string {
  const cleaned = name.trim().replace(/[\\/:*?"<>|]+/g, "_");
  return cleaned || fallback;
}

function blobToDataUri(blob: Blob): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(String(reader.result || ""));
    reader.onerror = () => reject(new Error("图片编码失败"));
    reader.readAsDataURL(blob);
  });
}

async function inlineImagesAndNormalizeHtml(rawHtml: string): Promise<string> {
  const parser = new DOMParser();
  const doc = parser.parseFromString(`<div id="root">${rawHtml}</div>`, "text/html");
  const root = doc.getElementById("root");
  if (!root) return rawHtml;

  const imgs = Array.from(root.querySelectorAll("img"));
  await Promise.all(
    imgs.map(async (img) => {
      const src = img.getAttribute("src") || "";
      const align = img.getAttribute("data-align") || "left";
      const width = img.getAttribute("data-width") || img.getAttribute("width") || "";

      if (src.startsWith("/api/tools/docs/assets/") || src.startsWith(`${window.location.origin}/api/tools/docs/assets/`)) {
        try {
          const resp = await fetch(src, { cache: "no-store" });
          if (resp.ok) {
            const blob = await resp.blob();
            const dataUri = await blobToDataUri(blob);
            if (dataUri) img.setAttribute("src", dataUri);
          }
        } catch {
          // Keep original src if fetch fails
        }
      }

      if (width) {
        img.style.width = width;
      }

      // Wrap block images with explicit alignment container for consistent HTML/PDF rendering
      const wrapper = doc.createElement("figure");
      wrapper.className = `doc-export-figure is-align-${align}`;
      img.parentNode?.insertBefore(wrapper, img);
      wrapper.appendChild(img);
    }),
  );

  return root.innerHTML;
}

const EXPORT_CSS = `
:root { color-scheme: light; }
* { box-sizing: border-box; }
html, body {
  margin: 0;
  padding: 0;
  background: #ffffff;
  color: #23313d;
  font-family: -apple-system, BlinkMacSystemFont, "PingFang SC", "Hiragino Sans GB", "Microsoft YaHei", "Segoe UI", Roboto, sans-serif;
  font-size: 15px;
  line-height: 1.78;
}
.doc-export-page {
  max-width: 820px;
  margin: 0 auto;
  padding: 40px 44px 72px;
}
.doc-export-title {
  margin: 0 0 24px;
  padding-bottom: 12px;
  border-bottom: 2px solid #e6edf2;
  font-size: 28px;
  font-weight: 800;
  line-height: 1.3;
  color: #10202b;
}
h1, h2, h3, h4 { color: #12202b; font-weight: 700; page-break-after: avoid; break-after: avoid; }
h1 { margin: 1.25em 0 0.55em; padding-bottom: 0.25em; border-bottom: 1px solid #ebf0f4; font-size: 1.75em; line-height: 1.3; }
h2 { margin: 1.15em 0 0.5em; padding-bottom: 0.2em; border-bottom: 1px solid #f0f4f7; font-size: 1.4em; line-height: 1.35; }
h3 { margin: 1em 0 0.4em; font-size: 1.18em; line-height: 1.4; }
h4 { margin: 0.9em 0 0.35em; font-size: 1.04em; }
p { margin: 0.55em 0; }
a { color: #1e7173; text-decoration: underline; text-underline-offset: 2px; }
mark { padding: 0 3px; border-radius: 3px; background: #fef08a; color: inherit; }
code {
  padding: 1px 5px;
  border-radius: 4px;
  background: #f1f5f8;
  color: #c53030;
  font-family: "JetBrains Mono", "SFMono-Regular", Menlo, Monaco, Consolas, monospace;
  font-size: 0.88em;
}
pre {
  margin: 14px 0;
  padding: 13px 16px;
  border-radius: 8px;
  border: 1px solid #e2e9ef;
  background: #f6f9fb;
  overflow-x: auto;
  line-height: 1.6;
  page-break-inside: avoid;
  break-inside: avoid;
}
pre code {
  padding: 0;
  background: transparent;
  color: #22303c;
  font-size: 13px;
}
blockquote {
  margin: 12px 0;
  padding: 6px 14px;
  border-left: 3px solid #2c7a7b;
  background: #f6faf9;
  border-radius: 0 6px 6px 0;
  color: #4a5e6d;
}
ul, ol { margin: 0.55em 0; padding-left: 1.55em; }
li > p { margin: 0.2em 0; }
ul[data-type="taskList"] { list-style: none; padding-left: 0; }
ul[data-type="taskList"] li { display: flex; align-items: flex-start; gap: 8px; margin: 4px 0; }
ul[data-type="taskList"] li > label { flex: 0 0 auto; margin-top: 4px; }
ul[data-type="taskList"] li[data-checked="true"] > div { color: #7d8f9c; text-decoration: line-through; }
hr { margin: 22px 0; border: 0; border-top: 1px solid #e1e8ee; }
table {
  width: 100%;
  margin: 14px 0;
  border-collapse: collapse;
  page-break-inside: auto;
}
tr { page-break-inside: avoid; break-inside: avoid; }
th, td {
  padding: 7px 10px;
  border: 1px solid #dbe4eb;
  vertical-align: top;
  text-align: left;
}
th { background: #f3f7fa; font-weight: 700; color: #1c2e3a; }
.doc-export-figure {
  margin: 14px 0;
  display: flex;
  justify-content: flex-start;
  page-break-inside: avoid;
  break-inside: avoid;
}
.doc-export-figure.is-align-center { justify-content: center; }
.doc-export-figure.is-align-right { justify-content: flex-end; }
.doc-export-figure img {
  display: block;
  max-width: 100%;
  height: auto;
  border-radius: 6px;
}
.hljs-comment, .hljs-quote { color: #7a8a99; font-style: italic; }
.hljs-keyword, .hljs-selector-tag, .hljs-literal { color: #8b3a8b; font-weight: 600; }
.hljs-string, .hljs-attr { color: #20734d; }
.hljs-number, .hljs-built_in { color: #b45309; }
.hljs-title, .hljs-function { color: #1d5fa7; }
@page {
  size: A4;
  margin: 16mm 14mm;
}
@media print {
  html, body {
    -webkit-print-color-adjust: exact;
    print-color-adjust: exact;
  }
  .doc-export-page {
    max-width: none;
    padding: 0;
  }
}
`;

export async function buildStandaloneHtml(title: string, rawBodyHtml: string): Promise<string> {
  const normalizedBody = await inlineImagesAndNormalizeHtml(rawBodyHtml);
  const safeTitle = escapeHtml(title.trim() || "未命名文档");
  return `<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>${safeTitle}</title>
  <style>${EXPORT_CSS}</style>
</head>
<body>
  <article class="doc-export-page">
    <h1 class="doc-export-title">${safeTitle}</h1>
    <div class="doc-export-content">${normalizedBody}</div>
  </article>
</body>
</html>`;
}

export function downloadMarkdownFile(title: string, markdown: string) {
  const safeName = sanitizeFilename(title, "document");
  const blob = new Blob([markdown], { type: "text/markdown;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url;
  link.download = `${safeName}.md`;
  link.click();
  URL.revokeObjectURL(url);
}

export async function downloadStandaloneHtmlFile(title: string, rawBodyHtml: string) {
  const html = await buildStandaloneHtml(title, rawBodyHtml);
  const safeName = sanitizeFilename(title, "document");
  const blob = new Blob([html], { type: "text/html;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url;
  link.download = `${safeName}.html`;
  link.click();
  URL.revokeObjectURL(url);
}

export async function printDocumentToPdf(title: string, rawBodyHtml: string) {
  const html = await buildStandaloneHtml(title, rawBodyHtml);
  const iframe = document.createElement("iframe");
  iframe.style.position = "fixed";
  iframe.style.right = "0";
  iframe.style.bottom = "0";
  iframe.style.width = "0";
  iframe.style.height = "0";
  iframe.style.border = "0";
  iframe.style.visibility = "hidden";
  document.body.appendChild(iframe);

  const prevTitle = document.title;
  const safeTitle = sanitizeFilename(title, "document");

  const cleanup = () => {
    document.title = prevTitle;
    window.setTimeout(() => {
      iframe.remove();
    }, 300);
  };

  await new Promise<void>((resolve, reject) => {
    iframe.onload = async () => {
      try {
        const win = iframe.contentWindow;
        const doc = iframe.contentDocument;
        if (!win || !doc) {
          reject(new Error("无法初始化打印视图"));
          return;
        }
        const imgs = Array.from(doc.querySelectorAll("img"));
        await Promise.all(
          imgs.map((img) =>
            img.complete
              ? Promise.resolve()
              : new Promise<void>((done) => {
                  img.onload = () => done();
                  img.onerror = () => done();
                }),
          ),
        );
        document.title = safeTitle;
        win.onafterprint = cleanup;
        win.focus();
        win.print();
        resolve();
      } catch (err) {
        cleanup();
        reject(err);
      }
    };
    iframe.srcdoc = html;
  });

  // Fallback cleanup if browser doesn't fire onafterprint
  window.setTimeout(() => {
    if (document.body.contains(iframe)) cleanup();
  }, 60000);
}
