// The manual, in two versions (Everyday, In depth) that link to each other topic by topic. Drawn in a sheet
// over the app (the "?" in a page's header opens the topic for where you are) and as a page of its own at
// /manual, which needs no daemon. Its text is generated from docs/manual (scripts/gen-manual.mjs) as plain
// elements with classes only (drawn by render.tsx, never as HTML); this component adds what the text
// cannot do by itself: the contents, search, Back and Forward, reading settings (text size, width, line
// length, tips, still pictures), glossary terms that explain themselves, live figures from the daemon,
// "Try it" buttons that go to the screen, a copy button on every command, and tips a reader can put away.
import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState, type MouseEvent, type RefObject, type SyntheticEvent } from "react";
import { createPortal } from "react-dom";

import { Pendulums } from "./figures";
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

// ---------- Reading settings, kept in this browser ----------

export interface View {
  size: "small" | "normal" | "large";
  width: "side" | "wide" | "full";
  measure: "narrow" | "normal" | "wide";
  tips: boolean;
  still: boolean;
}
const VIEW_KEY = "huysync.manual.view";
const HIDDEN_KEY = "huysync.manual.hidden-tips";
const DEFAULT_VIEW: View = { size: "normal", width: "side", measure: "normal", tips: true, still: false };

function load<T>(key: string, fallback: T): T {
  try {
    const raw = localStorage.getItem(key);
    return raw ? { ...fallback, ...(JSON.parse(raw) as T) } : fallback;
  } catch {
    return fallback;
  }
}
function save(key: string, value: unknown) {
  try {
    localStorage.setItem(key, JSON.stringify(value));
  } catch {
    /* a private window: the setting lasts while the page is open */
  }
}

function Choice<T extends string>({ label, value, options, set }: { label: string; value: T; options: [T, string][]; set: (v: T) => void }) {
  return (
    <div className="m-set-row">
      <span>{label}</span>
      <div className="m-set-seg" role="radiogroup" aria-label={label}>
        {options.map(([v, text]) => (
          <button key={v} type="button" role="radio" aria-checked={value === v} onClick={() => set(v)}>
            {text}
          </button>
        ))}
      </div>
    </div>
  );
}

function ViewMenu({ view, set, sheet, href, onClose, hidden, showTips }: { view: View; set: (v: Partial<View>) => void; sheet: boolean; href: string; onClose: () => void; hidden: number; showTips: () => void }) {
  const box = useRef<HTMLDivElement>(null);
  useEffect(() => {
    box.current?.querySelector<HTMLElement>("button")?.focus();
    const away = (e: PointerEvent) => {
      if (!box.current?.contains(e.target as Node) && !(e.target as HTMLElement).closest(".m-view-btn")) onClose();
    };
    const esc = (e: KeyboardEvent) => {
      if (e.key !== "Escape") return;
      e.stopPropagation();
      onClose();
    };
    document.addEventListener("pointerdown", away, true);
    window.addEventListener("keydown", esc, true);
    return () => {
      document.removeEventListener("pointerdown", away, true);
      window.removeEventListener("keydown", esc, true);
    };
  }, [onClose]);
  return (
    <div ref={box} className="m-view-menu" role="dialog" aria-label="Reading settings" data-testid="manual-view">
      <Choice label="Text" value={view.size} set={(size) => set({ size })} options={[["small", "Smaller"], ["normal", "Normal"], ["large", "Larger"]]} />
      <Choice label="Lines" value={view.measure} set={(measure) => set({ measure })} options={[["narrow", "Narrow"], ["normal", "Normal"], ["wide", "Wide"]]} />
      {sheet && <Choice label="Panel" value={view.width} set={(width) => set({ width })} options={[["side", "Side"], ["wide", "Wide"], ["full", "Full"]]} />}
      <Choice label="Tips" value={view.tips ? "on" : "off"} set={(v) => set({ tips: v === "on" })} options={[["on", "Open"], ["off", "Folded"]]} />
      <Choice label="Pictures" value={view.still ? "still" : "moving"} set={(v) => set({ still: v === "still" })} options={[["moving", "Moving"], ["still", "Still"]]} />
      {hidden > 0 && view.tips && (
        <button type="button" className="m-set-reset" onClick={showTips}>
          {`Show the ${hidden} ${hidden === 1 ? "tip" : "tips"} you hid`}
        </button>
      )}
      {sheet && (
        <a className="m-set-reset" href={href} target="_blank" rel="noopener">
          Open in its own tab ↗
        </a>
      )}
    </div>
  );
}

