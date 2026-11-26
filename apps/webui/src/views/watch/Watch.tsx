// Watch: a video's picture on the TV, its sound on every speaker, lips and voices together. Choose a video
// (the desktop's file chooser, a typed path, or a recent one), choose where the picture plays (this
// computer's screens, through HuygenSync's own player, or a TV on the network over Google Cast or DLNA),
// and play. The picture delay says how late a screen shows its picture, so the sound can wait for it.
import { useCallback, useEffect, useState } from "react";

import { useHuysync } from "../../api/HuysyncContext";
import type { WatchState, WatchTarget } from "../../api/store";
import { Figure } from "../../manual/figures";
import { formatTime, pictureNote } from "./follow";
import "./watch.css";

const RECENT_KEY = "huysync.watch.recent";
type Recent = { path: string; title: string };

function readRecent(): Recent[] {
  try {
    const r = JSON.parse(localStorage.getItem(RECENT_KEY) ?? "[]") as Recent[];
    return Array.isArray(r) ? r.filter((x) => typeof x.path === "string").slice(0, 6) : [];
  } catch {
    return [];
  }
}
function remember(path: string, title: string) {
  try {
    const list = [{ path, title }, ...readRecent().filter((r) => r.path !== path)].slice(0, 6);
    localStorage.setItem(RECENT_KEY, JSON.stringify(list));
  } catch {
    /* a private window: no recent list */
  }
}

const KIND_ICON: Record<string, string> = {
  screen: "M3 5h18v11H3zM8 20h8M12 16v4",
  cast: "M3 18a3 3 0 0 1 3 3M3 14a7 7 0 0 1 7 7M3 10a11 11 0 0 1 11 11M3 8V5h18v14h-5",
  dlna: "M4 6h16v10H4zM9 20h6M12 16v4M8 11l2 2 4-4",
};

interface ScreenLike {
  label?: string;
  availLeft: number;
  availTop: number;
  availWidth: number;
  availHeight: number;
  isPrimary?: boolean;
}

/** Opens HuygenSync's player window, on a given screen where the browser can place it. */
function openPlayer(screen?: ScreenLike) {
  const f = screen
    ? `popup,left=${screen.availLeft},top=${screen.availTop},width=${screen.availWidth},height=${screen.availHeight}`
    : "popup,width=1280,height=720";
  window.open("/watch", "huysync-player", f);
}

function Picker({ onOpen }: { onOpen: (path: string) => Promise<void> }) {
  const { call, computer, say } = useHuysync();
  const [path, setPath] = useState("");
  const [choosing, setChoosing] = useState(false);
  const recent = readRecent();
  const choose = async () => {
    setChoosing(true);
    try {
      const r = (await call("source.pick_file", { kind: "video" })) as { path: string };
      await onOpen(r.path);
    } catch (e) {
      const kind = (e as { kind?: string }).kind;
      if (kind === "unavailable") say("This computer has no file chooser HuygenSync can open: type the video's path", "warning");
      else if (kind !== "cancelled") say(e instanceof Error ? e.message : String(e), "error");
    } finally {
      setChoosing(false);
    }
  };
  return (
    <section className="g-card g-pad g-watch-empty" data-testid="watch-empty">
      <div className="g-app-fig g-watch-fig" aria-hidden="true">
        <Figure name="watch" />
      </div>
      <div className="g-watch-empty-text">
        <span className="g-wide g-watch-h">Watch a film, hear it everywhere</span>
        <p className="g-c-secondary">
          The picture plays on your TV, through a cable or over Wi-Fi; the sound plays on every speaker, and they
          stay together.
        </p>
        {computer ? (
          <>
            <button type="button" className="g-btn g-btn-primary g-btn-big" disabled={choosing} onClick={() => void choose()} data-testid="watch-choose">
              {choosing ? "Choosing in the window that opened…" : "Choose a video…"}
            </button>
            <form
              className="g-watch-path"
              onSubmit={(e) => {
                e.preventDefault();
                if (path.trim()) void onOpen(path.trim());
              }}
            >
              <input
                className="g-input"
                placeholder="Or type its path: /home/you/Videos/film.mkv"
                aria-label="The video's path"
                value={path}
                onChange={(e) => setPath(e.target.value)}
                data-testid="watch-path"
              />
              <button type="submit" className="g-btn g-btn-secondary" disabled={!path.trim()}>
                Open
              </button>
            </form>
            {recent.length > 0 && (
              <div className="g-watch-recent">
                <span className="g-label">Recent</span>
                {recent.map((r) => (
                  <button key={r.path} type="button" className="g-watch-recent-item" onClick={() => void onOpen(r.path)} title={r.path}>
                    {r.title}
                  </button>
                ))}
              </div>
            )}
          </>
        ) : (
          <p className="g-c-tertiary g-s-sm">A video is opened on the computer; once it is, this phone is its remote.</p>
        )}
      </div>
    </section>
  );
}

