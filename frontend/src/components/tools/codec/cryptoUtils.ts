// Pure TypeScript MD5, CRC suite, WebCrypto SHA/HMAC/AES, and JWT Inspector/Signer

import { base64ToBytes, bytesToBase64, bytesToHex, bytesToUtf8, parseHexToBytes, utf8ToBytes } from "./codecUtils";

// ---------------- RFC 1321 MD5 ----------------
const MD5_S = [
  7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
  5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
];
const MD5_K = Array.from({ length: 64 }, (_, i) => Math.floor(Math.abs(Math.sin(i + 1)) * 0x100000000) >>> 0);

export function md5Bytes(input: Uint8Array): Uint8Array {
  const bitLen = input.length * 8;
  const padLen = ((56 - ((input.length + 1) % 64)) + 64) % 64;
  const buf = new Uint8Array(input.length + 1 + padLen + 8);
  buf.set(input);
  buf[input.length] = 0x80;
  const view = new DataView(buf.buffer);
  view.setUint32(buf.length - 8, bitLen >>> 0, true);
  view.setUint32(buf.length - 4, Math.floor(bitLen / 0x100000000) >>> 0, true);

  let a0 = 0x67452301;
  let b0 = 0xefcdab89;
  let c0 = 0x98badcfe;
  let d0 = 0x10325476;

  const M = new Uint32Array(16);
  for (let offset = 0; offset < buf.length; offset += 64) {
    for (let j = 0; j < 16; j++) M[j] = view.getUint32(offset + j * 4, true);
    let A = a0;
    let B = b0;
    let C = c0;
    let D = d0;
    for (let i = 0; i < 64; i++) {
      let F: number;
      let g: number;
      if (i < 16) {
        F = (B & C) | (~B & D);
        g = i;
      } else if (i < 32) {
        F = (D & B) | (~D & C);
        g = (5 * i + 1) % 16;
      } else if (i < 48) {
        F = B ^ C ^ D;
        g = (3 * i + 5) % 16;
      } else {
        F = C ^ (B | ~D);
        g = (7 * i) % 16;
      }
      const sum = (A + F + MD5_K[i] + M[g]) >>> 0;
      const rot = ((sum << MD5_S[i]) | (sum >>> (32 - MD5_S[i]))) >>> 0;
      A = D;
      D = C;
      C = B;
      B = (B + rot) >>> 0;
    }
    a0 = (a0 + A) >>> 0;
    b0 = (b0 + B) >>> 0;
    c0 = (c0 + C) >>> 0;
    d0 = (d0 + D) >>> 0;
  }

  const out = new Uint8Array(16);
  const outView = new DataView(out.buffer);
  outView.setUint32(0, a0, true);
  outView.setUint32(4, b0, true);
  outView.setUint32(8, c0, true);
  outView.setUint32(12, d0, true);
  return out;
}

// ---------------- Embedded CRC & Checksum Suite ----------------
export function crc8(data: Uint8Array, poly = 0x07, init = 0x00, refin = false, refout = false, xorout = 0x00): number {
  let crc = init & 0xff;
  const rev8 = (b: number) => {
    let r = 0;
    for (let i = 0; i < 8; i++) r = (r << 1) | ((b >>> i) & 1);
    return r;
  };
  for (let i = 0; i < data.length; i++) {
    const byte = refin ? rev8(data[i]) : data[i];
    crc ^= byte;
    for (let bit = 0; bit < 8; bit++) {
      crc = (crc & 0x80) ? ((crc << 1) ^ poly) & 0xff : (crc << 1) & 0xff;
    }
  }
  if (refout) crc = rev8(crc);
  return (crc ^ xorout) & 0xff;
}

export function crc16Modbus(data: Uint8Array): number {
  let crc = 0xffff;
  for (let i = 0; i < data.length; i++) {
    crc ^= data[i];
    for (let bit = 0; bit < 8; bit++) {
      crc = (crc & 1) ? ((crc >>> 1) ^ 0xa001) : (crc >>> 1);
    }
  }
  return crc & 0xffff;
}

