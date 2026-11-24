// Controls shared by the screens. A LiveSlider shows the daemon's value until it is moved, sends while it
// is dragged (at most every 60 ms) and once more where it is let go, then follows the daemon again.
import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import { Slider, StatusDot } from '../ui/kit';

import { dbToGain, gainToDb } from '../api/store';

const SEND_EVERY_MS = 60;

export function useThrottled<T>(send: (v: T) => void) {
  const last = useRef(0);
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const latest = useRef<T | null>(null);
  const sendRef = useRef(send);
  useLayoutEffect(() => {
    sendRef.current = send;
  });
  useEffect(() => () => {
    if (timer.current) clearTimeout(timer.current);
  }, []);
  return (v: T, now = false) => {
    latest.current = v;
    const due = SEND_EVERY_MS - (Date.now() - last.current);
    if (timer.current) clearTimeout(timer.current);
    if (now || due <= 0) {
      last.current = Date.now();
      sendRef.current(v);
    } else {
      timer.current = setTimeout(() => {
        last.current = Date.now();
        if (latest.current !== null) sendRef.current(latest.current);
      }, due);
    }
  };
}

interface LiveSliderProps {
  detents?: number[];
  label: string;
  value: number;
  min: number;
  max: number;
  step?: number;
  format?: (v: number) => string;
  onSend: (v: number) => void;
  isDisabled?: boolean;
  testId?: string;
  inline?: boolean;
}

export function LiveSlider({ label, value, min, max, step = 0.1, format, onSend, isDisabled, testId, inline, detents }: LiveSliderProps) {
  const [local, setLocal] = useState<number | null>(null);
  const send = useThrottled(onSend);
  return (
    <Slider
      label={label}
      value={local ?? value}
      min={min}
      max={max}
      step={step}
      isDisabled={isDisabled}
      formatValue={format}
      inline={inline}
      detents={detents}
      data-testid={testId}
      onChange={(v: number) => {
        setLocal(v);
        send(v);
      }}
      onChangeEnd={(v: number) => {
        send(v, true);
        setLocal(null);
      }}
    />
  );
}

export const VOLUME_MIN_DB = -60;
export const VOLUME_MAX_DB = 12;

export function GainSlider({
  label,
  gain,
  onSend,
  testId,
  inline,
}: {
  label: string;
  gain: number;
  onSend: (g: number) => void;
  testId?: string;
  inline?: boolean;
}) {
  const db = Math.max(VOLUME_MIN_DB, gainToDb(gain));
  return (
    <LiveSlider
      label={label}
      value={db}
      min={VOLUME_MIN_DB}
      max={VOLUME_MAX_DB}
      step={0.5}
      format={dbText}
      onSend={(v) => onSend(Math.min(4, dbToGain(v)))}
      testId={testId}
      inline={inline}
      detents={[0]}
    />
  );
}

export function dbText(db: number): string {
  if (!Number.isFinite(db) || db <= VOLUME_MIN_DB) return 'silent';
  return `${db > 0 ? '+' : ''}${db.toFixed(1)} dB`;
}

export function ms(v: number | undefined, digits = 1): string {
  return v === undefined || !Number.isFinite(v) ? '–' : `${v.toFixed(digits)} ms`;
}

export function stateVariant(state: string): 'success' | 'warning' | 'error' | 'neutral' {
  if (state === 'locked') return 'success';
  if (state === 'degraded' || state === 'priming' || state === 'opening' || state === 'connecting') return 'warning';
  if (state === 'lost') return 'error';
  return 'neutral';
}

export function StateDot({ state }: { state: string }) {
  return <StatusDot variant={stateVariant(state)} label={state || 'unknown'} isPulsing={state === 'priming'} />;
}

/** A state as the tables show it: the dot and the word, both in the state's colour. */
export function StateLabel({ state }: { state: string }) {
  const v = stateVariant(state);
  return (
    <span className={`g-state g-v-${v}`}>
      <StatusDot variant={v} label={state || 'unknown'} isPulsing={state === 'priming'} />
      {state || 'unknown'}
    </span>
  );
}

export const SYNC_WORDS: Record<string, string> = {
  in_sync: 'In sync',
  acceptable: 'Close',
  out_of_sync: 'Out of sync',
  settling: 'Settling',
  idle: 'Idle',
};
