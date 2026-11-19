// How much of what leaves each speaker, one row per output: level, volume, balance, mute, solo and
// polarity at a glance; the route and the left/right matrix open under the row when needed.
import { useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';
import { outputName, type OutputSettings } from '../api/store';
import { LevelMeter } from '../charts/LevelMeter';
import { Badge, Card, SegmentedControl, SegmentedControlItem, Text } from '../ui/kit';
import { seriesVar } from '../ui/themes';
import { GainSlider, LiveSlider, StateLabel } from './controls';

const ROUTES = ['stereo', 'left', 'right', 'mono'] as const;

function balanceText(v: number): string {
  return Math.abs(v) < 0.01 ? 'centre' : v < 0 ? `L ${Math.round(-v * 100)}%` : `R ${Math.round(v * 100)}%`;
}

function Channels({ id, o }: { id: string; o: OutputSettings }) {
  const { act } = useHuysync();
  const m = o.matrix;
  const setMatrix = (patch: Partial<typeof m>) => void act('output.set_matrix', { id, ...m, ...patch });
  return (
    <div style={{ display: 'grid', gridTemplateColumns: 'auto minmax(0, 1fr)', gap: '14px 28px', padding: '6px 0 14px', alignItems: 'start' }}>
      <SegmentedControl label="Route" size="sm" value={o.route} onChange={(v) => void act('output.set_route', { id, route: v as (typeof ROUTES)[number] })}>
        {ROUTES.map((r) => (
          <SegmentedControlItem key={r} value={r} label={r} />
        ))}
      </SegmentedControl>
      <div style={{ display: 'flex', flexDirection: 'column', gap: 6 }}>
        <span className="g-label">Matrix: how much of the source&apos;s left and right goes to each side</span>
        <div style={{ display: 'grid', gridTemplateColumns: 'repeat(2, minmax(0, 1fr))', gap: '6px 20px' }}>
          <LiveSlider label="L to L" value={m.ll} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ ll: v })} />
          <LiveSlider label="R to L" value={m.lr} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ lr: v })} />
          <LiveSlider label="L to R" value={m.rl} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ rl: v })} />
          <LiveSlider label="R to R" value={m.rr} min={-1} max={1} step={0.05} onSend={(v) => setMatrix({ rr: v })} />
        </div>
      </div>
    </div>
  );
}

function Row({ id, o, index, soloActive }: { id: string; o: OutputSettings; index: number; soloActive: boolean }) {
  const { act, telemetry } = useHuysync();
  const [open, setOpen] = useState(false);
  const live = telemetry?.devices.find((d) => d.id === id);
  const peaks = live?.meter.peak_db ?? [-120, -120];
  const silenced = soloActive && !o.solo;
  const name = outputName(id, o);
  return (
    <>
      <tr data-testid={`strip-${id}`} data-selected={o.solo} style={{ opacity: silenced || o.muted ? 0.55 : 1 }}>
        <td>
          <div className="hs-row" style={{ gap: 12, flexWrap: 'nowrap' }}>
            <span className="g-series" style={{ background: seriesVar(index) }} />
            <span style={{ display: 'flex', flexDirection: 'column', minWidth: 0 }}>
              <span style={{ fontWeight: 600, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{name}</span>
              <span className="hs-row" style={{ gap: 6 }}>
                <StateLabel state={o.state} />
                {o.role && o.role !== 'full' && <Badge variant="info" label={o.role} />}
                {silenced && <span className="g-label">silent: another is soloed</span>}
              </span>
            </span>
          </div>
        </td>
        <td>
          <div className="g-meters">
            <LevelMeter db={peaks[0] ?? -120} label={`${id} left`} />
            <LevelMeter db={peaks[1] ?? -120} label={`${id} right`} />
          </div>
        </td>
        <td style={{ minWidth: 240 }}>
          <GainSlider label={`Volume of ${name}`} gain={o.gain} inline onSend={(g) => void act('output.set_gain', { id, gain: g })} testId={`gain-${id}`} />
        </td>
        <td style={{ minWidth: 190 }}>
          <LiveSlider
            label={`Balance of ${name}`}
            inline
            value={o.balance}
            min={-1}
            max={1}
            step={0.05}
            format={balanceText}
            onSend={(v) => void act('output.set_balance', { id, balance: v })}
          />
        </td>
        <td className="g-right">
          <div className="hs-row" style={{ gap: 6, justifyContent: 'flex-end', flexWrap: 'nowrap' }}>
            <button type="button" className="g-toggle" aria-pressed={o.muted} aria-label={`Mute ${name}`} onClick={() => void act('output.mute', { id, muted: !o.muted })}>
              M
            </button>
            <button type="button" className="g-toggle" aria-pressed={o.solo} aria-label={`Solo ${name}`} onClick={() => void act('output.solo', { id, solo: !o.solo })}>
              S
            </button>
            <button
              type="button"
              className="g-toggle g-warn"
              aria-pressed={o.inverted}
              aria-label={`Invert the polarity of ${name}`}
              title="Polarity"
              onClick={() => void act('output.set_polarity', { id, inverted: !o.inverted })}
            >
              ø
            </button>
            <button type="button" className="g-toggle" aria-expanded={open} aria-label={`Route and channels of ${name}`} onClick={() => setOpen(!open)}>
              {`${o.route} ${open ? '▴' : '▾'}`}
            </button>
          </div>
        </td>
      </tr>
      {open && (
        <tr>
          <td colSpan={5} style={{ height: 'auto' }}>
            <Channels id={id} o={o} />
          </td>
        </tr>
      )}
    </>
  );
}

export function Mixer() {
  const { state } = useHuysync();
  const ids = state?.group.members ?? [];
  if (!state) return null;
  if (!ids.length)
    return (
      <Card padding={5}>
        <Text color="secondary">No outputs in the group yet: add them on Devices.</Text>
      </Card>
    );
  const soloActive = ids.some((id) => state.outputs[id]?.solo);
  return (
    <>
      <Card padding={0}>
        <div className="g-scroll">
          <table className="g-table" style={{ minWidth: 920 }}>
            <thead>
              <tr>
                <th>Output</th>
                <th>Level L / R</th>
                <th>Volume</th>
                <th>Balance</th>
                <th className="g-right">Mute · solo · polarity · route</th>
              </tr>
            </thead>
            <tbody>
              {ids.map((id, i) => {
                const o = state.outputs[id];
                return o ? <Row key={id} id={id} o={o} index={i} soloActive={soloActive} /> : null;
              })}
            </tbody>
          </table>
        </div>
      </Card>
      <Text color="secondary" size="sm">
        Arrow keys move the focused slider; Page Up and Page Down move it further. A soloed output is tinted, the others dim; an inverted polarity shows in amber because it is unusual, not wrong.
      </Text>
    </>
  );
}
