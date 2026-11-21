// Every output the daemon can play on, and the Bluetooth devices it knows: add, remove, scan, pair,
// connect, and the codec a Bluetooth speaker plays. Refreshed when the daemon announces a device or a Bluetooth job ends, and every few seconds.
import { useCallback, useEffect, useState } from "react";
import { Badge, Banner, Button, Card, Heading, Switch, Text } from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";

interface OutputRow {
  id: string;
  name: string;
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

// The codec a speaker plays, as a small choice when it offers more than one. Switching drops the sound
// for a moment, so the choice says so before it is made.
function CodecChoice({
  row,
  onPick,
}: {
  row: OutputRow;
  onPick: (codec: Codec) => void;
}) {
  const offered = (row.codecs ?? []).filter(isCodec);
  if (!row.codec) return <span className="g-label">–</span>;
  if (offered.length < 2)
    return <span className="g-num">{codecLabel(row.codec)}</span>;
  return (
    <div
      className="g-seg g-seg-sm"
      role="radiogroup"
      aria-label={`Codec of ${row.name || row.id}; switching drops the sound for a moment`}
      data-testid={`codec-${row.id}`}
    >
      {offered.map((c) => (
        <button
          key={c}
          type="button"
          role="radio"
          aria-checked={c === row.codec}
          className={c === row.codec ? "g-seg-item g-on" : "g-seg-item"}
          onClick={() => c !== row.codec && onPick(c)}
        >
          {codecLabel(c)}
        </button>
      ))}
    </div>
  );
}

// Spelled out, so every method this interface sends is written in it whole (scripts/check_parity.py).
const BT_OPS = {
  pair: "device.pair",
  connect: "device.connect",
  disconnect: "device.disconnect",
  trust: "device.trust",
  forget: "device.forget",
} as const;

export function Devices() {
  const { call, act, events, state } = useHuysync();
  const [outputs, setOutputs] = useState<OutputRow[]>([]);
  const [bt, setBt] = useState<BtRow[]>([]);
  const [scanning, setScanning] = useState(false);
  // After a codec switch: what happens to the speaker's timing (measured again, or should be).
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
      /* not connected yet */
    }
  }, [call]);
  useEffect(() => {
    void refresh();
    const t = setInterval(() => void refresh(), 3000);
    return () => clearInterval(t);
  }, [refresh]);
  const last = events[0];
  useEffect(() => {
    if (
      last &&
      (last.type === "device_changed" ||
        last.type === "group_changed" ||
        last.type === "job" ||
        last.type === "codec_changed")
    )
      void refresh();
    if (last?.type === "codec_changed") {
      const name =
        outputs.find((o) => o.id === last.id)?.name ?? String(last.id);
      const title = `${name} now plays ${codecLabel(String(last.codec))}`;
      if (last.reason !== undefined && last.latency_ms !== undefined)
        setCodecNote({
          title,
          text: `${String(last.reason)}; its delay was measured before with this codec.`,
        });
      else if (last.job !== undefined)
        setCodecNote({
          title,
          text: "Its delay changes with the codec, so it is being measured again.",
        });
      else if (last.measure !== undefined)
        setCodecNote({
          title,
          text: "Its delay changes with the codec: measure it again from Room.",
        });
      else setCodecNote(null);
    }
    // outputs is read for the name only; a new list must not show the note again
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [last, refresh]);
  const op = (verb: keyof typeof BT_OPS, address: string) =>
    act(BT_OPS[verb], { address }, `${verb} ${address}: started`).then(() =>
      refresh(),
    );
  const setCodec = (o: OutputRow, codec: Codec) =>
    act(
      "device.set_codec",
      { id: o.id, codec },
      `${o.name || o.id}: switching to ${codecLabel(codec)}; it drops out for a moment`,
    ).then(() => refresh());

  return (
    <>
      <Card padding={0} data-testid="outputs">
        <div className="hs-panel-title" style={{ padding: "16px 18px 4px" }}>
          <Heading level={3}>Outputs</Heading>
          <div className="hs-row" style={{ gap: 16 }}>
            <Switch
              label="Choose codecs automatically"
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
              label="Check timing while music plays"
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
            <Switch
              label="Known outputs rejoin by themselves"
              value={state?.group.auto_join ?? true}
              onChange={(v) => void act("group.configure", { auto_join: v })}
            />
          </div>
        </div>
        {outputs.length === 0 ? (
          <div style={{ padding: "4px 18px 18px" }}>
            <Text color="secondary">
              None found: connect a speaker or plug one in.
            </Text>
          </div>
        ) : (
          <div className="g-scroll">
            <table className="g-table" style={{ minWidth: 860 }}>
              <thead>
                <tr>
                  <th>Output</th>
                  <th>Kind</th>
                  <th>Where</th>
                  <th>Codec</th>
                  <th className="g-right">Battery</th>
                  <th className="g-right" />
                </tr>
              </thead>
              <tbody>
                {outputs.map((o) => (
                  <tr key={o.id} data-testid={`device-${o.id}`}>
                    <td>
                      <span
                        style={{ display: "flex", flexDirection: "column" }}
                      >
                        <span style={{ fontWeight: 600 }}>
                          {o.name || o.id}
                        </span>
                        <span className="g-label g-num">{o.id}</span>
                      </span>
                    </td>
                    <td className="g-c-secondary">{`${o.kind} · ${o.backend}`}</td>
                    <td>
                      {o.in_group ? (
                        <Badge variant="success" label="in group" />
                      ) : o.zone ? (
                        <Badge variant="neutral" label={`in ${o.zone}`} />
                      ) : o.known ? (
                        <Badge variant="info" label="known" />
                      ) : (
                        <span className="g-label">available</span>
                      )}
                    </td>
                    <td>
                      <span
                        style={{
                          display: "flex",
                          flexDirection: "column",
                          gap: 4,
                          alignItems: "flex-start",
                        }}
                      >
                        <CodecChoice
                          row={o}
                          onPick={(c) => void setCodec(o, c)}
                        />
                        {state?.group.codec_policy === "auto" &&
                          o.codec_reason && (
                            <span className="g-label">{o.codec_reason}</span>
                          )}
                      </span>
                    </td>
                    <td
                      className="g-right g-num"
                      style={{
                        color:
                          o.battery !== undefined && o.battery <= 15
                            ? "var(--g-bad)"
                            : undefined,
                      }}
                    >
                      {o.battery !== undefined ? `${o.battery} %` : "–"}
                    </td>
                    <td className="g-right">
                      {o.zone ? null : o.in_group ? (
                        <Button
                          label="Remove"
                          variant="ghost"
                          size="sm"
                          clickAction={async () =>
                            void (
                              await act("group.remove", { id: o.id }),
                              await refresh()
                            )
                          }
                        />
                      ) : (
                        <Button
                          label="Add to group"
                          variant="primary"
                          size="sm"
                          clickAction={async () =>
                            void (
                              await act("group.add", { id: o.id }),
                              await refresh()
                            )
                          }
                        />
                      )}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
        {codecNote && (
          <div style={{ padding: "0 18px 16px" }}>
            <Banner
              status="info"
              title={codecNote.title}
              description={codecNote.text}
              isDismissable
              onDismiss={() => setCodecNote(null)}
              data-testid="codec-note"
            />
          </div>
        )}
        {(state?.group.waiting ?? []).length > 0 && (
          <div style={{ padding: "0 18px 16px" }}>
            <Text
              color="secondary"
              size="sm"
            >{`Waiting for: ${state?.group.waiting.join(", ")} (they join when they appear)`}</Text>
          </div>
        )}
      </Card>
      <Card padding={0} data-testid="bluetooth">
        <div className="hs-panel-title" style={{ padding: "16px 18px 4px" }}>
          <Heading level={3}>Bluetooth</Heading>
          <Button
            label={scanning ? "Stop looking" : "Look for devices"}
            variant={scanning ? "secondary" : "primary"}
            size="sm"
            clickAction={async () => {
              const r = await act("device.scan", { on: !scanning });
              if (r !== null) setScanning(!scanning);
            }}
          />
        </div>
        {bt.length === 0 ? (
          <div style={{ padding: "4px 18px 18px" }}>
            <Text color="secondary">
              {scanning
                ? "Looking… put the speaker in pairing mode."
                : "None known yet."}
            </Text>
          </div>
        ) : (
          <div className="g-scroll">
            <table className="g-table" style={{ minWidth: 760 }}>
              <thead>
                <tr>
                  <th>Device</th>
                  <th>State</th>
                  <th className="g-right">Battery</th>
                  <th className="g-right">Signal</th>
                  <th className="g-right" />
                </tr>
              </thead>
              <tbody>
                {bt.map((d) => (
                  <tr key={d.address}>
                    <td>
                      <span
                        style={{ display: "flex", flexDirection: "column" }}
                      >
                        <span style={{ fontWeight: 600 }}>
                          {d.name || d.address}
                        </span>
                        <span className="g-label g-num">{d.address}</span>
                      </span>
                    </td>
                    <td>
                      <span className="hs-row" style={{ gap: 6 }}>
                        <Badge
                          variant={d.connected ? "success" : "neutral"}
                          label={
                            d.connected
                              ? "connected"
                              : d.paired
                                ? "paired"
                                : "new"
                          }
                        />
                        {d.paired && !d.trusted && (
                          <span className="g-label">not trusted</span>
                        )}
                        {d.audio_sink === false && (
                          <Badge variant="warning" label="not a speaker" />
                        )}
                      </span>
                    </td>
                    <td className="g-right g-num">
                      {d.battery !== undefined ? `${d.battery} %` : "–"}
                    </td>
                    <td className="g-right g-num g-c-secondary">
                      {d.rssi !== undefined ? `${d.rssi} dBm` : "–"}
                    </td>
                    <td className="g-right">
                      <div
                        className="hs-row"
                        style={{
                          gap: 6,
                          justifyContent: "flex-end",
                          flexWrap: "nowrap",
                        }}
                      >
                        {!d.paired && (
                          <Button
                            label="Pair"
                            size="sm"
                            variant="primary"
                            clickAction={() => op("pair", d.address)}
                          />
                        )}
                        {d.paired && !d.connected && (
                          <Button
                            label="Connect"
                            size="sm"
                            variant="primary"
                            clickAction={() => op("connect", d.address)}
                          />
                        )}
                        {d.connected && (
                          <Button
                            label="Disconnect"
                            size="sm"
                            variant="secondary"
                            clickAction={() => op("disconnect", d.address)}
                          />
                        )}
                        {d.paired && !d.trusted && (
                          <Button
                            label="Trust"
                            size="sm"
                            variant="ghost"
                            clickAction={() => op("trust", d.address)}
                          />
                        )}
                        <Button
                          label="Forget"
                          size="sm"
                          variant="ghost"
                          clickAction={() => op("forget", d.address)}
                        />
                      </div>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </Card>
    </>
  );
}
