import { describe, expect, it } from "vitest";

import { haloModel, toneFor } from "./halo";

describe("the sync halo", () => {
  it("turns each bead by its error and reads the spread", () => {
    const h = haloModel([
      { id: "a", err: 0.1 },
      { id: "b", err: -0.2 },
      { id: "c", err: 2.5 },
    ]);
    expect(h.spread).toBeCloseTo(2.7, 6);
    expect(h.figure).toBe("2.70");
    expect(h.verdict).toBe("drifting");
    expect(h.beads.map((b) => b.off)).toEqual([false, false, true]); // c is more than 1 ms from the middle
    expect(h.beads[2]!.angleDeg).toBeGreaterThan(30);
    expect(Math.abs(h.beads[0]!.angleDeg)).toBeLessThan(2);
    expect(h.label).toContain("drifting");
  });

  it("never swings a bead past 75° and shows at most six", () => {
    const many = Array.from({ length: 9 }, (_, i) => ({
      id: `s${i}`,
      err: i * 40,
    }));
    const h = haloModel(many);
    expect(h.beads).toHaveLength(6);
    expect(Math.max(...h.beads.map((b) => b.angleDeg))).toBeLessThanOrEqual(75);
    expect(h.verdict).toBe("out");
  });

  it("is calm alone or empty", () => {
    expect(haloModel([]).verdict).toBe("none");
    expect(haloModel([{ id: "a", err: 3 }]).figure).toBe("0.00");
  });

  it("moves from ok to amber to bad", () => {
    expect(toneFor(0.5, "#00ff00", "#ffff00", "#ff0000")).toBe(
      "rgb(0, 255, 0)",
    );
    expect(toneFor(2, "#00ff00", "#ffff00", "#ff0000")).toBe(
      "rgb(128, 255, 0)",
    );
    expect(toneFor(20, "#00ff00", "#ffff00", "#ff0000")).toBe("rgb(255, 0, 0)");
  });
});
