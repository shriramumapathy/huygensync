import { describe, expect, it } from "vitest";

import { MIC_BLOCK, MicChunker, packMic } from "./mic";

describe("the phone microphone", () => {
  it("packs a block the daemon reads", () => {
    const b = packMic(123456789, new Float32Array([0.5, -2, 1]));
    const v = new DataView(b);
    expect(v.getUint32(0, false)).toBe(0x484d4943);
    expect(v.getUint8(4)).toBe(1);
    expect(v.getUint8(5)).toBe(1);
    expect(v.getBigInt64(8, true)).toBe(123456789n);
    expect(v.getInt16(16, true)).toBe(16384);
    expect(v.getInt16(18, true)).toBe(-32767); // clipped
    expect(b.byteLength).toBe(16 + 6);
  });

  it("cuts any sizes into 20 ms blocks, each with its own first sample time", () => {
    const c = new MicChunker();
    expect(c.push(new Float32Array(700), 1e9)).toHaveLength(0);
    const blocks = c.push(new Float32Array(1300), 1e9 + (700 * 1e9) / 48000);
    expect(blocks).toHaveLength(2);
    const t0 = new DataView(blocks[0]!).getBigInt64(8, true);
    const t1 = new DataView(blocks[1]!).getBigInt64(8, true);
    expect(t0).toBe(1000000000n);
    expect(Number(t1 - t0)).toBeCloseTo((MIC_BLOCK * 1e9) / 48000, -1);
  });
});
