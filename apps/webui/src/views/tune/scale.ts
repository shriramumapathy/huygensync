// The latency map's scale: how many milliseconds either side of the centre are in view, where a value
// sits across the lane (0 to 100 %), and which ticks to draw. Steps run 1, 2, 5 times a power of ten, so
// the labels stay round at every zoom, from ±2 ms (a tenth of a millisecond is about five samples at
// 48 kHz) to ±2 s (a whole Bluetooth group before alignment).

/** The half-widths the view can show, narrowest first. */
export const SPANS = [2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000] as const;
/** What a trim can be, either side (the daemon's sync::kMaxTrim). */
export const MAX_TRIM_MS = 500;
/** What a lag can be (output.set_latency). */
export const MAX_LAG_MS = 2000;

export interface Tick {
  ms: number;
  /** Across the lane, 0 to 100. */
  x: number;
  label: string;
  major: boolean;
}

/** The round step (1, 2 or 5 times a power of ten) nearest above `raw`. */
export function niceStep(raw: number): number {
  if (!(raw > 0)) return 1;
  const p = Math.pow(10, Math.floor(Math.log10(raw)));
  const m = raw / p;
  return (m <= 1 ? 1 : m <= 2 ? 2 : m <= 5 ? 5 : 10) * p;
}

/** Where `ms` sits across a lane showing `center ± span`, in percent (outside 0..100 when out of view). */
export function xOf(ms: number, center: number, span: number): number {
  return ((ms - center) / (2 * span) + 0.5) * 100;
}

/** How many milliseconds a drag of `px` pixels across a lane `width` pixels wide is worth. */
export function msPerPx(span: number, width: number): number {
  return width > 0 ? (2 * span) / width : 0;
}

export function formatMs(ms: number, signed = true): string {
  const a = Math.abs(ms);
  const sign = !signed || a < 0.05 ? "" : ms > 0 ? "+" : "−";
  if (a >= 1000) return `${sign}${Number((a / 1000).toFixed(2))} s`;
  return `${sign}${a >= 100 ? a.toFixed(0) : a.toFixed(1)} ms`;
}

/** Nine to eleven ticks across the view; every other one is major and carries its unit. */
export function ticks(center: number, span: number): Tick[] {
  const step = niceStep((2 * span) / 10);
  const out: Tick[] = [];
  const first = Math.ceil((center - span) / step - 1e-9);
  for (let i = first; i * step <= center + span + 1e-9; ++i) {
    const ms = Number((i * step).toFixed(6));
    const major = i % 2 === 0;
    const a = Math.abs(ms);
    const text = a >= 1000 ? `${Number((a / 1000).toFixed(3))} s` : step < 1 ? a.toFixed(1) : String(Math.round(a));
    const label = ms === 0 ? "0" : `${ms > 0 ? "+" : "−"}${text}${major && a < 1000 ? " ms" : ""}`;
    out.push({ ms, x: xOf(ms, center, span), label, major });
  }
  return out;
}

/** The narrowest span that shows every value with a little room at the edges. */
export function fitSpan(values: number[]): number {
  const m = Math.max(0, ...values.map((v) => Math.abs(v)));
  return SPANS.find((s) => s >= m * 1.25) ?? SPANS[SPANS.length - 1]!;
}

export function zoom(span: number, inwards: boolean): number {
  const i = SPANS.indexOf(span as (typeof SPANS)[number]);
  const at = i < 0 ? SPANS.findIndex((s) => s >= span) : i;
  const next = inwards ? at - 1 : at + 1;
  return SPANS[Math.max(0, Math.min(SPANS.length - 1, next))]!;
}

/** Keeps the view inside the ±2 s the map can show at all. */
export function clampCenter(center: number, span: number): number {
  const edge = MAX_LAG_MS - span;
  return Math.max(-edge, Math.min(edge, center));
}
