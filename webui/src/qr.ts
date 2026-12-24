// Minimal QR code encoder (byte mode, ECC level M, versions 1-10, mask 0).
// ~180 lines instead of a dependency; enough for a URL of up to 180 bytes.
// Returns a matrix of booleans (true = dark) plus the version.

const EC = [0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26]; // ec codewords per block
// [number of blocks, data codewords per block] per group
const BLOCKS: [number, number][][] = [
  [],
  [[1, 16]],
  [[1, 28]],
  [[1, 44]],
  [[2, 32]],
  [[2, 43]],
  [[4, 27]],
  [[4, 31]],
  [[2, 38], [2, 39]],
  [[3, 36], [2, 37]],
  [[4, 43], [1, 44]],
];
const CAP = [0, 14, 26, 42, 62, 84, 106, 122, 152, 180, 213]; // byte capacity at level M
const ALIGN = [[], [], [6, 18], [6, 22], [6, 26], [6, 30], [6, 34], [6, 22, 38], [6, 24, 42], [6, 26, 46], [6, 28, 50]];

// GF(256), poly 0x11D
const EXP = new Uint8Array(512);
const LOG = new Uint8Array(256);
{
  let x = 1;
  for (let i = 0; i < 255; i++) {
    EXP[i] = x;
    LOG[x] = i;
    x <<= 1;
    if (x & 0x100) x ^= 0x11d;
  }
  for (let i = 255; i < 512; i++) EXP[i] = EXP[i - 255];
}
const mul = (a: number, b: number) => (a && b ? EXP[LOG[a] + LOG[b]] : 0);

function rs(data: Uint8Array, ec: number): Uint8Array {
  // generator polynomial = prod (x - a^i)
  let gen = [1];
  for (let i = 0; i < ec; i++) {
    const next = new Array(gen.length + 1).fill(0);
    for (let j = 0; j < gen.length; j++) {
      next[j] ^= gen[j];
      next[j + 1] ^= mul(gen[j], EXP[i]);
    }
    gen = next;
  }
  const rem = new Uint8Array(ec);
  for (const d of data) {
    const f = d ^ rem[0];
    rem.copyWithin(0, 1);
    rem[ec - 1] = 0;
    if (f) for (let j = 0; j < ec; j++) rem[j] ^= mul(gen[j + 1], f);
  }
  return rem;
}

function mask0(r: number, c: number): boolean {
  return (r + c) % 2 === 0;
}

