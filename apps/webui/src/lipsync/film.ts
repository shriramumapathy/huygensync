// The lip-sync check (P24), the parts with no browser in them: when the test page flashes (the same uneven
// beat the daemon's analysis expects), how bright a camera frame is, and the loudness envelope of what the
// phone hears, all on the phone's own clock (performance.now, ms).

export const PERIOD_MS = 1500;
export const FLASH_MS = 100;
export const ENVELOPE_STEP_MS = 2;

/** When flash k comes, in ms after the first: about every 1.5 s, each a different 0-99 ms later, so a camera
 *  does not catch every flash at the same point of its frame (calibration::flash_schedule). */
export function flashSchedule(k: number): number {
  let t = 0;
  for (let i = 1; i <= k; i++) t += PERIOD_MS + ((i * 37) % 100);
  return t;
}

/** Average brightness of the middle half of an RGBA image (the screen is filmed in the middle). */
export function luma(
  data: Uint8ClampedArray,
  width: number,
  height: number,
): number {
  let sum = 0;
  let n = 0;
  for (let y = Math.floor(height / 4); y < Math.ceil((height * 3) / 4); y++) {
    for (let x = Math.floor(width / 4); x < Math.ceil((width * 3) / 4); x++) {
      const i = 4 * (y * width + x);
      sum += 0.2126 * data[i]! + 0.7152 * data[i + 1]! + 0.0722 * data[i + 2]!;
      n++;
    }
  }
  return n ? sum / n : 0;
}

/** The loudest sample in each 2 ms step, counted from the first sample. */
export class Envelope {
  values: number[] = [];
  private n = 0;

  constructor(private readonly rate: number) {}

  push(samples: Float32Array): void {
    for (let i = 0; i < samples.length; i++, this.n++) {
      const bin = Math.floor((this.n * 1000) / this.rate / ENVELOPE_STEP_MS);
      while (this.values.length <= bin) this.values.push(0);
      this.values[bin] = Math.max(this.values[bin]!, Math.abs(samples[i]!));
    }
  }

  get samples(): number {
    return this.n;
  }
}

/** When the first sample was heard, on the phone's clock: each batch of samples arrives some time after its
 *  last one was captured, never before, so the batch that arrived soonest says it best. */
export class SampleClock {
  private best = Infinity;

  constructor(private readonly rate: number) {}

  /** `samplesSoFar` counted after this batch; `arrivedMs` when it arrived. */
  arrived(samplesSoFar: number, arrivedMs: number): void {
    this.best = Math.min(
      this.best,
      arrivedMs - ((samplesSoFar - 1) * 1000) / this.rate,
    );
  }

  /** The first sample's time, less the microphone's own delay when the browser says what it is. */
  firstMs(inputLatencyMs = 0): number {
    return this.best - inputLatencyMs;
  }
}
