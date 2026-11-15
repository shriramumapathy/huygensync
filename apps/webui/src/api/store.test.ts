import { describe, expect, it } from 'vitest';

import { appendHistory, applyStateEvent, dbToGain, gainToDb, mergePatch, type DaemonState, type Telemetry } from './store';

const base = {
  revision: 4,
  engine: { latency_mode: 'balanced', group_latency_ms: 200, resampler_quality: 'balanced', volume: 1 },
  group: { members: ['a', 'b'], kind: 'speakers' },
  outputs: { a: { gain: 1, eq: [{ type: 'peaking', frequency_hz: 100, q: 1, gain_db: 3 }] }, b: { gain: 0.5 } },
} as unknown as DaemonState;

describe('state follows the daemon through merge patches', () => {
  it('replaces, adds and removes members; arrays are replaced whole', () => {
    const next = mergePatch(base, { outputs: { a: { gain: 2, eq: [] }, b: null, c: { gain: 1 } } });
    expect(next.outputs.a?.gain).toBe(2);
    expect(next.outputs.a?.eq).toEqual([]);
    expect(next.outputs.b).toBeUndefined();
    expect(next.outputs.c?.gain).toBe(1);
    expect(base.outputs.b?.gain).toBe(0.5); // the input is not changed
  });
  it('applies the next revision and asks again when one was missed', () => {
    const r = applyStateEvent(base, { revision: 5, patch: { engine: { volume: 0.5 } } });
    expect(r.stale).toBe(false);
    expect(r.state?.engine.volume).toBe(0.5);
    expect(r.state?.revision).toBe(5);
    expect(applyStateEvent(base, { revision: 7, patch: {} }).stale).toBe(true);
    expect(applyStateEvent(base, { revision: 3, patch: {} })).toEqual({ state: base, stale: false });
    expect(applyStateEvent(null, { revision: 1, patch: {} }).stale).toBe(true);
  });
});

describe('telemetry helpers', () => {
  it('keeps a bounded history per device and drops devices that left', () => {
    const frame = (ids: string[], e: number) => ({ devices: ids.map((id) => ({ id, sync_error_ms: e })) }) as unknown as Telemetry;
    let h = new Map<string, number[]>();
    for (let i = 0; i < 5; ++i) h = appendHistory(h, frame(['a', 'b'], i), 3);
    expect(h.get('a')).toEqual([2, 3, 4]);
    h = appendHistory(h, frame(['a'], 9), 3);
    expect(h.has('b')).toBe(false);
  });
  it('converts gains and decibels, silence included', () => {
    expect(gainToDb(1)).toBe(0);
    expect(gainToDb(0)).toBe(-Infinity);
    expect(dbToGain(-6.0206)).toBeCloseTo(0.5, 4);
    expect(dbToGain(-70)).toBe(0);
  });
});
