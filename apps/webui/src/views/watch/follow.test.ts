import { describe, expect, it } from "vitest";

import { formatTime, HeardClock, pictureNote, steer } from "./follow";

describe("the player follows the sound", () => {
  it("turns jittery reports into a steady clock, and jumps with a seek", () => {
    const c = new HeardClock();
    expect(c.at(0)).toBe(0); // before any report it stands at the start
    // Reports every 83 ms with up to 20 ms of delivery jitter: the clock stays within 15 ms of the truth.
    let worst = 0;
    for (let i = 0; i < 120; ++i) {
      const t = i * 83;
      const jitter = ((i * 37) % 21) - 10;
      c.update(10 + t / 1000, true, t + 5 + jitter);
      if (i > 20) worst = Math.max(worst, Math.abs((c.at(t + 40) as number) - (10 + (t + 40) / 1000)));
    }
    expect(worst).toBeLessThan(0.015);
    c.update(500, true, 120 * 83); // a seek
    expect(Math.abs((c.at(120 * 83) as number) - 500)).toBeLessThan(1e-9);
    c.update(512.5, false, 130 * 83);
    expect(c.at(999999)).toBe(512.5); // paused: it stands still
  });

  it("trims the rate for a small gap and jumps for a large one", () => {
    expect(steer(10, 10)).toEqual({ rate: 1 });
    expect(steer(10.1, 10).rate).toBeLessThan(1); // ahead: slow a little
    expect(steer(9.9, 10).rate).toBeGreaterThan(1);
    expect(steer(9.9, 10).rate).toBeLessThanOrEqual(1.05);
    expect(steer(5, 10)).toEqual({ seek: 10.04, rate: 1 });
  });

  it("says times and warns about pictures this browser may not show", () => {
    expect(formatTime(125)).toBe("2:05");
    expect(formatTime(3725)).toBe("1:02:05");
    expect(formatTime(NaN)).toBe("0:00");
    expect(pictureNote("h264", "matroska,webm")).toBe("");
    expect(pictureNote("mpeg2video", "mpegts")).toContain("MPEG2VIDEO");
    expect(pictureNote("hevc", "mov,mp4")).toContain("HEVC");
    expect(pictureNote(undefined, "wav")).toContain("no picture");
  });
});
