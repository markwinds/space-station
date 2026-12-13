import { normalizeAngle, rectPolygon, type Polygon, type Vec } from "./geometry.ts";
import { bodyPolygon, minRadius, vehicleLength, type Pose, type VehicleSpec } from "./kinematics.ts";

export type ObstacleKind = "wall" | "car" | "curb" | "box";

export interface Obstacle {
  id: string;
  kind: ObstacleKind;
  poly: Polygon;
  /** for parked cars: heading, used to draw windows */
  heading?: number;
  color?: string;
}

export interface Marking {
  points: Vec[];
  dashed?: boolean;
  color?: string;
  width?: number;
  closed?: boolean;
}

export interface World {
  start: Pose;
  obstacles: Obstacle[];
  markings: Marking[];
  /** target footprint drawn as a dashed outline */
  target?: Polygon;
  /** arrow hint (from, to) */
  hint?: [Vec, Vec];
  /** initial view centre and visible span in metres */
  view: { x: number; y: number; span: number };
}

export interface GoalCheck {
  label: string;
  ok: boolean;
  value: string;
}

export interface ScenarioParam {
  key: string;
  label: string;
  min: number;
  max: number;
  step: number;
  default: number;
  unit: string;
}

export interface ScenarioDef {
  id: string;
  title: string;
  summary: string;
  skills: string[];
  principle: string[];
  tips: string[];
  params: ScenarioParam[];
  /** move count (segments) for 3 stars */
  par: (v: VehicleSpec, params: Record<string, number>) => number;
  build: (v: VehicleSpec, params: Record<string, number>) => World;
  evaluate: (v: VehicleSpec, pose: Pose, world: World, params: Record<string, number>) => GoalCheck[];
}

const PARKED_LEN = 4.7;
const PARKED_W = 1.85;
const PARKED_COLORS = ["#8a96a3", "#a59a8c", "#7f8f86", "#9a8ea3"];

let idSeed = 0;
function nextId(prefix: string) {
  idSeed += 1;
  return `${prefix}-${idSeed}`;
}

export function wallBox(minX: number, minY: number, maxX: number, maxY: number, kind: ObstacleKind = "wall"): Obstacle {
  return {
    id: nextId(kind),
    kind,
    poly: rectPolygon((minX + maxX) / 2, (minY + maxY) / 2, maxX - minX, maxY - minY),
  };
}

/** Parked car whose rear bumper centre... described by centre + heading. */
export function parkedCar(cx: number, cy: number, heading = 0, index = 0): Obstacle {
  return {
    id: nextId("car"),
    kind: "car",
    heading,
    color: PARKED_COLORS[index % PARKED_COLORS.length],
    poly: rectPolygon(cx, cy, PARKED_LEN, PARKED_W, heading),
  };
}

function bounds(poly: Polygon) {
  let minX = Infinity;
  let minY = Infinity;
  let maxX = -Infinity;
  let maxY = -Infinity;
  for (const p of poly) {
    minX = Math.min(minX, p.x);
    minY = Math.min(minY, p.y);
    maxX = Math.max(maxX, p.x);
    maxY = Math.max(maxY, p.y);
  }
  return { minX, minY, maxX, maxY };
}

function fmt(n: number, digits = 2) {
  return n.toFixed(digits);
}

function headingError(theta: number, target: number) {
  return Math.abs((normalizeAngle(theta - target) * 180) / Math.PI);
}

/** Pose of the rear axle centre so that the body's right side sits at y=rightY and rear bumper at x=rearX, heading east. */
function poseFromRearRight(v: VehicleSpec, rearX: number, rightY: number): Pose {
  return { x: rearX + v.rearOverhang, y: rightY + v.width / 2, theta: 0 };
}

const CURB_GAP = 0.25;

// ---------------------------------------------------------------------------

