import type { ClosestPair, Polygon, Vec } from "./geometry.ts";
import {
  bodyPolygon,
  curvature,
  icr,
  sampleArc,
  toWorld,
  turnMetrics,
  wheels,
  type Pose,
  type VehicleSpec,
} from "./kinematics.ts";
import type { Obstacle, World } from "./scenarios.ts";

export interface Layers {
  grid: boolean;
  icr: boolean;
  predict: boolean;
  traces: boolean;
  sweptHistory: boolean;
  wheelTracks: boolean;
  nearest: boolean;
}

export interface ViewState {
  cx: number;
  cy: number;
  /** pixels per metre */
  scale: number;
}

export interface RenderInput {
  vehicle: VehicleSpec;
  pose: Pose;
  steer: number;
  world: World;
  history: Pose[];
  layers: Layers;
  predictDistance: number;
  nearest: ClosestPair | null;
  contact: boolean;
  goalReached: boolean;
  selectedObstacle: string | null;
  ghostPath: Pose[] | null;
  driveDir: number;
}

const COLORS = {
  ground: "#d9dee3",
  gridMinor: "rgba(40, 60, 80, 0.07)",
  gridMajor: "rgba(40, 60, 80, 0.16)",
  wall: "#5b6773",
  wallEdge: "#3b4550",
  curb: "#b9b2a6",
  curbEdge: "#8d867b",
  box: "#c98b4a",
  car: "#2f7de1",
  carDark: "#1b5bb0",
  forward: "rgba(47, 125, 225, 0.16)",
  forwardEdge: "rgba(47, 125, 225, 0.55)",
  reverse: "rgba(232, 128, 40, 0.16)",
  reverseEdge: "rgba(232, 128, 40, 0.6)",
  swept: "rgba(130, 80, 200, 0.14)",
  frontTrack: "rgba(30, 110, 220, 0.75)",
  rearTrack: "rgba(215, 50, 60, 0.75)",
  icr: "#7a3fd0",
};

export class VehicleRenderer {
  private ctx: CanvasRenderingContext2D;
  width = 0;
  height = 0;
  dpr = 1;

  constructor(private canvas: HTMLCanvasElement) {
    const ctx = canvas.getContext("2d");
    if (!ctx) throw new Error("canvas 2d unavailable");
    this.ctx = ctx;
  }

  resize(width: number, height: number) {
    this.dpr = Math.min(window.devicePixelRatio || 1, 2.5);
    this.width = width;
    this.height = height;
    this.canvas.width = Math.round(width * this.dpr);
    this.canvas.height = Math.round(height * this.dpr);
  }

  toScreen(view: ViewState, p: Vec): Vec {
    return { x: (p.x - view.cx) * view.scale + this.width / 2, y: this.height / 2 - (p.y - view.cy) * view.scale };
  }

  toWorldPoint(view: ViewState, sx: number, sy: number): Vec {
    return { x: (sx - this.width / 2) / view.scale + view.cx, y: (this.height / 2 - sy) / view.scale + view.cy };
  }

  private worldTransform(view: ViewState) {
    const k = this.dpr * view.scale;
    this.ctx.setTransform(k, 0, 0, -k, this.dpr * (this.width / 2 - view.cx * view.scale), this.dpr * (this.height / 2 + view.cy * view.scale));
  }

  private screenTransform() {
    this.ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
  }

