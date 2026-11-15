// The daemon's filters, for drawing: the same RBJ-cookbook designs as core/dsp/biquad_eq.cpp and the same
// Linkwitz-Riley crossover as core/dsp/crossover.cpp, so the curve on the screen is the one that plays.
export type BandType = 'peaking' | 'low_shelf' | 'high_shelf' | 'low_pass' | 'high_pass';

export interface Band {
  type: BandType;
  frequency_hz: number;
  q: number;
  gain_db?: number;
}

export interface Crossover {
  high_pass_hz: number;
  low_pass_hz: number;
  slope_db: number;
}

type Coeffs = [b0: number, b1: number, b2: number, a1: number, a2: number];

export const RATE = 48000;

function prototype(hz: number, q: number, rate: number): [cw: number, alpha: number] {
  const f = Math.min(Math.max(hz, 10), rate * 0.49);
  const w0 = (2 * Math.PI * f) / rate;
  return [Math.cos(w0), Math.sin(w0) / (2 * Math.max(0.05, q))];
}

export function design(b: Band, rate = RATE): Coeffs {
  const [cw, alpha] = prototype(b.frequency_hz, b.q, rate);
  const a = Math.pow(10, (b.gain_db ?? 0) / 40);
  let [b0, b1, b2, a0, a1, a2] = [1, 0, 0, 1, 0, 0];
  switch (b.type) {
    case 'peaking':
      [b0, b1, b2, a0, a1, a2] = [1 + alpha * a, -2 * cw, 1 - alpha * a, 1 + alpha / a, -2 * cw, 1 - alpha / a];
      break;
    case 'low_shelf': {
      const s = 2 * Math.sqrt(a) * alpha;
      b0 = a * (a + 1 - (a - 1) * cw + s);
      b1 = 2 * a * (a - 1 - (a + 1) * cw);
      b2 = a * (a + 1 - (a - 1) * cw - s);
      a0 = a + 1 + (a - 1) * cw + s;
      a1 = -2 * (a - 1 + (a + 1) * cw);
      a2 = a + 1 + (a - 1) * cw - s;
      break;
    }
    case 'high_shelf': {
      const s = 2 * Math.sqrt(a) * alpha;
      b0 = a * (a + 1 + (a - 1) * cw + s);
      b1 = -2 * a * (a - 1 + (a + 1) * cw);
      b2 = a * (a + 1 + (a - 1) * cw - s);
      a0 = a + 1 - (a - 1) * cw + s;
      a1 = 2 * (a - 1 - (a + 1) * cw);
      a2 = a + 1 - (a - 1) * cw - s;
      break;
    }
    case 'low_pass':
      [b0, b1, b2, a0, a1, a2] = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha];
      break;
    case 'high_pass':
      [b0, b1, b2, a0, a1, a2] = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha];
      break;
  }
  return [b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0];
}

export function magnitudeDb([b0, b1, b2, a1, a2]: Coeffs, hz: number, rate = RATE): number {
  const w = (2 * Math.PI * hz) / rate;
  // |b0 + b1 z^-1 + b2 z^-2| / |1 + a1 z^-1 + a2 z^-2| at z = e^{jw}
  const nr = b0 + b1 * Math.cos(w) + b2 * Math.cos(2 * w);
  const ni = -(b1 * Math.sin(w) + b2 * Math.sin(2 * w));
  const dr = 1 + a1 * Math.cos(w) + a2 * Math.cos(2 * w);
  const di = -(a1 * Math.sin(w) + a2 * Math.sin(2 * w));
  const h = Math.sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
  return 20 * Math.log10(Math.max(h, 1e-12));
}

export function eqDb(bands: readonly Band[], hz: number, rate = RATE): number {
  return bands.reduce((sum, b) => sum + magnitudeDb(design(b, rate), hz, rate), 0);
}

export function crossoverDb(x: Crossover | undefined, hz: number, rate = RATE): number {
  if (!x) return 0;
  const qs = x.slope_db === 48 ? [0.541196100146197, 1.3065629648763766] : [0.7071067811865476];
  let db = 0;
  for (let twice = 0; twice < 2; ++twice) {
    for (const q of qs) {
      if (x.high_pass_hz > 0) db += magnitudeDb(design({ type: 'high_pass', frequency_hz: x.high_pass_hz, q }, rate), hz, rate);
      if (x.low_pass_hz > 0) db += magnitudeDb(design({ type: 'low_pass', frequency_hz: x.low_pass_hz, q }, rate), hz, rate);
    }
  }
  return db;
}

/** `n` frequencies from `lo` to `hi`, evenly spaced on a logarithmic axis. */
export function logSpaced(lo: number, hi: number, n: number): number[] {
  return Array.from({ length: n }, (_, i) => lo * Math.pow(hi / lo, n > 1 ? i / (n - 1) : 0));
}
