import { normalizeAngle, type Polygon } from "./geometry.ts";
import {
  advance,
  bodyPolygon,
  curvature,
  maxSteer,
  minRadius,
  turnMetrics,
  vehicleLength,
  type Pose,
  type VehicleSpec,
} from "./kinematics.ts";
import { planReverseS, type ScriptStep } from "./maneuvers.ts";
import { arcLength, freeTravel, searchScript, simulateScript } from "./planner.ts";
import type { Layers } from "./renderer.ts";
import { parkedCar, scenarios, wallBox, type GoalCheck, type Obstacle, type World } from "./scenarios.ts";

export interface LessonContext {
  moves: number;
  collisions: number;
  start: Pose;
}

export interface LessonDemo {
  label: string;
  /** true for a deliberate "wrong way" demonstration that ends in contact */
  wrong?: boolean;
  plan: (v: VehicleSpec, world: World) => ScriptStep[] | null;
}

export interface LessonFormula {
  expr: string;
  note: string;
  value?: (v: VehicleSpec) => string;
}

export interface Lesson {
  id: string;
  title: string;
  body: string[];
  formulas: LessonFormula[];
  observe: string[];
  exercise: string;
  layers: Partial<Layers>;
  build: (v: VehicleSpec) => World;
  demos: LessonDemo[];
  evaluate: (v: VehicleSpec, pose: Pose, world: World, ctx: LessonContext) => GoalCheck[];
}

// --------------------------------------------------------------- helpers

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

function headingError(theta: number, target: number) {
  return Math.abs((normalizeAngle(theta - target) * 180) / Math.PI);
}

function m(n: number) {
  return `${n.toFixed(2)} m`;
}

function lock(v: VehicleSpec) {
  return maxSteer(v);
}

function lockMetrics(v: VehicleSpec) {
  return turnMetrics(v, maxSteer(v));
}

function step(steer: number, distance: number, label: string): ScriptStep {
  return { steer, distance, label };
}

function scenario(id: string) {
  const s = scenarios.find((item) => item.id === id);
  if (!s) throw new Error(`missing scenario ${id}`);
  return s;
}

function movesCheck(ctx: LessonContext, max: number, label: string): GoalCheck {
  return { label, ok: ctx.moves >= 1 && ctx.moves <= max, value: `${ctx.moves} 段` };
}

/** Required road width for a one-go U-turn starting `gap` from the right-hand wall. */
function oneGoWidth(v: VehicleSpec, gap: number) {
  const lm = lockMetrics(v);
  return gap + v.width / 2 + lm.radius + lm.sweptOuter;
}

/** Minimum parallel slot length for a two-arc reverse manoeuvre. */
export function minParallelSlot(v: VehicleSpec) {
  const lm = lockMetrics(v);
  return v.rearOverhang + Math.sqrt(lm.sweptOuter ** 2 - (lm.radius - v.width / 2) ** 2);
}

function parallelExtra(v: VehicleSpec) {
  return Math.max(0.8, Math.ceil((minParallelSlot(v) - vehicleLength(v) + 0.2) * 10) / 10);
}

const CORNER_WIDTH = 4.0;
const AISLE = 6.5;
const SLOT_W = 2.6;
const SLOT_DEPTH = 5.4;

// --------------------------------------------------------------- lesson worlds

function cornerWorld(v: VehicleSpec): World {
  const w = CORNER_WIDTH;
  return {
    start: { x: -12, y: 0.35 + v.width / 2, theta: 0 },
    obstacles: [wallBox(-40, -1.2, w + 1.2, 0), wallBox(w, 0, w + 1.2, 40), wallBox(-40, w, 0, 40)],
    markings: [],
    hint: [
      { x: w / 2, y: w + 3 },
      { x: w / 2, y: w + 8 },
    ],
    view: { x: -2.5, y: w, span: 20 },
  };
}

