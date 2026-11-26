// The page, as the design canvas's "App, every screen" draws it: a thick-glass sidebar (the mark, the
// zones, New zone, the setup areas, the phone remote) beside the page; each page has a header (the
// sidebar button, its title, the command bar, Night and Sleep) over its content. At phone width a tab bar
// takes the sidebar's place.
import { useEffect, useLayoutEffect, useRef, useState, type ReactNode } from "react";
import { Watch } from "./views/watch/Watch";

import { onThisComputer } from "./api/client";
import { useHuysync } from "./api/HuysyncContext";
import { useAppearance } from "./ui/ThemeProvider";
import { BrandMark } from "./ui/BrandMark";
import { Banner } from "./ui/kit";
import { useScrollProgress } from "./ui/Scroll";
import { Scrollbars } from "./ui/Scrollbars";
import { ConnectionLost, PageSkeleton } from "./ui/Feedback";
import { sourceTitle } from "./ui/sources";
import { Toasts } from "./ui/Toasts";
import { useLiveValue } from "./api/actions";
import { CommandBar } from "./views/CommandBar";
import { Speakers } from "./views/Speakers";
import { Listener } from "./views/Listener";
import { PairForm } from "./views/PairForm";
import { Room } from "./views/Room";
import { More, Send } from "./views/Phone";
import { Settings } from "./views/Settings";
import { runShortcut, useShortcutTable } from "./views/Shortcuts";
import { Sound } from "./views/Sound";
import { Speaker } from "./views/Speaker";
import { Tune } from "./views/Tune";
import { Home } from "./views/home/Home";
import { HelpAreaContext, NavContext, PageSearchContext, SubNavContext, type PageSearch, type SubNav } from "./views/nav";
import { ManualSheet, type LiveFigures, type ManualAt } from "./manual/Manual";
import { search as searchManual, topicFor } from "./manual/topics";
import type { ManualVersion } from "./manual/manual.gen";
import { useZones } from "./views/Zones";

interface AreaDef {
  value: string;
  label: string;
  subtitle: string;
  icon: string; // a stroke path, 24x24
  view: () => ReactNode;
  phone?: boolean; // only in the phone's tab bar (Send, More)
}

export const TABS: AreaDef[] = [
  {
    value: "home",
    label: "Home",
    subtitle: "",
    icon: "M4 11.5 12 5l8 6.5V19a1 1 0 0 1-1 1h-4v-5h-6v5H5a1 1 0 0 1-1-1z",
    view: () => <Home />,
  },
  {
    value: "speakers",
    label: "Speakers",
    subtitle: "Every output, found and paired",
    icon: "M10 3h4a4 4 0 0 1 4 4v10a4 4 0 0 1-4 4h-4a4 4 0 0 1-4-4V7a4 4 0 0 1 4-4zM12 11.5a3 3 0 1 0 0 6 3 3 0 1 0 0-6zM12 7.5h.01",
    view: () => <Speakers />,
  },
  {
    value: "sound",
    label: "Sound",
    subtitle: "Equalizer, listening, scenes, lip sync",
    icon: "M3 12h2l2-5 3 10 3-14 3 12 2-3h3",
    view: () => <Sound />,
  },
  {
    value: "watch",
    label: "Watch",
    subtitle: "A video on the TV, its sound on every speaker",
    icon: "M3 5h18v11H3zM8 20h8M12 16v4M10 8.5l5 2.5-5 2.5z",
    view: () => <Watch />,
  },
  {
    value: "room",
    label: "Room",
    subtitle: "Measure with a microphone",
    icon: "M12 10a2 2 0 1 0 0 4 2 2 0 1 0 0-4zM12 5.5a6.5 6.5 0 1 0 0 13 6.5 6.5 0 1 0 0-13zM12 2v2M12 20v2M2 12h2M20 12h2",
    view: () => <Room />,
  },
  {
    value: "tune",
    label: "Tune by ear",
    subtitle: "Line speakers up by listening",
    icon: "M5 18a9 9 0 1 1 14 0M12 13l4-5M12 11.6a1.4 1.4 0 1 0 0 2.8 1.4 1.4 0 1 0 0-2.8z",
    view: () => <Tune />,
  },
  {
    value: "settings",
    label: "Settings",
    subtitle: "Changes apply at once and are saved for you",
    icon: "M4 8h9M17 8h3M4 16h3M11 16h9M15 6a2 2 0 1 0 0 4 2 2 0 1 0 0-4zM9 14a2 2 0 1 0 0 4 2 2 0 1 0 0-4z",
    view: () => <Settings />,
  },
  {
    value: "send",
    label: "Send",
    subtitle: "What this phone can send",
    icon: "M12 4v10M8 8l4-4 4 4M5 14v4a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2v-4",
    view: () => <Send />,
    phone: true,
  },
  {
    value: "more",
    label: "More",
    subtitle: "Room, tuning, settings",
    icon: "M5 12h.01M12 12h.01M19 12h.01",
    view: () => <More />,
    phone: true,
  },
];
const DESK = TABS.filter((t) => !t.phone);
// At phone width the board's five tabs: the rest of the setup is under More.
const PHONE_BAR = ["home", "speakers", "sound", "send", "more"];
const UNDER_MORE = new Set(["watch", "room", "tune", "settings", "more"]);

