// Embedded IEEE-754 Float / Endianness, Cron Expression Evaluator, and IPv4 CIDR Calculator

import { bytesToHex, parseHexToBytes } from "./codecUtils";

// ---------------- IEEE-754 Float & Byte-Order (ABCD / DCBA / CDAB / BADC) ----------------
export type ByteOrder4 = "ABCD" | "DCBA" | "CDAB" | "BADC";

export interface Float32Breakdown {
  value: number;
  sign: number;
  exponentBits: string;
  exponentValue: number;
  mantissaBits: string;
  binary32: string;
  bytesABCD: string; // Big-Endian
  bytesDCBA: string; // Little-Endian
  bytesCDAB: string; // Word-swap (Modbus CDAB)
  bytesBADC: string; // Byte-swap (Modbus BADC)
  uint32Hex: string;
}

export function reorder4Bytes(be: Uint8Array, order: ByteOrder4): Uint8Array {
  const [a, b, c, d] = [be[0], be[1], be[2], be[3]];
  if (order === "DCBA") return new Uint8Array([d, c, b, a]);
  if (order === "CDAB") return new Uint8Array([c, d, a, b]);
  if (order === "BADC") return new Uint8Array([b, a, d, c]);
  return new Uint8Array([a, b, c, d]);
}

export function unorder4Bytes(raw: Uint8Array, order: ByteOrder4): Uint8Array {
  // Inverse permutation to Big-Endian ABCD
  if (order === "DCBA") return new Uint8Array([raw[3], raw[2], raw[1], raw[0]]);
  if (order === "CDAB") return new Uint8Array([raw[2], raw[3], raw[0], raw[1]]);
  if (order === "BADC") return new Uint8Array([raw[1], raw[0], raw[3], raw[2]]);
  return new Uint8Array([raw[0], raw[1], raw[2], raw[3]]);
}

export function encodeFloat32(value: number): Float32Breakdown {
  const buf = new ArrayBuffer(4);
  const view = new DataView(buf);
  view.setFloat32(0, value, false); // Big-endian
  const u32 = view.getUint32(0, false);
  const be = new Uint8Array(buf);
  const bin = u32.toString(2).padStart(32, "0");
  const sign = (u32 >>> 31) & 1;
  const expRaw = (u32 >>> 23) & 0xff;
  return {
    value: view.getFloat32(0, false),
    sign,
    exponentBits: bin.slice(1, 9),
    exponentValue: expRaw - 127,
    mantissaBits: bin.slice(9),
    binary32: bin,
    bytesABCD: bytesToHex(reorder4Bytes(be, "ABCD"), " ", true),
    bytesDCBA: bytesToHex(reorder4Bytes(be, "DCBA"), " ", true),
    bytesCDAB: bytesToHex(reorder4Bytes(be, "CDAB"), " ", true),
    bytesBADC: bytesToHex(reorder4Bytes(be, "BADC"), " ", true),
    uint32Hex: "0x" + u32.toString(16).padStart(8, "0").toUpperCase(),
  };
}

export function decodeFloat32FromHex(hexInput: string, order: ByteOrder4): Float32Breakdown {
  const raw = parseHexToBytes(hexInput);
  if (raw.length !== 4) {
    throw new Error(`Float32 需要正好 4 个字节（当前 ${raw.length} 字节）`);
  }
  const be = unorder4Bytes(raw, order);
  const view = new DataView(be.buffer, be.byteOffset, 4);
  return encodeFloat32(view.getFloat32(0, false));
}

export function encodeFloat64Hex(value: number): { bigEndian: string; littleEndian: string } {
  const buf = new ArrayBuffer(8);
  const view = new DataView(buf);
  view.setFloat64(0, value, false);
  const be = new Uint8Array(buf);
  const le = new Uint8Array(be).reverse();
  return {
    bigEndian: bytesToHex(be, " ", true),
    littleEndian: bytesToHex(le, " ", true),
  };
}

export function decodeFloat64FromHex(hexInput: string, littleEndian: boolean): number {
  const raw = parseHexToBytes(hexInput);
  if (raw.length !== 8) {
    throw new Error(`Float64 需要正好 8 个字节（当前 ${raw.length} 字节）`);
  }
  const view = new DataView(raw.buffer, raw.byteOffset, 8);
  return view.getFloat64(0, littleEndian);
}

