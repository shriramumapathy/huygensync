// Sound, as the board draws it: tabs for the equalizer, listening, scenes, lip sync and what plays.
// Listening: night mode and its compressor, even loudness, clearer dialogue and mono, the sleep timer,
// the speakers' layout (surround from stereo, with the plan) and the hearing check. Scenes: apply, save,
// schedule, and what the scene in use holds. Lip sync: what video players are told and how that figure
// is made, then the check with the phone and the correction by hand.
import { useCallback, useEffect, useState, type CSSProperties } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { Switch, Text, TextInput } from "../ui/kit";
import { LiveSlider } from "./controls";
import { useHelpArea } from "./nav";
import { Equalizer } from "./Equalizer";
import { HearingCheck } from "./Hearing";
import { LayoutCard } from "./Layout";
import { LipsyncCard } from "./Lipsync";
import { SourceCard } from "./Source";

interface SceneRow {
  name: string;
  at?: string;
}

const TABS = [
  ["eq", "Equalizer"],
  ["listening", "Listening"],
  ["scenes", "Scenes"],
  ["lip", "Lip sync"],
  ["source", "What plays"],
] as const;
type Tab = (typeof TABS)[number][0];
const SLEEP = [0, 15, 30, 60, 90];

function Listening() {
  const { act, state, telemetry } = useHuysync();
  if (!state) return null;
  const c = state.group.compressor;
  const left = telemetry?.group.sleep_remaining_s ?? 0;
  const voice = state.group.voice;
  return (
    <div className="g-cards">
      <section className="g-card g-pad" aria-label="Night mode">
        <span className="g-label">Night mode</span>
        <Text color="tertiary" size="sm">
          Quiet passages come up, loud ones go down: speech stays clear at a low
          volume.
        </Text>
        <div className="g-stack g-stack-tight">
          <Switch
            label="Night mode"
            value={state.group.night}
            onChange={(v) => void act("group.night_mode", { on: v })}
            data-testid="night"
          />
          <Switch
            label="Compressor"
            value={c.enabled}
            onChange={(v) => void act("group.set_compressor", { enabled: v })}
          />
          <LiveSlider
            label="Threshold"
            value={c.threshold_db}
            min={-60}
            max={0}
            step={1}
            format={(v) => `${v} dB`}
            onSend={(v) =>
              void act("group.set_compressor", { threshold_db: v })
            }
          />
          <LiveSlider
            label="Ratio"
            value={c.ratio}
            min={1}
            max={20}
            step={0.5}
            format={(v) => `${v}:1`}
            onSend={(v) => void act("group.set_compressor", { ratio: v })}
          />
          <LiveSlider
            label="Makeup"
            value={c.makeup_db}
            min={0}
            max={24}
            step={0.5}
            format={(v) => `+${v} dB`}
            onSend={(v) => void act("group.set_compressor", { makeup_db: v })}
          />
        </div>
      </section>
      <section className="g-card g-pad" aria-label="Loudness">
        <span className="g-label">Even out loudness</span>
        <Text color="tertiary" size="sm">
          Tracks and sources of different loudness end at the same level.
        </Text>
        <div className="g-stack g-stack-tight">
          <Switch
            label="Even out loudness"
            value={state.source.loudness.enabled}
            onChange={(v) => void act("source.set_loudness", { enabled: v })}
          />
          <LiveSlider
            label="Target"
            value={state.source.loudness.target_lufs}
            min={-40}
            max={-5}
            step={1}
            format={(v) => `${v} LUFS`}
            onSend={(v) => void act("source.set_loudness", { target_lufs: v })}
          />
          {state.source.loudness.enabled &&
            telemetry?.engine.loudness_gain_db !== undefined && (
              <Text color="secondary" size="sm">
                {`now ${telemetry.engine.loudness_gain_db > 0 ? "+" : ""}${telemetry.engine.loudness_gain_db.toFixed(1)} dB`}
              </Text>
            )}
        </div>
      </section>
      <section className="g-card g-pad" aria-label="Dialogue">
        <span className="g-label">Dialogue</span>
        <Text color="tertiary" size="sm">
          Voices come forward, the music around them steps back. Mono plays the
          same on both sides.
        </Text>
        <div className="g-stack g-stack-tight">
          <Switch
            label="Clearer dialogue"
            value={voice?.dialogue ?? false}
            onChange={(v) => void act("group.set_voice", { dialogue: v })}
            data-testid="dialogue"
          />
          <LiveSlider
            label="Amount"
            value={voice?.amount ?? 0.5}
            min={0}
            max={1}
            step={0.05}
            format={(v) => `${Math.round(v * 100)} %`}
            onSend={(v) => void act("group.set_voice", { amount: v })}
            isDisabled={!voice?.dialogue}
          />
          <Switch
            label="Mono"
            value={voice?.mono ?? false}
            onChange={(v) => void act("group.set_voice", { mono: v })}
          />
        </div>
      </section>
      <section className="g-card g-pad" aria-label="Sleep timer">
        <span className="g-label">Sleep timer</span>
        <Text color="tertiary" size="sm">
          {left > 0
            ? `The music fades out and stops in ${Math.ceil(left / 60)} min.`
            : "Off. The music fades out and stops after the time you pick."}
        </Text>
        <div className="g-chips">
          {SLEEP.map((m) => (
            <button
              key={m}
              type="button"
              className="g-chip"
              aria-pressed={
                (m === 0 && left <= 0) ||
                (left > 0 && state.group.sleep_minutes === m)
              }
              onClick={() => void act("group.sleep", { minutes: m })}
            >
              {m === 0 ? "Off" : `${m} min`}
            </button>
          ))}
        </div>
      </section>
      <div className="g-span">
        <LayoutCard />
      </div>
      <div className="g-span">
        <HearingCheck />
      </div>
    </div>
  );
}

