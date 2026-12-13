import { convexIntersects, polygonDistance, type ClosestPair } from "./geometry.ts";
import { advance, bodyPolygon, curvature, type Pose, type VehicleSpec } from "./kinematics.ts";
import type { Obstacle } from "./scenarios.ts";

export function collides(v: VehicleSpec, pose: Pose, obstacles: Obstacle[]): boolean {
  const body = bodyPolygon(v, pose);
  return obstacles.some((o) => convexIntersects(body, o.poly));
}

export interface MoveResult {
  pose: Pose;
  travelled: number;
  blocked: boolean;
}

/**
 * Move along the current arc by signed distance s, stopping just before contact.
 * Sub-steps keep thin obstacles from being tunnelled through.
 */
export function moveWithCollision(v: VehicleSpec, pose: Pose, steer: number, s: number, obstacles: Obstacle[]): MoveResult {
  const kappa = curvature(v, steer);
  const maxStep = 0.05;
  const n = Math.max(1, Math.ceil(Math.abs(s) / maxStep));
  let current = pose;
  let travelled = 0;
  for (let i = 0; i < n; i += 1) {
    const ds = s / n;
    const next = advance(current, kappa, ds);
    if (!collides(v, next, obstacles)) {
      current = next;
      travelled += ds;
      continue;
    }
    let lo = 0;
    let hi = 1;
    for (let k = 0; k < 10; k += 1) {
      const mid = (lo + hi) / 2;
      if (collides(v, advance(current, kappa, ds * mid), obstacles)) hi = mid;
      else lo = mid;
    }
    const safe = advance(current, kappa, ds * lo);
    return { pose: safe, travelled: travelled + ds * lo, blocked: true };
  }
  return { pose: current, travelled, blocked: false };
}

export function nearestObstacle(v: VehicleSpec, pose: Pose, obstacles: Obstacle[], limit = 3): ClosestPair | null {
  const body = bodyPolygon(v, pose);
  let best: ClosestPair | null = null;
  for (const o of obstacles) {
    const pair = polygonDistance(body, o.poly);
    if (pair.distance <= limit && (!best || pair.distance < best.distance)) best = pair;
  }
  return best;
}
