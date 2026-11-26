// HuygenSync's own video player, at /watch: the picture of the video being watched, full screen on a screen
// of this computer (the TV on HDMI, say), kept with the sound the speakers play. It is muted: the sound is
// the group's. Every frame it compares where the picture is with the media time being heard (the daemon's
// telemetry, smoothed by HeardClock) plus this screen's picture delay, and trims its playback rate or jumps
// (steer). Controls appear when the pointer moves; keys: Space, ← →, F, [ ].
import { useEffect, useRef, useState } from "react";

import { useHuysync } from "../../api/HuysyncContext";
import { formatTime, HeardClock, steer } from "./follow";
import "./watch.css";

const SCREEN = "screen";

export function Player() {
  const { state, telemetry, act, connection } = useHuysync();
  const w = state?.watch;
  const video = useRef<HTMLVideoElement>(null);
  const clock = useRef(new HeardClock());
  const [idle, setIdle] = useState(false);
  const [gap, setGap] = useState(0);
  const [heardNow, setHeardNow] = useState(0);
  const onScreen = !!w?.open && w.target === SCREEN;
  const playing = !!w?.playing && !w.starting && onScreen;
  const delayMs = w?.picture_delay_ms[SCREEN] ?? 0;
  const live = useRef({ playing, delayMs, pausedAt: w?.paused_at ?? 0 });
  useEffect(() => {
    live.current = { playing, delayMs, pausedAt: w?.paused_at ?? 0 };
  });

  useEffect(() => {
    document.title = w?.title ? `${w.title} · HuygenSync` : "HuygenSync player";
  }, [w?.title]);

  // Each telemetry frame: where the sound is.
  useEffect(() => {
    const t = telemetry?.watch;
    if (t) clock.current.update(t.position_s, t.playing && playing, performance.now());
  }, [telemetry, playing]);

  // Every frame: the picture to the sound.
  useEffect(() => {
    let frame = 0;
    let last = 0;
    const tick = (now: number) => {
      frame = requestAnimationFrame(tick);
      const v = video.current;
      if (!v || v.readyState < 2) return;
      const { playing: on, delayMs: d, pausedAt } = live.current;
      if (!on) {
        if (!v.paused) v.pause();
        if (Math.abs(v.currentTime - pausedAt) > 0.1) v.currentTime = pausedAt;
        return;
      }
      const heard = clock.current.at(now);
      if (heard === null) return;
      // A screen that shows its picture late (a TV's processing) gets it that much earlier.
      const target = heard + d / 1000;
      const s = steer(v.currentTime, target);
      if (s.seek !== undefined) v.currentTime = s.seek;
      v.playbackRate = s.rate;
      if (v.paused) void v.play().catch(() => {});
      if (now - last > 250) {
        last = now;
        setGap(Math.round((v.currentTime - target) * 1000));
        setHeardNow(heard);
      }
    };
    frame = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(frame);
  }, []);

  // Controls show while the pointer moves.
  useEffect(() => {
    let t: ReturnType<typeof setTimeout> | undefined;
    const wake = () => {
      setIdle(false);
      clearTimeout(t);
      t = setTimeout(() => setIdle(true), 2500);
    };
    wake();
    window.addEventListener("pointermove", wake);
    window.addEventListener("keydown", wake);
    return () => {
      clearTimeout(t);
      window.removeEventListener("pointermove", wake);
      window.removeEventListener("keydown", wake);
    };
  }, []);

  const position = playing ? heardNow : (w?.paused_at ?? 0);
  const duration = w?.duration_s ?? 0;
  const toggle = () => void act(w?.playing ? "watch.pause" : "watch.play", {});
  const seek = (s: number) => void act("watch.seek", { s: Math.max(0, Math.min(duration || s, s)) });
  const delay = (ms: number) => void act("watch.picture_delay", { ms: Math.max(-500, Math.min(2000, ms)), target: SCREEN });
  const fullscreen = () => {
    if (document.fullscreenElement) void document.exitFullscreen();
    else void document.documentElement.requestFullscreen().catch(() => {});
  };

  useEffect(() => {
    const keys = (e: KeyboardEvent) => {
      if (!live.current) return;
      if (e.key === " ") {
        e.preventDefault();
        toggle();
      } else if (e.key === "ArrowLeft") seek(position - 10);
      else if (e.key === "ArrowRight") seek(position + 10);
      else if (e.key === "f" || e.key === "F") fullscreen();
      else if (e.key === "[") delay(delayMs - 10);
      else if (e.key === "]") delay(delayMs + 10);
    };
    window.addEventListener("keydown", keys);
    return () => window.removeEventListener("keydown", keys);
  });

  if (connection !== "open" && !state) {
    return (
      <main className="g-player g-player-empty" data-testid="player">
        <p>Connecting to HuygenSync…</p>
      </main>
    );
  }
  if (!w?.open) {
    return (
      <main className="g-player g-player-empty" data-testid="player">
        <p>Nothing to watch yet. Choose a video on HuygenSync's Watch page; it plays here.</p>
      </main>
    );
  }
  if (!onScreen) {
    return (
      <main className="g-player g-player-empty" data-testid="player">
        <p>{`${w.title ?? "The video"} is playing on ${w.tv?.name ?? "a TV"}.`}</p>
      </main>
    );
  }
  return (
    <main className="g-player" data-idle={idle || undefined} data-testid="player" onDoubleClick={fullscreen}>
      <video
        ref={video}
        className="g-player-video"
        src={w.media_url}
        muted
        playsInline
        preload="auto"
        disablePictureInPicture
        data-testid="player-video"
        onClick={toggle}
      />
      <div className="g-player-bar">
        <span className="g-player-title">{w.title}</span>
        <div className="g-player-row">
          <button type="button" className="g-player-btn" onClick={toggle} aria-label={w.playing ? "Pause" : "Play"} data-testid="player-toggle">
            <svg viewBox="0 0 24 24" aria-hidden="true">
              <path d={w.playing ? "M7 5h3v14H7zM14 5h3v14h-3z" : "M8 5l11 7-11 7z"} />
            </svg>
          </button>
          <span className="g-player-time">{formatTime(position)}</span>
          <input
            type="range"
            className="g-player-scrub"
            min={0}
            max={Math.max(1, duration)}
            step={1}
            value={Math.min(position, duration || position)}
            aria-label="Position"
            onChange={(e) => seek(Number(e.target.value))}
          />
          <span className="g-player-time">{formatTime(duration)}</span>
          <span className="g-player-delay" title="How late this screen shows its picture; [ and ] change it">
            <button type="button" onClick={() => delay(delayMs - 10)} aria-label="Picture earlier">−</button>
            <span>{`Picture ${delayMs > 0 ? "+" : ""}${delayMs} ms`}</span>
            <button type="button" onClick={() => delay(delayMs + 10)} aria-label="Picture later">+</button>
          </span>
          <span className="g-player-gap" data-testid="player-gap">{playing ? `${gap > 0 ? "+" : ""}${gap} ms` : ""}</span>
          <button type="button" className="g-player-btn" onClick={fullscreen} aria-label="Full screen (F)">
            <svg viewBox="0 0 24 24" aria-hidden="true">
              <path d="M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5" />
            </svg>
          </button>
        </div>
      </div>
    </main>
  );
}
