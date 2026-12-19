// Minimal, standards-compliant ISO/IEC 18004 QR Code (ECC Level M, Byte Mode, Versions 1..12)
// Zero external dependencies; renders a crisp inline SVG data URI or SVG markup.

interface VersionSpec {
  version: number;
  totalCodewords: number;
  ecCodewordsPerBlock: number;
  blocksGroup1: number;
  dataCodewordsGroup1: number;
  blocksGroup2: number;
  dataCodewordsGroup2: number;
  alignmentCenters: number[];
}

// ECC Level M specifications for QR versions 1..12 (supports up to ~287 UTF-8 bytes)
const VERSION_SPECS_M: VersionSpec[] = [
  { version: 1, totalCodewords: 26, ecCodewordsPerBlock: 10, blocksGroup1: 1, dataCodewordsGroup1: 16, blocksGroup2: 0, dataCodewordsGroup2: 0, alignmentCenters: [] },
  { version: 2, totalCodewords: 44, ecCodewordsPerBlock: 16, blocksGroup1: 1, dataCodewordsGroup1: 28, blocksGroup2: 0, dataCodewordsGroup2: 0, alignmentCenters: [6, 18] },
  { version: 3, totalCodewords: 70, ecCodewordsPerBlock: 26, blocksGroup1: 1, dataCodewordsGroup1: 44, blocksGroup2: 0, dataCodewordsGroup2: 0, alignmentCenters: [6, 22] },
  { version: 4, totalCodewords: 100, ecCodewordsPerBlock: 18, blocksGroup1: 2, dataCodewordsGroup1: 32, blocksGroup2: 0, dataCodewordsGroup2: 0, alignmentCenters: [6, 26] },
  { version: 5, totalCodewords: 134, ecCodewordsPerBlock: 24, blocksGroup1: 2, dataCodewordsGroup1: 43, blocksGroup2: 0, dataCodewordsGroup2: 0, alignmentCenters: [6, 30] },
  { version: 6, totalCodewords: 172, ecCodewordsPerBlock: 16, blocksGroup1: 4, dataCodewordsGroup1: 27, blocksGroup2: 0, dataCodewordsGroup2: 0, alignmentCenters: [6, 34] },
  { version: 7, totalCodewords: 196, ecCodewordsPerBlock: 18, blocksGroup1: 4, dataCodewordsGroup1: 31, blocksGroup2: 0, dataCodewordsGroup2: 0, alignmentCenters: [6, 22, 38] },
  { version: 8, totalCodewords: 242, ecCodewordsPerBlock: 22, blocksGroup1: 2, dataCodewordsGroup1: 38, blocksGroup2: 2, dataCodewordsGroup2: 39, alignmentCenters: [6, 24, 42] },
  { version: 9, totalCodewords: 292, ecCodewordsPerBlock: 22, blocksGroup1: 3, dataCodewordsGroup1: 36, blocksGroup2: 2, dataCodewordsGroup2: 37, alignmentCenters: [6, 26, 46] },
  { version: 10, totalCodewords: 346, ecCodewordsPerBlock: 26, blocksGroup1: 4, dataCodewordsGroup1: 43, blocksGroup2: 1, dataCodewordsGroup2: 44, alignmentCenters: [6, 28, 50] },
  { version: 11, totalCodewords: 404, ecCodewordsPerBlock: 30, blocksGroup1: 1, dataCodewordsGroup1: 50, blocksGroup2: 4, dataCodewordsGroup2: 51, alignmentCenters: [6, 30, 54] },
  { version: 12, totalCodewords: 466, ecCodewordsPerBlock: 22, blocksGroup1: 6, dataCodewordsGroup1: 36, blocksGroup2: 2, dataCodewordsGroup2: 37, alignmentCenters: [6, 32, 58] },
];

const GF_EXP = new Uint8Array(512);
const GF_LOG = new Uint8Array(256);
(() => {
  let x = 1;
  for (let i = 0; i < 255; i++) {
    GF_EXP[i] = x;
    GF_LOG[x] = i;
    x <<= 1;
    if (x & 0x100) x ^= 0x11d;
  }
  for (let i = 255; i < 512; i++) {
    GF_EXP[i] = GF_EXP[i - 255];
  }
})();

