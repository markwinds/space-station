import type { InjectionKey } from "vue";

export interface DocOutlineItem {
  id: string;
  level: number;
  text: string;
  pos: number;
}

export interface DocImageEditRequest {
  src: string;
  alt: string;
  isDrawio: boolean;
  updateSrc: (nextUrl: string) => void;
}

export interface DocImageActions {
  openEdit: (request: DocImageEditRequest) => void;
}

export const docImageActionsKey: InjectionKey<DocImageActions> = Symbol("doc-image-actions");

export function stripQueryAndHash(url: string): string {
  return url.split(/[?#]/)[0] || "";
}

export function isDrawioUrl(url: string): boolean {
  return /\.drawio\.svg$/i.test(stripQueryAndHash(url));
}

export function extractDocAssetFilename(url: string): string {
  const clean = stripQueryAndHash(url);
  const match = clean.match(/\/api\/tools\/docs\/assets\/([A-Za-z0-9._-]+)$/);
  return match ? match[1] : "";
}

export function withCacheBust(url: string): string {
  const clean = stripQueryAndHash(url);
  return `${clean}?v=${Date.now()}`;
}

export function extensionFromImageFile(file: File): string {
  const name = file.name.toLowerCase();
  if (name.endsWith(".drawio.svg")) return "drawio.svg";
  if (name.endsWith(".svg")) return "svg";
  if (name.endsWith(".png")) return "png";
  if (name.endsWith(".jpg") || name.endsWith(".jpeg")) return "jpg";
  if (name.endsWith(".webp")) return "webp";
  if (name.endsWith(".gif")) return "gif";
  if (file.type === "image/svg+xml") return "svg";
  if (file.type === "image/jpeg") return "jpg";
  if (file.type === "image/webp") return "webp";
  if (file.type === "image/gif") return "gif";
  return "png";
}
