// The manual's moving pictures: one small, looping drawing per idea, placed in the text with
// `:::figure NAME caption:::` (scripts/gen-manual.mjs). Each moves by CSS (manual.css, "Figures") or, when
// the motion is a little physics, by a frame loop; with reduced motion each holds its most telling frame.
// They are drawn with classes and attributes only (the page's CSP has no inline styles in markup).
import { useEffect, useRef, type ReactElement, type RefObject } from "react";

import { Gathering } from "../views/guests/Guests";
import type { FigureName } from "./figureNames";

function stillMotion(): boolean {
  return (
    window.matchMedia?.("(prefers-reduced-motion: reduce)").matches === true ||
    document.documentElement.dataset.motion === "reduced"
  );
}

/** A frame loop for a figure that is a little physics: `draw(t)` with t in seconds; one still frame when
 * motion is reduced, and nothing while the figure is off screen. */
function useFrames(draw: (t: number) => void, still: number) {
  const host = useRef<SVGSVGElement>(null);
  const drawRef = useRef(draw);
  useEffect(() => {
    drawRef.current = draw;
  });
  useEffect(() => {
    if (stillMotion() || host.current?.closest("[data-still]")) {
      drawRef.current(still);
      return;
    }
    let frame = 0;
    let shown = true;
    const start = performance.now();
    const tick = (now: number) => {
      if (shown) drawRef.current((now - start) / 1000);
      frame = requestAnimationFrame(tick);
    };
    const seen = new IntersectionObserver(([e]) => (shown = e?.isIntersecting ?? true));
    if (host.current) seen.observe(host.current);
    frame = requestAnimationFrame(tick);
    return () => {
      cancelAnimationFrame(frame);
      seen.disconnect();
    };
  }, [still]);
  return host;
}

/** Huygens' two clocks: two pendulums on one beam, out of step, settling into mirrored step as his did.
 * With `coupled` false they keep their own rates and wander apart, as clocks on separate walls would. */
export function Pendulums({ coupled = true, label }: { coupled?: boolean; label?: string }) {
  const a = useRef<SVGGElement>(null);
  const b = useRef<SVGGElement>(null);
  const beam = useRef<SVGRectElement>(null);
  const host = useFrames((t) => {
    const w = (2 * Math.PI) / 1.9;
    // On one beam the clocks settle as Huygens saw his: mirror images, half a swing apart (the cycle
    // starts over every 14 s). On separate walls each keeps its own slightly different rate.
    const cycle = t % 14;
    const lag = coupled ? Math.PI - (Math.PI - 0.5) * Math.exp(-cycle / 2.6) : 0.5 + 0.35 * t;
    const rate = coupled ? 1 : 1.035;
    const pa = Math.sin(w * t);
    const pb = Math.sin(w * rate * t + lag);
    a.current?.setAttribute("transform", `rotate(${16 * pa} 60 14)`);
    b.current?.setAttribute("transform", `rotate(${16 * pb} 140 14)`);
    // The beam trembles with the sum of their pulls, which cancel once they mirror each other: the
    // coupling made visible, and why it stops.
    const nudge = coupled ? 1.2 * (pa + pb) : 0;
    beam.current?.setAttribute("transform", `translate(${nudge} 0)`);
  }, 30);
  return (
    <svg ref={host} className="m-fig m-fig-pendulums" viewBox="0 0 200 120" role="img" aria-label={label ?? "Two pendulums on one beam, swinging into step"}>
      <rect ref={beam} className="m-fig-beam" x="20" y="8" width="160" height="6" rx="3" />
      {[
        [a, 60],
        [b, 140],
      ].map(([ref, x]) => (
        <g key={x as number} ref={ref as RefObject<SVGGElement>}>
          <line className="m-fig-rod" x1={x as number} y1="14" x2={x as number} y2="88" />
          <circle className="m-fig-bob" cx={x as number} cy="96" r="10" />
        </g>
      ))}
    </svg>
  );
}

/** Three speakers' sound as waves on one time line: the late one slides back into line with the others. */
function Drift() {
  return (
    <svg className="m-fig m-fig-drift" viewBox="0 0 320 140" role="img" aria-label="Three waves, one late, sliding into line">
      <line className="m-fig-now" x1="160" y1="8" x2="160" y2="132" />
      <text className="m-fig-label" x="164" y="16">now</text>
      {[0, 1, 2].map((i) => (
        <g key={i} className={`m-fig-wave m-fig-wave-${i}`} transform={`translate(0 ${34 + i * 38})`}>
          <path d="M-40 0 q10 -14 20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0 t20 0" />
          <circle className="m-fig-mark" cx="160" cy="0" r="4" />
        </g>
      ))}
    </svg>
  );
}

