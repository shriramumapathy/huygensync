import { describe, expect, it } from "vitest";

import { Envelope, flashSchedule, luma, SampleClock } from "./film";

describe("the lip-sync film", () => {
  it("flashes on the uneven beat the daemon expects", () => {
    expect(flashSchedule(0)).toBe(0);
    expect(flashSchedule(1)).toBe(1537);
    expect(flashSchedule(2)).toBe(1537 + 1574);
    const extras = new Set(
      Array.from(
        { length: 100 },
        (_, k) => flashSchedule(k + 1) - flashSchedule(k) - 1500,
      ),
    );
    expect(extras.size).toBe(100); // every 0-99 ms before repeating
  });

  it("measures brightness in the middle of the frame", () => {
    const w = 8;
    const h = 8;
    const img = new Uint8ClampedArray(w * h * 4);
    for (let y = 2; y < 6; y++)
      for (let x = 2; x < 6; x++)
        img.set([255, 255, 255, 255], 4 * (y * w + x));
    expect(luma(img, w, h)).toBeCloseTo(255, 0);
    expect(luma(new Uint8ClampedArray(w * h * 4), w, h)).toBe(0);
  });

  it("keeps the loudest sample of each 2 ms", () => {
    const e = new Envelope(1000); // a sample a millisecond
    e.push(new Float32Array([0.1, -0.5, 0.2, 0.0]));
    e.push(new Float32Array([0.9]));
    expect(e.values).toHaveLength(3);
    [0.5, 0.2, 0.9].forEach((v, i) => expect(e.values[i]).toBeCloseTo(v, 6)); // float32 samples
    expect(e.samples).toBe(5);
  });

  it("times the samples by the batch that arrived soonest", () => {
    const c = new SampleClock(48000);
    // Batches of 1024 captured from t = 500 ms; they arrive 3, 25 (a busy page) and 1 ms after their last sample.
    const last = (k: number) => 500 + ((1024 * (k + 1) - 1) * 1000) / 48000;
    c.arrived(1024, last(0) + 3);
    c.arrived(2048, last(1) + 25);
    c.arrived(3072, last(2) + 1);
    expect(c.firstMs()).toBeCloseTo(501, 6);
    expect(c.firstMs(12)).toBeCloseTo(489, 6);
  });
});