// ---------- The cover ----------

/** Why the name: Huygens' two clocks beside two speakers, line by line, and the clocks themselves, on
 * separate walls or on one beam. The parallels are left for the reader to draw. */
function Cover() {
  const [coupled, setCoupled] = useState(true);
  const rows: [string, string][] = [
    ["Two pendulum clocks, each running a little fast or slow.", "Speakers, each with its own clock, a few parts per million fast or slow."],
    ["Hung from one beam, each felt the other's swing through it.", "HuygenSync holds every speaker to one time line, and hears how each one drifts."],
    ["Within half an hour they swung in step, and stayed so.", "Within seconds they play in step, and stay so."],
    ["His beam did it by chance, and his clocks settled as mirror images.", "Speakers must agree exactly, so nothing is left to chance."],
  ];
  return (
    <figure className="m-cover" data-testid="manual-cover">
      <div className="m-cover-stage">
        <Pendulums coupled={coupled} label={coupled ? "Two clocks on one beam, falling into step" : "Two clocks on separate walls, drifting apart"} />
        <div className="m-set-seg m-cover-switch" role="radiogroup" aria-label="Where the clocks hang">
          <button type="button" role="radio" aria-checked={!coupled} onClick={() => setCoupled(false)}>
            Separate walls
          </button>
          <button type="button" role="radio" aria-checked={coupled} onClick={() => setCoupled(true)}>
            One beam
          </button>
        </div>
      </div>
      <figcaption>
        <b>An odd sympathy between speakers</b>
        <span className="m-cover-lede">
          In 1665 Christiaan Huygens, ill in bed, watched two of his pendulum clocks hanging side by side and
          saw them keep time with each other. He called it an odd kind of sympathy.
        </span>
        <div className="m-cover-rows" role="table" aria-label="Huygens' clocks and HuygenSync">
          <div className="m-cover-row m-cover-heads" role="row">
            <span role="columnheader">His clocks, 1665</span>
            <span role="columnheader">Your speakers</span>
          </div>
          {rows.map(([then, now]) => (
            <div key={then} className="m-cover-row" role="row">
              <span role="cell">{then}</span>
              <span role="cell">{now}</span>
            </div>
          ))}
        </div>
      </figcaption>
    </figure>
  );
}

