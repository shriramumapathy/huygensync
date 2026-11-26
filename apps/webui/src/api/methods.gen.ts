// Generated from docs/api-schema.json by scripts/gen-api.mjs. Do not edit: run `npm run gen`.

/* eslint-disable */
export interface Methods {
  "api.schema": { "format"?: "json" | "markdown" };
  "calibration.cancel": { "job": number };
  "calibration.report": {  };
  "calibration.start": { "devices"?: unknown[]; "mic"?: "computer" | "phone" };
  "calibration.verify": { "id": string };
  "config.get": {  };
  "config.set": { "values": Record<string, unknown> };
  "device.connect": { "address": string };
  "device.disconnect": { "address": string };
  "device.forget": { "address": string };
  "device.list": {  };
  "device.pair": { "address": string };
  "device.rename": { "id": string; "name": string };
  "device.scan": { "on"?: boolean };
  "device.set_codec": { "id": string; "codec": "sbc" | "aac" | "aptx" | "aptx_hd" | "ldac" };
  "device.trust": { "address": string };
  "engine.set_latency_mode": { "mode": "low" | "balanced" | "safe" | "custom"; "ms"?: number };
  "engine.set_resampler_quality": { "quality": "fast" | "balanced" | "best" };
  "engine.shutdown": {  };
  "engine.status": {  };
  "eq.presets": {  };
  "group.add": { "id": string; "latency_ms"?: number; "calibrate"?: boolean };
  "group.configure": { "kind"?: "speakers" | "earphones"; "auto_calibrate"?: boolean; "auto_join"?: boolean; "codec_policy"?: "fixed" | "auto"; "start_source"?: "loopback" | "capture" | "none"; "self_heal"?: boolean };
  "group.list": {  };
  "group.list_profiles": {  };
  "group.load_profile": { "name": string };
  "group.night_mode": { "on": boolean };
  "group.remove": { "id": string };
  "group.save_profile": { "name": string };
  "group.set_compressor": { "enabled"?: boolean; "threshold_db"?: number; "ratio"?: number; "knee_db"?: number; "attack_ms"?: number; "release_ms"?: number; "makeup_db"?: number };
  "group.set_eq": { "bands"?: Array<{ "type": "peaking" | "low_shelf" | "high_shelf" | "low_pass" | "high_pass"; "frequency_hz": number; "q": number; "gain_db"?: number }>; "preset"?: "flat" | "bass_boost" | "bass_cut" | "treble_boost" | "warm" | "bright" | "vocal" | "loudness" | "small_speaker"; "bypass"?: boolean };
  "group.set_layout": { "layout": "stereo" | "party" | "pair" | "stereo_sub" | "pair_sub" | "3.0" | "3.1" | "5.0" | "5.1"; "crossover_hz"?: number; "sub"?: string };
  "group.set_voice": { "dialogue"?: boolean; "amount"?: number; "mono"?: boolean };
  "group.set_volume": { "gain": number };
  "group.sleep": { "minutes": number; "fade_s"?: number };
  "hearing.list": {  };
  "hearing.save": { "name": string; "points": unknown[] };
  "hearing.tone": { "id": string; "hz": number; "level_db": number; "ear"?: "left" | "right" | "both"; "ms"?: number };
  "job.cancel": { "job": number };
  "job.status": { "job": number };
  "lipsync.check": { "video": unknown[]; "audio_t0_ms": number; "audio_step_ms": number; "audio": unknown[] };
  "lipsync.set_trim": { "trim_ms": number };
  "mqtt.status": {  };
  "output.bypass_eq": { "id": string; "bypass": boolean };
  "output.copy_eq": { "from": string; "to": string };
  "output.mute": { "id": string; "muted": boolean };
  "output.response": { "id": string; "points"?: number };
  "output.set_balance": { "id": string; "balance": number };
  "output.set_crossover": { "id": string; "high_pass_hz"?: number; "low_pass_hz"?: number; "slope_db"?: number };
  "output.set_eq": { "id": string; "bands": Array<{ "type": "peaking" | "low_shelf" | "high_shelf" | "low_pass" | "high_pass"; "frequency_hz": number; "q": number; "gain_db"?: number }> };
  "output.set_eq_preset": { "id": string; "preset": "flat" | "bass_boost" | "bass_cut" | "treble_boost" | "warm" | "bright" | "vocal" | "loudness" | "small_speaker" };
  "output.set_gain": { "id": string; "gain": number };
  "output.set_hearing": { "id": string; "profile"?: string; "off"?: boolean };
  "output.set_latency": { "id": string; "latency_ms": number };
  "output.set_matrix": { "id": string; "ll": number; "lr": number; "rl": number; "rr": number };
  "output.set_polarity": { "id": string; "inverted": boolean };
  "output.set_role": { "id": string; "role": "full" | "left" | "right" | "centre" | "sub" | "front_left" | "front_right" | "front_centre" | "rear_left" | "rear_right"; "crossover_hz"?: number; "with_sub"?: boolean };
  "output.set_route": { "id": string; "route": "stereo" | "left" | "right" | "mono" };
  "output.set_trim": { "id": string; "trim_ms": number };
  "output.solo": { "id": string; "solo": boolean };
  "ownership.get": {  };
  "ownership.release": {  };
  "ownership.set_jack_route": { "route": "auto" | "speakers" | "headphones" | "both" };
  "ownership.takeover": {  };
  "receivers.list": {  };
  "remote.invite": { "kind": "listener" | "speaker"; "output"?: string; "name"?: string; "hours"?: number };
  "remote.pair": {  };
  "remote.revoke": { "id": string };
  "remote.status": {  };
  "room.apply": {  };
  "room.measure": { "devices"?: unknown[]; "mic"?: "computer" | "phone" };
  "room.proposal": {  };
  "room.undo": {  };
  "scene.apply": { "name": string; "crossfade_ms"?: number };
  "scene.list": {  };
  "scene.save": { "name": string };
  "scene.schedule": { "name": string; "at": string };
  "shortcuts.get": {  };
  "shortcuts.reset": { "ui"?: "web" | "tui" };
  "shortcuts.set": { "ui": "web" | "tui"; "action": string; "key": string };
  "source.list": {  };
  "source.pick_file": { "kind"?: "audio" | "video" };
  "source.select": { "kind": string; "params"?: Record<string, unknown> };
  "source.set_loudness": { "enabled"?: boolean; "target_lufs"?: number };
  "source.set_mix_gain": { "index": number; "gain": number };
  "source.stop": {  };
  "state.get": {  };
  "system.doctor": {  };
  "system.web_url": {  };
  "telemetry.subscribe": { "rate_hz": number; "spectrum"?: boolean };
  "telemetry.unsubscribe": {  };
  "watch.open": { "path": string };
  "watch.pause": {  };
  "watch.picture_delay": { "ms": number; "target"?: string };
  "watch.play": {  };
  "watch.seek": { "s": number };
  "watch.show_on": { "target": string };
  "watch.stop": {  };
  "watch.targets": {  };
  "zone.create": { "name": string };
  "zone.list": {  };
  "zone.remove": { "name": string };
}

