<template>
  <div ref="containerRef" class="mon-chart" @mouseleave="hoverIndex = -1">
    <svg
      :viewBox="`0 0 ${svgWidth} ${height}`"
      :style="{ height: `${height}px` }"
      class="mon-chart__svg"
      @mousemove="handleMouseMove"
    >
      <!-- Horizontal gridlines -->
      <g v-for="tick in yTicks" :key="tick.label">
        <line
          :x1="padLeft"
          :x2="svgWidth - padRight"
          :y1="tick.y"
          :y2="tick.y"
          class="mon-chart__grid"
        />
        <text :x="padLeft - 7" :y="tick.y + 3.5" text-anchor="end" class="mon-chart__axis">
          {{ tick.label }}
        </text>
      </g>

      <!-- Reference limit line (e.g. FD soft limit) -->
      <g v-if="limitY !== null">
        <line
          :x1="padLeft"
          :x2="svgWidth - padRight"
          :y1="limitY"
          :y2="limitY"
          class="mon-chart__limit"
        />
        <text :x="svgWidth - padRight - 4" :y="Math.max(13, limitY - 4)" text-anchor="end" class="mon-chart__limit-text">
          {{ limitLabel }}
        </text>
      </g>

      <!-- Area fill for first primary series -->
      <path
        v-if="primaryAreaPath"
        :d="primaryAreaPath"
        :fill="series[0]?.color || '#6ec6bf'"
        fill-opacity="0.12"
      />

      <!-- Data lines -->
      <path
        v-for="item in renderedSeries"
        :key="item.id"
        :d="item.path"
        :stroke="item.color"
        :stroke-width="item.dashed ? 1.5 : 1.9"
        :stroke-dasharray="item.dashed ? '4 3' : undefined"
        fill="none"
        stroke-linejoin="round"
        stroke-linecap="round"
      />

      <!-- Hover crosshair -->
      <g v-if="hoverIndex >= 0 && hoverX !== null">
        <line
          :x1="hoverX"
          :x2="hoverX"
          :y1="padTop"
          :y2="height - padBottom"
          class="mon-chart__crosshair"
        />
        <circle
          v-for="pt in hoverPoints"
          :key="pt.id"
          :cx="hoverX"
          :cy="pt.y"
          r="3.2"
          :fill="pt.color"
          stroke="#101418"
          stroke-width="1.2"
        />
      </g>
    </svg>

    <div v-if="hoverIndex >= 0 && hoverPoints.length" class="mon-chart__tooltip">
      <div class="mon-chart__tooltip-time">{{ timestamps[hoverIndex] || "" }}</div>
      <div v-for="pt in hoverPoints" :key="pt.id" class="mon-chart__tooltip-row">
        <span class="mon-chart__dot" :style="{ backgroundColor: pt.color }" />
        <span class="mon-chart__tooltip-name">{{ pt.label }}</span>
        <strong>{{ formatValue(pt.value) }}</strong>
      </div>
    </div>

    <div v-if="series.length > 0" class="mon-chart__legend">
      <span v-for="item in series" :key="item.id" class="mon-chart__legend-item">
        <span class="mon-chart__dot" :style="{ backgroundColor: item.color }" />
        <span>{{ item.label }}</span>
        <strong v-if="latestValue(item) !== null">{{ formatValue(latestValue(item)!) }}</strong>
      </span>
    </div>
  </div>
</template>

<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, ref } from "vue";

export interface MonitorChartSeries {
  id: string;
  label: string;
  color: string;
  values: Array<number | null>;
  dashed?: boolean;
}

const props = withDefaults(
  defineProps<{
    series: MonitorChartSeries[];
    timestamps: string[];
    maxPoints?: number;
    minY?: number;
    maxY?: number;
    unit?: string;
    limitValue?: number | null;
    limitLabel?: string;
    height?: number;
  }>(),
  {
    maxPoints: 90,
    minY: 0,
    maxY: undefined,
    unit: "%",
    limitValue: null,
    limitLabel: "",
    height: 136,
  },
);