// ---------------- Cron 5-field / 6-field Parser & Next Triggers ----------------
function parseCronField(expr: string, min: number, max: number, allowSunday7 = false): Set<number> {
  const set = new Set<number>();
  const parts = expr.split(",");
  for (const part of parts) {
    const trimmed = part.trim();
    if (!trimmed) throw new Error(`无效的 Cron 字段：${expr}`);
    const [rangePart, stepPart] = trimmed.split("/");
    const step = stepPart !== undefined ? parseInt(stepPart, 10) : 1;
    if (!Number.isInteger(step) || step <= 0) throw new Error(`无效步长：${trimmed}`);

    let start = min;
    let end = max;
    if (rangePart === "*" || rangePart === "?") {
      start = min;
      end = max;
    } else if (rangePart.includes("-")) {
      const [sStr, eStr] = rangePart.split("-");
      start = parseInt(sStr, 10);
      end = parseInt(eStr, 10);
    } else {
      start = parseInt(rangePart, 10);
      end = stepPart !== undefined ? max : start;
    }

    if (!Number.isInteger(start) || !Number.isInteger(end)) {
      throw new Error(`无法解析数值：${trimmed}`);
    }
    const maxBound = allowSunday7 ? 7 : max;
    if (start < min || end > maxBound || start > end) {
      throw new Error(`数值超出范围 [${min}-${maxBound}]：${trimmed}`);
    }
    for (let v = start; v <= end; v += step) {
      set.add(allowSunday7 && v === 7 ? 0 : v);
    }
  }
  if (set.size === 0) throw new Error(`字段未匹配任何值：${expr}`);
  return set;
}

export interface CronEvaluation {
  hasSeconds: boolean;
  summary: string;
  nextRuns: Date[];
}

export function evaluateCron(expression: string, count = 10, fromDate = new Date()): CronEvaluation {
  const tokens = expression.trim().split(/\s+/).filter(Boolean);
  if (tokens.length !== 5 && tokens.length !== 6) {
    throw new Error("Cron 表达式必须是 5 位（分 时 日 月 周）或 6 位（秒 分 时 日 月 周）");
  }
  const hasSeconds = tokens.length === 6;
  const [secExpr, minExpr, hourExpr, domExpr, monExpr, dowExpr] = hasSeconds
    ? tokens
    : ["0", tokens[0], tokens[1], tokens[2], tokens[3], tokens[4]];

  const seconds = parseCronField(secExpr, 0, 59);
  const minutes = parseCronField(minExpr, 0, 59);
  const hours = parseCronField(hourExpr, 0, 23);
  const doms = parseCronField(domExpr, 1, 31);
  const months = parseCronField(monExpr, 1, 12);
  const dows = parseCronField(dowExpr, 0, 6, true);
  const domAny = domExpr === "*" || domExpr === "?";
  const dowAny = dowExpr === "*" || dowExpr === "?";

  const results: Date[] = [];
  const cursor = new Date(fromDate.getTime());
  cursor.setMilliseconds(0);
  if (hasSeconds) {
    cursor.setSeconds(cursor.getSeconds() + 1);
  } else {
    cursor.setSeconds(0);
    cursor.setMinutes(cursor.getMinutes() + 1);
  }

  const maxLimit = new Date(fromDate.getTime() + 4 * 366 * 86400 * 1000);
  let guard = 0;

  while (results.length < count && cursor <= maxLimit && guard < 200000) {
    guard++;
    if (!months.has(cursor.getMonth() + 1)) {
      cursor.setMonth(cursor.getMonth() + 1, 1);
      cursor.setHours(0, 0, 0, 0);
      continue;
    }
    const dayMatch =
      domAny && dowAny
        ? true
        : domAny
          ? dows.has(cursor.getDay())
          : dowAny
            ? doms.has(cursor.getDate())
            : doms.has(cursor.getDate()) || dows.has(cursor.getDay());
    if (!dayMatch) {
      cursor.setDate(cursor.getDate() + 1);
      cursor.setHours(0, 0, 0, 0);
      continue;
    }
    if (!hours.has(cursor.getHours())) {
      cursor.setHours(cursor.getHours() + 1, 0, 0, 0);
      continue;
    }
    if (!minutes.has(cursor.getMinutes())) {
      cursor.setMinutes(cursor.getMinutes() + 1, 0, 0);
      continue;
    }
    if (!seconds.has(cursor.getSeconds())) {
      cursor.setSeconds(cursor.getSeconds() + 1, 0);
      continue;
    }

    results.push(new Date(cursor.getTime()));
    if (hasSeconds) cursor.setSeconds(cursor.getSeconds() + 1);
    else cursor.setMinutes(cursor.getMinutes() + 1);
  }

  const summaryParts: string[] = [];
  if (monExpr !== "*") summaryParts.push(`${monExpr} 月`);
  if (!dowAny) summaryParts.push(`周 ${dowExpr}`);
  if (!domAny) summaryParts.push(`${domExpr} 日`);
  if (hourExpr === "*") summaryParts.push("每小时");
  else summaryParts.push(`${hourExpr} 时`);
  if (minExpr === "*") summaryParts.push("每分钟");
  else summaryParts.push(`${minExpr} 分`);
  if (hasSeconds) summaryParts.push(`${secExpr} 秒`);

  return {
    hasSeconds,
    summary: summaryParts.join(" · "),
    nextRuns: results,
  };
}

// ---------------- IPv4 / CIDR Subnet Calculator ----------------
export interface CidrInfo {
  inputIp: string;
  prefix: number;
  networkAddress: string;
  broadcastAddress: string;
  subnetMask: string;
  wildcardMask: string;
  firstHost: string;
  lastHost: string;
  totalAddresses: number;
  usableHosts: number;
  ipClass: string;
  scope: string;
  ipBinary: string;
  maskBinary: string;
  ipInt: number;
}

