// The sync halo's numbers, from the "App, every screen" board: no drawing here, so the tests can read them.
// Each speaker (up to six) is a bead on its own ring, turned by its sync error (75° · tanh(err / 4 ms), so
// a few ms already swing far and larger errors never wrap round); the halo's tone follows the spread
// between the speakers: the ok tone up to 1 ms, toward amber up to 3 ms, toward bad up to 8 ms.

export interface Bead {
  id: string;
  angleDeg: number;
  off: boolean; // more than 1 ms from the middle speaker: drawn in the tone, with a ripple
  busy: boolean; // measuring
}

export interface HaloModel {
  spread: number;
  figure: string; // "0.43"
  verdict: "none" | "alone" | "together" | "drifting" | "out";
  beads: Bead[];
  label: string;
}

export function haloModel(
  errors: { id: string; err: number }[],
  busyId?: string,
): HaloModel {
  const shown = errors.slice(0, 6);
  const vals = shown.map((e) => e.err);
  const n = vals.length;
  const spread = n < 2 ? 0 : Math.max(...vals) - Math.min(...vals);
  const sorted = [...vals].sort((a, b) => a - b);
  const mid = n ? sorted[Math.floor(n / 2)]! : 0;
  const beads = shown.map((e) => ({
    id: e.id,
    angleDeg: Math.round(75 * Math.tanh(e.err / 4) * 100) / 100,
    off: Math.abs(e.err - mid) > 1,
    busy: e.id === busyId,
  }));
  const verdict =
    n === 0
      ? "none"
      : n === 1
        ? "alone"
        : spread <= 1
          ? "together"
          : spread <= 3
            ? "drifting"
            : "out";
  const figure =
    n < 2 ? "0.00" : spread < 10 ? spread.toFixed(2) : spread.toFixed(1);
  const words =
    verdict === "together"
      ? "all inside the together zone"
      : verdict === "drifting"
        ? "drifting"
        : "out of sync";
  const label =
    n < 2
      ? `${n} ${n === 1 ? "speaker" : "speakers"}`
      : `${n} speakers, ${figure} ms apart, ${words}`;
  return { spread, figure, verdict, beads, label };
}

function hex(c: string): [number, number, number] {
  const m = /^#([0-9a-f]{6})$/i.exec(c.trim());
  if (!m) return [128, 128, 128];
  const n = parseInt(m[1]!, 16);
  return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
}

/** The halo's tone for a spread: ok, then toward amber by 3 ms, then toward bad by 8 ms. */
export function toneFor(
  spread: number,
  ok: string,
  amber: string,
  bad: string,
): string {
  const mix = (a: string, b: string, k: number) => {
    const [x, y] = [hex(a), hex(b)];
    const t = Math.max(0, Math.min(1, k));
    return `rgb(${x.map((v, i) => Math.round(v + (y[i]! - v) * t)).join(", ")})`;
  };
  if (spread <= 1) return mix(ok, ok, 0);
  if (spread <= 3) return mix(ok, amber, (spread - 1) / 2);
  return mix(amber, bad, (spread - 3) / 5);
}
