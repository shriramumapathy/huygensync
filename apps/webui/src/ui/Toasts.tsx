// Notices, as one condensed stack at the foot of the page (ui/toastStack.ts has its rules). The newest is in
// front; two more peek above it, smaller, and a "+N" says how many wait behind. Pointing at the stack,
// focusing into it or tapping it spreads it out into a list and stops the clock for every toast until it
// is let go. A notice with the key of one already shown changes that toast's words instead of adding one.
import { useEffect, useLayoutEffect, useRef, useState } from "react";

import { shellNotify } from "../api/bridge";
import type { Notice } from "../api/HuysyncContext";
import { expire, layout, next, push, shift, type Toast } from "./toastStack";

export function Toasts({ notice }: { notice: Notice | null }) {
  const [list, setList] = useState<Toast[]>([]);
  const [hover, setHover] = useState(false);
  const [focus, setFocus] = useState(false);
  const [tapped, setTapped] = useState(false);
  const [heights, setHeights] = useState<Record<number, number>>({});
  const ids = useRef(0);
  const heldSince = useRef<number | null>(null);
  const els = useRef(new Map<number, HTMLDivElement>());
  const open = (hover || focus || tapped) && list.length > 0;

  useEffect(() => {
    if (!notice) return;
    // Inside the Windows app, what needs attention is also a Windows notification; the app shows it only
    // while its window is hidden or behind others (in a browser this does nothing).
    if (notice.tone === "warning" || notice.tone === "error") shellNotify("HuygenSync", notice.text);
    ids.current += 1;
    const id = ids.current;
    setList((l) => push(l, notice, performance.now(), id));
  }, [notice]);

  // Held open, the clock stops; let go, every deadline moves on by the time held.
  useEffect(() => {
    if (open) {
      heldSince.current ??= performance.now();
      return;
    }
    if (heldSince.current !== null) {
      const held = performance.now() - heldSince.current;
      heldSince.current = null;
      setList((l) => shift(l, held));
    }
  }, [open]);

  useEffect(() => {
    if (open) return;
    const at = next(list);
    if (at === null) return;
    const t = setTimeout(() => setList((l) => expire(l, performance.now())), Math.max(0, at - performance.now()) + 16);
    return () => clearTimeout(t);
  }, [list, open]);

  useEffect(() => {
    if (!list.length) setTapped(false);
  }, [list.length]);
  // Tapped open, a tap anywhere else closes it again.
  const box = useRef<HTMLElement>(null);
  useEffect(() => {
    if (!tapped) return;
    const away = (e: PointerEvent) => {
      if (!box.current?.contains(e.target as Node)) setTapped(false);
    };
    document.addEventListener("pointerdown", away);
    return () => document.removeEventListener("pointerdown", away);
  }, [tapped]);

  // Each toast's height, for the stack's geometry (a toast's words can wrap onto two lines).
  useLayoutEffect(() => {
    const now: Record<number, number> = {};
    let changed = false;
    list.forEach((t) => {
      const h = els.current.get(t.id)?.offsetHeight ?? 52;
      now[t.id] = h;
      if (heights[t.id] !== h) changed = true;
    });
    if (changed || Object.keys(heights).length !== list.length) setHeights(now);
  }, [list, heights, open]);

  const dismiss = (id: number) => setList((l) => l.filter((t) => t.id !== id));
  const hs = list.map((t) => heights[t.id] ?? 52);
  const places = layout(hs, open);
  const tall = open ? hs.reduce((a, h) => a + h + 8, 0) : (hs[0] ?? 0) + 18;
  const behind = list.length - 3;

  return (
    <section
      ref={box}
      className="g-toasts"
      aria-label="Notices"
      aria-live="polite"
      data-open={open || undefined}
      style={{ height: list.length ? tall : 0 }}
      onPointerEnter={(e) => e.pointerType === "mouse" && setHover(true)}
      onPointerLeave={(e) => e.pointerType === "mouse" && setHover(false)}
      onFocus={() => setFocus(true)}
      onBlur={(e) => {
        if (!e.currentTarget.contains(e.relatedTarget as Node | null)) setFocus(false);
      }}
    >
      {list.map((t, i) => {
        const p = places[i]!;
        return (
          <div
            key={t.id}
            ref={(el) => {
              if (el) els.current.set(t.id, el);
              else els.current.delete(t.id);
            }}
            className="g-toast"
            role={t.tone === "error" ? "alert" : "status"}
            data-testid="notice"
            data-front={i === 0 || undefined}
            aria-hidden={!p.shown || undefined}
            inert={!open && i > 0 ? true : undefined}
            style={{
              zIndex: 10 - i,
              opacity: p.shown ? 1 : 0,
              transform: `translateY(${p.y}px) scale(${p.scale})`,
            }}
            onClick={() => {
              if (!open && i > 0) setTapped(true);
            }}
          >
            <span
              className={`g-led g-led-${t.tone === "error" ? "bad" : t.tone === "warning" ? "warn" : "ok"}`}
              aria-hidden="true"
            />
            <span className="g-toast-text" key={t.version}>
              {t.text}
            </span>
            {i === 0 && !open && behind > 0 && (
              <button
                type="button"
                className="g-toast-more"
                aria-label={`${behind} more`}
                onClick={() => setTapped(true)}
              >
                +{behind}
              </button>
            )}
            {t.undo && (
              <button
                type="button"
                className="g-toast-undo"
                data-testid="notice-undo"
                onClick={() => {
                  t.undo?.();
                  dismiss(t.id);
                }}
              >
                Undo
              </button>
            )}
            <button type="button" className="g-icon-btn g-toast-x" aria-label="Dismiss" onClick={() => dismiss(t.id)}>
              <svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2" strokeLinecap="round" aria-hidden="true">
                <path d="M6 6l12 12M18 6 6 18" />
              </svg>
            </button>
          </div>
        );
      })}
    </section>
  );
}
