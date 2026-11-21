import { describe, expect, it } from "vitest";

import { place } from "./positions";

describe("speaker positions", () => {
  it("puts the fronts ahead at 30°, the centre straight ahead and the rears behind", () => {
    const p = place([
      { id: "a", role: "front_left" },
      { id: "b", role: "front_right" },
      { id: "c", role: "front_centre" },
      { id: "d", role: "rear_left" },
      { id: "e", role: "rear_right" },
      { id: "f", role: "sub" },
    ]);
    expect(p[0]!.x).toBeLessThan(0);
    expect(p[0]!.y).toBeLessThan(0);
    expect(p[1]!.x).toBeCloseTo(-p[0]!.x, 3);
    expect(p[2]!.x).toBe(0);
    expect(p[3]!.y).toBeGreaterThan(0);
    expect(p[4]!.x).toBeGreaterThan(0);
    expect(p[5]!.role).toBe("sub");
  });

  it("spreads speakers that share a role", () => {
    const p = place([
      { id: "a", role: "full" },
      { id: "b", role: "full" },
      { id: "c", role: "full" },
    ]);
    expect(new Set(p.map((s) => s.x)).size).toBe(3);
  });
});
