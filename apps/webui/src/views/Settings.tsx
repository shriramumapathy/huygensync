// Settings, as the board draws it: Appearance first, then a folding section for each part of the setup
// with a line that says how it stands (Group, Engine, Profiles, Zones, Phone remote, Receivers, Home
// Assistant, Keyboard shortcuts, Outputs, Health check, Configuration); beside them what was changed
// this session. Closed sections stay on the page (hidden), so they keep what they loaded.
import { useCallback, useEffect, useMemo, useState, type ReactNode } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { AppearanceCard } from "../ui/Appearance";
import {
  Badge,
  Button,
  SegmentedControl,
  SegmentedControlItem,
  Switch,
  Text,
  TextInput,
} from "../ui/kit";
import { EngineCard } from "./Advanced";
import { ConfigEditor } from "./config/ConfigEditor";
import { HomeAssistantCard } from "./HomeAssistant";
import { ReceiversCard } from "./Receivers";
import { RemoteCard } from "./Remote";
import { ShortcutsCard } from "./Shortcuts";
import { useZones, ZonesCard } from "./Zones";
import { useHelpArea, useSubNav } from "./nav";

interface Finding {
  code: string;
  severity: "error" | "warning" | "info";
  title: string;
  fix: string;
}

function Fold({
  id,
  title,
  summary,
  open,
  onToggle,
  children,
}: {
  id: string;
  title: string;
  summary: string;
  open: boolean;
  onToggle: () => void;
  children: ReactNode;
}) {
  return (
    <section className="g-card g-fold" aria-label={title} id={`set-${id}`} data-sec={id} data-scroll-label={title}>
      <button
        type="button"
        className="g-fold-head"
        aria-expanded={open}
        aria-controls={`fold-${id}`}
        data-testid={`section-${id}`}
        onClick={onToggle}
      >
        <span className="g-ri-name">
          <span className="g-wide g-fold-title">{title}</span>
          <span className="g-c-tertiary g-s-sm">{summary}</span>
        </span>
        <svg
          className="g-rot"
          width="16"
          height="16"
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="2"
          strokeLinecap="round"
          aria-hidden="true"
          style={{ transform: `rotate(${open ? 180 : 0}deg)` }}
        >
          <path d="m6 9 6 6 6-6" />
        </svg>
      </button>
      <div id={`fold-${id}`} className="g-fold-body" hidden={!open}>
        {children}
      </div>
    </section>
  );
}

function Doctor({ onCount }: { onCount: (n: number | null) => void }) {
  const { call } = useHuysync();
  const [findings, setFindings] = useState<Finding[] | null>(null);
  const run = useCallback(async () => {
    try {
      const f = ((await call("system.doctor", {})) as { findings: Finding[] })
        .findings;
      setFindings(f);
      onCount(f.length);
    } catch {
      setFindings(null);
      onCount(null);
    }
  }, [call, onCount]);
  useEffect(() => void run(), [run]);
  return (
    <div data-testid="doctor">
      <div className="g-row-between">
        <Text color="secondary" size="sm">
          {findings?.length === 0
            ? "Nothing wrong found: the outputs are held, playing and in sync."
            : "What is wrong, and what to do about it."}
        </Text>
        <Button
          label="Check again"
          size="sm"
          variant="secondary"
          clickAction={run}
        />
      </div>
      {findings?.map((f) => (
        <div
          key={f.code + f.title}
          className="g-finding"
          data-testid={`finding-${f.code}`}
        >
          <span className="g-row">
            <Badge
              variant={
                f.severity === "error"
                  ? "error"
                  : f.severity === "warning"
                    ? "warning"
                    : "neutral"
              }
              label={f.severity}
            />
            <Text weight="semibold">{f.title}</Text>
          </span>
          <Text color="secondary" size="sm">
            {f.fix}
          </Text>
        </div>
      ))}
    </div>
  );
}

// The sections, in the order the page shows them: listed in the sidebar under Settings (useSubNav), or as a
// strip at the top of the page where the sidebar is a rail of icons or closed.
const SECTIONS: [string, string][] = [
  ["appearance", "Appearance"],
  ["group", "Group"],
  ["engine", "Engine"],
  ["profiles", "Profiles"],
  ["zones", "Zones"],
  ["remote", "Phone remote"],
  ["receivers", "Receivers"],
  ["mqtt", "Home Assistant"],
  ["keys", "Keys"],
  ["outputs", "Outputs"],
  ["health", "Health check"],
  ["config", "Configuration"],
];