export function crc16Ccitt(data: Uint8Array, init = 0xffff): number {
  let crc = init & 0xffff;
  for (let i = 0; i < data.length; i++) {
    crc ^= data[i] << 8;
    for (let bit = 0; bit < 8; bit++) {
      crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff;
    }
  }
  return crc & 0xffff;
}

const CRC32_TABLE = (() => {
  const table = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) {
      c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
    }
    table[i] = c >>> 0;
  }
  return table;
})();

export function crc32Ieee(data: Uint8Array): number {
  let crc = 0xffffffff;
  for (let i = 0; i < data.length; i++) {
    crc = CRC32_TABLE[(crc ^ data[i]) & 0xff] ^ (crc >>> 8);
  }
  return (crc ^ 0xffffffff) >>> 0;
}

export function checksumXor8(data: Uint8Array): number {
  let v = 0;
  for (let i = 0; i < data.length; i++) v ^= data[i];
  return v & 0xff;
}

export function checksumSum8(data: Uint8Array): number {
  let v = 0;
  for (let i = 0; i < data.length; i++) v = (v + data[i]) & 0xff;
  return v;
}

export interface EmbeddedChecksums {
  crc8Std: string;
  crc8Maxim: string;
  crc16ModbusBe: string;
  crc16ModbusLe: string;
  crc16CcittFalse: string;
  crc16Xmodem: string;
  crc32Ieee: string;
  xor8: string;
  sum8: string;
}

export function computeEmbeddedChecksums(data: Uint8Array): EmbeddedChecksums {
  const modbus = crc16Modbus(data);
  const modbusHi = ((modbus >>> 8) & 0xff).toString(16).padStart(2, "0").toUpperCase();
  const modbusLo = (modbus & 0xff).toString(16).padStart(2, "0").toUpperCase();
  return {
    crc8Std: crc8(data, 0x07, 0x00, false, false, 0x00).toString(16).padStart(2, "0").toUpperCase(),
    crc8Maxim: crc8(data, 0x31, 0x00, true, true, 0x00).toString(16).padStart(2, "0").toUpperCase(),
    crc16ModbusBe: `${modbusHi} ${modbusLo}`,
    crc16ModbusLe: `${modbusLo} ${modbusHi}`,
    crc16CcittFalse: crc16Ccitt(data, 0xffff).toString(16).padStart(4, "0").toUpperCase(),
    crc16Xmodem: crc16Ccitt(data, 0x0000).toString(16).padStart(4, "0").toUpperCase(),
    crc32Ieee: crc32Ieee(data).toString(16).padStart(8, "0").toUpperCase(),
    xor8: checksumXor8(data).toString(16).padStart(2, "0").toUpperCase(),
    sum8: checksumSum8(data).toString(16).padStart(2, "0").toUpperCase(),
  };
}

// ---------------- WebCrypto Digest & HMAC ----------------
function toBufferSource(bytes: Uint8Array): ArrayBuffer {
  return bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer;
}

export async function digestBytes(
  algo: "SHA-1" | "SHA-256" | "SHA-384" | "SHA-512",
  data: Uint8Array,
): Promise<Uint8Array> {
  const hash = await crypto.subtle.digest(algo, toBufferSource(data));
  return new Uint8Array(hash);
}

export async function hmacBytes(
  algo: "SHA-256" | "SHA-384" | "SHA-512",
  keyBytes: Uint8Array,
  data: Uint8Array,
): Promise<Uint8Array> {
  const key = await crypto.subtle.importKey(
    "raw",
    toBufferSource(keyBytes),
    { name: "HMAC", hash: { name: algo } },
    false,
    ["sign"],
  );
  const sig = await crypto.subtle.sign("HMAC", key, toBufferSource(data));
  return new Uint8Array(sig);
}

