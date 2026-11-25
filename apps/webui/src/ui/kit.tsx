// The Glaze component kit: the few controls the screens use, drawn from the theme's CSS variables. Each is
// the native element it looks like (button, input, range), keyboard-reachable, with its state in ARIA, so
// it works with assistive technology and the browser tests find it by role.
import {
  createContext,
  useContext,
  useId,
  useRef,
  useState,
  type CSSProperties,
  type ReactNode,
} from "react";
import { actions } from "../api/actions";

type Variant = "success" | "warning" | "error" | "neutral" | "info";

function cx(...names: (string | false | null | undefined)[]): string {
  return names.filter(Boolean).join(" ");
}

const PAD = ["0", "6px", "10px", "14px", "18px", "22px", "28px"];

export function Card({
  padding = 5,
  className,
  children,
  style,
  ...rest
}: {
  padding?: number;
  className?: string;
  children?: ReactNode;
  style?: CSSProperties;
  "data-testid"?: string;
}) {
  return (
    <section
      className={cx("g-card", className)}
      style={{ padding: PAD[padding] ?? PAD[5], ...style }}
      data-testid={rest["data-testid"]}
    >
      {children}
    </section>
  );
}

export function Heading({
  level = 3,
  children,
}: {
  level?: number;
  maxLines?: number;
  children?: ReactNode;
}) {
  const Tag = `h${Math.min(6, Math.max(2, level))}` as unknown as "h2";
  return <Tag className={`g-h g-h${level}`}>{children}</Tag>;
}

export function Text({
  color,
  size,
  weight,
  children,
}: {
  color?: "primary" | "secondary" | "tertiary";
  size?: "sm" | "md" | "lg";
  weight?: "normal" | "semibold" | "bold";
  children?: ReactNode;
}) {
  return (
    <span
      className={cx(
        "g-text",
        color && `g-c-${color}`,
        size && `g-s-${size}`,
        weight && `g-w-${weight}`,
      )}
    >
      {children}
    </span>
  );
}

// A button never locks the page while its request runs: it shows a spinner and stays clickable, and a
// second click is queued behind the first (the latest wins). Only `singleFlight` actions, which must not
// run twice (forget, give back), lock until they finish.
export function Button({
  label,
  variant = "secondary",
  size = "md",
  clickAction,
  onClick,
  isDisabled,
  isLoading,
  singleFlight,
  tooltip,
  ...rest
}: {
  label: string;
  variant?: "primary" | "secondary" | "ghost" | "danger";
  size?: "sm" | "md";
  clickAction?: () => unknown;
  onClick?: () => void;
  isDisabled?: boolean;
  isLoading?: boolean;
  singleFlight?: boolean;
  tooltip?: string;
  "data-testid"?: string;
}) {
  const key = useId();
  const [busy, setBusy] = useState(false);
  const loading = isLoading || busy;
  return (
    <button
      type="button"
      className={cx(
        "g-btn",
        `g-btn-${variant}`,
        `g-btn-${size}`,
        loading && "g-busy",
      )}
      disabled={isDisabled || (singleFlight && loading)}
      aria-busy={loading || undefined}
      title={tooltip}
      data-testid={rest["data-testid"]}
      onClick={() => {
        if (onClick) onClick();
        if (!clickAction) return;
        setBusy(true);
        void actions
          .run(`button:${key}`, () => Promise.resolve().then(clickAction))
          .catch(() => undefined)
          .finally(() => setBusy(actions.busy(`button:${key}`)));
      }}
    >
      <span className="g-btn-label">{label}</span>
    </button>
  );
}

export function Badge({
  variant = "neutral",
  label,
}: {
  variant?: Variant;
  label: string;
}) {
  return <span className={cx("g-badge", `g-v-${variant}`)}>{label}</span>;
}

// A state dot: filled when well, a ring while settling, a cross on a fault, so it reads without colour.
export function StatusDot({
  variant = "neutral",
  label,
  isPulsing,
}: {
  variant?: Variant;
  label: string;
  isPulsing?: boolean;
}) {
  return (
    <span
      className={cx("g-dot", `g-v-${variant}`, isPulsing && "g-pulse")}
      role="img"
      aria-label={label}
    />
  );
}

const SegCtx = createContext<{
  value: string;
  onChange: (v: string) => void;
  size: string;
} | null>(null);

export function SegmentedControl({
  label,
  value,
  onChange,
  size = "md",
  hideLabel = false,
  children,
  ...rest
}: {
  label: string;
  value: string;
  onChange: (v: string) => void;
  size?: "sm" | "md";
  layout?: string;
  /** The label is for assistive technology only (the control sits where its meaning is plain). */
  hideLabel?: boolean;
  children?: ReactNode;
  "data-testid"?: string;
}) {
  return (
    <div className="g-seg-wrap">
      {!hideLabel && <span className="g-label">{label}</span>}
      <div
        className={cx("g-seg", `g-seg-${size}`)}
        role="radiogroup"
        aria-label={label}
        data-testid={rest["data-testid"]}
      >
        <SegCtx.Provider value={{ value, onChange, size }}>
          {children}
        </SegCtx.Provider>
      </div>
    </div>
  );
}

export function SegmentedControlItem({
  value,
  label,
  count,
}: {
  value: string;
  label: string;
  /** How many there are of it, shown small after the label. */
  count?: number;
}) {
  const seg = useContext(SegCtx);
  const on = seg?.value === value;
  return (
    <button
      type="button"
      role="radio"
      aria-checked={on}
      className={cx("g-seg-item", on && "g-on")}
      onClick={() => seg?.onChange(value)}
    >
      {label}
      {count !== undefined && <span className="g-seg-count">{count}</span>}
    </button>
  );
}

