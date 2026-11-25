import { describe, expect, it } from "vitest";

import { expire, layout, MAX, next, push, shift, type Toast } from "./toastStack";

const on = { text: "Night mode on", tone: "success" as const, key: "night" };
const off = { text: "Night mode off", tone: "success" as const, key: "night" };

describe("toast stack", () => {
  it("a notice with the same key replaces the toast, keeping its place in the stack's identity", () => {
    let l: Toast[] = push([], on, 0, 1);
    l = push(l, { text: "Saved", tone: "info" }, 100, 2);
    l = push(l, off, 200, 3);
    expect(l.map((t) => t.text)).toEqual(["Night mode off", "Saved"]);
    expect(l[0]!.id).toBe(1);
    expect(l[0]!.version).toBe(1);
  });

  it("without a key, the same words and tone are the same toast", () => {
    let l: Toast[] = push([], { text: "Copied", tone: "success" }, 0, 1);
    l = push(l, { text: "Copied", tone: "success" }, 50, 2);
    expect(l).toHaveLength(1);
    l = push(l, { text: "Copied", tone: "error" }, 60, 3);
    expect(l).toHaveLength(2);
  });

  it("keeps the newest few", () => {
    let l: Toast[] = [];
    for (let i = 0; i < MAX + 3; i++) l = push(l, { text: `n${i}`, tone: "info" }, i, i);
    expect(l).toHaveLength(MAX);
    expect(l[0]!.text).toBe(`n${MAX + 2}`);
  });

  it("each lives 3 s, 6 s with Undo, 8 s for a warning or error", () => {
    let l: Toast[] = push([], { text: "a", tone: "info" }, 0, 1);
    l = push(l, { text: "b", tone: "success", undo: () => {} }, 0, 2);
    l = push(l, { text: "c", tone: "error" }, 0, 3);
    expect(next(l)).toBe(3000);
    expect(expire(l, 3000).map((t) => t.text)).toEqual(["c", "b"]);
    expect(expire(l, 6000).map((t) => t.text)).toEqual(["c"]);
    expect(expire(l, 8000)).toEqual([]);
  });

  it("time held open does not count", () => {
    const l = shift(push([], { text: "a", tone: "info" }, 0, 1), 5000);
    expect(expire(l, 7999)).toHaveLength(1);
    expect(expire(l, 8000)).toHaveLength(0);
  });

  it("collapsed, two peek above the front one; open, they stand one above the other", () => {
    const shut = layout([50, 50, 50, 50], false);
    expect(shut.map((p) => p.y)).toEqual([-0, -9, -18, -18]);
    expect(shut.map((p) => p.shown)).toEqual([true, true, true, false]);
    expect(shut[1]!.scale).toBeLessThan(1);
    // A shorter toast behind is lined up by its top edge with the front one.
    expect(layout([70, 50], false)[1]!.y).toBe(-20 - 9);
    expect(layout([50, 40, 60], true).map((p) => p.y)).toEqual([-0, -58, -106]);
  });
});
