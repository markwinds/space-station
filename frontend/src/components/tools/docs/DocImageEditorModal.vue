<template>
  <n-modal
    :show="show"
    preset="card"
    title="图片标注编辑"
    :mask-closable="false"
    :style="modalStyle"
    content-style="padding: 0; display: flex; flex-direction: column; flex: 1; min-height: 0;"
    @update:show="emit('update:show', $event)"
  >
    <template #header-extra>
      <div class="img-editor-header-actions">
        <n-button size="small" secondary :disabled="operations.length === 0" @click="undo">撤销</n-button>
        <n-button size="small" secondary :disabled="redoStack.length === 0" @click="redo">重做</n-button>
        <n-button size="small" secondary :disabled="operations.length === 0 && !cropApplied" @click="resetAll">还原原图</n-button>
        <n-button size="small" type="primary" :loading="saving" :disabled="!loaded" @click="saveImage">保存</n-button>
      </div>
    </template>

    <div class="img-editor-toolbar">
      <div class="img-tool-group">
        <button
          v-for="item in tools"
          :key="item.value"
          type="button"
          :class="{ active: activeTool === item.value }"
          @click="activeTool = item.value"
        >{{ item.label }}</button>
      </div>
      <div class="img-tool-sep" />
      <div class="img-color-group">
        <button
          v-for="swatch in colors"
          :key="swatch"
          type="button"
          class="img-color-dot"
          :class="{ active: activeColor === swatch }"
          :style="{ background: swatch }"
          :aria-label="`颜色 ${swatch}`"
          @click="activeColor = swatch"
        />
      </div>
      <div class="img-tool-sep" />
      <div class="img-size-group">
        <button
          v-for="size in strokeSizes"
          :key="size"
          type="button"
          :class="{ active: strokeWidth === size }"
          @click="strokeWidth = size"
        >{{ size }}px</button>
      </div>
      <span v-if="activeTool === 'crop'" class="img-editor-hint">拖拽框选需要保留的区域，松手即可裁剪</span>
      <span v-else-if="activeTool === 'text'" class="img-editor-hint">点击画布任意位置输入文字</span>
    </div>

    <div ref="stageRef" class="img-editor-stage">
      <div v-if="loading" class="img-editor-state">正在加载图片…</div>
      <div v-else-if="loadError" class="img-editor-state img-editor-state--error">{{ loadError }}</div>
      <canvas
        v-show="loaded"
        ref="canvasRef"
        class="img-editor-canvas"
        @pointerdown="handlePointerDown"
        @pointermove="handlePointerMove"
        @pointerup="handlePointerUp"
        @pointercancel="handlePointerUp"
      />
    </div>
  </n-modal>
</template>

<script setup lang="ts">
import { NButton, NModal, useMessage } from "naive-ui";
import { nextTick, ref, watch } from "vue";
import { updateDocAsset, uploadDocAsset } from "@/api";
import { withCacheBust } from "./docEditorTypes";

type AnnotatorTool = "arrow" | "rect" | "pen" | "mosaic" | "text" | "crop";

interface Point {
  x: number;
  y: number;
}

type AnnotationOp =
  | { type: "arrow"; from: Point; to: Point; color: string; width: number }
  | { type: "rect"; from: Point; to: Point; color: string; width: number }
  | { type: "pen"; points: Point[]; color: string; width: number }
  | { type: "mosaic"; from: Point; to: Point; blockSize: number }
  | { type: "text"; at: Point; text: string; color: string; size: number };

const props = defineProps<{
  show: boolean;
  imageUrl: string;
  existingFilename?: string;
}>();

const emit = defineEmits<{
  "update:show": [value: boolean];
  saved: [payload: { filename: string; url: string }];
}>();

const message = useMessage();
const modalStyle = {
  width: "min(1140px, 95vw)",
  height: "min(820px, 90vh)",
  display: "flex",
  flexDirection: "column",
};

