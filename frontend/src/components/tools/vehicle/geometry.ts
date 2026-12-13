export interface Vec {
  x: number;
  y: number;
}

export type Polygon = Vec[];

export function vec(x: number, y: number): Vec {
  return { x, y };
}

export function sub(a: Vec, b: Vec): Vec {
  return { x: a.x - b.x, y: a.y - b.y };
}

export function add(a: Vec, b: Vec): Vec {
  return { x: a.x + b.x, y: a.y + b.y };
}

export function scale(a: Vec, k: number): Vec {
  return { x: a.x * k, y: a.y * k };
}

export function dot(a: Vec, b: Vec): number {
  return a.x * b.x + a.y * b.y;
}

export function len(a: Vec): number {
  return Math.hypot(a.x, a.y);
}

export function dist(a: Vec, b: Vec): number {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

export function normalizeAngle(angle: number): number {
  let a = angle % (Math.PI * 2);
  if (a > Math.PI) a -= Math.PI * 2;
  if (a <= -Math.PI) a += Math.PI * 2;
  return a;
}

/** Axis-aligned or rotated rectangle given by centre, size and rotation. */
export function rectPolygon(cx: number, cy: number, w: number, h: number, angle = 0): Polygon {
  const c = Math.cos(angle);
  const s = Math.sin(angle);
  const hw = w / 2;
  const hh = h / 2;
  const local: Array<[number, number]> = [
    [-hw, -hh],
    [hw, -hh],
    [hw, hh],
    [-hw, hh],
  ];
  return local.map(([x, y]) => ({ x: cx + x * c - y * s, y: cy + x * s + y * c }));
}

function project(poly: Polygon, axis: Vec): [number, number] {
  let min = Infinity;
  let max = -Infinity;
  for (const p of poly) {
    const d = p.x * axis.x + p.y * axis.y;
    if (d < min) min = d;
    if (d > max) max = d;
  }
  return [min, max];
}

/** Separating axis test for two convex polygons. */
export function convexIntersects(a: Polygon, b: Polygon): boolean {
  for (const poly of [a, b]) {
    for (let i = 0; i < poly.length; i += 1) {
      const p1 = poly[i];
      const p2 = poly[(i + 1) % poly.length];
      const axis = { x: -(p2.y - p1.y), y: p2.x - p1.x };
      const [minA, maxA] = project(a, axis);
      const [minB, maxB] = project(b, axis);
      if (maxA < minB || maxB < minA) return false;
    }
  }
  return true;
}

function closestOnSegment(p: Vec, a: Vec, b: Vec): Vec {
  const ab = sub(b, a);
  const l2 = dot(ab, ab);
  if (l2 < 1e-12) return a;
  const t = Math.max(0, Math.min(1, dot(sub(p, a), ab) / l2));
  return { x: a.x + ab.x * t, y: a.y + ab.y * t };
}

export interface ClosestPair {
  distance: number;
  a: Vec;
  b: Vec;
}

/** Minimum distance between two non-intersecting polygons (0 when they overlap). */
export function polygonDistance(a: Polygon, b: Polygon): ClosestPair {
  if (convexIntersects(a, b)) {
    return { distance: 0, a: a[0], b: a[0] };
  }
  let best: ClosestPair = { distance: Infinity, a: a[0], b: b[0] };
  const test = (from: Polygon, to: Polygon, swap: boolean) => {
    for (const p of from) {
      for (let i = 0; i < to.length; i += 1) {
        const q = closestOnSegment(p, to[i], to[(i + 1) % to.length]);
        const d = dist(p, q);
        if (d < best.distance) {
          best = swap ? { distance: d, a: q, b: p } : { distance: d, a: p, b: q };
        }
      }
    }
  };
  test(a, b, false);
  test(b, a, true);
  return best;
}

export function pointInPolygon(p: Vec, poly: Polygon): boolean {
  let inside = false;
  for (let i = 0, j = poly.length - 1; i < poly.length; j = i, i += 1) {
    const a = poly[i];
    const b = poly[j];
    if (a.y > p.y !== b.y > p.y && p.x < ((b.x - a.x) * (p.y - a.y)) / (b.y - a.y) + a.x) {
      inside = !inside;
    }
  }
  return inside;
}

export function polygonInside(inner: Polygon, outer: Polygon): boolean {
  return inner.every((p) => pointInPolygon(p, outer));
}
