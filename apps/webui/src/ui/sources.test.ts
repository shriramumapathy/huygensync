import { describe, expect, it } from "vitest";

import { sourceTitle, wordsForName } from "./sources";

describe("source names on screen", () => {
  it("says what a source is, never its stream's name", () => {
    expect(sourceTitle("loopback", "loopback:Main zone")).toBe("This computer's sound");
    expect(sourceTitle("file", "/home/me/Music/song.flac")).toBe("song.flac");
    expect(sourceTitle("")).toBe("Nothing playing");
    expect(wordsForName("loopback:Main zone")).toBe("This computer's sound");
    expect(wordsForName("capture:HDA Intel PCH")).toBe("Line-in");
    expect(wordsForName("network:7481")).toBe("Another computer");
    expect(wordsForName("song.flac")).toBe("song.flac");
    expect(wordsForName("huysync.fifo")).toBe("Another program");
  });
});