/** The section the reader is in: the last one whose top has passed under the header. An observer reports
 * sections crossing a line just under the header, so scrolling reads no layout (a measurement on every
 * frame of a scroll was most of what was left of its cost, after the blurs). A section picked from the
 * list stays marked until the reader scrolls by hand: one near the end cannot reach the top, and the
 * marker would otherwise land on the last section instead of the one asked for. */
function useScrollSpy(ids: string[]): [string, (id: string) => void] {
  const [at, setAt] = useState(ids[0] ?? "");
  const [pinned, setPinned] = useState<string | null>(null);
  useEffect(() => {
    if (!pinned) return;
    const release = () => setPinned(null);
    const opts = { passive: true } as const;
    window.addEventListener("wheel", release, opts);
    window.addEventListener("touchmove", release, opts);
    window.addEventListener("keydown", release);
    return () => {
      window.removeEventListener("wheel", release);
      window.removeEventListener("touchmove", release);
      window.removeEventListener("keydown", release);
    };
  }, [pinned]);
  useEffect(() => {
    const above = new Set<string>();
    const pick = () => {
      let cur = ids[0] ?? "";
      for (const id of ids) if (above.has(id)) cur = id;
      const s = document.scrollingElement;
      if (s && s.scrollTop + window.innerHeight >= s.scrollHeight - 4) {
        const last = [...ids].reverse().find((id) => document.getElementById(`set-${id}`));
        if (last) cur = last;
      }
      setAt(cur);
    };
    // A section is "passed" once its top is above the line 140 px from the top of the window.
    const io = new IntersectionObserver(
      (entries) => {
        for (const e of entries) {
          const id = (e.target as HTMLElement).dataset.sec ?? "";
          if (e.boundingClientRect.top < 140) above.add(id);
          else above.delete(id);
        }
        pick();
      },
      { rootMargin: "-140px 0px 0px 0px", threshold: [0, 1] },
    );
    for (const id of ids) {
      const el = document.getElementById(`set-${id}`);
      if (el) io.observe(el);
    }
    return () => io.disconnect();
  }, [ids]);
  return [pinned ?? at, setPinned];
}

