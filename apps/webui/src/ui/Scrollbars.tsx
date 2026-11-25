// The app's scrollbar: drawn in the theme, never the browser's (whose bars styles hide everywhere). One host
// serves every area that scrolls, the page and anything inside it (sheets, suggestions, wide tables), by
// listening for scroll events as they pass the document, so a new scrolling box needs nothing to get its bar.
//
// What it looks like: no track, a floating glass capsule 4 px wide, clear of the header on the page. It
// fades in while an area scrolls and out a moment after, appears when the pointer comes near an area's
// edge, widens and brightens under it, and can be dragged (the page then shows, beside the thumb, the name
// of the part being read, from the [data-scroll-label] headings, which also mark the track with faint
// notches). Clicking beside the thumb pages towards the click. A horizontal area gets the same capsule along
// its foot. Scrolling itself stays the browser's: wheel, touch, keys and screen readers are untouched.
// In forced-colors mode the browser's own bars come back and this one steps aside.
import { useEffect, useRef } from "react";
import { createPortal } from "react-dom";

import { labelAt, notchAt, scrollForDrag, thumbGeometry } from "./scrollGeometry";

const SHOW_MS = 900;
const EDGE = 24;

const pageEl = () => (document.scrollingElement as HTMLElement | null) ?? document.documentElement;

interface Box {
  top: number;
  bottom: number;
  left: number;
  right: number;
}

/** Where an area's bars may go: for the page, from under the header to the foot of the window. */
function boxOf(el: HTMLElement): Box {
  if (el === pageEl()) {
    const h = document.querySelector(".g-hdr")?.getBoundingClientRect();
    return { top: Math.max(8, (h?.bottom ?? 0) + 6), bottom: innerHeight - 8, left: 8, right: innerWidth - 3 };
  }
  const r = el.getBoundingClientRect();
  return {
    top: Math.max(0, r.top) + 6,
    bottom: Math.min(innerHeight, r.bottom) - 6,
    left: Math.max(0, r.left) + 6,
    right: Math.min(innerWidth, r.right) - 3,
  };
}

/** Whether an element scrolls in this direction (its overflow lets it, and there is more than it shows). */
function scrolls(el: Element, axis: "y" | "x"): boolean {
  const s = getComputedStyle(el);
  const o = axis === "y" ? s.overflowY : s.overflowX;
  if (!(o === "auto" || o === "scroll")) return false;
  return axis === "y" ? el.scrollHeight > el.clientHeight + 1 : el.scrollWidth > el.clientWidth + 1;
}

