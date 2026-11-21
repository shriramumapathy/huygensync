// What a guest listener sees (P20, silent disco): their own headphones only. Volume, mute, the equaliser's
// presets and a hearing profile; the daemon refuses anything else for this guest anyway.
import { useCallback, useEffect, useState } from 'react';
import { Button, Card, Heading, Switch, Text } from '../ui/kit';

import { useHuysync } from '../api/HuysyncContext';
import type { Methods } from '../api/methods.gen';

type Preset = Methods['output.set_eq_preset']['preset'];
import { GainSlider } from './controls';

export function Listener({ output }: { output: string }) {
  const { call, act, telemetry, state } = useHuysync();
  const [presets, setPresets] = useState<Preset[]>([]);
  const [profiles, setProfiles] = useState<string[]>([]);
  const load = useCallback(async () => {
    try {
      setPresets(((await call('eq.presets', {})) as { presets: { name: Preset }[] }).presets.map((p) => p.name));
      setProfiles(((await call('hearing.list', {})) as { profiles: { name: string }[] }).profiles.map((p) => p.name));
    } catch {
      /* not connected yet */
    }
  }, [call]);
  useEffect(() => void load(), [load]);
  const me = telemetry?.devices.find((d) => d.id === output);
  if (!state) return null;
  if (!me) {
    return (
      <Card padding={5}>
        <Heading level={3}>Your headphones</Heading>
        <Text color="secondary">They are not playing in the group right now. Ask whoever runs HuygenSync to add them.</Text>
      </Card>
    );
  }
  return (
    <div className="hs-grid" data-testid="listener">
      <Card padding={5}>
        <Heading level={3}>{me.name || 'Your headphones'}</Heading>
        <Text color="secondary">Only yours: nobody else hears what you change here.</Text>
        <div style={{ marginTop: 12 }}>
          <GainSlider label="Volume" gain={me.gain ?? 1} onSend={(g) => void act('output.set_gain', { id: output, gain: g })} testId="my-volume" />
        </div>
        <div style={{ marginTop: 12 }}>
          <Switch label="Mute" value={me.muted ?? false} onChange={(v) => void act('output.mute', { id: output, muted: v })} />
        </div>
      </Card>
      <Card padding={5}>
        <Heading level={3}>Sound</Heading>
        <div className="hs-row" style={{ marginTop: 8, flexWrap: 'wrap' }}>
          {presets.map((p) => (
            <Button key={p} label={p} size="sm" variant="secondary" clickAction={async () => void (await act('output.set_eq_preset', { id: output, preset: p }, p))} />
          ))}
        </div>
        {profiles.length > 0 && (
          <>
            <span className="g-label" style={{ display: 'block', marginTop: 12 }}>Hearing profile</span>
            <div className="hs-row" style={{ marginTop: 6, flexWrap: 'wrap' }}>
              {profiles.map((p) => (
                <Button key={p} label={p} size="sm" variant="ghost" clickAction={async () => void (await act('output.set_hearing', { id: output, profile: p }, `${p} on`))} />
              ))}
              <Button label="None" size="sm" variant="ghost" clickAction={async () => void (await act('output.set_hearing', { id: output, off: true }, 'Hearing profile off'))} />
            </div>
          </>
        )}
      </Card>
    </div>
  );
}
