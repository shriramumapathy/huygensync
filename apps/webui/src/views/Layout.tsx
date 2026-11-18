// Speaker layouts: one choice sets every output's role, matrix and crossover (stereo, party, a pair, with
// or without a sub).
import { Button } from '@astryxdesign/core/Button';
import { Card } from '@astryxdesign/core/Card';
import { Heading } from '@astryxdesign/core/Heading';
import { SegmentedControl, SegmentedControlItem } from '@astryxdesign/core/SegmentedControl';
import { Text } from '@astryxdesign/core/Text';
import { useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';
import { outputName } from '../api/store';
import { LiveSlider } from './controls';

const LAYOUTS = [
  { value: 'stereo', label: 'Stereo', about: 'left and right alternate across the outputs' },
  { value: 'party', label: 'Party', about: 'every output plays everything, in mono' },
  { value: 'pair', label: 'Pair', about: 'the first two are left and right; the rest play both' },
  { value: 'stereo_sub', label: 'Stereo + sub', about: 'stereo, and one output plays only the lows' },
  { value: 'pair_sub', label: 'Pair + sub', about: 'a pair, and one output plays only the lows' },
] as const;
type Layout = (typeof LAYOUTS)[number]['value'];

export function LayoutCard() {
  const { state, act } = useHuysync();
  const members = state?.group.members ?? [];
  const [layout, setLayout] = useState<Layout>('stereo');
  const [hz, setHz] = useState(100);
  const [sub, setSub] = useState<string>('');
  const withSub = layout === 'stereo_sub' || layout === 'pair_sub';
  const about = LAYOUTS.find((l) => l.value === layout)?.about ?? '';
  return (
    <Card padding={4} className="hs-wide" data-testid="layout">
      <Heading level={4}>Speaker layout</Heading>
      <Text color="secondary" size="sm">
        Sets every output&apos;s role, channels and crossover at once.
      </Text>
      <div style={{ margin: '10px 0' }}>
        <SegmentedControl label="Layout" value={layout} onChange={(v) => setLayout(v as Layout)}>
          {LAYOUTS.map((l) => (
            <SegmentedControlItem key={l.value} value={l.value} label={l.label} />
          ))}
        </SegmentedControl>
      </div>
      <Text color="secondary" size="sm">
        {about}
      </Text>
      {withSub && (
        <>
          <div style={{ margin: '10px 0' }}>
            <SegmentedControl label="Sub" value={sub || members[members.length - 1] || ''} onChange={setSub}>
              {members.map((id) => (
                <SegmentedControlItem key={id} value={id} label={outputName(id, state?.outputs[id])} />
              ))}
            </SegmentedControl>
          </div>
          <LiveSlider label="Crossover" value={hz} min={40} max={250} step={5} format={(v) => `${v} Hz`} onSend={setHz} />
        </>
      )}
      <div style={{ marginTop: 10 }} />
      <Button
        label="Apply layout"
        variant="primary"
        isDisabled={members.length === 0}
        data-testid="apply-layout"
        clickAction={async () =>
          void (await act(
            'group.set_layout',
            withSub ? { layout, crossover_hz: hz, ...(sub ? { sub } : {}) } : { layout },
            `layout ${layout} applied`,
          ))
        }
      />
    </Card>
  );
}
