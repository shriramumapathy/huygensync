// What a screen shows while it waits, when it has nothing, and how far a long job has got: a skeleton in
// the shape of what is coming, an empty state that says what to do, and a ring for a job's progress.
import type { CSSProperties, ReactNode } from "react";

export function Skeleton({ width, height = 14, radius = 8, style }: { width?: string | number; height?: number; radius?: number; style?: CSSProperties }) {
  return <span className="g-skel" aria-hidden="true" style={{ width, height, borderRadius: radius, ...style }} />;
}

/** A card's worth of skeleton: a heading and `rows` rows. */
export function SkeletonCard({ rows = 3 }: { rows?: number }) {
  return (
    <div className="g-skel-card" role="status" aria-label="Loading">
      <Skeleton width="38%" height={16} />
      {Array.from({ length: rows }, (_, i) => (
        <Skeleton key={i} height={44} width={i === rows - 1 ? "78%" : "100%"} radius={12} />
      ))}
    </div>
  );
}

export function EmptyState({ icon, title, children, action }: { icon: string; title: string; children?: ReactNode; action?: ReactNode }) {
  return (
    <div className="g-empty">
      <span className="g-empty-icon" aria-hidden="true">
        <svg width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.7" strokeLinecap="round" strokeLinejoin="round">
          <path d={icon} />
        </svg>
      </span>
      <b>{title}</b>
      {children && <p>{children}</p>}
      {action}
    </div>
  );
}

export function ProgressRing({ value, size = 104, label, children }: { value: number; size?: number; label: string; children?: ReactNode }) {
  const r = 46;
  const c = 2 * Math.PI * r;
  const v = Math.max(0, Math.min(1, value));
  return (
    <div className="g-ring" style={{ width: size, height: size }} role="progressbar" aria-label={label} aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(v * 100)}>
      <svg viewBox="0 0 104 104" width={size} height={size} aria-hidden="true">
        <circle className="g-ring-track" cx="52" cy="52" r={r} />
        <circle className="g-ring-fill" cx="52" cy="52" r={r} strokeDasharray={c} strokeDashoffset={c * (1 - v)} />
      </svg>
      <div className="g-ring-label">{children ?? <b>{Math.round(v * 100)}</b>}</div>
    </div>
  );
}