function gfMul(a: number, b: number): number {
  if (a === 0 || b === 0) return 0;
  return GF_EXP[GF_LOG[a] + GF_LOG[b]];
}

function rsGeneratorPoly(degree: number): Uint8Array {
  let poly = new Uint8Array([1]);
  for (let i = 0; i < degree; i++) {
    const next = new Uint8Array(poly.length + 1);
    const factor = GF_EXP[i];
    for (let j = 0; j < poly.length; j++) {
      next[j] ^= poly[j];
      next[j + 1] ^= gfMul(poly[j], factor);
    }
    poly = next;
  }
  return poly;
}

function rsComputeEcc(data: Uint8Array, ecCount: number): Uint8Array {
  const gen = rsGeneratorPoly(ecCount);
  const rem = new Uint8Array(ecCount);
  for (let i = 0; i < data.length; i++) {
    const factor = data[i] ^ rem[0];
    for (let j = 0; j < ecCount - 1; j++) {
      rem[j] = rem[j + 1];
    }
    rem[ecCount - 1] = 0;
    if (factor !== 0) {
      for (let j = 0; j < ecCount; j++) {
        rem[j] ^= gfMul(gen[j + 1], factor);
      }
    }
  }
  return rem;
}

function chooseVersion(byteLen: number): VersionSpec | null {
  for (const spec of VERSION_SPECS_M) {
    const totalData = spec.blocksGroup1 * spec.dataCodewordsGroup1 + spec.blocksGroup2 * spec.dataCodewordsGroup2;
    const countBits = spec.version >= 10 ? 16 : 8;
    const capacityBytes = Math.floor((totalData * 8 - 4 - countBits) / 8);
    if (byteLen <= capacityBytes) return spec;
  }
  return null;
}

function buildCodewords(bytes: Uint8Array, spec: VersionSpec): Uint8Array {
  const totalData = spec.blocksGroup1 * spec.dataCodewordsGroup1 + spec.blocksGroup2 * spec.dataCodewordsGroup2;
  const bits: number[] = [];
  const pushBits = (val: number, len: number) => {
    for (let i = len - 1; i >= 0; i--) bits.push((val >>> i) & 1);
  };

  // Mode: Byte (0100)
  pushBits(0b0100, 4);
  pushBits(bytes.length, spec.version >= 10 ? 16 : 8);
  for (const b of bytes) pushBits(b, 8);

  const maxBits = totalData * 8;
  const terminator = Math.min(4, maxBits - bits.length);
  for (let i = 0; i < terminator; i++) bits.push(0);
  while (bits.length % 8 !== 0) bits.push(0);

  const dataBytes = new Uint8Array(totalData);
  let byteIdx = 0;
  for (let i = 0; i < bits.length; i += 8) {
    let v = 0;
    for (let b = 0; b < 8; b++) v = (v << 1) | bits[i + b];
    dataBytes[byteIdx++] = v;
  }
  const padBytes = [0xec, 0x11];
  let padIdx = 0;
  while (byteIdx < totalData) {
    dataBytes[byteIdx++] = padBytes[padIdx & 1];
    padIdx++;
  }

  // Split into blocks and compute ECC
  const dataBlocks: Uint8Array[] = [];
  const ecBlocks: Uint8Array[] = [];
  let offset = 0;
  for (let i = 0; i < spec.blocksGroup1; i++) {
    const blk = dataBytes.subarray(offset, offset + spec.dataCodewordsGroup1);
    dataBlocks.push(blk);
    ecBlocks.push(rsComputeEcc(blk, spec.ecCodewordsPerBlock));
    offset += spec.dataCodewordsGroup1;
  }
  for (let i = 0; i < spec.blocksGroup2; i++) {
    const blk = dataBytes.subarray(offset, offset + spec.dataCodewordsGroup2);
    dataBlocks.push(blk);
    ecBlocks.push(rsComputeEcc(blk, spec.ecCodewordsPerBlock));
    offset += spec.dataCodewordsGroup2;
  }

  // Interleave
  const out = new Uint8Array(spec.totalCodewords);
  let outPos = 0;
  const maxDataLen = Math.max(spec.dataCodewordsGroup1, spec.dataCodewordsGroup2);
  for (let col = 0; col < maxDataLen; col++) {
    for (const blk of dataBlocks) {
      if (col < blk.length) out[outPos++] = blk[col];
    }
  }
  for (let col = 0; col < spec.ecCodewordsPerBlock; col++) {
    for (const ec of ecBlocks) {
      out[outPos++] = ec[col];
    }
  }
  return out;
}

