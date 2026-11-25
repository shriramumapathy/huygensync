// The hearing check: tones on one output (headphones are best), one ear at a time, getting louder until
// they are heard. The quietest level heard at each frequency becomes a hearing profile: an equaliser the
// daemon keeps apart from the output's own. Not a medical test, and it says so.
//
// Beside the controls, an audiogram draws the check as it goes: the frequency being played pulses in its
// column at the level it is playing, each answer lands as a mark (audiologists' own: O for the right ear,
// X for the left, a triangle for both) and the marks join into the line of what you hear. A saved profile
// is drawn the same way, with the boost it gives under it.
import { useCallback, useEffect, useState } from "react";
import { Button, SegmentedControl, SegmentedControlItem, Text, TextInput } from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";

const FREQS = [250, 500, 1000, 2000, 4000, 8000];
const START_DB = -70;
const STEP_DB = 5;
const MAX_DB = -10;
// It called itself before (freq(i) ?? 1000), so starting the check overflowed the stack.
const freq = (i: number): number => FREQS[i] ?? 1000;
const hzText = (hz: number) => (hz >= 1000 ? `${hz / 1000} kHz` : `${hz} Hz`);

interface Profile {
  name: string;
  points: { hz: number; level_db: number }[];
  bands: { frequency_hz: number; gain_db: number }[];
}
type Ear = "left" | "right" | "both";

// The chart: frequency across (one column per tone), level down the side, quiet at the top as on an
// audiogram, so a line lower down means hearing less.
const W = 300;
const H = 200;
const PAD = { l: 34, r: 12, t: 14, b: 26 };
const LO = -75;
const HI = -5;
const COL = (W - PAD.l - PAD.r) / FREQS.length;
const cx = (i: number) => PAD.l + COL * (i + 0.5);
const cy = (db: number) => PAD.t + ((Math.min(HI, Math.max(LO, db)) - LO) / (HI - LO)) * (H - PAD.t - PAD.b);

function Mark({ x, y, ear }: { x: number; y: number; ear: Ear }) {
  if (ear === "right") return <circle className="g-ag-mark" cx={x} cy={y} r="5" />;
  if (ear === "left")
    return <path className="g-ag-mark" d={`M${x - 4.5},${y - 4.5}L${x + 4.5},${y + 4.5}M${x + 4.5},${y - 4.5}L${x - 4.5},${y + 4.5}`} />;
  return <path className="g-ag-mark" d={`M${x},${y - 5.5}L${x + 5},${y + 4}L${x - 5},${y + 4}Z`} />;
}

function Audiogram({
  heard,
  ear,
  playing,
  boost,
}: {
  heard: { hz: number; level_db: number }[];
  ear: Ear;
  playing: { i: number; db: number } | null;
  boost?: { frequency_hz: number; gain_db: number }[];
}) {
  const pts = heard
    .map((p) => ({ i: FREQS.indexOf(p.hz), db: p.level_db }))
    .filter((p) => p.i >= 0)
    .map((p) => ({ x: cx(p.i), y: cy(p.db) }));
  return (
    <svg
      className="g-ag"
      viewBox={`0 0 ${W} ${H}`}
      role="img"
      aria-label={
        heard.length
          ? `Heard: ${heard.map((p) => `${hzText(p.hz)} at ${p.level_db} dB`).join(", ")}`
          : "The audiogram fills in as you answer"
      }
      data-testid="audiogram"
    >
      {[-70, -50, -30, -10].map((db) => (
        <g key={db}>
          <line className="g-ag-grid" x1={PAD.l} x2={W - PAD.r} y1={cy(db)} y2={cy(db)} />
          <text className="g-ag-axis" x={PAD.l - 6} y={cy(db) + 3} textAnchor="end">
            {db}
          </text>
        </g>
      ))}
      <text className="g-ag-axis g-ag-side" x={PAD.l - 6} y={PAD.t - 4} textAnchor="end">
        quiet
      </text>
      <text className="g-ag-axis g-ag-side" x={PAD.l - 6} y={H - 4} textAnchor="end">
        loud
      </text>
      {FREQS.map((hz, i) => (
        <g key={hz}>
          <rect
            className="g-ag-col"
            data-on={playing?.i === i || undefined}
            x={cx(i) - COL / 2 + 2}
            y={PAD.t}
            width={COL - 4}
            height={H - PAD.t - PAD.b}
            rx="6"
          />
          <text className="g-ag-axis" x={cx(i)} y={H - 8} textAnchor="middle">
            {hz >= 1000 ? `${hz / 1000}k` : hz}
          </text>
        </g>
      ))}
      {boost?.map((b) => {
        const i = FREQS.indexOf(b.frequency_hz);
        if (i < 0 || b.gain_db <= 0) return null;
        const h = (Math.min(12, b.gain_db) / 12) * 40;
        return <rect key={b.frequency_hz} className="g-ag-boost" x={cx(i) - 7} y={H - PAD.b - h} width="14" height={h} rx="3" />;
      })}
      {pts.length > 1 && <polyline className="g-ag-line" points={pts.map((p) => `${p.x},${p.y}`).join(" ")} />}
      {pts.map((p, i) => (
        <Mark key={i} x={p.x} y={p.y} ear={ear} />
      ))}
      {playing && (
        <g className="g-ag-now" style={{ transform: `translate(${cx(playing.i)}px, ${cy(playing.db)}px)` }}>
          <circle className="g-ag-wave" r="6" />
          <circle className="g-ag-wave g-ag-wave2" r="6" />
          <circle className="g-ag-dot" r="4" />
        </g>
      )}
    </svg>
  );
}

