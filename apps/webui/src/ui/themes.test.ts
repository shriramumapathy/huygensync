import { describe, expect, it } from "vitest";

import { ACCENTS, ACCENT_IDS, cssVar, resolveMode, systemTones, theme } from "./themes";

type Rgb = [number, number, number];

function parse(c: string): { rgb: Rgb; a: number } {
  const hex = /^#([0-9a-f]{6})$/i.exec(c);
  if (hex) {
    const n = parseInt(hex[1]!, 16);
    return { rgb: [(n >> 16) & 255, (n >> 8) & 255, n & 255], a: 1 };
  }
  const m = /^rgba?\(([^)]+)\)$/.exec(c);
  if (!m) throw new Error(`not a colour: ${c}`);
  const p = m[1]!.split(",").map((x) => parseFloat(x));
  return { rgb: [p[0]!, p[1]!, p[2]!], a: p[3] ?? 1 };
}

// `top` laid over the opaque `under`.
function over(top: string, under: Rgb): Rgb {
  const { rgb, a } = parse(top);
  return [0, 1, 2].map((i) => rgb[i]! * a + under[i]! * (1 - a)) as Rgb;
}

function luminance([r, g, b]: Rgb): number {
  const lin = (v: number) => {
    const s = v / 255;
    return s <= 0.03928 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4;
  };
  return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
}

function contrast(a: Rgb, b: Rgb): number {
  const [x, y] = [luminance(a), luminance(b)].sort((p, q) => q - p);
  return (x! + 0.05) / (y! + 0.05);
}

describe("the look from the design canvas", () => {
  for (const mode of ["dark", "light"] as const) {
    for (const accent of ACCENT_IDS) {
      for (const frost of [0, 100]) {
        const t = theme(mode, accent, frost);
        const v = t.vars as Record<string, string>;
        const name = `${mode} ${accent} frost ${frost}`;
        // Cards over both extremes of the wallpaper: its base and its strongest tint.
        for (const under of [t.wallBase, t.wallPeak]) {
          const card = over(v.regular!, parse(under).rgb);
          const chrome = over(v.thick!, parse(under).rgb);
          it(`${name}: text on a card passes AA over ${under}`, () => {
            for (const k of [
              "ink",
              "ink2",
              "ink3",
              "ok",
              "warn",
              "bad",
            ] as const) {
              expect(
                contrast(over(v[k]!, card), card),
                `${k} ${v[k]}`,
              ).toBeGreaterThanOrEqual(4.5);
            }
          });
          it(`${name}: text on the sidebar passes AA over ${under}`, () => {
            for (const k of ["ink", "ink2", "ink3"] as const) {
              expect(
                contrast(over(v[k]!, chrome), chrome),
                `${k} ${v[k]}`,
              ).toBeGreaterThanOrEqual(4.5);
            }
          });
          it(`${name}: the accent stands out from a card over ${under}`, () => {
            expect(contrast(parse(v.acc!).rgb, card)).toBeGreaterThanOrEqual(3);
          });
        }
        it(`${name}: text on the accent passes AA`, () => {
          expect(
            contrast(parse(v.onAcc!).rgb, parse(v.acc!).rgb),
          ).toBeGreaterThanOrEqual(4.5);
        });
      }
    }
  }

  it("auto follows the system", () => {
    expect(resolveMode("auto", true)).toBe("dark");
    expect(resolveMode("auto", false)).toBe("light");
    expect(resolveMode("light", true)).toBe("light");
  });

  it("frost thickens the glass", () => {
    expect(theme("dark", "sand", 0).vars.thick).not.toBe(
      theme("dark", "sand", 100).vars.thick,
    );
  });

  it("names tokens as CSS variables", () => {
    expect(cssVar("accSoft")).toBe("--g-acc-soft");
    expect(cssVar("s1")).toBe("--g-s-1");
    expect(cssVar("ink2")).toBe("--g-ink-2");
  });
});

describe("Windows' accent colour", () => {
  it("is lightened on a dark page and darkened a little on a light one, and only a colour is taken", () => {
    const dark = systemTones("#0078D4", "dark");
    const light = systemTones("#0078D4", "light");
    expect(dark.acc).toMatch(/^#[0-9a-f]{6}$/);
    expect(parseInt(dark.acc.slice(1), 16)).toBeGreaterThan(parseInt("0078D4", 16));
    expect(parseInt(light.acc.slice(5, 7), 16)).toBeLessThan(0xd4);
    expect(systemTones("not a colour", "dark")).toEqual(ACCENTS.sand.dark);
    expect(theme("dark", "lilac", 50, "#0078D4").vars.acc).toBe(dark.acc);
  });
});
