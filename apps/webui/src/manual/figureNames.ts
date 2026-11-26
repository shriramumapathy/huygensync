// The figures the manual's text may name (`:::figure NAME:::`), apart from their drawings (figures.tsx),
// so a test can check the text against them without drawing anything.
export const FIGURE_NAMES = [
  "pendulums",
  "apart",
  "drift",
  "clocks",
  "lipsync",
  "room",
  "eq",
  "zones",
  "codecs",
  "takeover",
  "halo",
  "guests",
  "watch",
] as const;
export type FigureName = (typeof FIGURE_NAMES)[number];
