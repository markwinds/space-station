<template>
  <div class="shot-app" :class="{ 'capture-ui-hidden': captureUiHidden }">
    <ImageAnnotationEditor
      ref="editorRef"
      title="浏览器截屏"
      empty-subtitle="本地截图与标注"
      download-prefix="space-station-screenshot"
      @status-change="documentStatus = $event"
    >
      <template #brand>
        <router-link class="shot-home" to="/" aria-label="返回首页">
          <img src="/pwa-icon-192.png" alt="Space Station" />
        </router-link>
        <div class="shot-brand-meta">
          <strong>浏览器截屏</strong>
          <small>{{ documentStatus }}</small>
        </div>
      </template>

      <template #source-actions>
        <button v-if="canCaptureScreen" class="primary-action" type="button" :disabled="capturing" @click="captureScreen">
          <n-icon><CameraOutline /></n-icon>
          {{ capturing ? "正在截取…" : "截取浏览器" }}
        </button>
        <button :class="{ 'primary-action': !canCaptureScreen }" type="button" :disabled="capturing" @click="handleImportClick">
          <n-icon><CloudUploadOutline /></n-icon>
          导入图片
        </button>
        <label v-if="canCaptureScreen" class="capture-option" title="取帧前隐藏本工具界面">
          <input v-model="hideUiDuringCapture" type="checkbox" :disabled="capturing" @change="saveCapturePreferences" />
          <n-icon><EyeOffOutline /></n-icon>
          <span>隐藏界面</span>
        </label>
        <label v-if="canCaptureScreen" class="capture-delay" title="选择捕获目标后的等待时间">
          <n-icon><TimerOutline /></n-icon>
          <select v-model.number="captureDelaySeconds" :disabled="capturing" aria-label="截图倒计时" @change="saveCapturePreferences">
            <option v-for="option in captureDelayOptions" :key="option.value" :value="option.value">
              {{ option.label }}
            </option>
          </select>
        </label>
        <input ref="fileInput" class="hidden-input" type="file" accept="image/*" @change="loadFile" />
      </template>

      <template #always-actions>
        <button type="button" class="ss-cmdp-trigger" title="快速搜索工具 (⌘K)" aria-label="快速搜索工具" @click="openCommandPalette">
          <n-icon size="14"><SearchOutline /></n-icon>
          <kbd>⌘K</kbd>
        </button>
      </template>

      <template #export-actions="{ copyImage, downloadImage }">
        <button type="button" @click="copyImage()">
          <n-icon><CopyOutline /></n-icon>
          复制
        </button>
        <button class="primary-action" type="button" @click="downloadImage()">
          <n-icon><DownloadOutline /></n-icon>
          下载 PNG
        </button>
      </template>

      <template #empty>
        <section class="shot-empty">
          <div class="empty-illustration" aria-hidden="true">
            <n-icon size="52"><ScanOutline /></n-icon>
          </div>
          <h2>{{ canCaptureScreen ? "截取浏览器内容后直接标注" : "打开图片进行本地标注" }}</h2>
          <p>{{ canCaptureScreen ? "系统会让你选择一个标签页、窗口或屏幕。截图只在当前浏览器中处理，不会上传到服务器。" : "图片只在当前浏览器本地处理，支持框选、箭头、马赛克、文字和裁剪，不会上传到服务器。" }}</p>
          <div class="empty-actions">
            <button v-if="canCaptureScreen" class="primary-action large" type="button" :disabled="capturing" @click="captureScreen">
              <n-icon><CameraOutline /></n-icon>
              {{ capturing ? "等待浏览器授权…" : "开始截屏" }}
            </button>
            <button :class="['large', { 'primary-action': !canCaptureScreen }]" type="button" @click="handleImportClick">打开已有图片</button>
          </div>
          <small v-if="canCaptureScreen">提示：截网页时直接选择目标标签页；截整个屏幕时可配置倒计时，并按需隐藏当前界面。</small>
        </section>
      </template>
    </ImageAnnotationEditor>

    <div v-if="captureCountdown !== null" class="capture-countdown" role="status">
      <strong>{{ captureCountdown }}</strong>
      <span>秒后截取，请切换到目标窗口</span>
    </div>
  </div>
</template>

