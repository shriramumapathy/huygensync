import { describe, expect, it } from "vitest";

import { RANGE, SLOTS, timingGeometry } from "./timing";

const coords = (d: string) =>
  [...d.matchAll(/[ML](-?[\d.]+),(-?[\d.]+)/g)].map((m) => [Number(m[1]), Number(m[2])] as const);

describe("timing chart", () => {
  it("never draws outside its box, whatever the samples (the line that flickered above the chart)", () => {
    const wild = [0, 2.9, 3.4, -8, 50, -0.2, 1e9, -1e9, 2.7];
    const g = timingGeometry(wild, 320, 96);
    for (const [x, y] of coords(g.line)) {
      expect(x).toBeGreaterThanOrEqual(0);
      expect(x).toBeLessThanOrEqual(320);
      expect(y).toBeGreaterThanOrEqual(4);
      expect(y).toBeLessThanOrEqual(92);
    }
  });

  it("marks each run beyond the range once, on the edge it went past", () => {
    expect(timingGeometry([0, 5, 6, 7, 0], 320, 96).beyond).toHaveLength(1);
    const g = timingGeometry([0, 5, -5, 0], 320, 96);
    expect(g.beyond.map((b) => b.up)).toEqual([true, false]);
    expect(g.beyond[0]!.y).toBe(4);
    expect(g.beyond[1]!.y).toBe(92);
  });

  it("puts the newest sample at the right edge and keeps a fixed step (no rescaling while the minute fills)", () => {
    const a = coords(timingGeometry([0, 0, 0], 320, 96).line);
    const b = coords(timingGeometry([0, 0, 0, 0], 320, 96).line);
    expect(a.at(-1)![0]).toBeCloseTo(320, 0);
    expect(a[1]![0] - a[0]![0]).toBeCloseTo(b[1]![0] - b[0]![0], 5);
  });

  it("the together zone sits at ±1 ms on the scale", () => {
    const g = timingGeometry([], 320, 96);
    expect(g.zone[0]).toBeCloseTo(48 - 44 / RANGE, 5);
    expect(g.zone[1]).toBeCloseTo(48 + 44 / RANGE, 5);
    expect(g.line).toBe("");
  });

  it("a missing sample is a gap, not a line to zero; only the last minute is kept", () => {
    const g = timingGeometry([1, Number.NaN, 1, 1], 320, 96);
    expect(g.line.match(/M/g)).toHaveLength(2);
    expect(coords(timingGeometry(new Array(SLOTS + 50).fill(0), 320, 96).line)).toHaveLength(SLOTS);
  });
});
