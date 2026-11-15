import { describe, expect, it } from 'vitest';

import { fitRange, hzLabel, hzOfX, xOfHz, yOfDb } from './scale';

describe('chart axes', () => {
  it('place frequencies on a log axis and back', () => {
    expect(xOfHz(20, 600)).toBe(0);
    expect(xOfHz(20000, 600)).toBe(600);
    expect(xOfHz(632.456, 600)).toBeCloseTo(300, 1);
    expect(hzOfX(xOfHz(1234, 800), 800)).toBeCloseTo(1234, 6);
    expect(xOfHz(5, 600)).toBe(0); // clamped
  });
  it('place decibels top to bottom and clamp', () => {
    expect(yOfDb(12, 100, 12, -12)).toBe(0);
    expect(yOfDb(-12, 100, 12, -12)).toBe(100);
    expect(yOfDb(0, 100, 12, -12)).toBe(50);
    expect(yOfDb(40, 100, 12, -12)).toBe(0);
  });
  it('fit a range around the values in 6 dB steps', () => {
    expect(fitRange([])).toEqual({ top: 12, bottom: -12 });
    const r = fitRange([-30, -10]);
    expect(r.top).toBeGreaterThanOrEqual(-10);
    expect(r.bottom).toBeLessThanOrEqual(-30);
    expect(Math.abs(r.top % 6)).toBe(0);
    expect(hzLabel(2000)).toBe('2k');
  });
});