const containerRef = ref<HTMLElement | null>(null);
const svgWidth = ref(460);
const padLeft = 46;
const padRight = 10;
const padTop = 10;
const padBottom = 10;
const hoverIndex = ref(-1);

let resizeObserver: ResizeObserver | null = null;

function syncContainerWidth() {
  const el = containerRef.value;
  if (!el) return;
  const measured = Math.round(el.clientWidth);
  if (measured >= 180) {
    svgWidth.value = measured;
  }
}

onMounted(() => {
  syncContainerWidth();
  if (containerRef.value && typeof ResizeObserver !== "undefined") {
    resizeObserver = new ResizeObserver(() => syncContainerWidth());
    resizeObserver.observe(containerRef.value);
  }
});

onBeforeUnmount(() => {
  resizeObserver?.disconnect();
  resizeObserver = null;
});

const pointCount = computed(() => {
  const maxSeriesLen = props.series.reduce((acc, s) => Math.max(acc, s.values.length), 0);
  return Math.max(2, Math.max(props.timestamps.length, maxSeriesLen));
});

const effectiveMaxY = computed(() => {
  if (props.maxY !== undefined) return props.maxY;
  let peak = 1;
  for (const s of props.series) {
    for (const v of s.values) {
      if (v !== null && Number.isFinite(v) && v > peak) peak = v;
    }
  }
  if (props.limitValue && props.limitValue > 0 && props.limitValue <= peak * 1.4) {
    peak = Math.max(peak, props.limitValue);
  }
  if (peak <= 10) return Math.ceil(peak * 1.25);
  return Math.ceil((peak * 1.15) / 5) * 5;
});

function xForIndex(index: number): number {
  const usable = Math.max(10, svgWidth.value - padLeft - padRight);
  const denom = Math.max(1, pointCount.value - 1);
  return padLeft + (index / denom) * usable;
}

function yForValue(val: number): number {
  const span = Math.max(1e-6, effectiveMaxY.value - props.minY);
  const ratio = Math.max(0, Math.min(1, (val - props.minY) / span));
  const usable = props.height - padTop - padBottom;
  return props.height - padBottom - ratio * usable;
}

const yTicks = computed(() => {
  const steps = [0, 0.5, 1];
  return steps.map((ratio) => {
    const val = props.minY + (effectiveMaxY.value - props.minY) * ratio;
    return {
      y: yForValue(val),
      label: formatAxis(val),
    };
  });
});

const limitY = computed<number | null>(() => {
  if (!props.limitValue || props.limitValue <= 0) return null;
  if (props.limitValue > effectiveMaxY.value * 1.05) return null;
  return yForValue(props.limitValue);
});

const renderedSeries = computed(() =>
  props.series.map((s) => {
    let d = "";
    let started = false;
    for (let i = 0; i < s.values.length; i += 1) {
      const val = s.values[i];
      if (val === null || !Number.isFinite(val)) {
        started = false;
        continue;
      }
      const x = xForIndex(i).toFixed(1);
      const y = yForValue(val).toFixed(1);
      d += started ? ` L ${x} ${y}` : ` M ${x} ${y}`;
      started = true;
    }
    return { id: s.id, color: s.color, dashed: Boolean(s.dashed), path: d.trim() };
  }),
);

const primaryAreaPath = computed(() => {
  const first = props.series[0];
  if (!first) return "";
  const pts: Array<{ x: number; y: number }> = [];
  for (let i = 0; i < first.values.length; i += 1) {
    const v = first.values[i];
    if (v !== null && Number.isFinite(v)) {
      pts.push({ x: xForIndex(i), y: yForValue(v) });
    }
  }
  if (pts.length < 2) return "";
  const baseY = props.height - padBottom;
  const line = pts.map((p, idx) => `${idx === 0 ? "M" : "L"} ${p.x.toFixed(1)} ${p.y.toFixed(1)}`).join(" ");
  return `${line} L ${pts[pts.length - 1].x.toFixed(1)} ${baseY} L ${pts[0].x.toFixed(1)} ${baseY} Z`;
});

const hoverX = computed<number | null>(() => {
  if (hoverIndex.value < 0) return null;
  return xForIndex(hoverIndex.value);
});

