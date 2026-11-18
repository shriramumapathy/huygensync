// Frequency control: the equaliser of one output or of the whole group, drawn as it will sound (the
// output's crossover and the group's equaliser included), with presets, A/B and a crossover per output.
import { Button } from '@astryxdesign/core/Button';
import { Card } from '@astryxdesign/core/Card';
import { Heading } from '@astryxdesign/core/Heading';
import { SegmentedControl, SegmentedControlItem } from '@astryxdesign/core/SegmentedControl';
import { Switch } from '@astryxdesign/core/Switch';
import { Text } from '@astryxdesign/core/Text';
import { useEffect, useMemo, useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';
import { LayoutCard } from './Layout';
import { outputName } from '../api/store';
import { Curve } from '../charts/Curve';
import { crossoverDb, eqDb, logSpaced, type Band, type BandType, type Crossover } from '../dsp/eq';
import { LiveSlider } from './controls';

const GROUP = '__group__';
const HZ = logSpaced(20, 20000, 240);
// Named as a mixing desk names them: a low-pass filter cuts the highs.
const TYPES: { value: BandType; label: string }[] = [
  { value: 'peaking', label: 'Bell' },
  { value: 'low_shelf', label: 'Low shelf' },
  { value: 'high_shelf', label: 'High shelf' },
  { value: 'high_pass', label: 'Low cut' },
  { value: 'low_pass', label: 'High cut' },
];
const ROLES = ['full', 'left', 'right', 'centre', 'sub'] as const;

function BandRow({ band, onChange, onRemove, index }: { band: Band; onChange: (b: Band) => void; onRemove: () => void; index: number }) {
  const hasGain = band.type !== 'low_pass' && band.type !== 'high_pass';
  return (
    <Card padding={3} data-testid={`band-${index}`}>
      <div className="hs-panel-title">
        <Heading level={5}>{`Band ${index + 1}`}</Heading>
        <Button label="Remove" variant="ghost" size="sm" onClick={onRemove} />
      </div>
      <div style={{ marginBottom: 8 }}>
        <SegmentedControl label={`Band ${index + 1} type`} size="sm" layout="fill" value={band.type} onChange={(t) => onChange({ ...band, type: t as BandType })}>
          {TYPES.map((t) => (
            <SegmentedControlItem key={t.value} value={t.value} label={t.label} />
          ))}
        </SegmentedControl>
      </div>
      <LiveSlider
        label="Frequency"
        value={Math.log10(band.frequency_hz)}
        min={Math.log10(20)}
        max={Math.log10(20000)}
        step={0.005}
        format={(v) => `${Math.round(10 ** v)} Hz`}
        onSend={(v) => onChange({ ...band, frequency_hz: Math.round(10 ** v) })}
      />
      {hasGain && (
        <LiveSlider label="Gain" value={band.gain_db ?? 0} min={-24} max={12} step={0.5} format={(v) => `${v > 0 ? '+' : ''}${v.toFixed(1)} dB`} onSend={(v) => onChange({ ...band, gain_db: v })} />
      )}
      <LiveSlider label="Width (Q)" value={band.q} min={0.1} max={10} step={0.05} format={(v) => v.toFixed(2)} onSend={(v) => onChange({ ...band, q: v })} />
    </Card>
  );
}

export function Equalizer() {
  const { state, act, call } = useHuysync();
  const ids = state?.group.members ?? [];
  const [target, setTarget] = useState<string>(GROUP);
  const [presets, setPresets] = useState<{ name: string; about: string }[]>([]);
  useEffect(() => {
    void call('eq.presets', {}).then((r) => setPresets((r as { presets: { name: string; about: string }[] }).presets));
  }, [call]);
  const isGroup = target === GROUP || !state?.outputs[target];
  const out = isGroup ? undefined : state?.outputs[target];
  const groupEq = state?.group.eq;
  const bands: Band[] = useMemo(() => (isGroup ? groupEq?.bands : out?.eq) ?? [], [isGroup, groupEq, out]);
  const bypass = isGroup ? !!groupEq?.bypass : !!out?.eq_bypass;
  const crossover: Crossover | undefined = out?.crossover;

  const curve = useMemo(() => {
    const own = HZ.map((f) => eqDb(bypass ? [] : bands, f));
    const total = HZ.map((f, i) => (own[i] ?? 0) + (isGroup ? 0 : crossoverDb(crossover, f) + (groupEq?.bypass ? 0 : eqDb(groupEq?.bands ?? [], f))));
    return { own, total };
  }, [bands, bypass, isGroup, crossover, groupEq]);

  const send = (next: Band[]) => {
    if (isGroup) void act('group.set_eq', { bands: next });
    else void act('output.set_eq', { id: target, bands: next });
  };
  const preset = (name: string) => {
    if (isGroup) void act('group.set_eq', { preset: name as never });
    else void act('output.set_eq_preset', { id: target, preset: name as never });
  };

  return (
    <div className="hs-grid">
      <Card padding={5} className="hs-wide">
        <div className="hs-panel-title">
          <SegmentedControl label="Equaliser of" value={isGroup ? GROUP : target} onChange={setTarget}>
            <SegmentedControlItem value={GROUP} label="Whole group" />
            {ids.map((id) => (
              <SegmentedControlItem key={id} value={id} label={outputName(id, state?.outputs[id])} />
            ))}
          </SegmentedControl>
          <Switch
            label="Compare: equaliser off"
            value={bypass}
            onChange={(v) => {
              if (isGroup) void act('group.set_eq', { bypass: v });
              else void act('output.bypass_eq', { id: target, bypass: v });
            }}
          />
        </div>
        <Curve
          ariaLabel="equaliser response"
          top={18}
          bottom={-30}
          height={260}
          series={[
            ...(isGroup ? [] : [{ hz: HZ, db: curve.total, color: '#22d3ee', label: 'as it plays', dashed: true }]),
            { hz: HZ, db: curve.own, color: '#7c5cff', label: 'this equaliser', fill: true },
          ]}
          marks={bands.map((b) => ({ hz: b.frequency_hz, db: eqDb(bypass ? [] : bands, b.frequency_hz) }))}
        />
        <div className="hs-row" style={{ marginTop: 12 }}>
          {presets.map((p) => (
            <Button key={p.name} label={p.name.replace('_', ' ')} tooltip={p.about} size="sm" variant="secondary" onClick={() => preset(p.name)} />
          ))}
          <Button
            label="Add band"
            size="sm"
            variant="primary"
            isDisabled={bands.length >= 10}
            onClick={() => send([...bands, { type: 'peaking', frequency_hz: 1000, q: 1, gain_db: 0 }])}
            data-testid="add-band"
          />
        </div>
      </Card>
      {bands.map((b, i) => (
        <BandRow
          key={i}
          index={i}
          band={b}
          onChange={(nb) => send(bands.map((x, j) => (j === i ? nb : x)))}
          onRemove={() => send(bands.filter((_, j) => j !== i))}
        />
      ))}
      {isGroup && <LayoutCard />}
      {!isGroup && ids.length > 1 && (
        <Card padding={4} data-testid="copy-eq">
          <Heading level={4}>Copy this equaliser</Heading>
          <Text color="secondary" size="sm">
            Gives another output these same bands.
          </Text>
          <div className="hs-row" style={{ marginTop: 8 }}>
            {ids
              .filter((id) => id !== target)
              .map((id) => (
                <Button
                  key={id}
                  label={`to ${outputName(id, state?.outputs[id])}`}
                  size="sm"
                  variant="secondary"
                  clickAction={async () => void (await act('output.copy_eq', { from: target, to: id }, `copied to ${id}`))}
                />
              ))}
          </div>
        </Card>
      )}
      {!isGroup && out && (
        <Card padding={4}>
          <Heading level={4}>Crossover and role</Heading>
          <Text color="secondary" size="sm">
            A sub plays only the lows; the others then leave them out.
          </Text>
          <div style={{ margin: '10px 0' }}>
            <SegmentedControl label="Role" value={out.role ?? 'full'} onChange={(r) => void act('output.set_role', { id: target, role: r as (typeof ROLES)[number] })}>
              {ROLES.map((r) => (
                <SegmentedControlItem key={r} value={r} label={r} />
              ))}
            </SegmentedControl>
          </div>
          <LiveSlider
            label="High-pass (0: off)"
            value={crossover?.high_pass_hz ?? 0}
            min={0}
            max={500}
            step={5}
            format={(v) => (v === 0 ? 'off' : `${v} Hz`)}
            onSend={(v) => void act('output.set_crossover', { id: target, high_pass_hz: v })}
          />
          <LiveSlider
            label="Low-pass (0: off)"
            value={crossover?.low_pass_hz ?? 0}
            min={0}
            max={500}
            step={5}
            format={(v) => (v === 0 ? 'off' : `${v} Hz`)}
            onSend={(v) => void act('output.set_crossover', { id: target, low_pass_hz: v })}
          />
        </Card>
      )}
    </div>
  );
}
