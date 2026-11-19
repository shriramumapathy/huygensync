import { describe, expect, it } from 'vitest';

import { THEME_IDS, THEMES, cssVar, resolveTheme } from './themes';

type Rgb = [number, number, number];

function parse(c: string): { rgb: Rgb; a: number } {
  const hex = /^#([0-9a-f]{6})$/i.exec(c);
  if (hex) {
    const n = parseInt(hex[1]!, 16);
    return { rgb: [(n >> 16) & 255, (n >> 8) & 255, n & 255], a: 1 };
  }
  const m = /^rgba?\(([^)]+)\)$/.exec(c);
  if (!m) throw new Error(`not a colour: ${c}`);
  const p = m[1]!.split(',').map((x) => parseFloat(x));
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

describe('Glaze themes', () => {
  for (const id of THEME_IDS) {
    const t = THEMES[id];
    const v = t.vars;
    // Material and glass over both extremes of the wallpaper: its base and its strongest tint.
    for (const under of [t.wallBase, t.wallPeak]) {
      const ground = parse(under).rgb;
      const mat = over(v.mat, ground);
      const glass = over(v.glass, ground);
      it(`${t.name}: text on material passes AA over ${under}`, () => {
        for (const k of ['text', 'text2', 'text3', 'ok', 'warn', 'bad'] as const) {
          expect(contrast(parse(v[k]).rgb, mat), `${k} ${v[k]}`).toBeGreaterThanOrEqual(4.5);
        }
      });
      it(`${t.name}: text on glass passes AA over ${under}`, () => {
        for (const k of ['text', 'text2', 'text3'] as const) {
          expect(contrast(parse(v[k]).rgb, glass), `${k} ${v[k]}`).toBeGreaterThanOrEqual(4.5);
        }
      });
      it(`${t.name}: the accent stands out from material over ${under}`, () => {
        expect(contrast(parse(v.accent).rgb, mat)).toBeGreaterThanOrEqual(3);
      });
    }
    it(`${t.name}: text on the accent passes AA`, () => {
      expect(contrast(parse(v.onAccent).rgb, parse(v.accent).rgb)).toBeGreaterThanOrEqual(4.5);
    });
  }

  it('auto follows the system: Dusk when dark, Porcelain when light', () => {
    expect(resolveTheme('auto', true).id).toBe('dusk');
    expect(resolveTheme('auto', false).id).toBe('porcelain');
    expect(resolveTheme('moss', false).id).toBe('moss');
    expect(THEMES.porcelain.scheme).toBe('light');
  });

  it('names tokens as CSS variables', () => {
    expect(cssVar('accentSoft')).toBe('--g-accent-soft');
    expect(cssVar('s1')).toBe('--g-s-1');
    expect(cssVar('glassSolid')).toBe('--g-glass-solid');
  });
});
