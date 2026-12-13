import { maxSteer, minRadius, type VehicleSpec } from "./kinematics.ts";

export interface ScriptStep {
  /** equivalent front-wheel angle, rad (positive = left) */
  steer: number;
  /** signed travel distance of the rear-axle centre, m (positive = forward) */
  distance: number;
  label: string;
}

export interface ShiftPlan {
  feasible: boolean;
  radius: number;
  /** heading change of each arc, rad */
  theta: number;
  cycles: number;
  perCycle: number;
  /** longitudinal space used */
  length: number;
  steps: ScriptStep[];
  note: string;
}

function side(sign: number) {
  return sign > 0 ? "左" : "右";
}

/**
 * S-curve shift: two equal arcs at full lock with opposite steering.
 * d = 2R(1 − cosθ), x = 2R·sinθ.
 */
export function planSCurve(v: VehicleSpec, lateral: number): ShiftPlan {
  const r = minRadius(v);
  const d = Math.abs(lateral);
  const sign = lateral >= 0 ? 1 : -1;
  const feasible = d <= 2 * r;
  const theta = Math.acos(Math.max(-1, 1 - Math.min(d, 2 * r) / (2 * r)));
  const arc = r * theta;
  const delta = maxSteer(v);
  return {
    feasible,
    radius: r,
    theta,
    cycles: 1,
    perCycle: d,
    length: 2 * r * Math.sin(theta),
    steps: [
      { steer: sign * delta, distance: arc, label: `前进 ${side(sign)}打满 ${arc.toFixed(2)} m` },
      { steer: -sign * delta, distance: arc, label: `前进 ${side(-sign)}打满 ${arc.toFixed(2)} m` },
      { steer: 0, distance: 0, label: "回正" },
    ],
    note: feasible ? "" : "横移量超过 2R，单个 S 弯无法完成",
  };
}

/**
 * Reverse-S shift: reverse S-curve (tail leads sideways) then drive straight forward back to the start line.
 * Per cycle (2 moves): lateral 2R(1 − cosθ), longitudinal 0.
 * Preferred when shifting TOWARD an obstacle: the leading tail corner is only B from the rear axle,
 * so it dips far less than the front corner (L+F away) would in a forward S.
 */
export function planReverseS(v: VehicleSpec, lateral: number, room: number): ShiftPlan {
  const r = minRadius(v);
  const d = Math.abs(lateral);
  const sign = lateral >= 0 ? 1 : -1;
  const thetaMax = Math.asin(Math.min(1, Math.max(0.01, room) / (2 * r)));
  const perCycleMax = 2 * r * (1 - Math.cos(thetaMax));
  const cycles = Math.max(1, Math.ceil(d / perCycleMax - 1e-9));
  const perCycle = d / cycles;
  const theta = Math.acos(1 - perCycle / (2 * r));
  const arc = r * theta;
  const length = 2 * r * Math.sin(theta);
  const delta = maxSteer(v);
  const steps: ScriptStep[] = [];
  for (let i = 0; i < cycles; i += 1) {
    const n = cycles > 1 ? `第 ${i + 1} 轮 ` : "";
    steps.push({ steer: sign * delta, distance: -arc, label: `${n}倒车 ${side(sign)}打满` });
    steps.push({ steer: -sign * delta, distance: -arc, label: `${n}倒车 ${side(-sign)}打满` });
    steps.push({ steer: 0, distance: length, label: `${n}回正直线前进 ${length.toFixed(2)} m` });
  }
  return { feasible: true, radius: r, theta, cycles, perCycle, length, steps, note: "" };
}

/**
 * Reciprocating shift with limited longitudinal room.
 * Forward S then reverse S: net lateral 4R(1 − cosθ), net longitudinal 0.
 */
export function planReciprocating(v: VehicleSpec, lateral: number, room: number): ShiftPlan {
  const r = minRadius(v);
  const d = Math.abs(lateral);
  const sign = lateral >= 0 ? 1 : -1;
  const thetaMax = Math.asin(Math.min(1, Math.max(0.01, room) / (2 * r)));
  const perCycleMax = 4 * r * (1 - Math.cos(thetaMax));
  const cycles = Math.max(1, Math.ceil(d / perCycleMax - 1e-9));
  const perCycle = d / cycles;
  const theta = Math.acos(1 - perCycle / (4 * r));
  const arc = r * theta;
  const delta = maxSteer(v);
  const steps: ScriptStep[] = [];
  for (let i = 0; i < cycles; i += 1) {
    const n = cycles > 1 ? `第 ${i + 1} 轮 ` : "";
    steps.push({ steer: sign * delta, distance: arc, label: `${n}前进 ${side(sign)}打满` });
    steps.push({ steer: -sign * delta, distance: arc, label: `${n}前进 ${side(-sign)}打满` });
    steps.push({ steer: sign * delta, distance: -arc, label: `${n}倒车 ${side(sign)}打满` });
    steps.push({ steer: -sign * delta, distance: -arc, label: `${n}倒车 ${side(-sign)}打满` });
  }
  steps.push({ steer: 0, distance: 0, label: "回正" });
  return {
    feasible: true,
    radius: r,
    theta,
    cycles,
    perCycle,
    length: 2 * r * Math.sin(theta),
    steps,
    note: "",
  };
}