export function Switch({
  label,
  value,
  onChange,
  ...rest
}: {
  label: string;
  value: boolean;
  onChange: (v: boolean) => void;
  "data-testid"?: string;
}) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={value}
      className="g-switch"
      onClick={() => onChange(!value)}
      data-testid={rest["data-testid"]}
    >
      <span className="g-switch-label">{label}</span>
      <span className="g-switch-track" aria-hidden="true">
        <span className="g-switch-knob" />
      </span>
    </button>
  );
}

export function TextInput({
  label,
  value,
  onChange,
  placeholder,
}: {
  label: string;
  value: string;
  onChange: (v: string) => void;
  placeholder?: string;
  size?: string;
}) {
  const id = useId();
  return (
    <span className="g-field">
      <label className="g-label" htmlFor={id}>
        {label}
      </label>
      <input
        id={id}
        className="g-input"
        value={value}
        placeholder={placeholder}
        onChange={(e) => onChange(e.target.value)}
      />
    </span>
  );
}

export function ProgressBar({
  label,
  value,
  max = 100,
  hasValueLabel,
}: {
  label: string;
  value: number;
  max?: number;
  hasValueLabel?: boolean;
}) {
  const pct = Math.max(0, Math.min(100, (value / max) * 100));
  return (
    <div className="g-progress">
      <div className="g-row-between">
        <span className="g-label">{label}</span>
        {hasValueLabel && (
          <span className="g-num g-c-secondary">{`${Math.round(pct)} %`}</span>
        )}
      </div>
      <div
        className="g-track"
        role="progressbar"
        aria-label={label}
        aria-valuenow={Math.round(pct)}
        aria-valuemin={0}
        aria-valuemax={100}
      >
        <div className="g-fill" style={{ width: `${pct}%` }} />
      </div>
    </div>
  );
}

export function Banner({
  status = "info",
  title,
  description,
  isDismissable,
  onDismiss,
  ...rest
}: {
  status?: "info" | "success" | "warning" | "error";
  title: string;
  description?: string;
  isDismissable?: boolean;
  onDismiss?: () => void;
  "data-testid"?: string;
}) {
  const v =
    status === "success"
      ? "success"
      : status === "warning"
        ? "warning"
        : status === "error"
          ? "error"
          : "info";
  return (
    <div
      className={cx("g-banner", `g-v-${v}`)}
      role={status === "error" ? "alert" : "status"}
      data-testid={rest["data-testid"]}
    >
      <span className={cx("g-dot", `g-v-${v}`)} aria-hidden="true" />
      <div className="g-banner-body">
        <span className="g-banner-title">{title}</span>
        {description && <span className="g-c-secondary">{description}</span>}
      </div>
      {isDismissable && (
        <button
          type="button"
          className="g-icon-btn"
          aria-label="Dismiss"
          onClick={onDismiss}
        >
          ×
        </button>
      )}
    </div>
  );
}

// A range slider with its label and value; the value is a separate element so it never jitters the track.
// While it is dragged or focused, a bubble over the thumb shows the value; `detents` are soft stops the
// thumb snaps to when it comes within 2 % of the range of one (0 dB, the default, the middle).
export function Slider({
  label,
  value,
  min,
  max,
  step,
  isDisabled,
  formatValue,
  onChange,
  onChangeEnd,
  inline,
  detents,
  ...rest
}: {
  inline?: boolean;
  label: string;
  value: number;
  min: number;
  max: number;
  step: number;
  isDisabled?: boolean;
  formatValue?: (v: number) => string;
  onChange: (v: number) => void;
  onChangeEnd: (v: number) => void;
  detents?: number[];
  "data-testid"?: string;
}) {
  const id = useId();
  const pct = max > min ? ((value - min) / (max - min)) * 100 : 0;
  // Detents catch a dragging pointer only: a key press moves by its step, never back into a detent.
  const dragging = useRef(false);
  const snap = (v: number) => {
    if (!dragging.current) return v;
    const near = detents?.find((d) => Math.abs(d - v) <= (max - min) * 0.02);
    return near ?? v;
  };
  const end = (e: { currentTarget: HTMLInputElement }) =>
    onChangeEnd(snap(Number(e.currentTarget.value)));
  const shown = formatValue ? formatValue(value) : String(value);
  return (
    <div className={inline ? "g-slider g-slider-inline" : "g-slider"}>
      <div className="g-row-between">
        <label className={inline ? "g-sr" : "g-label"} htmlFor={id}>
          {label}
        </label>
        {!inline && <span className="g-num">{shown}</span>}
      </div>
      <div className="g-slider-track" style={{ "--g-f": pct / 100 } as CSSProperties}>
        <span className="g-bubble g-num" aria-hidden="true">
          {shown}
        </span>
        {detents?.map((d) => (
          <i
            key={d}
            className="g-detent"
            aria-hidden="true"
            style={{ left: `calc(7px + (100% - 14px) * ${max > min ? (d - min) / (max - min) : 0})` }}
          />
        ))}
        <input
          id={id}
          type="range"
          className="g-range"
          min={min}
          max={max}
          step={step}
          value={value}
          disabled={isDisabled}
          aria-valuetext={shown}
          style={{ "--g-pct": `${pct}%` } as CSSProperties}
          data-testid={rest["data-testid"]}
          onChange={(e) => onChange(snap(Number(e.target.value)))}
          onPointerDown={() => (dragging.current = true)}
          onPointerUp={(e) => {
            end(e);
            dragging.current = false;
          }}
          onKeyUp={end}
          onBlur={end}
        />
      </div>
      {inline && <span className="g-num g-slider-value">{shown}</span>}
    </div>
  );
}
