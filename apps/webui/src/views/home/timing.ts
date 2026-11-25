// The geometry of Home's "Timing, last minute" chart, apart from drawing it.
//
// Every sample has a fixed slot (SLOTS across the width, the newest at the right edge), so a new sample
// slides the line along by one slot instead of stretching it to fit; the chart's first minute no longer
// rescales on every frame. The scale fits ±RANGE ms inside the box with a margin, so nothing is drawn
// outside it. A sample past ±RANGE sits on the edge and is marked, so a large error reads as "beyond",
// not as a flat line pinned somewhere.

export const SLOTS = 120;
export const RANGE = 3; // ms either side

export interface TimingGeometry {
  /** The path of the line, or "" with fewer than two usable samples. */
  line: string;
  /** y of the ±1 ms "together zone" lines. */
  zone: [number, number];
  /** Each run of samples beyond ±RANGE, marked once at its middle, on the edge it went past. */
  beyond: { x: number; y: number; up: boolean }[];
}

export function timingGeometry(samples: number[], w: number, h: number, margin = 4): TimingGeometry {
  const half = (h - 2 * margin) / 2;
  const mid = h / 2;
  const y = (e: number) => mid - (Math.max(-RANGE, Math.min(RANGE, e)) / RANGE) * half;
  const step = w / (SLOTS - 1);
  const pts = samples.slice(-SLOTS);
  const first = SLOTS - pts.length;
  const beyond: TimingGeometry["beyond"] = [];
  let line = "";
  let pen = false;
  let drawn = 0;
  let run: { from: number; to: number; up: boolean } | null = null;
  const endRun = () => {
    if (run) beyond.push({ x: (run.from + run.to) / 2, y: run.up ? margin : h - margin, up: run.up });
    run = null;
  };
  pts.forEach((e, i) => {
    if (!Number.isFinite(e)) {
      pen = false; // a gap, not a jump to zero
      endRun();
      return;
    }
    const x = (first + i) * step;
    const py = y(e);
    const out = Math.abs(e) > RANGE ? e > 0 : null;
    if (out === null || (run && run.up !== out)) endRun();
    if (out !== null) {
      if (run) run.to = x;
      else run = { from: x, to: x, up: out };
    }
    line += `${pen ? "L" : "M"}${x.toFixed(1)},${py.toFixed(1)}`;
    pen = true;
    drawn += 1;
  });
  endRun();
  return { line: drawn >= 2 ? line : "", zone: [y(1), y(-1)], beyond };
}
