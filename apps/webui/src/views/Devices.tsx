// Every output the daemon can play on, and the Bluetooth devices it knows: add, remove, scan, pair,
// connect. Refreshed when the daemon announces a device or a Bluetooth job ends, and every few seconds.
import { useCallback, useEffect, useState } from 'react';
import { Badge, Button, Card, Heading, Switch, Text } from '../ui/kit';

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
    <>
      <Card padding={0} data-testid="outputs">
        <div className="hs-panel-title" style={{ padding: '16px 18px 4px' }}>
          <Heading level={3}>Outputs</Heading>
          <Switch
            label="Known outputs rejoin by themselves"
            value={state?.group.auto_join ?? true}
            onChange={(v) => void act('group.configure', { auto_join: v })}
          />
        </div>
        {outputs.length === 0 ? (
          <div style={{ padding: '4px 18px 18px' }}>
            <Text color="secondary">None found: connect a speaker or plug one in.</Text>
          </div>
        ) : (
          <div className="g-scroll">
            <table className="g-table" style={{ minWidth: 760 }}>
              <thead>
                <tr>
                  <th>Output</th>
                  <th>Kind</th>
                  <th>Where</th>
                  <th className="g-right">Battery</th>
                  <th className="g-right" />
                </tr>
              </thead>
              <tbody>
                {outputs.map((o) => (
                  <tr key={o.id} data-testid={`device-${o.id}`}>
                    <td>
                      <span style={{ display: 'flex', flexDirection: 'column' }}>
                        <span style={{ fontWeight: 600 }}>{o.name || o.id}</span>
                        <span className="g-label g-num">{o.id}</span>
                      </span>
                    </td>
                    <td className="g-c-secondary">{`${o.kind} · ${o.backend}`}</td>
                    <td>
                      {o.in_group ? (
                        <Badge variant="success" label="in group" />
                      ) : o.zone ? (
                        <Badge variant="neutral" label={`in ${o.zone}`} />
                      ) : o.known ? (
                        <Badge variant="info" label="known" />
                      ) : (
                        <span className="g-label">available</span>
                      )}
                    </td>
                    <td className="g-right g-num" style={{ color: o.battery !== undefined && o.battery <= 15 ? 'var(--g-bad)' : undefined }}>
                      {o.battery !== undefined ? `${o.battery} %` : '–'}
                    </td>
                    <td className="g-right">
                      {o.zone ? null : o.in_group ? (
                        <Button label="Remove" variant="ghost" size="sm" clickAction={async () => void (await act('group.remove', { id: o.id }), await refresh())} />
                      ) : (
                        <Button label="Add to group" variant="primary" size="sm" clickAction={async () => void (await act('group.add', { id: o.id }), await refresh())} />
                      )}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
        {(state?.group.waiting ?? []).length > 0 && (
          <div style={{ padding: '0 18px 16px' }}>
            <Text color="secondary" size="sm">{`Waiting for: ${state?.group.waiting.join(', ')} (they join when they appear)`}</Text>
          </div>
        )}
      </Card>
      <Card padding={0} data-testid="bluetooth">
        <div className="hs-panel-title" style={{ padding: '16px 18px 4px' }}>
          <Heading level={3}>Bluetooth</Heading>
          <Button
            label={scanning ? 'Stop looking' : 'Look for devices'}
            variant={scanning ? 'secondary' : 'primary'}
            size="sm"
            clickAction={async () => {
              const r = await act('device.scan', { on: !scanning });
              if (r !== null) setScanning(!scanning);
            }}
          />
        </div>
        {bt.length === 0 ? (
          <div style={{ padding: '4px 18px 18px' }}>
            <Text color="secondary">{scanning ? 'Looking… put the speaker in pairing mode.' : 'None known yet.'}</Text>
          </div>
        ) : (
          <div className="g-scroll">
            <table className="g-table" style={{ minWidth: 760 }}>
              <thead>
                <tr>
                  <th>Device</th>
                  <th>State</th>
                  <th className="g-right">Battery</th>
                  <th className="g-right">Signal</th>
                  <th className="g-right" />
                </tr>
              </thead>
              <tbody>
                {bt.map((d) => (
                  <tr key={d.address}>
                    <td>
                      <span style={{ display: 'flex', flexDirection: 'column' }}>
                        <span style={{ fontWeight: 600 }}>{d.name || d.address}</span>
                        <span className="g-label g-num">{d.address}</span>
                      </span>
                    </td>
                    <td>
                      <span className="hs-row" style={{ gap: 6 }}>
                        <Badge variant={d.connected ? 'success' : 'neutral'} label={d.connected ? 'connected' : d.paired ? 'paired' : 'new'} />
                        {d.paired && !d.trusted && <span className="g-label">not trusted</span>}
                        {d.audio_sink === false && <Badge variant="warning" label="not a speaker" />}
                      </span>
                    </td>
                    <td className="g-right g-num">{d.battery !== undefined ? `${d.battery} %` : '–'}</td>
                    <td className="g-right g-num g-c-secondary">{d.rssi !== undefined ? `${d.rssi} dBm` : '–'}</td>
                    <td className="g-right">
                      <div className="hs-row" style={{ gap: 6, justifyContent: 'flex-end', flexWrap: 'nowrap' }}>
                        {!d.paired && <Button label="Pair" size="sm" variant="primary" clickAction={() => op('pair', d.address)} />}
                        {d.paired && !d.connected && <Button label="Connect" size="sm" variant="primary" clickAction={() => op('connect', d.address)} />}
                        {d.connected && <Button label="Disconnect" size="sm" variant="secondary" clickAction={() => op('disconnect', d.address)} />}
                        {d.paired && !d.trusted && <Button label="Trust" size="sm" variant="ghost" clickAction={() => op('trust', d.address)} />}
                        <Button label="Forget" size="sm" variant="ghost" clickAction={() => op('forget', d.address)} />
                      </div>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </Card>
    </>
  );
}
