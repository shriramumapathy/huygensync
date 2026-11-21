// The page: a glass sidebar (areas, zone, connection, appearance) and a glass toolbar (where you are, the
// group's sync and its volume) floating over the theme's wallpaper; the screen below on solid material.
import { useEffect, useRef, useState, type ReactNode } from "react";

import { onThisComputer } from "./api/client";
import { useHuysync } from "./api/HuysyncContext";
import { Badge, Banner, StatusDot } from "./ui/kit";
import { Appearance } from "./ui/Appearance";
import { GainSlider, SYNC_WORDS } from "./views/controls";
import { Devices } from "./views/Devices";
import { Equalizer } from "./views/Equalizer";
import { Mixer } from "./views/Mixer";
import { Overview } from "./views/Overview";
import { Room } from "./views/Room";
import { Settings } from "./views/Settings";
import { Listener } from "./views/Listener";
import { Speaker } from "./views/Speaker";
import { runShortcut, useShortcutTable } from "./views/Shortcuts";
import { Sound } from "./views/Sound";
import { Tune } from "./views/Tune";
import { ZoneSwitcher } from "./views/Zones";
import { PairForm } from "./views/PairForm";

export const TABS: { value: string; label: string; view: () => ReactNode }[] = [
  { value: "overview", label: "Overview", view: () => <Overview /> },
  { value: "mixer", label: "Mixer", view: () => <Mixer /> },
  { value: "eq", label: "Equalizer", view: () => <Equalizer /> },
  { value: "sound", label: "Scenes & sound", view: () => <Sound /> },
  { value: "room", label: "Room", view: () => <Room /> },
  { value: "devices", label: "Devices", view: () => <Devices /> },
  { value: "tune", label: "Tune", view: () => <Tune /> },
  { value: "settings", label: "Settings", view: () => <Settings /> },
];

const CONNECTION: Record<
  string,
  { variant: "success" | "warning" | "error" | "neutral"; text: string }
> = {
  open: { variant: "success", text: "connected" },
  connecting: { variant: "warning", text: "connecting…" },
  closed: { variant: "warning", text: "reconnecting…" },
  refused: { variant: "error", text: "not connected" },
  "no-token": { variant: "error", text: "no session token" },
};

function initialTab(): string {
  const t = new URLSearchParams(location.search).get("tab");
  return TABS.some((x) => x.value === t) ? (t as string) : "overview";
}

// 1 to 8 open the areas, unless a field or a slider has the keys.
function isTyping(target: EventTarget | null): boolean {
  const el = target as HTMLElement | null;
  if (!el) return false;
  return (
    el.isContentEditable || ["INPUT", "TEXTAREA", "SELECT"].includes(el.tagName)
  );
}

