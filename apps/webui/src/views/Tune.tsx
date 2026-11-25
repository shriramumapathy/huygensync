// Tune by ear: a latency map. Every speaker in the zone has a lane on one time axis; its marker is its
// trim against the reference speaker (the star), so a marker on the centre line plays with the reference.
// Drag a marker, or focus a lane and use the arrow keys (Shift: 10 ms, Alt: 0.1 ms), until its click and
// the reference's land as one. The view zooms from ±2 ms to ±2 s (Ctrl or ⌘ with the wheel, + and −, 0 to
// fit) and the strip under it shows the whole ±2 s, before alignment too. Changes show at once and go to
// the daemon in the background (api/actions.ts); a speaker settling after a change shimmers on its lane.
//
// The direction is the trim's: a larger trim feeds a speaker sooner, so it sounds earlier, to the right.
import {
  useCallback,
  useEffect,
  useRef,
  useState,
  type KeyboardEvent as ReactKeyboardEvent,
  type PointerEvent as ReactPointerEvent,
} from "react";

import { useLiveValue } from "../api/actions";
import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { RollingNumber } from "../ui/Motion";
import { Stepper } from "../ui/Stepper";
import { seriesVar } from "../ui/themes";
import {
  MAX_LAG_MS,
  MAX_TRIM_MS,
  clampCenter,
  fitSpan,
  formatMs,
  msPerPx,
  ticks,
  xOf,
  zoom,
  type Tick,
} from "./tune/scale";

const NUDGES = [-10, -1, -0.1, 0.1, 1, 10];
const STAR = "M12 2.8l2.8 5.7 6.3.9-4.6 4.4 1.1 6.3L12 17.1l-5.6 3 1.1-6.3-4.6-4.4 6.3-.9z";

function clampTrim(v: number): number {
  return Math.max(-MAX_TRIM_MS, Math.min(MAX_TRIM_MS, Math.round(v * 10) / 10));
}

type Setter = (v: number) => void;

interface LaneProps {
  id: string;
  index: number;
  name: string;
  detail: string;
  daemonTrim: number;
  lag: number;
  refTrim: number;
  refLag: number;
  isRef: boolean;
  selected: boolean;
  settling: boolean;
  center: number;
  span: number;
  raw: boolean;
  marks: Tick[];
  /** Reports this lane's shown trim and its setter, so the panel beside the map moves the same value. */
  onLive: (id: string, v: number, set: Setter) => void;
  onSelect: () => void;
  onReference: () => void;
}

