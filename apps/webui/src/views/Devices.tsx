// Every output the daemon can play on, and the Bluetooth devices it knows: add, remove, scan, pair,
// connect. Refreshed when the daemon announces a device or a Bluetooth job ends, and every few seconds.
import { Badge } from '@astryxdesign/core/Badge';
import { Button } from '@astryxdesign/core/Button';
import { Card } from '@astryxdesign/core/Card';
import { Heading } from '@astryxdesign/core/Heading';
import { Switch } from '@astryxdesign/core/Switch';
import { Text } from '@astryxdesign/core/Text';
import { useCallback, useEffect, useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';

interface OutputRow {
  id: string;
  name: string;
  kind: string;
  backend: string;
  in_group: boolean;
  known?: boolean;
  battery?: number;
  zone?: string; // another zone plays it
}
interface BtRow {
  address: string;
  name: string;
  paired: boolean;
  trusted: boolean;
  connected: boolean;
  audio_sink?: boolean;
  battery?: number;
  rssi?: number;
}

// Spelled out, so every method this interface sends is written in it whole (scripts/check_parity.py).
const BT_OPS = {
  pair: 'device.pair',
  connect: 'device.connect',
  disconnect: 'device.disconnect',
  trust: 'device.trust',
  forget: 'device.forget',
} as const;

export function Devices() {
  const { call, act, events, state } = useHuysync();
  const [outputs, setOutputs] = useState<OutputRow[]>([]);
  const [bt, setBt] = useState<BtRow[]>([]);
  const [scanning, setScanning] = useState(false);
  const refresh = useCallback(async () => {
    try {
      const r = (await call('device.list', {})) as { outputs: OutputRow[]; bluetooth: BtRow[] };
      setOutputs(r.outputs);
      setBt(r.bluetooth);
    } catch {
      /* not connected yet */
    }
  }, [call]);
  useEffect(() => {
    void refresh();
    const t = setInterval(() => void refresh(), 3000);
    return () => clearInterval(t);
  }, [refresh]);
  const last = events[0];
  useEffect(() => {
    if (last && (last.type === 'device_changed' || last.type === 'group_changed' || last.type === 'job')) void refresh();
  }, [last, refresh]);
  const op = (verb: keyof typeof BT_OPS, address: string) =>
    act(BT_OPS[verb], { address }, `${verb} ${address}: started`).then(() => refresh());

  return (
    <div className="hs-grid">
      <Card padding={5} className="hs-wide">
        <div className="hs-panel-title">
          <Heading level={3}>Outputs</Heading>
          <Switch
            label="Known outputs rejoin by themselves"
            value={state?.group.auto_join ?? true}
            onChange={(v) => void act('group.configure', { auto_join: v })}
          />
        </div>
        {outputs.length === 0 && <Text color="secondary">None found: connect a speaker or plug one in.</Text>}
        {outputs.map((o) => (
          <div key={o.id} className="hs-row" style={{ justifyContent: 'space-between', padding: '8px 0' }} data-testid={`device-${o.id}`}>
            <div className="hs-row">
              <Text weight="semibold">{o.name || o.id}</Text>
              <Text color="secondary" size="sm">{`${o.id} · ${o.kind} · ${o.backend}`}</Text>
              {o.in_group && <Badge variant="success" label="in group" />}
              {!o.in_group && o.known && <Badge variant="info" label="known" />}
              {o.zone && <Badge variant="neutral" label={`in ${o.zone}`} />}
              {o.battery !== undefined && <Badge variant={o.battery <= 15 ? 'error' : 'neutral'} label={`battery ${o.battery}%`} />}
            </div>
            {o.zone ? null : o.in_group ? (
              <Button label="Remove" variant="ghost" size="sm" clickAction={async () => void (await act('group.remove', { id: o.id }), await refresh())} />
            ) : (
              <Button label="Add to group" variant="primary" size="sm" clickAction={async () => void (await act('group.add', { id: o.id }), await refresh())} />
            )}
          </div>
        ))}
        {(state?.group.waiting ?? []).length > 0 && (
          <Text color="secondary" size="sm">{`Waiting for: ${state?.group.waiting.join(', ')} (they join when they appear)`}</Text>
        )}
      </Card>
      <Card padding={5} className="hs-wide">
        <div className="hs-panel-title">
          <Heading level={3}>Bluetooth</Heading>
          <Button
            label={scanning ? 'Stop looking' : 'Look for devices'}
            variant={scanning ? 'secondary' : 'primary'}
            clickAction={async () => {
              const r = await act('device.scan', { on: !scanning });
              if (r !== null) setScanning(!scanning);
            }}
          />
        </div>
        {bt.length === 0 && <Text color="secondary">None known yet.</Text>}
        {bt.map((d) => (
          <div key={d.address} className="hs-row" style={{ justifyContent: 'space-between', padding: '8px 0' }}>
            <div className="hs-row">
              <Text weight="semibold">{d.name || d.address}</Text>
              <Text color="secondary" size="sm">{d.address}</Text>
              {d.connected && <Badge variant="success" label="connected" />}
              {d.paired && !d.connected && <Badge variant="neutral" label="paired" />}
              {d.audio_sink === false && <Badge variant="warning" label="not a speaker" />}
              {d.battery !== undefined && <Badge variant="neutral" label={`${d.battery}%`} />}
              {d.rssi !== undefined && <Text color="secondary" size="sm">{`${d.rssi} dBm`}</Text>}
            </div>
            <div className="hs-row">
              {!d.paired && <Button label="Pair" size="sm" variant="primary" clickAction={() => op('pair', d.address)} />}
              {d.paired && !d.connected && <Button label="Connect" size="sm" variant="primary" clickAction={() => op('connect', d.address)} />}
              {d.connected && <Button label="Disconnect" size="sm" variant="secondary" clickAction={() => op('disconnect', d.address)} />}
              {d.paired && !d.trusted && <Button label="Trust" size="sm" variant="ghost" clickAction={() => op('trust', d.address)} />}
              <Button label="Forget" size="sm" variant="ghost" clickAction={() => op('forget', d.address)} />
            </div>
          </div>
        ))}
      </Card>
    </div>
  );
}
