import { normalizeAngle, rectPolygon, type Polygon, type Vec } from "./geometry.ts";
import { advance, bodyPolygon, curvature, maxSteer, minRadius, vehicleLength, type Pose, type VehicleSpec } from "./kinematics.ts";
import { planReverseS, type ScriptStep } from "./maneuvers.ts";
import { arcLength, freeTravel, searchScript, simulateScript } from "./planner.ts";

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
  reference?: (v: VehicleSpec, world: World, params: Record<string, number>) => ScriptStep[] | null;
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
  reference(v, world, params) {
    const R = minRadius(v);
    const d = maxSteer(v);
    return searchScript(
      v,
      world.start,
      world.obstacles,
      ([a, phi, b, f]) => {
        const steps: ScriptStep[] = [
          { steer: 0, distance: -a, label: "直线倒车到起转点" },
          { steer: -d, distance: -R * phi, label: `右打满倒车，转出 ${Math.round((phi * 180) / Math.PI)}°` },
          { steer: 0, distance: -b, label: "回正，直线倒车" },
          { steer: d, distance: -R * phi, label: "左打满倒车，车身摆正" },
        ];
        if (f > 0) steps.push({ steer: 0, distance: f, label: "回正，向前微调" });
        return steps;
      },
      [
        [0.2, 2.0, 0.1],
        [0.5, 0.9, 0.02],
        [0, 1.5, 0.15],
        [0, 0.4, 0.4],
      ],
      (p) => parallelParking.evaluate(v, p, world, params).every((c) => c.ok),
      1500,
    );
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
  reference(v, world) {
    const d = maxSteer(v);
    const k = curvature(v, d);
    const steps: ScriptStep[] = [];
    let pose = world.start;
    for (let i = 0; i < 12; i += 1) {
      const forward = i % 2 === 0;
      const remaining = Math.PI - pose.theta;
      if (remaining < 0.02) break;
      const steer = forward ? d : -d;
      const maxLen = remaining / k;
      const free = Math.abs(freeTravel(v, pose, steer, forward ? maxLen + 0.3 : -(maxLen + 0.3), world.obstacles));
      const len = Math.min(maxLen, Math.max(0, free - 0.15));
      if (len < 0.05) return null;
      const signed = forward ? len : -len;
      steps.push({ steer, distance: signed, label: forward ? `第 ${i + 1} 段：左打满前进` : `第 ${i + 1} 段：右打满倒车` });
      pose = advance(pose, curvature(v, steer), signed);
    }
    steps.push({ steer: 0, distance: 1, label: "回正，驶离" });
    return steps;
  },
};

// ---------------------------------------------------------------------------

function shiftPar(v: VehicleSpec, params: Record<string, number>) {
  const r = minRadius(v);
  const room = Math.max(0.2, params.gap * 2 - 0.3);
  const theta = Math.asin(Math.min(1, room / (2 * r)));
  const perCycle = 2 * r * (1 - Math.cos(theta));
  const need = Math.max(0, params.offset - 0.05);
  return Math.max(2, Math.ceil(need / perCycle) * 2 + 1);
}

