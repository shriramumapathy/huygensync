// What one output is playing, band by band: bars from -80 dB to 0.
import { token, useCanvas } from './useCanvas';

export function Spectrum({ db, height = 120, ariaLabel }: { db: readonly number[]; height?: number; ariaLabel: string }) {
  const ref = useCanvas((ctx, w, h) => {
    const n = Math.max(db.length, 1);
    const gap = 2;
    const bw = (w - gap * (n - 1)) / n;
    ctx.fillStyle = token('--g-accent', '#7fa6ff');
    ctx.globalAlpha = 0.85;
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
