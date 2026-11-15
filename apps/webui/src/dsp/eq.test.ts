import { describe, expect, it } from 'vitest';

import { crossoverDb, design, eqDb, logSpaced, magnitudeDb } from './eq';

describe('the web curve uses the daemon filters', () => {
  it('a peaking band has its gain at its centre and none far from it', () => {
    const band = { type: 'peaking' as const, frequency_hz: 1000, q: 1, gain_db: 6 };
    expect(magnitudeDb(design(band), 1000)).toBeCloseTo(6, 6);
    expect(Math.abs(magnitudeDb(design(band), 20))).toBeLessThan(0.05);
  });
  it('shelves reach their gain at the far end and half of it at the corner', () => {
    expect(eqDb([{ type: 'low_shelf', frequency_hz: 150, q: 0.707, gain_db: 6 }], 20)).toBeCloseTo(6, 1);
    expect(eqDb([{ type: 'high_shelf', frequency_hz: 6000, q: 0.707, gain_db: -4 }], 6000)).toBeCloseTo(-2, 1);
  });
  it('a Linkwitz-Riley crossover is -6 dB at its corner and its two halves sum flat', () => {
    for (const slope of [24, 48]) {
      const low = { high_pass_hz: 0, low_pass_hz: 100, slope_db: slope };
      const high = { high_pass_hz: 100, low_pass_hz: 0, slope_db: slope };
      expect(crossoverDb(low, 100)).toBeCloseTo(-6.02, 1);
      for (const f of logSpaced(20, 20000, 31)) {
        const l = Math.pow(10, crossoverDb(low, f) / 20);
        const h = Math.pow(10, crossoverDb(high, f) / 20);
        // The two halves share the energy: their powers add up to no more than the input's.
        expect(10 * Math.log10(l * l + h * h)).toBeLessThan(0.1);
      }
    }
    expect(crossoverDb(undefined, 1000)).toBe(0);
  });
});