export function HearingCheck() {
  const { call, act, state, telemetry } = useHuysync();
  const outputs = telemetry?.devices ?? [];
  const [output, setOutput] = useState("");
  const [ear, setEar] = useState<Ear>("both");
  const [step, setStep] = useState(-1); // -1: not started; FREQS.length: done
  const [level, setLevel] = useState(START_DB);
  const [heard, setHeard] = useState<{ hz: number; level_db: number }[]>([]);
  const [name, setName] = useState("");
  const [profiles, setProfiles] = useState<Profile[]>([]);
  const [shown, setShown] = useState<string>("");
  const target = output || outputs[0]?.id || "";

  const load = useCallback(async () => {
    try {
      setProfiles(((await call("hearing.list", {})) as { profiles: Profile[] }).profiles);
    } catch {
      setProfiles([]);
    }
  }, [call]);
  useEffect(() => void load(), [load]);

  const play = (hz: number, db: number) => act("hearing.tone", { id: target, hz, level_db: db, ear, ms: 1000 });
  const start = () => {
    setHeard([]);
    setLevel(START_DB);
    setStep(0);
    void play(freq(0), START_DB);
  };
  const yes = () => {
    const next = [...heard, { hz: freq(step), level_db: level }];
    setHeard(next);
    setLevel(START_DB);
    setStep(step + 1);
    if (step + 1 < FREQS.length) void play(freq(step + 1), START_DB);
  };
  const notYet = () => {
    if (level + STEP_DB > MAX_DB) {
      yes(); // never heard at the loudest step: recorded at that level, the boost is capped anyway
      return;
    }
    setLevel(level + STEP_DB);
    void play(freq(step), level + STEP_DB);
  };
  const save = async () => {
    const r = await act("hearing.save", { name, points: heard }, `Saved ${name}`);
    if (r !== null) {
      setStep(-1);
      setShown(name);
      await load();
    }
  };
  if (!state) return null;
  const running = step >= 0 && step < FREQS.length;
  const saved = profiles.find((p) => p.name === shown) ?? (step < 0 ? profiles[0] : undefined);
  const chart = step >= 0 ? heard : (saved?.points ?? []);
  const targetName = outputs.find((o) => o.id === target)?.name ?? "output";
  return (
    <section className="g-card g-stage-card" aria-labelledby="hearing-h" data-testid="hearing">
      <div className="g-stage-ctl">
        <div className="g-stage-head">
          <h3 className="g-h g-h3" id="hearing-h">
            Hearing check
          </h3>
        </div>
        <Text color="secondary" size="sm">
          Tones from quiet to loud, one frequency at a time. Where you hear less, the output gets a gentle boost
          (half the difference, 12 dB at most). Use headphones and a quiet room. This is not a medical test.
        </Text>
        <div className="g-stage-row">
          <SegmentedControl label="Play on" size="sm" value={target} onChange={setOutput}>
            {outputs.map((o) => (
              <SegmentedControlItem key={o.id} value={o.id} label={o.name || o.id} />
            ))}
          </SegmentedControl>
          <SegmentedControl label="Ear" size="sm" value={ear} onChange={(v) => setEar(v as Ear)}>
            <SegmentedControlItem value="left" label="Left" />
            <SegmentedControlItem value="right" label="Right" />
            <SegmentedControlItem value="both" label="Both" />
          </SegmentedControl>
        </div>
        {step < 0 && (
          <div className="g-stage-actions">
            <Button
              label="Start the check"
              variant="primary"
              singleFlight
              isDisabled={!target}
              clickAction={async () => start()}
              data-testid="hearing-start"
            />
          </div>
        )}
        {running && (
          <div className="g-hear-step" data-testid="hearing-step">
            <div className="g-hear-now">
              <span className="g-hear-hz">{hzText(freq(step))}</span>
              <span className="g-c-tertiary">{`tone at ${level} dB · ${step + 1} of ${FREQS.length}`}</span>
            </div>
            <div className="g-hear-dots" aria-hidden="true">
              {FREQS.map((hz, i) => (
                <i key={hz} data-state={i < step ? "done" : i === step ? "now" : undefined} />
              ))}
            </div>
            <div className="g-stage-actions">
              <Button label="I heard it" variant="primary" clickAction={async () => yes()} data-testid="hearing-yes" />
              <Button label="Not yet" variant="secondary" clickAction={async () => notYet()} />
              <Button label="Play again" variant="ghost" clickAction={async () => void play(freq(step), level)} />
            </div>
          </div>
        )}
        {step >= FREQS.length && (
          <div className="g-stage-row g-stage-actions">
            <TextInput label="Name" value={name} onChange={setName} placeholder="e.g. Dad, left ear" />
            <Button label="Save" variant="primary" isDisabled={!name.trim()} clickAction={save} />
          </div>
        )}
        {profiles.length > 0 && step < 0 && (
          <div className="g-hear-saved">
            <span className="g-label">Saved</span>
            {profiles.map((p) => (
              <div key={p.name} className="g-hear-profile">
                <button
                  type="button"
                  className="g-hear-pick"
                  onClick={() => setShown(p.name)}
                  aria-pressed={saved?.name === p.name}
                >
                  <span className="g-hear-pname">{p.name}</span>
                  <span className="g-c-tertiary g-s-sm">
                    {p.bands.length
                      ? p.bands.map((b) => `${hzText(b.frequency_hz)} +${b.gain_db.toFixed(1)} dB`).join(", ")
                      : "no boost needed"}
                  </span>
                </button>
                <Button
                  label={`Use on ${targetName}`}
                  size="sm"
                  variant="secondary"
                  isDisabled={!target}
                  clickAction={async () =>
                    void (await act("output.set_hearing", { id: target, profile: p.name }, `${p.name} on ${targetName}`))
                  }
                />
              </div>
            ))}
            <Button
              label={`No profile on ${targetName}`}
              size="sm"
              variant="ghost"
              isDisabled={!target}
              clickAction={async () => void (await act("output.set_hearing", { id: target, off: true }, "Hearing profile off"))}
            />
          </div>
        )}
      </div>
      <div className="g-stage">
        <Audiogram
          heard={chart}
          ear={ear}
          playing={running ? { i: step, db: level } : null}
          boost={step < 0 ? saved?.bands : undefined}
        />
        <span className="g-stage-caption">
          {running
            ? "Listening for the pulsing tone"
            : step >= FREQS.length
              ? "What you heard, ready to save"
              : saved
                ? `${saved.name}: what was heard, and the boost under it`
                : "Your answers are drawn here as you go"}
        </span>
      </div>
    </section>
  );
}
