// The recent sync error of one output: a line around zero, red where it leaves the target.
import { token, useCanvas } from './useCanvas';

export function Sparkline({ values, limit = 5, height = 36 }: { values: readonly number[]; limit?: number; height?: number }) {
  const ref = useCanvas((ctx, w, h) => {
    const n = values.length;
    const mid = h / 2;
    ctx.strokeStyle = token('--color-border', 'rgba(255,255,255,0.15)');
    ctx.beginPath();
    ctx.moveTo(0, mid);
    ctx.lineTo(w, mid);
    ctx.stroke();
    if (n < 2) return;
    ctx.lineWidth = 1.5;
    ctx.strokeStyle = token('--hs-good', '#34d399');
    ctx.beginPath();
    values.forEach((v, i) => {
      const x = (i / (n - 1)) * w;
      const y = mid - (Math.max(-limit, Math.min(limit, v)) / limit) * (mid - 2);
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    });
    ctx.stroke();
  }, height);
  return <canvas ref={ref} className="hs-canvas" style={{ height }} aria-hidden="true" />;
}
