// Zones: several groups, each with its own outputs and source. The header switches between them; the
// Settings card creates and removes them.
import { Button } from '@astryxdesign/core/Button';
import { Card } from '@astryxdesign/core/Card';
import { Heading } from '@astryxdesign/core/Heading';
import { SegmentedControl, SegmentedControlItem } from '@astryxdesign/core/SegmentedControl';
import { Text } from '@astryxdesign/core/Text';
import { TextInput } from '@astryxdesign/core/TextInput';
import { useCallback, useEffect, useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';

export interface ZoneInfo {
  name: string;
  members: string[];
  source: string;
  playing: boolean;
}

export function useZones() {
  const { call, connection, events } = useHuysync();
  const [zones, setZones] = useState<ZoneInfo[]>([]);
  const [canCreate, setCanCreate] = useState(false);
  const refresh = useCallback(async () => {
    try {
      const r = (await call('zone.list', {})) as { zones: ZoneInfo[]; can_create: boolean };
      setZones(r.zones);
      setCanCreate(r.can_create);
    } catch {
      setZones([]);
    }
  }, [call]);
  const last = events[0];
  useEffect(() => {
    if (connection === 'open') void refresh();
  }, [connection, refresh, last]);
  return { zones, canCreate, refresh };
}

export function ZoneSwitcher() {
  const { zone, setZone } = useHuysync();
  const { zones } = useZones();
  if (zones.length < 2) return null;
  return (
    <SegmentedControl label="Zone" size="sm" value={zone} onChange={setZone} data-testid="zone-switcher">
      {zones.map((z) => (
        <SegmentedControlItem key={z.name} value={z.name} label={z.name} />
      ))}
    </SegmentedControl>
  );
}

export function ZonesCard() {
  const { act, zone, setZone } = useHuysync();
  const { zones, canCreate, refresh } = useZones();
  const [name, setName] = useState('');
  return (
    <Card padding={5} data-testid="zones">
      <Heading level={3}>Zones</Heading>
      <Text color="secondary">Several groups at once, each with its own speakers and its own music.</Text>
      {zones.map((z) => (
        <div key={z.name} className="hs-row" style={{ justifyContent: 'space-between', padding: '6px 0' }}>
          <div>
            <Text weight="semibold">{z.name}</Text>
            <Text color="secondary" size="sm">{`${z.members.length} outputs · ${z.source || 'nothing playing'}`}</Text>
          </div>
          <div className="hs-row">
            {z.name !== zone && <Button label="Show" size="sm" variant="secondary" onClick={() => setZone(z.name)} />}
            {z.name !== 'main' && (
              <Button
                label="Remove"
                size="sm"
                variant="ghost"
                isDisabled={z.name === zone}
                tooltip={z.name === zone ? 'Show another zone first' : undefined}
                clickAction={async () => {
                  await act('zone.remove', { name: z.name }, `zone ${z.name} removed`);
                  await refresh();
                }}
              />
            )}
          </div>
        </div>
      ))}
      {canCreate && (
        <div className="hs-row" style={{ alignItems: 'flex-end', marginTop: 8 }}>
          <TextInput label="New zone (lower-case letters, digits, -)" value={name} onChange={setName} />
          <Button
            label="Create"
            variant="primary"
            isDisabled={!/^[a-z0-9-]{1,32}$/.test(name)}
            clickAction={async () => {
              await act('zone.create', { name }, `zone ${name} created`);
              setName('');
              await refresh();
            }}
            data-testid="create-zone"
          />
        </div>
      )}
    </Card>
  );
}
