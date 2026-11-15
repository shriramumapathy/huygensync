// What one output is playing, band by band: bars from -80 dB to 0.
import { token, useCanvas } from './useCanvas';

export function Spectrum({ db, height = 120, ariaLabel }: { db: readonly number[]; height?: number; ariaLabel: string }) {
  const ref = useCanvas((ctx, w, h) => {
    const n = Math.max(db.length, 1);
    const gap = 2;
    const bw = (w - gap * (n - 1)) / n;
    const grad = ctx.createLinearGradient(0, h, 0, 0);
    grad.addColorStop(0, token('--hs-accent', '#7c5cff'));
    grad.addColorStop(1, token('--hs-accent-2', '#22d3ee'));
    ctx.fillStyle = grad;
    db.forEach((v, i) => {
      const t = Math.min(Math.max((v + 80) / 80, 0), 1);
      const bh = Math.max(2, t * h);
      ctx.beginPath();
      ctx.roundRect(i * (bw + gap), h - bh, bw, bh, 2);
      ctx.fill();
    });
  }, height);
  return <canvas ref={ref} className="hs-canvas" style={{ height }} role="img" aria-label={ariaLabel} />;
}
