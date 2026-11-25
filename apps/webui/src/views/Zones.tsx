// Zones: several groups, each with its own outputs and source. The header switches between them; the
// Settings card creates and removes them.
import { useCallback, useEffect, useState } from 'react';
import { Button, Card, Heading, SegmentedControl, SegmentedControlItem, Text, TextInput } from '../ui/kit';

import { Figure } from '../manual/figures';
import { wordsForName } from '../ui/sources';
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
        <SegmentedControlItem key={z.name} value={z.name} label={zoneTitle(z.name)} />
      ))}
    </SegmentedControl>
  );
}

/** A zone as people see it: the main one by name, the others as they were called. */
export function zoneTitle(name: string): string {
  return name === 'main' ? 'Main zone' : name;
}

export function ZonesCard() {
  const { act, zone, setZone, computer } = useHuysync();
  const { zones, canCreate, refresh } = useZones();
  const [name, setName] = useState('');
  return (
    <Card padding={5} data-testid="zones">
      <Heading level={3}>Zones</Heading>
      <Text color="secondary">Several groups at once, each with its own speakers and its own music.</Text>
      {zones.length < 2 && (
        <div className="g-app-fig" aria-hidden="true">
          <Figure name="zones" />
        </div>
      )}
      {zones.map((z) => (
        <div key={z.name} className="hs-row" style={{ justifyContent: 'space-between', padding: '6px 0' }}>
          <div>
            <Text weight="semibold">{zoneTitle(z.name)}</Text>
            <Text color="secondary" size="sm">{`${z.members.length} ${z.members.length === 1 ? 'speaker' : 'speakers'} · ${wordsForName(z.source)}${z.source && !z.playing ? ', silent' : ''}`}</Text>
          </div>
          <div className="hs-row">
            {z.name !== zone && <Button label="Show" size="sm" variant="secondary" onClick={() => setZone(z.name)} />}
            {z.name !== 'main' && computer && (
              <Button
                label="Remove"
                singleFlight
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