const parallelParking: ScenarioDef = {
  id: "parallel",
  title: "侧方停车",
  summary: "倒车进入两车之间的路边车位，最后停正、贴近路沿。",
  skills: ["倒车几何", "后轴走内圈", "车头外摆"],
  principle: [
    "倒车时后轴是“领头”的一端，并且走的是最小的圆。所以只要车尾先对准车位，车位长度比车长多出一点就够了。",
    "一边倒车一边把方向打向车位一侧，车身会产生角度。当车尾进入车位的深度够了，再反向打方向，把车身角度消掉（横移的原理：横移 = 角度 × 距离）。",
    "反向打方向的时候，车头会向外摆（看前外角的半径），要注意前车的左后角。",
  ],
  tips: [
    "起点：与前车并排，两车侧面相距约 1 米，后保险杠略超过前车的车尾。",
    "第一段：向右打满方向倒车，车身转过 35°~45° 左右时回正。",
    "第二段：直线倒车，等后内轮接近路沿延长线时，向左打满方向继续倒车。",
    "最后：前后小幅修正，让车身摆正。",
  ],
  params: [{ key: "extra", label: "车位余量", min: 0.8, max: 3.0, step: 0.1, default: 1.8, unit: "m" }],
  // 2 moves (one reverse + one forward correction) is achievable with ≥ 1.8 m spare length
  par: (_v, params) => (params.extra >= 1.8 ? 2 : 4),
  build(v, params) {
    const slot = vehicleLength(v) + params.extra;
    const parkedY = CURB_GAP + PARKED_W / 2;
    const parkedLeft = CURB_GAP + PARKED_W;
    const roadTop = parkedLeft + 4.6;
    const start = poseFromRearRight(v, slot + 0.6, parkedLeft + 0.9);
    return {
      start,
      obstacles: [
        wallBox(-30, -1.2, 40, 0, "curb"),
        wallBox(-30, roadTop, 40, roadTop + 1.2, "curb"),
        parkedCar(-PARKED_LEN / 2, parkedY, 0, 0),
        parkedCar(slot + PARKED_LEN / 2, parkedY, 0, 1),
        parkedCar(slot + PARKED_LEN * 1.5 + 1.2, parkedY, 0, 2),
      ],
      markings: [
        { points: [{ x: 0, y: 0 }, { x: 0, y: parkedLeft + 0.1 }, { x: slot, y: parkedLeft + 0.1 }, { x: slot, y: 0 }], color: "rgba(255,255,255,0.75)", width: 0.08 },
      ],
      target: bodyPolygon(v, poseFromRearRight(v, params.extra / 2, CURB_GAP)),
      view: { x: slot / 2 + 2, y: roadTop / 2, span: 22 },
    };
  },
  evaluate(v, pose, _world, params) {
    const slot = vehicleLength(v) + params.extra;
    const b = bounds(bodyPolygon(v, pose));
    const parkedLeft = CURB_GAP + PARKED_W;
    const inSlot = b.minX >= -0.01 && b.maxX <= slot + 0.01 && b.maxY <= parkedLeft + 0.15;
    const curb = b.minY;
    const err = headingError(pose.theta, 0);
    return [
      { label: "车身完全进入车位", ok: inSlot, value: inSlot ? "是" : "否" },
      { label: "距路沿 ≤ 0.35 m", ok: curb <= 0.35, value: `${fmt(curb)} m` },
      { label: "车身角度 ≤ 3°", ok: err <= 3, value: `${fmt(err, 1)}°` },
    ];
  },
};

// ---------------------------------------------------------------------------

