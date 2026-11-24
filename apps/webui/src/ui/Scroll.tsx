// The page's scrolling, drawn in the theme. The browser's own scrollbar is hidden (styles.css) and this
// thin overlay bar shows where the page is: it appears while scrolling, fades a second later, widens under
// the pointer and can be dragged. Scrolling itself stays the browser's, so the wheel, touch, keys and
// screen readers work as before. In forced-colors (high contrast) mode the native bar comes back and this
// one hides.
//
// useScrollProgress writes how far the first `distance` pixels of the page have been scrolled (0 to 1) as
// the CSS variable --p on an element, once per frame, without re-rendering anything: the header shrinks
// its title and fades in its bar from it.
import { useEffect, useRef, type RefObject } from "react";

function scroller(): HTMLElement {
  return (document.scrollingElement as HTMLElement | null) ?? document.documentElement;
}

export function useScrollProgress(ref: RefObject<HTMLElement | null>, distance = 72): void {
  useEffect(() => {
    let frame = 0;
    const update = () => {
      frame = 0;
      const p = Math.min(1, Math.max(0, scroller().scrollTop / distance));
      ref.current?.style.setProperty("--p", p.toFixed(3));
      ref.current?.toggleAttribute("data-scrolled", p >= 1);
    };
    const onScroll = () => {
      if (!frame) frame = requestAnimationFrame(update);
    };
    update();
    window.addEventListener("scroll", onScroll, { passive: true });
    return () => {
      window.removeEventListener("scroll", onScroll);
      if (frame) cancelAnimationFrame(frame);
    };
  }, [ref, distance]);
}

const MIN_THUMB = 36;
const SHOW_MS = 900;

export function PageScrollbar() {
  const thumb = useRef<HTMLDivElement>(null);
  useEffect(() => {
    const el = thumb.current;
    if (!el) return;
    let frame = 0;
    let hide: ReturnType<typeof setTimeout> | undefined;
    const place = () => {
      frame = 0;
      const s = scroller();
      const view = window.innerHeight;
      const total = s.scrollHeight;
      const has = total > view + 2;
      el.toggleAttribute("data-has", has);
      if (!has) return;
      const h = Math.max(MIN_THUMB, (view * view) / total);
      const top = (s.scrollTop / (total - view)) * (view - h - 8) + 4;
      el.style.height = `${h}px`;
      el.style.transform = `translateY(${top}px)`;
    };
    const schedule = () => {
      if (!frame) frame = requestAnimationFrame(place);
    };
    const onScroll = () => {
      schedule();
      el.setAttribute("data-on", "");
      clearTimeout(hide);
      hide = setTimeout(() => el.removeAttribute("data-on"), SHOW_MS);
    };
    // Dragging the bar scrolls the page in proportion.
    let drag: { y: number; top: number } | null = null;
    const down = (e: PointerEvent) => {
      drag = { y: e.clientY, top: scroller().scrollTop };
      el.setPointerCapture(e.pointerId);
      el.setAttribute("data-drag", "");
      e.preventDefault();
    };
    const move = (e: PointerEvent) => {
      if (!drag) return;
      const s = scroller();
      const ratio = (s.scrollHeight - window.innerHeight) / (window.innerHeight - el.offsetHeight - 8);
      s.scrollTop = drag.top + (e.clientY - drag.y) * ratio;
    };
    const up = () => {
      drag = null;
      el.removeAttribute("data-drag");
    };
    const grow = new ResizeObserver(schedule);
    grow.observe(document.body);
    place();
    window.addEventListener("scroll", onScroll, { passive: true });
    window.addEventListener("resize", schedule);
    el.addEventListener("pointerdown", down);
    el.addEventListener("pointermove", move);
    el.addEventListener("pointerup", up);
    el.addEventListener("pointercancel", up);
    return () => {
      grow.disconnect();
      window.removeEventListener("scroll", onScroll);
      window.removeEventListener("resize", schedule);
      el.removeEventListener("pointerdown", down);
      el.removeEventListener("pointermove", move);
      el.removeEventListener("pointerup", up);
      el.removeEventListener("pointercancel", up);
      clearTimeout(hide);
      if (frame) cancelAnimationFrame(frame);
    };
  }, []);
  return <div ref={thumb} className="g-scrollbar" aria-hidden="true" data-testid="page-scrollbar" />;
}