const tools: Array<{ label: string; value: AnnotatorTool }> = [
  { label: "箭头", value: "arrow" },
  { label: "矩形", value: "rect" },
  { label: "画笔", value: "pen" },
  { label: "马赛克", value: "mosaic" },
  { label: "文字", value: "text" },
  { label: "裁剪", value: "crop" },
];
const colors = ["#e53e3e", "#dd6b20", "#38a169", "#3182ce", "#1a202c", "#ffffff"];
const strokeSizes = [2, 4, 7];

const activeTool = ref<AnnotatorTool>("arrow");
const activeColor = ref("#e53e3e");
const strokeWidth = ref(4);
const loading = ref(false);
const loaded = ref(false);
const loadError = ref("");
const saving = ref(false);
const cropApplied = ref(false);

const stageRef = ref<HTMLElement | null>(null);
const canvasRef = ref<HTMLCanvasElement | null>(null);
let originalImage: HTMLImageElement | null = null;
let workingBaseCanvas: HTMLCanvasElement | null = null;
const operations = ref<AnnotationOp[]>([]);
const redoStack = ref<AnnotationOp[]>([]);
let draftOp: AnnotationOp | null = null;
let cropRect: { from: Point; to: Point } | null = null;
let drawing = false;

function cloneImageToCanvas(img: HTMLImageElement): HTMLCanvasElement {
  const off = document.createElement("canvas");
  off.width = img.naturalWidth || img.width;
  off.height = img.naturalHeight || img.height;
  const ctx = off.getContext("2d");
  ctx?.drawImage(img, 0, 0);
  return off;
}

async function loadImage() {
  if (!props.imageUrl) return;
  loading.value = true;
  loaded.value = false;
  loadError.value = "";
  operations.value = [];
  redoStack.value = [];
  draftOp = null;
  cropRect = null;
  cropApplied.value = false;
  try {
    const img = new Image();
    img.crossOrigin = "anonymous";
    await new Promise<void>((resolve, reject) => {
      img.onload = () => resolve();
      img.onerror = () => reject(new Error("无法加载该图片（可能受跨域限制）"));
      img.src = withCacheBust(props.imageUrl);
    });
    originalImage = img;
    workingBaseCanvas = cloneImageToCanvas(img);
    loaded.value = true;
    await nextTick();
    renderCanvas();
  } catch (error) {
    loadError.value = error instanceof Error ? error.message : "图片加载失败";
  } finally {
    loading.value = false;
  }
}

function drawArrow(ctx: CanvasRenderingContext2D, from: Point, to: Point, color: string, width: number) {
  const headLen = Math.max(12, width * 4);
  const angle = Math.atan2(to.y - from.y, to.x - from.x);
  ctx.save();
  ctx.strokeStyle = color;
  ctx.fillStyle = color;
  ctx.lineWidth = width;
  ctx.lineCap = "round";
  ctx.lineJoin = "round";
  ctx.beginPath();
  ctx.moveTo(from.x, from.y);
  ctx.lineTo(to.x - headLen * 0.6 * Math.cos(angle), to.y - headLen * 0.6 * Math.sin(angle));
  ctx.stroke();

  ctx.beginPath();
  ctx.moveTo(to.x, to.y);
  ctx.lineTo(to.x - headLen * Math.cos(angle - Math.PI / 6), to.y - headLen * Math.sin(angle - Math.PI / 6));
  ctx.lineTo(to.x - headLen * Math.cos(angle + Math.PI / 6), to.y - headLen * Math.sin(angle + Math.PI / 6));
  ctx.closePath();
  ctx.fill();
  ctx.restore();
}

