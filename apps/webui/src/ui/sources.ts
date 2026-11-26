// What each source is called on screen. The daemon names a source for logs and the API ("loopback:Main
// zone", "network:7481", a file's path); people see what it is ("This computer's sound"), never the
// plumbing. Mirrors core/api/source_words.cpp, which says the same in the tray and the terminal.
export interface SourceLook {
  title: string;
  about: string;
  /** An SVG path on a 24-unit grid, drawn with a stroke. */
  icon: string;
}

export const SOURCES: Record<string, SourceLook> = {
  loopback: {
    title: "This computer's sound",
    about: "Whatever your apps play: music, films, calls",
    icon: "M3 5.5h18v11H3zM8.5 20.5h7M12 16.5v4",
  },
  capture: {
    title: "Line-in",
    about: "A microphone or line input on this computer",
    icon: "M12 3.5a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0v-5a3 3 0 0 1 3-3zM6 11.5a6 6 0 0 0 12 0M12 17.5v3",
  },
  file: {
    title: "A file",
    about: "An audio file on this computer",
    icon: "M6 3.5h8l4 4v13H6zM14 3.5v4h4M10 17.5a1.5 1.5 0 1 1 0-.1V11l4-1",
  },
  network: {
    title: "Another computer",
    about: "Sound sent over the network by a paired sender",
    icon: "M4 5.5h10v7H4zM10 16.5h10v-7M7 12.5v3M17 9.5v-3",
  },
  pipe: {
    title: "Another program",
    about: "Raw sound from a program, through a pipe",
    icon: "M4 9.5h11a3 3 0 0 1 0 6H9M7 12.5l-3-3 3-3",
  },
  mix: {
    title: "Several at once",
    about: "Sources together, each at its own level",
    icon: "M6 4v16M12 4v16M18 4v16M4 14h4M10 8h4M16 12h4",
  },
  watch: {
    title: "A video",
    about: "The sound of the video on the Watch page",
    icon: "M3 5h18v11H3zM8 20h8M12 16v4M10 8.5l5 2.5-5 2.5z",
  },
  tone: {
    title: "Test tone",
    about: "A steady note, to check every speaker plays",
    icon: "M3 12c1.5-5 3-5 4.5 0s3 5 4.5 0 3-5 4.5 0 3 5 4.5 0",
  },
  click: {
    title: "Clicks",
    about: "A tick every second, for setting a speaker's lag by ear",
    icon: "M12 4v4M12 16v4M5 12h2M17 12h2M12 12h.01",
  },
  silence: {
    title: "Silence",
    about: "Nothing, with every speaker kept open and in step",
    icon: "M5 9.5h3l4-4v13l-4-4H5zM16 9.5l4 5M20 9.5l-4 5",
  },
};

/** The order sources are offered in: what people play first, the setting-up sounds last. */
const ORDER = ["loopback", "capture", "file", "network", "pipe", "mix", "tone", "click", "silence"];
export function bySourceOrder(a: string, b: string): number {
  const i = (k: string) => (ORDER.includes(k) ? ORDER.indexOf(k) : ORDER.length);
  return i(a) - i(b);
}

const fallback = (kind: string): SourceLook => ({
  title: kind ? kind[0]!.toUpperCase() + kind.slice(1) : "Nothing",
  about: "",
  icon: "M12 3.5a8.5 8.5 0 1 0 0 17 8.5 8.5 0 1 0 0-17z",
});

export function sourceLook(kind: string): SourceLook {
  return SOURCES[kind] ?? fallback(kind);
}

/** What is playing, in words: the kind's title, or a file by its name without the folders. */
export function sourceTitle(kind: string, name = ""): string {
  if (!kind) return "Nothing playing";
  if ((kind === "file" || kind === "watch") && name) return name.split(/[\\/]/).pop() ?? name;
  return sourceLook(kind).title;
}

/** What a source is, from its stream name alone (where only the name is known: another zone's). */
export function wordsForName(name: string): string {
  if (!name) return "Nothing playing";
  const kind = name.startsWith("loopback:")
    ? "loopback"
    : name.startsWith("capture:")
      ? "capture"
      : name.startsWith("network:")
        ? "network"
        : name.startsWith("mix of")
          ? "mix"
          : ["tone", "click", "silence"].includes(name)
            ? name
            : /\.(wav|flac|mp3|ogg|opus|m4a|aac|aiff|wv|mkv|mp4|webm|mov|avi|m4v|ts|mpg)$/i.test(name)
              ? "file"
              : "pipe";
  return sourceTitle(kind, name);
}
