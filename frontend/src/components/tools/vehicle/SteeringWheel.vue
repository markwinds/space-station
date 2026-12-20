<template>
  <div class="steering" :class="{ dragging }">
    <svg
      ref="svgRef"
      class="steering-svg"
      viewBox="-60 -60 120 120"
      @pointerdown="onDown"
      @pointermove="onMove"
      @pointerup="onUp"
      @pointercancel="onUp"
      @dblclick="emit('update:modelValue', 0)"
    >
      <g :transform="`rotate(${-modelValue})`">
        <circle r="52" class="rim" />
        <circle r="44" class="rim-inner" />
        <path d="M -44 4 L -12 10 L 12 10 L 44 4" class="spoke" />
        <path d="M 0 12 L 0 44" class="spoke" />
        <circle r="13" class="hub" />
        <rect x="-3" y="-56" width="6" height="11" rx="2" class="mark" />
      </g>
    </svg>
    <div class="steering-readout">
      <strong>{{ turnsLabel }}</strong>
      <small>前轮 {{ wheelDeg }}°</small>
    </div>
  </div>
</template>

<script setup lang="ts">
import { computed, ref } from "vue";

const props = defineProps<{
  modelValue: number;
  maxDeg: number;
  frontWheelDeg: number;
}>();
const emit = defineEmits<{ (e: "update:modelValue", value: number): void; (e: "dragging", value: boolean): void }>();

const svgRef = ref<SVGSVGElement | null>(null);
const dragging = ref(false);
let lastAngle = 0;

const turnsLabel = computed(() => {
  const turns = props.modelValue / 360;
  if (Math.abs(turns) < 0.02) return "回正";
  const full = Math.abs(props.modelValue) >= props.maxDeg - 0.5 ? " 满" : "";
  return `${turns > 0 ? "左" : "右"} ${Math.abs(turns).toFixed(2)} 圈${full}`;
});

const wheelDeg = computed(() => {
  const d = props.frontWheelDeg;
  return `${d > 0.05 ? "左 " : d < -0.05 ? "右 " : ""}${Math.abs(d).toFixed(1)}`;
});

function pointerAngle(event: PointerEvent) {
  const rect = svgRef.value!.getBoundingClientRect();
  const x = event.clientX - (rect.left + rect.width / 2);
  const y = event.clientY - (rect.top + rect.height / 2);
  // screen angle, clockwise positive; we want counter-clockwise = left = positive
  return (-Math.atan2(y, x) * 180) / Math.PI;
}

function onDown(event: PointerEvent) {
  svgRef.value?.setPointerCapture(event.pointerId);
  dragging.value = true;
  emit("dragging", true);
  lastAngle = pointerAngle(event);
}

function onMove(event: PointerEvent) {
  if (!dragging.value) return;
  const a = pointerAngle(event);
  let delta = a - lastAngle;
  if (delta > 180) delta -= 360;
  if (delta < -180) delta += 360;
  lastAngle = a;
  const next = Math.max(-props.maxDeg, Math.min(props.maxDeg, props.modelValue + delta));
  emit("update:modelValue", next);
}

function onUp(event: PointerEvent) {
  if (!dragging.value) return;
  if (svgRef.value?.hasPointerCapture?.(event.pointerId)) {
    svgRef.value.releasePointerCapture(event.pointerId);
  }
  dragging.value = false;
  emit("dragging", false);
}
</script>

<style scoped>
.steering {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 4px;
  user-select: none;
}

.steering-svg {
  width: 128px;
  height: 128px;
  touch-action: none;
  cursor: grab;
  filter: drop-shadow(0 4px 10px rgba(20, 30, 40, 0.25));
}

.dragging .steering-svg {
  cursor: grabbing;
}

.rim {
  fill: none;
  stroke: #26313b;
  stroke-width: 9;
}

.rim-inner {
  fill: rgba(255, 255, 255, 0.35);
  stroke: none;
}

.spoke {
  fill: none;
  stroke: #26313b;
  stroke-width: 7;
  stroke-linecap: round;
  stroke-linejoin: round;
}

.hub {
  fill: #33414d;
}

.mark {
  fill: #e8802a;
}

.steering-readout {
  display: flex;
  flex-direction: column;
  align-items: center;
  padding: 3px 10px;
  border-radius: 8px;
  background: rgba(255, 255, 255, 0.85);
  line-height: 1.25;
}

.steering-readout strong {
  font-size: 13px;
  color: #1e2b35;
}

.steering-readout small {
  font-size: 11px;
  color: #5b6773;
}
</style>