function Targets({ w }: { w: WatchState }) {
  const { call, act } = useHuysync();
  const [targets, setTargets] = useState<WatchTarget[]>([]);
  const [screens, setScreens] = useState<ScreenLike[] | null>(null);
  const look = useCallback(async () => {
    try {
      const r = (await call("watch.targets", {})) as { targets: WatchTarget[] };
      setTargets(r.targets);
    } catch {
      setTargets([]);
    }
  }, [call]);
  useEffect(() => {
    void look();
    // TVs answer over a few seconds: look again shortly.
    const t = setTimeout(() => void look(), 3000);
    return () => clearTimeout(t);
  }, [look]);
  const pickScreen = async () => {
    const api = (window as unknown as { getScreenDetails?: () => Promise<{ screens: ScreenLike[] }> }).getScreenDetails;
    if (!api) return openPlayer();
    try {
      setScreens((await api()).screens);
    } catch {
      openPlayer();
    }
  };
  return (
    <section className="g-card g-pad" aria-labelledby="watch-on" data-testid="watch-targets">
      <div className="g-watch-head">
        <span id="watch-on" className="g-label">
          Picture on
        </span>
        <button type="button" className="g-btn g-btn-ghost g-btn-sm" onClick={() => void look()}>
          Look for TVs again
        </button>
      </div>
      <div className="g-watch-targets">
        {(targets.length ? targets : [{ id: "screen", name: "This computer's screens", kind: "screen", medium: "Wired" }]).map((t) => (
          <button
            key={t.id}
            type="button"
            className="g-watch-target"
            aria-pressed={w.target === t.id}
            onClick={() => void act("watch.show_on", { target: t.id }, `Picture on ${t.name}`)}
            data-testid={`watch-target-${t.kind}`}
          >
            <svg viewBox="0 0 24 24" aria-hidden="true">
              <path d={KIND_ICON[t.kind] ?? KIND_ICON.screen} />
            </svg>
            <b>{t.name}</b>
            <small>{t.medium}</small>
          </button>
        ))}
      </div>
      {targets.length === 1 && (
        <p className="g-c-tertiary g-s-sm">
          No TV answered on this network yet. A TV with Chromecast built in, Google TV or Android TV, or one with DLNA
          (often called Screen share or Media renderer) appears here when it is on.
        </p>
      )}
      {w.target === "screen" && w.open && (
        <div className="g-watch-screen">
          <button type="button" className="g-btn g-btn-primary" onClick={() => openPlayer()} data-testid="watch-open-player">
            Open the player
          </button>
          <button type="button" className="g-btn g-btn-secondary" onClick={() => void pickScreen()}>
            On which screen…
          </button>
          {screens?.map((s, i) => (
            <button key={i} type="button" className="g-btn g-btn-ghost" onClick={() => openPlayer(s)}>
              {`${s.label || (s.isPrimary ? "Main screen" : `Screen ${i + 1}`)} · ${s.availWidth}×${s.availHeight}`}
            </button>
          ))}
          <p className="g-c-tertiary g-s-sm">
            The player opens in a window; put it on the TV (or choose the screen) and press F for full screen.
          </p>
        </div>
      )}
    </section>
  );
}