function Scenes() {
  const { call, act, state, events, zone } = useHuysync();
  const [scenes, setScenes] = useState<SceneRow[]>([]);
  const [name, setName] = useState("");
  const [times, setTimes] = useState<Record<string, string>>({});
  const refresh = useCallback(async () => {
    try {
      setScenes(
        ((await call("scene.list", {})) as { scenes: SceneRow[] }).scenes,
      );
    } catch {
      setScenes([]);
    }
  }, [call]);
  useEffect(() => void refresh(), [refresh]);
  const last = events[0];
  useEffect(() => {
    if (last?.type === "scene") void refresh();
  }, [last, refresh]);
  if (!state) return null;
  const current = state.group.scene.current;
  return (
    <div className="g-home">
      <div className="g-col">
        <section className="g-card g-pad" aria-label="Scenes">
          <span className="g-label">{`Scenes for ${zone === "main" ? "the main zone" : zone}`}</span>
          <div className="g-scene-list">
            {scenes.map((s) => (
              <div key={s.name} className="g-scene g-thin">
                <span className="g-ri-name">
                  <span>{s.name}</span>
                  <span className="g-c-tertiary g-s-sm">
                    {s.at ? `every day at ${s.at}` : "by hand"}
                  </span>
                </span>
                <span className="g-scene-time">
                  <label className="g-sr" htmlFor={`at-${s.name}`}>
                    {`Apply ${s.name} every day at (HH:MM, empty: never)`}
                  </label>
                  <input
                    id={`at-${s.name}`}
                    className="g-input g-input-sm"
                    placeholder="HH:MM"
                    value={times[s.name] ?? s.at ?? ""}
                    onChange={(e) =>
                      setTimes({ ...times, [s.name]: e.target.value })
                    }
                    onBlur={() => {
                      const at = (times[s.name] ?? s.at ?? "").trim();
                      if (at === (s.at ?? "")) return;
                      void act(
                        "scene.schedule",
                        { name: s.name, at },
                        at
                          ? `${s.name} every day at ${at}`
                          : `${s.name}: no schedule`,
                      ).then(() => refresh());
                    }}
                  />
                </span>
                <button
                  type="button"
                  className={
                    current === s.name
                      ? "g-btn g-btn-primary g-btn-sm"
                      : "g-btn g-btn-secondary g-btn-sm"
                  }
                  aria-pressed={current === s.name}
                  data-testid={`scene-${s.name}`}
                  onClick={() => void act("scene.apply", { name: s.name })}
                >
                  {current === s.name ? "In use" : "Apply"}
                </button>
              </div>
            ))}
            {scenes.length === 0 && (
              <Text color="tertiary">
                No scenes yet: set the zone up the way you like it and save it.
              </Text>
            )}
          </div>
          <form
            className="g-scene-save"
            onSubmit={(e) => {
              e.preventDefault();
              const n = name.trim();
              if (!n) return;
              void act("scene.save", { name: n }, `saved ${n}`).then(() => {
                setName("");
                void refresh();
              });
            }}
          >
            <TextInput
              label="Save the current sound as a scene"
              value={name}
              onChange={setName}
              placeholder="Movie, Party, Night…"
            />
            <button
              type="submit"
              className="g-btn g-btn-primary g-btn-md"
              disabled={!name.trim()}
              data-testid="save-scene"
            >
              Save scene
            </button>
          </form>
        </section>
      </div>
      <aside className="g-card g-inspector" aria-label="Active scene">
        <span className="g-label">Active scene</span>
        <span className="g-wide g-insp-title">
          {current
            ? `${current}${state.group.scene.crossfading ? ", fading in" : ""}`
            : "None"}
        </span>
        <div className="g-meta-list">
          <div>
            <span>Volume</span>
            <b className="g-num">{`${(20 * Math.log10(Math.max(state.engine.volume, 1e-4))).toFixed(1)} dB`}</b>
          </div>
          <div>
            <span>Equalizer</span>
            <b>
              {state.group.eq.bypass
                ? "off"
                : state.group.eq.bands.length === 0
                  ? "flat"
                  : state.group.eq.preset.replace("_", " ")}
            </b>
          </div>
          <div>
            <span>Night mode</span>
            <b>{state.group.night ? "on" : "off"}</b>
          </div>
          <div>
            <span>Speakers</span>
            <b>{String(state.group.members.length)}</b>
          </div>
        </div>
        <Text color="tertiary" size="sm">
          A scene keeps the volume, the equalizers, night mode, dialogue and the
          speakers&apos; levels. Applying one crossfades to it.
        </Text>
      </aside>
    </div>
  );
}