function swingWorld(v: VehicleSpec): World {
  const front = v.wheelbase + v.frontOverhang;
  const pillarX = front + 4.5;
  return {
    start: { x: 0, y: 0.04 + v.width / 2, theta: 0 },
    obstacles: [wallBox(-30, -1.2, 40, 0), wallBox(pillarX, 0, pillarX + 0.6, 0.6, "box")],
    markings: [{ points: [{ x: -30, y: 2.6 }, { x: 40, y: 2.6 }], dashed: true, color: "rgba(255,255,255,0.7)", width: 0.1 }],
    view: { x: 4, y: 2, span: 18 },
  };
}

function annulusWorld(v: VehicleSpec): World {
  const width = Math.ceil((oneGoWidth(v, 0.3) + 0.35) * 10) / 10;
  return {
    start: { x: 0, y: 0.3 + v.width / 2, theta: 0 },
    obstacles: [wallBox(-40, -1.2, 40, 0), wallBox(-40, width, 40, width + 1.2)],
    markings: [{ points: [{ x: -40, y: width / 2 }, { x: 40, y: width / 2 }], dashed: true, color: "rgba(255,255,255,0.6)", width: 0.1 }],
    view: { x: 1, y: width / 2, span: width * 1.7 },
  };
}

function perpendicularWorld(v: VehicleSpec): World {
  const R = minRadius(v);
  const obstacles: Obstacle[] = [
    wallBox(-40, AISLE, 40, AISLE + 1.2),
    wallBox(-40, -SLOT_DEPTH - 1.2, 40, -SLOT_DEPTH, "curb"),
  ];
  const carY = -0.3 - 4.7 / 2;
  [-2, -1, 1, 2].forEach((k, i) => obstacles.push(parkedCar(k * SLOT_W, carY, Math.PI / 2, i)));
  const markings = [-2.5, -1.5, -0.5, 0.5, 1.5, 2.5].map((k) => ({
    points: [
      { x: k * SLOT_W, y: 0 },
      { x: k * SLOT_W, y: -SLOT_DEPTH },
    ],
    color: "rgba(255,255,255,0.8)",
    width: 0.08,
  }));
  const target = bodyPolygon(v, { x: 0, y: -SLOT_DEPTH + 0.3 + v.rearOverhang, theta: Math.PI / 2 });
  return {
    start: { x: R + 1.5, y: AISLE / 2 + 0.3, theta: 0 },
    obstacles,
    markings,
    target,
    view: { x: 1.5, y: 0, span: 20 },
  };
}

function lateralWorld(v: VehicleSpec): World {
  const half = v.width / 2;
  const line = (y: number, color: string) => ({
    points: [
      { x: -5, y },
      { x: 40, y },
    ],
    dashed: true,
    color,
    width: 0.06,
  });
  return {
    start: { x: 0, y: 0, theta: 0 },
    obstacles: [],
    markings: [line(half, "rgba(255,255,255,0.7)"), line(-half, "rgba(255,255,255,0.7)"), line(1 + half, "rgba(30,150,80,0.8)"), line(1 - half, "rgba(30,150,80,0.8)")],
    view: { x: 6, y: 0.5, span: 18 },
  };
}

// --------------------------------------------------------------- lessons

