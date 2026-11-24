// The hearing check: tones on one output (headphones are best), one ear at a time, getting louder until
// they are heard. The quietest level heard at each frequency becomes a hearing profile: an equaliser the
// daemon keeps apart from the output's own. Not a medical test, and it says so.
import { useCallback, useEffect, useState } from 'react';
import { Button, Card, Heading, SegmentedControl, SegmentedControlItem, Text, TextInput } from '../ui/kit';

import { useHuysync } from '../api/HuysyncContext';

const FREQS = [250, 500, 1000, 2000, 4000, 8000];
const START_DB = -70;
const STEP_DB = 5;
const MAX_DB = -10;
const freq = (i: number): number => freq(i) ?? 1000;

interface Profile {
  name: string;
  points: { hz: number; level_db: number }[];
  bands: { frequency_hz: number; gain_db: number }[];
}

export function HearingCheck() {
  const { call, act, state, telemetry } = useHuysync();
  const outputs = telemetry?.devices ?? [];
  const [output, setOutput] = useState('');
  const [ear, setEar] = useState<'left' | 'right' | 'both'>('both');
  const [step, setStep] = useState(-1); // -1: not started; FREQS.length: done
  const [level, setLevel] = useState(START_DB);
  const [heard, setHeard] = useState<{ hz: number; level_db: number }[]>([]);
  const [name, setName] = useState('');
  const [profiles, setProfiles] = useState<Profile[]>([]);
  const target = output || outputs[0]?.id || '';

  const load = useCallback(async () => {
    try {
      setProfiles(((await call('hearing.list', {})) as { profiles: Profile[] }).profiles);
    } catch {
      setProfiles([]);
    }
  }, [call]);
  useEffect(() => void load(), [load]);

  const play = (hz: number, db: number) => act('hearing.tone', { id: target, hz, level_db: db, ear, ms: 1000 });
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
    const r = await act('hearing.save', { name, points: heard }, `Saved ${name}`);
    if (r !== null) {
      setStep(-1);
      await load();
    }
  };
  if (!state) return null;
  const running = step >= 0 && step < FREQS.length;
  return (
    <Card padding={5} className="hs-wide" data-testid="hearing">
      <Heading level={3}>Hearing check</Heading>
      <Text color="secondary">
        Tones from quiet to loud, one frequency at a time. Where you hear less, the output gets a gentle boost
        (half the difference, 12 dB at most). Use headphones and a quiet room. This is not a medical test.
      </Text>
      <div className="hs-row" style={{ marginTop: 12, gap: 16 }}>
        <SegmentedControl label="Play on" size="sm" value={target} onChange={setOutput}>
          {outputs.map((o) => (
            <SegmentedControlItem key={o.id} value={o.id} label={o.name || o.id} />
          ))}
        </SegmentedControl>
        <SegmentedControl label="Ear" size="sm" value={ear} onChange={(v) => setEar(v as typeof ear)}>
          <SegmentedControlItem value="left" label="Left" />
          <SegmentedControlItem value="right" label="Right" />
          <SegmentedControlItem value="both" label="Both" />
        </SegmentedControl>
      </div>
      {step < 0 && (
        <div style={{ marginTop: 12 }}>
          <Button label="Start the check" variant="primary" singleFlight isDisabled={!target} clickAction={async () => start()} data-testid="hearing-start" />
        </div>
      )}
      {running && (
        <div style={{ marginTop: 12 }} data-testid="hearing-step">
          <Text>{`${freq(step) >= 1000 ? `${freq(step) / 1000} kHz` : `${freq(step)} Hz`} · tone at ${level} dB · ${step + 1} of ${FREQS.length}`}</Text>
          <div className="hs-row" style={{ marginTop: 8 }}>
            <Button label="I heard it" variant="primary" clickAction={async () => yes()} />
            <Button label="Not yet" variant="secondary" clickAction={async () => notYet()} />
            <Button label="Play again" variant="ghost" clickAction={async () => void play(freq(step), level)} />
          </div>
        </div>
      )}
      {step >= FREQS.length && (
        <div className="hs-row" style={{ marginTop: 12 }}>
          <TextInput label="Name" value={name} onChange={setName} placeholder="e.g. Dad, left ear" />
          <Button label="Save" variant="primary" isDisabled={!name.trim()} clickAction={save} />
        </div>
      )}
      {profiles.length > 0 && (
        <div style={{ marginTop: 16 }}>
          <span className="g-label">Saved</span>
          {profiles.map((p) => (
            <div key={p.name} className="hs-row" style={{ justifyContent: 'space-between', marginTop: 6 }}>
              <span>
                <span style={{ fontWeight: 600 }}>{p.name}</span>
                <span className="g-label">{` ${p.bands.length ? p.bands.map((b) => `${b.frequency_hz} Hz +${b.gain_db.toFixed(1)} dB`).join(', ') : 'no boost needed'}`}</span>
              </span>
              <Button label={`Use on ${outputs.find((o) => o.id === target)?.name ?? 'output'}`} size="sm" variant="secondary" isDisabled={!target}
                clickAction={async () => void (await act('output.set_hearing', { id: target, profile: p.name }, `${p.name} on`))} />
            </div>
          ))}
          <div style={{ marginTop: 8 }}>
            <Button label="No profile on this output" size="sm" variant="ghost" isDisabled={!target}
              clickAction={async () => void (await act('output.set_hearing', { id: target, off: true }, 'Hearing profile off'))} />
          </div>
        </div>
      )}
    </Card>
  );
}