const CONNECTION: Record<
  string,
  { tone: "ok" | "warn" | "bad"; text: string }
> = {
  open: { tone: "ok", text: "connected" },
  connecting: { tone: "warn", text: "connecting…" },
  closed: { tone: "warn", text: "reconnecting…" },
  refused: { tone: "bad", text: "not connected" },
  "no-token": { tone: "bad", text: "no session token" },
};

// Old addresses (?tab=mixer) still land somewhere sensible.
const OLD_TABS: Record<string, string> = {
  overview: "home",
  mixer: "home",
  eq: "sound",
  devices: "speakers",
};

function initialTab(): string {
  const raw = new URLSearchParams(location.search).get("tab") ?? "";
  const t = OLD_TABS[raw] ?? raw;
  return TABS.some((x) => x.value === t) ? t : "home";
}

// 1 to 6 open the areas, unless a field or a slider has the keys.
function isTyping(target: EventTarget | null): boolean {
  const el = target as HTMLElement | null;
  if (!el) return false;
  return (
    el.isContentEditable || ["INPUT", "TEXTAREA", "SELECT"].includes(el.tagName)
  );
}

function Icon({ d, active }: { d: string; active?: boolean }) {
  return (
    <svg
      width="18"
      height="18"
      viewBox="0 0 24 24"
      fill="none"
      stroke={active ? "var(--g-acc)" : "currentColor"}
      strokeWidth="1.7"
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden="true"
    >
      <path d={d} />
    </svg>
  );
}

const SLEEP_STEPS = [0, 15, 30, 60];

// A page's sections under its item in the sidebar (Settings): they unfold beneath it along a thin guide
// line, and a small marker slides along the line to the section being read.
function SubNavList({ nav }: { nav: SubNav }) {
  const box = useRef<HTMLDivElement>(null);
  const mark = useRef<HTMLSpanElement>(null);
  const { current: at, items } = nav;
  useLayoutEffect(() => {
    const on = box.current?.querySelector<HTMLElement>('[aria-current="location"]');
    const m = mark.current;
    if (!m) return;
    m.style.opacity = on ? "1" : "0";
    if (on) {
      m.style.height = `${on.offsetHeight - 12}px`;
      m.style.transform = `translateY(${on.offsetTop + 6}px)`;
    }
  }, [at, items]);
  return (
    <div className="g-subnav" ref={box} data-testid="settings-subnav">
      <span className="g-subnav-mark" ref={mark} aria-hidden="true" />
      {nav.items.map(([id, label]) => (
        <button
          key={id}
          type="button"
          className="g-subnav-item"
          aria-current={nav.current === id ? "location" : undefined}
          data-testid={`subnav-${id}`}
          onClick={() => nav.go(id)}
        >
          {label}
        </button>
      ))}
    </div>
  );
}

