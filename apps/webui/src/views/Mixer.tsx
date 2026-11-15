// How much of what leaves each speaker: volume, balance, the left/right matrix, polarity, mute, solo.
import { Badge } from '@astryxdesign/core/Badge';
import { Card } from '@astryxdesign/core/Card';
import { Heading } from '@astryxdesign/core/Heading';
import { SegmentedControl, SegmentedControlItem } from '@astryxdesign/core/SegmentedControl';
import { Switch } from '@astryxdesign/core/Switch';
import { Text } from '@astryxdesign/core/Text';

import { useHuysync } from '../api/HuysyncContext';
import { outputName, type OutputSettings } from '../api/store';
import { LevelMeter } from '../charts/LevelMeter';
import { GainSlider, LiveSlider, StateDot } from './controls';

const ROUTES = ['stereo', 'left', 'right', 'mono'] as const;

function Strip({ id, o }: { id: string; o: OutputSettings }) {
  const { act, telemetry } = useHuysync();
  const live = telemetry?.devices.find((d) => d.id === id);
  const peaks = live?.meter.peak_db ?? [-120, -120];
  const m = o.matrix;
  const setMatrix = (patch: Partial<typeof m>) => void act('output.set_matrix', { id, ...m, ...patch });
  return (
    <Card padding={4} data-testid={`strip-${id}`}>
      <div className="hs-panel-title">
        <Heading level={4} maxLines={1}>
          {outputName(id, o)}
        </Heading>
        <div className="hs-row">
          {o.role && o.role !== 'full' && <Badge variant="info" label={o.role} />}
          <StateDot state={o.state} />
        </div>
      </div>
      <div style={{ display: 'grid', gap: 6, marginBottom: 12 }}>
        <LevelMeter db={peaks[0] ?? -120} label={`${id} left`} />
        <LevelMeter db={peaks[1] ?? -120} label={`${id} right`} />
      </div>
      <GainSlider label="Volume" gain={o.gain} onSend={(g) => void act('output.set_gain', { id, gain: g })} testId={`gain-${id}`} />
      <LiveSlider
        label="Balance"
        value={o.balance}
        min={-1}
        max={1}
        step={0.05}
        format={(v) => (Math.abs(v) < 0.01 ? 'centre' : v < 0 ? `L ${Math.round(-v * 100)}%` : `R ${Math.round(v * 100)}%`)}
        onSend={(v) => void act('output.set_balance', { id, balance: v })}
      />
      <div style={{ margin: '12px 0' }}>
        <SegmentedControl label="Route" value={o.route} onChange={(v) => void act('output.set_route', { id, route: v as (typeof ROUTES)[number] })}>
          {ROUTES.map((r) => (
            <SegmentedControlItem key={r} value={r} label={r} />
          ))}
        </SegmentedControl>
      </div>
      <Text color="secondary" size="sm">
        Matrix: how much of the source's left and right goes to each side
      </Text>
      <div className="hs-matrix" style={{ marginTop: 6 }}>
        <span />
        <Text size="sm" color="secondary">from L</Text>
        <Text size="sm" color="secondary">from R</Text>
        <Text size="sm">to L</Text>
        <LiveSlider label="L to L" value={m.ll} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ ll: v })} />
        <LiveSlider label="R to L" value={m.lr} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ lr: v })} />
        <Text size="sm">to R</Text>
        <LiveSlider label="L to R" value={m.rl} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ rl: v })} />
        <LiveSlider label="R to R" value={m.rr} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ rr: v })} />
      </div>
      <div className="hs-row" style={{ marginTop: 12, justifyContent: 'space-between' }}>
        <Switch label="Mute" value={o.muted} onChange={(v) => void act('output.mute', { id, muted: v })} />
        <Switch label="Solo" value={o.solo} onChange={(v) => void act('output.solo', { id, solo: v })} />
        <Switch label="Invert" value={o.inverted} onChange={(v) => void act('output.set_polarity', { id, inverted: v })} />
      </div>
    </Card>
  );
}

export function Mixer() {
  const { state } = useHuysync();
  const ids = state?.group.members ?? [];
  if (!state) return null;
  if (!ids.length) return <Text color="secondary">No outputs in the group yet.</Text>;
  return (
    <div className="hs-grid">
      {ids.map((id) => {
        const o = state.outputs[id];
        return o ? <Strip key={id} id={id} o={o} /> : null;
      })}
    </div>
  );
}