/** Clocks that run a few parts per million apart, nudged back into step by the shared time line. */
function Clocks() {
  const hands = [useRef<SVGLineElement>(null), useRef<SVGLineElement>(null), useRef<SVGLineElement>(null)];
  const pulse = useRef<SVGCircleElement>(null);
  const rates = [1, 1.06, 0.95];
  const host = useFrames((t) => {
    const cycle = t % 8; // each 8 s the time line checks and nudges
    const settle = Math.exp(-cycle / 1.2);
    rates.forEach((r, i) => {
      const drift = (r - 1) * 60 * (cycle > 4 ? 4 : cycle) * settle;
      const angle = (t * 90 + drift) % 360;
      hands[i]!.current?.setAttribute("transform", `rotate(${angle} ${70 + i * 90} 60)`);
    });
    const p = cycle < 0.8 ? cycle / 0.8 : 1;
    pulse.current?.setAttribute("r", `${8 + p * 150}`);
    pulse.current?.setAttribute("opacity", `${(1 - p) * 0.5}`);
  }, 2);
  return (
    <svg ref={host} className="m-fig m-fig-clocks" viewBox="0 0 320 120" role="img" aria-label="Three speaker clocks drifting a little and pulled back into step">
      <circle ref={pulse} className="m-fig-pulse" cx="160" cy="60" r="8" />
      {[0, 1, 2].map((i) => (
        <g key={i}>
          <circle className="m-fig-dial" cx={70 + i * 90} cy="60" r="30" />
          <line ref={hands[i]} className="m-fig-hand" x1={70 + i * 90} y1="60" x2={70 + i * 90} y2="36" />
          <circle className="m-fig-hub" cx={70 + i * 90} cy="60" r="3" />
        </g>
      ))}
    </svg>
  );
}

/** Picture and sound: the flash is held back until the click arrives, and both meet at "now". */
function Lipsync() {
  return (
    <svg className="m-fig m-fig-lip" viewBox="0 0 320 130" role="img" aria-label="A picture held back so it meets its sound">
      <text className="m-fig-label" x="12" y="40">picture</text>
      <text className="m-fig-label" x="12" y="92">sound</text>
      <line className="m-fig-lane" x1="70" y1="36" x2="300" y2="36" />
      <line className="m-fig-lane" x1="70" y1="88" x2="300" y2="88" />
      <line className="m-fig-now" x1="240" y1="18" x2="240" y2="112" />
      <rect className="m-fig-flash" x="-9" y="27" width="18" height="18" rx="4" />
      <g className="m-fig-click">
        <circle cx="0" cy="88" r="7" />
      </g>
      <circle className="m-fig-meet" cx="240" cy="62" r="10" />
    </svg>
  );
}

/** A sweep from the microphone: rings go out, each speaker answers, the echoes come back. */
function Room() {
  const spk = [
    [60, 40],
    [260, 40],
    [160, 128],
  ];
  return (
    <svg className="m-fig m-fig-room" viewBox="0 0 320 150" role="img" aria-label="A microphone listening as each speaker plays a sweep">
      <rect className="m-fig-walls" x="8" y="8" width="304" height="134" rx="14" />
      {spk.map(([x, y], i) => (
        <g key={i}>
          <circle className={`m-fig-ring m-fig-ring-${i}`} cx={x} cy={y} r="10" />
          <rect className="m-fig-spk" x={x! - 9} y={y! - 12} width="18" height="24" rx="5" />
        </g>
      ))}
      <g className="m-fig-mic">
        <rect x="153" y="58" width="14" height="22" rx="7" />
        <line x1="160" y1="80" x2="160" y2="92" />
      </g>
    </svg>
  );
}

/** The equaliser: ten bands lifting and settling into a shape. */
function Eq() {
  return (
    <svg className="m-fig m-fig-eq" viewBox="0 0 320 120" role="img" aria-label="Ten equaliser bands moving into a curve">
      <line className="m-fig-lane" x1="10" y1="60" x2="310" y2="60" />
      {Array.from({ length: 10 }, (_, i) => (
        <rect key={i} className={`m-fig-band m-fig-band-${i}`} x={22 + i * 29} y="20" width="14" height="80" rx="7" />
      ))}
    </svg>
  );
}

/** Two zones: two rooms, each with its own beat. */
function Zones() {
  return (
    <svg className="m-fig m-fig-zones" viewBox="0 0 320 130" role="img" aria-label="Two rooms, each playing its own music">
      {[0, 1].map((z) => (
        <g key={z} transform={`translate(${12 + z * 158} 12)`}>
          <rect className="m-fig-walls" width="138" height="106" rx="14" />
          {[0, 1].map((s) => (
            <g key={s} className={`m-fig-beat m-fig-beat-${z}`}>
              <rect className="m-fig-spk" x={26 + s * 66} y="40" width="20" height="28" rx="6" />
              <circle className="m-fig-ring" cx={36 + s * 66} cy="54" r="18" />
            </g>
          ))}
        </g>
      ))}
    </svg>
  );
}

