// Speakers, as the board draws it: every output this computer knows, by zone, with a filter (All,
// Bluetooth, Wired, HDMI) and Find speakers; while it looks, the speakers nearby in pairing mode, to pair;
// Bluetooth speakers paired but not connected, to connect. Beside the list, the selected one: its name
// (rename), the zone it plays in (moving it takes it out of one zone and into another), connection, codec
// (and why, when codecs are chosen automatically), lag, battery; re-measure, trust, disconnect, forget.
// Under the list: the group's switches for speakers, and guests' phones as speakers with their links.
// Search is the header's command bar (usePageSearch): typing filters the list and lights the matched
// letters; the filter and Find speakers sit in the list's own toolbar.
import { usePresence } from "../ui/Motion";
import { useCallback, useEffect, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import {
  Banner,
  SegmentedControl,
  SegmentedControlItem,
  Switch,
  Text,
} from "../ui/kit";
import { SpeakerIcon } from "./home/SpeakerIcon";
import { SOURCE_WORDS } from "./home/words";
import { GuestSpeakerLink } from "./Remote";
import { useZones } from "./Zones";
import { usePageSearch } from "./nav";

/** The name with the letters that matched the search lit. */
function Lit({ text, q }: { text: string; q: string }) {
  const i = q ? text.toLowerCase().indexOf(q) : -1;
  if (i < 0) return <>{text}</>;
  return (
    <>
      {text.slice(0, i)}
      <mark className="g-lit">{text.slice(i, i + q.length)}</mark>
      {text.slice(i + q.length)}
    </>
  );
}

interface OutputRow {
  id: string;
  name: string;
  own_name?: string; // present when renamed: what it calls itself
  kind: string;
  backend: string;
  in_group: boolean;
  known?: boolean;
  battery?: number;
  zone?: string; // another zone plays it
  codec?: string; // Bluetooth: the codec it plays now
  codecs?: string[]; // and the ones it can be switched to
  codec_reason?: string; // codec policy auto: why the daemon chose it
}
interface BtRow {
  address: string;
  name: string;
  paired: boolean;
  trusted: boolean;
  connected: boolean;
  audio_sink?: boolean;
  battery?: number;
  rssi?: number;
}
interface Guest {
  id: string;
  name: string;
  scope?: string;
  expires_at?: number;
}

const CODEC_LABELS = {
  sbc: "SBC",
  aac: "AAC",
  aptx: "aptX",
  aptx_hd: "aptX HD",
  ldac: "LDAC",
} as const;
type Codec = keyof typeof CODEC_LABELS;
const isCodec = (c: string): c is Codec => c in CODEC_LABELS;
const codecLabel = (c: string) => (isCodec(c) ? CODEC_LABELS[c] : c);

// Spelled out, so every method this interface sends is written in it whole (scripts/check_parity.py).
const BT_OPS = {
  pair: "device.pair",
  connect: "device.connect",
  disconnect: "device.disconnect",
  trust: "device.trust",
  forget: "device.forget",
} as const;

type Filter = "all" | "bluetooth" | "wired" | "hdmi";
const WIRED = new Set(["builtin", "jack", "usb"]);
const shownBy = (f: Filter, kind: string) =>
  f === "all" || (f === "wired" ? WIRED.has(kind) : f === kind);
const KIND_LABELS: Record<string, string> = {
  bluetooth: "Bluetooth",
  builtin: "Built-in",
  jack: "Headphone jack",
  hdmi: "HDMI",
  usb: "USB",
  virtual: "Guest phone",
};
// A Bluetooth output's id ends with the speaker's address.
const addressOf = (id: string) =>
  /([0-9A-F]{2}(:[0-9A-F]{2}){5})$/i.exec(id)?.[1]?.toUpperCase();
const zoneTitle = (z: string) => (z === "main" ? "Main zone" : z);

function Battery({ pct }: { pct?: number }) {
  if (pct === undefined)
    return <span className="g-batt g-batt-none" aria-hidden="true" />;
  return (
    <span className="g-batt" role="img" aria-label={`battery ${pct} %`}>
      <i
        style={{
          width: `${pct}%`,
          background: pct < 25 ? "var(--g-warn)" : "var(--g-ok)",
        }}
      />
    </span>
  );
}

function Rename({ row, onDone }: { row: OutputRow; onDone: () => void }) {
  const { act } = useHuysync();
  const [name, setName] = useState(row.name);
  const send = async (to: string) => {
    const r = await act(
      "device.rename",
      { id: row.id, name: to },
      to ? `Renamed to ${to}` : "Back to its own name",
    );
    if (r !== null) onDone();
  };
  return (
    <form
      className="g-rename"
      onSubmit={(e) => {
        e.preventDefault();
        if (name.trim()) void send(name.trim());
      }}
    >
      <label className="g-sr" htmlFor={`rename-${row.id}`}>
        New name for {row.name}
      </label>
      <input
        id={`rename-${row.id}`}
        className="g-input"
        value={name}
        maxLength={64}
        autoFocus
        data-testid="rename-input"
        onChange={(e) => setName(e.target.value)}
      />
      <button type="submit" className="g-btn g-btn-primary g-btn-sm">
        Save
      </button>
      {row.own_name && (
        <button
          type="button"
          className="g-btn g-btn-ghost g-btn-sm"
          onClick={() => void send("")}
        >
          {`Back to “${row.own_name}”`}
        </button>
      )}
      <button
        type="button"
        className="g-btn g-btn-ghost g-btn-sm"
        onClick={onDone}
      >
        Cancel
      </button>
    </form>
  );
}

export function Speakers() {
  const [query, setQuery] = useState("");
  const [sheet, setSheet] = useState(false);
  const { call, act, events, state, telemetry, zone, computer } = useHuysync();
  const { zones, refresh: refreshZones } = useZones();
  const [outputs, setOutputs] = useState<OutputRow[]>([]);
  const [bt, setBt] = useState<BtRow[]>([]);
  const [guests, setGuests] = useState<Guest[]>([]);
  const [hasAddress, setHasAddress] = useState(false);
  const [scanning, setScanning] = useState(false);
  const [filter, setFilter] = useState<Filter>("all");
  const [sel, setSel] = useState<string | null>(null);
  const [folded, setFolded] = useState<Record<string, boolean>>({});
  const [forget, setForget] = useState(false);
  const [renaming, setRenaming] = useState(false);
  const [codecNote, setCodecNote] = useState<{
    title: string;
    text: string;
  } | null>(null);

  const refresh = useCallback(async () => {
    try {
      const r = (await call("device.list", {})) as {
        outputs: OutputRow[];
        bluetooth: BtRow[];
      };
      setOutputs(r.outputs);
      setBt(r.bluetooth);
    } catch {
      // not connected yet
    }
  }, [call]);
  const loadGuests = useCallback(async () => {
    try {
      const r = (await call("remote.status", {})) as {
        urls?: string[];
        devices?: Guest[];
      };
      setHasAddress(!!r.urls?.length);
      setGuests((r.devices ?? []).filter((d) => d.scope === "speaker"));
    } catch {
      setGuests([]);
    }
  }, [call]);
  useEffect(() => {
    void refresh();
    void loadGuests();
    const t = setInterval(() => void refresh(), 3000);
    return () => clearInterval(t);
  }, [refresh, loadGuests]);

  const last = events[0];
  useEffect(() => {
    if (!last) return;
    const type = String(last.type);
    if (
      ["device_changed", "group_changed", "job", "codec_changed"].includes(type)
    )
      void refresh();
    if (type === "codec_changed") {
      const title = `${String(last.id)} now plays ${codecLabel(String(last.codec))}`;
      setCodecNote(
        last.latency_ms !== undefined
          ? { title, text: "Its delay was measured before with this codec." }
          : last.job !== undefined
            ? {
                title,
                text: "Its delay changes with the codec, so it is being measured again.",
              }
            : last.measure !== undefined
              ? {
                  title,
                  text: "Its delay changes with the codec: measure it again from Room.",
                }
              : null,
      );
    }
  }, [last, refresh]);

  const op = (verb: keyof typeof BT_OPS, address: string) =>
    act(BT_OPS[verb], { address }, `${verb} ${address}: started`).then(() =>
      refresh(),
    );
  const zoneOf = (o: OutputRow): string | null =>
    o.in_group ? zone : (o.zone ?? null);
  const zoneNames = zones.length ? zones.map((z) => z.name) : [zone];
  const present = usePresence(outputs, (o) => o.id);
  const needle = query.trim().toLowerCase();
  const shown = outputs.filter(
    (o) => shownBy(filter, o.kind) && (!needle || `${o.name} ${o.id}`.toLowerCase().includes(needle)),
  );
  const groups = [
    ...zoneNames.map((z) => ({
      key: z,
      title: zoneTitle(z),
      items: shown.filter((o) => zoneOf(o) === z),
    })),
    {
      key: "",
      title: "Not in a zone",
      items: shown.filter((o) => !zoneOf(o)),
    },
  ].filter((g) => g.items.length > 0 || g.key === zone);
  const outputAddresses = new Set(
    outputs.map((o) => addressOf(o.id)).filter(Boolean),
  );
  const showBt = filter === "all" || filter === "bluetooth";
  const nearby = showBt
    ? bt.filter((d) => !d.paired && d.audio_sink !== false)
    : [];
  const matches = (name: string, id: string) => !needle || `${name} ${id}`.toLowerCase().includes(needle);
  const allAsleep = bt.filter(
    (d) => d.paired && !outputAddresses.has(d.address.toUpperCase()),
  );
  const asleep = showBt ? allAsleep.filter((d) => matches(d.name, d.address)) : [];
  const countOf = (f: Filter) =>
    outputs.filter((o) => shownBy(f, o.kind)).length + (f === "all" || f === "bluetooth" ? allAsleep.length : 0);
  const total = countOf("all");
  const selOut = outputs.find((o) => o.id === sel) ?? null;
  const selBt = selOut
    ? (bt.find((d) => d.address.toUpperCase() === addressOf(selOut.id)) ?? null)
    : (bt.find((d) => d.address === sel) ?? null);
  const pick = (id: string) => {
    setSel(id);
    setForget(false);
    setRenaming(false);
    // On a narrow screen the details slide up as a sheet instead of waiting below the list.
    if (window.matchMedia?.("(max-width: 860px)").matches) setSheet(true);
  };
  const search = usePageSearch({
    placeholder: "Search speakers, or tell HuygenSync what to do",
    group: "Speakers",
    onQuery: setQuery,
    suggest: (q) => {
      const rows = [
        ...outputs.map((o) => ({
          id: o.id,
          name: o.name || o.id,
          about: [KIND_LABELS[o.kind] ?? o.kind, zoneOf(o) ? zoneTitle(zoneOf(o)!) : "not in a zone"].join(", "),
          test: `device-${o.id}`,
        })),
        ...allAsleep.map((d) => ({ id: d.address, name: d.name || d.address, about: "Bluetooth, paired", test: `bt-${d.address}` })),
      ];
      return rows
        .filter((r) => `${r.name} ${r.id}`.toLowerCase().includes(q))
        .map((r) => ({
          key: r.id,
          label: r.name,
          about: r.about,
          pick: () => {
            pick(r.id);
            document.querySelector(`[data-testid="${r.test}"]`)?.scrollIntoView({ block: "center", behavior: "smooth" });
          },
        }));
    },
  });
  const shownCount = shown.length + asleep.length;

  // Moving an output: out of the zone that plays it, then into the one picked (none: it just leaves).
  const move = async (o: OutputRow, to: string | null) => {
    const from = zoneOf(o);
    if (from === to) return;
    if (from) {
      const left = await act(
        "group.remove",
        { id: o.id },
        to ? undefined : `${o.name} left ${zoneTitle(from)}`,
        from,
      );
      if (left === null) return;
    }
    if (to)
      await act(
        "group.add",
        { id: o.id },
        `${o.name} now plays in ${zoneTitle(to)}`,
        to,
      );
    void refresh();
    void refreshZones();
  };

  const phaseOf = new Map(present.map((p) => [p.key, p.phase]));
  const lagOf = (o: OutputRow) =>
    o.in_group ? state?.outputs[o.id]?.latency_ms : undefined;
  const codecs = (selOut?.codecs ?? []).filter(isCodec);

  return (
    <div className="g-home g-spk">
      <div className="g-col">
        {codecNote && (
          <Banner
            status="info"
            title={codecNote.title}
            description={codecNote.text}
            isDismissable
            onDismiss={() => setCodecNote(null)}
            data-testid="codec-note"
          />
        )}
        <section
          className="g-card g-speakers"
          aria-label="Every speaker"
          data-testid="outputs"
        >
          <div className="g-spk-tools">
            <SegmentedControl
              label="Show"
              hideLabel
              size="sm"
              value={filter}
              onChange={(v) => setFilter(v as Filter)}
              data-testid="speaker-filter"
            >
              <SegmentedControlItem value="all" label="All" count={countOf("all")} />
              <SegmentedControlItem value="bluetooth" label="Bluetooth" count={countOf("bluetooth")} />
              <SegmentedControlItem value="wired" label="Wired" count={countOf("wired")} />
              <SegmentedControlItem value="hdmi" label="HDMI" count={countOf("hdmi")} />
            </SegmentedControl>
            {needle && (
              <span className="g-spk-showing" data-testid="speaker-showing">
                Showing {shownCount} of {total} for “{query.trim()}”
                <button type="button" className="g-link-btn" onClick={search.clear}>
                  Clear
                </button>
              </span>
            )}
            <button
              type="button"
              className="g-btn g-btn-primary g-btn-md g-spk-find"
              aria-pressed={scanning}
              data-testid="scan"
              onClick={() =>
                void act("device.scan", { on: !scanning }).then((r) => {
                  if (r !== null) setScanning(!scanning);
                })
              }
            >
              {scanning && <span className="g-spin" aria-hidden="true" />}
              {scanning ? "Stop looking" : "Find speakers"}
            </button>
          </div>
          {(scanning || nearby.length > 0) && (
            <div className="g-nearby" data-testid="bluetooth">
              <div className="g-speakers-head">
                <span className="g-label">Nearby, not paired</span>
                {scanning && <span className="g-spin" aria-hidden="true" />}
              </div>
              {nearby.map((d) => (
                <div key={d.address} className="g-avail g-thin g-nearby-row">
                  <SpeakerIcon kind="bluetooth" />
                  <span className="g-ri-name">
                    <span>{d.name || d.address}</span>
                    <span className="g-c-tertiary g-s-sm">
                      {`Bluetooth, in pairing mode${d.rssi !== undefined ? `, ${d.rssi} dBm` : ""}`}
                    </span>
                  </span>
                  <button
                    type="button"
                    className="g-btn g-btn-primary g-btn-sm"
                    data-testid={`pair-${d.address}`}
                    onClick={() => void op("pair", d.address)}
                  >
                    Pair
                  </button>
                </div>
              ))}
              {scanning && nearby.length === 0 && (
                <div className="g-c-tertiary g-nearby-empty">
                  Looking: put the speaker in pairing mode.
                </div>
              )}
            </div>
          )}
          {groups.some((g) => g.items.length > 0) && (
            <div className="g-spk-cols g-label" aria-hidden="true">
              <span />
              <span>Name</span>
              <span>State</span>
              <span className="g-num-head">Delay</span>
              <span />
            </div>
          )}
          {groups.map((g) => {
            const open = !folded[g.key];
            return (
              <div key={g.key || "none"} className="g-spk-group" data-scroll-label={g.title}>
                <button
                  type="button"
                  className="g-acc-h"
                  aria-expanded={open}
                  onClick={() => setFolded({ ...folded, [g.key]: open })}
                >
                  <span className="g-label g-c-secondary">
                    {g.key === zone ? `${g.title}, shown` : g.title}
                  </span>
                  <span className="g-label">{g.items.length}</span>
                </button>
                {open &&
                  g.items.map((o) => {
                    const lag = lagOf(o);
                    return (
                      <button
                        key={o.id}
                        type="button"
                        className={`g-hb g-spk-row${phaseOf.get(o.id) === "in" ? " g-arrived" : ""}`}
                        aria-pressed={sel === o.id}
                        data-testid={`device-${o.id}`}
                        onClick={() => pick(o.id)}
                      >
                        <SpeakerIcon kind={o.kind} />
                        <span className="g-ri-name">
                          <span>
                            <Lit text={o.name || o.id} q={needle} />
                          </span>
                          <span className="g-c-tertiary g-s-sm">
                            {[
                              KIND_LABELS[o.kind] ?? o.kind,
                              o.codec ? codecLabel(o.codec) : null,
                            ]
                              .filter(Boolean)
                              .join(", ")}
                          </span>
                        </span>
                        <span className="g-ri-state">
                          <i
                            style={{
                              background: zoneOf(o)
                                ? "var(--g-ok)"
                                : "var(--g-ink-3)",
                            }}
                          />
                          {zoneOf(o) ? "Playing" : "Idle"}
                        </span>
                        <span className="g-num g-ri-vol">
                          {lag !== undefined ? `${lag.toFixed(0)} ms` : "–"}
                        </span>
                        <Battery pct={o.battery} />
                      </button>
                    );
                  })}
              </div>
            );
          })}
          {asleep.length > 0 && (
            <div className="g-spk-group" data-scroll-label="Paired, not connected">
              <div className="g-acc-h g-acc-static">
                <span className="g-label g-c-secondary">
                  Paired, not connected
                </span>
                <span className="g-label">{asleep.length}</span>
              </div>
              {asleep.map((d) => (
                <button
                  key={d.address}
                  type="button"
                  className="g-hb g-spk-row"
                  aria-pressed={sel === d.address}
                  data-testid={`bt-${d.address}`}
                  onClick={() => pick(d.address)}
                >
                  <SpeakerIcon kind="bluetooth" />
                  <span className="g-ri-name">
                    <span>
                      <Lit text={d.name || d.address} q={needle} />
                    </span>
                    <span className="g-c-tertiary g-s-sm g-num">
                      {d.address}
                    </span>
                  </span>
                  <span className="g-ri-state">
                    <i style={{ background: "var(--g-ink-3)" }} />
                    {d.connected
                      ? "Connected"
                      : d.trusted
                        ? "Paired"
                        : "Not trusted"}
                  </span>
                  <span className="g-num g-ri-vol">
                    {d.rssi !== undefined ? `${d.rssi} dBm` : "–"}
                  </span>
                  <Battery pct={d.battery} />
                </button>
              ))}
            </div>
          )}
          {shown.length === 0 && asleep.length === 0 && !scanning && (
            <div className="g-c-tertiary g-nearby-empty">
              {needle
                ? `No speaker matches “${query.trim()}”.`
                : filter === "all"
                  ? "No speakers yet. Find speakers looks for Bluetooth ones in pairing mode."
                  : "None of this kind."}
            </div>
          )}
        </section>

        <section
          className="g-card g-pad"
          aria-label="How the group treats speakers"
        >
          <div className="g-stack g-stack-tight">
            <Switch
              label="Choose codecs automatically, so the group fits the radio"
              value={state?.group.codec_policy === "auto"}
              onChange={(v) =>
                void act(
                  "group.configure",
                  { codec_policy: v ? "auto" : "fixed" },
                  v
                    ? "Codecs are now chosen so the group fits the radio"
                    : "Codecs stay as you set them",
                )
              }
              data-testid="codec-policy"
            />
            <Switch
              label="Known speakers rejoin by themselves"
              value={state?.group.auto_join ?? true}
              onChange={(v) => void act("group.configure", { auto_join: v })}
              data-testid="auto-join"
            />
            <Switch
              label="Check timing while music plays (the microphone listens)"
              value={state?.group.self_heal?.enabled ?? false}
              onChange={(v) =>
                void act(
                  "group.configure",
                  { self_heal: v },
                  v
                    ? "Timing is checked quietly while music plays; the microphone listens"
                    : "The microphone stays off during playback",
                )
              }
              data-testid="self-heal"
            />
          </div>
        </section>

        {computer && (
          <section
            className="g-card g-pad"
            aria-label="Guests' phones as speakers"
          >
            <div className="g-speakers-head">
              <span className="g-label">Guests&apos; phones</span>
              <span className="g-label">{`${guests.length} of 8`}</span>
            </div>
            {guests.map((g) => (
              <div key={g.id} className="g-row-between g-guest">
                <span className="g-ri-name">
                  <span>{g.name}</span>
                  <span className="g-c-tertiary g-s-sm">
                    {g.expires_at
                      ? `link ends at ${new Date(g.expires_at * 1000).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" })}`
                      : "guest speaker"}
                  </span>
                </span>
                <button
                  type="button"
                  className="g-btn g-btn-ghost g-btn-sm"
                  onClick={() =>
                    void act(
                      "remote.revoke",
                      { id: g.id },
                      `${g.name} can no longer play`,
                    ).then(() => loadGuests())
                  }
                >
                  Revoke
                </button>
              </div>
            ))}
            {guests.length === 0 && (
              <Text color="tertiary" size="sm">
                None yet. A guest&apos;s phone joins as a speaker from a link
                you show it.
              </Text>
            )}
            <GuestSpeakerLink
              hasAddress={hasAddress}
              onInvited={() => void loadGuests()}
            />
            {!hasAddress && (
              <Text color="tertiary" size="sm">
                Turn on the phone remote in Settings first: guests reach this
                computer through it.
              </Text>
            )}
          </section>
        )}
      </div>

      {sheet && selOut && <div className="g-scrim g-spk-scrim" onClick={() => setSheet(false)} aria-hidden="true" />}
      <aside
        className="g-card g-inspector"
        aria-label="Speaker details"
        data-testid="speaker-details"
        data-sheet={sheet && selOut ? "open" : undefined}
      >
        {sheet && selOut && (
          <div className="g-sheet-bar">
            <div className="g-sheet-grab" aria-hidden="true" />
            <button type="button" className="g-icon-btn" aria-label="Close details" onClick={() => setSheet(false)}>
              ×
            </button>
          </div>
        )}
        {selOut ? (
          <>
            <div className="g-insp-head">
              <SpeakerIcon kind={selOut.kind} />
              <div className="g-ri-name">
                <span className="g-wide g-insp-title">
                  {selOut.name || selOut.id}
                </span>
                <span className="g-c-tertiary g-s-sm">
                  {selOut.own_name
                    ? `calls itself ${selOut.own_name}`
                    : (KIND_LABELS[selOut.kind] ?? selOut.kind)}
                </span>
              </div>
            </div>
            {renaming ? (
              <Rename
                key={selOut.id}
                row={selOut}
                onDone={() => {
                  setRenaming(false);
                  void refresh();
                }}
              />
            ) : null}
            <span className="g-label g-insp-label">Zone</span>
            <div className="g-chips" role="radiogroup" aria-label="Zone">
              {[...zoneNames, null].map((z) => (
                <button
                  key={z ?? "none"}
                  type="button"
                  role="radio"
                  className="g-chip"
                  aria-checked={zoneOf(selOut) === z}
                  data-testid={`move-${z ?? "none"}`}
                  onClick={() => void move(selOut, z)}
                >
                  {z === null ? "None" : zoneTitle(z)}
                </button>
              ))}
            </div>
            <div className="g-meta-list">
              <div>
                <span>Connection</span>
                <b>
                  {selBt
                    ? selBt.connected
                      ? "Bluetooth, connected"
                      : "Bluetooth"
                    : `${KIND_LABELS[selOut.kind] ?? selOut.kind}, ${selOut.backend}`}
                </b>
              </div>
              <div>
                <span>Codec</span>
                <b>
                  {codecs.length > 1 ? (
                    <span
                      className="g-seg g-seg-sm"
                      role="radiogroup"
                      aria-label={`Codec of ${selOut.name}; switching drops the sound for a moment`}
                      data-testid={`codec-${selOut.id}`}
                    >
                      {codecs.map((c) => (
                        <button
                          key={c}
                          type="button"
                          role="radio"
                          aria-checked={c === selOut.codec}
                          className={
                            c === selOut.codec
                              ? "g-seg-item g-on"
                              : "g-seg-item"
                          }
                          onClick={() => {
                            if (c === selOut.codec) return;
                            void act(
                              "device.set_codec",
                              { id: selOut.id, codec: c },
                              `${selOut.name}: switching to ${codecLabel(c)}; it drops out for a moment`,
                            ).then(() => refresh());
                          }}
                        >
                          {codecLabel(c)}
                        </button>
                      ))}
                    </span>
                  ) : selOut.codec ? (
                    codecLabel(selOut.codec)
                  ) : (
                    "–"
                  )}
                </b>
              </div>
              {selOut.codec_reason && (
                <div>
                  <span>Chosen because</span>
                  <b>{selOut.codec_reason}</b>
                </div>
              )}
              <div>
                <span>Lag</span>
                <b className="g-num">
                  {lagOf(selOut) !== undefined
                    ? `${lagOf(selOut)!.toFixed(0)} ms`
                    : zoneOf(selOut)
                      ? `in ${zoneTitle(zoneOf(selOut)!)}`
                      : "not playing"}
                </b>
              </div>
              {selOut.in_group && state?.outputs[selOut.id] && (
                <div>
                  <span>Measured</span>
                  <b>
                    {SOURCE_WORDS[state.outputs[selOut.id]!.latency_source] ??
                      state.outputs[selOut.id]!.latency_source}
                  </b>
                </div>
              )}
              <div>
                <span>Clock</span>
                <b className="g-num">
                  {(() => {
                    const d = telemetry?.devices.find(
                      (x) => x.id === selOut.id,
                    );
                    return d
                      ? `${d.trim_ppm >= 0 ? "+" : ""}${d.trim_ppm.toFixed(0)} ppm`
                      : "–";
                  })()}
                </b>
              </div>
              <div>
                <span>Battery</span>
                <b className="g-num">
                  {selOut.battery !== undefined
                    ? `${selOut.battery} %`
                    : selBt
                      ? "not reported"
                      : "mains"}
                </b>
              </div>
            </div>
            <div className="g-insp-actions">
              <button
                type="button"
                className="g-btn g-btn-secondary g-btn-big"
                data-testid="rename"
                onClick={() => setRenaming(true)}
              >
                Rename
              </button>
              {selOut.in_group && (
                <button
                  type="button"
                  className="g-btn g-btn-secondary g-btn-big"
                  onClick={() =>
                    void act(
                      "calibration.start",
                      { devices: [selOut.id] },
                      `measuring ${selOut.name}`,
                    )
                  }
                >
                  Re-measure
                </button>
              )}
              {selBt?.paired && !selBt.trusted && (
                <button
                  type="button"
                  className="g-btn g-btn-secondary g-btn-big"
                  onClick={() => void op("trust", selBt.address)}
                >
                  Trust
                </button>
              )}
              {selBt?.connected && (
                <button
                  type="button"
                  className="g-btn g-btn-secondary g-btn-big"
                  onClick={() => void op("disconnect", selBt.address)}
                >
                  Disconnect
                </button>
              )}
              {selBt &&
                (forget ? (
                  <div className="g-confirm g-thin g-span">
                    <span>{`Forget ${selOut.name}? It is unpaired from this computer and leaves its zone.`}</span>
                    <button
                      type="button"
                      className="g-btn g-btn-ghost g-btn-sm"
                      onClick={() => setForget(false)}
                    >
                      Keep
                    </button>
                    <button
                      type="button"
                      className="g-btn g-btn-sm g-btn-bad"
                      onClick={() =>
                        void op("forget", selBt.address).then(() =>
                          setSel(null),
                        )
                      }
                    >
                      Forget
                    </button>
                  </div>
                ) : (
                  <button
                    type="button"
                    className="g-btn g-btn-danger g-btn-big g-span"
                    onClick={() => setForget(true)}
                  >
                    Forget this speaker
                  </button>
                ))}
            </div>
          </>
        ) : selBt ? (
          <>
            <div className="g-insp-head">
              <SpeakerIcon kind="bluetooth" />
              <div className="g-ri-name">
                <span className="g-wide g-insp-title">
                  {selBt.name || selBt.address}
                </span>
                <span className="g-c-tertiary g-s-sm g-num">
                  {selBt.address}
                </span>
              </div>
            </div>
            <div className="g-meta-list">
              <div>
                <span>State</span>
                <b>
                  {selBt.connected
                    ? "connected, no output yet"
                    : selBt.paired
                      ? "paired"
                      : "new"}
                </b>
              </div>
              <div>
                <span>Signal</span>
                <b className="g-num">
                  {selBt.rssi !== undefined ? `${selBt.rssi} dBm` : "–"}
                </b>
              </div>
              <div>
                <span>Battery</span>
                <b className="g-num">
                  {selBt.battery !== undefined ? `${selBt.battery} %` : "–"}
                </b>
              </div>
            </div>
            <div className="g-insp-actions">
              {selBt.paired && !selBt.connected && (
                <button
                  type="button"
                  className="g-btn g-btn-primary g-btn-big"
                  onClick={() => void op("connect", selBt.address)}
                >
                  Connect
                </button>
              )}
              {selBt.connected && (
                <button
                  type="button"
                  className="g-btn g-btn-secondary g-btn-big"
                  onClick={() => void op("disconnect", selBt.address)}
                >
                  Disconnect
                </button>
              )}
              {selBt.paired && !selBt.trusted && (
                <button
                  type="button"
                  className="g-btn g-btn-secondary g-btn-big"
                  onClick={() => void op("trust", selBt.address)}
                >
                  Trust
                </button>
              )}
              <button
                type="button"
                className="g-btn g-btn-danger g-btn-big g-span"
                onClick={() =>
                  void op("forget", selBt.address).then(() => setSel(null))
                }
              >
                Forget this speaker
              </button>
            </div>
          </>
        ) : (
          <div className="g-c-tertiary g-insp-empty">
            Pick a speaker to see its zone, codec and timing.
          </div>
        )}
      </aside>
    </div>
  );
}
