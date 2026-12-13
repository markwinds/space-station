import { curvature, type Pose, type VehicleSpec } from "./kinematics.ts";
import type { ScriptStep } from "./maneuvers.ts";
import type { Obstacle } from "./scenarios.ts";
import { moveWithCollision } from "./sim.ts";

export interface SimOutcome {
  pose: Pose;
  blocked: boolean;
  blockedAt: number;
}

/** Execute a script against obstacles; stops at the first blocked step. */
export function simulateScript(v: VehicleSpec, start: Pose, steps: ScriptStep[], obstacles: Obstacle[]): SimOutcome {
  let pose = start;
  for (let i = 0; i < steps.length; i += 1) {
    const st = steps[i];
    if (Math.abs(st.distance) < 1e-6) continue;
    const r = moveWithCollision(v, pose, st.steer, st.distance, obstacles);
    pose = r.pose;
    if (r.blocked && Math.abs(r.travelled - st.distance) > 0.01) return { pose, blocked: true, blockedAt: i };
  }
  return { pose, blocked: false, blockedAt: -1 };
}

export type Range = [min: number, max: number, step: number];

/**
 * Grid search over template parameters for a collision-free script reaching the goal.
 * Small, deterministic and time-boxed: good enough to generate demos for any vehicle.
 */
export function searchScript(
  v: VehicleSpec,
  start: Pose,
  obstacles: Obstacle[],
  template: (p: number[]) => ScriptStep[],
  ranges: Range[],
  goal: (pose: Pose) => boolean,
  budgetMs = 600,
): ScriptStep[] | null {
  const counts = ranges.map(([min, max, step]) => Math.floor((max - min) / step + 1e-9) + 1);
  const total = counts.reduce((a, b) => a * b, 1);
  const t0 = Date.now();
  for (let n = 0; n < total; n += 1) {
    if ((n & 31) === 0 && Date.now() - t0 > budgetMs) return null;
    let rest = n;
    const p = ranges.map(([min, , step], i) => {
      const k = rest % counts[i];
      rest = Math.floor(rest / counts[i]);
      return min + k * step;
    });
    const steps = template(p);
    const out = simulateScript(v, start, steps, obstacles);
    if (!out.blocked && goal(out.pose)) return steps;
  }
  return null;
}

/** Distance the car can travel along the current arc before contact (capped). */
export function freeTravel(v: VehicleSpec, start: Pose, steer: number, maxDistance: number, obstacles: Obstacle[]): number {
  const r = moveWithCollision(v, start, steer, maxDistance, obstacles);
  return r.travelled;
}

export function arcLength(v: VehicleSpec, steer: number, angle: number): number {
  const k = Math.abs(curvature(v, steer));
  return k < 1e-9 ? 0 : angle / k;
}
