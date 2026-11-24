// A number with − and + on either side, for values that want precision more than speed (a trim in
// milliseconds, a target delay). Arrow keys step by `step`, with Shift by ten steps and with Alt by a tenth;
// a held button repeats, faster after half a second. The figure can also be typed. It only reports values:
// the caller decides how to send them (useLiveValue keeps the page free while they go).
import { useEffect, useId, useRef, useState } from "react";

const MAX_HOLD_MS = 8000;

function clamp(v: number, min: number, max: number): number {
  return Math.min(max, Math.max(min, v));
}

function roundTo(v: number, step: number): number {
  const digits = Math.max(0, Math.ceil(-Math.log10(step)));
  return Number(v.toFixed(digits));
}

export function Stepper({
  label,
  value,
  min,
  max,
  step = 1,
  unit,
  format,
  onChange,
  onHoldEnd,
  pending,
  ...rest
}: {
  label: string;
  value: number;
  min: number;
  max: number;
  step?: number;
  unit?: string;
  format?: (v: number) => string;
  onChange: (v: number) => void;
  /** After a held button lets go, with the value from before the hold and the value it ended at. */
  onHoldEnd?: (from: number, to: number) => void;
  pending?: boolean;
  "data-testid"?: string;
}) {
  const id = useId();
  const [typing, setTyping] = useState<string | null>(null);
  const live = useRef({ value, onChange, onHoldEnd });
  useEffect(() => {
    live.current = { value, onChange, onHoldEnd };
  });
  const repeat = useRef<ReturnType<typeof setTimeout> | null>(null);
  const started = useRef<{ from: number; at: number } | null>(null);
  // A hold ends when the button is let go, when the pointer or the window goes elsewhere, or after
  // MAX_HOLD_MS, so a lost "let go" never runs a value to its limit.
  const stop = () => {
    if (repeat.current) clearTimeout(repeat.current);
    repeat.current = null;
    const s = started.current;
    started.current = null;
    if (s && live.current.value !== s.from) live.current.onHoldEnd?.(s.from, live.current.value);
  };
  useEffect(() => {
    window.addEventListener("blur", stop);
    return () => {
      window.removeEventListener("blur", stop);
      stop();
    };
  }, []);
  const by = (d: number) => {
    const { value: v, onChange: send } = live.current;
    send(clamp(roundTo(v + d, Math.min(step, Math.abs(d))), min, max));
  };
  const hold = (d: number) => {
    started.current = { from: live.current.value, at: Date.now() };
    by(d);
    let wait = 450;
    const again = () => {
      if (started.current && Date.now() - started.current.at > MAX_HOLD_MS) {
        stop();
        return;
      }
      by(d);
      wait = Math.max(40, wait * 0.8);
      repeat.current = setTimeout(again, wait);
    };
    repeat.current = setTimeout(again, wait);
  };
  const shown = typing ?? (format ? format(value) : String(value));
  const button = (d: number, name: string, path: string) => (
    <button
      type="button"
      aria-label={`${name} by ${step}${unit ? ` ${unit}` : ""}`}
      tabIndex={-1}
      onPointerDown={(e) => {
        e.preventDefault();
        e.currentTarget.setPointerCapture(e.pointerId);
        hold(d);
      }}
      onPointerUp={stop}
      onPointerLeave={stop}
      onPointerCancel={stop}
    >
      <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" aria-hidden="true">
        <path d={path} />
      </svg>
    </button>
  );
  return (
    <div className={`g-stepper${pending ? " g-pending" : ""}`} data-testid={rest["data-testid"]}>
      <label className="g-sr" htmlFor={id}>
        {label}
      </label>
      {button(-step, "Less", "M5 12h14")}
      <input
        id={id}
        className="g-stepper-value"
        inputMode="decimal"
        role="spinbutton"
        aria-valuenow={value}
        aria-valuemin={min}
        aria-valuemax={max}
        value={shown}
        onFocus={(e) => e.currentTarget.select()}
        onChange={(e) => setTyping(e.target.value)}
        onBlur={() => {
          if (typing !== null) {
            const v = Number(typing.replace(/[^0-9.+\-−]/g, "").replace("−", "-"));
            if (Number.isFinite(v)) onChange(clamp(roundTo(v, step / 10), min, max));
          }
          setTyping(null);
        }}
        onKeyDown={(e) => {
          if (e.key === "Enter") e.currentTarget.blur();
          if (e.key !== "ArrowUp" && e.key !== "ArrowDown") return;
          e.preventDefault();
          const d = (e.shiftKey ? step * 10 : e.altKey ? step / 10 : step) * (e.key === "ArrowUp" ? 1 : -1);
          setTyping(null);
          by(d);
        }}
      />
      {unit && <span className="g-stepper-unit">{unit}</span>}
      {button(step, "More", "M12 5v14M5 12h14")}
    </div>
  );
}
