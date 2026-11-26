// Scrolling smoothness on a slow machine: the CPU throttled four times (a stand-in for an older laptop),
// each long screen scrolled from top to bottom and back, every frame's time recorded in the page. Prints
// the median and 95th percentile frame time per screen; a 60 fps scroll keeps the 95th under 20 ms.
//
//   node e2e/perf.mjs --daemon ../../build/debug/apps/huysyncd/huysyncd --chrome /usr/bin/google-chrome
//   options: --throttle N (CPU slowdown, default 4), --p95-ms N (default 20), --software (no GPU)
// A screen shorter than the window does not scroll and reports no frames.
import { spawn } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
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
const throttle = Number(arg("--throttle", "4"));
const budget = Number(arg("--p95-ms", "20"));

const tmp = mkdtempSync(join(tmpdir(), "huysync-perf-"));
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
  // Drawn with the machine's GPU, as a desktop browser is; --software draws without it (headless's default).
  args: ["--no-first-run", "--no-default-browser-check", "--disable-extensions",
    ...(process.argv.includes("--software") ? [] : ["--enable-gpu", "--enable-gpu-rasterization", "--ignore-gpu-blocklist", "--use-angle=default"])] });
let failed = false;
try {
  const page = await browser.newPage();
  await page.setViewport({ width: 1366, height: 768 });
  await page.goto(url);
  await page.waitForSelector('[data-testid="wizard"]', { timeout: 10000 });
  const ids = await page.$$eval('[data-testid^="wizard-add-"]', (bs) => bs.map((b) => b.getAttribute("data-testid")));
  for (const id of ids) {
    await page.click(`[data-testid="${id}"]`);
    await new Promise((r) => setTimeout(r, 300));
  }
  await new Promise((r) => setTimeout(r, 1200));
  await page.click('[data-testid="wizard-done"]');
  await page.waitForSelector('[data-testid="sync-hero"]', { timeout: 5000 });
  const base = page.url().split("#")[0].split("?")[0];
  const cdp = await page.createCDPSession();
  for (const screen of ["settings", "speakers", "home"]) {
    await page.goto(`${base}?tab=${screen}`);
    await page.waitForSelector(`[data-testid="view-${screen}"]`, { timeout: 8000 });
    if (screen === "settings") {
      // Open every section, so the page is as long as it gets.
      await page.$$eval('[data-testid^="section-"]', (bs) => bs.forEach((b) => b.getAttribute("aria-expanded") !== "true" && b.click()));
    }
    await new Promise((r) => setTimeout(r, 1000));
    await cdp.send("Emulation.setCPUThrottlingRate", { rate: throttle });
    const frames = await page.evaluate(
      () =>
        new Promise((done) => {
          const s = document.scrollingElement;
          const end = s.scrollHeight - innerHeight;
          const times = [];
          let last = performance.now();
          let y = 0;
          let dir = 1;
          const step = () => {
            const now = performance.now();
            times.push(now - last);
            last = now;
            y += dir * 40; // a steady wheel: 40 px a frame, 2400 px a second at 60 fps
            if (y >= end) dir = -1;
            s.scrollTop = Math.max(0, Math.min(end, y));
            if (dir < 0 && y <= 0) done(times.slice(2));
            else requestAnimationFrame(step);
          };
          requestAnimationFrame(step);
        }),
    );
    await cdp.send("Emulation.setCPUThrottlingRate", { rate: 1 });
    const sorted = [...frames].sort((a, b) => a - b);
    const q = (p) => sorted[Math.min(sorted.length - 1, Math.floor(p * sorted.length))] ?? 0;
    const p95 = q(0.95);
    const slow = frames.filter((t) => t > 20).length;
    const ok = p95 <= budget;
    if (!ok) failed = true;
    console.log(
      `${ok ? "ok  " : "FAIL"} ${screen}: ${frames.length} frames, median ${q(0.5).toFixed(1)} ms, p95 ${p95.toFixed(1)} ms, ` +
        `${slow} over 20 ms (CPU ×${throttle})`,
    );
  }
} finally {
  await browser.close();
  daemon.kill();
  // The browser profile and the daemon's state: /tmp is often memory, and 43 runs left 800 MB there.
  rmSync(tmp, { recursive: true, force: true });
}
process.exit(failed ? 1 : 0);
