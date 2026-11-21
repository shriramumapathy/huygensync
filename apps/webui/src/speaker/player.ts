// A guest phone as a speaker (P21), the parts with no browser in them: matching this phone's clock to the
// computer's, reading the blocks the daemon sends, and deciding when each one plays.

export const RATE = 48000;
export const LEAD_S = 0.15; // the jitter buffer: the first block of a stream plays this long after it arrives
const HEADER = 16;

/** The computer's clock as seen from here: pings carry our time out and the computer's time back. Only the
 *  quickest round trips are trusted, and of those the median: a slow reply says little about the offset. */
export class ClockSync {
  private samples: { rtt: number; offsetNs: number }[] = [];

  add(sentMs: number, receivedMs: number, daemonNs: number): void {
    const rtt = receivedMs - sentMs;
    if (!(rtt >= 0) || rtt > 2000) return;
    const midNs = ((sentMs + receivedMs) / 2) * 1e6;
    this.samples.push({ rtt, offsetNs: daemonNs - midNs });
    if (this.samples.length > 30) this.samples.shift();
  }

  get ready(): boolean {
    return this.samples.length >= 3;
  }

  /** daemon time (ns) = local performance time (ms) * 1e6 + offset */
  get offsetNs(): number {
    if (this.samples.length === 0) return 0;
    const best = Math.min(...this.samples.map((s) => s.rtt));
    const good = this.samples
      .filter((s) => s.rtt <= best * 1.5 + 2)
      .map((s) => s.offsetNs);
    good.sort((a, b) => a - b);
    return good[Math.floor(good.length / 2)]!;
  }

  toDaemonNs(perfMs: number): number {
    return perfMs * 1e6 + this.offsetNs;
  }
}

export interface Block {
  generation: number;
  first: number; // the block's first frame, from 0 in each generation
  left: Float32Array<ArrayBuffer>;
  right: Float32Array<ArrayBuffer>;
}

/** A block off the wire: "HSPK", version 1, 2 channels, generation, first frame, int16 samples. */
export function parseBlock(buf: ArrayBuffer): Block | null {
  if (buf.byteLength < HEADER || (buf.byteLength - HEADER) % 4 !== 0)
    return null;
  const v = new DataView(buf);
  if (
    v.getUint32(0, false) !== 0x4853504b ||
    v.getUint8(4) !== 1 ||
    v.getUint8(5) !== 2
  )
    return null;
  const generation = v.getUint16(6, true);
  const first = Number(v.getBigUint64(8, true));
  const frames = (buf.byteLength - HEADER) / 4;
  const left = new Float32Array(frames);
  const right = new Float32Array(frames);
  for (let i = 0; i < frames; i++) {
    left[i] = v.getInt16(HEADER + 4 * i, true) / 32767;
    right[i] = v.getInt16(HEADER + 4 * i + 2, true) / 32767;
  }
  return { generation, first, left, right };
}

/** When each block plays on the audio context's clock: frame 0 of a generation LEAD_S after it arrives, the
 *  rest back to back after it. A block that would start in the past is late: it plays at once, and from then
 *  on everything is that much later (the daemon sees it in the reports and catches up). */
export class Schedule {
  generation = -1;
  anchor = 0; // context time of frame 0
  underruns = 0;

  place(b: Block, now: number): number {
    if (b.generation !== this.generation) {
      this.generation = b.generation;
      this.anchor = now + LEAD_S - b.first / RATE;
    }
    let when = this.anchor + b.first / RATE;
    if (when < now + 0.005) {
      this.underruns += 1;
      this.anchor += now + 0.02 - when;
      when = now + 0.02;
    }
    return when;
  }

  /** Frames of this generation that have sounded by context time `t`. */
  played(t: number): number {
    return this.generation < 0
      ? 0
      : Math.max(0, Math.floor((t - this.anchor) * RATE));
  }
}

export function reportMessage(
  s: Schedule,
  contextTime: number,
  atNs: number,
  latencyS: number,
): string {
  return JSON.stringify({
    t: "report",
    gen: Math.max(0, s.generation),
    played: s.played(contextTime),
    at: Math.max(0, Math.round(atNs)),
    lat: Math.min(1, Math.max(0, latencyS)),
    under: s.underruns,
  });
}
