// The page: a header with the connection, the group's sync and its volume; one tab per area; messages.
import { Badge } from '@astryxdesign/core/Badge';
import { Banner } from '@astryxdesign/core/Banner';
import { StatusDot } from '@astryxdesign/core/StatusDot';
import { Tab, TabList } from '@astryxdesign/core/TabList';
import { useEffect, useState, type ReactNode } from 'react';

import { useHuysync } from './api/HuysyncContext';
import { GainSlider, SYNC_WORDS } from './views/controls';
import { Devices } from './views/Devices';
import { Equalizer } from './views/Equalizer';
import { Mixer } from './views/Mixer';
import { Overview } from './views/Overview';
import { Room } from './views/Room';
import { Settings } from './views/Settings';
import { Sound } from './views/Sound';
import { Tune } from './views/Tune';
import { ZoneSwitcher } from './views/Zones';

export const TABS: { value: string; label: string; view: () => ReactNode }[] = [
  { value: 'overview', label: 'Overview', view: () => <Overview /> },
  { value: 'mixer', label: 'Mixer', view: () => <Mixer /> },
  { value: 'eq', label: 'Equalizer', view: () => <Equalizer /> },
  { value: 'sound', label: 'Scenes & sound', view: () => <Sound /> },
  { value: 'room', label: 'Room', view: () => <Room /> },
  { value: 'devices', label: 'Devices', view: () => <Devices /> },
  { value: 'tune', label: 'Tune', view: () => <Tune /> },
  { value: 'settings', label: 'Settings', view: () => <Settings /> },
];

const CONNECTION: Record<string, { variant: 'success' | 'warning' | 'error' | 'neutral'; text: string }> = {
  open: { variant: 'success', text: 'connected' },
  connecting: { variant: 'warning', text: 'connecting…' },
  closed: { variant: 'warning', text: 'reconnecting…' },
  refused: { variant: 'error', text: 'not connected' },
  'no-token': { variant: 'error', text: 'no session token' },
};

function initialTab(): string {
  const t = new URLSearchParams(location.search).get('tab');
  return TABS.some((x) => x.value === t) ? (t as string) : 'overview';
}

export function App() {
  const { connection, telemetry, state, act, notice, zone } = useHuysync();
  const [tab, setTab] = useState(initialTab);
  const [shownNotice, setShownNotice] = useState(notice);
  useEffect(() => {
    setShownNotice(notice);
    if (!notice) return;
    const t = setTimeout(() => setShownNotice(null), notice.tone === 'error' ? 8000 : 3000);
    return () => clearTimeout(t);
  }, [notice]);
  const c = CONNECTION[connection] ?? { variant: 'neutral' as const, text: connection };
  const sync = telemetry?.group.sync;
  const verdict = sync?.verdict ?? 'idle';
  const current = TABS.find((t) => t.value === tab) ?? TABS[0]!;
  return (
    <div className="hs-app">
      <header className="hs-header">
        <div className="hs-brand">
          <span className="hs-logo">HuygenSync</span>
          <span className="hs-tagline">an odd sympathy between speakers</span>
        </div>
        <span className="hs-row hs-muted" data-testid="connection">
          <StatusDot variant={c.variant} label={c.text} isPulsing={connection === 'connecting' || connection === 'closed'} />
          {c.text}
        </span>
        <ZoneSwitcher />
        {sync && verdict !== 'idle' && (
          <Badge
            variant={verdict === 'in_sync' ? 'success' : verdict === 'acceptable' ? 'warning' : verdict === 'out_of_sync' ? 'error' : 'neutral'}
            label={`${SYNC_WORDS[verdict] ?? verdict} · ${sync.skew_ms.toFixed(2)} ms`}
          />
        )}
        {state && (
          <div style={{ width: 240 }}>
            <GainSlider label="Volume" gain={state.engine.volume} onSend={(g) => void act('group.set_volume', { gain: g })} testId="master-volume" />
          </div>
        )}
      </header>
      {(connection === 'refused' || connection === 'no-token') && (
        <Banner
          status="error"
          title={connection === 'no-token' ? 'No session token' : 'Cannot reach the daemon'}
          description="Open the address huysyncd printed when it started (it carries a one-session token). If the daemon is running, this token may be from an earlier start."
        />
      )}
      <TabList value={current.value} onChange={setTab} aria-label="Areas">
        {TABS.map((t) => (
          <Tab key={t.value} value={t.value} label={t.label} data-testid={`tab-${t.value}`} />
        ))}
      </TabList>
      {shownNotice && (
        <Banner
          status={shownNotice.tone === 'error' ? 'error' : shownNotice.tone === 'success' ? 'success' : 'info'}
          title={shownNotice.text}
          isDismissable
          onDismiss={() => setShownNotice(null)}
          data-testid="notice"
        />
      )}
      {/* Keyed by zone: a screen's own state (a selection, an open wizard) belongs to one zone. */}
      <main key={zone} data-testid={`view-${current.value}`}>
        {state ? current.view() : null}
      </main>
      <footer className="hs-footer">HuygenSync · served by your own computer · no account, no cloud</footer>
    </div>
  );
}