/** Why the figure: two lanes, Picture and Sound, each with its label in a column of its own. A sound sets off
 * and spends the speakers' delay getting out of them (the solid stretch); the picture is held back for the
 * same time (the hatched stretch), so the two reach the "together" line at the same moment, which flashes.
 * The stretches are drawn to scale with the figure and grow or shrink when it changes. */
function LipLine({ ms }: { ms: number }) {
  const span = Math.min(0.6, Math.max(0.06, (ms / 500) * 0.6));
  return (
    <div
      className="g-lipline"
      style={{ "--hold": span } as CSSProperties}
      role="img"
      aria-label={`The picture is held back ${ms.toFixed(0)} ms, as long as the sound takes to leave the speakers, so they arrive together`}
    >
      <span className="g-lipline-name">
        Picture
        <small>{`held ${ms.toFixed(0)} ms`}</small>
      </span>
      <span className="g-lipline-track" data-kind="picture">
        <span className="g-lipline-span" />
        <span className="g-lipline-clip" data-part="out">
          <span className="g-lipline-mover">
            <i />
          </span>
        </span>
        <span className="g-lipline-clip" data-part="in">
          <span className="g-lipline-mover">
            <i />
          </span>
        </span>
      </span>
      <span className="g-lipline-name">
        Sound
        <small>{`${ms.toFixed(0)} ms to leave the speakers`}</small>
      </span>
      <span className="g-lipline-track" data-kind="sound">
        <span className="g-lipline-span" />
        <span className="g-lipline-clip" data-part="out">
          <span className="g-lipline-mover">
            <i />
          </span>
        </span>
        <span className="g-lipline-clip" data-part="in">
          <span className="g-lipline-mover">
            <i />
          </span>
        </span>
      </span>
      <span />
      <span className="g-lipline-foot">
        <span>together</span>
      </span>
    </div>
  );
}