function Lane(p: LaneProps) {
  const { call, say } = useHuysync();
  const trim = useLiveValue(
    `trim:${p.id}`,
    p.daemonTrim,
    (v: number) => call("output.set_trim", { id: p.id, trim_ms: v }),
    (e) => say(e instanceof Error ? e.message : String(e), "error"),
  );
  const { onLive, id } = p;
  useEffect(() => onLive(id, trim.shown, trim.set), [onLive, id, trim.shown, trim.set]);
  const drag = useRef<{ x: number; trim: number; perPx: number } | null>(null);
  const offset = trim.shown - p.refTrim;
  // Before alignment a slower speaker is heard later: its extra lag pulls it to the left.
  const shown = p.raw ? offset - (p.lag - p.refLag) : offset;
  const x = xOf(shown, p.center, p.span);
  const zero = xOf(0, p.center, p.span);
  const lo = Math.max(0, Math.min(zero, x));
  const hi = Math.min(100, Math.max(zero, x));
  const down = (e: ReactPointerEvent<HTMLDivElement>) => {
    p.onSelect();
    if (p.raw) return; // before alignment is shown, not moved
    drag.current = { x: e.clientX, trim: trim.shown, perPx: msPerPx(p.span, e.currentTarget.clientWidth) };
    e.currentTarget.setPointerCapture(e.pointerId);
  };
  const move = (e: ReactPointerEvent<HTMLDivElement>) => {
    const d = drag.current;
    if (d) trim.set(clampTrim(d.trim + (e.clientX - d.x) * d.perPx));
  };
  const up = () => {
    drag.current = null;
  };
  return (
    <div className={`g-lane${p.selected ? " g-on" : ""}`} data-testid={`tune-${p.id}`}>
      <div className="g-lane-name">
        <button
          type="button"
          className={`g-lane-ref${p.isRef ? " g-on" : ""}`}
          aria-pressed={p.isRef}
          aria-label={p.isRef ? `${p.name} is the reference` : `Make ${p.name} the reference`}
          title={p.isRef ? "Reference" : "Make this the reference"}
          data-testid={`tune-ref-${p.id}`}
          onClick={p.onReference}
        >
          <svg width="16" height="16" viewBox="0 0 24 24" aria-hidden="true">
            <path d={STAR} />
          </svg>
        </button>
        <button type="button" className="g-lane-pick" title={p.name} data-testid={`tune-adjust-${p.id}`} onClick={p.onSelect}>
          <i style={{ background: seriesVar(p.index) }} aria-hidden="true" />
          <span className="g-lane-text">
            <b>{p.name}</b>
            <small>{p.detail}</small>
          </span>
        </button>
      </div>
      <div
        className={`g-lane-track${p.settling || trim.pending ? " g-relock" : ""}${p.raw ? " g-still" : ""}`}
        role="slider"
        tabIndex={0}
        aria-label={`Trim of ${p.name} against the reference`}
        aria-valuemin={-MAX_TRIM_MS}
        aria-valuemax={MAX_TRIM_MS}
        aria-valuenow={trim.shown}
        aria-valuetext={formatMs(offset)}
        data-testid={`trim-${p.id}`}
        onPointerDown={down}
        onPointerMove={move}
        onPointerUp={up}
        onPointerCancel={up}
        onFocus={p.onSelect}
        onKeyDown={(e) => {
          if (e.key !== "ArrowLeft" && e.key !== "ArrowRight") return;
          e.preventDefault();
          const d = (e.shiftKey ? 10 : e.altKey ? 0.1 : 1) * (e.key === "ArrowRight" ? 1 : -1);
          trim.set(clampTrim(trim.shown + d));
        }}
      >
        {p.marks.map((t) => (
          <span key={t.ms} className={`g-gridline${t.major ? " g-major" : ""}`} style={{ left: `${t.x}%` }} aria-hidden="true" />
        ))}
        <span className="g-lane-zero" style={{ left: `${zero}%` }} aria-hidden="true" />
        {!p.isRef && <span className="g-lane-gap" style={{ left: `${lo}%`, width: `${hi - lo}%` }} aria-hidden="true" />}
        {x < -1 ? (
          <span className="g-lane-edge g-lane-edge-l">{`‹ ${formatMs(shown)}`}</span>
        ) : x > 101 ? (
          <span className="g-lane-edge g-lane-edge-r">{`${formatMs(shown)} ›`}</span>
        ) : (
          <span className={`g-lane-mark${x > 78 ? " g-flip" : ""}`} style={{ left: `${x}%`, background: seriesVar(p.index) }}>
            <b>{p.isRef ? "ref" : formatMs(shown)}</b>
          </span>
        )}
      </div>
    </div>
  );
}

const SOURCES: Record<string, string> = {
  measured: "measured",
  reported: "reported",
  assumed: "assumed",
  manual: "set by hand",
};