function drawMosaic(ctx: CanvasRenderingContext2D, from: Point, to: Point, blockSize: number) {
  const x = Math.max(0, Math.floor(Math.min(from.x, to.x)));
  const y = Math.max(0, Math.floor(Math.min(from.y, to.y)));
  const w = Math.min(ctx.canvas.width - x, Math.ceil(Math.abs(to.x - from.x)));
  const h = Math.min(ctx.canvas.height - y, Math.ceil(Math.abs(to.y - from.y)));
  if (w < 2 || h < 2) return;
  const imgData = ctx.getImageData(x, y, w, h);
  const data = imgData.data;
  const step = Math.max(6, blockSize);
  for (let by = 0; by < h; by += step) {
    for (let bx = 0; bx < w; bx += step) {
      const sx = Math.min(w - 1, bx + Math.floor(step / 2));
      const sy = Math.min(h - 1, by + Math.floor(step / 2));
      const idx = (sy * w + sx) * 4;
      ctx.fillStyle = `rgb(${data[idx]}, ${data[idx + 1]}, ${data[idx + 2]})`;
      ctx.fillRect(x + bx, y + by, Math.min(step, w - bx), Math.min(step, h - by));
    }
  }
}

function applyOperation(ctx: CanvasRenderingContext2D, op: AnnotationOp) {
  if (op.type === "arrow") {
    drawArrow(ctx, op.from, op.to, op.color, op.width);
  } else if (op.type === "rect") {
    ctx.save();
    ctx.strokeStyle = op.color;
    ctx.lineWidth = op.width;
    ctx.strokeRect(
      Math.min(op.from.x, op.to.x),
      Math.min(op.from.y, op.to.y),
      Math.abs(op.to.x - op.from.x),
      Math.abs(op.to.y - op.from.y),
    );
    ctx.restore();
  } else if (op.type === "pen") {
    if (op.points.length < 2) return;
    ctx.save();
    ctx.strokeStyle = op.color;
    ctx.lineWidth = op.width;
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
    ctx.beginPath();
    ctx.moveTo(op.points[0].x, op.points[0].y);
    for (let i = 1; i < op.points.length; i += 1) ctx.lineTo(op.points[i].x, op.points[i].y);
    ctx.stroke();
    ctx.restore();
  } else if (op.type === "mosaic") {
    drawMosaic(ctx, op.from, op.to, op.blockSize);
  } else if (op.type === "text") {
    ctx.save();
    ctx.font = `700 ${op.size}px -apple-system, BlinkMacSystemFont, "PingFang SC", sans-serif`;
    ctx.fillStyle = op.color;
    ctx.strokeStyle = op.color === "#ffffff" ? "rgba(0,0,0,0.65)" : "rgba(255,255,255,0.85)";
    ctx.lineWidth = Math.max(2, op.size / 10);
    ctx.lineJoin = "round";
    ctx.strokeText(op.text, op.at.x, op.at.y);
    ctx.fillText(op.text, op.at.x, op.at.y);
    ctx.restore();
  }
}

function renderCanvas() {
  const canvas = canvasRef.value;
  if (!canvas || !workingBaseCanvas) return;
  canvas.width = workingBaseCanvas.width;
  canvas.height = workingBaseCanvas.height;
  const ctx = canvas.getContext("2d");
  if (!ctx) return;
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  ctx.drawImage(workingBaseCanvas, 0, 0);
  for (const op of operations.value) applyOperation(ctx, op);
  if (draftOp) applyOperation(ctx, draftOp);
  if (cropRect) {
    const x = Math.min(cropRect.from.x, cropRect.to.x);
    const y = Math.min(cropRect.from.y, cropRect.to.y);
    const w = Math.abs(cropRect.to.x - cropRect.from.x);
    const h = Math.abs(cropRect.to.y - cropRect.from.y);
    ctx.save();
    ctx.fillStyle = "rgba(0, 0, 0, 0.45)";
    ctx.fillRect(0, 0, canvas.width, y);
    ctx.fillRect(0, y + h, canvas.width, canvas.height - (y + h));
    ctx.fillRect(0, y, x, h);
    ctx.fillRect(x + w, y, canvas.width - (x + w), h);
    ctx.strokeStyle = "#79a8a5";
    ctx.lineWidth = Math.max(2, Math.round(canvas.width / 400));
    ctx.setLineDash([8, 4]);
    ctx.strokeRect(x, y, w, h);
    ctx.restore();
  }
}

