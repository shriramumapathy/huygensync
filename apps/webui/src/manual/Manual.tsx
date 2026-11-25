// The manual, in two versions (Everyday, In depth) that link to each other topic by topic. Drawn in a sheet
// over the app (the "?" in a page's header opens the topic for where you are) and as a page of its own at
// /manual, which needs no daemon. Its text is generated from docs/manual (scripts/gen-manual.mjs) as plain
// elements with classes only (drawn by render.tsx, never as HTML); this component adds what the text cannot do by itself: the contents, search,
// glossary terms that explain themselves on hover or focus, live figures from the daemon, "Try it"
// buttons that go to the screen, and a copy button on every command.
import { useEffect, useLayoutEffect, useMemo, useRef, useState, type MouseEvent, type RefObject, type SyntheticEvent } from "react";
import { createPortal } from "react-dom";

import { GLOSSARY, type ManualVersion } from "./manual.gen";
import "./manual.css";
import { renderNodes } from "./render";
import { neighbours, other, search, topic, topics, VERSIONS } from "./topics";

export interface ManualAt {
  version: ManualVersion;
  id: string;
  heading?: string;
}

export type LiveFigures = Partial<Record<"speakers" | "spread" | "verdict" | "lipsync" | "mode" | "volume", string>>;

interface Props {
  at: ManualAt;
  onNavigate: (at: ManualAt) => void;
  onClose?: () => void;
  /** "Try it": go to that place in the app (absent on the page of its own). */
  go?: (area: string) => void;
  live?: LiveFigures;
  say?: (text: string, tone?: "success" | "warning") => void;
}

/** Huygens' two clocks: two pendulums that start out of step and settle into it, as his did in 1665. */
function Cover() {
  const a = useRef<SVGGElement>(null);
  const b = useRef<SVGGElement>(null);
  useEffect(() => {
    const still = window.matchMedia?.("(prefers-reduced-motion: reduce)").matches || document.documentElement.dataset.motion === "reduced";
    const set = (t: number) => {
      const w = (2 * Math.PI) / 1.9;
      const lag = 2.4 * Math.exp(-t / 3.2); // the second clock's lag melts away
      a.current?.setAttribute("transform", `rotate(${16 * Math.sin(w * t)} 60 14)`);
      b.current?.setAttribute("transform", `rotate(${16 * Math.sin(w * t + lag)} 140 14)`);
    };
    if (still) {
      set(30);
      return;
    }
    let frame = 0;
    const start = performance.now();
    const tick = (now: number) => {
      set((now - start) / 1000);
      frame = requestAnimationFrame(tick);
    };
    frame = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(frame);
  }, []);
  return (
    <figure className="m-cover">
      <svg viewBox="0 0 200 120" role="img" aria-label="Two pendulums hanging from one beam, swinging into step">
        <rect className="m-cover-beam" x="20" y="8" width="160" height="6" rx="3" />
        {[
          [a, 60],
          [b, 140],
        ].map(([ref, x]) => (
          <g key={x as number} ref={ref as RefObject<SVGGElement>}>
            <line className="m-cover-rod" x1={x as number} y1="14" x2={x as number} y2="88" />
            <circle className="m-cover-bob" cx={x as number} cy="96" r="10" />
          </g>
        ))}
      </svg>
      <figcaption>
        <b>An odd sympathy between speakers</b>
        <span>
          In 1665 Christiaan Huygens saw two pendulum clocks on one beam fall into step with each other, and called it
          an odd sympathy. HuygenSync is named after him.
        </span>
      </figcaption>
    </figure>
  );
}

