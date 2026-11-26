// The web UI in a real browser against a simulated daemon: starts huysyncd --backend fake in a temporary
// directory, opens the page in the Chrome already on this machine (headless, through puppeteer-core, which
// downloads nothing), and works every tab. Any console error, page error or blocked request fails it.
// Only 127.0.0.1 is reachable from the page: the bundle must work with no network.
//   node e2e/run.mjs [--daemon PATH] [--chrome PATH] [--shots DIR]
import { spawn } from "node:child_process";
import { mkdtempSync, mkdirSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

import puppeteer from "puppeteer-core";

import { makeVideo } from "./make_video.mjs";

import { crossoverDb, eqDb } from "../src/dsp/eq.ts";

const here = fileURLToPath(new URL(".", import.meta.url));
const arg = (name, fallback) => {
  const i = process.argv.indexOf(name);
  return i > 0 ? process.argv[i + 1] : fallback;
};
const daemonPath = resolve(
  arg("--daemon", join(here, "../../../build/debug/apps/huysyncd/huysyncd")),
);
const chromePath = arg("--chrome", "/usr/bin/google-chrome");
const shots = arg("--shots", "");

const tmp = mkdtempSync(join(tmpdir(), "huysync-e2e-"));
const failures = [];
const check = (ok, what) => {
  if (!ok) failures.push(what);
  console.log(`${ok ? "ok  " : "FAIL"} ${what}`);
};

// A free TCP port on loopback, for the phone remote's listener (kept on 127.0.0.1 in tests).
async function freePort() {
  const { createServer } = await import("node:net");
  return new Promise((ok) => {
    const s = createServer();
    s.listen(0, "127.0.0.1", () => {
      const { port } = s.address();
      s.close(() => ok(port));
    });
  });
}
const remotePort = await freePort();

function startDaemon() {
  const env = { ...process.env };
  delete env.LD_LIBRARY_PATH; // some Nix profiles point it at a different glibc
  const child = spawn(
    daemonPath,
    [
      "--backend",
      "fake",
      "--http",
      "0",
      "--no-realtime",
      "--fake-devices",
      "3",
      "--socket",
      join(tmp, "sock"),
      "--config-dir",
      join(tmp, "config"),
      "--state-dir",
      join(tmp, "state"),
      "--webui-dir",
      join(here, "../dist"),
      "--remote",
      String(remotePort),
      "--remote-bind",
      "127.0.0.1",
      // The simulated daemon's file chooser opens nothing: it picks this file (written before it is used).
      "--fake-pick",
      join(tmp, "e2e.wav"),
    ],
    { env, stdio: ["ignore", "pipe", "pipe"] },
  );
  return new Promise((ok, fail) => {
    let text = "";
    const timer = setTimeout(
      () => fail(new Error(`no address from huysyncd:\n${text}`)),
      15000,
    );
    const read = (b) => {
      text += b.toString();
      const m = /http:\/\/127\.0\.0\.1:(\d+)\/#token=([0-9a-f]{64})/.exec(text);
      if (m) {
        clearTimeout(timer);
        ok({ child, port: Number(m[1]), token: m[2], log: () => text });
      }
    };
    child.stdout.on("data", read);
    child.stderr.on("data", read);
    child.on("exit", (code, signal) => {
      text += `\n[huysyncd exited: code ${code}, signal ${signal}]\n`;
      fail(new Error(`huysyncd exited (${code}):\n${text}`));
    });
  });
}

// A second client, to check what the page did from the daemon's side: one-shot requests to /api/rpc.
function rpc(port, token) {
  let id = 1;
  return {
    call: async (method, params = {}) => {
      const r = await fetch(`http://127.0.0.1:${port}/api/rpc`, {
        method: "POST",
        headers: {
          Authorization: `Bearer ${token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({
          jsonrpc: "2.0",
          huysync: 1,
          id: id++,
          method,
          params,
        }),
      });
      return r.json();
    },
    close: () => {},
  };
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(what, f, ms = 10000) {
  const end = Date.now() + ms;
  for (;;) {
    try {
      if (await f()) return true;
    } catch {
      /* not yet */
    }
    if (Date.now() > end) {
      check(false, `${what} (timed out)`);
      return false;
    }
    await sleep(100);
  }
}

let daemon;
let browser;
let page; // the page under test, kept for a last picture when the run stops
const problems = []; // console errors, page errors, outside requests
try {
  daemon = await startDaemon();
  const { port, token } = daemon;
  const api = rpc(port, token);
  const chromeEnv = { ...process.env };
  delete chromeEnv.LD_LIBRARY_PATH;
  browser = await puppeteer.launch({
    executablePath: chromePath,
    env: chromeEnv,
    headless: true,
    userDataDir: join(tmp, "chrome"),
    args: [
      "--no-first-run",
      "--no-default-browser-check",
      "--disable-extensions",
    ],
    // The phone listener is HTTPS with this test daemon's own, fresh authority, which this browser has
    // never been told to trust; the certificate chain itself is checked by tests/integration (remote_05).
    acceptInsecureCerts: true,
  });
  page = await browser.newPage();
  await page.setViewport({ width: 1280, height: 900 });
  page.on("console", (m) => {
    if (m.type() === "error" || m.type() === "warning")
      problems.push(`console ${m.type()}: ${m.text()}`);
  });
  page.on("pageerror", (e) => problems.push(`page error: ${e.message}`));
  page.on("response", (r) => {
    if (r.status() >= 400) problems.push(`HTTP ${r.status()} for ${r.url()}`);
  });
  // Where a blocked style or script came from, not only that it was blocked.
  await page.evaluateOnNewDocument(() => {
    document.addEventListener("securitypolicyviolation", (e) =>
      console.error(
        `CSP ${e.violatedDirective} blocked ${e.blockedURI} at ${e.sourceFile}:${e.lineNumber}:${e.columnNumber} sample ${e.sample}`,
      ),
    );
  });
  await page.setRequestInterception(true);
  page.on("request", (r) => {
    const u = new URL(r.url());
    // data: is the fonts inlined into style.css (the page's policy allows them and nothing else).
    if (u.hostname === "127.0.0.1" || u.protocol === "data:") r.continue();
    else {
      problems.push(`request outside the machine: ${r.url()}`);
      r.abort();
    }
  });
  const shot = async (name) => {
    if (!shots) return;
    mkdirSync(shots, { recursive: true });
    await page.screenshot({ path: join(shots, `${name}.png`), fullPage: true });
  };
  // The areas since U1: the old names land where their screens went.
  const AREA = {
    overview: "home",
    mixer: "home",
    eq: "sound",
    devices: "speakers",
  };
  const tab = async (name) => {
    const area = AREA[name] ?? name;
    await page.click(`[data-testid="tab-${area}"]`);
    await page.waitForSelector(`[data-testid="view-${area}"]`, {
      timeout: 5000,
    });
    await sleep(400);
  };
  // Sound's own tabs (U4): eq, listening, scenes, lip, source.
  // A form in a sheet: there, and done sliding up (a click while it moves can land off the window).
  // The previous sheet gone (it closes once its request is answered, a moment after the daemon's state
  // shows the change): a click while it closes would land on its scrim.
  const sheetGone = () => page.waitForFunction(() => !document.querySelector(".g-sheet"), { timeout: 5000 });
  const sheetOpen = async (id) => {
    await page.waitForSelector(`[data-testid="${id}"]`, { timeout: 5000 });
    await page.waitForFunction(
      () => (document.querySelector(".g-sheet")?.getAnimations() ?? []).every((a) => a.playState === "finished"),
      { timeout: 5000 },
    );
  };
  const soundTab = async (id, pg = page) => {
    await pg.$eval(`[data-testid="sound-tab-${id}"]`, (e) => e.click());
    await pg.waitForSelector(
      `[data-testid="sound-tab-${id}"][aria-selected="true"]`,
      { timeout: 5000 },
    );
    await sleep(200);
  };
  // Settings' folding sections (U6) are closed until opened; their parts are hidden meanwhile.
  const openSection = async (...ids) => {
    for (const id of ids) {
      const sel = `[data-testid="section-${id}"]`;
      await page.waitForSelector(sel, { timeout: 5000 });
      if (
        (await page.$eval(sel, (b) => b.getAttribute("aria-expanded"))) !==
        "true"
      )
        await page.$eval(sel, (b) => b.click());
      await page.waitForSelector(`${sel}[aria-expanded="true"]`, {
        timeout: 5000,
      });
    }
    await sleep(200);
  };
  // On a phone the areas are in the tab bar; on a computer, in the sidebar.
  // At phone width (U7) the bar has Now, Speakers, Sound, Send and More; Room, Tune and Settings are under More.
  const area = async (pg, name) => {
    const visible = async (sel) => {
      const el = await pg.$(sel);
      return !!el && (await el.evaluate((e) => e.offsetParent !== null));
    };
    if (await visible(`[data-testid="tabbar-${name}"]`)) {
      await pg.click(`[data-testid="tabbar-${name}"]`);
    } else if (await visible('[data-testid="tabbar-more"]')) {
      await pg.click('[data-testid="tabbar-more"]');
      await pg.waitForSelector(`[data-testid="more-${name}"]`, {
        timeout: 5000,
      });
      await pg.click(`[data-testid="more-${name}"]`);
    } else {
      await pg.click(`[data-testid="tab-${name}"]`);
    }
    await pg.waitForSelector(`[data-testid="view-${name}"]`, { timeout: 5000 });
  };
  const text = () => page.evaluate(() => document.body.innerText);

  await page.goto(`http://127.0.0.1:${port}/#token=${token}`);
  await until("the page connects", async () =>
    /\bconnected\b/.test(
      await page.$eval(
        '[data-testid="connection"]',
        (e) => e.textContent ?? "",
      ),
    ),
  );
  check(!page.url().includes("token="), "the token leaves the address bar");

  // First run: the wizard, then three outputs.
  await page.waitForSelector('[data-testid="wizard"]', { timeout: 5000 });
  check(true, "an empty group shows the set-up wizard");
  await shot("0-wizard");
  const outputs = (await api.call("device.list")).result.outputs.map(
    (o) => o.id,
  );
  for (const id of outputs) {
    await page.click(`[data-testid="wizard-add-${id}"]`);
    await sleep(200);
  }
  await until(
    "the outputs joined the group",
    async () => (await api.call("state.get")).result.group.members.length === 3,
  );
  await shot("0-wizard-filled");
  await page.click('[data-testid="wizard-done"]');
  await page.waitForSelector('[data-testid="sync-hero"]', { timeout: 5000 });
  // What plays is chosen on Sound (U2): the board's Home has no source buttons.
  await tab("sound");
  await soundTab("source");
  await page.waitForSelector('[data-testid="source-tone"]', { timeout: 5000 });
  await sheetGone();
  await page.click('[data-testid="source-tone"]');
  await tab("home");
  await until(
    "the tone plays",
    async () => (await api.call("engine.status")).result.source_active === true,
  );
  // Every source the daemon offers has a button (U11): the ones that need settings open a form.
  await tab("sound");
  await soundTab("source");
  const kinds = (await api.call("source.list")).result.kinds.map((k) => k.kind);
  for (const k of kinds)
    check(
      (await page.$(`[data-testid="source-${k}"]`)) !== null,
      `What plays has a button for ${k}`,
    );
  // The chosen Sound tab is readable: its label stands out from its own background (it was white on
  // near-white in the dark themes).
  const tabContrast = await page.$eval(
    '[data-testid="sound-tab-source"]',
    (el) => {
      const rgb = (c) => c.match(/[\d.]+/g).map(Number);
      const lum = ([r, g, b]) =>
        [r, g, b]
          .map((v) => v / 255)
          .map((v) => (v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4))
          .reduce((a, v, i) => a + v * [0.2126, 0.7152, 0.0722][i], 0);
      const cs = getComputedStyle(el);
      // The tab's tint is translucent: lay it over the bar's own background.
      const back = rgb(getComputedStyle(el.parentElement).backgroundColor);
      const tint = rgb(cs.backgroundColor);
      const a = tint[3] ?? 1;
      const under = back.length === 4 && back[3] === 0 ? [20, 20, 22] : back;
      const bg = [0, 1, 2].map((i) => tint[i] * a + under[i] * (1 - a));
      const fg = lum(rgb(cs.color));
      const b = lum(bg);
      return (Math.max(fg, b) + 0.05) / (Math.min(fg, b) + 0.05);
    },
  );
  check(
    tabContrast >= 4.5,
    `the chosen Sound tab is readable (${tabContrast.toFixed(1)}:1)`,
  );
  if (kinds.includes("network")) {
    await page.click('[data-testid="source-network"]');
    await sheetOpen("source-form-network");
    const key = await page.$eval('[data-testid="source-token"]', (e) =>
      e.innerText.trim(),
    );
    check(/^[0-9a-f]{64}$/.test(key), "the network source offers a sender key");
    await page.click('[data-testid="source-play-network"]');
    await until(
      "the network source listens",
      async () =>
        (await api.call("state.get")).result.source.kind === "network",
    );
  }
  const wav = join(tmp, "e2e.wav");
  {
    const frames = 48000;
    const b = Buffer.alloc(44 + frames * 4);
    b.write("RIFF", 0);
    b.writeUInt32LE(36 + frames * 4, 4);
    b.write("WAVEfmt ", 8);
    b.writeUInt32LE(16, 16);
    b.writeUInt16LE(1, 20);
    b.writeUInt16LE(2, 22);
    b.writeUInt32LE(48000, 24);
    b.writeUInt32LE(48000 * 4, 28);
    b.writeUInt16LE(4, 32);
    b.writeUInt16LE(16, 34);
    b.write("data", 36);
    b.writeUInt32LE(frames * 4, 40);
    writeFileSync(wav, b);
  }
  await sheetGone();
  await page.click('[data-testid="source-file"]');
  await sheetOpen("source-form-file");
  // On the computer, the desktop's file chooser picks the file and it plays (the simulated daemon's chooser
  // picks the test file without opening anything).
  await page.click('[data-testid="source-choose-file"]');
  await until(
    "Choose a file plays the file picked",
    async () => (await api.call("state.get")).result.source.kind === "file",
  );
  await sheetGone();
  await api.call("source.select", { kind: "tone" });
  await page.click('[data-testid="source-file"]');
  await sheetOpen("source-form-file");
  await page.type('[data-testid="source-form-file"] input', wav);
  await page.click('[data-testid="source-play-file"]');
  await until(
    "the file plays",
    async () => (await api.call("state.get")).result.source.kind === "file",
  );
  await sheetGone();
  await page.click('[data-testid="source-mix"]');
  await sheetOpen("source-form-mix");
  await page.click('[data-testid="mix-pick-tone"]');
  await page.click('[data-testid="mix-pick-click"]');
  await page.click('[data-testid="source-play-mix"]');
  await until(
    "the mix plays",
    async () => (await api.call("state.get")).result.source.mix.length === 2,
  );
  await sheetGone();
  await page.click('[data-testid="source-tone"]');
  await tab("home");
  await until(
    "the tone plays again",
    async () => (await api.call("state.get")).result.source.kind === "tone",
  );
  await until(
    "the sync figure shows",
    async () =>
      /\d+\.\d{2}\s*ms/.test(
        await page.$eval('[data-testid="sync-hero"]', (e) => e.innerText),
      ),
    15000,
  );
  const told = (await api.call("engine.status")).result.lipsync_ms;
  await until("the lip-sync figure shows", async () =>
    (await text()).includes(`Video waits ${told.toFixed(0)} ms`),
  );
  await sleep(1500);
  await shot("1-overview");

  // Mixer: the first output's volume, with the keyboard on its slider.
  await tab("mixer");
  const first = outputs[0];
  const before = (await api.call("state.get")).result.outputs[first].gain;
  await page.focus(`[data-testid="gain-${first}"]`);
  for (let i = 0; i < 6; ++i) await page.keyboard.press("ArrowLeft");
  await until(
    "the volume key reached the daemon",
    async () =>
      (await api.call("state.get")).result.outputs[first].gain < before,
  );
  await shot("2-mixer");

  // Equalizer: a band added to the first output; the drawn curve is the daemon's response.
  await tab("sound");
  await soundTab("eq");
  await page.$eval(`[data-testid="eq-target-${first}"]`, (e) => e.click());
  await page.waitForSelector(
    `[data-testid="eq-target-${first}"][aria-checked="true"]`,
    { timeout: 5000 },
  );
  await page.click('[data-testid="add-band"]');
  await until(
    "the band reached the daemon",
    async () =>
      (await api.call("state.get")).result.outputs[first].eq.length === 1,
  );
  await api.call("output.set_eq", {
    id: first,
    bands: [{ type: "peaking", frequency_hz: 1000, q: 1.4, gain_db: 6 }],
  });
  await api.call("output.set_crossover", { id: first, high_pass_hz: 80 });
  const resp = (await api.call("output.response", { id: first, points: 31 }))
    .result;
  const st = (await api.call("state.get")).result;
  let worst = 0;
  resp.hz.forEach((hz, i) => {
    const mine =
      eqDb(st.outputs[first].eq, hz) +
      crossoverDb(st.outputs[first].crossover, hz) +
      eqDb(st.group.eq.bands, hz);
    worst = Math.max(worst, Math.abs(mine - resp.db[i]));
  });
  check(
    worst < 0.01,
    `the web curve equals the daemon's response (worst ${worst.toExponential(2)} dB)`,
  );
  // Copy that equaliser to the second output with its button.
  const second = outputs[1];
  await page.waitForSelector('[data-testid="copy-eq"] button', {
    timeout: 5000,
  });
  await page.$eval('[data-testid="copy-eq"] button', (b) => b.click()); // a toast may sit over it
  await until(
    "the copy reached the daemon",
    async () =>
      (await api.call("state.get")).result.outputs[second].eq.length === 1,
  );
  await sleep(500);
  await shot("3-equalizer");
  // The whole group: a layout sets every output at once (party: everything mono).
  await page.$eval('[data-testid="eq-target-group"]', (e) => e.click());
  await soundTab("listening");
  await page.waitForSelector('[data-testid="layout"]', { timeout: 5000 });
  for (const t of await page.$$('[data-testid="layout"] [role="radio"]')) {
    if ((await t.evaluate((e) => e.textContent)) === "Party") await t.click();
  }
  await page.click('[data-testid="apply-layout"]');
  await until(
    "the layout reached the daemon",
    async () => (await api.call("state.get")).result.group.layout === "party",
  );
  await shot("3b-layout");
  // P26: surround from stereo with the group's three outputs, drawn where they stand; 5.1 needs six.
  const pickLayout = async (name) => {
    for (const t of await page.$$('[data-testid="layout"] [role="radio"]')) {
      if ((await t.evaluate((e) => e.textContent)) === name) await t.click();
    }
  };
  await pickLayout("5.1");
  check(
    await page.$eval(
      '[data-testid="apply-layout"]',
      (b) => b.disabled || b.getAttribute("aria-disabled") === "true",
    ),
    "5.1 cannot be applied to three outputs",
  );
  await pickLayout("3.0");
  await page.click('[data-testid="apply-layout"]');
  await until(
    "3.0 reached the daemon",
    async () => (await api.call("state.get")).result.group.layout === "3.0",
  );
  await until("the plan shows a centre", async () =>
    (
      await page.$eval(
        '[data-testid="layout-plan"]',
        (e) => e.textContent ?? "",
      )
    ).includes("C"),
  );
  await shot("3c-surround");
  await pickLayout("Party");
  await page.click('[data-testid="apply-layout"]');
  await until(
    "party again",
    async () => (await api.call("state.get")).result.group.layout === "party",
  );

  // Scenes and sound: save a scene, night mode on, apply it again.
  await tab("sound");
  await soundTab("scenes");
  await page.type('input[placeholder="Movie, Party, Night…"]', "Evening");
  await page.$eval('[data-testid="save-scene"]', (b) => b.click()); // notices may lie over it
  await until("the scene was saved", async () =>
    (await api.call("scene.list")).result.scenes.some(
      (s) => s.name === "Evening",
    ),
  );
  await soundTab("listening");
  await page.$eval('[data-testid="night"]', (e) =>
    (e.matches('[role="switch"]')
      ? e
      : e.querySelector('[role="switch"]')
    )?.click(),
  );
  await until(
    "night mode reached the daemon",
    async () => (await api.call("state.get")).result.group.night === true,
  );
  await soundTab("scenes");
  await page.waitForSelector('[data-testid="scene-Evening"]', {
    timeout: 5000,
  });
  await page.click('[data-testid="scene-Evening"]');
  await until(
    "the scene was applied",
    async () =>
      (await api.call("state.get")).result.group.scene.current === "Evening",
  );
  await shot("4-sound");

  // Room: measuring needs a microphone; the simulated daemon has none, and says so.
  await tab("room");
  await page.waitForSelector('[data-testid="calibration"]', { timeout: 5000 });
  check(
    (await page.$$('[data-testid="calibration"] [role="row"]')).length ===
      outputs.length + 1 &&
      (await page.$eval('[data-testid="room-seat"]', (b) => b.disabled)),
    "the room tab has latency calibration with a row per output",
  );
  // Every figure sits under its heading: one column template for the heading and the rows.
  const misaligned = await page.$$eval('[data-testid="room-timing"] [role="row"]', (rows) => {
    const right = (row, i) => row.children[i]?.getBoundingClientRect().right ?? 0;
    const head = rows[0];
    return rows.slice(1).flatMap((r) => [1].map((i) => Math.abs(right(r, i) - right(head, i))));
  });
  check(
    misaligned.length > 0 && misaligned.every((d) => d <= 1),
    `Room's Lag column lines up with its heading (${misaligned.map((d) => d.toFixed(1)).join(", ")} px)`,
  );
  await page.click('[data-testid="room-measure"]');
  await sleep(1000);
  check((await text()).length > 0, "the room tab renders");
  await shot("5-room");

  await tab("devices");
  for (const id of outputs)
    check(
      !!(await page.$(`[data-testid="device-${id}"]`)),
      `devices lists ${id}`,
    );
  await shot("6-devices");
  // P23: self-heal is off until asked for; the switch reaches the daemon, and back.
  const flipHeal = () =>
    page.$eval('[data-testid="self-heal"]', (e) =>
      (e.matches('[role="switch"]')
        ? e
        : e.querySelector('[role="switch"]')
      )?.click(),
    );
  check(
    (await api.call("state.get")).result.group.self_heal.enabled === false,
    "self-heal is off by default",
  );
  await flipHeal();
  await until(
    "self-heal reached the daemon",
    async () =>
      (await api.call("state.get")).result.group.self_heal.enabled === true,
  );
  // The page shows it on before it is switched off: clicking earlier would ask for "on" again.
  await until(
    "the page shows self-heal on",
    async () =>
      (await page.$eval('[data-testid="self-heal"]', (e) =>
        e.getAttribute("aria-checked"),
      )) === "true",
  );
  await flipHeal();
  await until(
    "self-heal is off again",
    async () =>
      (await api.call("state.get")).result.group.self_heal.enabled === false,
  );
  await tab("tune");
  check(
    !!(await page.$(`[data-testid="tune-${first}"]`)),
    "tune shows each output",
  );
  // P24: the computer shows the lip-sync test page full screen, and the correction can be nudged by hand.
  await tab("sound");
  await soundTab("lip");
  check(
    (
      await page.$eval('[data-testid="lipsync-figure"]', (e) => e.textContent)
    ).includes(
      String(
        Math.round((await api.call("state.get")).result.engine.lipsync_ms),
      ),
    ),
    "Sound's lip sync shows what video players are told",
  );
  await shot("4b-lipsync");
  await page.click('[data-testid="lipsync-show"]');
  await page.waitForSelector('[data-testid="lipsync-test-page"]', {
    timeout: 5000,
  });
  check(true, "the lip-sync test page opens");
  await page.click('[data-testid="lipsync-test-page"]');
  await until(
    "the test page closes",
    async () => !(await page.$('[data-testid="lipsync-test-page"]')),
  );
  check(
    !(await page.$('[data-testid="lipsync-film"]')),
    "the computer does not film itself",
  );
  await page.$$eval('[data-testid="lipsync"] button', (bs) =>
    bs.find((b) => b.textContent?.trim() === "+10")?.click(),
  );
  await until(
    "the correction reached the daemon",
    async () =>
      (await api.call("state.get")).result.engine.lipsync_trim_ms === 10,
  );
  await api.call("lipsync.set_trim", { trim_ms: 0 });
  await tab("tune");
  // Line the first speaker up against the second: the second is the reference, the first is moved.
  await page.$eval(`[data-testid="tune-ref-${outputs[1]}"]`, (b) => b.click());
  await page.$eval(`[data-testid="tune-adjust-${first}"]`, (b) => b.click());
  await page.waitForSelector(`[data-testid="trim-${first}"]`, {
    timeout: 5000,
  });
  await shot("7b-tune");
  await page.focus(`[data-testid="trim-${first}"]`);
  for (let i = 0; i < 4; ++i) await page.keyboard.press("ArrowRight");
  await until(
    "the trim reached the daemon",
    async () => (await api.call("state.get")).result.outputs[first].trim_ms > 0,
  );
  await shot("7-tune");
  // The whole trim range, not the old ±50 ms: 6 × 10 ms more is past it.
  await page.focus(`[data-testid="trim-${first}"]`);
  await page.keyboard.down("Shift");
  for (let i = 0; i < 6; ++i) await page.keyboard.press("ArrowRight");
  await page.keyboard.up("Shift");
  await until(
    "a trim past 50 ms reached the daemon",
    async () => (await api.call("state.get")).result.outputs[first].trim_ms > 50,
  );
  await api.call("output.set_trim", { id: first, trim_ms: 0 });
  const span = () => page.$eval('[data-testid="tune-span"]', (e) => e.textContent);
  const spanBefore = await span();
  await page.click('[data-testid="tune-zoom-in"]');
  check((await span()) !== spanBefore, `the latency map zooms in (${spanBefore} to ${await span()})`);
  for (let i = 0; i < 12; ++i) await page.click('[data-testid="tune-zoom-out"]');
  check((await span()) === "±2 s", "the latency map zooms out to ±2 s");
  // The page's own scrollbar is ours, not the browser's.
  check(
    await page.evaluate(() => getComputedStyle(document.documentElement).scrollbarWidth === "none"),
    "the browser's scrollbar is hidden",
  );
  await tab("settings");
  // Scrolled, the header is opaque: nothing shows through under the title.
  await page.evaluate(() => window.scrollTo(0, 400));
  await new Promise((r) => setTimeout(r, 300));
  {
    // The header, scrolled: the shrunk title on the command bar's centre line, the bar centred on the
    // page; and the sidebar where it was (it scrolled away with the page once).
    const g = await page.evaluate(() => {
      const r = (q) => document.querySelector(q).getBoundingClientRect();
      const h = r(".g-ttl h1");
      const c = r(".g-cmd");
      const p = r(".g-page");
      return {
        title: (h.top + h.bottom) / 2 - (c.top + c.bottom) / 2,
        centre: (c.left + c.right) / 2 - (p.left + p.right) / 2,
        side: r(".g-sidebar").top,
      };
    });
    check(Math.abs(g.title) <= 1, `the shrunk title sits on the command bar's line (${g.title.toFixed(1)} px)`);
    check(Math.abs(g.centre) <= 1, `the command bar is centred on the page (${g.centre.toFixed(1)} px)`);
    check(Math.abs(g.side - 8) <= 1, `the sidebar stays put when the page scrolls (top ${g.side.toFixed(1)} px)`);
  }
  await until(
    "the header turns opaque when the page is scrolled",
    async () => page.$eval(".g-hdr", (h) => h.hasAttribute("data-scrolled")),
    3000,
  );
  check(
    await page.$eval(".g-hdr-bg", (b) => Number(getComputedStyle(b).opacity) > 0.99),
    "the header's bar is opaque once scrolled",
  );
  await page.evaluate(() => window.scrollTo(0, 0));
  // Settings' sections are in the app's sidebar, under Settings (one column of navigation, not two), and
  // the page's own strip is hidden while the wide sidebar shows them.
  check(
    await page.$eval('[data-testid="settings-rail"]', (r) => getComputedStyle(r).display === "none"),
    "beside the wide sidebar, Settings has no second rail",
  );
  await page.click('[data-testid="subnav-outputs"]');
  await until(
    "the sidebar's Outputs opens Outputs",
    async () =>
      (await page.$eval('[data-testid="section-outputs"]', (b) => b.getAttribute("aria-expanded"))) === "true",
    3000,
  );
  await page.evaluate(() => window.scrollTo(0, 0));
  await openSection(
    "receivers",
    "mqtt",
    "profiles",
    "engine",
    "config",
    "health",
    "zones",
  );
  // The drawn scrollbar (ui/Scrollbars.tsx): it shows while the page scrolls and fades after; dragging it
  // scrolls the page and names the section under the top of the track. No area anywhere shows the
  // browser's own bar.
  {
    await page.evaluate(() => window.scrollTo(0, 0));
    await sleep(100);
    await page.evaluate(() => window.scrollBy(0, 300));
    await sleep(200);
    const shown = () => page.$eval('[data-testid="page-scrollbar"]', (t) => t.hasAttribute("data-on") && t.hasAttribute("data-has"));
    check(await shown(), "the scrollbar shows while the page scrolls");
    await sleep(1600);
    check(!(await shown()), "and fades when it stops");
    await page.evaluate(() => window.scrollBy(0, 10));
    await sleep(200);
    const t = await page.$eval('[data-testid="scroll-thumb"]', (e) => {
      const r = e.getBoundingClientRect();
      return { x: r.left + r.width / 2, y: r.top + r.height / 2 };
    });
    const before = await page.evaluate(() => scrollY);
    await page.mouse.move(t.x, t.y);
    await page.mouse.down();
    for (let d = 30; d <= 150; d += 30) await page.mouse.move(t.x, t.y + d);
    await sleep(150);
    const label = await page.$eval('[data-testid="scroll-label"]', (b) => (b.hasAttribute("data-on") ? b.textContent : ""));
    const after = await page.evaluate(() => scrollY);
    await page.mouse.up();
    check(after > before + 100, `dragging the scrollbar scrolls the page (${before} to ${after})`);
    check(label !== "", `dragging it names the section being read (${label})`);
    check(
      await page.evaluate(() =>
        [...document.querySelectorAll("*")]
          .filter((e) => /auto|scroll/.test(getComputedStyle(e).overflowY + getComputedStyle(e).overflowX))
          .every((e) => getComputedStyle(e).scrollbarWidth === "none"),
      ),
      "no area that scrolls shows the browser's scrollbar",
    );
  }
  // The manual: "?" opens the topic for where you are, its counterpart is one tap away, "Try it" goes
  // there, the command bar finds topics, and /manual is a page of its own that needs no daemon.
  {
    await page.evaluate(() => window.scrollTo(0, 0));
    await tab("room");
    await page.click('[data-testid="header-help"]');
    await page.waitForSelector('[data-testid="manual-topic-room"]', { timeout: 5000 });
    check(true, "? on Room opens the manual at Room");
    await page.click('[data-testid="manual-twin"]');
    await page.waitForSelector('[data-testid="manual-in-depth"][aria-checked="true"]', { timeout: 3000 });
    check(
      (await page.$eval('[data-testid="manual-topic-room"] .m-title', (h) => h.textContent)) === "Acoustic measurement",
      "an Everyday page links to its In depth counterpart",
    );
    // Back walks the manual's own history: to Everyday's Room (the version switch was a step too).
    await page.click('[data-testid="manual-back"]');
    await page.waitForSelector('[data-testid="manual-everyday"][aria-checked="true"]', { timeout: 3000 });
    check(!!(await page.$('[data-testid="manual-topic-room"]')), "Back in the manual goes to where the reader was");
    check(
      !(await page.$eval('[data-testid="manual-forward"]', (b) => b.disabled)),
      "and Forward goes again where Back came from",
    );
    // A figure moves beside the text; a tip can be put away and comes back from the reading settings.
    check(!!(await page.$('[data-testid="manual-topic-room"] .m-figure svg')), "the manual's Room page has its moving picture");
    await page.click('[data-testid="manual-toc-equalizer"]');
    await page.waitForSelector('[data-testid="manual-topic-equalizer"] aside.m-tone-tip', { timeout: 3000 });
    await page.$eval("aside.m-tone-tip .m-callout-x", (b) => b.click());
    await until("Hide folds a tip to a strip where it was", async () => page.$eval("aside.m-tone-tip", (a) => a.hasAttribute("data-folded") && a.offsetHeight > 10), 2000);
    await page.$eval("aside.m-tone-tip", (a) => a.click());
    await until("the strip opens it again", async () => page.$eval("aside.m-tone-tip", (a) => !a.hasAttribute("data-folded")), 2000);
    const tipBox = await page.$eval("aside.m-tone-tip", (a) => getComputedStyle(a).position);
    check(tipBox === "relative", `a tip is part of the text, not floating over it (${tipBox})`);
    // A glossary term explains itself in a card under it, and the card closes.
    await page.click('[data-testid="manual-toc-home"]');
    await page.waitForSelector('[data-testid="manual-topic-home"] dfn.m-term', { timeout: 3000 });
    await page.$eval('[data-testid="manual-topic-home"] dfn.m-term', (d) => d.click());
    await page.waitForSelector('[data-testid="manual-gloss"] .m-gloss-x', { timeout: 2000 });
    const glossBelow = await page.evaluate(() => {
      const t = document.querySelector('[data-testid="manual-topic-home"] dfn.m-term').getBoundingClientRect();
      const g = document.querySelector('[data-testid="manual-gloss"]').getBoundingClientRect();
      return g.top >= t.bottom - 1 || g.bottom <= t.top + 1;
    });
    check(glossBelow, "a term's card sits beside the term, clear of it");
    await page.click('[data-testid="manual-gloss"] .m-gloss-x');
    await until("the card closes, and the manual stays open", async () => !(await page.$('[data-testid="manual-gloss"]')) && !!(await page.$('[data-testid="manual"]')), 2000);
    // The cover is Getting started's alone, and there once, however the reader moves about.
    for (const id of ["getting-started", "home", "getting-started", "equalizer"])
      await page.click(`[data-testid="manual-toc-${id}"]`);
    check((await page.$$(".m-cover")).length === 0, "the cover is not on other topics");
    await page.click('[data-testid="manual-toc-getting-started"]');
    await page.waitForSelector(".m-cover", { timeout: 3000 });
    check((await page.$$(".m-cover")).length === 1, "and there is one of it on its own");
    check(
      (await page.$eval('[data-live="spread"]', (e) => e.textContent)).includes("ms apart"),
      "the manual shows live figures from the daemon",
    );
    await page.$eval(".m-try", (b) => b.click());
    await until("Try it goes to the screen and closes the manual", async () => !(await page.$('[data-testid="manual"]')), 3000);
    await page.click('[data-testid="command-bar"]');
    await page.type('[data-testid="command-bar"]', "help speakers");
    await sleep(200);
    await page.keyboard.press("Enter");
    await page.waitForSelector('[data-testid="manual-topic-speakers"]', { timeout: 3000 });
    check(true, "help speakers in the command bar opens the manual at Speakers");
    await page.keyboard.press("Escape");
    await until("Escape closes the manual", async () => !(await page.$('[data-testid="manual"]')), 3000);
    const alone = await browser.newPage();
    await alone.goto(new URL("/manual#in-depth/tune", page.url()).href.replace(/#token=[^#]*/, ""));
    await alone.waitForSelector('[data-testid="manual-topic-tune"]', { timeout: 5000 });
    check(
      (await alone.$eval('[data-testid="manual-topic-tune"] .m-title', (h) => h.textContent)) === "Tune by ear",
      "/manual opens a topic from its address, with no session token",
    );
    // At phone width: one column, the contents a strip along the top (the shell was once its own container
    // and its narrow rules never applied, leaving the article a word wide).
    await alone.setViewport({ width: 390, height: 844 });
    await sleep(300);
    const narrow = await alone.evaluate(() => ({
      cols: getComputedStyle(document.querySelector(".m-shell")).gridTemplateColumns.split(" ").length,
      toc: getComputedStyle(document.querySelector(".m-toc")).flexDirection,
      article: document.querySelector('[data-testid="manual-topic-tune"]').getBoundingClientRect().width,
    }));
    check(
      narrow.cols === 1 && narrow.toc === "row" && narrow.article > 300,
      `/manual at 390 px is one column with the contents along the top (${JSON.stringify(narrow)})`,
    );
    await alone.close();
    // Back to Settings, with its sections open, as the checks after this expect.
    await tab("settings");
    await openSection("receivers", "mqtt", "profiles", "engine", "config", "health", "zones");
  }
  // P25: the simulated daemon's receivers (made up: it never reads the session bus) and what plays.
  await until(
    "the receivers card fills",
    async () => !!(await page.$('[data-testid="receiver-airplay"]')),
  );
  check(
    (
      await page.$eval(
        '[data-testid="receiver-airplay"]',
        (e) => e.textContent ?? "",
      )
    ).includes("Feeling Good"),
    "Settings shows what AirPlay plays",
  );
  check(
    (
      await page.$eval(
        '[data-testid="receiver-spotify"]',
        (e) => e.textContent ?? "",
      )
    ).includes("not installed"),
    "Settings says Spotify Connect is not installed",
  );
  // P27: Home Assistant is off until set up; the computer offers the broker settings.
  await until("the Home Assistant card fills", async () =>
    (
      await page.$eval(
        '[data-testid="home-assistant"]',
        (e) => e.textContent ?? "",
      )
    ).includes("off"),
  );
  check(
    !!(await page.$('[data-testid="mqtt-save"]')),
    "the computer can set the broker",
  );
  check((await text()).includes("Profiles"), "settings render");
  await page.waitForSelector('[data-testid="config"] input', { timeout: 5000 });
  check(
    (await page.$$('[data-testid="config"] input')).length > 3,
    "the configuration is shown, a field per setting",
  );

  // Settings are settings: the start source is a choice, and a value out of range is caught before Save.
  check(!!(await page.$('[data-testid="cfg-group.start_source"] [role="radio"]')), "what plays at start is a choice in Configuration");
  await page.$eval('[data-testid="cfg-api.http_port"]', (i) => i.scrollIntoView({ block: "center" }));
  await page.click('[data-testid="cfg-api.http_port"]', { clickCount: 3 });
  await page.type('[data-testid="cfg-api.http_port"]', "70000");
  await page.$eval('[data-testid="config-save"]', (b) => b.click());
  await until("a port out of range is caught before it is sent", async () => !!(await page.$('.g-cfg-row[data-error] .g-cfg-err')), 3000);
  await page.$eval('[data-testid="cfg-pending"] .g-btn-ghost', (b) => b.click());
  await until("Discard puts it back", async () => !(await page.$('[data-testid="cfg-pending"]')), 3000);
  // Nothing on any page shows plumbing: no stream names, no device addresses.
  {
    const raw = /\b(capture|loopback|network):\S|\b([0-9A-F]{2}:){5}[0-9A-F]{2}\b/;
    const seen = [];
    for (const area of ["home", "speakers", "sound", "room", "settings"]) {
      await tab(area);
      const text = await page.$eval("main", (m) => m.innerText);
      const hit = raw.exec(text);
      if (hit) seen.push(`${area}: ${hit[0]}`);
    }
    check(seen.length === 0, `no page shows a stream's name or a device address${seen.length ? `: ${seen.join(", ")}` : ""}`);
  }
  await openSection("receivers", "mqtt", "profiles", "engine", "config", "health", "zones");  await until("the engine card reads the engine", async () =>
    (await text()).includes("in the group"),
  );
  await page.waitForSelector('[data-testid="doctor"]', { timeout: 5000 });
  // What the page lists is what the daemon's doctor says. The trim just changed moves the sync, so the
  // findings may change between the page's check and this one: check again until both agree.
  let expected = [];
  let shown = [];
  await until("the health check lists the doctor's findings", async () => {
    await page.click('[data-testid="doctor"] button');
    await sleep(400);
    expected = (await api.call("system.doctor")).result.findings.map(
      (f) => f.code,
    );
    shown = await page.$$eval('[data-testid^="finding-"]', (els) =>
      els.map((e) => e.getAttribute("data-testid").slice(8)),
    );
    return JSON.stringify(shown) === JSON.stringify(expected);
  });
  check(
    true,
    `the health check lists the doctor's findings (${expected.join(", ") || "none"})`,
  );
  await shot("8-settings");
  // Zones: create one, switch to it (an empty group: the wizard), back to main.
  await page.type('[data-testid="zones"] input', "patio");
  await page.click('[data-testid="create-zone"]');
  await until("the zone exists", async () =>
    (await api.call("zone.list")).result.zones.some((z) => z.name === "patio"),
  );
  await page.waitForSelector(
    '[data-testid="zone-switcher"] [data-zone="patio"]',
    {
      timeout: 5000,
    },
  );
  await page.evaluate(() =>
    [
      ...document.querySelectorAll(
        '[data-testid="zone-switcher"] [role="radio"]',
      ),
    ]
      .find((b) => b.dataset.zone === "patio")
      ?.click(),
  );
  await page.waitForSelector('[data-zone="patio"][aria-checked="true"]', {
    timeout: 5000,
  });
  await tab("overview");
  await page.waitForSelector('[data-testid="wizard"]', { timeout: 5000 });
  check(true, "a new zone starts empty: its overview is the set-up wizard");
  await shot("8b-zone");
  const clicked = await page.evaluate(() => {
    const b = [
      ...document.querySelectorAll(
        '[data-testid="zone-switcher"] [role="radio"]',
      ),
    ].find((x) => x.dataset.zone === "main");
    b?.click();
    return [
      ...document.querySelectorAll(
        '[data-testid="zone-switcher"] [role="radio"]',
      ),
    ]
      .map((x) => x.dataset.zone)
      .join(",");
  });
  check(clicked === "main,patio", "the switcher lists both zones");
  await page.waitForSelector('[data-testid="sync-hero"]', { timeout: 5000 });
  check(true, "back in main, its group is there");
  await sleep(500);

  // Speakers (U3): rename one from its inspector, move one to the other zone and back, filter the list.
  await tab("speakers");
  const moved = outputs.at(-1);
  await page.waitForSelector(`[data-testid="device-${first}"]`, {
    timeout: 5000,
  });
  await page.$eval(`[data-testid="device-${first}"]`, (e) => e.click());
  await page.$eval('[data-testid="rename"]', (e) => e.click());
  await page.waitForSelector('[data-testid="rename-input"]', { timeout: 5000 });
  await page.$eval('[data-testid="rename-input"]', (e) => {
    e.select();
  });
  await page.type('[data-testid="rename-input"]', "Kitchen");
  await page.keyboard.press("Enter");
  await until(
    "the rename reached the daemon",
    async () =>
      (await api.call("device.list")).result.outputs.find((o) => o.id === first)
        ?.name === "Kitchen",
  );
  await until("the page shows the new name", async () =>
    (
      await page.$eval(`[data-testid="device-${first}"]`, (e) => e.textContent)
    ).includes("Kitchen"),
  );
  await shot("6b-speakers-renamed");
  await api.call("device.rename", { id: first, name: "" });
  await page.$eval(`[data-testid="device-${moved}"]`, (e) => e.click());
  await page.waitForSelector('[data-testid="move-patio"]', { timeout: 5000 });
  await page.$eval('[data-testid="move-patio"]', (e) => e.click());
  await until("the speaker moved to the patio", async () => {
    const z = (await api.call("zone.list")).result.zones;
    return (
      z.find((x) => x.name === "patio")?.members.includes(moved) &&
      !z.find((x) => x.name === "main")?.members.includes(moved)
    );
  });
  await page.waitForSelector(
    '[data-testid="move-patio"][aria-checked="true"]',
    {
      timeout: 5000,
    },
  );
  await page.$eval('[data-testid="move-main"]', (e) => e.click());
  await until("and back to the main zone", async () =>
    (await api.call("zone.list")).result.zones
      .find((x) => x.name === "main")
      ?.members.includes(moved),
  );
  await page.$eval(
    '[data-testid="speaker-filter"] [role="radio"]:nth-child(4)',
    (e) => e.click(),
  );
  await sleep(200);
  const firstKind = (await api.call("device.list")).result.outputs.find(
    (o) => o.id === first,
  )?.kind;
  check(
    !!(await page.$(`[data-testid="device-${first}"]`)) ===
      (firstKind === "hdmi"),
    `the HDMI filter shows ${first} (${firstKind}) only if it is HDMI`,
  );
  await page.$eval(
    '[data-testid="speaker-filter"] [role="radio"]:nth-child(1)',
    (e) => e.click(),
  );
  // Guests' phones (rebuilt): eight seats, and inviting makes a link shown as a QR code with its countdown.
  {
    await page.waitForSelector('[data-testid="guest-phones"]', { timeout: 5000 });
    check((await page.$$('[data-testid="guest-phones"] .g-gst-seat')).length === 8, "guests' phones have eight seats");
    await page.$eval('[data-testid="guests-invite"]', (b) => b.click());
    await page.waitForSelector('[data-testid="invite-speaker"]', { timeout: 3000 });
    await page.$eval('[data-testid="invite-speaker"]', (b) => b.click());
    await page.waitForSelector('[data-testid="guest-link"] svg.g-qr', { timeout: 5000 });
    check(
      (await page.$eval('[data-testid="guest-link"]', (e) => e.textContent)).includes("#guest="),
      "a guest link is shown with its QR code",
    );
    const open = (await api.call("remote.status")).result.devices.filter((d) => d.scope === "speaker");
    await until("the open link is listed", async () => !!(await page.$(`[data-testid="guest-link-${open.at(-1).id}"]`)), 5000);
    for (const d of open) await api.call("remote.revoke", { id: d.id });
  }
  // Arriving at Speakers lights no row: only a speaker that joins while you watch gets the sweep.
  check((await page.$$(".g-arrived")).length === 0, "no speaker glows just for opening Speakers");
  // The command bar is the page's search: typing filters the list and lights the letters; the page's own
  // matches lead the suggestions; Clear empties both.
  {
    const name = await page.$eval(`[data-testid="device-${first}"] .g-ri-name > span`, (e) => e.textContent);
    const part = name.slice(0, Math.min(6, name.length)).toLowerCase();
    await page.click('[data-testid="command-bar"]');
    await page.type('[data-testid="command-bar"]', part);
    await sleep(250);
    check(
      (await page.$eval('[data-testid="command-bar"]', (i) => i.placeholder)).startsWith("Search speakers"),
      "on Speakers the command bar says it searches speakers",
    );
    check((await page.$$('[data-testid="speaker-search"]')).length === 0, "Speakers has no second search box");
    check((await page.$$(`[data-testid="device-${first}"] .g-lit`)).length === 1, "a match's letters are lit");
    check(
      (await page.$eval('.g-cmd-list li[data-group="Speakers"] .g-cmd-title', (t) => t.textContent)) !== "",
      "the page's own matches lead the suggestions",
    );
    await page.$eval('[data-testid="speaker-showing"] button', (b) => b.click());
    await sleep(150);
    check(
      (await page.$eval('[data-testid="command-bar"]', (i) => i.value)) === "" &&
        (await page.$$('[data-testid="speaker-showing"]')).length === 0,
      "Clear empties the search",
    );
  }
  // Night on, off, on, off: one toast that changes its words, not four.
  for (let i = 0; i < 4; i++) {
    await page.click('[data-testid="header-night"]');
    await sleep(120);
  }
  check(
    (await page.$$eval('[data-testid="notice"]', (ns) => ns.filter((n) => n.textContent.includes("Night mode")).length)) === 1,
    "toggling Night leaves one toast",
  );

  // The look (U1): each mode and accent applies (its scheme on <html>, its text colour on the page), and
  // the screens are photographed in dark and light.
  const pick = async (sel) => page.$eval(sel, (e) => e.click());
  for (const [mode, accents] of [
    ["dark", ["sand", "glacier", "lilac"]],
    ["light", ["sage", "rose", "graphite"]],
  ]) {
    await tab("settings");
    await pick(
      `[data-testid="mode"] [role="radio"]:nth-child(${mode === "dark" ? 2 : 3})`,
    );
    for (const accent of accents) {
      await pick(`[data-testid="accent-${accent}"]`);
      const applied = await page.evaluate(() => ({
        scheme: document.documentElement.dataset.scheme,
        accent: document.documentElement.dataset.accent,
        text: getComputedStyle(document.body).color,
      }));
      check(
        applied.scheme === mode && applied.accent === accent,
        `${mode} ${accent} applies`,
      );
      const [r, g, b] = (applied.text.match(/\d+/g) ?? []).map(Number);
      check(
        mode === "light" ? r + g + b < 200 : r + g + b > 600,
        `${mode} ${accent}: the text is ${mode === "light" ? "dark on light" : "light on dark"} (${applied.text})`,
      );
    }
    for (const t of ["home", "speakers", "sound", "room", "tune", "settings"]) {
      await tab(t);
      await sleep(400);
      await shot(`look-${mode}-${t}`);
    }
  }
  await tab("settings");
  await pick('[data-testid="mode"] [role="radio"]:nth-child(1)');

  // U10: every area at 1440, 1024 and 390 px in both modes, with nothing wider than the window; the
  // tab's icon is the mark with its bobs in the colour of the sync level.
  for (const mode of ["dark", "light"]) {
    await area(page, "settings");
    await pick(
      `[data-testid="mode"] [role="radio"]:nth-child(${mode === "dark" ? 2 : 3})`,
    );
    for (const width of [1440, 1024, 390]) {
      await page.setViewport({ width, height: 900 });
      await sleep(300);
      for (const t of [
        "home",
        "speakers",
        "sound",
        "room",
        "tune",
        "settings",
      ]) {
        await area(page, t);
        await sleep(250);
        const over = await page.evaluate(
          () => document.documentElement.scrollWidth - window.innerWidth,
        );
        check(
          over <= 1,
          `${t} at ${width} px, ${mode}: nothing wider than the window (${over} px)`,
        );
      }
      if (width === 390) await shot(`size-${mode}-390-home`);
    }
  }
  await page.setViewport({ width: 1280, height: 900 });
  await tab("settings");
  await pick('[data-testid="mode"] [role="radio"]:nth-child(1)');
  await tab("home");
  const verdict = (await api.call("state.get")).result.group.sync?.verdict;
  const icon = await page.$eval("#icon", (l) => l.getAttribute("href"));
  check(
    /favicon(-ok|-drift|-out)?\.svg$/.test(icon ?? ""),
    `the tab's icon follows the sync level (${verdict ?? "telemetry"}: ${icon})`,
  );

  // The phone remote: pair a second page (a "phone") with the code the computer shows; it gets its own
  // token, sees the group, may not stop the daemon, and is shut out when revoked.
  await tab("settings");
  await openSection("remote");
  await page.waitForSelector('[data-testid="pair-phone"]', { timeout: 5000 });
  await page.$eval('[data-testid="pair-phone"]', (b) => b.click());
  await page.waitForSelector('[data-testid="pairing-code"]', { timeout: 5000 });
  check(
    !!(await page.$('[data-testid="pairing"] svg')),
    "pairing shows a QR code",
  );
  await shot("10-pairing");
  const code = (
    await page.$eval('[data-testid="pairing-code"]', (e) => e.textContent ?? "")
  ).replace("-", "");
  const remoteUrl = (await api.call("remote.status")).result.urls.find((u) =>
    u.includes("127.0.0.1"),
  );
  check(
    !!remoteUrl && code.length === 8,
    `the computer offers a code and an address (${remoteUrl})`,
  );
  // P19: the phone listener speaks HTTPS; plain HTTP on the same port gives only the setup page.
  const remote = (await api.call("remote.status")).result;
  check(
    remote.https === true && remoteUrl.startsWith("https://"),
    "phones get an HTTPS address",
  );
  const setupUrl = remote.setup_urls.find((u) => u.includes("127.0.0.1"));
  const setupPage = await (await fetch(setupUrl)).text();
  check(
    setupPage.includes(remote.fingerprint),
    "the setup page shows the fingerprint the computer shows",
  );
  const phone = await browser.newPage();
  phone.on("pageerror", (e) => problems.push(`phone: ${e.message}`));
  await phone.goto(`${remoteUrl}#pair=${code}`);
  await until("the phone pairs and connects", async () =>
    /\bconnected\b/.test(
      await phone
        .$eval('[data-testid="connection"]', (e) => e.textContent ?? "")
        .catch(() => ""),
    ),
  );
  await phone.waitForSelector('[data-testid="view-home"]', {
    timeout: 5000,
  });
  await phone.setViewport({ width: 390, height: 844 });
  await sleep(800);
  if (shots)
    await phone.screenshot({
      path: join(shots, "11-phone-paired.png"),
      fullPage: false,
    });
  check(
    !phone.url().includes("pair="),
    "the code leaves the phone's address bar",
  );
  // U7: the phone's own five tabs; Send says what a browser can and cannot send.
  const bar = await phone.$$eval('nav[aria-label="Areas"] button', (bs) =>
    bs.filter((b) => b.offsetParent !== null).map((b) => b.textContent?.trim()),
  );
  check(
    bar.join(",") === "Now,Speakers,Sound,Send,More",
    `the phone's tab bar is Now, Speakers, Sound, Send, More (${bar.join(", ")})`,
  );
  await area(phone, "send");
  check(
    (
      await phone.$eval('[data-testid="send"]', (e) => e.textContent ?? "")
    ).includes("Android app"),
    "Send says the phone's own sound needs the Android app",
  );
  if (shots)
    await phone.screenshot({
      path: join(shots, "11b-phone-send.png"),
      fullPage: false,
    });
  await area(phone, "home");
  const phoneToken = await phone.evaluate(() =>
    localStorage.getItem("huysync-device-token"),
  );
  check(
    /^[0-9a-f]{64}$/.test(phoneToken ?? ""),
    "the phone keeps its own device token",
  );
  check(
    phoneToken !== token,
    "the phone's token is not the computer's session token",
  );
  await until(
    "the computer lists the phone",
    async () => (await api.call("remote.status")).result.devices.length === 1,
  );
  await until(
    "the pairing card closes when the phone is paired",
    async () => !(await page.$('[data-testid="pairing"]')),
  );
  const phoneCall = (method) =>
    phone.evaluate(async (m) => {
      const r = await fetch("/api/rpc", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${localStorage.getItem("huysync-device-token")}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({
          jsonrpc: "2.0",
          huysync: 1,
          id: 1,
          method: m,
          params: {},
        }),
      });
      return { status: r.status, text: await r.text() };
    }, method);
  const shutdown = await phoneCall("engine.shutdown");
  check(
    shutdown.text.includes("only from the computer itself"),
    "a paired phone may not stop the daemon",
  );
  check(
    (await phoneCall("engine.status")).text.includes('"running":true'),
    "a paired phone reads the engine",
  );
  // P24: a paired phone on HTTPS offers to film the screen for the lip-sync check.
  await area(phone, "sound");
  await soundTab("lip", phone);
  check(
    !!(await phone.$('[data-testid="lipsync-film"]')),
    "a paired phone offers to film the screen",
  );
  // P22: a paired phone on HTTPS offers to measure from its seat.
  await area(phone, "room");
  await sleep(300);
  check(
    (await phone.$eval(
      '[data-testid="room-seat"]',
      (b) => !b.disabled && b.getAttribute("aria-checked") === "true",
    )) === true,
    "a paired phone offers to measure from where it is",
  );
  await area(phone, "settings");
  await sleep(600);
  const phoneText = await phone.evaluate(() => document.body.innerText);
  check(
    !/Stop the daemon|Take over|Pair a phone/.test(phoneText),
    `a phone is not offered what only the computer may do${(phoneText.match(/.*(Stop the daemon|Take over|Pair a phone).*/) ?? [""])[0] ? ": " + (phoneText.match(/.*(Stop the daemon|Take over|Pair a phone).*/) ?? [""])[0] : ""}`,
  );
  // P20: a guest link for one output opens the listener page, and only that.
  const invited = (
    await api.call("remote.invite", {
      kind: "listener",
      output: outputs[0],
      hours: 1,
    })
  ).result;
  const guestLink = invited.links.find((u) => u.includes("127.0.0.1"));
  const guestPage = await browser.newPage();
  guestPage.on("pageerror", (e) => problems.push(`guest: ${e.message}`));
  await guestPage.goto(guestLink);
  await guestPage
    .waitForSelector('[data-testid="listener"]', { timeout: 8000 })
    .catch(() => {});
  check(
    !!(await guestPage.$('[data-testid="my-volume"]')),
    "a guest listener sees their own volume",
  );
  check(
    !(await guestPage.$('[data-testid="master-volume"]')),
    "a guest listener does not get the group volume",
  );
  check(
    !guestPage.url().includes("guest="),
    "the guest key leaves the address bar",
  );
  await guestPage.close();
  await api.call("remote.revoke", { id: invited.id });

  // P21: a guest speaker link opens the "play here" page; after a tap the phone is one of the outputs.
  const spk = (await api.call("remote.invite", { kind: "speaker", hours: 1 }))
    .result;
  const spkPage = await browser.newPage();
  spkPage.on("pageerror", (e) => problems.push(`speaker: ${e.message}`));
  await spkPage.goto(spk.links.find((u) => u.includes("127.0.0.1")));
  await spkPage
    .waitForSelector('[data-testid="speaker-join"]', { timeout: 8000 })
    .catch(() => {});
  check(
    !!(await spkPage.$('[data-testid="speaker"]')),
    "a guest speaker sees the play-here page",
  );
  check(
    !(await spkPage.$('[data-testid="master-volume"]')),
    "a guest speaker gets no controls",
  );
  await spkPage.click('[data-testid="speaker-join"]').catch(() => {});
  let listed = false;
  for (let i = 0; i < 40 && !listed; i++) {
    await new Promise((r) => setTimeout(r, 100));
    listed = (await api.call("device.list")).result.outputs.some((o) =>
      String(o.id).startsWith("guest:"),
    );
  }
  check(listed, "a joined guest phone is listed as an output");
  await spkPage.close();
  await api.call("remote.revoke", { id: spk.id });
  const id = (await api.call("remote.status")).result.devices[0].id;
  await api.call("remote.revoke", { id });
  check(
    (await phoneCall("engine.status")).status === 401,
    "a revoked phone is shut out",
  );
  await phone.close();

  // Narrow screens: no horizontal scrolling.
  await page.setViewport({ width: 390, height: 844 });
  await sleep(500);
  const overflow = await page.evaluate(
    () => document.documentElement.scrollWidth - window.innerWidth,
  );
  // On failure, name the widest elements, which is where to look.
  const wide =
    overflow > 1
      ? await page.evaluate(() =>
          [...document.querySelectorAll("body *")]
            .filter((e) => {
              if (e.getBoundingClientRect().right <= window.innerWidth + 1)
                return false;
              // Content inside a box that scrolls on its own does not widen the page.
              for (
                let n = e.parentElement;
                n && n !== document.body;
                n = n.parentElement
              ) {
                if (
                  ["auto", "scroll", "hidden"].includes(
                    getComputedStyle(n).overflowX,
                  )
                )
                  return false;
              }
              return true;
            })
            .slice(0, 6)
            .map(
              (e) =>
                `${e.tagName.toLowerCase()}.${e.className} ${Math.round(e.getBoundingClientRect().width)}px`,
            )
            .join("; "),
        )
      : "";
  check(
    overflow <= 1,
    `a phone-width screen does not scroll sideways (${overflow} px)${wide ? `: ${wide}` : ""}`,
  );
  await shot("9-phone");

  const real = problems.filter(
    (p) =>
      !/the room|microphone|calibration is not available|room.measure/i.test(p),
  );
  for (const p of real) check(false, p);
  check(
    real.length === 0,
    "no console errors, page errors or outside requests",
  );
  api.close();

  // Watch: a real video (the browser records one), its sound on the group, its picture in HuygenSync's own
  // player, kept with the sound.
  {
    const film = await makeVideo(browser, join(tmp, "film.webm"), 10);
    await page.setViewport({ width: 1366, height: 800 });
    await sleep(300);
    await tab("watch");
    await page.waitForSelector('[data-testid="watch-empty"]', { timeout: 5000 });
    await page.type('[data-testid="watch-path"]', film);
    await page.keyboard.press("Enter");
    await page.waitForSelector('[data-testid="watch-now"]', { timeout: 8000 });
    const st = (await api.call("state.get")).result;
    check(st.watch.open && st.watch.video.codec.startsWith("vp"), `a video opens and says what it is (${st.watch.video.codec})`);
    check(Math.abs(st.watch.duration_s - 10) < 1, `its length is read even when the file does not say it (${st.watch.duration_s.toFixed(1)} s)`);
    await until("its sound plays on the group", async () => (await api.call("state.get")).result.source.kind === "watch", 5000);
    const player = await browser.newPage();
    await player.setViewport({ width: 960, height: 540 });
    await player.goto(`http://127.0.0.1:${port}/watch#token=${token}`);
    await player.waitForSelector('[data-testid="player-video"]', { timeout: 8000 });
    await until(
      "the player plays the picture",
      async () => player.$eval('[data-testid="player-video"]', (v) => !v.paused && v.currentTime > 0.5),
      8000,
    );
    await sleep(2500);
    const gaps = [];
    for (let i = 0; i < 6; ++i) {
      gaps.push(Math.abs(Number((await player.$eval('[data-testid="player-gap"]', (e) => e.textContent)).replace(/[^0-9.-]/g, "")) || 0));
      await sleep(300);
    }
    check(Math.max(...gaps) < 80, `the picture keeps within 80 ms of the sound (${gaps.join(", ")} ms)`);
    check(await player.$eval('[data-testid="player-video"]', (v) => v.muted), "the player is silent: the sound is the speakers'");
    // One page at a time in front: a page behind another may stall (and runs no animation frames).
    await page.bringToFront();
    await page.click('[data-testid="watch-toggle"]');
    await until("Pause stops the sound", async () => (await api.call("state.get")).result.source.kind !== "watch", 3000);
    await player.bringToFront();
    await until("and the picture", async () => player.$eval('[data-testid="player-video"]', (v) => v.paused), 3000);
    await page.bringToFront();
    await page.click('[data-testid="watch-close"]');
    await until("Close closes it", async () => !!(await page.$('[data-testid="watch-empty"]')), 3000);
    await player.close();
  }

  // Last, as it ends the daemon: the page keeps what it had, dimmed and still, and the header's middle
  // says so in the command bar's place, overlapping nothing (at phone width here, then on a desktop).
  daemon.child.kill("SIGTERM");
  await page.waitForSelector('[data-testid="connection-lost"][data-state="stopped"]', { timeout: 15000 });
  for (const [w, h] of [[390, 844], [1920, 950]]) {
    await page.setViewport({ width: w, height: h });
    await sleep(400);
    const lost = await page.evaluate(() => {
      const r = (el) => el.getBoundingClientRect();
      const pill = r(document.querySelector('[data-testid="connection-lost"]'));
      const slot = r(document.querySelector(".g-hc"));
      const main = document.querySelector("main");
      const hint = document.querySelector(".g-lost-hint");
      return {
        fits: Math.abs(pill.left - slot.left) <= 1 && Math.abs(pill.right - slot.right) <= 1,
        clear: pill.bottom <= r(main).top + 1,
        still: main.inert && main.hasAttribute("data-stale"),
        hint: hint ? getComputedStyle(hint).display !== "none" : false,
        bar: !!document.querySelector('[data-testid="command-bar"]'),
      };
    });
    check(
      lost.fits && lost.clear && lost.still && !lost.bar && lost.hint === (w > 600),
      `at ${w} px a stopped daemon shows in the command bar's place, clear of the page, which holds still (${JSON.stringify(lost)})`,
    );
  }
} catch (e) {
  check(false, `run: ${e instanceof Error ? e.stack : String(e)}`);
  // What the page showed when it stopped: its last notice, and a picture with --shots.
  const said = await page
    ?.$eval('[data-testid="notice"]', (n) => n.textContent)
    .catch(() => null);
  if (said) console.log(`  the page said: ${said}`);
  for (const p of problems.slice(-8)) console.log(`  ${p}`);
  const log = daemon?.log?.() ?? "";
  if (log)
    console.log(
      `  huysyncd's last words:\n${log.split("\n").slice(-140).join("\n")}`,
    );
  if (page && shots) {
    mkdirSync(shots, { recursive: true });
    await page
      .screenshot({ path: join(shots, "zz-stopped.png"), fullPage: true })
      .catch(() => {});
  }
} finally {
  await browser?.close();
  daemon?.child.kill("SIGTERM");
  await sleep(300);
  rmSync(tmp, { recursive: true, force: true });
}
console.log(failures.length ? `\n${failures.length} failed` : "\nall passed");
process.exit(failures.length ? 1 : 0);
