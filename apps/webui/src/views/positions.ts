// Where each speaker should stand for its role (P26), as seen from above with the listener in the middle
// and the screen at the top: the angles of the usual surround layouts (fronts at 30°, rears at 110°).

export interface Placed {
  id: string;
  role: string;
  x: number; // -1 (left) .. 1 (right)
  y: number; // -1 (front) .. 1 (behind)
}

const ANGLE: Record<string, number> = {
  front_left: -30,
  front_right: 30,
  front_centre: 0,
  rear_left: -110,
  rear_right: 110,
  left: -30,
  right: 30,
  centre: 0,
  full: 0,
};

/** Speakers in group order with their roles. Several with one role are spread a little apart; a sub sits
 *  in front, off to the right, where it is usually put. */
export function place(speakers: { id: string; role: string }[]): Placed[] {
  const seen: Record<string, number> = {};
  return speakers.map(({ id, role }) => {
    const n = (seen[role] = (seen[role] ?? -1) + 1);
    if (role === "sub") return { id, role, x: 0.45 + 0.12 * n, y: -0.75 };
    const base = ANGLE[role] ?? 0;
    // Full-range speakers (stereo, party) fan out across the front; others nudge 12° per extra one.
    const a =
      ((role === "full" || role === "centre"
        ? base + (n % 2 ? 1 : -1) * Math.ceil(n / 2) * 20
        : base + n * 12) *
        Math.PI) /
      180;
    const r = 0.8;
    return {
      id,
      role,
      x: Math.round(r * Math.sin(a) * 1000) / 1000,
      y: Math.round(-r * Math.cos(a) * 1000) / 1000,
    };
  });
}
