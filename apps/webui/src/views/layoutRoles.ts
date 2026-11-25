// Which role each output gets for a layout: the daemon's own rule (core/dsp/layout.cpp layout_roles),
// mirrored so the Layout card can show a layout on the plan before it is applied, and say which layout
// the group is in now. The tests hold the two to the same cases.

export type LayoutName = "stereo" | "party" | "pair" | "stereo_sub" | "pair_sub" | "3.0" | "3.1" | "5.0" | "5.1";

const FIVE = ["front_left", "front_right", "front_centre", "rear_left", "rear_right"];

export const hasSub = (l: LayoutName) => l === "stereo_sub" || l === "pair_sub" || l === "3.1" || l === "5.1";
const surround = (l: LayoutName) => l === "3.0" || l === "3.1" || l === "5.0" || l === "5.1";

/** The role of each of `n` outputs, in group order; `sub` is the index of the sub (when the layout has one). */
export function layoutRoles(layout: LayoutName, n: number, sub = n - 1): string[] {
  const roles = new Array<string>(n).fill("full");
  if (n === 0) return roles;
  const pair = layout === "pair" || layout === "pair_sub";
  const subAt = hasSub(layout) ? Math.min(Math.max(0, sub), n - 1) : n;
  const five = layout === "5.0" || layout === "5.1";
  let side = 0;
  let placed = 0;
  for (let i = 0; i < n; i++) {
    if (i === subAt) roles[i] = "sub";
    else if (surround(layout)) {
      const places = five ? 5 : 3;
      if (placed < places) roles[i] = FIVE[placed]!;
      else {
        const left = (placed - places) % 2 === 0;
        roles[i] = five ? (left ? "rear_left" : "rear_right") : left ? "front_left" : "front_right";
      }
      placed++;
    } else if (layout === "party") roles[i] = "centre";
    else if (pair) roles[i] = side++ % 2 === 0 ? "left" : "right";
  }
  return roles;
}

const ALL: LayoutName[] = ["stereo", "party", "pair", "stereo_sub", "pair_sub", "3.0", "3.1", "5.0", "5.1"];

/** The layout the roles are, with where its sub is; null when they are no layout (set one by one). */
export function layoutOf(roles: string[]): { layout: LayoutName; sub: number } | null {
  if (!roles.length) return null;
  for (const layout of ALL) {
    const places = hasSub(layout) ? roles.length : 1;
    for (let sub = 0; sub < places; sub++) {
      const want = layoutRoles(layout, roles.length, sub);
      if (want.every((r, i) => r === roles[i])) return { layout, sub };
    }
  }
  return null;
}
