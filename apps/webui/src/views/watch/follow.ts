// Watch's player keeps its picture with the sound the speakers play. The daemon says which media time is
// heard (telemetry, about 12 times a second); HeardClock turns those reports into a smooth "heard now", and
// steer() says what the video element should do: trim its playback rate a little to close a small gap
// (unseen), or jump when the gap is large (a seek, a start). Pure: no DOM, no timers.

export class HeardClock {
  private offset: number | null = null; // media seconds minus wall seconds, smoothed
  private playing = false;
  private paused = 0;

  /** A report: the media time heard, whether it plays, and when it arrived (ms, performance.now()). */
  update(position: number, playing: boolean, nowMs: number): void {
    this.playing = playing;
    if (!playing) {
      this.paused = position;
      this.offset = null;
      return;
    }
    const o = position - nowMs / 1000;
    // A report that arrived late reads as behind; a seek jumps. Follow small changes gently, jumps at once.
    if (this.offset === null || Math.abs(o - this.offset) > 0.5) this.offset = o;
    else this.offset += 0.15 * (o - this.offset);
  }

  /** The media time heard at `nowMs`; null before the first report while playing. */
  at(nowMs: number): number | null {
    if (!this.playing) return this.paused;
    return this.offset === null ? null : this.offset + nowMs / 1000;
  }

  get isPlaying(): boolean {
    return this.playing;
  }
}

export interface Steer {
  seek?: number;
  rate: number;
}

/** What the video element should do to show `target` (media seconds) now, being at `video`. */
export function steer(video: number, target: number): Steer {
  const err = video - target;
  if (Math.abs(err) > 0.25) return { seek: Math.max(0, target + 0.04), rate: 1 }; // decoders land a little late
  if (Math.abs(err) < 0.012) return { rate: 1 };
  return { rate: Math.min(1.05, Math.max(0.95, 1 - err * 0.8)) };
}

/** 125 -> "2:05", 3725 -> "1:02:05". */
export function formatTime(s: number): string {
  const t = Math.max(0, Math.floor(Number.isFinite(s) ? s : 0));
  const h = Math.floor(t / 3600);
  const m = Math.floor((t % 3600) / 60);
  const sec = t % 60;
  const ss = String(sec).padStart(2, "0");
  return h > 0 ? `${h}:${String(m).padStart(2, "0")}:${ss}` : `${m}:${ss}`;
}

/** Whether this computer's browser is likely to show the picture; a sentence when it may not. */
export function pictureNote(codec: string | undefined, container: string | undefined): string {
  if (!codec) return "This file has no picture: its sound plays on the speakers.";
  const ok = ["h264", "vp8", "vp9", "av1"];
  if (codec === "hevc" || codec === "h265")
    return "HEVC video shows in this browser only where the computer decodes it in hardware; a TV over Cast or DLNA usually plays it.";
  if (!ok.includes(codec))
    return `This browser does not show ${codec.toUpperCase()} video; a TV over Cast or DLNA may.`;
  if (container && /avi|mpegts|mpeg|asf|flv/.test(container))
    return "This browser may not open this kind of file; a TV over Cast or DLNA may.";
  return "";
}
