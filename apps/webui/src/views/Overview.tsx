// What the group is doing, function first: the figures that matter in one strip, every output's sync
// error on one chart, what is playing, and the outputs as a table you can act on row by row.
import { useEffect, useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';
import { outputName, type TelemetryDevice } from '../api/store';
import { LevelMeter } from '../charts/LevelMeter';
import { Spectrum } from '../charts/Spectrum';
import { SyncChart } from '../charts/SyncChart';
import { Badge, Button, Card, Heading, Text } from '../ui/kit';
import { seriesVar } from '../ui/themes';
import { GainSlider, StateLabel, SYNC_WORDS } from './controls';
import { Wizard } from './Wizard';

function Figures() {
  const { telemetry, state } = useHuysync();
  const sync = telemetry?.group.sync;
  const e = telemetry?.engine;
  const verdict = sync?.verdict ?? 'idle';
  const tone = verdict === 'in_sync' ? 'success' : verdict === 'acceptable' ? 'warning' : verdict === 'out_of_sync' ? 'error' : 'neutral';
  const live = sync && verdict !== 'idle';
  return (
    <Card padding={0} data-testid="sync-hero">
      <div className="g-kpis">
        <div className="g-kpi">
          <span className="g-label">Apart, worst pair</span>
          <span className="g-kpi-value">
            {live ? sync.skew_ms.toFixed(2) : '—'}
            <span className="g-kpi-unit">ms</span>
          </span>
          <span className={`g-state g-v-${tone}`}>
            {`${SYNC_WORDS[verdict] ?? verdict}${live ? ` · ${sync.basis}` : ''}`}
          </span>
        </div>
        <div className="g-kpi">
          <span className="g-label">Group latency</span>
          <span className="g-kpi-value">
            {e ? e.group_latency_ms.toFixed(0) : '—'}
            <span className="g-kpi-unit">ms</span>
          </span>
          <span className="g-c-secondary g-s-sm">{`${state?.engine.latency_mode ?? ''} mode · buffer ${e ? e.ring_fill_ms.toFixed(0) : '–'} ms`}</span>
        </div>
        <div className="g-kpi">
          <span className="g-label">Video is told</span>
          <span className="g-kpi-value">
            {e?.lipsync_ms !== undefined ? e.lipsync_ms.toFixed(0) : '—'}
            <span className="g-kpi-unit">ms</span>
          </span>
          <span className="g-c-secondary g-s-sm">{e?.lipsync_ms !== undefined ? `video players are told ${e.lipsync_ms.toFixed(0)} ms` : 'lip-sync'}</span>
        </div>
        <div className="g-kpi">
          <span className="g-label">Source drift</span>
          <span className="g-kpi-value">
            {e ? `${e.ingest_trim_ppm > 0 ? '+' : ''}${e.ingest_trim_ppm.toFixed(0)}` : '—'}
            <span className="g-kpi-unit">ppm</span>
          </span>
          <span className="g-c-secondary g-s-sm">{live ? `${sync.playing} of ${sync.members} playing · target ${sync.target_ms} ms` : 'nothing playing'}</span>
        </div>
      </div>
    </Card>
  );
}

function SyncPanel({ devices }: { devices: TelemetryDevice[] }) {
  const { telemetry, history, state } = useHuysync();
  const target = telemetry?.group.sync?.target_ms ?? 10;
  return (
    <Card padding={4}>
      <div className="hs-panel-title">
        <Heading level={4}>Sync error per output</Heading>
        <div className="hs-row" style={{ gap: 14 }}>
          {devices.map((d, i) => (
            <span key={d.id} className="g-legend">
              <i style={{ background: seriesVar(i) }} />
              {outputName(d.id, state?.outputs[d.id] ?? d)}
            </span>
          ))}
        </div>
      </div>
      <SyncChart
        lines={devices.map((d) => ({ values: history.get(d.id) ?? [] }))}
        limit={Math.max(1, Math.round(target / 2))}
        ariaLabel="sync error of each output over the last seconds"
      />
    </Card>
  );
}

function Source() {
  const { telemetry, state, call, act } = useHuysync();
  const e = telemetry?.engine;
  const [kinds, setKinds] = useState<{ kind: string; description: string }[]>([]);
  useEffect(() => {
    void call('source.list', {})
      .then((r) => setKinds((r as { kinds?: { kind: string; description: string }[] }).kinds ?? []))
      .catch(() => setKinds([]));
  }, [call]);
  return (
    <Card padding={4} data-testid="source-card">
      <div className="hs-panel-title">
        <span className="g-label">Playing</span>
        <Badge variant={e?.source_active ? 'success' : 'neutral'} label={e?.source_active ? 'playing' : 'silent'} />
      </div>
      <Heading level={3}>{e?.source || 'Nothing selected'}</Heading>
      <Text color="secondary" size="sm">
        {[
          state?.group.scene.current ? `scene ${state.group.scene.current}${state.group.scene.crossfading ? ' (crossfading)' : ''}` : null,
          state?.group.night ? 'night mode' : null,
          state?.source.loudness.enabled && e?.loudness_gain_db !== undefined
            ? `loudness ${e.loudness_gain_db > 0 ? '+' : ''}${e.loudness_gain_db.toFixed(1)} dB`
            : null,
        ]
          .filter(Boolean)
          .join(' · ') || 'no scene · night mode off'}
      </Text>
      <div className="hs-row" style={{ gap: 6 }}>
        {kinds
          .filter((k) => !['file', 'pipe', 'network', 'capture'].includes(k.kind))
          .map((k) => (
            <Button
              key={k.kind}
              label={k.kind}
              tooltip={k.description}
              size="sm"
              variant={state?.source.kind === k.kind ? 'primary' : 'secondary'}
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
    </Card>
  );
}

function OutputRow({ d, index, selected, onSelect }: { d: TelemetryDevice; index: number; selected: boolean; onSelect: () => void }) {
  const { state, act } = useHuysync();
  const o = state?.outputs[d.id];
  const peaks = d.meter.peak_db ?? [-120, -120];
  const kind = [d.latency_source, d.battery !== undefined ? `battery ${d.battery} %${d.battery_minutes_left !== undefined ? `, about ${d.battery_minutes_left} min` : ''}` : null].filter(Boolean).join(' · ');
  const err = d.sync_error_ms;
  return (
    <tr data-testid={`output-${d.id}`} data-selected={selected} onClick={onSelect}>
      <td>
        <StateLabel state={d.state} />
      </td>
      <td>
        <div className="hs-row" style={{ gap: 12, flexWrap: 'nowrap' }}>
          <span className="g-series" style={{ background: seriesVar(index) }} />
          <span style={{ display: 'flex', flexDirection: 'column', minWidth: 0 }}>
            <span style={{ fontWeight: 600, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{outputName(d.id, o ?? d)}</span>
            <span className="g-label">{kind}</span>
          </span>
        </div>
      </td>
      <td className="g-right g-num">{`${d.latency_ms.toFixed(0)} ms`}</td>
      <td className="g-right g-num" style={{ color: Math.abs(err) > 2 ? 'var(--g-warn)' : undefined }}>{`${err >= 0 ? '+' : ''}${err.toFixed(2)} ms`}</td>
      <td className="g-right g-num g-c-secondary">{`${d.trim_ppm > 0 ? '+' : ''}${d.trim_ppm.toFixed(0)} ppm`}</td>
      <td>
        <div className="g-meters">
          <LevelMeter db={peaks[0] ?? -120} label={`${d.id} left`} />
          <LevelMeter db={peaks[1] ?? -120} label={`${d.id} right`} />
        </div>
      </td>
      <td style={{ minWidth: 220 }} onClick={(e) => e.stopPropagation()}>
        {o && <GainSlider label={`Volume of ${outputName(d.id, o)}`} gain={o.gain} inline onSend={(g) => void act('output.set_gain', { id: d.id, gain: g })} />}
      </td>
      <td className="g-right" onClick={(e) => e.stopPropagation()}>
        {o && (
          <div className="hs-row" style={{ gap: 6, justifyContent: 'flex-end', flexWrap: 'nowrap' }}>
            <button type="button" className="g-toggle" aria-pressed={o.muted} aria-label={`Mute ${outputName(d.id, o)}`} onClick={() => void act('output.mute', { id: d.id, muted: !o.muted })}>
              M
            </button>
            <button type="button" className="g-toggle" aria-pressed={o.solo} aria-label={`Solo ${outputName(d.id, o)}`} onClick={() => void act('output.solo', { id: d.id, solo: !o.solo })}>
              S
            </button>
          </div>
        )}
      </td>
    </tr>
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
    <>
      <Figures />
      <div className="g-two">
        <SyncPanel devices={devices} />
        <Source />
      </div>
      <Card padding={0}>
        <div className="g-scroll">
          <table className="g-table" style={{ minWidth: 900 }}>
            <thead>
              <tr>
                <th>State</th>
                <th>Output</th>
                <th className="g-right">Lag</th>
                <th className="g-right">Error</th>
                <th className="g-right">Drift</th>
                <th>Level</th>
                <th>Volume</th>
                <th className="g-right">Mute · solo</th>
              </tr>
            </thead>
            <tbody>
              {devices.map((d, i) => (
                <OutputRow key={d.id} d={d} index={i} selected={shown?.id === d.id} onSelect={() => setSelected(d.id)} />
              ))}
            </tbody>
          </table>
        </div>
      </Card>
      {shown?.spectrum_db && (
        <Card padding={4}>
          <div className="hs-panel-title">
            <Heading level={4}>{`Spectrum · ${outputName(shown.id, state?.outputs[shown.id])}`}</Heading>
            <span className="g-label">Pick a row to see its output</span>
          </div>
          <Spectrum db={shown.spectrum_db} height={110} ariaLabel={`spectrum of ${shown.id}`} />
        </Card>
      )}
    </>
  );
}