export function ipv4ToUint32(ip: string): number {
  const parts = ip.trim().split(".");
  if (parts.length !== 4) throw new Error("无效的 IPv4 地址");
  let num = 0;
  for (const part of parts) {
    if (!/^\d+$/.test(part)) throw new Error(`无效 IPv4 段：${part}`);
    const v = parseInt(part, 10);
    if (v < 0 || v > 255) throw new Error(`IPv4 段超出 0-255：${part}`);
    num = ((num << 8) | v) >>> 0;
  }
  return num;
}

export function uint32ToIpv4(n: number): string {
  return [(n >>> 24) & 255, (n >>> 16) & 255, (n >>> 8) & 255, n & 255].join(".");
}

function uint32ToBinaryDotted(n: number): string {
  return [
    ((n >>> 24) & 255).toString(2).padStart(8, "0"),
    ((n >>> 16) & 255).toString(2).padStart(8, "0"),
    ((n >>> 8) & 255).toString(2).padStart(8, "0"),
    (n & 255).toString(2).padStart(8, "0"),
  ].join(".");
}

function classifyIpv4Scope(ip: number): { ipClass: string; scope: string } {
  const o1 = (ip >>> 24) & 255;
  const o2 = (ip >>> 16) & 255;
  let ipClass = "E 类（保留）";
  if (o1 < 128) ipClass = "A 类";
  else if (o1 < 192) ipClass = "B 类";
  else if (o1 < 224) ipClass = "C 类";
  else if (o1 < 240) ipClass = "D 类（组播）";

  let scope = "公网地址";
  if (o1 === 10 || (o1 === 172 && o2 >= 16 && o2 <= 31) || (o1 === 192 && o2 === 168)) {
    scope = "私网地址 (RFC 1918)";
  } else if (o1 === 127) {
    scope = "本地回环 (Loopback)";
  } else if (o1 === 169 && o2 === 254) {
    scope = "链路本地 (APIPA)";
  } else if (o1 === 100 && o2 >= 64 && o2 <= 127) {
    scope = "运营商级 NAT (CGNAT RFC 6598)";
  } else if (o1 >= 224 && o1 <= 239) {
    scope = "组播地址 (Multicast)";
  }
  return { ipClass, scope };
}

export function calculateCidr(cidrInput: string): CidrInfo {
  const trimmed = cidrInput.trim();
  const [ipPart, prefixPart] = trimmed.split("/");
  const ip = ipv4ToUint32(ipPart || "");
  const prefix = prefixPart !== undefined && prefixPart !== "" ? parseInt(prefixPart, 10) : 24;
  if (!Number.isInteger(prefix) || prefix < 0 || prefix > 32) {
    throw new Error("CIDR 前缀长度必须在 0 到 32 之间");
  }

  const mask = prefix === 0 ? 0 : (0xffffffff << (32 - prefix)) >>> 0;
  const wildcard = (~mask) >>> 0;
  const network = (ip & mask) >>> 0;
  const broadcast = (network | wildcard) >>> 0;
  const total = Math.pow(2, 32 - prefix);
  const usable = prefix === 32 ? 1 : prefix === 31 ? 2 : Math.max(0, total - 2);
  const first = prefix >= 31 ? network : (network + 1) >>> 0;
  const last = prefix >= 31 ? broadcast : (broadcast - 1) >>> 0;
  const { ipClass, scope } = classifyIpv4Scope(ip);

  return {
    inputIp: uint32ToIpv4(ip),
    prefix,
    networkAddress: uint32ToIpv4(network),
    broadcastAddress: uint32ToIpv4(broadcast),
    subnetMask: uint32ToIpv4(mask),
    wildcardMask: uint32ToIpv4(wildcard),
    firstHost: uint32ToIpv4(first),
    lastHost: uint32ToIpv4(last),
    totalAddresses: total,
    usableHosts: usable,
    ipClass,
    scope,
    ipBinary: uint32ToBinaryDotted(ip),
    maskBinary: uint32ToBinaryDotted(mask),
    ipInt: ip,
  };
}

export interface SubnetSplitRow {
  cidr: string;
  range: string;
  broadcast: string;
  usableHosts: number;
}

export function splitSubnet(cidrInput: string, targetPrefix: number, maxRows = 64): SubnetSplitRow[] {
  const base = calculateCidr(cidrInput);
  if (targetPrefix <= base.prefix || targetPrefix > 32) return [];
  const count = Math.pow(2, targetPrefix - base.prefix);
  const step = Math.pow(2, 32 - targetPrefix);
  const baseNet = ipv4ToUint32(base.networkAddress);
  const rows: SubnetSplitRow[] = [];
  const limit = Math.min(count, maxRows);
  for (let i = 0; i < limit; i++) {
    const net = (baseNet + i * step) >>> 0;
    const info = calculateCidr(`${uint32ToIpv4(net)}/${targetPrefix}`);
    rows.push({
      cidr: `${info.networkAddress}/${targetPrefix}`,
      range: `${info.firstHost} - ${info.lastHost}`,
      broadcast: info.broadcastAddress,
      usableHosts: info.usableHosts,
    });
  }
  return rows;
}