<script setup lang="ts">
import {
  CameraOutline,
  CloudUploadOutline,
  CopyOutline,
  DownloadOutline,
  EyeOffOutline,
  ScanOutline,
  SearchOutline,
  TimerOutline,
} from "@vicons/ionicons5";
import { NIcon, useDialog, useMessage } from "naive-ui";
import { nextTick, onBeforeUnmount, onMounted, ref } from "vue";
import { onBeforeRouteLeave } from "vue-router";
import ImageAnnotationEditor from "@/components/image/ImageAnnotationEditor.vue";

const captureDelayOptions = [
  { value: 0, label: "立即" },
  { value: 1, label: "1 秒" },
  { value: 3, label: "3 秒" },
  { value: 5, label: "5 秒" },
  { value: 10, label: "10 秒" },
];
const capturePreferencesKey = "space-station:screenshot-capture-preferences";

const message = useMessage();
const dialog = useDialog();
const canCaptureScreen = typeof navigator !== "undefined" && Boolean(navigator.mediaDevices?.getDisplayMedia);
const editorRef = ref<InstanceType<typeof ImageAnnotationEditor> | null>(null);
const fileInput = ref<HTMLInputElement | null>(null);
const documentStatus = ref("本地截图与标注");
const capturing = ref(false);
const hideUiDuringCapture = ref(true);
const captureDelaySeconds = ref(3);
const captureUiHidden = ref(false);
const captureCountdown = ref<number | null>(null);

let activeStream: MediaStream | null = null;
let unmounted = false;
const captureTimers = new Set<number>();

onMounted(() => {
  loadCapturePreferences();
  window.addEventListener("beforeunload", handleBeforeUnload);
});

onBeforeUnmount(() => {
  unmounted = true;
  window.removeEventListener("beforeunload", handleBeforeUnload);
  captureTimers.forEach((timer) => window.clearTimeout(timer));
  captureTimers.clear();
  activeStream?.getTracks().forEach((track) => track.stop());
  activeStream = null;
});

function handleBeforeUnload(event: BeforeUnloadEvent) {
  if (!editorRef.value?.isDirty) return;
  event.preventDefault();
  event.returnValue = "";
}

onBeforeRouteLeave(() => {
  if (!editorRef.value?.isDirty) return true;
  return new Promise<boolean>((resolve) => {
    dialog.warning({
      title: "有未保存的图片修改",
      content: "当前截图有尚未保存的标注或裁剪修改，确定离开并返回首页吗？",
      positiveText: "不保存离开",
      negativeText: "继续编辑",
      onPositiveClick: () => resolve(true),
      onNegativeClick: () => resolve(false),
      onClose: () => resolve(false),
      onMaskClick: () => resolve(false),
    });
  });
});

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

function confirmDiscardDirty(actionLabel: string): Promise<boolean> {
  if (!editorRef.value?.isDirty) return Promise.resolve(true);
  return new Promise<boolean>((resolve) => {
    dialog.warning({
      title: "覆盖当前标注",
      content: `当前画布有尚未保存的标注或裁剪修改，${actionLabel}将会覆盖现有内容，是否继续？`,
      positiveText: "继续覆盖",
      negativeText: "取消",
      onPositiveClick: () => resolve(true),
      onNegativeClick: () => resolve(false),
      onClose: () => resolve(false),
      onMaskClick: () => resolve(false),
    });
  });
}

async function handleImportClick() {
  if (!(await confirmDiscardDirty("导入新图片"))) return;
  fileInput.value?.click();
}