// ---------------- WebCrypto AES-GCM / AES-CBC ----------------
export type KeyInputFormat = "utf8" | "hex" | "base64";
export type AesMode = "AES-GCM" | "AES-CBC";
export type CipherEncoding = "base64" | "hex";

export function decodeKeyMaterial(value: string, format: KeyInputFormat): Uint8Array {
  if (format === "hex") return parseHexToBytes(value);
  if (format === "base64") return base64ToBytes(value);
  return utf8ToBytes(value);
}

export function randomBytesHex(len: number): string {
  const buf = new Uint8Array(len);
  crypto.getRandomValues(buf);
  return bytesToHex(buf, "", false);
}

export async function aesEncrypt(params: {
  mode: AesMode;
  plaintext: string;
  keyBytes: Uint8Array;
  ivBytes: Uint8Array;
  aadText?: string;
  outputEncoding: CipherEncoding;
}): Promise<string> {
  const keyLen = params.keyBytes.length;
  if (keyLen !== 16 && keyLen !== 24 && keyLen !== 32) {
    throw new Error(`AES 密钥长度必须是 16 / 24 / 32 字节（当前 ${keyLen} 字节）`);
  }
  const expectedIv = params.mode === "AES-GCM" ? 12 : 16;
  if (params.mode === "AES-CBC" && params.ivBytes.length !== 16) {
    throw new Error(`AES-CBC 的 IV 长度必须是 16 字节（当前 ${params.ivBytes.length} 字节）`);
  }
  if (params.mode === "AES-GCM" && params.ivBytes.length === 0) {
    throw new Error(`AES-GCM 需要提供 Nonce/IV（推荐 ${expectedIv} 字节）`);
  }

  const cryptoKey = await crypto.subtle.importKey(
    "raw",
    toBufferSource(params.keyBytes),
    { name: params.mode },
    false,
    ["encrypt"],
  );
  const algo: AesGcmParams | AesCbcParams =
    params.mode === "AES-GCM"
      ? {
          name: "AES-GCM",
          iv: toBufferSource(params.ivBytes),
          ...(params.aadText ? { additionalData: toBufferSource(utf8ToBytes(params.aadText)) } : {}),
        }
      : { name: "AES-CBC", iv: toBufferSource(params.ivBytes) };

  const encrypted = await crypto.subtle.encrypt(algo, cryptoKey, toBufferSource(utf8ToBytes(params.plaintext)));
  const outBytes = new Uint8Array(encrypted);
  return params.outputEncoding === "hex" ? bytesToHex(outBytes) : bytesToBase64(outBytes, false);
}

export async function aesDecrypt(params: {
  mode: AesMode;
  ciphertext: string;
  inputEncoding: CipherEncoding;
  keyBytes: Uint8Array;
  ivBytes: Uint8Array;
  aadText?: string;
}): Promise<string> {
  const keyLen = params.keyBytes.length;
  if (keyLen !== 16 && keyLen !== 24 && keyLen !== 32) {
    throw new Error(`AES 密钥长度必须是 16 / 24 / 32 字节（当前 ${keyLen} 字节）`);
  }
  if (params.mode === "AES-CBC" && params.ivBytes.length !== 16) {
    throw new Error(`AES-CBC 的 IV 长度必须是 16 字节（当前 ${params.ivBytes.length} 字节）`);
  }
  const cipherBytes = params.inputEncoding === "hex" ? parseHexToBytes(params.ciphertext) : base64ToBytes(params.ciphertext);
  if (cipherBytes.length === 0) throw new Error("密文为空");

  const cryptoKey = await crypto.subtle.importKey(
    "raw",
    toBufferSource(params.keyBytes),
    { name: params.mode },
    false,
    ["decrypt"],
  );
  const algo: AesGcmParams | AesCbcParams =
    params.mode === "AES-GCM"
      ? {
          name: "AES-GCM",
          iv: toBufferSource(params.ivBytes),
          ...(params.aadText ? { additionalData: toBufferSource(utf8ToBytes(params.aadText)) } : {}),
        }
      : { name: "AES-CBC", iv: toBufferSource(params.ivBytes) };

  try {
    const plain = await crypto.subtle.decrypt(algo, cryptoKey, toBufferSource(cipherBytes));
    return bytesToUtf8(new Uint8Array(plain));
  } catch {
    throw new Error("解密失败：密钥、IV、AAD 不匹配，或密文已被篡改");
  }
}

