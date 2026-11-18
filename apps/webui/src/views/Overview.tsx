// What the group is doing: how far apart the outputs are, what is playing, and each output live.
import { Badge } from '@astryxdesign/core/Badge';
import { Button } from '@astryxdesign/core/Button';
import { Card } from '@astryxdesign/core/Card';
import { Heading } from '@astryxdesign/core/Heading';
import { Text } from '@astryxdesign/core/Text';
import { useEffect, useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';
import { outputName, type TelemetryDevice } from '../api/store';
import { LevelMeter } from '../charts/LevelMeter';
import { Sparkline } from '../charts/Sparkline';
import { Spectrum } from '../charts/Spectrum';
import { GainSlider, ms, StateDot, SYNC_WORDS } from './controls';
import { Wizard } from './Wizard';

function SyncHero() {
  const { telemetry } = useHuysync();
  const sync = telemetry?.group.sync;
  const verdict = sync?.verdict ?? 'idle';
  const tone = verdict === 'in_sync' ? 'success' : verdict === 'acceptable' ? 'warning' : verdict === 'out_of_sync' ? 'error' : 'neutral';
  return (
    <Card padding={5} data-testid="sync-hero">
      <div className="hs-panel-title">
        <Text color="secondary">Sync</Text>
        <Badge variant={tone} label={SYNC_WORDS[verdict] ?? verdict} />
      </div>
      <div className="hs-big">{sync && verdict !== 'idle' ? `${sync.skew_ms.toFixed(2)} ms` : '—'}</div>
      <Text color="secondary">
        {sync && verdict !== 'idle'
          ? `apart · target ${sync.target_ms} ms · ${sync.playing} of ${sync.members} playing · latencies ${sync.basis}`
          : 'no outputs playing'}
      </Text>
    </Card>
  );
}

function SourceCard() {
  const { telemetry, state, call, act } = useHuysync();
  const e = telemetry?.engine;
  const [kinds, setKinds] = useState<{ kind: string; description: string }[]>([]);
  useEffect(() => {
    void call('source.list', {})
      .then((r) => setKinds((r as { kinds?: { kind: string; description: string }[] }).kinds ?? []))
      .catch(() => setKinds([]));
  }, [call]);
  return (
    <Card padding={5} data-testid="source-card">
      <div className="hs-panel-title">
        <Text color="secondary">Source</Text>
        <Badge variant={e?.source_active ? 'success' : 'neutral'} label={e?.source_active ? 'playing' : 'silent'} />
      </div>
      <Heading level={3}>{e?.source || 'Nothing selected'}</Heading>
      <Text color="secondary">
        {`group latency ${ms(e?.group_latency_ms, 0)} · buffer ${ms(e?.ring_fill_ms, 0)}`}
        {e?.lipsync_ms !== undefined ? ` · video players are told ${e.lipsync_ms.toFixed(0)} ms` : ''}
        {state?.source.loudness.enabled && e?.loudness_gain_db !== undefined
          ? ` · loudness ${e.loudness_gain_db > 0 ? '+' : ''}${e.loudness_gain_db.toFixed(1)} dB`
          : ''}
      </Text>
      <div className="hs-row" style={{ marginTop: 10 }}>
        {kinds
          .filter((k) => !['file', 'pipe', 'network', 'capture'].includes(k.kind))
          .map((k) => (
            <Button
              key={k.kind}
              label={k.kind}
              tooltip={k.description}
              size="sm"
              variant={state?.source.kind === k.kind ? 'primary' : 'ghost'}
              data-testid={`source-${k.kind}`}
              clickAction={async () => void (await act('source.select', { kind: k.kind }))}
            />
          ))}
        <Button label="Stop" size="sm" variant="ghost" clickAction={async () => void (await act('source.stop', {}))} />
      </div>
      {(state?.source.mix ?? []).map((m, i) => (
        <GainSlider
          key={`${m.kind}-${i}`}
          label={`${i}: ${m.kind}`}
          gain={m.gain}
          onSend={(g) => void act('source.set_mix_gain', { index: i, gain: g })}
          testId={`mix-${i}`}
        />
      ))}
      {state?.group.scene.current ? (
        <div className="hs-row" style={{ marginTop: 8 }}>
          <Badge variant="info" label={`scene ${state.group.scene.current}${state.group.scene.crossfading ? ' (crossfading)' : ''}`} />
          {state.group.night && <Badge variant="neutral" label="night mode" />}
        </div>
      ) : null}
    </Card>
  );
}

function OutputCard({ d, selected, onSelect }: { d: TelemetryDevice; selected: boolean; onSelect: () => void }) {
  const { state, history } = useHuysync();
  const peak = Math.max(...(d.meter.peak_db ?? [-120]));
  const rms = Math.max(...(d.meter.rms_db ?? [-120]));
  const health = d.health?.rating ?? 'good';
  return (
    <div className="hs-output-card" data-selected={selected} onClick={onSelect} data-testid={`output-${d.id}`}>
      <Card padding={4}>
        <div className="hs-panel-title">
          <Heading level={4} maxLines={1}>
            {outputName(d.id, state?.outputs[d.id] ?? d)}
          </Heading>
          <div className="hs-row">
            {d.battery !== undefined && <Badge variant={d.battery <= 15 ? 'error' : 'neutral'} label={`${d.battery}%`} />}
            <Badge variant={health === 'good' ? 'success' : health === 'fair' ? 'warning' : 'error'} label={health} />
            <StateDot state={d.state} />
          </div>
        </div>
        <LevelMeter db={rms} peak={peak} label={`${d.id} level`} />
        <div style={{ marginTop: 10 }}>
          <Sparkline values={history.get(d.id) ?? []} />
        </div>
        <div className="hs-row hs-muted hs-num" style={{ marginTop: 6, justifyContent: 'space-between' }}>
          <span>{`error ${d.sync_error_ms >= 0 ? '+' : ''}${d.sync_error_ms.toFixed(2)} ms`}</span>
          <span>{`lag ${d.latency_ms.toFixed(0)} ms (${d.latency_source})`}</span>
          <span>{`${d.trim_ppm.toFixed(0)} ppm`}</span>
          <span>{`xruns ${d.xruns}`}</span>
        </div>
      </Card>
    </div>
  );
}

export function Overview() {
  const { telemetry, state } = useHuysync();
  const [selected, setSelected] = useState<string | null>(null);
  // Opened by an empty group, it stays until the user is done: adding the first output must not hide it.
  const [setup, setSetup] = useState(false);
  const empty = !!state && state.group.members.length === 0;
  useEffect(() => {
    if (empty) setSetup(true);
  }, [empty]);
  const devices = telemetry?.devices ?? [];
  if (empty || setup) return <Wizard onDone={empty ? undefined : () => setSetup(false)} />;
  const shown = devices.find((d) => d.id === selected) ?? devices[0];
  return (
    <div className="hs-grid">
      <SyncHero />
      <SourceCard />
      {devices.map((d) => (
        <OutputCard key={d.id} d={d} selected={shown?.id === d.id} onSelect={() => setSelected(d.id)} />
      ))}
      {shown?.spectrum_db && (
        <Card padding={4} className="hs-wide">
          <div className="hs-panel-title">
            <Text color="secondary">{`Spectrum · ${outputName(shown.id, state?.outputs[shown.id])}`}</Text>
          </div>
          <Spectrum db={shown.spectrum_db} ariaLabel={`spectrum of ${shown.id}`} />
        </Card>
      )}
    </div>
  );
}
