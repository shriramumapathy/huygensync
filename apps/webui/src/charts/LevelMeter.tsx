// A level from -60 dBFS to 0, green to red, with the recent peak marked.
const FLOOR = -60;

export function fraction(db: number): number {
  return Math.min(Math.max((db - FLOOR) / -FLOOR, 0), 1);
}

export function LevelMeter({ db, peak, label }: { db: number; peak?: number; label: string }) {
  const f = fraction(db);
  return (
    <div className="hs-meter" role="meter" aria-label={label} aria-valuemin={FLOOR} aria-valuemax={0} aria-valuenow={Math.round(db)}>
      <div className="fill" style={{ width: `${f * 100}%`, ['--w' as string]: `${f > 0 ? 100 / f : 100}%` }} />
      {peak !== undefined && <div className="hold" style={{ left: `calc(${fraction(peak) * 100}% - 1px)` }} />}
    </div>
  );
}