const narrowShift: ScenarioDef = {
  id: "shift",
  title: "窄位平移靠边",
  summary: "车停在前后两车之间，但离路沿太远，左边是窄巷的墙。在原地往复移动，把车平移到路沿边。",
  skills: ["横移 = 角度 × 距离", "倒车 S 弯", "车尾带路靠近障碍"],
  principle: [
    "后轴不能侧移，想横移，只能先让车身产生角度，再前进或倒车。",
    "倒车右打 → 倒车左打：车身角度回到 0，车向右移了 2R(1−cosθ)，同时后退 2R·sinθ；再回正直线前进回到原来的纵向位置。一轮只换一次挡。",
    "为什么用倒车 S 弯靠近路沿？车身有角度时，离后轴越远的角侧向偏移越大：前角离后轴 L+F，后角只有 B。前进右打时右前角会先扒向路沿；倒车时由车尾带路，摆动小得多。",
    "反过来，远离障碍时可以用 4 段式往复（前进 S + 倒车 S），每轮横移 4R(1−cosθ)。",
  ],
  tips: [
    "口诀：起步往哪边打方向，车就往哪边移。前进和倒车都一样。",
    "先直线开到前车附近，留出最大的倒车空间。",
    "停车状态下右打满倒车，转出一点角度后左打满继续倒车，角度归零后回正前进。",
    "越靠近路沿，每轮的角度要越小，留意右后角的最近距离。",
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
  reference(v, world, params) {
    const obs = world.obstacles;
    const fwd = freeTravel(v, world.start, 0, 3, obs);
    const s0 = Math.max(0, fwd - 0.12);
    const p1 = advance(world.start, 0, s0);
    const revRoom = Math.abs(freeTravel(v, p1, 0, -3, obs)) - 0.12;
    const need = -(params.offset + CURB_GAP - 0.2);
    let room = Math.max(0.25, revRoom);
    for (let i = 0; i < 12; i += 1) {
      const plan = planReverseS(v, need, room);
      const steps: ScriptStep[] = [{ steer: 0, distance: s0, label: "先开到前车附近，留出倒车空间" }, ...plan.steps];
      if (!simulateScript(v, world.start, steps, obs).blocked) return steps;
      room *= 0.85;
    }
    return null;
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
  params: [{ key: "width", label: "通道宽度", min: 4.0, max: 6, step: 0.1, default: 4.2, unit: "m" }],
  par: () => 1,
  build(v, params) {
    const w = params.width;
    return {
      start: { x: -14, y: w / 2, theta: 0 },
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
  reference(v, world, params) {
    const d = maxSteer(v);
    const R = minRadius(v);
    const needRight = Math.max(0, world.start.y - (0.35 + v.width / 2));
    // Gentle S-curve keeps front-right corner from dipping into the lower wall
    const gentle = d * 0.15;
    const Rg = v.wheelbase / Math.tan(gentle);
    const prefix: ScriptStep[] = [];
    if (needRight > 0.05) {
      const theta = Math.acos(Math.max(-1, 1 - needRight / (2 * Rg)));
      const arc = Rg * theta;
      prefix.push({ steer: -gentle, distance: arc, label: "轻打右方向，贴近弯道外侧" });
      prefix.push({ steer: gentle, distance: arc, label: "轻打左方向回正车身" });
    }
    const afterS = prefix.length ? simulateScript(v, world.start, prefix, world.obstacles) : { pose: world.start, blocked: false };
    if (afterS.blocked) return null;
    const turn = searchScript(
      v,
      afterS.pose,
      world.obstacles,
      ([a]) => [
        { steer: 0, distance: a, label: `沿外侧直行 ${a.toFixed(1)} m` },
        { steer: d, distance: arcLength(v, d, Math.PI / 2), label: "左打满，转过 90°" },
        { steer: 0, distance: 6, label: "回正，驶入竖向通道" },
      ],
      [[0, 14, 0.15]],
      (p) => rightAngleTurn.evaluate(v, p, world, params).every((c) => c.ok),
      1000,
    );
    if (turn) return [...prefix, ...turn];
    return searchScript(
      v,
      afterS.pose,
      world.obstacles,
      ([a, phi1, rb]) => [
        { steer: 0, distance: a, label: "直行接近弯角" },
        { steer: d, distance: R * phi1, label: "左打满前进" },
        { steer: -d, distance: -rb, label: "右打满倒车留出余量" },
        { steer: d, distance: R * (Math.PI / 2 - phi1 + rb / R), label: "左打满完成转弯" },
        { steer: 0, distance: 6, label: "回正驶出" },
      ],
      [
        [1, 12, 0.3],
        [0.4, 1.2, 0.12],
        [0.4, 2.4, 0.3],
      ],
      (p) => rightAngleTurn.evaluate(v, p, world, params).every((c) => c.ok),
      1500,
    );
  },
};

// ---------------------------------------------------------------------------

const BAY_W = 2.6;
const BAY_DEPTH = 5.4;

const reverseBay: ScenarioDef = {
  id: "reverseBay",
  title: "倒车入库",
  summary: "在狭窄通道里倒车进入两侧有车的垂直车位，停正且车头朝外。",
  skills: ["后轴走内圈", "车头通道外摆", "倒车入库"],
  principle: [
    "倒车时后轴是走最小圆的一端，可以贴着车位角绕进去；半径最大的车头前外角留在宽敞的通道里扫过。",
    "通道越窄，起转点越要精准：太早会刮右侧车角（内轮差），太晚车头外角会碰到对面墙。",
    "如果一把进不去，可以在车身斜着进库一半时回正倒一段，或者向前向右拉一把修正。",
  ],
  tips: [
    "起步时尽量贴近通道上方（远离车位一侧），给车头外摆留足空间。",
    "观察后内轮的预测轨迹，刚好绕过右侧车头角时右打满倒车。",
    "车身快垂直于通道时回正，直线倒到底。",
  ],
  params: [{ key: "aisle", label: "通道宽度", min: 5.5, max: 7.5, step: 0.1, default: 6.2, unit: "m" }],
  par: (_v, params) => (params.aisle >= 6.0 ? 1 : 3),
  build(v, params) {
    const aisle = params.aisle;
    const R = minRadius(v);
    const obstacles: Obstacle[] = [
      wallBox(-40, aisle, 40, aisle + 1.2),
      wallBox(-40, -BAY_DEPTH - 1.2, 40, -BAY_DEPTH, "curb"),
    ];
    const carY = -0.3 - PARKED_LEN / 2;
    [-2, -1, 1, 2].forEach((k, i) => obstacles.push(parkedCar(k * BAY_W, carY, Math.PI / 2, i)));
    const markings = [-2.5, -1.5, -0.5, 0.5, 1.5, 2.5].map((k) => ({
      points: [
        { x: k * BAY_W, y: 0 },
        { x: k * BAY_W, y: -BAY_DEPTH },
      ],
      color: "rgba(255,255,255,0.8)",
      width: 0.08,
    }));
    const target = bodyPolygon(v, { x: 0, y: -BAY_DEPTH + 0.35 + v.rearOverhang, theta: Math.PI / 2 });
    return {
      start: { x: R + 1.5, y: aisle / 2 + 0.3, theta: 0 },
      obstacles,
      markings,
      target,
      view: { x: 1.5, y: 0, span: 20 },
    };
  },
  evaluate(v, pose) {
    const b = bounds(bodyPolygon(v, pose));
    const inside = b.minX >= -BAY_W / 2 && b.maxX <= BAY_W / 2 && b.maxY <= 0.1 && b.minY >= -BAY_DEPTH;
    const err = headingError(pose.theta, Math.PI / 2);
    return [
      { label: "车身完全进入车位", ok: inside, value: inside ? "是" : "否" },
      { label: "车头朝外，角度 ≤ 3°", ok: err <= 3, value: `${fmt(err, 1)}°` },
    ];
  },
  reference(v, world) {
    const R = minRadius(v);
    const d = maxSteer(v);
    const targetY = -BAY_DEPTH + 0.35 + v.rearOverhang;
    const s = world.start;
    return searchScript(
      v,
      s,
      world.obstacles,
      ([deg1, c, dx]) => {
        const phi = (deg1 * Math.PI) / 180;
        const s1 = R + c * Math.cos(phi) - s.x + dx;
        const yAfter = s.y - R - c * Math.sin(phi);
        const steps: ScriptStep[] = [{ steer: 0, distance: s1, label: s1 >= 0 ? "向前调整起转点" : "直线倒车到起转点" }];
        steps.push({ steer: -d, distance: -arcLength(v, d, phi), label: "右打满倒车" });
        if (c > 0) steps.push({ steer: 0, distance: -c, label: "回正倒一段" });
        if (deg1 < 90) steps.push({ steer: -d, distance: -arcLength(v, d, Math.PI / 2 - phi), label: "继续右打满摆正车身" });
        steps.push({ steer: 0, distance: -(yAfter - targetY), label: "回正，直线倒到底" });
        return steps;
      },
      [
        [60, 90, 5],
        [0, 1.5, 0.25],
        [-0.5, 0.5, 0.1],
      ],
      (p) => reverseBay.evaluate(v, p, world, {}).every((c) => c.ok),
      1500,
    );
  },
};

// ---------------------------------------------------------------------------

const exitBay: ScenarioDef = {
  id: "exitBay",
  title: "狭窄车位出库",
  summary: "从两侧停满车的垂直车位中开出，右转进入狭窄通道，避免刮到旁车或对面墙。",
  skills: ["内轮差", "车头外摆", "出库时机"],
  principle: [
    "刚起步就右打方向，后内轮会走更小的圆，直接切到右侧停放车辆的左前角；同时车尾左后角还会轻微向左外摆。",
    "如果直行开得太远再打方向，前外角（左前角）半径最大，会刮到对面墙。",
    "观察预测扫掠区：等后轴接近车位线（内圈刚好绕开右侧车角）时再右打满。通道很窄时，可以中途倒一把再右转。",
  ],
  tips: [
    "先直行出库，不要急着打方向。",
    "看蓝色预测扫掠区的内侧边界，刚刚越过右侧旁车车角时右打满。",
    "如果对面墙太近，停住左打满倒一小段，再右打满驶出。",
  ],
  params: [{ key: "aisle", label: "通道宽度", min: 4.8, max: 7.0, step: 0.1, default: 5.8, unit: "m" }],
  par: (_v, params) => (params.aisle >= 5.8 ? 1 : 3),
  build(v, params) {
    const aisle = params.aisle;
    const obstacles: Obstacle[] = [
      wallBox(-40, aisle, 40, aisle + 1.2),
      wallBox(-40, -BAY_DEPTH - 1.2, 40, -BAY_DEPTH, "curb"),
    ];
    const carY = -0.3 - PARKED_LEN / 2;
    [-2, -1, 1, 2].forEach((k, i) => obstacles.push(parkedCar(k * BAY_W, carY, Math.PI / 2, i)));
    const markings = [-2.5, -1.5, -0.5, 0.5, 1.5, 2.5].map((k) => ({
      points: [
        { x: k * BAY_W, y: 0 },
        { x: k * BAY_W, y: -BAY_DEPTH },
      ],
      color: "rgba(255,255,255,0.8)",
      width: 0.08,
    }));
    return {
      start: { x: 0, y: -BAY_DEPTH + 0.35 + v.rearOverhang, theta: Math.PI / 2 },
      obstacles,
      markings,
      hint: [
        { x: 4.5, y: aisle / 2 },
        { x: 9, y: aisle / 2 },
      ],
      view: { x: 2.5, y: 0.5, span: 20 },
    };
  },
  evaluate(v, pose) {
    const b = bounds(bodyPolygon(v, pose));
    const err = headingError(pose.theta, 0);
    const out = b.minX >= BAY_W + 1.2 && b.minY >= 0;
    return [
      { label: "整车驶入右侧通道", ok: out, value: out ? "是" : "否" },
      { label: "车头朝右（误差 ≤ 10°）", ok: err <= 10, value: `${fmt(err, 1)}°` },
    ];
  },
  reference(v, world) {
    const d = maxSteer(v);
    const R = minRadius(v);
    const oneMove = searchScript(
      v,
      world.start,
      world.obstacles,
      ([a]) => [
        { steer: 0, distance: a, label: `直线开出 ${a.toFixed(1)} m` },
        { steer: -d, distance: arcLength(v, d, Math.PI / 2), label: "右打满，转过 90°" },
        { steer: 0, distance: 5, label: "回正，驶离通道" },
      ],
      [[1.5, 5.5, 0.1]],
      (p) => exitBay.evaluate(v, p, world, {}).every((c) => c.ok),
      800,
    );
    if (oneMove) return oneMove;
    return searchScript(
      v,
      world.start,
      world.obstacles,
      ([a, phi1, rb]) => [
        { steer: 0, distance: a, label: `直线开出 ${a.toFixed(1)} m` },
        { steer: -d, distance: R * phi1, label: "右打满前进" },
        { steer: d, distance: -rb, label: "左打满倒车让出车头空间" },
        { steer: -d, distance: R * (Math.PI / 2 - phi1 + rb / R), label: "右打满完成转弯" },
        { steer: 0, distance: 5, label: "回正，驶离通道" },
      ],
      [
        [1.8, 4.8, 0.25],
        [0.35, 1.15, 0.12],
        [0.4, 2.2, 0.3],
      ],
      (p) => exitBay.evaluate(v, p, world, {}).every((c) => c.ok),
      1500,
    );
  },
};

// ---------------------------------------------------------------------------

const narrowYield: ScenarioDef = {
  id: "yield",
  title: "窄路会车让行",
  summary: "窄路前方有对向车辆占道，提前做 S 弯贴边靠右通过，再驶离。",
  skills: ["S 弯平移", "横移 = 角度 × 距离", "贴边距离感"],
  principle: [
    "横移需要纵向距离：S 弯横移 d 时需要纵向距离 x = 2R·sinθ ≈ 2√(R·d)。",
    "等快到对向车跟前再打方向已经来不及横移到位，而且车身还斜着时有效占宽会变大。",
    "提前完成 S 弯，让车身在进入最窄处之前就回到 0° 并贴近路沿，通过时只需保持直线。",
  ],
  tips: [
    "越早开始 S 弯靠右，越从容。",
    "先右打转出一个小角度，向右横移到位前左打把车身拉直。",
    "进入会车段前保持车身平行于路沿，留意右侧最近距离。",
  ],
  params: [{ key: "width", label: "路宽", min: 4.5, max: 6.2, step: 0.1, default: 5.0, unit: "m" }],
  par: () => 1,
  build(v, params) {
    const w = params.width;
    const obsY = w - 0.25 - PARKED_W / 2;
    return {
      start: { x: -6, y: w - 0.55 - v.width / 2, theta: 0 },
      obstacles: [
        wallBox(-30, -1.2, 40, 0, "curb"),
        wallBox(-30, w, 40, w + 1.2, "curb"),
        parkedCar(10, obsY, Math.PI, 2),
      ],
      markings: [{ points: [{ x: -30, y: w / 2 }, { x: 40, y: w / 2 }], dashed: true, color: "rgba(255,255,255,0.65)", width: 0.08 }],
      hint: [
        { x: 14.5, y: 1.2 },
        { x: 19, y: 1.2 },
      ],
      view: { x: 5.5, y: w / 2, span: 26 },
    };
  },
  evaluate(v, pose) {
    const b = bounds(bodyPolygon(v, pose));
    const err = headingError(pose.theta, 0);
    const passed = b.minX >= 13;
    return [
      { label: "整车通过会车段", ok: passed, value: passed ? "是" : "否" },
      { label: "车身摆正（误差 ≤ 5°）", ok: err <= 5, value: `${fmt(err, 1)}°` },
    ];
  },
  reference(v, world) {
    const targetY = 0.4 + v.width / 2;
    const lateral = Math.max(0, world.start.y - targetY);
    const d = maxSteer(v);
    for (const ratio of [0.22, 0.28, 0.35, 0.45]) {
      const steer = d * ratio;
      const r = v.wheelbase / Math.tan(steer);
      if (lateral > 2 * r) continue;
      const theta = Math.acos(1 - lateral / (2 * r));
      const arc = r * theta;
      const steps: ScriptStep[] = [
        { steer: -steer, distance: arc, label: `右打 ${Math.round(ratio * 100)}% 舵，开始 S 弯靠边` },
        { steer: steer, distance: arc, label: `左打 ${Math.round(ratio * 100)}% 舵，拉直车身` },
        { steer: 0, distance: 16, label: "回正，贴右侧直线通过" },
      ];
      if (!simulateScript(v, world.start, steps, world.obstacles).blocked) return steps;
    }
    return null;
  },
};

export const scenarios: ScenarioDef[] = [narrowShift, parallelParking, narrowUTurn, rightAngleTurn, reverseBay, exitBay, narrowYield];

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
    build: (v) => rightAngleTurn.build(v, { width: 4.2 }),
  },
  {
    id: "parking",
    title: "路边车位",
    build: (v) => parallelParking.build(v, { extra: 1.8 }),
  },
];