export type MethodName = keyof Methods;

/** Numeric limits, as the daemon declares them: a control never offers what the daemon refuses. */
export const LIMITS = {
  "engine.set_latency_mode": { ms: { min: 0, max: 2500 } },
  "group.add": { latency_ms: { min: 0, max: 2000 } },
  "group.set_compressor": { threshold_db: { min: -60, max: 0 }, ratio: { min: 1, max: 20 }, knee_db: { min: 0, max: 24 }, attack_ms: { min: 0.1, max: 200 }, release_ms: { min: 5, max: 3000 }, makeup_db: { min: 0, max: 24 } },
  "group.set_layout": { crossover_hz: { min: 20, max: 20000 } },
  "group.set_voice": { amount: { min: 0, max: 1 } },
  "group.set_volume": { gain: { min: 0, max: 4 } },
  "group.sleep": { minutes: { min: 0, max: 720 }, fade_s: { min: 0, max: 300 } },
  "hearing.tone": { hz: { min: 125, max: 8000 }, level_db: { min: -100, max: -6 }, ms: { min: 200, max: 3000 } },
  "lipsync.check": { audio_t0_ms: { min: 0, max: 1000000000000 }, audio_step_ms: { min: 0.25, max: 20 } },
  "lipsync.set_trim": { trim_ms: { min: -500, max: 500 } },
  "output.set_balance": { balance: { min: -1, max: 1 } },
  "output.set_crossover": { high_pass_hz: { min: 0, max: 20000 }, low_pass_hz: { min: 0, max: 20000 } },
  "output.set_gain": { gain: { min: 0, max: 4 } },
  "output.set_latency": { latency_ms: { min: 0, max: 2000 } },
  "output.set_matrix": { ll: { min: -1, max: 1 }, lr: { min: -1, max: 1 }, rl: { min: -1, max: 1 }, rr: { min: -1, max: 1 } },
  "output.set_role": { crossover_hz: { min: 20, max: 20000 } },
  "output.set_trim": { trim_ms: { min: -500, max: 500 } },
  "remote.invite": { hours: { min: 0, max: 48 } },
  "scene.apply": { crossfade_ms: { min: 0, max: 30000 } },
  "source.set_loudness": { target_lufs: { min: -40, max: -5 } },
  "source.set_mix_gain": { gain: { min: 0, max: 4 } },
  "telemetry.subscribe": { rate_hz: { min: 0.1, max: 20 } },
  "watch.picture_delay": { ms: { min: -500, max: 2000 } },
  "watch.seek": { s: { min: 0, max: 10000000 } },
} as const;

export const EVENT_TYPES = ["state", "group_changed", "source_changed", "device_state", "device_changed", "job", "codec_changed", "battery", "shortcuts_changed", "self_heal", "calibration_applied", "ownership_changed", "scene", "room", "zone_changed", "remote_changed", "sleep"] as const;
export type EventType = (typeof EVENT_TYPES)[number];
