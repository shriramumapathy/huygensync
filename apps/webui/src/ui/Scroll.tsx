// useScrollProgress writes how far the first `distance` pixels of the page have been scrolled (0 to 1) as
// the CSS variable --p on an element, once per frame, without re-rendering anything: the header shrinks
// its title and fades in its bar from it.
import { useEffect, type RefObject } from "react";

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