async function captureScreen() {
  if (!navigator.mediaDevices?.getDisplayMedia) {
    message.error("当前浏览器不支持屏幕捕获，请改用“导入图片”。");
    return;
  }
  if (!(await confirmDiscardDirty("重新截取屏幕"))) return;

  capturing.value = true;
  let stream: MediaStream | null = null;
  try {
    stream = await navigator.mediaDevices.getDisplayMedia({
      video: { frameRate: { ideal: 1, max: 5 } },
      audio: false,
    });
    if (unmounted) return;
    activeStream = stream;
    const video = document.createElement("video");
    video.srcObject = stream;
    video.muted = true;
    video.playsInline = true;
    await video.play();
    await waitForVideoFrame(video, stream);
    if (unmounted) return;

    if (captureDelaySeconds.value > 0 || hideUiDuringCapture.value) await prepareCapture();
    if (unmounted) return;

    const output = document.createElement("canvas");
    output.width = video.videoWidth;
    output.height = video.videoHeight;
    output.getContext("2d")?.drawImage(video, 0, 0);
    captureUiHidden.value = false;
    await editorRef.value?.loadFromUrl(output.toDataURL("image/png"), true);
  } catch (error) {
    if (!unmounted && (error as DOMException)?.name !== "NotAllowedError") {
      message.error(error instanceof Error ? error.message : "截屏失败。");
    }
  } finally {
    captureCountdown.value = null;
    captureUiHidden.value = false;
    stream?.getTracks().forEach((track) => track.stop());
    if (activeStream === stream) activeStream = null;
    capturing.value = false;
  }
}

async function prepareCapture() {
  for (let remaining = captureDelaySeconds.value; remaining >= 1; remaining -= 1) {
    if (unmounted) return;
    captureCountdown.value = remaining;
    await delay(1000);
  }
  if (unmounted) return;
  captureCountdown.value = null;
  if (hideUiDuringCapture.value) {
    captureUiHidden.value = true;
    await nextTick();
    await new Promise<void>((resolve) => requestAnimationFrame(() => requestAnimationFrame(() => resolve())));
    await delay(160);
  }
}

function loadCapturePreferences() {
  try {
    const stored = JSON.parse(localStorage.getItem(capturePreferencesKey) ?? "null") as {
      delaySeconds?: unknown;
      hideUi?: unknown;
    } | null;
    if (typeof stored?.hideUi === "boolean") hideUiDuringCapture.value = stored.hideUi;
    if (typeof stored?.delaySeconds === "number" && captureDelayOptions.some((option) => option.value === stored.delaySeconds)) {
      captureDelaySeconds.value = stored.delaySeconds;
    }
  } catch {
    // Keep defaults when storage is unavailable or contains invalid data.
  }
}

function saveCapturePreferences() {
  try {
    localStorage.setItem(capturePreferencesKey, JSON.stringify({
      delaySeconds: captureDelaySeconds.value,
      hideUi: hideUiDuringCapture.value,
    }));
  } catch {
    // The capture flow still works when storage is unavailable.
  }
}

function delay(milliseconds: number) {
  return new Promise<void>((resolve) => {
    const timer = window.setTimeout(() => {
      captureTimers.delete(timer);
      resolve();
    }, milliseconds);
    captureTimers.add(timer);
  });
}

function waitForVideoFrame(video: HTMLVideoElement, stream?: MediaStream | null) {
  return new Promise<void>((resolve, reject) => {
    let settled = false;
    const videoTrack = stream?.getVideoTracks()[0];
    const cleanup = () => {
      video.removeEventListener("loadeddata", finish);
      video.removeEventListener("error", fail);
      videoTrack?.removeEventListener("ended", onEnded);
    };
    const fail = () => {
      if (settled) return;
      settled = true;
      cleanup();
      reject(new Error("无法读取所选页面的画面。"));
    };
    const onEnded = () => {
      if (settled) return;
      settled = true;
      cleanup();
      reject(new Error("屏幕共享已停止。"));
    };
    const finish = () => {
      if (settled) return;
      settled = true;
      cleanup();
      if (!video.videoWidth || !video.videoHeight) {
        reject(new Error("没有从所选页面读取到画面。"));
        return;
      }
      requestAnimationFrame(() => requestAnimationFrame(() => resolve()));
    };
    if (video.readyState >= HTMLMediaElement.HAVE_CURRENT_DATA) finish();
    else {
      video.addEventListener("loadeddata", finish, { once: true });
      video.addEventListener("error", fail, { once: true });
      videoTrack?.addEventListener("ended", onEnded, { once: true });
    }
  });
}

async function loadFile(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (!file) return;
  if (!file.type.startsWith("image/")) {
    message.warning("请选择图片文件。");
    return;
  }
  try {
    await editorRef.value?.loadFromUrl(await readAsDataUrl(file), true);
  } catch (error) {
    message.error(error instanceof Error ? error.message : "图片读取失败。");
  }
}

