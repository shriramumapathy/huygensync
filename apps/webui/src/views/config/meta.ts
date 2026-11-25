// What each saved setting is, in words, apart from drawing it (ConfigEditor.tsx): its label, a line of
// help, its type and range, its default (mirroring include/huysync/config/config.hpp) and whether the
// running daemon takes it at once or at its next start. The file's own names (`[api] http_port`) stay one
// step away, for anyone who edits the file by hand.

export type FieldKind =
  | { type: "bool" }
  | { type: "choice"; options: [string, string][] }
  | { type: "number"; min: number; max: number; step?: number; unit?: string; integer?: boolean; optional?: boolean }
  | { type: "text"; max: number; placeholder?: string };

export interface FieldMeta {
  label: string;
  help: string;
  kind: FieldKind;
  /** The value a fresh install has; undefined when there is none worth comparing to. */
  def?: unknown;
  /** Taken by the running daemon at once (otherwise at its next start). */
  live?: boolean;
}

export interface SectionMeta {
  title: string;
  about: string;
  fields: Record<string, FieldMeta>;
}

export const SECTIONS: Record<string, SectionMeta> = {
  engine: {
    title: "Sound engine",
    about: "How much delay the group keeps in hand, and how carefully rates are matched.",
    fields: {
      latency_mode: {
        label: "Latency",
        help: "Less delay, or more margin for Bluetooth hiccups. Custom uses the figure below.",
        kind: { type: "choice", options: [["low", "Low"], ["balanced", "Balanced"], ["safe", "Safe"], ["custom", "Custom"]] },
        def: "balanced",
        live: true,
      },
      latency_ms: {
        label: "Custom latency",
        help: "Only with Custom latency: the delay the whole group plays at.",
        kind: { type: "number", min: 0, max: 2500, step: 10, unit: "ms", optional: true },
        def: null,
        live: true,
      },
      resampler_quality: {
        label: "Resampling quality",
        help: "How carefully each speaker's rate is matched. Best costs more processor time.",
        kind: { type: "choice", options: [["fast", "Fast"], ["balanced", "Balanced"], ["best", "Best"]] },
        def: "balanced",
        live: true,
      },
      lipsync_trim_ms: {
        label: "Lip-sync trim",
        help: "Added to the delay video players are told. A lip-sync check sets it.",
        kind: { type: "number", min: -500, max: 500, step: 1, unit: "ms" },
        def: 0,
      },
    },
  },
  group: {
    title: "Group",
    about: "What the group is, and what it does by itself.",
    fields: {
      kind: {
        label: "Kind",
        help: "Earphones are never measured with test sweeps.",
        kind: { type: "choice", options: [["speakers", "Speakers"], ["earphones", "Earphones"]] },
        def: "speakers",
        live: true,
      },
      start_source: {
        label: "When HuygenSync starts, play",
        help: "What the main zone plays from the start. The computer's sound means whatever your apps play.",
        kind: { type: "choice", options: [["loopback", "The computer's sound"], ["capture", "Line-in"], ["none", "Nothing"]] },
        def: "loopback",
        live: true,
      },
      auto_calibrate: { label: "Measure new speakers", help: "A short sweep when an unmeasured speaker joins; the microphone listens.", kind: { type: "bool" }, def: true, live: true },
      auto_join: { label: "Known speakers rejoin", help: "A speaker the group had before joins again when it appears.", kind: { type: "bool" }, def: true, live: true },
      self_heal: { label: "Check timing while music plays", help: "The microphone listens quietly and corrects drift.", kind: { type: "bool" }, def: false, live: true },
      codec_policy: {
        label: "Bluetooth codecs",
        help: "Automatic picks each speaker's codec so the whole group fits the radio.",
        kind: { type: "choice", options: [["fixed", "As set"], ["auto", "Automatic"]] },
        def: "fixed",
        live: true,
      },
      battery_warn: { label: "Battery: say so at", help: "A speaker's battery at or under this is mentioned.", kind: { type: "number", min: 0, max: 100, integer: true, unit: "%" }, def: 20, live: true },
      battery_low: { label: "Battery: say so again at", help: "A second, firmer notice.", kind: { type: "number", min: 0, max: 100, integer: true, unit: "%" }, def: 10, live: true },
      battery_leave: { label: "Battery: fade out at", help: "The speaker leaves the group gently. 0: never.", kind: { type: "number", min: 0, max: 100, integer: true, unit: "%" }, def: 5, live: true },
      battery_rejoin: { label: "Battery: come back at", help: "A speaker that left comes back once charged to this.", kind: { type: "number", min: 0, max: 100, integer: true, unit: "%" }, def: 30, live: true },
    },
  },
  api: {
    title: "Connections",
    about: "How the web page, the terminal and phones reach HuygenSync. Changes take effect at the next start.",
    fields: {
      http: { label: "Web page on this computer", help: "Serve this interface on 127.0.0.1.", kind: { type: "bool" }, def: false },
      http_port: { label: "Web page port", help: "0 picks a free port at each start.", kind: { type: "number", min: 0, max: 65535, integer: true }, def: 0 },
      remote: { label: "Phone remote", help: "Also listen on the home network, for paired phones and guests.", kind: { type: "bool" }, def: false },
      remote_port: { label: "Phone remote port", help: "Fixed, so a paired phone finds this computer again.", kind: { type: "number", min: 1, max: 65535, integer: true }, def: 7480 },
      remote_tls: { label: "Phone remote over HTTPS", help: "With this computer's own certificate authority.", kind: { type: "bool" }, def: true },
      socket: { label: "Control socket", help: "Empty: the usual place in your runtime folder.", kind: { type: "text", max: 100, placeholder: "the usual place" }, def: "" },
    },
  },
  ownership: {
    title: "Outputs",
    about: "How the outputs HuygenSync holds are set up.",
    fields: {
      jack_route: {
        label: "Speakers and headphone jack",
        help: "A laptop's speakers and its jack share one stream. Automatic lets plugged-in headphones take over.",
        kind: { type: "choice", options: [["auto", "Automatic"], ["speakers", "Speakers"], ["headphones", "Headphones"], ["both", "Both"]] },
        def: "auto",
      },
    },
  },
  mqtt: {
    title: "Home Assistant",
    about: "Through an MQTT broker on your network. The password is kept in its own file, never here.",
    fields: {
      enabled: { label: "Connect to the broker", help: "Off unless you set it up.", kind: { type: "bool" }, def: false },
      host: { label: "Broker address", help: "A name or address on your network.", kind: { type: "text", max: 253, placeholder: "homeassistant.local" }, def: "" },
      port: { label: "Broker port", help: "1883 unless your broker says otherwise.", kind: { type: "number", min: 1, max: 65535, integer: true }, def: 1883 },
      user: { label: "User name", help: "Empty if the broker needs none.", kind: { type: "text", max: 128 }, def: "" },
      node: { label: "Name in Home Assistant", help: "How this computer is listed.", kind: { type: "text", max: 32 }, def: "huysync" },
      discovery_prefix: { label: "Discovery prefix", help: "Leave as it is unless Home Assistant was set up differently.", kind: { type: "text", max: 64 }, def: "homeassistant" },
    },
  },
  controller: {
    title: "Sync controller",
    about: "How firmly each speaker is steered back on time. For tinkering: the defaults suit nearly everyone.",
    fields: {
      kp: { label: "Proportional gain", help: "How hard a present error is corrected.", kind: { type: "number", min: 0, max: 10, step: 0.05 }, def: 1 },
      ki: { label: "Integral gain", help: "How hard an error that persists is corrected.", kind: { type: "number", min: 0, max: 1, step: 0.01 }, def: 0.05 },
    },
  },
};

