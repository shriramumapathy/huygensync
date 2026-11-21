// A phone's microphone for measuring at the seat (P22), the parts with no browser in them: cutting what
// the microphone hears into 20 ms blocks, each stamped with this computer's time of its first sample, and
// packing them for the daemon.

import { RATE } from "./player";

export const MIC_BLOCK = 960;

/** "HMIC", version 1, one channel, two zero bytes, the first sample's time in ns (i64), int16 samples. */
export function packMic(firstNs: number, samples: Float32Array): ArrayBuffer {
  const buf = new ArrayBuffer(16 + samples.length * 2);
  const v = new DataView(buf);
  v.setUint32(0, 0x484d4943, false);
  v.setUint8(4, 1);
  v.setUint8(5, 1);
  v.setBigInt64(8, BigInt(Math.max(1, Math.round(firstNs))), true);
  for (let i = 0; i < samples.length; i++) {
    const s = Math.max(
      -1,
      Math.min(1, Number.isFinite(samples[i]) ? samples[i]! : 0),
    );
    v.setInt16(16 + 2 * i, Math.round(s * 32767), true);
  }
  return buf;
}

/** Collects what the microphone hands over (in whatever sizes) into whole blocks. `push` takes the samples
 *  and the time (ns on this computer's clock) of the first of them, and returns the blocks now complete. */
export class MicChunker {
  private pending = new Float32Array(MIC_BLOCK);
  private filled = 0;
  private firstNs = 0;

  push(samples: Float32Array, firstNs: number): ArrayBuffer[] {
    const out: ArrayBuffer[] = [];
    for (let i = 0; i < samples.length; i++) {
      if (this.filled === 0) this.firstNs = firstNs + (i * 1e9) / RATE;
      this.pending[this.filled++] = samples[i]!;
      if (this.filled === MIC_BLOCK) {
        out.push(packMic(this.firstNs, this.pending));
        this.filled = 0;
      }
    }
    return out;
  }
}
