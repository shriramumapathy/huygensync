import { describe, expect, it } from "vitest";
import { SPANS, clampCenter, fitSpan, formatMs, msPerPx, niceStep, ticks, xOf, zoom } from "./scale";

describe("latency map scale", () => {
  it("rounds steps to 1, 2 or 5 times a power of ten", () => {
    expect(niceStep(0.37)).toBe(0.5);
    expect(niceStep(1)).toBe(1);
    expect(niceStep(1.2)).toBe(2);
    expect(niceStep(3)).toBe(5);
    expect(niceStep(7)).toBe(10);
    expect(niceStep(450)).toBe(500);
  });

  it("puts the centre in the middle and the edges at 0 and 100 %", () => {
    expect(xOf(0, 0, 20)).toBe(50);
    expect(xOf(-20, 0, 20)).toBe(0);
    expect(xOf(20, 0, 20)).toBe(100);
    expect(xOf(30, 0, 20)).toBeGreaterThan(100);
  });

  it("converts a drag to milliseconds by the span in view", () => {
    expect(msPerPx(20, 400)).toBeCloseTo(0.1);
    expect(msPerPx(2000, 400)).toBe(10);
    expect(msPerPx(20, 0)).toBe(0);
  });

  it("draws round, evenly spaced ticks at every zoom", () => {
    for (const span of SPANS) {
      const t = ticks(0, span);
      expect(t.length).toBeGreaterThanOrEqual(7);
      expect(t.length).toBeLessThanOrEqual(11);
      expect(t.some((x) => x.ms === 0 && x.label === "0")).toBe(true);
      const gaps = t.slice(1).map((x, i) => x.ms - t[i]!.ms);
      gaps.forEach((g) => expect(g).toBeCloseTo(gaps[0]!));
      t.forEach((x) => {
        expect(x.x).toBeGreaterThanOrEqual(-1e-6);
        expect(x.x).toBeLessThanOrEqual(100 + 1e-6);
      });
    }
    expect(ticks(0, 2).find((x) => x.ms === 0.5)?.label).toBe("+0.5");
    expect(ticks(0, 2000).find((x) => x.ms === -1000)?.label).toBe("−1 s");
  });

  it("follows the view when it is moved off centre", () => {
    const t = ticks(200, 50);
    expect(t[0]!.ms).toBeGreaterThanOrEqual(150);
    expect(t[t.length - 1]!.ms).toBeLessThanOrEqual(250);
  });

  it("fits every value with room at the edges, up to ±2 s", () => {
    expect(fitSpan([0.4, -1.1])).toBe(2);
    expect(fitSpan([6, -3])).toBe(10);
    expect(fitSpan([240, 12])).toBe(500);
    expect(fitSpan([5000])).toBe(2000);
    expect(fitSpan([])).toBe(2);
  });

  it("zooms one step at a time and stops at the ends", () => {
    expect(zoom(20, true)).toBe(10);
    expect(zoom(20, false)).toBe(50);
    expect(zoom(2, true)).toBe(2);
    expect(zoom(2000, false)).toBe(2000);
  });

  it("keeps the view inside ±2 s", () => {
    expect(clampCenter(5000, 500)).toBe(1500);
    expect(clampCenter(-5000, 500)).toBe(-1500);
    expect(clampCenter(10, 20)).toBe(10);
  });

  it("writes figures the way the screen shows them", () => {
    expect(formatMs(1.5)).toBe("+1.5 ms");
    expect(formatMs(-3.25)).toBe("−3.3 ms");
    expect(formatMs(0.01)).toBe("0.0 ms");
    expect(formatMs(214.6, false)).toBe("215 ms");
    expect(formatMs(1500)).toBe("+1.5 s");
  });
});
