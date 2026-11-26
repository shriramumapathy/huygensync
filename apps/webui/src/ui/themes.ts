// The look from the design canvas ("App, every screen"): a mode (dark or light, or auto from the system),
// one of six accents, and how frosted the glass is. Three glass layers sit over a wallpaper tinted by the
// accent: thick (the sidebar and the chrome), regular (cards), thin (controls and wells). Every value
// becomes a CSS variable (--g-<name>) on the root; the stylesheet uses nothing else. themes.test.ts
// checks the contrast of every mode and accent.

export type Mode = "dark" | "light";
export type ModeChoice = Mode | "auto";
export type AccentId =
  "sand" | "glacier" | "lilac" | "sage" | "rose" | "graphite";

export const ACCENT_IDS: AccentId[] = [
  "sand",
  "glacier",
  "lilac",
  "sage",
  "rose",
  "graphite",
];

interface AccentTones {
  acc: string;
  g2: string;
  warn: string;
  blobs: [string, string, string, string];
}

export const ACCENTS: Record<
  AccentId,
  { label: string; dark: AccentTones; light: AccentTones }
> = {
  sand: {
    label: "Sand",
    dark: {
      acc: "#DCC7A2",
      g2: "#B9A078",
      warn: "#F09A72",
      blobs: ["#2A2925", "#222928", "#2D2928", "#212729"],
    },
    light: {
      acc: "#86652E",
      g2: "#B39462",
      warn: "#A34820",
      blobs: ["#E5E0D6", "#DBE2DF", "#E6DEDA", "#DCE2DF"],
    },
  },
  glacier: {
    label: "Glacier",
    dark: {
      acc: "#8EC6EC",
      g2: "#6A9FC4",
      warn: "#E6BE7A",
      blobs: ["#1E283A", "#182D36", "#232838", "#192729"],
    },
    light: {
      acc: "#2F6E9E",
      g2: "#6B9CC2",
      warn: "#8E5A06",
      blobs: ["#D7DFEA", "#D3E3E8", "#DCDDE8", "#D6E2E0"],
    },
  },
  lilac: {
    label: "Lilac",
    dark: {
      acc: "#C3B3EE",
      g2: "#9886CC",
      warn: "#E6BE7A",
      blobs: ["#28243A", "#21263A", "#30263A", "#1F2830"],
    },
    light: {
      acc: "#6A55B8",
      g2: "#9A8AD6",
      warn: "#8E5A06",
      blobs: ["#DFDAEC", "#D8DDEA", "#E6DAE6", "#D6E2E2"],
    },
  },
  sage: {
    label: "Sage",
    dark: {
      acc: "#B4CBA8",
      g2: "#8EA884",
      warn: "#E6BE7A",
      blobs: ["#242A24", "#1F2A29", "#2A2A26", "#1E2826"],
    },
    light: {
      acc: "#4C6E42",
      g2: "#86A27B",
      warn: "#8E5A06",
      blobs: ["#DEE4D8", "#D6E2DF", "#E4E2D8", "#D8E2DA"],
    },
  },
  rose: {
    label: "Rose",
    dark: {
      acc: "#E3B0B8",
      g2: "#BC8A93",
      warn: "#E6BE7A",
      blobs: ["#2C2428", "#25252D", "#30262A", "#222729"],
    },
    light: {
      acc: "#984657",
      g2: "#C48691",
      warn: "#8E5A06",
      blobs: ["#EADCDF", "#DCDDE8", "#ECDCDC", "#DDE2E2"],
    },
  },
  graphite: {
    label: "Graphite",
    dark: {
      acc: "#D4D7DE",
      g2: "#9EA3B0",
      warn: "#E6BE7A",
      blobs: ["#262B3D", "#1E2C33", "#2C2633", "#1D2A27"],
    },
    light: {
      acc: "#3A3F4E",
      g2: "#7D8294",
      warn: "#8E5A06",
      blobs: ["#D9DCE8", "#D6E3E6", "#E6DDE6", "#D8E4DE"],
    },
  },
};

export interface Theme {
  mode: Mode;
  accent: AccentId;
  frost: number;
  // For the contrast test: the wallpaper's base and its strongest tint, the two extremes under material.
  wallBase: string;
  wallPeak: string;
  vars: Record<string, string>;
}

const alpha = (base: string, a: number) => `${base}${a.toFixed(3)})`;

const mixHex = (hex: string, toward: number, amount: number): string => {
  const n = parseInt(hex.slice(1), 16);
  const ch = (shift: number) => {
    const v = (n >> shift) & 255;
    return Math.round(v + (toward - v) * amount)
      .toString(16)
      .padStart(2, "0");
  };
  return `#${ch(16)}${ch(8)}${ch(0)}`;
};

/** Windows' accent colour (the Windows app passes it) as the page's accent tones: lightened for a dark
 *  page so it reads like the others on the dark ground, darkened a little for a light one. */
