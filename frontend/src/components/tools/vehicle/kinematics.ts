import { type Polygon, type Vec } from "./geometry.ts";

/**
 * Kinematic bicycle model.
 *
 * First principle: at low speed the rear wheels do not slip sideways and the
 * front wheels roll in the direction they point. Consequently the rear-axle
 * centre can only move along the body axis and the whole car rotates about an
 * instantaneous centre of rotation (ICR) on the extension of the rear axle.
 *
 * Coordinates: metres, x to the right, y up, heading θ counter-clockwise from +x.
 * Pose = position of the rear-axle centre + heading.
 * Positive steering angle δ = turning left.
 */

export interface Pose {
  x: number;
  y: number;
  theta: number;
}

export interface VehicleSpec {
  id: string;
  name: string;
  /** wheelbase L */
  wheelbase: number;
  /** track width (wheel centre to wheel centre) */
  track: number;
  /** body width W */
  width: number;
  /** front overhang F (front axle to front bumper) */
  frontOverhang: number;
  /** rear overhang B (rear axle to rear bumper) */
  rearOverhang: number;
  /** max equivalent (bicycle) front-wheel angle, degrees */
  maxSteerDeg: number;
  /** steering-wheel turns from centre to full lock */
  lockTurns: number;
}

export const vehiclePresets: VehicleSpec[] = [
  {
    id: "small",
    name: "小型车",
    wheelbase: 2.53,
    track: 1.48,
    width: 1.7,
    frontOverhang: 0.85,
    rearOverhang: 0.72,
    maxSteerDeg: 35,
    lockTurns: 1.5,
  },
  {
    id: "compact",
    name: "紧凑型轿车",
    wheelbase: 2.7,
    track: 1.55,
    width: 1.8,
    frontOverhang: 0.92,
    rearOverhang: 1.03,
    maxSteerDeg: 33,
    lockTurns: 1.5,
  },
  {
    id: "suv",
    name: "中型 SUV",
    wheelbase: 2.85,
    track: 1.65,
    width: 1.93,
    frontOverhang: 0.95,
    rearOverhang: 1.05,
    maxSteerDeg: 32,
    lockTurns: 1.5,
  },
];

export function vehicleLength(v: VehicleSpec): number {
  return v.wheelbase + v.frontOverhang + v.rearOverhang;
}

export function deg(rad: number): number {
  return (rad * 180) / Math.PI;
}

export function rad(degrees: number): number {
  return (degrees * Math.PI) / 180;
}

/** Curvature κ = tan(δ)/L. Positive = turning left. */
export function curvature(v: VehicleSpec, steer: number): number {
  return Math.tan(steer) / v.wheelbase;
}

/** Exact arc integration of the bicycle model over signed distance s. */
export function advance(pose: Pose, kappa: number, s: number): Pose {
  if (Math.abs(kappa) < 1e-9) {
    return {
      x: pose.x + s * Math.cos(pose.theta),
      y: pose.y + s * Math.sin(pose.theta),
      theta: pose.theta,
    };
  }
  const theta = pose.theta + kappa * s;
  return {
    x: pose.x + (Math.sin(theta) - Math.sin(pose.theta)) / kappa,
    y: pose.y + (Math.cos(pose.theta) - Math.cos(theta)) / kappa,
    theta,
  };
}

/** Convert a point from the car frame (origin rear axle, x forward, y left) to the world frame. */
export function toWorld(pose: Pose, lx: number, ly: number): Vec {
  const c = Math.cos(pose.theta);
  const s = Math.sin(pose.theta);
  return { x: pose.x + lx * c - ly * s, y: pose.y + lx * s + ly * c };
}

/** Body footprint polygon, counter-clockwise: rear-right, front-right, front-left, rear-left. */
export function bodyPolygon(v: VehicleSpec, pose: Pose, margin = 0): Polygon {
  const front = v.wheelbase + v.frontOverhang + margin;
  const rear = -v.rearOverhang - margin;
  const half = v.width / 2 + margin;
  return [toWorld(pose, rear, -half), toWorld(pose, front, -half), toWorld(pose, front, half), toWorld(pose, rear, half)];
}

export interface WheelState {
  id: "fl" | "fr" | "rl" | "rr";
  center: Vec;
  /** wheel heading in world frame */
  heading: number;
  /** wheel steer angle relative to body */
  steer: number;
}