const narrowUTurn: ScenarioDef = {
  id: "uturn",
  title: "窄路掉头",
  summary: "在两侧都有墙的窄路上，用尽量少的前进/后退次数完成 180° 掉头。",
  skills: ["车头外摆", "尾摆", "前进+倒车角度累加"],
  principle: [
    "前进左打 与 倒车右打，车身都是逆时针转，所以每一次换挡，掉头角度都在累加。",
    "前进时决定能不能继续往前走的是前外角（半径最大）；倒车时要看车尾的两个角。",
    "每一段都要在碰墙前停下，并在停车状态下把方向打到另一边的满舵，这样下一段一开始就是最小半径。",
  ],
  tips: [
    "起步时尽量贴右侧墙，给车头留出更大的空间。",
    "前进左打满：看预测扫掠区的外圈什么时候碰到对面墙，提前停下。",
    "停车后把方向打到右满，倒车：同样观察车尾的预测区域。",
    "重复以上过程，直到车头朝向反方向。",
  ],
  params: [{ key: "width", label: "路宽", min: 5.6, max: 11, step: 0.1, default: 7.2, unit: "m" }],
  par: (v, params) => {
    const r = minRadius(v);
    const oneGo = 2 * Math.hypot(r + v.width / 2, v.wheelbase + v.frontOverhang) + 0.4;
    return params.width >= oneGo ? 1 : 3;
  },
  build(v, params) {
    const w = params.width;
    return {
      start: poseFromRearRight(v, -2, 0.4),
      obstacles: [wallBox(-40, -1.2, 40, 0), wallBox(-40, w, 40, w + 1.2)],
      markings: [{ points: [{ x: -40, y: w / 2 }, { x: 40, y: w / 2 }], dashed: true, color: "rgba(255,255,255,0.6)", width: 0.1 }],
      hint: [
        { x: 6, y: w * 0.72 },
        { x: 1, y: w * 0.72 },
      ],
      view: { x: 1.5, y: w / 2, span: Math.max(18, w * 2.2) },
    };
  },
  evaluate(_v, pose) {
    const err = headingError(pose.theta, Math.PI);
    return [{ label: "车头朝向反方向（误差 ≤ 8°）", ok: err <= 8, value: `${fmt(err, 1)}°` }];
  },
};

// ---------------------------------------------------------------------------

function shiftPar(v: VehicleSpec, params: Record<string, number>) {
  const r = minRadius(v);
  const room = Math.max(0.2, params.gap * 2 - 0.3);
  const theta = Math.asin(Math.min(1, room / (2 * r)));
  const perCycle = 4 * r * (1 - Math.cos(theta));
  const need = Math.max(0, params.offset - 0.3);
  return Math.max(2, Math.ceil(need / perCycle) * 4);
}

const narrowShift: ScenarioDef = {
  id: "shift",
  title: "窄位平移靠边",
  summary: "车停在前后两车之间，但离路沿太远，左边是窄巷的墙。在原地往复移动，把车平移到路沿边。",
  skills: ["横移 = 角度 × 距离", "往复平移", "起步方向决定横移方向"],
  principle: [
    "后轴不能侧移，想横移，只能先让车身产生角度，再前进或倒车。",
    "前进右打 → 前进左打：车身角度回到 0，车向右移了 2R(1−cosθ)，同时向前走了 2R·sinθ。",
    "倒车右打 → 倒车左打：车身角度同样回到 0，向右再移 2R(1−cosθ)，同时把前进的距离退回来。",
    "所以一个来回（4 段）净横移 4R(1−cosθ)，纵向位移为 0。可用空间越大，θ 越大，每个来回移得越多。",
  ],
  tips: [
    "口诀：起步往哪边打方向，车就往哪边移。前进和倒车都一样。",
    "先倒到后车附近，留出最大的前进空间。",
    "每一段都在停车状态下把方向打满，再起步。",
    "开始先用小角度试，体会每段横移的量。",
  ],
  params: [
    { key: "offset", label: "离路沿距离", min: 0.6, max: 1.6, step: 0.1, default: 0.9, unit: "m" },
    { key: "gap", label: "前后各留空", min: 0.5, max: 1.6, step: 0.1, default: 1.0, unit: "m" },
  ],
  par: shiftPar,
  build(v, params) {
    const len = vehicleLength(v);
    const rightY = CURB_GAP + params.offset;
    const leftY = rightY + v.width;
    const alley = leftY + 0.7;
    const parkedY = CURB_GAP + PARKED_W / 2;
    return {
      start: poseFromRearRight(v, 0, rightY),
      obstacles: [
        wallBox(-30, -1.2, 40, 0, "curb"),
        wallBox(-30, alley, 40, alley + 1.2),
        parkedCar(-params.gap - PARKED_LEN / 2, parkedY, 0, 0),
        parkedCar(len + params.gap + PARKED_LEN / 2, parkedY, 0, 3),
      ],
      markings: [],
      target: bodyPolygon(v, poseFromRearRight(v, 0, CURB_GAP)),
      view: { x: len / 2, y: alley / 2, span: 16 },
    };
  },
  evaluate(v, pose) {
    const b = bounds(bodyPolygon(v, pose));
    const err = headingError(pose.theta, 0);
    return [
      { label: "距路沿 ≤ 0.30 m", ok: b.minY <= 0.3, value: `${fmt(b.minY)} m` },
      { label: "车身角度 ≤ 2°", ok: err <= 2, value: `${fmt(err, 1)}°` },
    ];
  },
};

