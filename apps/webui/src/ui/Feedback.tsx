// What a screen shows while it waits, when it has nothing, and how far a long job has got: a skeleton in
// the shape of what is coming, an empty state that says what to do, and a ring for a job's progress.
import { useEffect, useState, type CSSProperties, type ReactNode } from "react";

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

/** The first moments, before the daemon has answered: the page's shape, shimmering, never a blank. */
export function PageSkeleton() {
  return (
    <div className="g-page-skel" role="status" aria-label="Connecting to HuygenSync" data-testid="page-skeleton">
      <div className="g-card g-pad">
        <SkeletonCard rows={3} />
      </div>
      <div className="g-card g-pad">
        <SkeletonCard rows={4} />
      </div>
      <div className="g-card g-pad g-page-skel-wide">
        <SkeletonCard rows={2} />
      </div>
    </div>
  );
}

/** The daemon went away. It takes the command bar's place in the header (same size, same spot, so nothing
 * moves), while the page under it dims: what it shows is from before. A small pendulum swings while a try
 * is under way and hangs still between tries; a ring runs down to the next one. When the address still
 * answers but the socket does not, the daemon was restarted and this page's token is from before. */
export function ConnectionLost({
  connection,
  retryAt,
  onRetry,
}: {
  connection: string;
  retryAt: { at: number; wait: number } | null;
  onRetry: () => void;
}) {
  const [now, setNow] = useState(() => Date.now());
  const [restarted, setRestarted] = useState(false);
  useEffect(() => {
    const t = setInterval(() => setNow(Date.now()), 250);
    return () => clearInterval(t);
  }, []);
  // Each failed try: is the web server there (a restart, with a new token) or not (stopped)?
  useEffect(() => {
    if (connection !== "refused") return;
    let live = true;
    fetch("/", { cache: "no-store" }).then(
      (r) => live && setRestarted(r.ok),
      () => live && setRestarted(false),
    );
    return () => {
      live = false;
    };
  }, [connection, retryAt]);

  const trying = connection === "connecting" || connection === "closed";
  const left = retryAt === null ? 0 : Math.max(0, retryAt.at - now);
  const title = restarted ? "HuygenSync restarted" : trying ? "Reconnecting" : "HuygenSync has stopped";
  const hint = restarted ? "open the address it printed" : trying || left < 500 ? "" : `trying again in ${Math.ceil(left / 1000)} s`;
  return (
    <div className="g-lost" role="status" data-testid="connection-lost" data-state={restarted ? "restarted" : trying ? "trying" : "stopped"}>
      <svg className="g-lost-mark" viewBox="0 0 20 20" aria-hidden="true">
        <path className="g-lost-beam" d="M4 3h12" />
        <g className="g-lost-bob">
          <path d="M10 3v10" />
          <circle cx="10" cy="15" r="2.6" />
        </g>
      </svg>
      <b>{title}</b>
      {hint && <span className="g-lost-hint">{hint}</span>}
      {!restarted && (
        <button type="button" className="g-lost-retry" onClick={onRetry} disabled={trying} data-testid="connection-retry">
          {retryAt !== null && !trying && (
            <svg viewBox="0 0 16 16" aria-hidden="true">
              <circle className="g-lost-ring" cx="8" cy="8" r="6" pathLength="1" strokeDasharray="1" strokeDashoffset={1 - left / retryAt.wait} />
            </svg>
          )}
          Try now
        </button>
      )}
    </div>
  );
}
