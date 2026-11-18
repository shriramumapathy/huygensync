import { describe, expect, it } from 'vitest';

import { parseValue } from './Advanced';

describe('parseValue', () => {
  it('keeps the type the setting had', () => {
    expect(parseValue('42', 7)).toBe(42);
    expect(parseValue('4.5', 7)).toBe(4.5);
    expect(parseValue('', 7)).toBe(7); // empty is not zero
    expect(parseValue('lots', 7)).toBe(7);
    expect(parseValue('true', false)).toBe(true);
    expect(parseValue('no', true)).toBe(false);
    expect(parseValue('hw:1', 'hw:0')).toBe('hw:1');
    expect(parseValue('', null)).toBe(null); // unset stays unset
    expect(parseValue('120', null)).toBe(120);
  });
});
