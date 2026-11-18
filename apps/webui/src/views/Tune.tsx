// Each output's lag, by ear: for earphones, which the microphone cannot measure. Play test ticks, then
// raise the lag of the output you hear last until both land together.
import { Button } from '@astryxdesign/core/Button';
import { Card } from '@astryxdesign/core/Card';
import { Heading } from '@astryxdesign/core/Heading';
import { Text } from '@astryxdesign/core/Text';

import { useHuysync } from '../api/HuysyncContext';
import { outputName } from '../api/store';
import { LiveSlider } from './controls';

const STEPS = [-10, -1, 1, 10];

export function Tune() {
  const { state, act } = useHuysync();
  if (!state) return null;
  const ids = state.group.members;
  return (
    <div className="hs-grid">
      <Card padding={5} className="hs-wide">
        <div className="hs-panel-title">
          <Heading level={3}>Tune by ear</Heading>
          <Button label="Play test ticks" variant="secondary" clickAction={async () => void (await act('source.select', { kind: 'click' }, 'ticks playing'))} />
        </div>
        <Text color="secondary">Raise the lag of the output you hear last until both land together. Values are saved per device.</Text>
      </Card>
      {ids.map((id) => {
        const o = state.outputs[id];
        if (!o) return null;
        const set = (v: number) => void act('output.set_latency', { id, latency_ms: Math.min(2000, Math.max(0, v)) });
        return (
          <Card key={id} padding={4} data-testid={`tune-${id}`}>
            <Heading level={4}>{outputName(id, o)}</Heading>
            <div className="hs-big">{`${o.latency_ms.toFixed(0)} ms`}</div>
            <Text color="secondary">{`from ${o.latency_source}`}</Text>
            <LiveSlider label="Lag" value={o.latency_ms} min={0} max={1000} step={1} format={(v) => `${v.toFixed(0)} ms`} onSend={set} />
            <div className="hs-row">
              {STEPS.map((s) => (
                <Button key={s} label={`${s > 0 ? '+' : ''}${s} ms`} size="sm" variant="ghost" onClick={() => set(o.latency_ms + s)} />
              ))}
            </div>
            <LiveSlider
              label="Fine trim (kept apart from the measured lag)"
              value={o.trim_ms}
              min={-50}
              max={50}
              step={0.5}
              format={(v) => `${v > 0 ? '+' : ''}${v.toFixed(1)} ms`}
              onSend={(v) => void act('output.set_trim', { id, trim_ms: v })}
              testId={`trim-${id}`}
            />
          </Card>
        );
      })}
    </div>
  );
}