export function Manual({ at, onNavigate, onClose, go, live, say }: Props) {
  const [query, setQuery] = useState("");
  const [tip, setTip] = useState<{ term: string; x: number; y: number } | null>(null);
  const body = useRef<HTMLDivElement>(null);
  const scroller = useRef<HTMLElement>(null);
  const t = topic(at.version, at.id) ?? topics(at.version)[0]!;
  const twin = topic(other(at.version), t.id);
  const { prev, next } = neighbours(at.version, t.id);
  const hits = useMemo(() => search(at.version, query), [at.version, query]);
  const searching = query.trim().length > 1;

  // A new topic starts at its top (or at the heading asked for).
  useLayoutEffect(() => {
    const el = at.heading ? body.current?.querySelector<HTMLElement>(`#${CSS.escape(at.heading)}`) : null;
    if (el) el.scrollIntoView({ block: "start" });
    else scroller.current?.scrollTo({ top: 0 });
  }, [at.version, at.id, at.heading]);

  // Live figures, filled in from the daemon (a dash on the page of its own, with no daemon to ask).
  useEffect(() => {
    body.current?.querySelectorAll<HTMLElement>("[data-live]").forEach((el) => {
      const v = live?.[el.dataset.live as keyof LiveFigures];
      el.textContent = v ?? "(live in the app)";
      el.toggleAttribute("data-on", v !== undefined);
    });
  });

  const onClick = (e: MouseEvent) => {
    const el = e.target as HTMLElement;
    const link = el.closest<HTMLAnchorElement>("a[data-topic]");
    if (link) {
      e.preventDefault();
      const [id, heading] = (link.dataset.topic ?? "").split("/");
      onNavigate({ version: at.version, id: id!, heading: heading ? `${id}--${heading}` : undefined });
      return;
    }
    const tryIt = el.closest<HTMLButtonElement>("button.m-try");
    if (tryIt && go) {
      go(tryIt.dataset.area ?? "home");
      onClose?.();
      return;
    }
    const copy = el.closest<HTMLButtonElement>("button.m-copy");
    if (copy) {
      const text = copy.parentElement?.querySelector("pre")?.textContent ?? "";
      void navigator.clipboard?.writeText(text).then(
        () => {
          copy.textContent = "Copied";
          setTimeout(() => (copy.textContent = "Copy"), 1400);
          say?.("Command copied", "success");
        },
        () => say?.("This browser would not copy: select the command instead", "warning"),
      );
    }
  };
  const showTerm = (e: SyntheticEvent) => {
    const el = (e.target as HTMLElement).closest<HTMLElement>("dfn.m-term");
    if (!el) return;
    const r = el.getBoundingClientRect();
    setTip({ term: el.dataset.term ?? "", x: r.left + r.width / 2, y: r.top });
  };
  const hideTerm = (e: SyntheticEvent) => {
    if ((e.target as HTMLElement).closest("dfn.m-term")) setTip(null);
  };

  return (
    <div className="m-shell" data-testid="manual">
      <header className="m-top">
        <span className="m-brand">
          <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.7" strokeLinecap="round" aria-hidden="true">
            <path d="M4 5.5A2.5 2.5 0 0 1 6.5 3H20v15H6.5A2.5 2.5 0 0 0 4 20.5zM4 20.5A2.5 2.5 0 0 0 6.5 23H20v-5" />
          </svg>
          Manual
        </span>
        <div className="m-versions" role="radiogroup" aria-label="Version">
          {VERSIONS.map((v) => (
            <button
              key={v.value}
              type="button"
              role="radio"
              aria-checked={at.version === v.value}
              data-testid={`manual-${v.value}`}
              onClick={() => onNavigate({ version: v.value, id: t.id })}
            >
              {v.label}
            </button>
          ))}
        </div>
        <label className="m-search">
          <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" aria-hidden="true">
            <circle cx="11" cy="11" r="6.5" />
            <path d="m20 20-4.2-4.2" />
          </svg>
          <input
            type="search"
            placeholder="Search the manual"
            aria-label="Search the manual"
            value={query}
            data-testid="manual-search"
            onChange={(e) => setQuery(e.target.value)}
            onKeyDown={(e) => {
              if (e.key === "Enter" && hits[0]) {
                onNavigate({ version: at.version, id: hits[0].topic.id });
                setQuery("");
              }
              if (e.key === "Escape" && query) {
                e.stopPropagation();
                setQuery("");
              }
            }}
          />
        </label>
        {onClose && (
          <button type="button" className="m-close" aria-label="Close the manual" onClick={onClose} data-testid="manual-close">
            <svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2" strokeLinecap="round" aria-hidden="true">
              <path d="M6 6l12 12M18 6 6 18" />
            </svg>
          </button>
        )}
      </header>
      <nav className="m-toc" aria-label={searching ? "Search results" : "Contents"}>
        {searching ? (
          hits.length ? (
            hits.map((h) => (
              <button
                key={h.topic.id}
                type="button"
                className="m-toc-item m-hit"
                onClick={() => {
                  onNavigate({ version: at.version, id: h.topic.id });
                  setQuery("");
                }}
              >
                <b>{h.topic.title}</b>
                <span>{h.snippet}</span>
              </button>
            ))
          ) : (
            <p className="m-none">Nothing in the {at.version === "everyday" ? "Everyday" : "In depth"} manual says that.</p>
          )
        ) : (
          topics(at.version).map((x) => (
            <button
              key={x.id}
              type="button"
              className="m-toc-item"
              aria-current={x.id === t.id ? "page" : undefined}
              data-testid={`manual-toc-${x.id}`}
              onClick={() => onNavigate({ version: at.version, id: x.id })}
            >
              {x.title}
            </button>
          ))
        )}
      </nav>
      <article className="m-article" ref={scroller} data-testid={`manual-topic-${t.id}`}>
        {t.id === "getting-started" && <Cover />}
        <div className="m-head">
          <span className="m-kicker">{at.version === "everyday" ? "Everyday" : "In depth"}</span>
          <h1 className="m-title">{t.title}</h1>
          <p className="m-summary">{t.summary}</p>
          {twin && (
            <button
              type="button"
              className="m-twin"
              data-testid="manual-twin"
              onClick={() => onNavigate({ version: other(at.version), id: t.id })}
            >
              {at.version === "everyday" ? `How it works: ${twin.title}` : `In everyday words: ${twin.title}`}
              <span aria-hidden="true"> →</span>
            </button>
          )}
        </div>
        <div
          className="m-body"
          ref={body}
          onClick={onClick}
          onMouseOver={showTerm}
          onMouseOut={hideTerm}
          onFocus={showTerm}
          onBlur={hideTerm}
        >
          {renderNodes(t.nodes, `${at.version}-${t.id}-`)}
        </div>
        <footer className="m-foot">
          {prev ? (
            <button type="button" className="m-step" onClick={() => onNavigate({ version: at.version, id: prev.id })}>
              <small>Previous</small>
              {prev.title}
            </button>
          ) : (
            <span />
          )}
          {next && (
            <button type="button" className="m-step m-step-next" onClick={() => onNavigate({ version: at.version, id: next.id })}>
              <small>Next</small>
              {next.title}
            </button>
          )}
        </footer>
      </article>
      {tip && GLOSSARY[tip.term] && (
        <div className="m-tip" role="tooltip" style={{ left: tip.x, top: tip.y }}>
          <b>{tip.term}</b>
          {GLOSSARY[tip.term]}
        </div>
      )}
    </div>
  );
}

/** The manual over the app: a sheet from the side (the whole screen on a phone), Escape or the scrim to close. */
export function ManualSheet(props: Props & { onClose: () => void }) {
  const panel = useRef<HTMLDivElement>(null);
  const close = useRef(props.onClose);
  useEffect(() => {
    close.current = props.onClose;
  });
  useEffect(() => {
    const back = document.activeElement as HTMLElement | null;
    panel.current?.focus();
    const esc = (e: KeyboardEvent) => {
      if (e.key === "Escape") close.current();
    };
    window.addEventListener("keydown", esc);
    return () => {
      window.removeEventListener("keydown", esc);
      back?.focus?.();
    };
  }, []);
  return createPortal(
    <>
      <div className="g-scrim m-scrim" onClick={props.onClose} aria-hidden="true" />
      <div ref={panel} className="m-sheet" role="dialog" aria-modal="true" aria-label="Manual" tabIndex={-1}>
        <Manual {...props} />
      </div>
    </>,
    document.body,
  );
}
