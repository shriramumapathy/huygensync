// Axes shared by the drawn charts. Pure, so they are unit-tested.
export const F_MIN = 20;
export const F_MAX = 20000;

/** x position of `hz` on a logarithmic axis `width` wide. */
export function xOfHz(hz: number, width: number, lo = F_MIN, hi = F_MAX): number {
  const t = Math.log(Math.min(Math.max(hz, lo), hi) / lo) / Math.log(hi / lo);
  return t * width;
}

export function hzOfX(x: number, width: number, lo = F_MIN, hi = F_MAX): number {
  return lo * Math.pow(hi / lo, Math.min(Math.max(x / width, 0), 1));
}

/** y position of `db` between `top` (y = 0) and `bottom` (y = height). */
export function yOfDb(db: number, height: number, top: number, bottom: number): number {
  const t = (top - Math.min(Math.max(db, bottom), top)) / (top - bottom);
  return t * height;
}

export const GRID_HZ = [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000];

export function hzLabel(hz: number): string {
  return hz >= 1000 ? `${hz / 1000}k` : `${hz}`;
}

/** A dB range that fits the values with a margin, at least `span` dB tall, in steps of 6 dB. */
export function fitRange(values: number[], span = 24): { top: number; bottom: number } {
  const finite = values.filter(Number.isFinite);
  if (!finite.length) return { top: span / 2, bottom: -span / 2 };
  const hi = Math.max(...finite);
  const lo = Math.min(...finite);
  const mid = (hi + lo) / 2;
  const half = Math.max(span / 2, (hi - lo) / 2 + 3);
  return { top: Math.ceil((mid + half) / 6) * 6, bottom: Math.floor((mid - half) / 6) * 6 };
}
