// Frequency responses on a logarithmic axis: an equaliser, a measured room, before and after.
import { F_MAX, F_MIN, GRID_HZ, hzLabel, xOfHz, yOfDb } from './scale';
import { paint, token, useCanvas } from './useCanvas';

export interface Series {
  hz: readonly number[];
  db: readonly number[];
  color: string;
  label: string;
  dashed?: boolean;
  fill?: boolean;
}

interface Props {
  series: Series[];
  top: number;
  bottom: number;
  height?: number;
  marks?: { hz: number; db: number; active?: boolean }[];
  onPick?: (hz: number) => void;
  ariaLabel: string;
}

export function Curve({ series, top, bottom, height = 220, marks = [], ariaLabel }: Props) {
  const ref = useCanvas((ctx, w, h) => {
    const pad = { l: 34, r: 8, t: 8, b: 18 };
    const pw = w - pad.l - pad.r;
    const ph = h - pad.t - pad.b;
    const X = (hz: number) => pad.l + xOfHz(hz, pw, F_MIN, F_MAX);
    const Y = (db: number) => pad.t + yOfDb(db, ph, top, bottom);
    const grid = token('--g-line2', 'rgba(127,127,127,0.25)');
    const text = token('--g-text-3', '#8a8f9c');
    ctx.font = `11px ${token('--g-mono', 'monospace')}`;
    ctx.lineWidth = 1;
    ctx.strokeStyle = grid;
    ctx.fillStyle = text;
    for (const hz of GRID_HZ) {
      ctx.beginPath();
      ctx.moveTo(X(hz), pad.t);
      ctx.lineTo(X(hz), pad.t + ph);
      ctx.stroke();
      ctx.textAlign = 'center';
      ctx.fillText(hzLabel(hz), X(hz), h - 4);
    }
    const step = top - bottom > 36 ? 12 : 6;
    for (let db = Math.ceil(bottom / step) * step; db <= top; db += step) {
      ctx.globalAlpha = db === 0 ? 1 : 0.6;
      ctx.beginPath();
      ctx.moveTo(pad.l, Y(db));
      ctx.lineTo(pad.l + pw, Y(db));
      ctx.stroke();
      ctx.globalAlpha = 1;
      ctx.textAlign = 'right';
      ctx.fillText(`${db > 0 ? '+' : ''}${db}`, pad.l - 6, Y(db) + 4);
    }
    for (const s of series) {
      if (!s.hz.length) continue;
      ctx.beginPath();
      s.hz.forEach((hz, i) => {
        const x = X(hz);
        const y = Y(s.db[i] ?? 0);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      });
      ctx.setLineDash(s.dashed ? [5, 4] : []);
      ctx.lineWidth = 2;
      const color = paint(s.color);
      ctx.strokeStyle = color;
      ctx.stroke();
      if (s.fill) {
        ctx.lineTo(X(s.hz[s.hz.length - 1] ?? F_MAX), Y(0));
        ctx.lineTo(X(s.hz[0] ?? F_MIN), Y(0));
        ctx.closePath();
        ctx.globalAlpha = 0.12;
        ctx.fillStyle = color;
        ctx.fill();
        ctx.globalAlpha = 1;
      }
    }
    ctx.setLineDash([]);
    for (const m of marks) {
      ctx.beginPath();
      ctx.arc(X(m.hz), Y(m.db), m.active ? 6 : 4, 0, Math.PI * 2);
      ctx.fillStyle = m.active ? token('--g-accent', '#7fa6ff') : token('--g-raised', '#222');
      ctx.strokeStyle = m.active ? token('--g-text', '#fff') : token('--g-text-2', '#aaa');
      ctx.lineWidth = 2;
      ctx.fill();
      ctx.stroke();
    }
  }, height);
  return <canvas ref={ref} className="hs-canvas" style={{ height }} role="img" aria-label={ariaLabel} />;
}