function encodeFormatBits(mask: number): number {
  // ECC Level M = 00
  const data = (0b00 << 3) | mask;
  let rem = data << 10;
  for (let i = 4; i >= 0; i--) {
    if (rem & (1 << (i + 10))) rem ^= 0x537 << i;
  }
  return ((data << 10) | rem) ^ 0x5412;
}

function encodeVersionBits(version: number): number {
  let rem = version << 12;
  for (let i = 5; i >= 0; i--) {
    if (rem & (1 << (i + 12))) rem ^= 0x1f25 << i;
  }
  return (version << 12) | rem;
}

function maskCondition(mask: number, r: number, c: number): boolean {
  switch (mask) {
    case 0: return (r + c) % 2 === 0;
    case 1: return r % 2 === 0;
    case 2: return c % 3 === 0;
    case 3: return (r + c) % 3 === 0;
    case 4: return (Math.floor(r / 2) + Math.floor(c / 3)) % 2 === 0;
    case 5: return ((r * c) % 2) + ((r * c) % 3) === 0;
    case 6: return (((r * c) % 2) + ((r * c) % 3)) % 2 === 0;
    case 7: return (((r + c) % 2) + ((r * c) % 3)) % 2 === 0;
    default: return false;
  }
}

function penaltyScore(grid: Uint8Array, size: number): number {
  let score = 0;
  // Rule 1: adjacent modules in row/col
  for (let r = 0; r < size; r++) {
    let run = 1;
    for (let c = 1; c < size; c++) {
      if (grid[r * size + c] === grid[r * size + c - 1]) {
        run++;
      } else {
        if (run >= 5) score += 3 + (run - 5);
        run = 1;
      }
    }
    if (run >= 5) score += 3 + (run - 5);
  }
  for (let c = 0; c < size; c++) {
    let run = 1;
    for (let r = 1; r < size; r++) {
      if (grid[r * size + c] === grid[(r - 1) * size + c]) {
        run++;
      } else {
        if (run >= 5) score += 3 + (run - 5);
        run = 1;
      }
    }
    if (run >= 5) score += 3 + (run - 5);
  }
  // Rule 2: 2x2 blocks
  for (let r = 0; r < size - 1; r++) {
    for (let c = 0; c < size - 1; c++) {
      const v = grid[r * size + c];
      if (v === grid[r * size + c + 1] && v === grid[(r + 1) * size + c] && v === grid[(r + 1) * size + c + 1]) {
        score += 3;
      }
    }
  }
  return score;
}

