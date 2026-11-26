// The UI audit: every screen at every size and zoom in both themes, against the simulated daemon, with a
// screenshot of each and automatic checks (no sideways scroll, nothing past the window's edge, text
// contrast, the native scrollbar hidden, touch targets on small screens). Writes findings.json and the
// screenshots to --out; docs/UI_AUDIT.md records what a person concluded from them.
//
//   node e2e/audit.mjs --daemon ../../build/debug/apps/huysyncd/huysyncd --chrome /usr/bin/google-chrome \
//     --out /tmp/ui-audit
import { spawn } from "node:child_process";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import puppeteer from "puppeteer-core";

const here = dirname(fileURLToPath(import.meta.url));
const arg = (name, fallback) => {
  const i = process.argv.indexOf(name);
  return i > 0 ? process.argv[i + 1] : fallback;
};
const daemonPath = arg("--daemon", join(here, "../../../build/debug/apps/huysyncd/huysyncd"));
const chromePath = arg("--chrome", "/usr/bin/google-chrome");
const out = arg("--out", join(tmpdir(), "huysync-ui-audit"));
mkdirSync(out, { recursive: true });

// Sizes from a small phone to 4K; zoom as the browser does it: fewer CSS pixels, more device pixels.
const SIZES = [
  { name: "360", w: 360, h: 740, dpr: 2, touch: true },
  { name: "390", w: 390, h: 844, dpr: 3, touch: true },
  { name: "768", w: 768, h: 1024, dpr: 2, touch: true },
  { name: "1024", w: 1024, h: 768, dpr: 1 },
  { name: "1280", w: 1280, h: 720, dpr: 1 },
  { name: "1366", w: 1366, h: 768, dpr: 1 },
  { name: "1920", w: 1920, h: 1080, dpr: 1 },
  { name: "2560", w: 2560, h: 1440, dpr: 1 },
  { name: "3440", w: 3440, h: 1440, dpr: 1 },
  { name: "3840", w: 3840, h: 2160, dpr: 1 },
  { name: "1920@50%", w: 3840, h: 2160, dpr: 0.5 },
  { name: "1920@150%", w: 1280, h: 720, dpr: 1.5 },
  { name: "1920@200%", w: 960, h: 540, dpr: 2 },
];
const SCREENS = ["home", "speakers", "sound", "room", "tune", "settings"];

const tmp = mkdtempSync(join(tmpdir(), "huysync-audit-"));
const env = { ...process.env };
delete env.LD_LIBRARY_PATH;
const daemon = spawn(
  daemonPath,
  ["--backend", "fake", "--http", "0", "--no-realtime", "--fake-devices", "3", "--socket", join(tmp, "sock"),
   "--config-dir", join(tmp, "config"), "--state-dir", join(tmp, "state"), "--webui-dir", join(here, "../dist")],
  { env, stdio: ["ignore", "pipe", "pipe"] },
);
const url = await new Promise((ok, fail) => {
  let text = "";
  const t = setTimeout(() => fail(new Error(`no address:\n${text}`)), 15000);
  const take = (b) => {
    text += b;
    const m = text.match(/http="([^"]+)"/);
    if (m) {
      clearTimeout(t);
      ok(m[1]);
    }
  };
  daemon.stdout.on("data", take);
  daemon.stderr.on("data", take);
});

const browser = await puppeteer.launch({ executablePath: chromePath, env, headless: true, userDataDir: join(tmp, "chrome"),
  args: ["--no-first-run", "--no-default-browser-check", "--disable-extensions"] });