export function Scrollbars() {
  const yTrack = useRef<HTMLDivElement>(null);
  const yThumb = useRef<HTMLDivElement>(null);
  const xTrack = useRef<HTMLDivElement>(null);
  const xThumb = useRef<HTMLDivElement>(null);
  const bubble = useRef<HTMLDivElement>(null);
  const notches = useRef<HTMLDivElement>(null);

  useEffect(() => {
    const yt = yTrack.current!;
    const yh = yThumb.current!;
    const xt = xTrack.current!;
    const xh = xThumb.current!;
    const bub = bubble.current!;
    const notch = notches.current!;
    let area: HTMLElement = pageEl();
    let marks: { el: HTMLElement; label: string }[] = [];
    let frame = 0;
    let hide: ReturnType<typeof setTimeout> | undefined;
    let near = false;
    let drag: { axis: "y" | "x"; from: number; pos: number; size: number; track: number } | null = null;
    let stretch = 1;

    const readMarks = () => {
      const root: ParentNode = area === pageEl() ? document : area;
      marks = [...root.querySelectorAll<HTMLElement>("[data-scroll-label]")]
        .filter((el) => el.offsetParent !== null)
        .map((el) => ({ el, label: el.dataset.scrollLabel ?? "" }));
      notch.replaceChildren(...marks.map(() => document.createElement("i")));
      notchesDirty = true;
    };

    // Notches are laid out when the area or its size changes, not on every frame of a scroll.
    let notchesDirty = true;
    const place = () => {
      frame = 0;
      // Every read first, then every write, so a frame never makes the browser lay the page out twice.
      const b = boxOf(area);
      const page = area === pageEl();
      const len = b.bottom - b.top;
      const g = thumbGeometry(area.scrollTop, area.clientHeight, area.scrollHeight, len);
      const lenX = b.right - b.left;
      const gx = !page ? thumbGeometry(area.scrollLeft, area.clientWidth, area.scrollWidth, lenX) : null;
      const label =
        g && drag && marks.length
          ? labelAt(
              marks.map((m) => ({ top: m.el.getBoundingClientRect().top, label: m.label })),
              b.top + 12,
            )
          : "";
      let notchYs: number[] | null = null;
      if (g && notchesDirty) {
        const base = page ? 0 : area.getBoundingClientRect().top;
        notchYs = marks.map((m) =>
          notchAt(m.el.getBoundingClientRect().top - base + area.scrollTop, area.scrollHeight, len),
        );
        notchesDirty = false;
      }

      yt.toggleAttribute("data-has", !!g);
      if (g) {
        yt.style.transform = `translate(${b.right - 16}px, ${b.top}px)`;
        yt.style.height = `${len}px`;
        yh.style.height = `${g.size}px`;
        yh.style.transformOrigin = `50% ${area.scrollTop <= 0 ? "top" : "bottom"}`;
        yh.style.transform = `translateY(${g.offset}px) scaleY(${stretch})`;
        if (notchYs) {
          const ns = notch.children;
          notchYs.forEach((y, i) => {
            const n = ns[i] as HTMLElement | undefined;
            if (n) n.style.transform = `translateY(${y}px)`;
          });
        }
      }
      if (label && g) {
        bub.textContent = label;
        bub.style.transform = `translate(${b.right - 26}px, ${b.top + g.offset + g.size / 2}px) translate(-100%, -50%)`;
        bub.setAttribute("data-on", "");
      } else bub.removeAttribute("data-on");
      xt.toggleAttribute("data-has", !!gx);
      if (gx) {
        xt.style.transform = `translate(${b.left}px, ${b.bottom - 14}px)`;
        xt.style.width = `${lenX}px`;
        xh.style.width = `${gx.size}px`;
        xh.style.transform = `translateX(${gx.offset}px)`;
      }
    };
    const schedule = () => {
      if (!frame) frame = requestAnimationFrame(place);
    };
    const on = (v: boolean) => {
      yt.toggleAttribute("data-on", v);
      xt.toggleAttribute("data-on", v);
    };
    const wake = () => {
      on(true);
      clearTimeout(hide);
      hide = setTimeout(() => {
        if (!drag && !near) on(false);
      }, SHOW_MS);
    };
    const show = (el: HTMLElement) => {
      if (el !== area) {
        area = el;
        stretch = 1;
        readMarks();
      }
      schedule();
      wake();
    };

    const onScroll = (e: Event) => {
      const t = e.target;
      const el = t === document || t === document.documentElement || t === document.body ? pageEl() : (t as HTMLElement);
      if (!(el instanceof HTMLElement)) return;
      show(el);
    };
    // Near an area's edge, its bar shows (where there is a pointer that can hover).
    let moveFrame = 0;
    let lastMove: PointerEvent | null = null;
    const nearEdge = () => {
      moveFrame = 0;
      const e = lastMove;
      if (!e || drag) return;
      let el: HTMLElement | null = e.target instanceof HTMLElement ? e.target : null;
      while (el && el !== document.body && !scrolls(el, "y")) el = el.parentElement;
      const target = el && el !== document.body ? el : pageEl();
      const b = boxOf(target);
      const is = e.clientX >= b.right - EDGE && e.clientX <= b.right + 4 && e.clientY >= b.top && e.clientY <= b.bottom;
      if (is && !near) {
        near = true;
        show(target);
      } else if (!is && near) {
        near = false;
        wake();
      }
    };
    const onMove = (e: PointerEvent) => {
      if (e.pointerType !== "mouse") return;
      lastMove = e;
      if (!moveFrame) moveFrame = requestAnimationFrame(nearEdge);
    };

    // Dragging a thumb scrolls its area in proportion; past either end the thumb stretches a little.
    const start = (axis: "y" | "x") => (e: PointerEvent) => {
      const b = boxOf(area);
      const track = axis === "y" ? b.bottom - b.top : b.right - b.left;
      const g =
        axis === "y"
          ? thumbGeometry(area.scrollTop, area.clientHeight, area.scrollHeight, track)
          : thumbGeometry(area.scrollLeft, area.clientWidth, area.scrollWidth, track);
      if (!g) return;
      readMarks();
      drag = { axis, from: axis === "y" ? e.clientY : e.clientX, pos: axis === "y" ? area.scrollTop : area.scrollLeft, size: g.size, track };
      (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
      document.documentElement.toggleAttribute("data-scroll-drag", true);
      e.preventDefault();
      e.stopPropagation();
      on(true);
      schedule();
    };
    const move = (e: PointerEvent) => {
      if (!drag) return;
      const y = drag.axis === "y";
      const client = y ? area.clientHeight : area.clientWidth;
      const content = y ? area.scrollHeight : area.scrollWidth;
      const want = drag.pos + scrollForDrag((y ? e.clientY : e.clientX) - drag.from, client, content, drag.track, drag.size);
      const max = content - client;
      const over = want < 0 ? -want : want > max ? want - max : 0;
      stretch = y ? 1 - Math.min(0.25, over / (client * 2)) : 1;
      if (y) area.scrollTop = want;
      else area.scrollLeft = want;
      schedule();
    };
    const end = () => {
      if (!drag) return;
      drag = null;
      stretch = 1;
      document.documentElement.removeAttribute("data-scroll-drag");
      schedule();
      wake();
    };
    // A click beside the thumb pages towards it.
    const page = (axis: "y" | "x") => (e: PointerEvent) => {
      if (e.target !== e.currentTarget) return;
      const r = (axis === "y" ? yh : xh).getBoundingClientRect();
      const ahead = axis === "y" ? e.clientY > r.bottom : e.clientX > r.right;
      const by = (axis === "y" ? area.clientHeight : area.clientWidth) * 0.9 * (ahead ? 1 : -1);
      area.scrollBy(axis === "y" ? { top: by, behavior: "smooth" } : { left: by, behavior: "smooth" });
      e.preventDefault();
    };

    const onResize = () => {
      readMarks();
      schedule();
    };
    // A page that changes size (another screen, a section opened) has other headings.
    const grow = new ResizeObserver(() => {
      readMarks();
      schedule();
    });
    grow.observe(document.body);
    readMarks();
    place();
    const yStart = start("y");
    const xStart = start("x");
    const yPage = page("y");
    const xPage = page("x");
    document.addEventListener("scroll", onScroll, { capture: true, passive: true });
    document.addEventListener("pointermove", onMove, { passive: true });
    window.addEventListener("resize", onResize);
    yh.addEventListener("pointerdown", yStart);
    xh.addEventListener("pointerdown", xStart);
    yt.addEventListener("pointerdown", yPage);
    xt.addEventListener("pointerdown", xPage);
    for (const t of [yh, xh]) {
      t.addEventListener("pointermove", move);
      t.addEventListener("pointerup", end);
      t.addEventListener("pointercancel", end);
    }
    return () => {
      grow.disconnect();
      document.removeEventListener("scroll", onScroll, { capture: true });
      document.removeEventListener("pointermove", onMove);
      window.removeEventListener("resize", onResize);
      yh.removeEventListener("pointerdown", yStart);
      xh.removeEventListener("pointerdown", xStart);
      yt.removeEventListener("pointerdown", yPage);
      xt.removeEventListener("pointerdown", xPage);
      for (const t of [yh, xh]) {
        t.removeEventListener("pointermove", move);
        t.removeEventListener("pointerup", end);
        t.removeEventListener("pointercancel", end);
      }
      clearTimeout(hide);
      if (frame) cancelAnimationFrame(frame);
      if (moveFrame) cancelAnimationFrame(moveFrame);
    };
  }, []);

  return createPortal(
    <div className="g-sb" aria-hidden="true">
      <div className="g-sb-track g-sb-y" ref={yTrack} data-testid="page-scrollbar">
        <div className="g-sb-notches" ref={notches} />
        <div className="g-sb-thumb" ref={yThumb} data-testid="scroll-thumb" />
      </div>
      <div className="g-sb-track g-sb-x" ref={xTrack}>
        <div className="g-sb-thumb" ref={xThumb} />
      </div>
      <div className="g-sb-bubble" ref={bubble} data-testid="scroll-label" />
    </div>,
    document.body,
  );
}