export function generateQrMatrix(text: string): { size: number; modules: Uint8Array } | null {
  const bytes = new TextEncoder().encode(text);
  const spec = chooseVersion(bytes.length);
  if (!spec) return null;

  const size = spec.version * 4 + 17;
  const codewords = buildCodewords(bytes, spec);
  const isFunction = new Uint8Array(size * size);
  const base = new Uint8Array(size * size);

  const setFn = (r: number, c: number, dark: boolean) => {
    if (r < 0 || c < 0 || r >= size || c >= size) return;
    isFunction[r * size + c] = 1;
    base[r * size + c] = dark ? 1 : 0;
  };

  // Finder patterns + separators
  const drawFinder = (cr: number, cc: number) => {
    for (let dr = -4; dr <= 4; dr++) {
      for (let dc = -4; dc <= 4; dc++) {
        const dist = Math.max(Math.abs(dr), Math.abs(dc));
        setFn(cr + dr, cc + dc, dist !== 2 && dist !== 4);
      }
    }
  };
  drawFinder(3, 3);
  drawFinder(3, size - 4);
  drawFinder(size - 4, 3);

  // Timing patterns
  for (let i = 0; i < size; i++) {
    if (!isFunction[6 * size + i]) setFn(6, i, i % 2 === 0);
    if (!isFunction[i * size + 6]) setFn(i, 6, i % 2 === 0);
  }

  // Alignment patterns
  const centers = spec.alignmentCenters;
  for (const r of centers) {
    for (const c of centers) {
      if ((r <= 8 && c <= 8) || (r <= 8 && c >= size - 9) || (r >= size - 9 && c <= 8)) continue;
      for (let dr = -2; dr <= 2; dr++) {
        for (let dc = -2; dc <= 2; dc++) {
          const dist = Math.max(Math.abs(dr), Math.abs(dc));
          setFn(r + dr, c + dc, dist !== 1);
        }
      }
    }
  }

  // Reserve format info & dark module
  for (let i = 0; i <= 8; i++) {
    if (!isFunction[8 * size + i]) setFn(8, i, false);
    if (!isFunction[i * size + 8]) setFn(i, 8, false);
  }
  for (let i = size - 8; i < size; i++) {
    setFn(8, i, false);
    setFn(i, 8, false);
  }
  setFn(size - 8, 8, true);

  // Version info for >= 7
  if (spec.version >= 7) {
    const vBits = encodeVersionBits(spec.version);
    for (let i = 0; i < 18; i++) {
      const bit = Boolean((vBits >>> i) & 1);
      const a = size - 11 + (i % 3);
      const b = Math.floor(i / 3);
      setFn(b, a, bit);
      setFn(a, b, bit);
    }
  }

  // Place data bits
  let bitIndex = 0;
  const totalBits = codewords.length * 8;
  for (let right = size - 1; right >= 1; right -= 2) {
    if (right === 6) right = 5;
    for (let vert = 0; vert < size; vert++) {
      const upward = ((right + 1) & 2) === 0;
      const r = upward ? size - 1 - vert : vert;
      for (let j = 0; j < 2; j++) {
        const c = right - j;
        if (isFunction[r * size + c]) continue;
        let dark = false;
        if (bitIndex < totalBits) {
          dark = Boolean((codewords[bitIndex >>> 3] >>> (7 - (bitIndex & 7))) & 1);
          bitIndex++;
        }
        base[r * size + c] = dark ? 1 : 0;
      }
    }
  }

  // Try all 8 masks and pick lowest penalty
  let bestGrid = base;
  let bestScore = Number.POSITIVE_INFINITY;
  for (let mask = 0; mask < 8; mask++) {
    const candidate = new Uint8Array(base);
    for (let r = 0; r < size; r++) {
      for (let c = 0; c < size; c++) {
        if (!isFunction[r * size + c] && maskCondition(mask, r, c)) {
          candidate[r * size + c] ^= 1;
        }
      }
    }
    // Write format info (ISO/IEC 18004 Figure 25: bit 14 is MSB, bit 0 is LSB)
    const fmt = encodeFormatBits(mask);
    for (let i = 0; i <= 5; i++) candidate[8 * size + i] = (fmt >>> (14 - i)) & 1;
    candidate[8 * size + 7] = (fmt >>> 8) & 1;
    candidate[8 * size + 8] = (fmt >>> 7) & 1;
    candidate[7 * size + 8] = (fmt >>> 6) & 1;
    for (let i = 0; i <= 5; i++) candidate[(5 - i) * size + 8] = (fmt >>> (5 - i)) & 1;
    for (let i = 0; i < 8; i++) candidate[8 * size + (size - 1 - i)] = (fmt >>> i) & 1;
    for (let i = 0; i < 7; i++) candidate[(size - 1 - i) * size + 8] = (fmt >>> (14 - i)) & 1;

    const score = penaltyScore(candidate, size);
    if (score < bestScore) {
      bestScore = score;
      bestGrid = candidate;
    }
  }

  return { size, modules: bestGrid };
}

export function generateQrSvgDataUrl(text: string, margin = 4): string | null {
  const qr = generateQrMatrix(text);
  if (!qr) return null;
  const full = qr.size + margin * 2;
  const parts: string[] = [];
  for (let r = 0; r < qr.size; r++) {
    for (let c = 0; c < qr.size; c++) {
      if (qr.modules[r * qr.size + c]) {
        parts.push(`M${c + margin},${r + margin}h1v1h-1z`);
      }
    }
  }
  const svg =
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${full} ${full}" shape-rendering="crispEdges">` +
    `<rect width="100%" height="100%" fill="#ffffff"/>` +
    `<path d="${parts.join("")}" fill="#111827"/>` +
    `</svg>`;
  return `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
}