export function App() {
  const { connection, telemetry, state, act, call, notice, zone, guest } =
    useHuysync();
  const shortcuts = useShortcutTable();
  // The key handler reads these when a key comes, not when it was set up.
  const live = useRef({ shortcuts, state, act, call, guest });
  useEffect(() => {
    live.current = { shortcuts, state, act, call, guest };
  });
  const [tab, setTab] = useState(initialTab);
  const [shownNotice, setShownNotice] = useState(notice);
  useEffect(() => {
    setShownNotice(notice);
    if (!notice) return;
    const t = setTimeout(
      () => setShownNotice(null),
      notice.tone === "error" || notice.tone === "warning" ? 8000 : 3000,
    );
    return () => clearTimeout(t);
  }, [notice]);
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.altKey || e.ctrlKey || e.metaKey || isTyping(e.target)) return;
      const n = Number(e.key);
      if (Number.isInteger(n) && n >= 1 && n <= TABS.length) {
        setTab(TABS[n - 1]!.value);
        return;
      }
      const {
        shortcuts: table,
        state: s,
        act: a,
        call: c,
        guest: g,
      } = live.current;
      if (g) return; // a guest's page has no group-wide keys
      const hit = table.find((r) => r.web === e.key);
      if (hit && s) void runShortcut(hit.id, s, a, c);
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, []);
  const c = CONNECTION[connection] ?? {
    variant: "neutral" as const,
    text: connection,
  };
  const sync = telemetry?.group.sync;
  const verdict = sync?.verdict ?? "idle";
  const current = TABS.find((t) => t.value === tab) ?? TABS[0]!;
  return (
    <div className="g-shell">
      <nav className="g-sidebar g-chrome" aria-label="Areas">
        <div className="g-brand">
          <svg width="24" height="24" viewBox="0 0 26 26" aria-hidden="true">
            <path
              d="M3 13 C 6 4, 10 4, 13 13 S 20 22, 23 13"
              fill="none"
              strokeWidth="2.4"
              strokeLinecap="round"
            />
          </svg>
          HuygenSync
        </div>
        {!guest && <ZoneSwitcher />}
        <div className="g-nav">
          {!guest &&
            TABS.map((t, i) => (
              <button
                key={t.value}
                type="button"
                className="g-nav-item"
                aria-current={t.value === current.value ? "page" : undefined}
                data-testid={`tab-${t.value}`}
                onClick={() => setTab(t.value)}
              >
                {t.label}
                <span className="g-kbd" aria-hidden="true">
                  {i + 1}
                </span>
              </button>
            ))}
        </div>
        <div className="g-side-foot">
          <div className="g-wide-only">
            <Appearance />
          </div>
          <span
            className="hs-row hs-muted"
            data-testid="connection"
            style={{ padding: "0 8px", gap: 8 }}
          >
            <StatusDot
              variant={c.variant}
              label={c.text}
              isPulsing={connection === "connecting" || connection === "closed"}
            />
            {c.text}
          </span>
        </div>
      </nav>

      <div className="g-main">
        <header className="g-toolbar g-chrome">
          <div className="g-crumb">
            <span className="g-label">
              {zone === "main" ? "Main zone" : zone}
            </span>
            <span className="g-label" aria-hidden="true">
              /
            </span>
            <h1>{current.label}</h1>
          </div>
          {sync && verdict !== "idle" && (
            <Badge
              variant={
                verdict === "in_sync"
                  ? "success"
                  : verdict === "acceptable"
                    ? "warning"
                    : verdict === "out_of_sync"
                      ? "error"
                      : "neutral"
              }
              label={`${SYNC_WORDS[verdict] ?? verdict} · ${sync.skew_ms.toFixed(2)} ms`}
            />
          )}
          {state?.group.self_heal?.listening && (
            <Badge
              variant="info"
              label="Microphone listening"
              data-testid="mic-listening"
            />
          )}
          {state && !guest && (
            <div style={{ width: 260 }}>
              <GainSlider
                label="Volume"
                gain={state.engine.volume}
                onSend={(g) => void act("group.set_volume", { gain: g })}
                testId="master-volume"
              />
            </div>
          )}
        </header>
        {(connection === "refused" || connection === "no-token") &&
          !onThisComputer() && <PairForm />}
        {(connection === "refused" || connection === "no-token") &&
          onThisComputer() && (
            <Banner
              status="error"
              title={
                connection === "no-token"
                  ? "No session token"
                  : "Cannot reach the daemon"
              }
              description="Open the address huysyncd printed when it started (it carries a one-session token). If the daemon is running, this token may be from an earlier start."
            />
          )}
        {/* Keyed by zone: a screen's own state (a selection, an open wizard) belongs to one zone. */}
        <main
          key={zone}
          className="g-content"
          data-testid={`view-${current.value}`}
        >
          {state ? (
            guest?.kind === "listener" && guest.output ? (
              <Listener output={guest.output} />
            ) : guest?.kind === "speaker" ? (
              <Speaker />
            ) : (
              current.view()
            )
          ) : null}
        </main>
        <footer className="g-footer">
          HuygenSync · served by your own computer · no account, no cloud
        </footer>
      </div>

      {shownNotice && (
        <div className="g-notices">
          <Banner
            status={
              shownNotice.tone === "error"
                ? "error"
                : shownNotice.tone === "warning"
                  ? "warning"
                  : shownNotice.tone === "success"
                    ? "success"
                    : "info"
            }
            title={shownNotice.text}
            isDismissable
            onDismiss={() => setShownNotice(null)}
            data-testid="notice"
          />
        </div>
      )}
    </div>
  );
}