export const lessons: Lesson[] = [
  {
    id: "icr",
    title: "后轮不侧滑与转向中心",
    body: [
      "低速时轮胎几乎不会侧滑：每个车轮都只能沿着它自己指向的方向滚动。后轮不能转向，所以后轴中心只能沿车身方向前后移动。",
      "四个车轮各自的“垂线”（垂直于轮子方向的直线）必须交于同一点，否则一定有某个轮子在侧滑。这个点就是瞬时转向中心 ICR，它一定在后轴的延长线上。",
      "整辆车绕 ICR 做刚体转动。前轮转角越大，ICR 越近，转弯半径越小：R = L / tanδ。方向盘回正时 ICR 在无穷远，车直行。",
    ],
    formulas: [
      { expr: "R = L / tanδ", note: "后轴中心的转弯半径", value: (v) => `满舵 R = ${m(minRadius(v))}` },
      { expr: "Δθ = s / R", note: "走 s 米，车身转过的角度（弧度）" },
    ],
    observe: ["紫色点就是 ICR，前轮的垂线（蓝色细线）都指向它", "半舵时 ICR 远、圆大；满舵时 ICR 近、圆小", "后轮轨迹（红线）永远是以 ICR 为圆心的圆弧"],
    exercise: "方向打满，绕 ICR 开一整圈回到起点。体会：方向不变时，车走的是一个完整的圆。",
    layers: { icr: true, predict: false, traces: false, wheelTracks: true, sweptHistory: false, nearest: false },
    build: () => ({ start: { x: 0, y: 0, theta: 0 }, obstacles: [], markings: [], view: { x: 0, y: 3.5, span: 20 } }),
    demos: [
      {
        label: "半舵 → 满舵",
        plan: (v) => [
          step(lock(v) / 2, arcLength(v, lock(v) / 2, Math.PI / 2), "左打半舵，前进转过 90°"),
          step(lock(v), arcLength(v, lock(v), Math.PI / 2), "左打满，再转过 90°（圆变小了）"),
          step(0, 0, "回正"),
        ],
      },
    ],
    evaluate: (_v, pose, _w, ctx) => {
      const turned = (Math.abs(pose.theta - ctx.start.theta) * 180) / Math.PI;
      const back = Math.hypot(pose.x - ctx.start.x, pose.y - ctx.start.y);
      return [
        { label: "累计转过 ≥ 350°", ok: turned >= 350, value: `${turned.toFixed(0)}°` },
        { label: "后轴回到起点 1 m 内", ok: back <= 1, value: m(back) },
      ];
    },
  },
  {
    id: "offtrack",
    title: "内轮差：后轮切内侧",
    body: [
      "前内轮和后内轮到 ICR 的距离不同：后内轮在后轴上，离 ICR 最近；前内轮离 ICR 远了一个轴距的斜边。",
      "所以转弯时后轮走的圆比前轮更小，会“抄近道”切到内侧。这两个半径的差值就是内轮差。",
      "一看到弯就打方向，前轮虽然绕过了墙角，后轮（以及车身内侧）却会刮上去。正确做法是：让前轮越过墙角之后再打方向，并沿弯道外侧行驶。",
    ],
    formulas: [
      { expr: "内轮差 = √((R−t/2)² + L²) − (R−t/2)", note: "t 为轮距，满舵时最大", value: (v) => `满舵 ${m(lockMetrics(v).innerWheelDiff)}` },
      { expr: "车身最内点半径 = R − W/2", note: "扫掠圆环的内径", value: (v) => m(lockMetrics(v).sweptInner) },
    ],
    observe: ["红色是后轮轨迹，蓝色是前轮轨迹，两条线之间的距离就是内轮差", "错误示范里，车身内侧在墙角处被挡住", "正确示范里，打方向时扫掠圆环的内圈刚好绕开墙角"],
    exercise: "通过 4 m 宽的直角左弯，不碰墙。打开“预测扫掠区”，找准打方向的时机。",
    layers: { icr: true, predict: true, traces: true, wheelTracks: true, sweptHistory: true, nearest: true },
    build: cornerWorld,
    demos: [
      {
        label: "错误示范：看到弯就打",
        wrong: true,
        plan: (v, world) => {
          const a = -v.wheelbase - 0.6 - world.start.x;
          return [step(0, a, "直行到前轮接近墙角"), step(lock(v), arcLength(v, lock(v), Math.PI / 2), "左打满"), step(lock(v), 4, "继续")];
        },
      },
      {
        label: "正确示范：前轮过角再打",
        plan: (v, world) =>
          searchScript(
            v,
            world.start,
            world.obstacles,
            ([a]) => [step(0, a, `直行 ${a.toFixed(1)} m，等前轮越过墙角`), step(lock(v), arcLength(v, lock(v), Math.PI / 2), "左打满，转过 90°"), step(0, 6, "回正，驶出")],
            [[4, 16, 0.1]],
            (p) => headingError(p.theta, Math.PI / 2) < 3 && bounds(bodyPolygon(v, p)).minY > CORNER_WIDTH + 1,
          ),
      },
    ],
    evaluate: (v, pose, world) => scenario("corner").evaluate(v, pose, world, { width: CORNER_WIDTH }),
  },
  {
    id: "swing",
    title: "车尾外摆：贴墙起步",
    body: [
      "车身上离 ICR 最远的点是前外角，它划出的圆最大，这就是车头外摆。后外角到 ICR 的距离也比车身外侧略大，转弯时车尾会向外甩一点，这就是车尾外摆（尾摆）。",
      "尾摆只有十几厘米，平时感觉不到，但车身右侧贴着墙或柱子、向左打满起步时，车尾右后角会先向右移，刮到墙。",
      "尾摆 ≈ B² / (2(R+W/2))，半径越大，尾摆越小。所以贴墙起步时先小角度打方向，等车尾离开墙再加大方向。",
    ],
    formulas: [
      { expr: "尾摆 = √((R+W/2)² + B²) − (R+W/2)", note: "B 为后悬", value: (v) => `满舵 ${m(lockMetrics(v).tailSwing)}` },
      { expr: "外摆 = √((R+W/2)² + (L+F)²) − (R+W/2)", note: "F 为前悬", value: (v) => `满舵 ${m(lockMetrics(v).frontSwing)}` },
    ],
    observe: ["橙色虚线是车尾外侧角的预测轨迹，起步时它会先向墙一侧弯", "车身右侧离墙只有 4 cm，左打满起步一定会刮墙", "小角度起步时，尾摆小于 4 cm"],
    exercise: "车右侧离墙 4 cm，前方有柱子。不碰墙、不碰柱子，驶离墙边进入左侧车道并摆正。",
    layers: { icr: true, predict: true, traces: true, wheelTracks: false, sweptHistory: true, nearest: true },
    build: swingWorld,
    demos: [
      {
        label: "错误示范：左打满起步",
        wrong: true,
        plan: (v) => [step(lock(v), 2.5, "左打满，前进")],
      },
      {
        label: "正确示范：先小角度",
        plan: (v, world) => {
          const kl = curvature(v, lock(v));
          return searchScript(
            v,
            world.start,
            world.obstacles,
            ([f, d1, d2]) => {
              const s1 = lock(v) * f;
              const d3 = (curvature(v, s1) * d1 + kl * d2) / kl;
              return [
                step(s1, d1, `小角度左打（${Math.round(f * 100)}% 舵），前进 ${d1.toFixed(1)} m`),
                step(lock(v), d2, "车尾离墙后，左打满"),
                step(-lock(v), d3, "右打满，摆正车身"),
                step(0, 6, "回正，直行驶离"),
              ];
            },
            [
              [0.15, 0.6, 0.15],
              [0.5, 3, 0.5],
              [0.5, 4, 0.25],
            ],
            (p) => headingError(p.theta, 0) < 3 && bounds(bodyPolygon(v, p)).minY > 1.0,
            1200,
          );
        },
      },
    ],
    evaluate: (v, pose, world) => {
      const b = bounds(bodyPolygon(v, pose));
      const pillar = world.obstacles.find((o) => o.kind === "box");
      const pillarEnd = pillar ? bounds(pillar.poly).maxX : 0;
      const err = headingError(pose.theta, 0);
      return [
        { label: "车身离开墙边 ≥ 1 m", ok: b.minY >= 1, value: m(b.minY) },
        { label: "车尾越过柱子", ok: b.minX > pillarEnd, value: b.minX > pillarEnd ? "是" : "否" },
        { label: "车身摆正 ≤ 5°", ok: err <= 5, value: `${err.toFixed(1)}°` },
      ];
    },
  },
  {
    id: "annulus",
    title: "扫掠圆环：能不能过",
    body: [
      "方向不变时，车身上每个点都绕 ICR 画圆。所有这些圆叠在一起，就是车扫过的区域：一个圆环。",
      "圆环的内径是车身内侧离 ICR 最近的点（R − W/2），外径是前外角（最远点）。判断能不能通过，要看的是这个圆环，而不是车身本身。",
      "一把掉头所需的路宽 = 起步离墙距离 + (R + W/2) + 外径。本课的路宽刚好够：只要贴边起步、立刻打满，就能一把掉头。",
    ],
    formulas: [
      { expr: "外径 R外 = √((R+W/2)² + (L+F)²)", note: "前外角半径", value: (v) => m(lockMetrics(v).sweptOuter) },
      { expr: "圆环宽 = R外 − (R − W/2)", note: "转弯时车占用的宽度", value: (v) => m(lockMetrics(v).sweptWidth) },
      { expr: "一把掉头路宽 ≈ 间隙 + R + W/2 + R外", note: "本课间隙 0.3 m", value: (v) => m(oneGoWidth(v, 0.3)) },
    ],
    observe: ["紫色虚线圆是扫掠圆环的内外边界", "车头外角划出的轨迹贴近对面墙，那就是外径", "车身扫过的紫色区域正好是半个圆环"],
    exercise: "只用一次前进完成 180° 掉头，不碰墙。",
    layers: { icr: true, predict: true, traces: true, wheelTracks: false, sweptHistory: true, nearest: true },
    build: annulusWorld,
    demos: [
      {
        label: "贴边起步，左打满",
        plan: (v) => [step(lock(v), arcLength(v, lock(v), Math.PI), "左打满，一把转过 180°"), step(0, 0, "回正")],
      },
    ],
    evaluate: (_v, pose, _w, ctx) => {
      const err = headingError(pose.theta, Math.PI);
      return [{ label: "车头朝向反方向（≤ 8°）", ok: err <= 8, value: `${err.toFixed(1)}°` }, movesCheck(ctx, 1, "只用 1 段前进")];
    },
  },
  {
    id: "reverse",
    title: "前进 vs 倒车：为什么倒车入库",
    body: [
      "转弯时，后轴是走最小圆的那一端，车头是走大圆、向外扫的那一端。",
      "车头先进车位时，要先进去的车头走的是大圆，前外角会扫到旁边的车，而且后轮还会切内侧。",
      "倒车入库时，先进入车位的是后轴，它走的是最小的圆，可以几乎贴着车位角转进去；向外扫的车头留在宽敞的通道里。所以同样的通道宽度，倒车可以进更窄的车位。",
    ],
    formulas: [
      { expr: "后轴半径 R", note: "最小，适合当“领头”的一端", value: (v) => m(minRadius(v)) },
      { expr: "前外角半径 R外", note: "最大，应该放在空间大的一侧", value: (v) => m(lockMetrics(v).sweptOuter) },
    ],
    observe: ["错误示范：车头先进，前外角扫到旁边的车", "正确示范：后轴绕着车位角转进去，车头在通道里扫过", "比较两次的扫掠区域位置"],
    exercise: "倒车进入中间的空车位，停正（车身完全在车位内，角度 ≤ 3°）。",
    layers: { icr: true, predict: true, traces: true, wheelTracks: false, sweptHistory: true, nearest: true },
    build: perpendicularWorld,
    demos: [
      {
        label: "错误示范：车头先进",
        wrong: true,
        plan: (v, world) => {
          const R = minRadius(v);
          return [
            step(0, -(world.start.x + R), "倒车到车位左侧"),
            step(-lock(v), arcLength(v, lock(v), Math.PI / 2), "右打满，车头先进"),
            step(-lock(v), 2, "继续"),
          ];
        },
      },
      {
        label: "正确示范：倒车入库",
        plan: (v, world) => {
          const R = minRadius(v);
          const targetY = -SLOT_DEPTH + 0.35 + v.rearOverhang;
          const s = world.start;
          return searchScript(
            v,
            s,
            world.obstacles,
            ([deg1, c, dx]) => {
              const phi = (deg1 * Math.PI) / 180;
              const s1 = R + c * Math.cos(phi) - s.x + dx;
              const yAfter = s.y - R - c * Math.sin(phi);
              const steps: ScriptStep[] = [step(0, s1, s1 >= 0 ? "向前调整位置" : "直线倒车到起转点")];
              steps.push(step(-lock(v), -arcLength(v, lock(v), phi), "右打满倒车"));
              if (c > 0) steps.push(step(0, -c, "回正倒一段"));
              if (deg1 < 90) steps.push(step(-lock(v), -arcLength(v, lock(v), Math.PI / 2 - phi), "再右打满，车身摆正"));
              steps.push(step(0, -(yAfter - targetY), "回正，直线倒到底"));
              return steps;
            },
            [
              [60, 90, 5],
              [0, 1.5, 0.25],
              [-0.4, 0.4, 0.1],
            ],
            (p) => evaluatePerpendicular(v, p).every((c) => c.ok),
            1200,
          );
        },
      },
    ],
    evaluate: (v, pose) => evaluatePerpendicular(v, pose),
  },
  {
    id: "lateral",
    title: "横移 = 角度 × 距离",
    body: [
      "后轴中心不能侧移，它的速度方向永远等于车身方向。车身与道路夹角为 θ 时，每走 1 米，横向移动 sinθ 米。",
      "所以横向位移只有一个来源：先让车身产生角度，再前进或倒车。角度越大、走得越远，横移越多；想停止横移，就必须把角度消掉。",
      "这条规律对倒车同样成立：倒车时车头偏右，后轴就向左移。",
    ],
    formulas: [
      { expr: "横移速度 = v · sinθ", note: "θ 为车身相对道路的角度" },
      { expr: "横移 = ∫ sinθ ds", note: "≈ 角度（弧度）× 距离" },
      { expr: "θ = 10° 时，直行 3 m 横移", note: "3 × sin10°", value: () => m(3 * Math.sin(Math.PI / 18)) },
    ],
    observe: ["右侧面板“本段 横移 / 转角”：转角不为零时，横移才会增加", "中间直行那一段：角度不变，横移匀速增加", "最后反向打方向把角度消掉，横移停止"],
    exercise: "只用一次前进，车向左平移 1.0 m（±0.1 m，绿色虚线车道），车身角度回到 1.5° 以内。",
    layers: { icr: false, predict: true, traces: false, wheelTracks: true, sweptHistory: false, nearest: false },
    build: lateralWorld,
    demos: [
      {
        label: "小角度 + 直行 + 回角度",
        plan: (v) => {
          const s1 = lock(v) * 0.3;
          const theta = Math.PI / 18;
          const arc = arcLength(v, s1, theta);
          return [
            step(s1, arc, "左打 30% 舵，转出 10°"),
            step(0, 3, "回正直行 3 m（横移 ≈ 3 × sin10°）"),
            step(-s1, arc, "右打 30% 舵，把 10° 消掉"),
            step(0, 1, "回正"),
          ];
        },
      },
    ],
    evaluate: (_v, pose, _w, ctx) => {
      const s = ctx.start;
      const dx = pose.x - s.x;
      const dy = pose.y - s.y;
      const lateral = -dx * Math.sin(s.theta) + dy * Math.cos(s.theta);
      const err = headingError(pose.theta, s.theta);
      return [
        { label: "向左横移 1.0 ± 0.1 m", ok: Math.abs(lateral - 1) <= 0.1, value: m(lateral) },
        { label: "车身角度 ≤ 1.5°", ok: err <= 1.5, value: `${err.toFixed(1)}°` },
        movesCheck(ctx, 1, "只用 1 段前进"),
      ];
    },
  },
  {
    id: "shift",
    title: "平移技巧：S 弯与原地往复",
    body: [
      "S 弯平移（前方有空间）：先向一侧打满转 θ，再向另一侧打满转 θ，车身角度回到 0，横移 2R(1−cosθ)，同时前进 2R·sinθ。",
      "窄位往复平移（前后都没空间）：如果向障碍物一侧平移，优先用“倒车 S 弯 + 回正前进”（每轮横移 2R(1−cosθ)），因为倒车时车尾带路，后角距后轴仅 B，不容易蹭到路沿；远离障碍时可用 4 段往复（前进 S + 倒车 S），每轮横移 4R(1−cosθ)。",
      "口诀：起步时往哪边打方向，车就往哪边移，前进和倒车都一样。可用的纵向空间越大，每段的 θ 越大，平移越快。",
    ],
    formulas: [
      { expr: "S 弯：d = 2R(1−cosθ)，x = 2R·sinθ", note: "横移 0.5 m 需要的纵向距离", value: (v) => m(2 * Math.sqrt(minRadius(v) * 0.5)) },
      { expr: "倒车 S + 回正前进：每轮 2R(1−cosθ)", note: "车尾带路，贴近路沿时摆幅小" },
    ],
    observe: ["先向前开到前车附近，留出最大倒车空间", "倒车右打满 → 倒车左打满 → 回正直线前进，车整体向右平移", "车身角度在每轮结束时回到 0"],
    exercise: "（与“窄位平移靠边”场景相同）在前后两车之间往复移动，把车平移到路沿边。",
    layers: { icr: false, predict: true, traces: true, wheelTracks: true, sweptHistory: true, nearest: true },
    build: (v) => scenario("shift").build(v, { offset: 0.9, gap: 1.0 }),
    demos: [
      {
        label: "倒车 S 弯往复平移",
        plan: (v, world) => {
          const obs = world.obstacles;
          const fwd = freeTravel(v, world.start, 0, 3, obs);
          const s0 = Math.max(0, fwd - 0.12);
          const p1 = advance(world.start, 0, s0);
          const revRoom = Math.abs(freeTravel(v, p1, 0, -3, obs)) - 0.12;
          const need = -(0.9 + 0.25 - 0.2);
          let room = Math.max(0.3, revRoom);
          for (let i = 0; i < 10; i += 1) {
            const plan = planReverseS(v, need, room);
            const steps = [step(0, s0, "先开到前车附近，留出倒车空间"), ...plan.steps];
            if (!simulateScript(v, world.start, steps, obs).blocked) return steps;
            room *= 0.85;
          }
          return null;
        },
      },
    ],
    evaluate: (v, pose, world) => scenario("shift").evaluate(v, pose, world, { offset: 0.9, gap: 1.0 }),
  },
  {
    id: "kturn",
    title: "窄路多点掉头",
    body: [
      "路宽不够一把掉头时，就要前进、倒车交替。关键是：前进左打 与 倒车右打，车身都是逆时针转，所以每一段的转角都在累加。",
      "每一段都应该用满舵（转角最大、半径最小），并且在停车状态下就把方向打到下一段需要的方向，起步就是最小半径。",
      "前进时限制你的是车头前外角（外径），倒车时限制你的是车尾两个角。看预测扫掠区什么时候碰到墙，提前停下。",
    ],
    formulas: [
      { expr: "一把掉头需要路宽", note: "间隙 + R + W/2 + R外", value: (v) => m(oneGoWidth(v, 0.4)) },
      { expr: "每段转角 Δθ = s / R", note: "段长受路宽限制" },
    ],
    observe: ["前进段（蓝色预测区）的外圈接近对面墙时停车", "停车后先把方向打到另一边满舵，再倒车", "每一段车身都继续逆时针转"],
    exercise: "（与“窄路掉头”场景相同）路宽 7.2 m，用尽量少的段数完成掉头。",
    layers: { icr: false, predict: true, traces: true, wheelTracks: false, sweptHistory: true, nearest: true },
    build: (v) => scenario("uturn").build(v, { width: 7.2 }),
    demos: [
      {
        label: "满舵往复掉头",
        plan: (v, world) => {
          const obs = world.obstacles;
          const k = curvature(v, lock(v));
          const steps: ScriptStep[] = [];
          let pose = world.start;
          for (let i = 0; i < 10; i += 1) {
            const forward = i % 2 === 0;
            const remaining = Math.PI - pose.theta;
            if (remaining < 0.02) break;
            const steer = forward ? lock(v) : -lock(v);
            const maxLen = remaining / k;
            const free = Math.abs(freeTravel(v, pose, steer, forward ? maxLen + 0.3 : -(maxLen + 0.3), obs));
            const len = Math.min(maxLen, Math.max(0, free - 0.15));
            if (len < 0.05) return null;
            const signed = forward ? len : -len;
            steps.push(step(steer, signed, forward ? `第 ${i + 1} 段：左打满前进` : `第 ${i + 1} 段：右打满倒车`));
            pose = advance(pose, curvature(v, steer), signed);
          }
          steps.push(step(0, 1, "回正，驶离"));
          return steps;
        },
      },
    ],
    evaluate: (v, pose, world) => scenario("uturn").evaluate(v, pose, world, { width: 7.2 }),
  },
  {
    id: "parallel",
    title: "侧方停车的几何",
    body: [
      "最后一段倒车（方向打向路中）时，车绕着路中一侧的 ICR 转进车位。危险点是本车前外角和前车左后角：前外角划的是最大的圆（外径）。",
      "前车左后角到 ICR 的距离必须大于外径，由此可推出一把倒进去所需的最小车位长度：L_min = B + √(R外² − (R − W/2)²)。",
      "车位比 L_min 短时，就需要多次前后修正（每次修正同样用“横移 = 角度 × 距离”）。本课车位长度 = L_min + 0.2 m。",
    ],
    formulas: [
      { expr: "L_min = B + √(R外² − (R − W/2)²)", note: "两段圆弧一次倒入的最小车位", value: (v) => m(minParallelSlot(v)) },
      { expr: "车位余量 = L_min − 车长", note: "", value: (v) => m(minParallelSlot(v) - vehicleLength(v)) },
    ],
    observe: ["第一段右打满倒车，车身转出约 40°", "车身角度够了以后回正倒一段", "后轮接近路沿时左打满，前外角从前车左后角旁边扫过"],
    exercise: "倒车停进路边车位：车身完全进入车位、距路沿 ≤ 0.35 m、角度 ≤ 3°。",
    layers: { icr: true, predict: true, traces: true, wheelTracks: true, sweptHistory: true, nearest: true },
    build: (v) => scenario("parallel").build(v, { extra: parallelExtra(v) }),
    demos: [
      {
        label: "两段圆弧倒入",
        plan: (v, world) => {
          const R = minRadius(v);
          const d = lock(v);
          const params = { extra: parallelExtra(v) };
          const sc = scenario("parallel");
          return searchScript(
            v,
            world.start,
            world.obstacles,
            ([a, phi, b, f]) => {
              const steps = [
                step(0, -a, "直线倒车到起转点"),
                step(-d, -R * phi, `右打满倒车，车身转出 ${Math.round((phi * 180) / Math.PI)}°`),
                step(0, -b, "回正，直线倒车"),
                step(d, -R * phi, "左打满倒车，车身摆正"),
              ];
              if (f > 0) steps.push(step(0, f, "回正，向前调整"));
              return steps;
            },
            [
              [0, 3, 0.2],
              [0.5, 0.95, 0.03],
              [0, 1.6, 0.2],
              [0, 0.4, 0.4],
            ],
            (p) => sc.evaluate(v, p, world, params).every((c) => c.ok),
            2000,
          );
        },
      },
    ],
    evaluate: (v, pose, world) => scenario("parallel").evaluate(v, pose, world, { extra: parallelExtra(v) }),
  },
];

function evaluatePerpendicular(v: VehicleSpec, pose: Pose): GoalCheck[] {
  const b = bounds(bodyPolygon(v, pose));
  const inside = b.minX >= -SLOT_W / 2 && b.maxX <= SLOT_W / 2 && b.maxY <= 0.1 && b.minY >= -SLOT_DEPTH;
  const err = headingError(pose.theta, Math.PI / 2);
  return [
    { label: "车身完全进入车位", ok: inside, value: inside ? "是" : "否" },
    { label: "车头朝外，角度 ≤ 3°", ok: err <= 3, value: `${err.toFixed(1)}°` },
  ];
}