/** The order sections are shown in: the everyday ones first. */
export const SECTION_ORDER = ["group", "engine", "ownership", "api", "mqtt", "controller"];

/** A field the page has no words for (a newer daemon's): shown by its file name, typed from its value. */
export function fieldMeta(section: string, name: string, value: unknown): FieldMeta {
  const known = SECTIONS[section]?.fields[name];
  if (known) return known;
  return {
    label: name.replace(/_/g, " "),
    help: "",
    kind:
      typeof value === "boolean"
        ? { type: "bool" }
        : typeof value === "number"
          ? { type: "number", min: -1e9, max: 1e9 }
          : { type: "text", max: 256 },
  };
}

/** What was typed, as the value to save, or why it cannot be. */
export function readField(meta: FieldMeta, text: string): { value: unknown } | { error: string } {
  const k = meta.kind;
  if (k.type === "bool") return { value: text === "true" };
  if (k.type === "choice") {
    return k.options.some(([v]) => v === text) ? { value: text } : { error: "Pick one of the choices" };
  }
  if (k.type === "text") {
    return text.length > k.max ? { error: `At most ${k.max} characters` } : { value: text };
  }
  const t = text.trim();
  if (t === "" && k.optional) return { value: null };
  if (t === "") return { error: "A number is needed" };
  const n = Number(t);
  if (!Number.isFinite(n)) return { error: "Not a number" };
  if (k.integer && !Number.isInteger(n)) return { error: "A whole number" };
  if (n < k.min || n > k.max) return { error: `Between ${k.min} and ${k.max}${k.unit ? ` ${k.unit}` : ""}` };
  return { value: n };
}

/** A value as the field shows it. */
export function showValue(v: unknown): string {
  return v === null || v === undefined ? "" : String(v);
}

/** Whether a value differs from the field's default (a field with no default never does). */
export function isChanged(meta: FieldMeta, v: unknown): boolean {
  return meta.def !== undefined && (meta.def ?? null) !== (v ?? null);
}

/** The settings as the file holds them: TOML, sections in the file's own order, for reading or copying. */
export function toToml(config: Record<string, Record<string, unknown> | unknown>): string {
  const lit = (v: unknown): string =>
    typeof v === "string" ? JSON.stringify(v) : typeof v === "number" || typeof v === "boolean" ? String(v) : "";
  const out: string[] = [];
  for (const [section, values] of Object.entries(config)) {
    if (!values || typeof values !== "object") {
      if (values !== null && values !== undefined) out.push(`${section} = ${lit(values)}`);
      continue;
    }
    const rows = Object.entries(values as Record<string, unknown>).filter(([, v]) => v !== null && typeof v !== "object");
    if (out.length) out.push("");
    out.push(`[${section}]`);
    for (const [k, v] of rows) out.push(`${/^[A-Za-z0-9_-]+$/.test(k) ? k : JSON.stringify(k)} = ${lit(v)}`);
  }
  return out.join("\n");
}
