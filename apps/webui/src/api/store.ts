// What the web UI knows about the daemon: the controllable state (state.get, then "state" events carrying
// JSON merge patches) and the latest telemetry frame. Pure functions; React holds the values.
import type { Band, Crossover } from "../dsp/eq";

export type Json =
  null | boolean | number | string | Json[] | { [key: string]: Json };

export interface Matrix {
  ll: number;
  lr: number;
  rl: number;
  rr: number;
}

export interface OutputSettings {
  name: string;
  state: string;
  gain: number;
  muted: boolean;
  solo: boolean;
  eq: Band[];
  eq_bypass?: boolean;
  eq_preset?: string;
  trim_ms: number;
  latency_ms: number;
  latency_source: string;
  route: string;
  matrix: Matrix;
  balance: number;
  inverted: boolean;
  crossover?: Crossover;
  role?: string;
}

export interface Compressor {
  enabled: boolean;
  threshold_db: number;
  ratio: number;
  knee_db: number;
  attack_ms: number;
  release_ms: number;
  makeup_db: number;
}

export interface DaemonState {
  revision: number;
  engine: {
    latency_mode: string;
    group_latency_ms: number;
    resampler_quality: string;
    volume: number;
    lipsync_ms?: number;
    lipsync_trim_ms?: number; // P24
  };
  group: {
    kind: string;
    auto_calibrate: boolean;
    auto_join: boolean;
    codec_policy?: "fixed" | "auto"; // absent from a daemon before P15
    start_source?: "loopback" | "capture" | "none"; // the main zone, when the daemon starts (U17)
    // P23: quiet timing checks during playback; `listening` names the output while the microphone is on.
    self_heal?: {
      enabled: boolean;
      listening?: string; // absent when the microphone is off (the state has no nulls)
      last?: { id: string; reason?: string; corrected_ms?: number };
    };
    voice?: { dialogue: boolean; amount: number; mono: boolean }; // P17
    compressor: Compressor;
    night: boolean;
    scene: { current: string; crossfading: boolean };
    sleep_minutes: number;
    room: { measured: boolean; applied: boolean };
    eq: { bands: Band[]; bypass: boolean; preset: string };
    layout: string;
    members: string[];
    /** Outputs on their way in: their devices are being found and opened (the daemon keeps answering). */
    joining?: { id: string; name: string }[];
    waiting: string[];
  };
  outputs: Record<string, OutputSettings>;
  source: {
    kind: string;
    name: string;
    active: boolean;
    loudness: { enabled: boolean; target_lufs: number };
    mix?: { kind: string; gain: number }[];
  };
  ownership: Record<string, Json>;
  watch?: WatchState; // absent from a daemon before U18
}

export interface Meter {
  peak_db: number[];
  rms_db: number[];
  limiter_db: number;
  compressor_db?: number;
}

export interface TelemetryDevice {
  id: string;
  name: string;
  state: string;
  sync_error_ms: number;
  trim_ppm: number;
  queued_ms: number;
  xruns: number;
  resyncs: number;
  reconnects: number;
  latency_ms: number;
  latency_source: string;
  meter: Meter;
  spectrum_db?: number[];
  health?: {
    rating: "good" | "fair" | "poor";
    xruns: number;
    resyncs: number;
    reconnects: number;
  };
  battery?: number;
  battery_minutes_left?: number; // while it discharges, once the rate is known
  battery_level?: "ok" | "warn" | "low" | "leave";
  gain?: number;
  muted?: boolean;
}

/** A video being watched (U18): its picture on a screen or TV, its sound on the group. */
export interface WatchState {
  open: boolean;
  available: boolean; // the daemon can play video files
  playing: boolean;
  starting: boolean; // a TV was told to play; the sound follows once it does
  ended: boolean;
  target: string; // "screen" or a TV's id
  picture_delay_ms: Record<string, number>;
  problem: string;
  title?: string;
  duration_s?: number;
  paused_at?: number;
  video?: { codec: string; width: number; height: number };
  audio_codec?: string;
  container?: string;
  media_url?: string;
  tv?: { id: string; name: string; kind: string };
}

export interface WatchTarget {
  id: string;
  name: string;
  kind: "screen" | "dlna" | "cast" | string;
  medium: string;
}

export interface Telemetry {
  t_ms: number;
  watch?: { position_s: number; playing: boolean };
  engine: {
    source: string;
    source_active: boolean;
    group_latency_ms: number;
    ring_fill_ms: number;
    ingest_trim_ppm: number;
    volume: number;
    loudness_lufs?: number;
    loudness_gain_db?: number;
    lipsync_ms?: number;
  };
  group: {
    kind: string;
    sleep_remaining_s?: number;
    night?: boolean;
    sync: {
      verdict: string;
      skew_ms: number;
      playing: number;
      members: number;
      basis: string;
      target_ms: number;
    };
  };
  devices: TelemetryDevice[];
  spectrum_hz?: number[];
}

function isObject(v: unknown): v is Record<string, unknown> {
  return typeof v === "object" && v !== null && !Array.isArray(v);
}

/** RFC 7386: members of `patch` replace those of `target`; null removes one; arrays are replaced whole. */
export function mergePatch<T>(target: T, patch: unknown): T {
  if (!isObject(patch)) return patch as T;
  const out: Record<string, unknown> = isObject(target) ? { ...target } : {};
  for (const [k, v] of Object.entries(patch)) {
    if (v === null) delete out[k];
    else out[k] = mergePatch(out[k], v);
  }
  return out as T;
}

/**
 * Applies a "state" event. A patch whose revision does not follow the one we have means one was missed:
 * the caller then asks for the whole state again.
 */
export function applyStateEvent(
  state: DaemonState | null,
  event: { revision: number; patch: unknown },
): { state: DaemonState | null; stale: boolean } {
  if (!state) return { state, stale: true };
  if (event.revision !== state.revision + 1)
    return { state, stale: event.revision > state.revision };
  const next = mergePatch(state, event.patch);
  return { state: { ...next, revision: event.revision }, stale: false };
}

/** The newest `limit` sync errors of each device, newest last. */
export function appendHistory(
  history: Map<string, number[]>,
  frame: Telemetry,
  limit = 120,
): Map<string, number[]> {
  const next = new Map<string, number[]>();
  for (const d of frame.devices) {
    const h = [...(history.get(d.id) ?? []), d.sync_error_ms];
    next.set(d.id, h.length > limit ? h.slice(h.length - limit) : h);
  }
  return next;
}

/** A linear gain as decibels; silence as -Infinity. */
export function gainToDb(gain: number): number {
  return gain > 0 ? 20 * Math.log10(gain) : -Infinity;
}

export function dbToGain(db: number): number {
  return db <= -60 ? 0 : Math.pow(10, db / 20);
}

export function outputName(id: string, s?: { name?: string }): string {
  return s?.name && s.name.length > 0 ? s.name : id;
}