  render(view: ViewState, input: RenderInput) {
    const ctx = this.ctx;
    const px = 1 / view.scale;
    this.screenTransform();
    ctx.fillStyle = COLORS.ground;
    ctx.fillRect(0, 0, this.width, this.height);

    this.worldTransform(view);
    if (input.layers.grid) this.drawGrid(view);
    this.drawMarkings(input.world, px);
    if (input.world.target) this.drawTarget(input.world.target, input.goalReached, px);
    if (input.world.hint) this.drawHint(input.world.hint, px);
    for (const o of input.world.obstacles) this.drawObstacle(o, px, o.id === input.selectedObstacle);

    if (input.layers.sweptHistory && input.history.length > 1) this.drawSwept(input.vehicle, input.history, COLORS.swept, null, px);
    if (input.layers.wheelTracks && input.history.length > 1) this.drawWheelTracks(input.vehicle, input.history, px);
    if (input.ghostPath && input.ghostPath.length > 1) this.drawGhost(input.vehicle, input.ghostPath, px);

    const kappa = curvature(input.vehicle, input.steer);
    if (input.layers.predict) {
      const fwd = sampleArc(input.pose, kappa, input.predictDistance);
      const rev = sampleArc(input.pose, kappa, -input.predictDistance);
      const emphasizeFwd = input.driveDir >= 0;
      this.drawSwept(input.vehicle, rev, COLORS.reverse, COLORS.reverseEdge, px, emphasizeFwd ? 0.7 : 1);
      this.drawSwept(input.vehicle, fwd, COLORS.forward, COLORS.forwardEdge, px, emphasizeFwd ? 1 : 0.7);
      if (input.layers.traces) {
        this.drawTraces(input.vehicle, fwd, input.steer, px);
        this.drawTraces(input.vehicle, rev, input.steer, px);
      }
    }
    if (input.layers.icr) this.drawIcr(input.vehicle, input.pose, input.steer, px);

    this.drawCar(input.vehicle, input.pose, kappa, input.contact, px);

    if (input.layers.nearest && input.nearest) this.drawNearest(view, input.nearest, px);
    if (input.layers.icr) this.drawIcrLabels(view, input.vehicle, input.pose, input.steer);
    this.screenTransform();
  }

  private drawGrid(view: ViewState) {
    const ctx = this.ctx;
    const tl = this.toWorldPoint(view, 0, 0);
    const br = this.toWorldPoint(view, this.width, this.height);
    const step = view.scale < 8 ? 5 : 1;
    const x0 = Math.floor(tl.x / step) * step;
    const y0 = Math.floor(br.y / step) * step;
    ctx.lineWidth = 1 / view.scale;
    for (const major of [false, true]) {
      ctx.beginPath();
      ctx.strokeStyle = major ? COLORS.gridMajor : COLORS.gridMinor;
      for (let x = x0; x <= br.x; x += step) {
        if ((Math.round(x) % 5 === 0) !== major) continue;
        ctx.moveTo(x, br.y);
        ctx.lineTo(x, tl.y);
      }
      for (let y = y0; y <= tl.y; y += step) {
        if ((Math.round(y) % 5 === 0) !== major) continue;
        ctx.moveTo(tl.x, y);
        ctx.lineTo(br.x, y);
      }
      ctx.stroke();
    }
  }

  private polyPath(poly: Polygon, path: Path2D | CanvasRenderingContext2D = this.ctx) {
    path.moveTo(poly[0].x, poly[0].y);
    for (let i = 1; i < poly.length; i += 1) path.lineTo(poly[i].x, poly[i].y);
    path.closePath();
  }

  private drawMarkings(world: World, px: number) {
    const ctx = this.ctx;
    for (const m of world.markings) {
      ctx.beginPath();
      ctx.strokeStyle = m.color ?? "rgba(255,255,255,0.7)";
      ctx.lineWidth = m.width ?? 2 * px;
      ctx.setLineDash(m.dashed ? [1.2, 1.2] : []);
      ctx.moveTo(m.points[0].x, m.points[0].y);
      for (const p of m.points.slice(1)) ctx.lineTo(p.x, p.y);
      if (m.closed) ctx.closePath();
      ctx.stroke();
    }
    ctx.setLineDash([]);
  }

  private drawTarget(poly: Polygon, ok: boolean, px: number) {
    const ctx = this.ctx;
    ctx.beginPath();
    this.polyPath(poly);
    ctx.fillStyle = ok ? "rgba(40, 170, 90, 0.18)" : "rgba(40, 170, 90, 0.07)";
    ctx.fill();
    ctx.setLineDash([6 * px, 5 * px]);
    ctx.lineWidth = 2 * px;
    ctx.strokeStyle = ok ? "rgba(30, 150, 80, 0.95)" : "rgba(30, 150, 80, 0.6)";
    ctx.stroke();
    ctx.setLineDash([]);
  }

