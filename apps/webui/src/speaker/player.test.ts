import { describe, expect, it } from "vitest";

import {
  ClockSync,
  LEAD_S,
  parseBlock,
  RATE,
  reportMessage,
  Schedule,
} from "./player";

function block(gen: number, first: number, samples: number[]): ArrayBuffer {
  const buf = new ArrayBuffer(16 + samples.length * 2);
  const v = new DataView(buf);
  v.setUint32(0, 0x4853504b, false);
  v.setUint8(4, 1);
  v.setUint8(5, 2);
  v.setUint16(6, gen, true);
  v.setBigUint64(8, BigInt(first), true);
  samples.forEach((s, i) => v.setInt16(16 + 2 * i, s, true));
  return buf;
}

describe("the guest speaker player", () => {
  it("trusts the quickest pings, and their median", () => {
    const c = new ClockSync();
    // The computer's clock is 5 s ahead. Quick pings agree; a slow one would pull the estimate off.
    c.add(1000, 1010, (1005 + 5000) * 1e6);
    c.add(2000, 2012, (2006 + 5000) * 1e6 + 1e6);
    c.add(3000, 3300, (3150 + 5000) * 1e6 + 80e6);
    c.add(4000, 4010, (4005 + 5000) * 1e6 - 1e6);
    expect(c.ready).toBe(true);
    expect(Math.abs(c.offsetNs - 5000e6)).toBeLessThanOrEqual(1e6);
    c.add(5000, 4000, 0); // a reply before its ping: ignored
    expect(Math.abs(c.toDaemonNs(10) - 5010e6)).toBeLessThanOrEqual(1e6);
  });

  it("reads blocks and refuses anything else", () => {
    const b = parseBlock(block(3, 960, [32767, -32767, 0, 16384]));
    expect(b?.generation).toBe(3);
    expect(b?.first).toBe(960);
    expect(b?.left[0]).toBe(1);
    expect(b?.right[0]).toBe(-1);
    expect(b?.right[1]).toBeCloseTo(0.5, 3);
    expect(parseBlock(new ArrayBuffer(10))).toBeNull();
    const wrong = block(1, 0, [0, 0]);
    new DataView(wrong).setUint8(5, 1);
    expect(parseBlock(wrong)).toBeNull();
  });

  it("plays blocks back to back, a jitter buffer after the first, and counts late ones", () => {
    const s = new Schedule();
    const at = (first: number) => ({
      generation: 1,
      first,
      left: new Float32Array(960),
      right: new Float32Array(960),
    });
    expect(s.place(at(0), 10)).toBeCloseTo(10 + LEAD_S, 9);
    expect(s.place(at(960), 10.01)).toBeCloseTo(10 + LEAD_S + 960 / RATE, 9);
    expect(s.played(10 + LEAD_S + 0.5)).toBe(RATE / 2);
    // A block that arrives after its time plays at once; everything after it moves with it.
    const late = s.place(at(1920), 10 + LEAD_S + 1);
    expect(s.underruns).toBe(1);
    expect(late).toBeCloseTo(10 + LEAD_S + 1.02, 9);
    // A new generation starts over.
    expect(s.place({ ...at(0), generation: 2 }, 20)).toBeCloseTo(
      20 + LEAD_S,
      9,
    );
    const r = JSON.parse(reportMessage(s, 20 + LEAD_S + 0.1, 123.6, 0.02));
    expect(r).toEqual({
      t: "report",
      gen: 2,
      played: 4800,
      at: 124,
      lat: 0.02,
      under: 1,
    });
  });
});