const findings = [];
try {
  const page = await browser.newPage();
  // Measure settled pages: with reduced motion the UI runs no transitions or animations, so no colour or
  // position is caught half-way (the page's CSP rightly refuses an injected style that would do the same).
  await page.emulateMediaFeatures([{ name: "prefers-reduced-motion", value: "reduce" }]);
  await page.goto(url);
  // Three speakers in the group, through the page's own wizard.
  await page.waitForSelector('[data-testid="wizard"]', { timeout: 10000 });
  await page.setViewport({ width: 1280, height: 900 });
  const ids = await page.$$eval('[data-testid^="wizard-add-"]', (bs) => bs.map((b) => b.getAttribute("data-testid")));
  for (const id of ids) {
    await page.click(`[data-testid="${id}"]`);
    await new Promise((r) => setTimeout(r, 300));
  }
  await new Promise((r) => setTimeout(r, 1200));
  await page.click('[data-testid="wizard-done"]');
  await page.waitForSelector('[data-testid="sync-hero"]', { timeout: 5000 });
  const base = page.url().split("#")[0].split("?")[0];

  for (const theme of ["dark", "light"]) {
    await page.evaluate((mode) => {
      const k = "huysync.look";
      const was = JSON.parse(localStorage.getItem(k) ?? "{}");
      localStorage.setItem(k, JSON.stringify({ ...was, mode }));
    }, theme);
    for (const size of SIZES) {
      await page.setViewport({ width: Math.round(size.w), height: size.h, deviceScaleFactor: size.dpr, isMobile: !!size.touch, hasTouch: !!size.touch });
      for (const screen of SCREENS) {
        await page.goto(`${base}?tab=${screen}`);
        await page.waitForSelector(`[data-testid="view-${screen}"]`, { timeout: 8000 }).catch(() => {});
        await new Promise((r) => setTimeout(r, 700));
        const where = `${screen} ${size.name} ${theme}`;
        const r = await page.evaluate((touch) => {
          const res = { overflow: 0, outside: [], contrast: [], small: [], scrollbar: "" };
          const doc = document.scrollingElement;
          res.overflow = Math.max(0, doc.scrollWidth - window.innerWidth);
          res.scrollbar = getComputedStyle(document.documentElement).scrollbarWidth;
          const inScroller = (el) => {
            for (let p = el.parentElement; p; p = p.parentElement) {
              const o = getComputedStyle(p).overflowX;
              if (o === "auto" || o === "scroll" || o === "hidden") return true;
            }
            return false;
          };
          const visible = (el) => {
            const s = getComputedStyle(el);
            const b = el.getBoundingClientRect();
            return s.visibility !== "hidden" && s.display !== "none" && Number(s.opacity) > 0.05 && b.width > 0 && b.height > 0;
          };
          const label = (el) => (el.getAttribute("data-testid") || el.getAttribute("aria-label") || el.textContent || el.tagName).trim().slice(0, 50);
          for (const el of document.querySelectorAll("main *, header *, nav *")) {
            if (!visible(el)) continue;
            const b = el.getBoundingClientRect();
            if ((b.right > window.innerWidth + 1 || b.left < -1) && !inScroller(el) && res.outside.length < 8) res.outside.push(label(el));
          }
          // Contrast of text against the first solid background behind it.
          const rgb = (c) => {
            const m = c.match(/rgba?\(([^)]+)\)/);
            if (!m) return null;
            const [r, g, b, a = 1] = m[1].split(/[ ,/]+/).filter(Boolean).map(Number);
            return { r, g, b, a };
          };
          const lum = ({ r, g, b }) => {
            const f = (v) => {
              v /= 255;
              return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4;
            };
            return 0.2126 * f(r) + 0.7152 * f(g) + 0.0722 * f(b);
          };
          const bgOf = (el) => {
            for (let p = el; p; p = p.parentElement) {
              const c = rgb(getComputedStyle(p).backgroundColor);
              if (c && c.a > 0.85) return c;
            }
            return rgb(getComputedStyle(document.body).backgroundColor) ?? { r: 0, g: 0, b: 0, a: 1 };
          };
          const seen = new Set();
          for (const el of document.querySelectorAll("main *, header *, nav *")) {
            if (!visible(el) || res.contrast.length >= 8) continue;
            const own = [...el.childNodes].some((n) => n.nodeType === 3 && n.textContent.trim().length > 1);
            if (!own) continue;
            const s = getComputedStyle(el);
            const fg = rgb(s.color);
            if (!fg || fg.a < 0.3) continue;
            const bg = bgOf(el);
            // Blend a translucent text colour onto its background, as the eye sees it.
            const mix = { r: fg.r * fg.a + bg.r * (1 - fg.a), g: fg.g * fg.a + bg.g * (1 - fg.a), b: fg.b * fg.a + bg.b * (1 - fg.a) };
            const L1 = lum(mix);
            const L2 = lum(bg);
            const ratio = (Math.max(L1, L2) + 0.05) / (Math.min(L1, L2) + 0.05);
            const big = parseFloat(s.fontSize) >= 24 || (parseFloat(s.fontSize) >= 18.66 && Number(s.fontWeight) >= 700);
            if (ratio < (big ? 3 : 4.5) && !el.closest("[disabled],[aria-disabled=true]")) {
              const key = label(el);
              if (!seen.has(key)) {
                seen.add(key);
                res.contrast.push(`${key} ${ratio.toFixed(2)}:1`);
              }
            }
          }
          if (touch) {
            for (const el of document.querySelectorAll("main button, main a, main input, nav button, header button")) {
              if (!visible(el) || res.small.length >= 8) continue;
              const b = el.getBoundingClientRect();
              if (b.height < 32 || b.width < 32) res.small.push(`${label(el)} ${Math.round(b.width)}x${Math.round(b.height)}`);
            }
          }
          return res;
        }, !!size.touch);
        const file = `${screen}-${size.name.replace(/[@%]/g, "_")}-${theme}.png`;
        await page.screenshot({ path: join(out, file) });
        if (r.overflow > 0) findings.push({ where, kind: "sideways scroll", detail: `${r.overflow} px`, file });
        if (r.outside.length) findings.push({ where, kind: "past the edge", detail: r.outside.join(" | "), file });
        if (r.contrast.length) findings.push({ where, kind: "contrast", detail: r.contrast.join(" | "), file });
        if (r.small.length) findings.push({ where, kind: "small target", detail: r.small.join(" | "), file });
        if (r.scrollbar !== "none") findings.push({ where, kind: "native scrollbar", detail: r.scrollbar, file });
      }
    }
  }
} finally {
  writeFileSync(join(out, "findings.json"), JSON.stringify(findings, null, 1));
  await browser.close();
  daemon.kill();
  // The browser profile and the daemon's state: /tmp is often memory, and 43 runs left 800 MB there.
  rmSync(tmp, { recursive: true, force: true });
}
const kinds = {};
for (const f of findings) kinds[f.kind] = (kinds[f.kind] ?? 0) + 1;
console.log(`${findings.length} findings in ${SCREENS.length * SIZES.length * 2} pages:`, kinds);
console.log(`screenshots and findings.json in ${out}`);