const hoverPoints = computed(() => {
  if (hoverIndex.value < 0) return [];
  const out: Array<{ id: string; label: string; color: string; value: number; y: number }> = [];
  for (const s of props.series) {
    const val = s.values[hoverIndex.value];
    if (val !== null && val !== undefined && Number.isFinite(val)) {
      out.push({ id: s.id, label: s.label, color: s.color, value: val, y: yForValue(val) });
    }
  }
  return out;
});

function latestValue(s: MonitorChartSeries): number | null {
  for (let i = s.values.length - 1; i >= 0; i -= 1) {
    const v = s.values[i];
    if (v !== null && Number.isFinite(v)) return v;
  }
  return null;
}

function formatAxis(val: number): string {
  if (props.unit === "%") return `${Math.round(val)}%`;
  if (val >= 1000000) return `${(val / 1000000).toFixed(1)}M`;
  if (val >= 1000) return `${(val / 1000).toFixed(1)}k`;
  return String(Math.round(val));
}

function formatValue(val: number): string {
  if (props.unit === "%") return `${val.toFixed(1)}%`;
  if (props.unit === "MiB") return `${val.toFixed(1)} MiB`;
  return `${Math.round(val)}${props.unit ? ` ${props.unit}` : ""}`;
}

function handleMouseMove(event: MouseEvent) {
  const svg = event.currentTarget as SVGSVGElement | null;
  if (!svg) return;
  const rect = svg.getBoundingClientRect();
  if (rect.width <= 0) return;
  const relX = ((event.clientX - rect.left) / rect.width) * svgWidth.value;
  const usable = Math.max(10, svgWidth.value - padLeft - padRight);
  const ratio = Math.max(0, Math.min(1, (relX - padLeft) / usable));
  const idx = Math.round(ratio * Math.max(0, pointCount.value - 1));
  hoverIndex.value = Math.min(idx, Math.max(0, props.timestamps.length - 1));
}
</script>

<style scoped>
.mon-chart {
  position: relative;
  display: flex;
  flex-direction: column;
  gap: 5px;
}
.mon-chart__svg {
  width: 100%;
  display: block;
  border-radius: 6px;
  background: #0d1317;
  border: 1px solid #223039;
}
.mon-chart__grid {
  stroke: rgba(130, 155, 170, 0.14);
  stroke-width: 1;
}
.mon-chart__axis {
  fill: #849ba8;
  font: 10.5px/1 ui-monospace, SFMono-Regular, Menlo, monospace;
}
.mon-chart__limit {
  stroke: #e06c75;
  stroke-width: 1;
  stroke-dasharray: 3 3;
}
.mon-chart__limit-text {
  fill: #f08a95;
  font: 10.5px/1 ui-monospace, SFMono-Regular, Menlo, monospace;
}
.mon-chart__crosshair {
  stroke: rgba(155, 199, 196, 0.45);
  stroke-width: 1;
  stroke-dasharray: 2 2;
}
.mon-chart__tooltip {
  position: absolute;
  top: 6px;
  left: 52px;
  pointer-events: none;
  padding: 5px 8px;
  border-radius: 6px;
  background: rgba(16, 24, 30, 0.94);
  border: 1px solid #354a57;
  font-size: 11px;
  color: #dce6eb;
  display: flex;
  flex-direction: column;
  gap: 2px;
  box-shadow: 0 4px 12px rgba(0, 0, 0, 0.4);
}
.mon-chart__tooltip-time {
  color: #8ba0ad;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 10px;
}
.mon-chart__tooltip-row {
  display: flex;
  align-items: center;
  gap: 5px;
}
.mon-chart__tooltip-name {
  color: #b7c8d1;
}
.mon-chart__legend {
  display: flex;
  flex-wrap: wrap;
  gap: 8px 12px;
  font-size: 11px;
  color: #9bb0bc;
}
.mon-chart__legend-item {
  display: inline-flex;
  align-items: center;
  gap: 5px;
}
.mon-chart__legend-item strong {
  color: #e6f2f5;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.mon-chart__dot {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  flex: 0 0 auto;
}
</style>