export function qrEncode(text: string, minVersion = 0): { size: number; version: number; get(r: number, c: number): boolean } {
  const bytes = new TextEncoder().encode(text);
  let version = 0;
  for (let v = Math.max(1, minVersion); v <= 10; v++) {
    if (bytes.length <= CAP[v]) {
      version = v;
      break;
    }
  }
  if (!version) throw new Error('text too long for QR (max 180 bytes)');

  // --- bit buffer
  const bits: number[] = [];
  const push = (val: number, n: number) => {
    for (let i = n - 1; i >= 0; i--) bits.push((val >> i) & 1);
  };
  push(4, 4); // byte mode
  push(bytes.length, version < 10 ? 8 : 16);
  for (const b of bytes) push(b, 8);
  const totalData = BLOCKS[version].reduce((s, [n, d]) => s + n * d, 0);
  push(0, Math.min(4, totalData * 8 - bits.length));
  while (bits.length % 8) bits.push(0);
  const data: number[] = [];
  for (let i = 0; i < bits.length; i += 8) data.push((bits[i] << 7) | (bits[i + 1] << 6) | (bits[i + 2] << 5) | (bits[i + 3] << 4) | (bits[i + 4] << 3) | (bits[i + 5] << 2) | (bits[i + 6] << 1) | bits[i + 7]);
  for (let p = 0; data.length < totalData; p++) data.push(p % 2 ? 0x11 : 0xec);

  // --- blocks, interleave
  const ecLen = EC[version];
  const dataBlocks: Uint8Array[] = [];
  const ecBlocks: Uint8Array[] = [];
  let off = 0;
  for (const [count, len] of BLOCKS[version]) {
    for (let i = 0; i < count; i++) {
      const b = Uint8Array.from(data.slice(off, off + len));
      off += len;
      dataBlocks.push(b);
      ecBlocks.push(rs(b, ecLen));
    }
  }
  const all: number[] = [];
  const maxLen = Math.max(...dataBlocks.map((b) => b.length));
  for (let i = 0; i < maxLen; i++) for (const b of dataBlocks) if (i < b.length) all.push(b[i]);
  for (let i = 0; i < ecLen; i++) for (const b of ecBlocks) all.push(b[i]);

  // --- matrix
  const n = version * 4 + 17;
  const m: (boolean | null)[][] = Array.from({ length: n }, () => new Array<boolean | null>(n).fill(null));
  const set = (r: number, c: number, v: boolean) => {
    m[r][c] = v;
  };
  const finder = (r0: number, c0: number) => {
    for (let r = -1; r <= 7; r++) {
      for (let c = -1; c <= 7; c++) {
        const rr = r0 + r;
        const cc = c0 + c;
        if (rr < 0 || rr >= n || cc < 0 || cc >= n) continue;
        const d = Math.max(Math.abs(r - 3), Math.abs(c - 3));
        set(rr, cc, r >= 0 && r <= 6 && c >= 0 && c <= 6 && d !== 2 && d !== 4);
      }
    }
  };
  finder(0, 0);
  finder(0, n - 7);
  finder(n - 7, 0);
  for (let i = 8; i < n - 8; i++) {
    set(6, i, i % 2 === 0);
    set(i, 6, i % 2 === 0);
  }
  const ap = ALIGN[version];
  for (const r of ap) {
    for (const c of ap) {
      const last = ap[ap.length - 1];
      // the three corners overlap finders; everything else is drawn (even on the timing line)
      if ((r === 6 && (c === 6 || c === last)) || (r === last && c === 6)) continue;
      for (let dr = -2; dr <= 2; dr++) {
        for (let dc = -2; dc <= 2; dc++) {
          const d = Math.max(Math.abs(dr), Math.abs(dc));
          set(r + dr, c + dc, d !== 1);
        }
      }
    }
  }
  set(n - 8, 8, true); // dark module

  // format info: level M (00) + mask 0
  let fmt = 0 << 3;
  let rem = fmt << 10;
  for (let i = 14; i >= 10; i--) if ((rem >> i) & 1) rem ^= 0x537 << (i - 10);
  fmt = ((fmt << 10) | rem) ^ 0x5412;
  for (let i = 0; i < 15; i++) {
    const v = ((fmt >> i) & 1) === 1;
    if (i < 6) set(i, 8, v);
    else if (i < 8) set(i + 1, 8, v);
    else set(n - 15 + i, 8, v);
    if (i < 8) set(8, n - i - 1, v);
    else if (i < 9) set(8, 15 - i, v);
    else set(8, 15 - i - 1, v);
  }
  if (version >= 7) {
    let v = version << 12;
    for (let i = 17; i >= 12; i--) if ((v >> i) & 1) v ^= 0x1f25 << (i - 12);
    v = (version << 12) | (v & 0xfff);
    for (let i = 0; i < 18; i++) {
      const b = ((v >> i) & 1) === 1;
      const r = Math.floor(i / 3);
      const c = i % 3;
      set(r, n - 11 + c, b);
      set(n - 11 + c, r, b);
    }
  }

  // data
  let bi = 0;
  let bit = 7;
  let inc = -1;
  let row = n - 1;
  for (let col = n - 1; col > 0; col -= 2) {
    if (col === 6) col--;
    for (;;) {
      for (let c = 0; c < 2; c++) {
        const cc = col - c;
        if (m[row][cc] !== null) continue;
        let dark = bi < all.length && ((all[bi] >> bit) & 1) === 1;
        if (mask0(row, cc)) dark = !dark;
        set(row, cc, dark);
        if (--bit < 0) {
          bit = 7;
          bi++;
        }
      }
      row += inc;
      if (row < 0 || row >= n) {
        row -= inc;
        inc = -inc;
        break;
      }
    }
  }

  return {
    size: n,
    version,
    get: (r: number, c: number) => m[r][c] === true,
  };
}