  private drawHint([from, to]: [Vec, Vec], px: number) {
    const ctx = this.ctx;
    const ang = Math.atan2(to.y - from.y, to.x - from.x);
    ctx.strokeStyle = "rgba(30, 150, 80, 0.55)";
    ctx.fillStyle = "rgba(30, 150, 80, 0.55)";
    ctx.lineWidth = 6 * px;
    ctx.beginPath();
    ctx.moveTo(from.x, from.y);
    ctx.lineTo(to.x - Math.cos(ang) * 0.6, to.y - Math.sin(ang) * 0.6);
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(to.x, to.y);
    ctx.lineTo(to.x - Math.cos(ang - 0.45) * 1.1, to.y - Math.sin(ang - 0.45) * 1.1);
    ctx.lineTo(to.x - Math.cos(ang + 0.45) * 1.1, to.y - Math.sin(ang + 0.45) * 1.1);
    ctx.closePath();
    ctx.fill();
  }

  private drawObstacle(o: Obstacle, px: number, selected: boolean) {
    const ctx = this.ctx;
    ctx.beginPath();
    this.polyPath(o.poly);
    if (o.kind === "car") {
      this.drawParkedCar(o, px);
    } else {
      ctx.fillStyle = o.kind === "wall" ? COLORS.wall : o.kind === "curb" ? COLORS.curb : COLORS.box;
      ctx.fill();
      ctx.lineWidth = 1.5 * px;
      ctx.strokeStyle = o.kind === "wall" ? COLORS.wallEdge : o.kind === "curb" ? COLORS.curbEdge : "#8f5d2a";
      ctx.stroke();
    }
    if (selected) {
      ctx.beginPath();
      this.polyPath(o.poly);
      ctx.setLineDash([5 * px, 4 * px]);
      ctx.lineWidth = 2.5 * px;
      ctx.strokeStyle = "#e0402f";
      ctx.stroke();
      ctx.setLineDash([]);
    }
  }

  private drawParkedCar(o: Obstacle, px: number) {
    const ctx = this.ctx;
    const [a, b, c, d] = o.poly;
    const lenVec = { x: (b.x - a.x), y: (b.y - a.y) };
    const len = Math.hypot(lenVec.x, lenVec.y);
    const width = Math.hypot(d.x - a.x, d.y - a.y);
    const center = { x: (a.x + c.x) / 2, y: (a.y + c.y) / 2 };
    const heading = o.heading ?? Math.atan2(lenVec.y, lenVec.x);
    ctx.save();
    ctx.translate(center.x, center.y);
    ctx.rotate(heading);
    roundRect(ctx, -len / 2, -width / 2, len, width, 0.35);
    ctx.fillStyle = o.color ?? "#8a96a3";
    ctx.fill();
    ctx.lineWidth = 1.5 * px;
    ctx.strokeStyle = "rgba(0,0,0,0.35)";
    ctx.stroke();
    ctx.fillStyle = "rgba(25, 35, 45, 0.45)";
    // windscreen (front) and rear window
    trapezoid(ctx, len * 0.16, width * 0.42, len * 0.3, width * 0.36);
    ctx.fill();
    trapezoid(ctx, -len * 0.3, width * 0.38, -len * 0.4, width * 0.34);
    ctx.fill();
    ctx.restore();
  }

  private drawSwept(v: VehicleSpec, poses: Pose[], fill: string, edge: string | null, px: number, alpha = 1) {
    const ctx = this.ctx;
    const path = new Path2D();
    const stride = Math.max(1, Math.floor(poses.length / 1500));
    for (let i = 0; i < poses.length; i += stride) this.polyPath(bodyPolygon(v, poses[i]), path);
    this.polyPath(bodyPolygon(v, poses[poses.length - 1]), path);
    ctx.save();
    ctx.globalAlpha = alpha;
    ctx.fillStyle = fill;
    ctx.fill(path, "nonzero");
    if (edge) {
      const end = bodyPolygon(v, poses[poses.length - 1]);
      ctx.beginPath();
      this.polyPath(end);
      ctx.setLineDash([4 * px, 4 * px]);
      ctx.lineWidth = 1.5 * px;
      ctx.strokeStyle = edge;
      ctx.stroke();
      ctx.setLineDash([]);
    }
    ctx.restore();
  }