function readAsDataUrl(file: Blob) {
  return new Promise<string>((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(String(reader.result));
    reader.onerror = () => reject(new Error("图片读取失败。"));
    reader.readAsDataURL(file);
  });
}
</script>

<style scoped>
.shot-app {
  height: 100dvh;
  padding-top: env(safe-area-inset-top, 0px);
  padding-bottom: env(safe-area-inset-bottom, 0px);
  background: #ffffff;
  box-sizing: border-box;
  overflow: hidden;
}

@media (display-mode: standalone) {
  .shot-app {
    padding-top: 0;
  }
}

:global(html.is-pwa-standalone) .shot-app {
  padding-top: 0;
}

.shot-app.capture-ui-hidden {
  opacity: 0;
}

.shot-home {
  width: 38px;
  height: 38px;
  display: grid;
  place-items: center;
  flex: 0 0 auto;
  border-radius: 9px;
  overflow: hidden;
  text-decoration: none;
}

.shot-home img {
  width: 100%;
  height: 100%;
  display: block;
  object-fit: cover;
}

.shot-brand-meta {
  min-width: 0;
  display: grid;
  gap: 1px;
}

.shot-brand-meta strong {
  font-size: 14px;
}

.shot-brand-meta small {
  overflow: hidden;
  color: #73818b;
  font-size: 10px;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.hidden-input {
  display: none;
}

.capture-option {
  min-height: 34px;
  padding: 0 8px;
  display: inline-flex;
  align-items: center;
  gap: 5px;
  color: #566a77;
  font-size: 11px;
  font-weight: 700;
  white-space: nowrap;
  cursor: pointer;
}

.capture-option input {
  accent-color: #2563eb;
}

.capture-delay {
  min-height: 34px;
  display: inline-flex;
  align-items: center;
  gap: 4px;
  color: #566a77;
}

.capture-delay select {
  height: 30px;
  padding: 0 22px 0 7px;
  border: 1px solid rgba(30, 48, 62, 0.14);
  border-radius: 6px;
  background: #fff;
  color: #405663;
  font-size: 11px;
  font-weight: 700;
  outline: none;
  cursor: pointer;
}

.capture-delay select:focus {
  border-color: #2563eb;
  box-shadow: 0 0 0 2px rgba(37, 99, 235, 0.14);
}

.capture-delay select:disabled {
  cursor: not-allowed;
  opacity: 0.5;
}

.capture-countdown {
  position: fixed;
  inset: 0;
  z-index: 20;
  display: grid;
  place-content: center;
  justify-items: center;
  gap: 8px;
  background: rgba(12, 25, 34, 0.82);
  color: #fff;
  backdrop-filter: blur(8px);
}

.capture-countdown strong {
  font-size: 72px;
  line-height: 1;
  font-variant-numeric: tabular-nums;
}

.capture-countdown span {
  color: rgba(255, 255, 255, 0.78);
  font-size: 15px;
}

.shot-empty {
  width: min(620px, calc(100% - 48px));
  margin: auto;
  padding: 56px;
  display: grid;
  justify-items: center;
  text-align: center;
  border: 1px dashed rgba(35, 62, 80, 0.22);
  border-radius: 16px;
  background: rgba(255, 255, 255, 0.68);
  box-shadow: 0 20px 55px rgba(48, 67, 81, 0.08);
}

.empty-illustration {
  width: 104px;
  height: 82px;
  display: grid;
  place-items: center;
  margin-bottom: 18px;
  border-radius: 17px;
  background: linear-gradient(145deg, #dbeafe, #eff6ff);
  color: #2563eb;
}

.shot-empty h2 { margin: 0; font-size: 25px; }
.shot-empty p { max-width: 470px; margin: 12px 0 20px; color: #647681; line-height: 1.7; }
.shot-empty > small { margin-top: 20px; color: #87939b; line-height: 1.6; }
.empty-actions { display: flex; flex-wrap: wrap; justify-content: center; gap: 9px; }
button.large { min-height: 42px; padding: 0 18px; font-size: 14px; }

@media (max-width: 1050px) {
  .shot-brand-meta { display: none; }
  .capture-option span { display: none; }
}

@media (max-width: 760px) {
  .shot-home { width: 34px; height: 34px; }
  .shot-empty { padding: 32px 22px; }
}
</style>