function canvasPointFromEvent(event: PointerEvent): Point {
  const canvas = canvasRef.value!;
  const rect = canvas.getBoundingClientRect();
  const scaleX = canvas.width / Math.max(1, rect.width);
  const scaleY = canvas.height / Math.max(1, rect.height);
  return {
    x: Math.max(0, Math.min(canvas.width, (event.clientX - rect.left) * scaleX)),
    y: Math.max(0, Math.min(canvas.height, (event.clientY - rect.top) * scaleY)),
  };
}

function scaledStroke(): number {
  const canvas = canvasRef.value;
  if (!canvas) return strokeWidth.value;
  const rect = canvas.getBoundingClientRect();
  const ratio = canvas.width / Math.max(1, rect.width);
  return Math.max(2, Math.round(strokeWidth.value * ratio));
}

function handlePointerDown(event: PointerEvent) {
  if (!loaded.value || !canvasRef.value) return;
  const pt = canvasPointFromEvent(event);
  if (activeTool.value === "text") {
    const text = window.prompt("输入标注文字");
    if (text && text.trim()) {
      const size = Math.max(18, Math.round(scaledStroke() * 5.5));
      operations.value.push({ type: "text", at: pt, text: text.trim(), color: activeColor.value, size });
      redoStack.value = [];
      renderCanvas();
    }
    return;
  }
  canvasRef.value.setPointerCapture(event.pointerId);
  drawing = true;
  if (activeTool.value === "crop") {
    cropRect = { from: pt, to: pt };
  } else if (activeTool.value === "arrow") {
    draftOp = { type: "arrow", from: pt, to: pt, color: activeColor.value, width: scaledStroke() };
  } else if (activeTool.value === "rect") {
    draftOp = { type: "rect", from: pt, to: pt, color: activeColor.value, width: scaledStroke() };
  } else if (activeTool.value === "pen") {
    draftOp = { type: "pen", points: [pt], color: activeColor.value, width: scaledStroke() };
  } else if (activeTool.value === "mosaic") {
    draftOp = { type: "mosaic", from: pt, to: pt, blockSize: Math.max(10, scaledStroke() * 3) };
  }
  renderCanvas();
}

function handlePointerMove(event: PointerEvent) {
  if (!drawing) return;
  const pt = canvasPointFromEvent(event);
  if (cropRect) {
    cropRect.to = pt;
  } else if (draftOp) {
    if (draftOp.type === "pen") draftOp.points.push(pt);
    else if (draftOp.type === "arrow" || draftOp.type === "rect" || draftOp.type === "mosaic") draftOp.to = pt;
  }
  renderCanvas();
}

function handlePointerUp(event: PointerEvent) {
  if (!drawing) return;
  drawing = false;
  if (canvasRef.value?.hasPointerCapture(event.pointerId)) {
    canvasRef.value.releasePointerCapture(event.pointerId);
  }
  if (cropRect && canvasRef.value) {
    const x = Math.floor(Math.min(cropRect.from.x, cropRect.to.x));
    const y = Math.floor(Math.min(cropRect.from.y, cropRect.to.y));
    const w = Math.floor(Math.abs(cropRect.to.x - cropRect.from.x));
    const h = Math.floor(Math.abs(cropRect.to.y - cropRect.from.y));
    cropRect = null;
    if (w >= 16 && h >= 16) {
      // Flatten current canvas, then crop
      renderCanvas();
      const cropped = document.createElement("canvas");
      cropped.width = w;
      cropped.height = h;
      cropped.getContext("2d")?.drawImage(canvasRef.value, x, y, w, h, 0, 0, w, h);
      workingBaseCanvas = cropped;
      operations.value = [];
      redoStack.value = [];
      cropApplied.value = true;
    }
    renderCanvas();
    return;
  }
  if (draftOp) {
    operations.value.push(draftOp);
    redoStack.value = [];
    draftOp = null;
    renderCanvas();
  }
}