export function Manual({ at, onNavigate, onClose, go, live, say }: Props) {
  const [query, setQuery] = useState("");
  const [term, setTerm] = useState<{ term: string; el: HTMLElement; pinned: boolean } | null>(null);
  const [view, setViewState] = useState<View>(() => load(VIEW_KEY, DEFAULT_VIEW));
  const [hidden, setHidden] = useState<string[]>(() => {
    const h = load<{ ids: string[] }>(HIDDEN_KEY, { ids: [] });
    return Array.isArray(h.ids) ? h.ids : [];
  });
  const [menu, setMenu] = useState(false);
  // Tips opened one by one while tips are folded away (for this visit only).
  const [opened, setOpened] = useState<string[]>([]);
  // Where the reader has been in this manual: Back and Forward walk it.
  const [trail, setTrail] = useState<{ back: ManualAt[]; fwd: ManualAt[] }>({ back: [], fwd: [] });
  const body = useRef<HTMLDivElement>(null);
  const scroller = useRef<HTMLElement>(null);
  const t = topic(at.version, at.id) ?? topics(at.version)[0]!;
  const twin = topic(other(at.version), t.id);
  const { prev, next } = neighbours(at.version, t.id);
  const hits = useMemo(() => search(at.version, query), [at.version, query]);
  const searching = query.trim().length > 1;
  const sheet = !!onClose;

  const setView = (v: Partial<View>) =>
    setViewState((old) => {
      const n = { ...old, ...v };
      save(VIEW_KEY, n);
      return n;
    });
  const go2 = useCallback(
    (to: ManualAt) => {
      if (to.version === at.version && to.id === at.id && to.heading === at.heading) return;
      setTrail((tr) => ({ back: [...tr.back.slice(-49), at], fwd: [] }));
      setTerm(null);
      onNavigate(to);
    },
    [at, onNavigate],
  );
  const back = useCallback(() => {
    const prevAt = trail.back[trail.back.length - 1];
    if (!prevAt) return;
    setTrail((tr) => ({ back: tr.back.slice(0, -1), fwd: [at, ...tr.fwd] }));
    setTerm(null);
    onNavigate(prevAt);
  }, [trail, at, onNavigate]);
  const forward = useCallback(() => {
    const nextAt = trail.fwd[0];
    if (!nextAt) return;
    setTrail((tr) => ({ back: [...tr.back, at], fwd: tr.fwd.slice(1) }));
    setTerm(null);
    onNavigate(nextAt);
  }, [trail, at, onNavigate]);

  // Alt+Left and Alt+Right, as in a browser.
  useEffect(() => {
    const keys = (e: KeyboardEvent) => {
      if (!e.altKey || e.ctrlKey || e.metaKey) return;
      if (e.key === "ArrowLeft") {
        e.preventDefault();
        back();
      } else if (e.key === "ArrowRight") {
        e.preventDefault();
        forward();
      }
    };
    window.addEventListener("keydown", keys);
    return () => window.removeEventListener("keydown", keys);
  }, [back, forward]);

  // A new topic starts at its top (or at the heading asked for).
  useLayoutEffect(() => {
    const el = at.heading ? body.current?.querySelector<HTMLElement>(`#${CSS.escape(at.heading)}`) : null;
    if (el) el.scrollIntoView({ block: "start" });
    else scroller.current?.scrollTo({ top: 0 });
  }, [at.version, at.id, at.heading]);

  // Live figures, filled in from the daemon (a dash on the page of its own, with no daemon to ask), and
  // the tips the reader put away.
  useEffect(() => {
    body.current?.querySelectorAll<HTMLElement>("[data-live]").forEach((el) => {
      const v = live?.[el.dataset.live as keyof LiveFigures];
      el.textContent = v ?? "(live in the app)";
      el.toggleAttribute("data-on", v !== undefined);
    });
    // A tip put away stays where it was, folded to a slim strip that opens it again.
    body.current?.querySelectorAll<HTMLElement>("aside[data-callout]").forEach((el) => {
      if (!el.classList.contains("m-tone-tip")) return;
      const id = el.dataset.callout ?? "";
      const folded = hidden.includes(id) || (!view.tips && !opened.includes(id));
      el.toggleAttribute("data-folded", folded);
      el.querySelector(".m-callout-x")?.setAttribute("aria-label", folded ? "Show this tip" : "Hide this tip");
    });
  });

  // The glossary card: Escape, a click elsewhere, or scrolling the article puts it away.
  useEffect(() => {
    if (!term) return;
    const esc = (e: KeyboardEvent) => {
      if (e.key !== "Escape") return;
      e.stopPropagation(); // the manual stays open
      setTerm(null);
      term.el.focus();
    };
    const away = (e: PointerEvent) => {
      const el = e.target as HTMLElement;
      if (!el.closest(".m-gloss") && !el.closest("dfn.m-term")) setTerm(null);
    };
    const scrolled = () => setTerm(null);
    const area = scroller.current;
    window.addEventListener("keydown", esc, true);
    document.addEventListener("pointerdown", away, true);
    area?.addEventListener("scroll", scrolled, { passive: true });
    return () => {
      window.removeEventListener("keydown", esc, true);
      document.removeEventListener("pointerdown", away, true);
      area?.removeEventListener("scroll", scrolled);
    };
  }, [term]);

  const hideTip = (id: string) => {
    if (!view.tips) {
      setOpened((o) => o.filter((x) => x !== id));
      return;
    }
    const ids = [...new Set([...hidden, id])];
    setHidden(ids);
    save(HIDDEN_KEY, { ids });
  };
  const showTip = (id: string) => {
    if (hidden.includes(id)) {
      const ids = hidden.filter((x) => x !== id);
      setHidden(ids);
      save(HIDDEN_KEY, { ids });
    }
    if (!view.tips) setOpened((o) => [...new Set([...o, id])]);
  };

  const onClick = (e: MouseEvent) => {
    const el = e.target as HTMLElement;
    const link = el.closest<HTMLAnchorElement>("a[data-topic]");
    if (link) {
      e.preventDefault();
      const [id, heading] = (link.dataset.topic ?? "").split("/");
      go2({ version: at.version, id: id!, heading: heading ? `${id}--${heading}` : undefined });
      return;
    }
    // The tip's own button hides it; a folded tip opens from anywhere on its strip.
    const tipEl = el.closest<HTMLElement>("aside.m-tone-tip[data-callout]");
    if (tipEl && (tipEl.hasAttribute("data-folded") || el.closest("button.m-callout-x"))) {
      const id = tipEl.dataset.callout ?? "";
      if (tipEl.hasAttribute("data-folded")) showTip(id);
      else hideTip(id);
      return;
    }
    const dfn = el.closest<HTMLElement>("dfn.m-term");
    if (dfn) {
      setTerm((cur) => (cur?.el === dfn && cur.pinned ? null : { term: dfn.dataset.term ?? "", el: dfn, pinned: true }));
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
  // Hover or focus shows a term's card; leaving hides it unless it was clicked open.
  const showTerm = (e: SyntheticEvent) => {
    const el = (e.target as HTMLElement).closest<HTMLElement>("dfn.m-term");
    if (!el) return;
    setTerm((cur) => (cur?.pinned ? cur : { term: el.dataset.term ?? "", el, pinned: false }));
  };
  const hideTerm = (e: SyntheticEvent) => {
    if ((e.target as HTMLElement).closest("dfn.m-term")) setTerm((cur) => (cur?.pinned ? cur : null));
  };

  return (
    <div
      className="m-shell"
      data-testid="manual"
      data-size={view.size}
      data-width={view.width}
      data-measure={view.measure}
      data-still={view.still || undefined}
    >
      <header className="m-top">
        <div className="m-nav" role="group" aria-label="History">
          <button type="button" className="m-icon-btn" aria-label="Back (Alt+Left)" title="Back (Alt+Left)" disabled={!trail.back.length} onClick={back} data-testid="manual-back">
            <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
              <path d="M15 5l-7 7 7 7" />
            </svg>
          </button>
          <button type="button" className="m-icon-btn" aria-label="Forward (Alt+Right)" title="Forward (Alt+Right)" disabled={!trail.fwd.length} onClick={forward} data-testid="manual-forward">
            <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
              <path d="M9 5l7 7-7 7" />
            </svg>
          </button>
        </div>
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
              onClick={() => go2({ version: v.value, id: t.id })}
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
                go2({ version: at.version, id: hits[0].topic.id });
                setQuery("");
              }
              if (e.key === "Escape" && query) {
                e.stopPropagation();
                setQuery("");
              }
            }}
          />
        </label>
        <div className="m-view-wrap">
          <button
            type="button"
            className="m-icon-btn m-view-btn"
            aria-label="Reading settings"
            title="Reading settings"
            aria-expanded={menu}
            data-testid="manual-view-btn"
            onClick={() => setMenu((m) => !m)}
          >
            <span aria-hidden="true">Aa</span>
          </button>
          {menu && (
            <ViewMenu
              view={view}
              set={setView}
              sheet={sheet}
              href={`/manual#${at.version}/${at.id}`}
              onClose={() => setMenu(false)}
              hidden={hidden.length}
              showTips={() => {
                setHidden([]);
                save(HIDDEN_KEY, { ids: [] });
              }}
            />
          )}
        </div>
        {onClose && (
          <button type="button" className="m-icon-btn m-close" aria-label="Close the manual" onClick={onClose} data-testid="manual-close">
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
                  go2({ version: at.version, id: h.topic.id });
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
              onClick={() => go2({ version: at.version, id: x.id })}
            >
              {x.title}
            </button>
          ))
        )}
      </nav>
      <article className="m-article" ref={scroller} data-testid={`manual-topic-${t.id}`} data-cover={t.id === "getting-started" || undefined}>
        <Outline headings={t.headings} scroller={scroller} topicKey={`${at.version}/${t.id}`} />
        {t.id === "getting-started" && <Cover key={`cover-${view.still}`} />}
        <div className="m-head">
          <span className="m-kicker">{at.version === "everyday" ? "Everyday" : "In depth"}</span>
          <h1 className="m-title">{t.title}</h1>
          <p className="m-summary">{t.summary}</p>
          {twin && (
            <button
              type="button"
              className="m-twin"
              data-testid="manual-twin"
              onClick={() => go2({ version: other(at.version), id: t.id })}
            >
              {at.version === "everyday" ? `How it works: ${twin.title}` : `In everyday words: ${twin.title}`}
              <span aria-hidden="true"> →</span>
            </button>
          )}
        </div>
        <div
          className="m-body"
          key={`body-${view.still}`}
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
            <button type="button" className="m-step" onClick={() => go2({ version: at.version, id: prev.id })}>
              <small>Previous</small>
              {prev.title}
            </button>
          ) : (
            <span />
          )}
          {next && (
            <button type="button" className="m-step m-step-next" onClick={() => go2({ version: at.version, id: next.id })}>
              <small>Next</small>
              {next.title}
            </button>
          )}
        </footer>
      </article>
      {term && GLOSSARY[term.term] && <Gloss term={term.term} el={term.el} pinned={term.pinned} onClose={() => setTerm(null)} />}
    </div>
  );
}