/** Ackermann: each front wheel is perpendicular to the line from the ICR. */
export function wheelSteer(v: VehicleSpec, kappa: number, lateral: number): number {
  return Math.atan2(v.wheelbase * kappa, 1 - kappa * lateral);
}

export function wheels(v: VehicleSpec, pose: Pose, kappa: number): WheelState[] {
  const h = v.track / 2;
  const left = wheelSteer(v, kappa, h);
  const right = wheelSteer(v, kappa, -h);
  return [
    { id: "fl", center: toWorld(pose, v.wheelbase, h), heading: pose.theta + left, steer: left },
    { id: "fr", center: toWorld(pose, v.wheelbase, -h), heading: pose.theta + right, steer: right },
    { id: "rl", center: toWorld(pose, 0, h), heading: pose.theta, steer: 0 },
    { id: "rr", center: toWorld(pose, 0, -h), heading: pose.theta, steer: 0 },
  ];
}

export function icr(pose: Pose, kappa: number): Vec | null {
  if (Math.abs(kappa) < 1e-6) return null;
  const r = 1 / kappa;
  return { x: pose.x - Math.sin(pose.theta) * r, y: pose.y + Math.cos(pose.theta) * r };
}

export interface TurnMetrics {
  /** rear-axle-centre radius (∞ when straight) */
  radius: number;
  /** inner rear wheel radius */
  innerRear: number;
  /** inner front wheel radius */
  innerFront: number;
  /** outer front wheel radius (conventional "turning radius") */
  outerFront: number;
  /** innermost body point radius */
  sweptInner: number;
  /** outermost body point (front outer corner) radius */
  sweptOuter: number;
  /** rear outer corner radius */
  rearOuterCorner: number;
  /** inner-wheel difference: innerFront - innerRear */
  innerWheelDiff: number;
  /** front corner swing beyond outer body side */
  frontSwing: number;
  /** rear corner swing beyond outer body side */
  tailSwing: number;
  /** annulus width that the body sweeps */
  sweptWidth: number;
}

export function turnMetrics(v: VehicleSpec, steer: number): TurnMetrics {
  const kappa = curvature(v, steer);
  if (Math.abs(kappa) < 1e-6) {
    return {
      radius: Infinity,
      innerRear: Infinity,
      innerFront: Infinity,
      outerFront: Infinity,
      sweptInner: Infinity,
      sweptOuter: Infinity,
      rearOuterCorner: Infinity,
      innerWheelDiff: 0,
      frontSwing: 0,
      tailSwing: 0,
      sweptWidth: v.width,
    };
  }
  const R = Math.abs(1 / kappa);
  const L = v.wheelbase;
  const ht = v.track / 2;
  const hw = v.width / 2;
  const innerRear = R - ht;
  const innerFront = Math.hypot(R - ht, L);
  const outerFront = Math.hypot(R + ht, L);
  const sweptInner = Math.max(0, R - hw);
  const sweptOuter = Math.hypot(R + hw, L + v.frontOverhang);
  const rearOuterCorner = Math.hypot(R + hw, v.rearOverhang);
  return {
    radius: R,
    innerRear,
    innerFront,
    outerFront,
    sweptInner,
    sweptOuter,
    rearOuterCorner,
    innerWheelDiff: innerFront - innerRear,
    frontSwing: sweptOuter - (R + hw),
    tailSwing: rearOuterCorner - (R + hw),
    sweptWidth: sweptOuter - sweptInner,
  };
}

export function maxSteer(v: VehicleSpec): number {
  return rad(v.maxSteerDeg);
}

/** Steering-wheel angle (deg) → equivalent front-wheel angle (rad). */
export function steerFromWheel(v: VehicleSpec, wheelDeg: number): number {
  const maxWheelDeg = v.lockTurns * 360;
  const clamped = Math.max(-maxWheelDeg, Math.min(maxWheelDeg, wheelDeg));
  return maxSteer(v) * (clamped / maxWheelDeg);
}

export function minRadius(v: VehicleSpec): number {
  return v.wheelbase / Math.tan(maxSteer(v));
}

/** Sample poses along an arc of signed length s. */
export function sampleArc(pose: Pose, kappa: number, s: number, step = 0.08, maxAngleStep = 0.03): Pose[] {
  const n = Math.max(1, Math.ceil(Math.max(Math.abs(s) / step, Math.abs(kappa * s) / maxAngleStep)));
  const out: Pose[] = [pose];
  for (let i = 1; i <= n; i += 1) out.push(advance(pose, kappa, (s * i) / n));
  return out;
}
