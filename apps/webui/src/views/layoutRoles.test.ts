import { describe, expect, it } from "vitest";

import { layoutOf, layoutRoles } from "./layoutRoles";

// The same cases as the daemon's layout_roles (core/dsp/layout.cpp).
describe("layout roles, as the daemon gives them", () => {
  it("stereo keeps every output full range; party is all centre", () => {
    expect(layoutRoles("stereo", 3)).toEqual(["full", "full", "full"]);
    expect(layoutRoles("party", 2)).toEqual(["centre", "centre"]);
  });
  it("a pair alternates left and right, around a sub", () => {
    expect(layoutRoles("pair", 3)).toEqual(["left", "right", "left"]);
    expect(layoutRoles("pair_sub", 3, 1)).toEqual(["left", "sub", "right"]);
    expect(layoutRoles("stereo_sub", 2)).toEqual(["full", "sub"]);
  });
  it("surround fills the front three, then the rears; extras repeat the last pair", () => {
    expect(layoutRoles("3.0", 4)).toEqual(["front_left", "front_right", "front_centre", "front_left"]);
    expect(layoutRoles("5.1", 6)).toEqual(["front_left", "front_right", "front_centre", "rear_left", "rear_right", "sub"]);
    expect(layoutRoles("5.0", 7).slice(5)).toEqual(["rear_left", "rear_right"]);
  });
  it("tells the layout back from the roles, with its sub", () => {
    expect(layoutOf(["left", "sub", "right"])).toEqual({ layout: "pair_sub", sub: 1 });
    expect(layoutOf(["full", "full"])?.layout).toBe("stereo");
    expect(layoutOf(["left", "centre"])).toBeNull();
    expect(layoutOf([])).toBeNull();
  });
});
