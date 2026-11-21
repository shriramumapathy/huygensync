// Scenes, dynamics and the sleep timer: how the group sounds, switched in one click.
import { useCallback, useEffect, useState } from 'react';
import { Badge, Button, Card, Heading, Switch, Text, TextInput } from '../ui/kit';

import { useHuysync } from '../api/HuysyncContext';
import { LiveSlider } from './controls';
import { HearingCheck } from './Hearing';

interface SceneRow {
  name: string;
  at?: string;
}

const SLEEP = [0, 15, 30, 60, 90];

export function Sound() {
  const { call, act, state, telemetry, events } = useHuysync();
  const [scenes, setScenes] = useState<SceneRow[]>([]);
  const [name, setName] = useState('');
  const [times, setTimes] = useState<Record<string, string>>({});
  const refresh = useCallback(async () => {
    try {
      setScenes(((await call('scene.list', {})) as { scenes: SceneRow[] }).scenes);
    } catch {
      setScenes([]);
    }
  }, [call]);
  useEffect(() => void refresh(), [refresh]);
  const last = events[0];
  useEffect(() => {
    if (last?.type === 'scene') void refresh();
  }, [last, refresh]);
  if (!state) return null;
  const c = state.group.compressor;
  const left = telemetry?.group.sleep_remaining_s ?? 0;
  return (
    <div className="hs-grid">
      <Card padding={5} className="hs-wide">
        <div className="hs-panel-title">
          <Heading level={3}>Scenes</Heading>
          {state.group.scene.current && <Badge variant="info" label={`now: ${state.group.scene.current}${state.group.scene.crossfading ? ' (crossfading)' : ''}`} />}
        </div>
        <div className="hs-row">
          {scenes.map((s) => (
            <Button
              key={s.name}
              label={s.at ? `${s.name} · ${s.at}` : s.name}
              variant={state.group.scene.current === s.name ? 'primary' : 'secondary'}
              clickAction={async () => void (await act('scene.apply', { name: s.name }))}
              data-testid={`scene-${s.name}`}
            />
          ))}
          {scenes.length === 0 && <Text color="secondary">No scenes yet: set the group up the way you like it and save it.</Text>}
        </div>
        <div className="hs-row" style={{ marginTop: 14, alignItems: 'flex-end' }}>
          <TextInput label="Save how it sounds now as" value={name} onChange={(v) => setName(v)} placeholder="Movie, Party, Night…" />
          <Button
            label="Save scene"
            variant="primary"
            isDisabled={!name.trim()}
            clickAction={async () => {
              await act('scene.save', { name: name.trim() }, `saved ${name.trim()}`);
              setName('');
              await refresh();
            }}
            data-testid="save-scene"
          />
        </div>
        {scenes.map((s) => (
          <div key={s.name} className="hs-row" style={{ marginTop: 8, alignItems: 'flex-end' }}>
            <TextInput label={`Apply ${s.name} every day at (HH:MM)`} value={times[s.name] ?? s.at ?? ''} onChange={(v) => setTimes({ ...times, [s.name]: v })} size="sm" />
            <Button
              label="Set time"
              size="sm"
              variant="ghost"
              clickAction={async () => {
                await act('scene.schedule', { name: s.name, at: (times[s.name] ?? '').trim() }, 'schedule saved');
                await refresh();
              }}
            />
          </div>
        ))}
      </Card>
      <Card padding={5}>
        <Heading level={3}>Night mode</Heading>
        <Text color="secondary">Quiet passages come up, loud ones go down: speech stays clear at a low volume.</Text>
        <div style={{ margin: '12px 0' }}>
          <Switch label="Night mode" value={state.group.night} onChange={(v) => void act('group.night_mode', { on: v })} data-testid="night" />
        </div>
        <Switch label="Compressor" value={c.enabled} onChange={(v) => void act('group.set_compressor', { enabled: v })} />
        <LiveSlider label="Threshold" value={c.threshold_db} min={-60} max={0} step={1} format={(v) => `${v} dB`} onSend={(v) => void act('group.set_compressor', { threshold_db: v })} />
        <LiveSlider label="Ratio" value={c.ratio} min={1} max={20} step={0.5} format={(v) => `${v}:1`} onSend={(v) => void act('group.set_compressor', { ratio: v })} />
        <LiveSlider label="Makeup" value={c.makeup_db} min={0} max={24} step={0.5} format={(v) => `+${v} dB`} onSend={(v) => void act('group.set_compressor', { makeup_db: v })} />
      </Card>
      <Card padding={5}>
        <Heading level={3}>Loudness</Heading>
        <Text color="secondary">Tracks of different loudness end at the same level.</Text>
        <div style={{ margin: '12px 0' }}>
          <Switch label="Even out loudness" value={state.source.loudness.enabled} onChange={(v) => void act('source.set_loudness', { enabled: v })} />
        </div>
        <LiveSlider
          label="Target"
          value={state.source.loudness.target_lufs}
          min={-40}
          max={-5}
          step={1}
          format={(v) => `${v} LUFS`}
          onSend={(v) => void act('source.set_loudness', { target_lufs: v })}
        />
        {state.source.loudness.enabled && telemetry?.engine.loudness_gain_db !== undefined && (
          <Text color="secondary">{`now ${telemetry.engine.loudness_gain_db > 0 ? '+' : ''}${telemetry.engine.loudness_gain_db.toFixed(1)} dB`}</Text>
        )}
      </Card>
      <Card padding={5}>
        <Heading level={3}>Dialogue</Heading>
        <Text color="secondary">Voices come forward, the music around them steps back. Mono plays the same on both sides.</Text>
        <div style={{ margin: '12px 0' }}>
          <Switch label="Clearer dialogue" value={state.group.voice?.dialogue ?? false} onChange={(v) => void act('group.set_voice', { dialogue: v })} data-testid="dialogue" />
        </div>
        <LiveSlider
          label="Amount"
          value={state.group.voice?.amount ?? 0.5}
          min={0}
          max={1}
          step={0.05}
          format={(v) => `${Math.round(v * 100)} %`}
          onSend={(v) => void act('group.set_voice', { amount: v })}
          isDisabled={!state.group.voice?.dialogue}
        />
        <div style={{ marginTop: 12 }}>
          <Switch label="Mono" value={state.group.voice?.mono ?? false} onChange={(v) => void act('group.set_voice', { mono: v })} />
        </div>
      </Card>
      <Card padding={5}>
        <Heading level={3}>Sleep timer</Heading>
        <Text color="secondary">{left > 0 ? `The music stops in ${Math.ceil(left / 60)} min.` : 'Off'}</Text>
        <div className="hs-row" style={{ marginTop: 12 }}>
          {SLEEP.map((m) => (
            <Button
              key={m}
              label={m === 0 ? 'Off' : `${m} min`}
              size="sm"
              variant={(m === 0 && left <= 0) || state.group.sleep_minutes === m ? 'primary' : 'secondary'}
              clickAction={async () => void (await act('group.sleep', { minutes: m }))}
            />
          ))}
        </div>
      </Card>
      <HearingCheck />
    </div>
  );
}
