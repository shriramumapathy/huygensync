import { describe, expect, it } from "vitest";
import { INTRO_S, PERIOD_S, frames, markText, markTree, phaseGap, pose, type MarkNode } from "./mark";

const colors = { ink: "#fff", accent: "#dcc7a2" };
const all = (n: MarkNode): MarkNode[] => [n, ...(n.children ?? []).flatMap(all)];

describe("the mark", () => {
  it("starts nearly opposite and is in step by the end of the intro", () => {
    expect(phaseGap(0)).toBeCloseTo(2.4, 5);
    let last = Infinity;
    for (let t = 0; t <= INTRO_S; t += 0.1) {
      expect(phaseGap(t)).toBeLessThanOrEqual(last);
      last = phaseGap(t);
    }
    expect(phaseGap(INTRO_S - 1e-9)).toBeLessThan(0.01);
  });

  it("joins the loop without a jump, and the loop repeats exactly", () => {
    const a = pose(INTRO_S - 1e-6);
    const b = pose(INTRO_S);
    expect(Math.abs(a.left - b.left)).toBeLessThan(0.05);
    expect(Math.abs(a.right - b.right)).toBeLessThan(0.05);
    expect(Math.abs(a.echo - b.echo)).toBeLessThan(0.02);
    const c = pose(INTRO_S + PERIOD_S);
    expect(c.left).toBeCloseTo(b.left, 6);
    expect(c.echo).toBeCloseTo(b.echo, 6);
  });

  it("never lets the bobs touch, even swinging towards each other", () => {
    const rad = (d: number) => (d * Math.PI) / 180;
    for (let t = 0; t < INTRO_S + PERIOD_S; t += 0.01) {
      const p = pose(t);
      const lx = 18 - 39 * Math.sin(rad(p.left));
      const rx = 46 - 39 * Math.sin(rad(p.right));
      expect(rx - lx).toBeGreaterThan(2 * 8.2);
    }
  });

  it("keeps the crossbar's ends on the rods", () => {
    for (const t of [0, 0.7, 1.9, 4, 6]) {
      const p = pose(t);
      const [lx, ly, rx, ry] = p.beam;
      expect(Math.hypot(lx - 18, ly - 8)).toBeCloseTo(17, 6);
      expect(Math.hypot(rx - 46, ry - 8)).toBeCloseTo(17, 6);
      // On the rod's line: the angle from the pivot matches the pendulum's.
      expect((Math.atan2(18 - lx, ly - 8) * 180) / Math.PI).toBeCloseTo(p.left, 6);
    }
  });

  it("gives each animation frames with the same commands, so they can be tweened", () => {
    const tree = markTree({ colors, motion: "intro" });
    const anims = all(tree).filter((n) => n.tag === "animate" && n.attrs.attributeName === "d");
    expect(anims.length).toBe(4); // two waves, intro and loop each
    for (const a of anims) {
      const shapes = String(a.attrs.values)
        .split(";")
        .map((d) => d.replace(/[-\d.]+/g, "#"));
      expect(new Set(shapes).size).toBe(1);
    }
    expect(frames(0, INTRO_S).length).toBe(Math.round(INTRO_S * 24) + 1);
  });

  it("draws still with no animation at all", () => {
    const text = markText(markTree({ colors, motion: "still" }));
    expect(text).not.toContain("<animate");
    expect(text).toContain('viewBox="0 0 64 64"');
  });

  it("loops from the start when there is no intro", () => {
    const tree = markTree({ colors, motion: "loop" });
    const begins = all(tree)
      .filter((n) => n.tag.startsWith("animate"))
      .map((n) => n.attrs.begin);
    expect(new Set(begins)).toEqual(new Set(["0s"]));
  });
});