function LipSync() {
  const { state, say } = useHuysync();
  if (!state) return null;
  const told = state.engine.lipsync_ms ?? 0;
  const trim = state.engine.lipsync_trim_ms ?? 0;
  const group = state.engine.group_latency_ms;
  const lead = Math.max(0, told - trim - group);
  return (
    <div className="g-home">
      <div className="g-col">
        <section
          className="g-card g-pad g-lip"
          aria-label="Delay video by"
          data-testid="lipsync-figure"
        >
          <div className="g-lip-top">
            <div className="g-lip-figbox">
              <span className="g-label">Delay video by</span>
              <span className="g-lip-fig">
                <span className="g-num">{told.toFixed(0)}</span>
                <span className="g-c-tertiary">ms</span>
              </span>
            </div>
            <button
              type="button"
              className="g-btn g-btn-secondary g-btn-sm"
              data-testid="lipsync-copy"
              onClick={() => {
                const text = `${told.toFixed(0)}`;
                const copied = navigator.clipboard?.writeText(text);
                if (!copied) {
                  say("This browser would not copy: the figure is " + text + " ms", "warning");
                  return;
                }
                void copied.then(
                  () => say(`Copied ${text} ms: paste it into the player's audio delay`, "success", undefined, "lip-copy"),
                  () => say("This browser would not copy: the figure is " + text + " ms", "warning", undefined, "lip-copy"),
                );
              }}
            >
              Copy the figure
            </button>
          </div>
          <LipLine ms={told} />
          <Text color="tertiary" size="sm">
            Players that ask HuygenSync (its own player, the mpv and VLC
            add-ons) hold the picture back by this much, so it meets the sound.
            Others: copy the figure into their audio delay.
          </Text>
        </section>
        <LipsyncCard />
      </div>
      <aside className="g-card g-inspector" aria-label="How the figure is made">
        <span className="g-label">How the figure is made</span>
        <div className="g-meta-list">
          <div>
            <span>Slowest speaker, with its margin</span>
            <b className="g-num">{`${group.toFixed(0)} ms`}</b>
          </div>
          <div>
            <span>Read ahead of the source</span>
            <b className="g-num">{`${lead.toFixed(0)} ms`}</b>
          </div>
          <div>
            <span>Your correction</span>
            <b className="g-num">{`${trim > 0 ? "+" : ""}${trim.toFixed(0)} ms`}</b>
          </div>
          <div>
            <span>Delay video by</span>
            <b className="g-num">{`${told.toFixed(0)} ms`}</b>
          </div>
        </div>
      </aside>
    </div>
  );
}

export function Sound() {
  // Opens on the tab the manual's "Try it" asked for, once; otherwise on the equalizer.
  const [tab, setTab] = useState<Tab>(() => {
    try {
      const asked = sessionStorage.getItem("huysync.sound.tab");
      sessionStorage.removeItem("huysync.sound.tab");
      const hit = TABS.find(([id]) => id === asked);
      if (hit) return hit[0];
    } catch {
      // no storage: the first tab
    }
    return "eq";
  });
  useHelpArea(`sound/${tab}`);
  return (
    <div className="g-sound">
      <div className="g-tabs" role="tablist" aria-label="Sound">
        {TABS.map(([id, label]) => (
          <button
            key={id}
            type="button"
            role="tab"
            id={`sound-tab-${id}`}
            aria-selected={tab === id}
            aria-controls="sound-panel"
            className="g-tab"
            data-testid={`sound-tab-${id}`}
            onClick={() => setTab(id)}
          >
            {label}
          </button>
        ))}
      </div>
      <div
        id="sound-panel"
        role="tabpanel"
        aria-labelledby={`sound-tab-${tab}`}
        className="g-tab-panel"
      >
        {tab === "eq" && <Equalizer />}
        {tab === "listening" && <Listening />}
        {tab === "scenes" && <Scenes />}
        {tab === "lip" && <LipSync />}
        {tab === "source" && <SourceCard />}
      </div>
    </div>
  );
}
