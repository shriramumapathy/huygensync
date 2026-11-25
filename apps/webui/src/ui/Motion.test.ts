import { describe, expect, it } from "vitest";

import { arrivals } from "./Motion";

describe("usePresence arrivals", () => {
  it("the first list that has anything is what was there, not arrivals (no glow on every visit)", () => {
    expect(arrivals([], ["a", "b", "c"], false)).toEqual([]);
  });
  it("after that, a key that joins is an arrival", () => {
    expect(arrivals(["a", "b"], ["a", "b", "c"], true)).toEqual(["c"]);
    expect(arrivals(["a", "b"], ["b"], true)).toEqual([]);
  });
});