  private drawWheelTracks(v: VehicleSpec, poses: Pose[], px: number) {
    const ctx = this.ctx;
    const h = v.track / 2;
    const tracks: Array<[number, number, string]> = [
      [v.wheelbase, h, COLORS.frontTrack],
      [v.wheelbase, -h, COLORS.frontTrack],
      [0, h, COLORS.rearTrack],
      [0, -h, COLORS.rearTrack],
    ];
    ctx.lineWidth = 1.6 * px;
    for (const [lx, ly, color] of tracks) {
      ctx.beginPath();
      ctx.strokeStyle = color;
      poses.forEach((pose, i) => {
        const p = toWorld(pose, lx, ly);
        if (i === 0) ctx.moveTo(p.x, p.y);
        else ctx.lineTo(p.x, p.y);
      });
      ctx.stroke();
    }
  }

  private drawGhost(v: VehicleSpec, poses: Pose[], px: number) {
    const ctx = this.ctx;
    ctx.save();
    ctx.setLineDash([3 * px, 3 * px]);
    ctx.lineWidth = 1.5 * px;
    ctx.strokeStyle = "rgba(30, 150, 80, 0.85)";
    ctx.beginPath();
    poses.forEach((p, i) => (i === 0 ? ctx.moveTo(p.x, p.y) : ctx.lineTo(p.x, p.y)));
    ctx.stroke();
    ctx.beginPath();
    this.polyPath(bodyPolygon(v, poses[poses.length - 1]));
    ctx.stroke();
    ctx.restore();
  }

  /** Highlight the traces that define the swept annulus: outer front corner, inner front & rear wheels. */
  private drawTraces(v: VehicleSpec, poses: Pose[], steer: number, px: number) {
    const ctx = this.ctx;
    const side = steer > 0.002 ? 1 : steer < -0.002 ? -1 : 0;
    const items: Array<[number, number, string, number[]]> = [];
    if (side === 0) {
      items.push([v.wheelbase + v.frontOverhang, v.width / 2, "rgba(60,70,80,0.5)", [4, 4]]);
      items.push([v.wheelbase + v.frontOverhang, -v.width / 2, "rgba(60,70,80,0.5)", [4, 4]]);
    } else {
      items.push([v.wheelbase + v.frontOverhang, -side * (v.width / 2), "rgba(232, 128, 40, 0.95)", [5, 4]]);
      items.push([-v.rearOverhang, -side * (v.width / 2), "rgba(232, 128, 40, 0.65)", [2, 3]]);
      items.push([v.wheelbase, side * (v.track / 2), COLORS.frontTrack, []]);
      items.push([0, side * (v.track / 2), COLORS.rearTrack, []]);
    }
    for (const [lx, ly, color, dash] of items) {
      ctx.beginPath();
      ctx.setLineDash(dash.map((d) => d * px));
      ctx.lineWidth = 2 * px;
      ctx.strokeStyle = color;
      poses.forEach((pose, i) => {
        const p = toWorld(pose, lx, ly);
        if (i === 0) ctx.moveTo(p.x, p.y);
        else ctx.lineTo(p.x, p.y);
      });
      ctx.stroke();
    }
    ctx.setLineDash([]);
  }