// ---------------- JWT Inspector & HS256/384/512 Verifier/Signer ----------------
export interface DecodedJwt {
  headerRaw: string;
  payloadRaw: string;
  signatureRaw: string;
  header: Record<string, unknown>;
  payload: Record<string, unknown>;
  alg: string;
  expMs?: number;
  iatMs?: number;
  nbfMs?: number;
  isExpired?: boolean;
}

export function decodeJwt(token: string): DecodedJwt {
  const cleaned = token.trim().replace(/^Bearer\s+/i, "");
  const parts = cleaned.split(".");
  if (parts.length !== 3) {
    throw new Error("无效的 JWT 格式（必须由 Header.Payload.Signature 三段组成）");
  }
  const headerText = bytesToUtf8(base64ToBytes(parts[0]));
  const payloadText = bytesToUtf8(base64ToBytes(parts[1]));
  let header: Record<string, unknown>;
  let payload: Record<string, unknown>;
  try {
    header = JSON.parse(headerText);
    payload = JSON.parse(payloadText);
  } catch {
    throw new Error("JWT Header 或 Payload 不是合法的 JSON");
  }

  const alg = typeof header.alg === "string" ? header.alg : "unknown";
  const expMs = typeof payload.exp === "number" ? payload.exp * 1000 : undefined;
  const iatMs = typeof payload.iat === "number" ? payload.iat * 1000 : undefined;
  const nbfMs = typeof payload.nbf === "number" ? payload.nbf * 1000 : undefined;
  const isExpired = expMs !== undefined ? Date.now() > expMs : undefined;

  return {
    headerRaw: parts[0],
    payloadRaw: parts[1],
    signatureRaw: parts[2],
    header,
    payload,
    alg,
    expMs,
    iatMs,
    nbfMs,
    isExpired,
  };
}

function mapJwtHmacAlg(alg: string): "SHA-256" | "SHA-384" | "SHA-512" | null {
  if (alg === "HS256") return "SHA-256";
  if (alg === "HS384") return "SHA-384";
  if (alg === "HS512") return "SHA-512";
  return null;
}

export async function verifyJwtHmac(token: string, secret: string): Promise<{ supported: boolean; valid: boolean; alg: string }> {
  const decoded = decodeJwt(token);
  const hashAlg = mapJwtHmacAlg(decoded.alg);
  if (!hashAlg) return { supported: false, valid: false, alg: decoded.alg };
  const signingInput = utf8ToBytes(`${decoded.headerRaw}.${decoded.payloadRaw}`);
  const expected = await hmacBytes(hashAlg, utf8ToBytes(secret), signingInput);
  const expectedB64 = bytesToBase64(expected, true);
  return { supported: true, valid: expectedB64 === decoded.signatureRaw, alg: decoded.alg };
}

export async function signJwtHmac(
  headerObj: Record<string, unknown>,
  payloadObj: Record<string, unknown>,
  secret: string,
  alg: "HS256" | "HS384" | "HS512" = "HS256",
): Promise<string> {
  const hashAlg = mapJwtHmacAlg(alg)!;
  const h = { ...headerObj, alg, typ: headerObj.typ || "JWT" };
  const headerB64 = bytesToBase64(utf8ToBytes(JSON.stringify(h)), true);
  const payloadB64 = bytesToBase64(utf8ToBytes(JSON.stringify(payloadObj)), true);
  const sig = await hmacBytes(hashAlg, utf8ToBytes(secret), utf8ToBytes(`${headerB64}.${payloadB64}`));
  return `${headerB64}.${payloadB64}.${bytesToBase64(sig, true)}`;
}
