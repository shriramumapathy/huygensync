// The recent sync error of every output on one axis: a line each in its series colour, the target band
// shaded, so an output drifting away is seen against the others.
import { seriesVar } from '../ui/themes';
import { paint, token, useCanvas } from './useCanvas';

export function SyncChart({
  lines,
  limit,
  height = 180,
  ariaLabel,
}: {
  lines: { values: readonly number[] }[];
  limit: number;
  height?: number;
  ariaLabel: string;
}) {
  const ref = useCanvas((ctx, w, h) => {
    const pad = { l: 44, r: 6, t: 8, b: 8 };
    const pw = w - pad.l - pad.r;
    const ph = h - pad.t - pad.b;
    const span = Math.max(limit * 2, 1);
    const Y = (v: number) => pad.t + ph / 2 - (Math.max(-span, Math.min(span, v)) / span) * (ph / 2);
    ctx.fillStyle = token('--g-ok-soft', 'rgba(0,200,100,0.08)');
    ctx.fillRect(pad.l, Y(limit), pw, Y(-limit) - Y(limit));
    ctx.strokeStyle = token('--g-line2', 'rgba(127,127,127,0.25)');
    ctx.lineWidth = 1;
    ctx.fillStyle = token('--g-text-3', '#8a8f9c');
    ctx.font = `11px ${token('--g-mono', 'monospace')}`;
    ctx.textAlign = 'right';
    for (const v of [limit, 0, -limit]) {
      ctx.setLineDash(v === 0 ? [] : [3, 5]);
      ctx.beginPath();
      ctx.moveTo(pad.l, Y(v));
      ctx.lineTo(pad.l + pw, Y(v));
      ctx.stroke();
      ctx.fillText(`${v > 0 ? '+' : ''}${v} ms`, pad.l - 6, Y(v) + 4);
    }
    ctx.setLineDash([]);
    ctx.lineWidth = 2;
    lines.forEach((line, i) => {
      const n = line.values.length;
      if (n < 2) return;
      ctx.strokeStyle = paint(seriesVar(i));
      ctx.beginPath();
      line.values.forEach((v, k) => {
        const x = pad.l + (k / (n - 1)) * pw;
        if (k === 0) ctx.moveTo(x, Y(v));
        else ctx.lineTo(x, Y(v));
      });
      ctx.stroke();
    });
  }, height);
  return <canvas ref={ref} className="hs-canvas" style={{ height }} role="img" aria-label={ariaLabel} />;
}
