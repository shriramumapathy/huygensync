import { describe, expect, it } from "vitest";

import { labelAt, notchAt, scrollForDrag, thumbGeometry } from "./scrollGeometry";

describe("the drawn scrollbar", () => {
  it("shows nothing when there is nothing to scroll", () => {
    expect(thumbGeometry(0, 800, 800, 700)).toBeNull();
    expect(thumbGeometry(0, 800, 801, 700)).toBeNull();
  });
  it("sizes the thumb by how much is in view, and runs it from the top to the bottom of its track", () => {
    expect(thumbGeometry(0, 500, 1000, 400)).toEqual({ size: 200, offset: 0 });
    expect(thumbGeometry(500, 500, 1000, 400)).toEqual({ size: 200, offset: 200 });
    expect(thumbGeometry(250, 500, 1000, 400)!.offset).toBeCloseTo(100);
  });
  it("keeps a long page's thumb big enough to grab, and in its track when overscrolled", () => {
    expect(thumbGeometry(0, 500, 100000, 400)!.size).toBe(32);
    expect(thumbGeometry(-80, 500, 1000, 400)!.offset).toBe(0);
    expect(thumbGeometry(9999, 500, 1000, 400)!.offset).toBe(200);
  });
  it("dragging the thumb across its free track scrolls the whole way", () => {
    expect(scrollForDrag(200, 500, 1000, 400, 200)).toBe(500);
    expect(scrollForDrag(10, 500, 1000, 400, 400)).toBe(0);
  });
  it("names the part being read and places its notch", () => {
    const marks = [
      { top: -400, label: "Group" },
      { top: 40, label: "Engine" },
      { top: 900, label: "Zones" },
    ];
    expect(labelAt(marks, 80)).toBe("Engine");
    expect(labelAt(marks, -500)).toBe("Group");
    expect(notchAt(500, 2000, 400)).toBe(100);
  });
});