export function systemTones(hex: string, mode: Mode): Pick<AccentTones, "acc" | "g2"> {
  if (!/^#[0-9a-fA-F]{6}$/.test(hex)) return ACCENTS.sand[mode];
  return mode === "dark"
    ? { acc: mixHex(hex, 255, 0.45), g2: mixHex(hex, 255, 0.2) }
    : { acc: mixHex(hex, 0, 0.15), g2: mixHex(hex, 255, 0.25) };
}

/** The whole palette for a mode, an accent and a frost level (0: clearer, 100: frostier); `systemAccent`,
 *  inside the Windows app with "Windows" chosen, takes the place of the accent's own colour. */
export function theme(mode: Mode, accent: AccentId, frost: number, systemAccent?: string): Theme {
  const f = Math.min(100, Math.max(0, frost)) / 100;
  const a = systemAccent ? { ...ACCENTS[accent][mode], ...systemTones(systemAccent, mode) } : ACCENTS[accent][mode];
  const dark = mode === "dark";
  const base = dark ? "#0B0C10" : "#EDEEF2";
  const wall =
    `radial-gradient(40% 50% at 20% 22%, ${a.blobs[0]} 0%, transparent 72%), ` +
    `radial-gradient(36% 46% at 70% 26%, ${a.blobs[1]} 0%, transparent 72%), ` +
    `radial-gradient(42% 50% at 84% 78%, ${a.blobs[2]} 0%, transparent 72%), ` +
    `radial-gradient(38% 44% at 30% 90%, ${a.blobs[3]} 0%, transparent 72%), ${base}`;
  const common = dark
    ? {
        thick: alpha("rgba(14,15,19,", 0.48 + f * 0.36),
        thickSolid: "rgba(14,15,19,0.97)",
        rimThick: "rgba(255,255,255,0.06)",
        hiThick: "rgba(255,255,255,0.04)",
        regular: alpha("rgba(255,255,255,", 0.025 + f * 0.06),
        rimReg: "rgba(255,255,255,0.09)",
        hiReg: "rgba(255,255,255,0.12)",
        lift: "rgba(0,0,0,0.22)",
        thin: "rgba(255,255,255,0.06)",
        rimThin: "rgba(255,255,255,0.08)",
        hiThin: "rgba(255,255,255,0.08)",
        ink: "#F2F3F6",
        ink2: "rgba(238,240,246,0.72)",
        ink3: "rgba(232,235,244,0.63)", // the board's 0.58 misses AA on a full-frost card
        line: "rgba(255,255,255,0.07)",
        hover: "rgba(255,255,255,0.05)",
        ring: "rgba(255,255,255,0.14)",
        well: "rgba(255,255,255,0.10)",
        knob: "#F2F3F6",
        shine: "rgba(255,255,255,0.06)",
        selStrong: "rgba(255,255,255,0.12)",
        amber: "#E2C27A",
        ok: "#86D4AE",
        okGlow: "rgba(134,212,174,0.14)",
        bad: "#F08C84",
        sel: "rgba(255,255,255,0.07)",
        toast: "rgba(30,31,38,0.92)",
      }
    : {
        thick: alpha("rgba(250,250,252,", 0.5 + f * 0.32),
        thickSolid: "rgba(250,250,252,0.98)",
        rimThick: "rgba(255,255,255,0.7)",
        hiThick: "rgba(255,255,255,0.9)",
        regular: alpha("rgba(255,255,255,", 0.28 + f * 0.36),
        rimReg: "rgba(255,255,255,0.75)",
        hiReg: "rgba(255,255,255,0.95)",
        lift: "rgba(30,32,50,0.06)",
        thin: "rgba(255,255,255,0.5)",
        rimThin: "rgba(20,22,30,0.07)",
        hiThin: "rgba(255,255,255,0.9)",
        ink: "#15161C",
        ink2: "rgba(21,22,28,0.74)",
        ink3: "rgba(21,22,28,0.62)",
        line: "rgba(21,22,28,0.08)",
        hover: "rgba(21,22,28,0.04)",
        ring: "rgba(21,22,28,0.16)",
        well: "rgba(21,22,28,0.10)",
        knob: "#FFFFFF",
        shine: "rgba(255,255,255,0.55)",
        selStrong: "rgba(255,255,255,0.9)",
        amber: "#94610A",
        ok: "#1A6C48", // the board's #1F7A52 misses AA on a light card
        okGlow: "rgba(31,122,82,0.10)",
        bad: "#B23A31",
        sel: "rgba(21,22,28,0.05)",
        toast: "rgba(255,255,255,0.94)",
      };
  // The six series colours (one per output in charts): the accents' tones in this mode, this accent first.
  const series = [accent, ...ACCENT_IDS.filter((x) => x !== accent)].map(
    (id) => ACCENTS[id][mode].acc,
  );
  const vars: Record<string, string> = {
    ...common,
    wall,
    wallBase: base, // under the wallpaper, where a long page outgrows its fixed gradients
    acc: a.acc,
    g2: a.g2,
    warn: a.warn,
    onAcc: dark ? "#14151A" : "#FFFFFF",
    accSoft: `${a.acc}33`,
    selRingC: `${a.acc}66`,
    okSoft: dark ? "rgba(134,212,174,0.14)" : "rgba(31,122,82,0.10)",
    warnSoft: `${a.warn}22`,
    badSoft: dark ? "rgba(240,140,132,0.14)" : "rgba(178,58,49,0.10)",
  };
  series.forEach((c, i) => (vars[`s${i + 1}`] = c));
  return { mode, accent, frost, wallBase: base, wallPeak: a.blobs[0], vars };
}

/** The mode a choice stands for: auto follows the system. */
export function resolveMode(choice: ModeChoice, systemDark: boolean): Mode {
  return choice === "auto" ? (systemDark ? "dark" : "light") : choice;
}

/** camelCase token name to its CSS variable: accSoft -> --g-acc-soft. */
export function cssVar(name: string): string {
  return `--g-${name.replace(/[A-Z0-9]/g, (c) => `-${c.toLowerCase()}`)}`;
}

/** The colour of output number `i` (0-based) in the current theme, as a CSS value. */
export function seriesVar(i: number): string {
  return `var(--g-s-${(i % 6) + 1})`;
}