/** "On this page": the topic's headings beside the text where there is room, the one being read marked. */
function Outline({ headings, scroller, topicKey }: { headings: { id: string; text: string }[]; scroller: RefObject<HTMLElement | null>; topicKey: string }) {
  const [active, setActive] = useState(headings[0]?.id ?? "");
  useEffect(() => {
    const root = scroller.current;
    if (!root) return;
    const els = headings.map((h) => root.querySelector<HTMLElement>(`#${CSS.escape(h.id)}`)).filter((e): e is HTMLElement => !!e);
    // The heading last passed going down (the top fifth of the article counts as passed).
    const pick = () => {
      const top = root.getBoundingClientRect().top + root.clientHeight * 0.2;
      let cur = els[0]?.id ?? "";
      for (const e of els) if (e.getBoundingClientRect().top <= top) cur = e.id;
      setActive(cur);
    };
    pick();
    root.addEventListener("scroll", pick, { passive: true });
    return () => root.removeEventListener("scroll", pick);
  }, [headings, scroller, topicKey]);
  if (headings.length < 2) return null;
  return (
    <nav className="m-outline" aria-label="On this page">
      <span className="m-outline-head">On this page</span>
      {headings.map((h) => (
        <button
          key={h.id}
          type="button"
          aria-current={h.id === active ? "location" : undefined}
          onClick={() => scroller.current?.querySelector(`#${CSS.escape(h.id)}`)?.scrollIntoView({ block: "start", behavior: "smooth" })}
        >
          {h.text}
        </button>
      ))}
    </nav>
  );
}

/** A glossary term's card, under the term (above it near the foot of the window), kept inside the
 * window, in the page's top layer so no transformed panel moves it. Clicked open, it has a close button. */
function Gloss({ term, el, pinned, onClose }: { term: string; el: HTMLElement; pinned: boolean; onClose: () => void }) {
  const r = el.getBoundingClientRect();
  const below = r.bottom + 180 < innerHeight;
  const left = Math.min(Math.max(r.left + r.width / 2, 170), innerWidth - 170);
  return createPortal(
    <div
      className="m-gloss"
      role={pinned ? "dialog" : "tooltip"}
      aria-label={pinned ? term : undefined}
      data-place={below ? "below" : "above"}
      data-testid="manual-gloss"
      style={{ left, top: below ? r.bottom + 10 : r.top - 10, ["--m-arrow" as string]: `${r.left + r.width / 2 - left}px` }}
    >
      <b>{term}</b>
      <span>{GLOSSARY[term]}</span>
      {pinned && (
        <button type="button" className="m-gloss-x" aria-label="Close" onClick={onClose}>
          <svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.4" strokeLinecap="round" aria-hidden="true">
            <path d="M6 6l12 12M18 6 6 18" />
          </svg>
        </button>
      )}
    </div>,
    document.body,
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
