// What plays: the source's name, whether it is sounding, the scene, night mode and loudness, every
// source the daemon offers (and Stop), and each input's level when several are mixed. A source that needs
// something to know (a file's path, a pipe's format, a sender's key) opens its form under the buttons;
// the rest play when pressed.
import { pickFile } from "../api/pick";
import { Sheet } from "../ui/Overlay";
import { useEffect, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import {
  Button,
  Card,
  Heading,
  SegmentedControl,
  SegmentedControlItem,
  Switch,
  Text,
  TextInput,
} from "../ui/kit";
import { bySourceOrder, sourceLook, sourceTitle } from "../ui/sources";
import { GainSlider } from "./controls";

const WITH_FORM = ["file", "pipe", "network", "mix"];
// What a mix can hold from here: the sources that need no settings.
const MIXABLE = ["tone", "click", "loopback", "capture"];
const FORMATS = ["s16", "s24", "s32", "f32"] as const;
type Format = (typeof FORMATS)[number];

// A sender proves itself with this key: 32 random bytes, as the daemon wants them (64 hex digits).
export function newToken(): string {
  const b = new Uint8Array(32);
  crypto.getRandomValues(b);
  return Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
}

// The raw PCM a pipe or a sender delivers: rate, channels and sample format.
function PcmFormat({
  rate,
  channels,
  format,
  set,
}: {
  rate: string;
  channels: string;
  format: Format;
  set: (p: { rate?: string; channels?: string; format?: Format }) => void;
}) {
  return (
    <>
      <TextInput
        label="Sample rate (Hz)"
        value={rate}
        onChange={(v) => set({ rate: v })}
      />
      <SegmentedControl
        label="Channels"
        size="sm"
        value={channels}
        onChange={(v) => set({ channels: v })}
      >
        <SegmentedControlItem value="1" label="Mono" />
        <SegmentedControlItem value="2" label="Stereo" />
      </SegmentedControl>
      <SegmentedControl
        label="Samples"
        size="sm"
        value={format}
        onChange={(v) => set({ format: v as Format })}
      >
        {FORMATS.map((f) => (
          <SegmentedControlItem key={f} value={f} label={f} />
        ))}
      </SegmentedControl>
    </>
  );
}

// What each source's sheet is called.
const SOURCE_TITLES: Record<string, string> = {
  file: "Play a file",
  pipe: "Play from a pipe",
  network: "Play from the network",
  capture: "Play what this computer plays",
};

function MixForm({ kinds, onDone }: { kinds: string[]; onDone: () => void }) {
  const { act } = useHuysync();
  const offered = MIXABLE.filter((k) => kinds.includes(k));
  const [picked, setPicked] = useState<string[]>([]);
  const [duck, setDuck] = useState("none");
  const play = async () => {
    const sources = picked.map((kind) => ({ kind }));
    const voice = picked.indexOf(duck);
    const params = voice >= 0 ? { sources, duck: { voice } } : { sources };
    if (
      (await act(
        "source.select",
        { kind: "mix", params },
        "Playing the mix",
      )) !== null
    )
      onDone();
  };
  return (
    <div className="g-source-form" data-testid="source-form-mix">
      {offered.map((k) => (
        <Switch
          key={k}
          label={`Mix in: ${sourceTitle(k)}`}
          value={picked.includes(k)}
          onChange={(on) =>
            setPicked(on ? [...picked, k] : picked.filter((x) => x !== k))
          }
          data-testid={`mix-pick-${k}`}
        />
      ))}
      <SegmentedControl
        label="Lower the others while this one sounds"
        size="sm"
        value={picked.includes(duck) ? duck : "none"}
        onChange={setDuck}
      >
        <SegmentedControlItem value="none" label="None" />
        {picked.map((k) => (
          <SegmentedControlItem key={k} value={k} label={sourceTitle(k)} />
        ))}
      </SegmentedControl>
      <div className="g-chips">
        <Button
          label="Play"
          size="sm"
          variant="primary"
          isDisabled={picked.length < 2}
          clickAction={play}
          data-testid="source-play-mix"
        />
        <Button label="Cancel" size="sm" variant="ghost" clickAction={onDone} />
      </div>
    </div>
  );
}

function SourceForm({ kind, onDone }: { kind: string; onDone: () => void }) {
  const { act, call, computer, say } = useHuysync();
  const [path, setPath] = useState("");
  // The desktop's file chooser opens on the computer itself; a phone, or a computer without one, types.
  const [chooser, setChooser] = useState(computer);
  const [choosing, setChoosing] = useState(false);
  const [loop, setLoop] = useState(false);
  const [pcm, setPcm] = useState<{
    rate: string;
    channels: string;
    format: Format;
  }>({ rate: "48000", channels: "2", format: "s16" });
  const [port, setPort] = useState("");
  const [token] = useState(newToken);
  const format = {
    rate: Number(pcm.rate),
    channels: Number(pcm.channels),
    format: pcm.format,
  };
  const play = async (picked?: string) => {
    const file = (picked ?? path).trim();
    const params =
      kind === "file"
        ? { path: file, loop }
        : kind === "pipe"
          ? { path: path.trim() || "-", ...format }
          : {
              token,
              ...format,
              ...(port.trim() ? { port: Number(port) } : {}),
            };
    if (
      (await act("source.select", { kind, params }, `Playing: ${sourceTitle(kind, kind === "file" ? file : "")}`)) !== null
    )
      onDone();
  };
  const ready =
    kind === "file"
      ? path.trim() !== ""
      : Number.isInteger(format.rate) && format.rate > 0;
  return (
    <div className="g-source-form" data-testid={`source-form-${kind}`}>
      {kind === "file" && (
        <>
          {chooser && (
            <button
              type="button"
              className="g-btn g-btn-primary g-btn-big g-src-choose"
              disabled={choosing}
              data-testid="source-choose-file"
              onClick={() =>
                void (async () => {
                  // The dialog opens on this computer's screen; the reply comes when a file is chosen.
                  setChoosing(true);
                  try {
                    const chosen = await pickFile(call, "audio");
                    setPath(chosen);
                    await play(chosen);
                  } catch (e) {
                    const kind = (e as { kind?: string }).kind;
                    if (kind === "unavailable") {
                      setChooser(false);
                      say("This computer has no file chooser HuygenSync can open: type the file's path", "warning");
                    } else if (kind !== "cancelled") say(e instanceof Error ? e.message : String(e), "error");
                  } finally {
                    setChoosing(false);
                  }
                })()
              }
            >
              {choosing ? "Choosing in the window that opened…" : "Choose a file…"}
            </button>
          )}
          <TextInput
            label={chooser ? "Or type its path" : "File on this computer"}
            value={path}
            onChange={setPath}
            placeholder="/home/you/Music/song.flac"
          />
          <Switch
            label="Play it again and again"
            value={loop}
            onChange={setLoop}
          />
        </>
      )}
      {kind === "pipe" && (
        <>
          <TextInput
            label="Pipe (a FIFO path; empty: the daemon's standard input)"
            value={path}
            onChange={setPath}
            placeholder="/tmp/huysync.fifo"
          />
          <PcmFormat {...pcm} set={(p) => setPcm({ ...pcm, ...p })} />
        </>
      )}
      {kind === "network" && (
        <>
          <TextInput
            label="Port (empty: any free one)"
            value={port}
            onChange={setPort}
            placeholder="any"
          />
          <PcmFormat {...pcm} set={(p) => setPcm({ ...pcm, ...p })} />
          <span className="g-field">
            <span className="g-label">Sender key (give it to the sender)</span>
            <code className="g-token" data-testid="source-token">
              {token}
            </code>
          </span>
          <Text color="tertiary" size="sm">
            Listens on this computer only (127.0.0.1).
          </Text>
        </>
      )}
      <div className="g-chips">
        <Button
          label="Play"
          size="sm"
          variant="primary"
          isDisabled={!ready}
          clickAction={() => play()}
          data-testid={`source-play-${kind}`}
        />
        <Button label="Cancel" size="sm" variant="ghost" clickAction={onDone} />
      </div>
    </div>
  );
}

export function SourceCard() {
  const { telemetry, state, call, act } = useHuysync();
  const e = telemetry?.engine;
  const [kinds, setKinds] = useState<{ kind: string; description: string }[]>(
    [],
  );
  useEffect(() => {
    void call("source.list", {})
      .then((r) =>
        setKinds(
          (r as { kinds?: { kind: string; description: string }[] }).kinds ??
            [],
        ),
      )
      .catch(() => setKinds([]));
  }, [call]);
  const [editing, setEditing] = useState<string | null>(null);
  const kind = state?.source.kind ?? "";
  const now = sourceLook(kind);
  const notes = [
    state?.group.scene.current
      ? `${state.group.scene.current} scene${state.group.scene.crossfading ? ", crossfading" : ""}`
      : null,
    state?.group.night ? "night mode" : null,
    state?.source.loudness.enabled && e?.loudness_gain_db !== undefined
      ? `loudness ${e.loudness_gain_db > 0 ? "+" : ""}${e.loudness_gain_db.toFixed(1)} dB`
      : null,
  ].filter(Boolean);
  return (
    <Card padding={4} data-testid="source-card">
      <div className="g-src-now">
        <span className="g-src-icon" data-on={e?.source_active || undefined}>
          <svg viewBox="0 0 24 24" aria-hidden="true">
            <path d={now.icon} />
          </svg>
        </span>
        <div className="g-src-what">
          {kind && <span className="g-label">{e?.source_active ? "Playing" : "Chosen, silent now"}</span>}
          <Heading level={3}>{sourceTitle(kind, state?.source.name)}</Heading>
          {(notes.length > 0 || now.about) && (
            <Text color="secondary" size="sm">
              {notes.length ? notes.join(" · ") : now.about}
            </Text>
          )}
        </div>
        {kind && (
          <Button
            label="Stop"
            size="sm"
            variant="ghost"
            clickAction={async () => void (await act("source.stop", {}))}
          />
        )}
      </div>
      <span className="g-label g-src-more">Play something else</span>
      <div className="g-src-grid">
        {[...kinds].sort((a, b) => bySourceOrder(a.kind, b.kind)).map((k) => {
          const look = sourceLook(k.kind);
          const on = state?.source.kind === k.kind || editing === k.kind;
          return (
            <button
              key={k.kind}
              type="button"
              className="g-src-tile"
              aria-pressed={on}
              data-testid={`source-${k.kind}`}
              onClick={() => {
                if (WITH_FORM.includes(k.kind)) {
                  setEditing(editing === k.kind ? null : k.kind);
                  return;
                }
                setEditing(null);
                void act("source.select", { kind: k.kind }, `Playing: ${look.title}`);
              }}
            >
              <svg viewBox="0 0 24 24" aria-hidden="true">
                <path d={look.icon} />
              </svg>
              <b>{look.title}</b>
              <small>{look.about || k.description}</small>
            </button>
          );
        })}
      </div>
      {editing && (
        <Sheet
          title={editing === "mix" ? "Several at once" : (SOURCE_TITLES[editing] ?? editing)}
          onClose={() => setEditing(null)}
        >
          {editing === "mix" ? (
            <MixForm kinds={kinds.map((k) => k.kind)} onDone={() => setEditing(null)} />
          ) : (
            <SourceForm key={editing} kind={editing} onDone={() => setEditing(null)} />
          )}
        </Sheet>
      )}
      {(state?.source.mix ?? []).map((m, i) => (
        <GainSlider
          key={`${m.kind}-${i}`}
          label={sourceTitle(m.kind)}
          gain={m.gain}
          onSend={(g) => void act("source.set_mix_gain", { index: i, gain: g })}
          testId={`mix-${i}`}
        />
      ))}
    </Card>
  );
}