// A page change. The motion is plain CSS (the page rises in, the sidebar's pill slides): a View
// Transition was tried and dropped, because while one waits for its first frame the browser holds back
// rendering and input, which froze the page wherever frames did not come (a headless or hidden window).
function changePage(update: () => void) {
  update();
}

export function App() {
  const {
    connection,
    retryAt,
    reconnect,
    telemetry,
    state,
    act,
    call,
    notice,
    zone,
    setZone,
    guest,
    say,
  } = useHuysync();
  // Connected once and not now: the page shows what it had, dimmed and still, until the daemon is back.
  const lost = state !== null && connection !== "open";
  const look = useAppearance();
  const shortcuts = useShortcutTable();
  const { zones } = useZones();
  const live = useRef({ shortcuts, state, act, call, guest, openManual: () => {} });

  const [tab, setTab] = useState(initialTab);
  const [pageSearch, setPageSearch] = useState<PageSearch | null>(null);
  const [subNav, setSubNav] = useState<SubNav | null>(null);
  // The manual: where it is open (null: closed), and where the reader is in the app, for the "?".
  const [manualAt, setManualAt] = useState<ManualAt | null>(null);
  const [helpArea, setHelpArea] = useState<string | null>(null);
  const header = useRef<HTMLElement>(null);
  const sidebar = useRef<HTMLElement>(null);
  const pill = useRef<HTMLSpanElement>(null);
  // The sidebar's pill slides to the item for the page shown (a transform, so it stays smooth). Placed
  // again when the page, the zones or the sidebar change, and when the sidebar's size does.
  useLayoutEffect(() => {
    const nav = sidebar.current;
    const p = pill.current;
    if (!nav || !p) return;
    const place = () => {
      const on = nav.querySelector<HTMLElement>('.g-nav-item[aria-current="page"]');
      if (!on) {
        p.style.opacity = "0";
        return;
      }
      p.style.opacity = "1";
      p.style.height = `${on.offsetHeight}px`;
      p.style.width = `${on.offsetWidth}px`;
      p.style.transform = `translate(${on.offsetLeft}px, ${on.offsetTop}px)`;
    };
    place();
    const ro = new ResizeObserver(place);
    ro.observe(nav);
    return () => ro.disconnect();
  }, [tab, zone, zones.length, look.sidebar, guest]);
  useScrollProgress(header);
  const [nightPing, setNightPing] = useState(0);
  const night = useLiveValue(
    "group.night_mode",
    state?.group.night ?? false,
    (on: boolean) => call("group.night_mode", { on }),
    (e) => say(e instanceof Error ? e.message : String(e), "error"),
  );
  const toggleNight = () => {
    const on = !night.shown;
    night.set(on);
    if (on) setNightPing((n) => n + 1);
    say(
      on ? "Night mode on: quieter peaks, clearer voices" : "Night mode off",
      "success",
      () => night.set(!on),
      "night",
    );
  };
  const [paired, setPaired] = useState<number | null>(null);
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.altKey || e.ctrlKey || e.metaKey || isTyping(e.target)) return;
      if (e.key === "?") {
        e.preventDefault();
        live.current.openManual();
        return;
      }
      const n = Number(e.key);
      if (Number.isInteger(n) && n >= 1 && n <= DESK.length) {
        changePage(() => setTab(DESK[n - 1]!.value));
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
  // The phone remote's card at the foot of the sidebar.
  useEffect(() => {
    if (connection !== "open" || guest) return;
    const load = () =>
      call("remote.status", {})
        .then((r) =>
          setPaired(((r as { devices?: unknown[] }).devices ?? []).length),
        )
        .catch(() => setPaired(null));
    void load();
    const t = window.setInterval(load, 15000);
    return () => window.clearInterval(t);
  }, [call, connection, guest]);

  const c = CONNECTION[connection] ?? {
    tone: "warn" as const,
    text: connection,
  };
  const current = TABS.find((t) => t.value === tab) ?? TABS[0]!;
  const sync = telemetry?.group.sync;
  const zoneTitle = zone === "main" ? "Main zone" : zone;
  const members = state?.group.members.length ?? 0;
  const sleeping = (state?.group.sleep_minutes ?? 0) > 0;
  const nextSleep = () => {
    const now = state?.group.sleep_minutes ?? 0;
    const i = SLEEP_STEPS.findIndex((m) => m >= Math.round(now));
    return SLEEP_STEPS[(i + 1) % SLEEP_STEPS.length] ?? 0;
  };
  const title = current.value === "home" ? zoneTitle : current.label;
  const subtitle =
    current.value === "home"
      ? `${members} ${members === 1 ? "speaker" : "speakers"}${state?.source?.kind ? ` · ${sourceTitle(state.source.kind, state.source.name)}` : ""}`
      : current.subtitle;
  const go = (v: string) => changePage(() => setTab(v));
  // The manual opens on the topic for where the reader is, in the version they read last.
  const manualVersion = (): ManualVersion => {
    try {
      return localStorage.getItem("huysync.manual") === "in-depth" ? "in-depth" : "everyday";
    } catch {
      return "everyday";
    }
  };
  const openManual = (id?: string) => {
    const version = manualVersion();
    setManualAt({ version, id: id ?? topicFor(version, helpArea ?? current.value).id });
  };
  const navigateManual = (at: ManualAt) => {
    try {
      localStorage.setItem("huysync.manual", at.version);
    } catch {
      // a private window: the version is not remembered
    }
    setManualAt(at);
  };
  // A place in the app from the manual's "Try it": an area, or one of Sound's tabs or Settings' sections.
  const goPlace = (place: string) => {
    const [area, part] = place.split("/");
    if (area === "settings" && part) history.replaceState(null, "", `#set-${part}`);
    if (area === "sound" && part) {
      try {
        sessionStorage.setItem("huysync.sound.tab", part);
      } catch {
        // goes to Sound's first tab instead
      }
    }
    if (area && TABS.some((t) => t.value === area)) go(area);
  };
  // The key handler reads these when a key comes, not when it was set up.
  useEffect(() => {
    live.current = { shortcuts, state, act, call, guest, openManual };
  });
  const liveFigures: LiveFigures = {
    speakers: String(members),
    spread: sync ? `${sync.skew_ms.toFixed(2)} ms apart` : undefined,
    verdict: sync ? sync.verdict.replace(/_/g, " ") : undefined,
    lipsync: state?.engine.lipsync_ms !== undefined ? `${state.engine.lipsync_ms.toFixed(0)} ms` : undefined,
    mode: state?.engine.latency_mode,
    volume: state ? `${(20 * Math.log10(Math.max(1e-6, state.engine.volume))).toFixed(1)} dB` : undefined,
  };
  // The tab's icon: the mark, its bobs in the colour of the sync level (served beside the page).
  const iconLevel =
    sync?.verdict === "in_sync"
      ? "ok"
      : sync?.verdict === "acceptable"
        ? "drift"
        : sync?.verdict === "out_of_sync"
          ? "out"
          : "";
  useEffect(() => {
    const link = document.getElementById("icon") as HTMLLinkElement | null;
    if (link)
      link.href = iconLevel ? `./favicon-${iconLevel}.svg` : "./favicon.svg";
  }, [iconLevel]);
  const syncTone =
    sync?.verdict === "in_sync"
      ? "var(--g-ok)"
      : sync?.verdict === "acceptable"
        ? "var(--g-warn)"
        : sync?.verdict === "out_of_sync"
          ? "var(--g-bad)"
          : "var(--g-ink-3)";

  return (
    <NavContext.Provider value={go}>
    <PageSearchContext.Provider value={setPageSearch}>
    <SubNavContext.Provider value={setSubNav}>
    <HelpAreaContext.Provider value={setHelpArea}>
      <div className="g-app" data-sidebar={look.sidebar ? "open" : "closed"}>
        <nav className="g-sidebar g-thick" aria-label="Zones and setup" ref={sidebar}>
          <span className="g-nav-pill" ref={pill} aria-hidden="true" />
          <div className="g-brand">
            <BrandMark />
            <span className="g-wide">HuygenSync</span>
          </div>
          {!guest && (
            <>
              <div className="g-label g-side-label">Zones</div>
              <div
                role="radiogroup"
                aria-label="Zones"
                data-testid="zone-switcher"
              >
                {(zones.length
                  ? zones
                  : [{ name: zone, members: [], source: "", playing: false }]
                ).map((z) => {
                  const on = z.name === zone && tab === "home";
                  return (
                    <button
                      key={z.name}
                      type="button"
                      role="radio"
                      aria-checked={z.name === zone}
                      aria-current={on ? "page" : undefined}
                      className="g-nav-item"
                      data-testid={
                        z.name === zone ? "tab-home" : `zone-${z.name}`
                      }
                      data-zone={z.name}
                      onClick={() => {
                        setZone(z.name);
                        changePage(() => setTab("home"));
                      }}
                    >
                      <Icon
                        d="M7.8 7.8a6 6 0 0 0 0 8.4M16.2 7.8a6 6 0 0 1 0 8.4M5 5a10 10 0 0 0 0 14M19 5a10 10 0 0 1 0 14"
                        active={on}
                      />
                      <span className="g-nav-label">
                        {z.name === "main" ? "Main zone" : z.name}
                      </span>
                      <span className="g-nav-count">
                        {z.members.length}
                        <i
                          style={{
                            background:
                              z.name === zone
                                ? syncTone
                                : z.playing
                                  ? "var(--g-ok)"
                                  : "var(--g-ink-3)",
                          }}
                        />
                      </span>
                    </button>
                  );
                })}
              </div>
              <button
                type="button"
                className="g-nav-item"
                onClick={() => changePage(() => setTab("settings"))}
                data-testid="new-zone"
              >
                <Icon d="M12 6v12M6 12h12" />
                <span className="g-nav-label">New zone</span>
              </button>
              <div className="g-label g-side-label">Setup</div>
              {DESK.filter((t) => t.value !== "home").map((t) => (
                <div key={t.value} className="g-nav-slot">
                  <button
                    type="button"
                    className="g-nav-item"
                    aria-current={t.value === current.value ? "page" : undefined}
                    data-testid={`tab-${t.value}`}
                    title={t.label}
                    onClick={() => changePage(() => setTab(t.value))}
                  >
                    <Icon d={t.icon} active={t.value === current.value} />
                    <span className="g-nav-label">{t.label}</span>
                  </button>
                  {t.value === current.value && subNav && <SubNavList nav={subNav} />}
                </div>
              ))}
            </>
          )}
          <div className="g-side-foot g-thin">
            <Icon d="M10 3h4a3 3 0 0 1 3 3v12a3 3 0 0 1-3 3h-4a3 3 0 0 1-3-3V6a3 3 0 0 1 3-3zM12 17h.01" />
            <span className="g-side-foot-text">
              <span style={{ fontWeight: 550 }}>
                {guest ? "Guest" : "Phone remote"}
              </span>
              <span className="g-c-tertiary g-s-sm" data-testid="connection">
                {c.text}
                {!guest && paired !== null ? ` · ${paired} paired` : ""}
              </span>
            </span>
            <span
              className={`g-led g-led-${c.tone}`}
              role="img"
              aria-label={c.text}
            />
          </div>
        </nav>

        <div className="g-page">
          <header className="g-hdr" ref={header}>
            <div className="g-hdr-bg" aria-hidden="true" />
            <div className="g-hl">
            <button
              type="button"
              className="g-chev"
              aria-label={
                look.sidebar ? "Hide the sidebar" : "Show the sidebar"
              }
              aria-expanded={look.sidebar}
              onClick={() => look.set({ sidebar: !look.sidebar })}
            >
              <svg
                width="18"
                height="18"
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="1.7"
                strokeLinecap="round"
                aria-hidden="true"
              >
                <rect x="3.5" y="4.5" width="17" height="15" rx="3.5" />
                <path d="M9.5 4.5v15" />
              </svg>
            </button>
            <div className="g-ttl">
              <h1 className="g-wide">{title}</h1>
              <span className="g-c-tertiary g-s-sm">{subtitle}</span>
            </div>
            </div>
            <div className="g-hc">
              {lost ? (
                <ConnectionLost connection={connection} retryAt={retryAt} onRetry={reconnect} />
              ) : !guest && (
                <CommandBar
                  areas={TABS}
                  go={go}
                  page={pageSearch}
                  manual={{
                    find: (q) => searchManual(manualVersion(), q, 4).map((h) => ({ id: h.topic.id, title: h.topic.title, about: h.topic.summary })),
                    open: (id) => openManual(id),
                  }}
                />
              )}
            </div>
            <div className="g-hr">
              <button
                type="button"
                className="g-btn g-btn-secondary g-btn-md g-help-btn"
                aria-label="Open the manual for this page (?)"
                title="Manual (?)"
                data-testid="header-help"
                onClick={() => openManual()}
              >
                ?
              </button>
              {state?.group.self_heal?.listening && (
                <span
                  className="g-pill g-pill-info"
                  data-testid="mic-listening"
                >
                  Microphone listening
                </span>
              )}
              {state && !guest && (
                <>
                  <button
                    type="button"
                    className="g-btn g-btn-secondary g-btn-md g-night"
                    aria-pressed={night.shown}
                    aria-busy={night.pending || undefined}
                    data-testid="header-night"
                    onClick={toggleNight}
                  >
                    <span className="g-night-icon" key={nightPing}>
                      <Icon d="M19 14.5A7.5 7.5 0 1 1 9.5 5a6 6 0 0 0 9.5 9.5z" />
                    </span>
                    <span className="g-hr-label">Night</span>
                  </button>
                  <button
                    type="button"
                    className="g-btn g-btn-secondary g-btn-md"
                    aria-pressed={sleeping}
                    data-testid="header-sleep"
                    onClick={() =>
                      void act("group.sleep", { minutes: nextSleep() })
                    }
                  >
                    <Icon d="M12 5.5a7.5 7.5 0 1 0 0 15 7.5 7.5 0 1 0 0-15zM12 9.5V13l2.5 1.5" />
                    <span className="g-hr-label">
                      {sleeping
                        ? `Sleep ${Math.ceil(state.group.sleep_minutes)} min`
                        : "Sleep"}
                    </span>
                  </button>
                </>
              )}
            </div>
          </header>
          {(connection === "refused" || connection === "no-token") &&
            !state &&
            !onThisComputer() && <PairForm />}
          {(connection === "refused" || connection === "no-token") &&
            !state &&
            onThisComputer() && (
              <Banner
                status="error"
                title={
                  connection === "no-token"
                    ? "No session token"
                    : "Cannot reach HuygenSync"
                }
                description="Open the address huysyncd printed when it started."
              />
            )}
          {/* Keyed by zone: a screen's own state (a selection, an open wizard) belongs to one zone. */}
          <main
            key={`${zone}:${current.value}`}
            className="g-content"
            inert={lost || undefined}
            data-stale={lost || undefined}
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
            ) : connection === "connecting" || connection === "closed" ? (
              <PageSkeleton />
            ) : null}
          </main>
        </div>

        {!guest && (
          <nav className="g-tabbar g-thick" aria-label="Areas">
            {PHONE_BAR.map((v) => {
              const t = TABS.find((x) => x.value === v)!;
              const on =
                v === current.value ||
                (v === "more" && UNDER_MORE.has(current.value));
              return (
                <button
                  key={v}
                  type="button"
                  aria-current={on ? "page" : undefined}
                  data-testid={`tabbar-${v}`}
                  onClick={() => changePage(() => setTab(v))}
                >
                  <Icon d={t.icon} active={on} />
                  <span>{v === "home" ? "Now" : t.label}</span>
                </button>
              );
            })}
          </nav>
        )}

        <Scrollbars />
        <Toasts notice={notice} />
        {manualAt && (
          <ManualSheet
            at={manualAt}
            onNavigate={navigateManual}
            onClose={() => setManualAt(null)}
            go={goPlace}
            live={liveFigures}
            say={(text, tone) => say(text, tone ?? "info", undefined, "manual")}
          />
        )}
      </div>
    </HelpAreaContext.Provider>
    </SubNavContext.Provider>
    </PageSearchContext.Provider>
    </NavContext.Provider>
  );
}
