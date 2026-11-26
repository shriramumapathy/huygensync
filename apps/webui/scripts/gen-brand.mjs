// Writes every file that shows the mark from src/ui/mark.ts, so they never differ from the sidebar's:
//   public/favicon*.svg          the tab icon, its bobs coloured by how well the speakers keep time
//   packaging/icons/huysync.svg  the desktop icon (installed into hicolor)
//   docs/brand/*.svg             the mark still and in motion, for dark and light backgrounds
// Run: node scripts/gen-brand.mjs [--check]   (--check fails when a file is out of date)
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { dirname, join, relative } from "node:path";
import { fileURLToPath } from "node:url";
import { markText, markTree } from "../src/ui/mark.ts";

const here = dirname(fileURLToPath(import.meta.url));
const webui = join(here, "..");
const root = join(webui, "..", "..");
const check = process.argv.includes("--check");

const TILE = "#15161C";
const WHITE = "#F2F3F6";
const LIGHT = { ink: "#15161C", accent: "#86652E" };
const DARK = { ink: WHITE, accent: "#DCC7A2" };
const LEVELS = { "": "#DCC7A2", ok: "#86D4AE", drift: "#E2C27A", out: "#F08C84" };

// The mark on the app's dark tile, scaled in so the bobs clear the rounded corners.
function tile(accent) {
  const mark = markTree({ colors: { ink: WHITE, accent }, motion: "still" });
  const inner = { tag: "g", attrs: { transform: "translate(3.2 4.4) scale(.9)" }, children: mark.children };
  const rect = { tag: "rect", attrs: { width: 64, height: 64, rx: 14, fill: TILE } };
  return markText({ ...mark, children: [rect, inner] });
}

// A free-standing mark: a little margin so the swing and the rings stay inside.
function standalone(colors, motion) {
  const mark = markTree({ colors, motion });
  return markText({ ...mark, attrs: { ...mark.attrs, viewBox: "-8 -4 80 76", width: 160, height: 152 } });
}

const files = {
  "packaging/icons/huysync.svg": tile(LEVELS[""]),
  "docs/brand/huysync-mark-dark.svg": standalone(DARK, "still"),
  "docs/brand/huysync-mark-light.svg": standalone(LIGHT, "still"),
  "docs/brand/huysync-motion-dark.svg": standalone(DARK, "intro"),
  "docs/brand/huysync-motion-light.svg": standalone(LIGHT, "intro"),
};
for (const [level, accent] of Object.entries(LEVELS)) {
  files[`apps/webui/public/favicon${level ? `-${level}` : ""}.svg`] = tile(accent);
}

let stale = 0;
for (const [path, text] of Object.entries(files)) {
  const full = join(root, path);
  const body = `${text}\n`;
  let now = "";
  try {
    now = readFileSync(full, "utf8");
  } catch {
    // a new file
  }
  if (now === body) continue;
  if (check) {
    console.error(`gen-brand: ${relative(root, full)} is out of date; run node scripts/gen-brand.mjs`);
    stale++;
    continue;
  }
  mkdirSync(dirname(full), { recursive: true });
  writeFileSync(full, body);
  console.log(`wrote ${path}`);
}
process.exit(stale ? 1 : 0);
