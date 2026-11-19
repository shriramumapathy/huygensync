// A canvas sized to its element in device pixels, redrawn when its size or its inputs change.
import { useEffect, useRef } from 'react';

import { useAppearance } from '../ui/ThemeProvider';

export type Draw = (ctx: CanvasRenderingContext2D, width: number, height: number) => void;

export function useCanvas(draw: Draw, height: number) {
  const ref = useRef<HTMLCanvasElement | null>(null);
  // Subscribed to the theme, so a new theme redraws with its colours (they are applied before this runs).
  useAppearance();
  // No dependency list: it runs after every render, with that render's `draw`.
  useEffect(() => {
    const c = ref.current;
    if (!c) return;
    const paint = () => {
      const dpr = window.devicePixelRatio || 1;
      const w = c.clientWidth || 300;
      if (c.width !== Math.round(w * dpr) || c.height !== Math.round(height * dpr)) {
        c.width = Math.round(w * dpr);
        c.height = Math.round(height * dpr);
      }
      const ctx = c.getContext('2d');
      if (!ctx) return;
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.clearRect(0, 0, w, height);
      draw(ctx, w, height);
    };
    paint();
    const ro = typeof ResizeObserver !== 'undefined' ? new ResizeObserver(paint) : null;
    ro?.observe(c);
    return () => ro?.disconnect();
  });
  return ref;
}

/** The theme's value of a CSS custom property, for drawing. */
export function token(name: string, fallback: string): string {
  if (typeof document === 'undefined') return fallback;
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  return v || fallback;
}

/** A colour for the canvas: `var(--g-x)` resolved through the theme, anything else as it is. */
export function paint(color: string, fallback = '#888888'): string {
  const m = /^var\((--[a-z0-9-]+)\)$/.exec(color.trim());
  return m ? token(m[1]!, fallback) : color;
}