// ---------------------------------------------------------------------------

const rightAngleTurn: ScenarioDef = {
  id: "corner",
  title: "直角窄弯",
  summary: "通过一个狭窄的直角左弯，内侧是墙角，外侧是墙。",
  skills: ["内轮差", "车头外摆", "转弯时机"],
  principle: [
    "转弯时后内轮的半径比前内轮小，这个差值就是“内轮差”。后轮会切到墙角的内侧，所以不能一看到弯就打方向。",
    "前外角的半径最大，转得太晚，车头就会撞上外侧墙。",
    "能不能过，要看扫掠圆环：内径要绕过墙角，外径不能超过外墙。观察预测扫掠区，在内径刚好绕开墙角的时候打方向。",
  ],
  tips: [
    "沿着弯道外侧行驶，可以给内轮差留出余量。",
    "在前轮越过墙角延长线之后再打方向，开启“预测扫掠区”观察是否会碰到。",
    "如果一次过不去，可以倒车修正，再继续前进。",
  ],
  params: [{ key: "width", label: "通道宽度", min: 2.6, max: 5, step: 0.1, default: 3.2, unit: "m" }],
  par: () => 1,
  build(v, params) {
    const w = params.width;
    return {
      start: { x: -14, y: w - 0.35 - v.width / 2, theta: 0 },
      obstacles: [wallBox(-40, -1.2, w + 1.2, 0), wallBox(w, 0, w + 1.2, 40), wallBox(-40, w, 0, 40)],
      markings: [],
      hint: [
        { x: w / 2, y: w + 3 },
        { x: w / 2, y: w + 8 },
      ],
      view: { x: -3, y: w + 1, span: 22 },
    };
  },
  evaluate(v, pose, _world, params) {
    const b = bounds(bodyPolygon(v, pose));
    const err = headingError(pose.theta, Math.PI / 2);
    const passed = b.minY >= params.width + 2;
    return [
      { label: "整车驶入竖向通道", ok: passed, value: passed ? "是" : "否" },
      { label: "车头朝上（误差 ≤ 10°）", ok: err <= 10, value: `${fmt(err, 1)}°` },
    ];
  },
};

export const scenarios: ScenarioDef[] = [narrowShift, parallelParking, narrowUTurn, rightAngleTurn];

export function defaultParams(s: ScenarioDef): Record<string, number> {
  return Object.fromEntries(s.params.map((p) => [p.key, p.default]));
}

// ---------------------------------------------------------------------------
// Lab layouts

export interface LabLayout {
  id: string;
  title: string;
  build: (v: VehicleSpec) => World;
}

export const labLayouts: LabLayout[] = [
  {
    id: "open",
    title: "空场地",
    build: () => ({ start: { x: 0, y: 0, theta: 0 }, obstacles: [], markings: [], view: { x: 1.5, y: 0, span: 20 } }),
  },
  {
    id: "lane",
    title: "窄路（两侧墙）",
    build: () => {
      const w = 4.2;
      return {
        start: { x: -6, y: w / 2 - 0.2, theta: 0 },
        obstacles: [wallBox(-40, -1.2, 40, 0), wallBox(-40, w, 40, w + 1.2)],
        markings: [],
        view: { x: 0, y: w / 2, span: 20 },
      };
    },
  },
  {
    id: "corner",
    title: "直角窄弯",
    build: (v) => rightAngleTurn.build(v, { width: 3.4 }),
  },
  {
    id: "parking",
    title: "路边车位",
    build: (v) => parallelParking.build(v, { extra: 1.8 }),
  },
];