  private drawIcr(v: VehicleSpec, pose: Pose, steer: number, px: number) {
    const ctx = this.ctx;
    const kappa = curvature(v, steer);
    const c = icr(pose, kappa);
    const side = kappa > 0 ? 1 : -1;
    // rear axle line extension
    ctx.save();
    ctx.lineWidth = 1.2 * px;
    ctx.strokeStyle = "rgba(122, 63, 208, 0.45)";
    ctx.setLineDash([6 * px, 5 * px]);
    const far = c ? Math.min(60, Math.abs(1 / kappa) + 3) : 4;
    const a = toWorld(pose, 0, -far);
    const b = toWorld(pose, 0, far);
    ctx.beginPath();
    ctx.moveTo(a.x, a.y);
    ctx.lineTo(b.x, b.y);
    ctx.stroke();
    if (!c) {
      ctx.restore();
      return;
    }
    const m = turnMetrics(v, steer);
    // front wheel normals meeting at ICR (Ackermann)
    const fl = toWorld(pose, v.wheelbase, v.track / 2);
    const fr = toWorld(pose, v.wheelbase, -v.track / 2);
    ctx.strokeStyle = "rgba(30, 110, 220, 0.4)";
    ctx.beginPath();
    ctx.moveTo(fl.x, fl.y);
    ctx.lineTo(c.x, c.y);
    ctx.moveTo(fr.x, fr.y);
    ctx.lineTo(c.x, c.y);
    ctx.stroke();
    // swept annulus circles
    if (m.radius < 45) {
      ctx.setLineDash([3 * px, 4 * px]);
      ctx.strokeStyle = "rgba(122, 63, 208, 0.55)";
      for (const r of [m.sweptInner, m.sweptOuter]) {
        ctx.beginPath();
        ctx.arc(c.x, c.y, r, 0, Math.PI * 2);
        ctx.stroke();
      }
    }
    ctx.setLineDash([]);
    // radius lines to key points
    const pts: Array<[Vec, string]> = [
      [toWorld(pose, 0, side * (v.track / 2)), COLORS.rearTrack],
      [toWorld(pose, v.wheelbase, side * (v.track / 2)), COLORS.frontTrack],
      [toWorld(pose, v.wheelbase + v.frontOverhang, -side * (v.width / 2)), "rgba(232, 128, 40, 0.95)"],
    ];
    ctx.lineWidth = 1.4 * px;
    for (const [p, color] of pts) {
      ctx.strokeStyle = color;
      ctx.beginPath();
      ctx.moveTo(c.x, c.y);
      ctx.lineTo(p.x, p.y);
      ctx.stroke();
    }
    ctx.fillStyle = COLORS.icr;
    ctx.beginPath();
    ctx.arc(c.x, c.y, 5 * px, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();
  }

  private drawIcrLabels(view: ViewState, v: VehicleSpec, pose: Pose, steer: number) {
    const kappa = curvature(v, steer);
    const c = icr(pose, kappa);
    if (!c) return;
    const m = turnMetrics(v, steer);
    this.screenTransform();
    const s = this.toScreen(view, c);
    this.label(s.x + 8, s.y - 8, `ICR  R=${m.radius.toFixed(2)}m`, COLORS.icr);
    this.worldTransform(view);
  }

  private drawCar(v: VehicleSpec, pose: Pose, kappa: number, contact: boolean, px: number) {
    const ctx = this.ctx;
    const len = v.wheelbase + v.frontOverhang + v.rearOverhang;
    // wheels
    ctx.fillStyle = "#1d2328";
    for (const w of wheels(v, pose, kappa)) {
      ctx.save();
      ctx.translate(w.center.x, w.center.y);
      ctx.rotate(w.heading);
      roundRect(ctx, -0.33, -0.11, 0.66, 0.22, 0.05);
      ctx.fill();
      ctx.restore();
    }
    ctx.save();
    ctx.translate(pose.x, pose.y);
    ctx.rotate(pose.theta);
    const x0 = -v.rearOverhang;
    roundRect(ctx, x0, -v.width / 2, len, v.width, 0.38);
    ctx.globalAlpha = 0.88;
    ctx.fillStyle = contact ? "#e0402f" : COLORS.car;
    ctx.fill();
    ctx.globalAlpha = 1;
    ctx.lineWidth = 2 * px;
    ctx.strokeStyle = contact ? "#9e1f13" : COLORS.carDark;
    ctx.stroke();
    // windscreen + rear window
    ctx.fillStyle = "rgba(15, 30, 50, 0.55)";
    const front = v.wheelbase + v.frontOverhang;
    trapezoidAt(ctx, front - len * 0.33, v.width * 0.42, front - len * 0.2, v.width * 0.36);
    ctx.fill();
    trapezoidAt(ctx, x0 + len * 0.17, v.width * 0.38, x0 + len * 0.08, v.width * 0.34);
    ctx.fill();
    // headlights
    ctx.fillStyle = "#fff6c8";
    ctx.fillRect(front - 0.12, v.width / 2 - 0.42, 0.1, 0.3);
    ctx.fillRect(front - 0.12, -v.width / 2 + 0.12, 0.1, 0.3);
    ctx.fillStyle = "#d33";
    ctx.fillRect(x0 + 0.02, v.width / 2 - 0.36, 0.08, 0.26);
    ctx.fillRect(x0 + 0.02, -v.width / 2 + 0.1, 0.08, 0.26);
    // axles
    ctx.strokeStyle = "rgba(255,255,255,0.55)";
    ctx.lineWidth = 1.2 * px;
    ctx.beginPath();
    ctx.moveTo(0, -v.track / 2);
    ctx.lineTo(0, v.track / 2);
    ctx.moveTo(v.wheelbase, -v.track / 2);
    ctx.lineTo(v.wheelbase, v.track / 2);
    ctx.moveTo(0, 0);
    ctx.lineTo(v.wheelbase, 0);
    ctx.stroke();
    ctx.fillStyle = "#fff";
    ctx.beginPath();
    ctx.arc(0, 0, 4 * px, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();
  }

  private drawNearest(view: ViewState, pair: ClosestPair, px: number) {
    const ctx = this.ctx;
    const color = pair.distance < 0.2 ? "#d8342a" : pair.distance < 0.5 ? "#e08a1e" : "#2c9b5a";
    ctx.strokeStyle = color;
    ctx.lineWidth = 2 * px;
    ctx.beginPath();
    ctx.moveTo(pair.a.x, pair.a.y);
    ctx.lineTo(pair.b.x, pair.b.y);
    ctx.stroke();
    ctx.fillStyle = color;
    for (const p of [pair.a, pair.b]) {
      ctx.beginPath();
      ctx.arc(p.x, p.y, 3 * px, 0, Math.PI * 2);
      ctx.fill();
    }
    this.screenTransform();
    const mid = this.toScreen(view, { x: (pair.a.x + pair.b.x) / 2, y: (pair.a.y + pair.b.y) / 2 });
    this.label(mid.x + 6, mid.y - 6, `${pair.distance.toFixed(2)} m`, color);
    this.worldTransform(view);
  }

  private label(x: number, y: number, text: string, color: string) {
    const ctx = this.ctx;
    ctx.font = "600 12px Inter, 'PingFang SC', sans-serif";
    const w = ctx.measureText(text).width;
    ctx.fillStyle = "rgba(255,255,255,0.88)";
    roundRect(ctx, x - 4, y - 13, w + 8, 18, 4);
    ctx.fill();
    ctx.fillStyle = color;
    ctx.fillText(text, x, y);
  }
}

function roundRect(ctx: CanvasRenderingContext2D, x: number, y: number, w: number, h: number, r: number) {
  const rr = Math.min(r, w / 2, h / 2);
  ctx.beginPath();
  ctx.moveTo(x + rr, y);
  ctx.lineTo(x + w - rr, y);
  ctx.quadraticCurveTo(x + w, y, x + w, y + rr);
  ctx.lineTo(x + w, y + h - rr);
  ctx.quadraticCurveTo(x + w, y + h, x + w - rr, y + h);
  ctx.lineTo(x + rr, y + h);
  ctx.quadraticCurveTo(x, y + h, x, y + h - rr);
  ctx.lineTo(x, y + rr);
  ctx.quadraticCurveTo(x, y, x + rr, y);
  ctx.closePath();
}

/** Trapezoid spanning x1..x2 with half-widths w1/2 and w2/2 (car frame). */
function trapezoidAt(ctx: CanvasRenderingContext2D, x1: number, w1: number, x2: number, w2: number) {
  ctx.beginPath();
  ctx.moveTo(x1, -w1);
  ctx.lineTo(x2, -w2);
  ctx.lineTo(x2, w2);
  ctx.lineTo(x1, w1);
  ctx.closePath();
}

function trapezoid(ctx: CanvasRenderingContext2D, x1: number, w1: number, x2: number, w2: number) {
  trapezoidAt(ctx, x1, w1, x2, w2);
}