export function Tune() {
  const { state, telemetry, act, call, say } = useHuysync();
  const ids = state?.group.members ?? [];
  const [refPick, setRef] = useState<string | null>(null);
  const [pick, setPick] = useState<string | null>(null);
  const [span, setSpan] = useState(20);
  const [center, setCenter] = useState(0);
  const [raw, setRaw] = useState(false);
  const [live, setLive] = useState<Record<string, { v: number; set: Setter }>>({});
  const onLive = useCallback(
    (id: string, v: number, set: Setter) =>
      setLive((m) => (m[id]?.v === v && m[id]?.set === set ? m : { ...m, [id]: { v, set } })),
    [],
  );
  const map = useRef<HTMLDivElement>(null);
  const reference = refPick && ids.includes(refPick) ? refPick : (ids[0] ?? null);
  const selected = pick && ids.includes(pick) ? pick : (ids.find((id) => id !== reference) ?? reference);
  const lag = useLiveValue(
    `lag:${selected ?? ""}`,
    selected ? (state?.outputs[selected]?.latency_ms ?? 0) : 0,
    (v: number) => (selected ? call("output.set_latency", { id: selected, latency_ms: v }) : Promise.resolve()),
    (e) => say(e instanceof Error ? e.message : String(e), "error"),
  );
  // Ctrl or ⌘ with the wheel zooms the map instead of the page; the plain wheel still scrolls.
  const hasMap = !!state && ids.length >= 2;
  useEffect(() => {
    const el = map.current;
    if (!el) return;
    const wheel = (e: WheelEvent) => {
      if (!(e.ctrlKey || e.metaKey)) return;
      e.preventDefault();
      setSpan((s) => zoom(s, e.deltaY < 0));
    };
    el.addEventListener("wheel", wheel, { passive: false });
    return () => el.removeEventListener("wheel", wheel);
  }, [hasMap]);
  if (!state) return null;
  if (ids.length < 2)
    return (
      <section className="g-card g-pad" aria-label="Tune">
        <p className="g-c-tertiary">Tuning by ear needs two speakers in this zone: one to listen to, one to move.</p>
      </section>
    );

  const clicking = state.source.kind === "click";
  const name = (id: string | null) => (id ? outputName(id, state.outputs[id]) : "–");
  const trimOf = (id: string) => live[id]?.v ?? state.outputs[id]?.trim_ms ?? 0;
  const lagOf = (id: string) => state.outputs[id]?.latency_ms ?? 0;
  const refTrim = reference ? trimOf(reference) : 0;
  const refLag = reference ? lagOf(reference) : 0;
  const offsetOf = (id: string, before: boolean) => {
    const off = trimOf(id) - refTrim;
    return before ? off - (lagOf(id) - refLag) : off;
  };
  const settling = (id: string) => {
    const d = telemetry?.devices.find((x) => x.id === id);
    return !!d && d.state !== "locked";
  };
  const fit = (before: boolean) => {
    setSpan(fitSpan(ids.map((id) => offsetOf(id, before))));
    setCenter(0);
  };
  const visible = clampCenter(center, span);
  const marks = ticks(visible, span);
  const whole = (v: number) => ((v + MAX_LAG_MS) / (2 * MAX_LAG_MS)) * 100;
  const selTrim = selected ? trimOf(selected) : 0;
  const selOffset = selTrim - refTrim;
  const setSel = (v: number) => {
    if (selected) live[selected]?.set(clampTrim(v));
  };
  const keys = (e: ReactKeyboardEvent) => {
    if (e.key === "+" || e.key === "=") setSpan((s) => zoom(s, true));
    else if (e.key === "-" || e.key === "_") setSpan((s) => zoom(s, false));
    else if (e.key === "0") fit(raw);
    else return;
    e.preventDefault();
  };

  return (
    <div className="g-tune2">
      <section className="g-card g-pad g-tune-bar" aria-label="Clicks">
        <button
          type="button"
          className={`g-btn g-btn-md ${clicking ? "g-btn-primary" : "g-btn-secondary"}`}
          aria-pressed={clicking}
          data-testid="tune-clicks"
          onClick={() =>
            void (clicking
              ? act("source.stop", {}, "clicks stopped")
              : act("source.select", { kind: "click" }, "clicks playing"))
          }
        >
          {clicking ? "Stop the clicks" : "Play test clicks"}
        </button>
        <span className={`g-click-dot${clicking ? " g-on" : ""}`} aria-hidden="true" />
        <span className="g-c-secondary g-tune-hint">
          Every speaker plays the same click. Move a speaker until its click and the reference’s land as one.
        </span>
      </section>

      <section className="g-card g-pad g-tune-map" aria-label="Latency map">
        <div className="g-tune-head">
          <h2 className="g-h g-h3">Latency map</h2>
          <span className="g-c-tertiary g-s-sm">{`against ${name(reference)}`}</span>
          <span className="g-grow" />
          <div className="g-zoom" role="group" aria-label="Zoom">
            <button type="button" className="g-zoom-btn" aria-label="Zoom out" data-testid="tune-zoom-out" onClick={() => setSpan((s) => zoom(s, false))}>
              −
            </button>
            <span className="g-num g-zoom-label" data-testid="tune-span">{`±${span >= 1000 ? `${span / 1000} s` : `${span} ms`}`}</span>
            <button type="button" className="g-zoom-btn" aria-label="Zoom in" data-testid="tune-zoom-in" onClick={() => setSpan((s) => zoom(s, true))}>
              +
            </button>
            <button type="button" className="g-zoom-btn g-zoom-fit" onClick={() => fit(raw)}>
              Fit
            </button>
          </div>
          <button
            type="button"
            className="g-chip"
            aria-pressed={raw}
            data-testid="tune-raw"
            onClick={() => {
              setRaw(!raw);
              fit(!raw);
            }}
          >
            Before alignment
          </button>
        </div>
        <div className="g-lmap" ref={map} onKeyDown={keys}>
          <div className="g-lane g-lane-axis" aria-hidden="true">
            <div className="g-lane-name g-label">{raw ? "Before alignment" : "Speaker"}</div>
            <div className="g-lane-track">
              {marks
                .filter((t) => t.x > 4 && t.x < 96)
                .map((t) => (
                  <span key={t.ms} className={`g-tick${t.major ? " g-major" : ""}`} style={{ left: `${t.x}%` }}>
                    {t.label}
                  </span>
                ))}
            </div>
          </div>
          {ids.map((id, i) => {
            const o = state.outputs[id];
            if (!o) return null;
            return (
              <Lane
                key={id}
                id={id}
                index={i}
                name={name(id)}
                detail={`lag ${formatMs(o.latency_ms, false)}, ${SOURCES[o.latency_source] ?? o.latency_source}`}
                daemonTrim={o.trim_ms}
                lag={o.latency_ms}
                refTrim={refTrim}
                refLag={refLag}
                isRef={id === reference}
                selected={id === selected}
                settling={settling(id)}
                center={visible}
                span={span}
                raw={raw}
                marks={marks}
                onLive={onLive}
                onSelect={() => setPick(id)}
                onReference={() => {
                  setRef(id);
                  say(`${name(id)} is now the reference`, "info");
                }}
              />
            );
          })}
        </div>
        <div className="g-lmap-foot">
          <span className="g-c-tertiary g-s-sm">← later</span>
          <div
            className="g-minimap"
            title="The whole −2 s to +2 s, before alignment; click to move the view"
            onClick={(e) => {
              const r = e.currentTarget.getBoundingClientRect();
              setCenter(clampCenter(((e.clientX - r.left) / r.width) * 2 * MAX_LAG_MS - MAX_LAG_MS, span));
            }}
          >
            {ids.map((id, i) => (
              <i key={id} style={{ left: `${whole(offsetOf(id, true))}%`, background: seriesVar(i) }} />
            ))}
            <span className="g-minimap-win" style={{ left: `${whole(visible - span)}%`, width: `${whole(visible + span) - whole(visible - span)}%` }} />
          </div>
          <span className="g-c-tertiary g-s-sm">earlier →</span>
        </div>
      </section>

      {selected && (
        <aside className="g-card g-pad g-tune-side" aria-label="Selected speaker">
          <span className="g-label">{selected === reference ? "Reference" : "Moving"}</span>
          <h3 className="g-h g-h3">{name(selected)}</h3>
          <div className="g-tune-big g-num" data-testid="tune-offset">
            <RollingNumber text={formatMs(selOffset)} />
          </div>
          <p className="g-c-tertiary g-s-sm">
            {Math.abs(selOffset) < 0.05
              ? `Together with ${name(reference)}.`
              : `${selOffset > 0 ? "Earlier" : "Later"} than ${name(reference)}. A trim goes from −500 to +500 ms.`}
          </p>
          <div className="g-tune-nudge">
            {NUDGES.map((d) => (
              <button key={d} type="button" className="g-btn g-btn-secondary g-btn-sm g-num" aria-label={`${d > 0 ? "Earlier" : "Later"} by ${Math.abs(d)} ms`} onClick={() => setSel(selTrim + d)}>
                {`${d > 0 ? "+" : "−"}${Math.abs(d)}`}
              </button>
            ))}
          </div>
          <div className="g-tune-field">
            <span className="g-label">Trim</span>
            <Stepper label={`Trim of ${name(selected)}`} value={selTrim} min={-MAX_TRIM_MS} max={MAX_TRIM_MS} step={1} unit="ms" format={(v) => v.toFixed(1)} onChange={setSel}
              onHoldEnd={(from, to) =>
                say(`Trim of ${name(selected)}: ${formatMs(from)} to ${formatMs(to)}`, "info", () => setSel(from))
              }
            />
          </div>
          <div className="g-tune-field">
            <span className="g-label">Lag</span>
            <Stepper label={`Lag of ${name(selected)}`} value={lag.shown} min={0} max={MAX_LAG_MS} step={1} unit="ms" format={(v) => v.toFixed(0)} onChange={lag.set}
              onHoldEnd={(from, to) =>
                say(`Lag of ${name(selected)}: ${formatMs(from, false)} to ${formatMs(to, false)}`, "info", () => lag.set(from))
              }
              pending={lag.pending}
            />
            <span className="g-c-tertiary g-s-sm">For earphones, which no microphone can measure; other speakers measure theirs in Room.</span>
          </div>
          <div className="g-tune-keys g-c-tertiary g-s-sm">
            <span>
              <kbd>←</kbd> <kbd>→</kbd> 1 ms · <kbd>Shift</kbd> 10 · <kbd>Alt</kbd> 0.1
            </span>
            <span>
              <kbd>+</kbd> <kbd>−</kbd> zoom · <kbd>0</kbd> fit · <kbd>Ctrl</kbd> + wheel
            </span>
          </div>
        </aside>
      )}
    </div>
  );
}