export function Settings() {
  const { state, act, call, computer, changes, zone } = useHuysync();
  const { zones } = useZones();
  const [profiles, setProfiles] = useState<string[]>([]);
  const [name, setName] = useState("");
  const [open, setOpen] = useState<Record<string, boolean>>({});
  const [findings, setFindings] = useState<number | null>(null);
  const shownSections = useMemo(
    () => SECTIONS.filter(([id]) => id !== "config" || computer),
    [computer],
  );
  const sectionIds = useMemo(() => shownSections.map(([id]) => id), [shownSections]);
  const [spy, pinSection] = useScrollSpy(sectionIds);
  const refresh = useCallback(async () => {
    try {
      setProfiles(
        ((await call("group.list_profiles", {})) as { profiles: string[] })
          .profiles,
      );
    } catch {
      setProfiles([]);
    }
  }, [call]);
  useEffect(() => void refresh(), [refresh]);
  const goTo = (id: string) => {
    pinSection(id);
    if (id !== "appearance") setOpen((o) => ({ ...o, [id]: true }));
    requestAnimationFrame(() =>
      document.getElementById(`set-${id}`)?.scrollIntoView({ behavior: "smooth", block: "start" }),
    );
  };
  useSubNav(shownSections, spy, goTo);
  useHelpArea(`settings/${spy}`);
  // Sent here for one section ("Set up the phone remote" on Speakers): open it and go to it, once.
  const asked = /^#set-([a-z]+)$/.exec(location.hash)?.[1];
  const loadedState = !!state;
  useEffect(() => {
    if (!asked || !loadedState || !sectionIds.includes(asked)) return;
    history.replaceState(null, "", location.pathname + location.search);
    // Not cancelled when the address changes back (that re-renders this page): it is asked for once.
    setTimeout(() => goTo(asked), 120);
    // Only when the page opens with a section asked for; goTo is the same every render.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [asked, loadedState, sectionIds]);
  if (!state) return null;
  const own = state.ownership as {
    available?: boolean;
    state?: string;
    problems?: string[];
    jack_route?: string;
    headphones?: { card: string; split: string }[];
  };
  const cards = own.headphones ?? [];
  const separate = cards.some((h) => h.split === "ready");
  const canSplit = cards.some((h) => h.split === "needs_setup");
  const fold = (id: string) => ({
    id,
    open: !!open[id],
    onToggle: () => setOpen({ ...open, [id]: !open[id] }),
  });

  return (
    <div className="g-home g-settings g-settings2">
      <nav className="g-srail" aria-label="Settings sections" data-testid="settings-rail">
        {shownSections.map(([id, label]) => (
          <a
            key={id}
            href={`#set-${id}`}
            className="g-srail-item"
            aria-current={spy === id ? "true" : undefined}
            onClick={(e) => {
              e.preventDefault();
              goTo(id);
            }}
          >
            {label}
          </a>
        ))}
      </nav>
      <div className="g-col">
        <div id="set-appearance" data-sec="appearance" data-scroll-label="Appearance" className="g-sec-anchor">
          <AppearanceCard />
        </div>
        <Fold
          {...fold("group")}
          title="Group"
          summary={`${state.group.kind === "earphones" ? "Earphones" : "Speakers"}; measuring and rejoining`}
        >
          <div className="g-stack g-stack-tight">
            <SegmentedControl
              label="Kind"
              size="sm"
              value={state.group.kind}
              onChange={(v) =>
                void act("group.configure", {
                  kind: v as "speakers" | "earphones",
                })
              }
            >
              <SegmentedControlItem value="speakers" label="Speakers" />
              <SegmentedControlItem value="earphones" label="Earphones" />
            </SegmentedControl>
            <Switch
              label="Measure when a speaker joins (a short sweep; the microphone listens)"
              value={state.group.auto_calibrate}
              onChange={(v) =>
                void act("group.configure", { auto_calibrate: v })
              }
            />
            <Switch
              label="Known speakers rejoin by themselves"
              value={state.group.auto_join}
              onChange={(v) => void act("group.configure", { auto_join: v })}
            />
            {state.group.start_source && zone === "main" && (
              <SegmentedControl
                label="When HuygenSync starts, play"
                size="sm"
                value={state.group.start_source}
                data-testid="start-source"
                onChange={(v) =>
                  void act(
                    "group.configure",
                    { start_source: v as "loopback" | "capture" | "none" },
                    v === "none" ? "Starts silent" : v === "loopback" ? "Starts with the computer's sound" : "Starts with the line-in",
                  )
                }
              >
                <SegmentedControlItem value="loopback" label="The computer's sound" />
                <SegmentedControlItem value="capture" label="Line-in" />
                <SegmentedControlItem value="none" label="Nothing" />
              </SegmentedControl>
            )}
            <Button
              label="Measure every speaker now"
              singleFlight
              size="sm"
              variant="secondary"
              clickAction={async () =>
                void (await act("calibration.start", {}, "measuring"))
              }
            />
          </div>
        </Fold>
        <Fold
          {...fold("engine")}
          title="Engine"
          summary={`${state.engine.latency_mode} latency, ${state.engine.resampler_quality} quality, ${state.engine.group_latency_ms.toFixed(0)} ms in all`}
        >
          <div className="g-stack g-stack-tight">
            <SegmentedControl
              label="Latency: less delay, or more margin for Bluetooth hiccups"
              size="sm"
              value={state.engine.latency_mode}
              onChange={(v) =>
                void act("engine.set_latency_mode", {
                  mode: v as "low" | "balanced" | "safe",
                })
              }
            >
              <SegmentedControlItem value="low" label="Low" />
              <SegmentedControlItem value="balanced" label="Balanced" />
              <SegmentedControlItem value="safe" label="Safe" />
            </SegmentedControl>
            <SegmentedControl
              label="Resampler"
              size="sm"
              value={state.engine.resampler_quality}
              onChange={(v) =>
                void act("engine.set_resampler_quality", {
                  quality: v as "fast" | "balanced" | "best",
                })
              }
            >
              <SegmentedControlItem value="fast" label="Fast" />
              <SegmentedControlItem value="balanced" label="Balanced" />
              <SegmentedControlItem value="best" label="Best" />
            </SegmentedControl>
            <EngineCard />
          </div>
        </Fold>
        <Fold
          {...fold("profiles")}
          title="Profiles"
          summary={
            profiles.length
              ? `${profiles.length} saved: who plays, with their settings`
              : "Who plays, with their settings; none saved"
          }
        >
          <div className="g-chips">
            {profiles.map((p) => (
              <button
                key={p}
                type="button"
                className="g-chip"
                onClick={() =>
                  void act("group.load_profile", { name: p }, `loaded ${p}`)
                }
              >
                {p}
              </button>
            ))}
          </div>
          <form
            className="g-scene-save"
            onSubmit={(e) => {
              e.preventDefault();
              const n = name.trim();
              if (!n) return;
              void act("group.save_profile", { name: n }, "profile saved").then(
                () => {
                  setName("");
                  void refresh();
                },
              );
            }}
          >
            <TextInput
              label="Save the group as"
              value={name}
              onChange={setName}
            />
            <button
              type="submit"
              className="g-btn g-btn-primary g-btn-md"
              disabled={!name.trim()}
            >
              Save
            </button>
          </form>
        </Fold>
        <Fold
          {...fold("zones")}
          title="Zones"
          summary={`${Math.max(1, zones.length)} ${zones.length === 1 ? "zone" : "zones"}, each with its own speakers and source`}
        >
          <ZonesCard />
        </Fold>
        <Fold
          {...fold("remote")}
          title="Phone remote"
          summary="Pairing, guests' phones and silent disco"
        >
          <RemoteCard />
        </Fold>
        <Fold
          {...fold("receivers")}
          title="Receivers"
          summary="AirPlay and Spotify Connect, playing into HuygenSync"
        >
          <ReceiversCard />
        </Fold>
        <Fold
          {...fold("mqtt")}
          title="Home Assistant"
          summary="Through an MQTT broker; off unless you set it up"
        >
          <HomeAssistantCard />
        </Fold>
        <Fold
          {...fold("keys")}
          title="Keyboard shortcuts"
          summary="Choose your own keys"
        >
          <ShortcutsCard />
        </Fold>
        <Fold
          {...fold("outputs")}
          title="Outputs"
          summary={
            own.available === false
              ? "This daemon does not take outputs from the desktop"
              : own.state === "owned"
                ? "Held by HuygenSync"
                : "With the desktop"
          }
        >
          {own.available !== false && (
            <>
              {(own.problems ?? []).map((p) => (
                <Text key={p} color="secondary">
                  {p}
                </Text>
              ))}
              <SegmentedControl
                label="Headphone jack"
                size="sm"
                value={own.jack_route ?? "auto"}
                onChange={(v) =>
                  void act("ownership.set_jack_route", {
                    route: v as "auto" | "speakers" | "headphones" | "both",
                  })
                }
              >
                <SegmentedControlItem value="auto" label="Auto" />
                <SegmentedControlItem value="speakers" label="Speakers" />
                <SegmentedControlItem value="headphones" label="Headphones" />
                <SegmentedControlItem value="both" label="Both" />
              </SegmentedControl>
              <Text color="tertiary" size="sm" data-testid="jack-help">
                {separate
                  ? "Headphones are an output of their own here: they join the group when plugged in, beside the speakers. The route applies to any other card."
                  : "The speakers and the headphone jack share one output on this computer, so they are switched, not played separately. Auto: plugged-in headphones take over from the speakers."}
              </Text>
              {canSplit && (
                <Text color="secondary" size="sm" data-testid="jack-can-split">
                  This sound card can play headphones as an output of their own.
                  One-time setup with root, then restart:{" "}
                  <code>sudo ./scripts/setup_independent_headphones.sh</code>
                </Text>
              )}
              {computer ? (
                <div className="g-chips">
                  <Button
                    label="Take over"
                    singleFlight
                    size="sm"
                    variant="secondary"
                    clickAction={async () =>
                      void (await act("ownership.takeover", {}))
                    }
                  />
                  <Button
                    label="Give back"
                    singleFlight
                    size="sm"
                    variant="ghost"
                    clickAction={async () =>
                      void (await act("ownership.release", {}))
                    }
                  />
                </div>
              ) : (
                <Text color="tertiary" size="sm">
                  Only the computer itself takes or gives back its outputs.
                </Text>
              )}
            </>
          )}
        </Fold>
        <Fold
          {...fold("health")}
          title="Health check"
          summary={
            findings === null
              ? "What is wrong, if anything"
              : findings === 0
                ? "Nothing wrong found"
                : `${findings} ${findings === 1 ? "thing" : "things"} to look at`
          }
        >
          <Doctor onCount={setFindings} />
        </Fold>
        {computer && (
          <Fold
            {...fold("config")}
            title="Configuration"
            summary="Every saved setting, with what it does"
          >
            <ConfigEditor />
          </Fold>
        )}
      </div>
      <aside className="g-card g-inspector" aria-label="Recent changes">
        <span className="g-label">Recent changes</span>
        {changes.length === 0 ? (
          <Text color="tertiary" size="sm">
            Nothing changed yet. Every change applies at once and is saved.
          </Text>
        ) : (
          <div className="g-meta-list" data-testid="recent-changes">
            {changes.slice(0, 12).map((c) => (
              <div key={c.at + c.text}>
                <span className="g-change">{c.text}</span>
                <b className="g-num">
                  {new Date(c.at).toLocaleTimeString([], {
                    hour: "2-digit",
                    minute: "2-digit",
                  })}
                </b>
              </div>
            ))}
          </div>
        )}
      </aside>
    </div>
  );
}