export function Watch() {
  const { state, telemetry, act, call, say } = useHuysync();
  const w = state?.watch;
  const open = async (path: string) => {
    try {
      const r = (await call("watch.open", { path })) as WatchState;
      remember(path, r.title ?? path.split("/").pop() ?? path);
      await call("watch.play", {});
    } catch (e) {
      say(e instanceof Error ? e.message : String(e), "error");
    }
  };
  if (!w) return <p className="g-c-tertiary">This HuygenSync is older than Watch.</p>;
  if (!w.available)
    return (
      <section className="g-card g-pad">
        <p>This HuygenSync was built without FFmpeg, so it cannot read video files.</p>
      </section>
    );
  const position = w.playing && telemetry?.watch ? telemetry.watch.position_s : (w.paused_at ?? 0);
  const duration = w.duration_s ?? 0;
  const delay = w.picture_delay_ms[w.target] ?? 0;
  const note = w.target === "screen" ? pictureNote(w.video?.codec, w.container) : "";
  return (
    <div className="g-watch" data-testid="view-watch-body">
      {!w.open ? (
        <Picker onOpen={open} />
      ) : (
        <section className="g-card g-pad g-watch-now" data-testid="watch-now">
          <div className="g-watch-head">
            <div className="g-watch-what">
              <span className="g-label">{w.ended ? "Finished" : w.starting ? "Starting on the TV…" : w.playing ? "Watching" : "Paused"}</span>
              <span className="g-wide g-watch-h">{w.title}</span>
              <span className="g-watch-chips">
                {w.video?.codec && <span>{`${w.video.height ? `${w.video.height}p` : ""} ${w.video.codec.toUpperCase()}`.trim()}</span>}
                {w.audio_codec && <span>{`Sound: ${w.audio_codec.toUpperCase()}`}</span>}
                {duration > 0 && <span>{formatTime(duration)}</span>}
              </span>
            </div>
            <button type="button" className="g-btn g-btn-ghost g-btn-sm" onClick={() => void act("watch.stop", {})} data-testid="watch-close">
              Close
            </button>
          </div>
          {note && <p className="g-watch-note">{note}</p>}
          {w.problem && <p className="g-watch-note g-watch-problem">{w.problem}</p>}
          <div className="g-watch-transport">
            <button type="button" className="g-watch-round" aria-label="Back 10 seconds" onClick={() => void act("watch.seek", { s: Math.max(0, position - 10) })}>
              <svg viewBox="0 0 24 24" aria-hidden="true">
                <path d="M11 6 5 12l6 6M19 6l-6 6 6 6" />
              </svg>
            </button>
            <button
              type="button"
              className="g-watch-round g-watch-play"
              aria-label={w.playing ? "Pause" : "Play"}
              onClick={() => void act(w.playing ? "watch.pause" : "watch.play", {})}
              data-testid="watch-toggle"
            >
              <svg viewBox="0 0 24 24" aria-hidden="true">
                <path d={w.playing ? "M7 5h3v14H7zM14 5h3v14h-3z" : "M8 5l11 7-11 7z"} />
              </svg>
            </button>
            <button type="button" className="g-watch-round" aria-label="On 10 seconds" onClick={() => void act("watch.seek", { s: position + 10 })}>
              <svg viewBox="0 0 24 24" aria-hidden="true">
                <path d="m13 6 6 6-6 6M5 6l6 6-6 6" />
              </svg>
            </button>
            <span className="g-watch-time" data-testid="watch-time">{formatTime(position)}</span>
            <input
              type="range"
              className="g-watch-scrub"
              min={0}
              max={Math.max(1, duration)}
              step={1}
              value={Math.min(position, duration || position)}
              aria-label="Position in the video"
              onChange={(e) => void act("watch.seek", { s: Number(e.target.value) })}
            />
            <span className="g-watch-time">{formatTime(duration)}</span>
          </div>
          <div className="g-watch-delay">
            <span>
              <b>Picture delay</b>
              <small>How late this screen shows its picture. If voices come before lips move, make it larger.</small>
            </span>
            <span className="g-watch-delay-ctl">
              <button type="button" onClick={() => void act("watch.picture_delay", { ms: Math.max(-500, delay - 10) })} aria-label="10 ms less">
                −
              </button>
              <output data-testid="watch-delay">{`${delay > 0 ? "+" : ""}${delay} ms`}</output>
              <button type="button" onClick={() => void act("watch.picture_delay", { ms: Math.min(2000, delay + 10) })} aria-label="10 ms more">
                +
              </button>
            </span>
          </div>
        </section>
      )}
      <Targets w={w} />
    </div>
  );
}