/** Bluetooth: packets cross the air; a richer codec sends bigger ones, so fewer fit. */
function Codecs() {
  return (
    <svg className="m-fig m-fig-codecs" viewBox="0 0 320 120" role="img" aria-label="Packets of sound crossing the radio to two speakers">
      <rect className="m-fig-spk m-fig-pc" x="12" y="40" width="44" height="32" rx="6" />
      <rect className="m-fig-spk" x="276" y="18" width="26" height="34" rx="7" />
      <rect className="m-fig-spk" x="276" y="70" width="26" height="34" rx="7" />
      {[0, 1, 2, 3].map((i) => (
        <rect key={`a${i}`} className={`m-fig-pkt m-fig-pkt-a m-fig-pkt-${i}`} x="64" y="30" width="10" height="8" rx="2" />
      ))}
      {[0, 1].map((i) => (
        <rect key={`b${i}`} className={`m-fig-pkt m-fig-pkt-b m-fig-pkt-${i * 2}`} x="64" y="82" width="24" height="10" rx="3" />
      ))}
    </svg>
  );
}

/** Taking the outputs over and giving them back: they move from the desktop into HuygenSync and home. */
function Takeover() {
  return (
    <svg className="m-fig m-fig-take" viewBox="0 0 320 130" role="img" aria-label="Outputs moving from the desktop to HuygenSync and back">
      <rect className="m-fig-walls" x="10" y="16" width="120" height="98" rx="14" />
      <rect className="m-fig-walls m-fig-hs" x="190" y="16" width="120" height="98" rx="14" />
      <text className="m-fig-label" x="22" y="34">desktop</text>
      <text className="m-fig-label" x="202" y="34">HuygenSync</text>
      {[0, 1, 2].map((i) => (
        <rect key={i} className={`m-fig-out m-fig-out-${i}`} x={30 + i * 30} y="60" width="20" height="30" rx="6" />
      ))}
    </svg>
  );
}

/** The halo: beads, one per speaker, closing on the centre of the arc. */
function Halo() {
  return (
    <svg className="m-fig m-fig-halo" viewBox="0 0 320 140" role="img" aria-label="Beads for each speaker closing on the centre">
      <path className="m-fig-arc" d="M40 120 A120 120 0 0 1 280 120" />
      <path className="m-fig-arc m-fig-arc-ok" d="M136 2.4 A120 120 0 0 1 184 2.4" />
      {[0, 1, 2].map((i) => (
        <g key={i} className={`m-fig-bead-turn m-fig-bead-${i}`}>
          <circle className="m-fig-bead" cx="160" cy="0" r="7" />
        </g>
      ))}
      <text className="m-fig-figure" x="160" y="104">0.4 ms</text>
    </svg>
  );
}

/** Watch: the TV's picture and the speakers' sound arrive together: a flash on the screen and a ring from
 * every speaker, on the same beat. */
function WatchFig() {
  return (
    <svg className="m-fig m-fig-watch" viewBox="0 0 320 150" role="img" aria-label="A TV and three speakers, picture and sound on the same beat">
      <rect className="m-fig-tv" x="95" y="14" width="130" height="78" rx="8" />
      <rect className="m-fig-tvframe" x="103" y="22" width="114" height="62" rx="4" />
      <path className="m-fig-tvfoot" d="M145 92v10h30V92" />
      {[
        [40, 112],
        [160, 128],
        [280, 112],
      ].map(([x, y], i) => (
        <g key={i}>
          <circle className="m-fig-ring m-fig-watchring" cx={x} cy={y} r="10" />
          <rect className="m-fig-spk" x={x! - 10} y={y! - 14} width="20" height="28" rx="6" />
        </g>
      ))}
    </svg>
  );
}

const FIGURES: Record<FigureName, () => ReactElement> = {
  pendulums: () => <Pendulums />,
  apart: () => <Pendulums coupled={false} label="Two pendulums on separate walls, drifting apart" />,
  drift: Drift,
  clocks: Clocks,
  lipsync: Lipsync,
  room: Room,
  eq: Eq,
  zones: Zones,
  codecs: Codecs,
  takeover: Takeover,
  halo: Halo,
  guests: () => <Gathering />,
  watch: WatchFig,
};

export function Figure({ name }: { name: string }) {
  const Draw = (FIGURES as Record<string, (() => ReactElement) | undefined>)[name];
  return Draw ? <Draw /> : null;
}