function undo() {
  const last = operations.value.pop();
  if (last) {
    redoStack.value.push(last);
    renderCanvas();
  }
}

function redo() {
  const next = redoStack.value.pop();
  if (next) {
    operations.value.push(next);
    renderCanvas();
  }
}

function resetAll() {
  if (!originalImage) return;
  workingBaseCanvas = cloneImageToCanvas(originalImage);
  operations.value = [];
  redoStack.value = [];
  cropRect = null;
  cropApplied.value = false;
  renderCanvas();
}

async function saveImage() {
  const canvas = canvasRef.value;
  if (!canvas || !loaded.value) return;
  saving.value = true;
  try {
    renderCanvas();
    const blob = await new Promise<Blob>((resolve, reject) => {
      canvas.toBlob((result) => (result ? resolve(result) : reject(new Error("图片编码失败"))), "image/png");
    });
    const canOverwritePng = Boolean(props.existingFilename && /\.png$/i.test(props.existingFilename));
    if (canOverwritePng && props.existingFilename) {
      const updated = await updateDocAsset(props.existingFilename, blob);
      emit("saved", { filename: updated.filename, url: withCacheBust(updated.url) });
    } else {
      const created = await uploadDocAsset("png", blob);
      emit("saved", { filename: created.filename, url: withCacheBust(created.url) });
    }
    message.success("图片已保存");
    emit("update:show", false);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "图片保存失败");
  } finally {
    saving.value = false;
  }
}

watch(
  () => props.show,
  (visible) => {
    if (visible) void loadImage();
  },
);
</script>

<style scoped>
.img-editor-header-actions {
  display: flex;
  align-items: center;
  gap: 8px;
}

.img-editor-toolbar {
  padding: 8px 14px;
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 10px;
  border-bottom: 1px solid #e2e8ee;
  background: #f7f9fb;
}

.img-tool-group,
.img-size-group {
  display: inline-flex;
  gap: 4px;
}

.img-tool-group button,
.img-size-group button {
  height: 28px;
  padding: 0 10px;
  border: 1px solid #d5dfe6;
  border-radius: 6px;
  background: #ffffff;
  color: #2f424f;
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.img-tool-group button.active,
.img-size-group button.active {
  border-color: #2c7a7b;
  background: #e6f4f3;
  color: #1c5b5c;
}

.img-tool-sep {
  width: 1px;
  height: 20px;
  background: #dce4ea;
}

.img-color-group {
  display: inline-flex;
  align-items: center;
  gap: 6px;
}

.img-color-dot {
  width: 18px;
  height: 18px;
  border: 2px solid #d5dfe6;
  border-radius: 999px;
  cursor: pointer;
}

.img-color-dot.active {
  box-shadow: 0 0 0 2px #2c7a7b;
}

.img-editor-hint {
  margin-left: auto;
  color: #6b7d8a;
  font-size: 12px;
}

.img-editor-stage {
  flex: 1;
  min-height: 0;
  padding: 16px;
  display: grid;
  place-items: center;
  overflow: auto;
  background: #eef2f5;
}

.img-editor-state {
  color: #5b6d7a;
  font-size: 13px;
}

.img-editor-state--error {
  color: #c53030;
}

.img-editor-canvas {
  max-width: 100%;
  max-height: 100%;
  object-fit: contain;
  border-radius: 6px;
  box-shadow: 0 6px 24px rgba(15, 23, 42, 0.14);
  cursor: crosshair;
  touch-action: none;
}
</style>
