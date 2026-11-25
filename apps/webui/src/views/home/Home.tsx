// Home, as the board draws it: the zone's sync halo with what it means and the group's volume; the
// speakers in this zone as rows that fold open (volume, lag, clock, how it was measured, mute,
// re-measure, remove); the outputs that could join; and beside them the selected speaker: its timing over
// the last minute, its figures, and everything the old mixer had for one output (solo, polarity,
// balance, route).
import { useCallback, useEffect, useState } from "react";
import { sourceLook, sourceTitle } from "../../ui/sources";

import { useHuysync } from "../../api/HuysyncContext";
import type { OutputSettings, TelemetryDevice } from "../../api/store";
import {
  SegmentedControl,
  SegmentedControlItem,
  Slider,
  Switch,
} from "../../ui/kit";
import { GainSlider, LiveSlider } from "../controls";
import { Spectrum } from "../../charts/Spectrum";
import { useNav } from "../nav";
import { Wizard } from "../Wizard";
import { timingGeometry } from "./timing";
import { Halo } from "./Halo";
import { haloModel } from "./halo";
import { SpeakerIcon } from "./SpeakerIcon";
import { SOURCE_WORDS } from "./words";

interface Listed {
  id: string;
  name: string;
  kind: string;
  in_group: boolean;
  zone?: string;
  battery?: number;
}

const db = (gain: number) =>
  gain <= 0 ? "−∞ dB" : `${(20 * Math.log10(gain)).toFixed(1)} dB`;

function Chevron({ open }: { open: boolean }) {
  return (
    <svg
      className="g-rot"
      width="16"
      height="16"
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth="2"
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden="true"
      style={{ transform: `rotate(${open ? 180 : 0}deg)` }}
    >
      <path d="m6 9 6 6 6-6" />
    </svg>
  );
}

// The last minute of one speaker's sync error, the together zone (±1 ms) dotted. The geometry
// (views/home/timing.ts) keeps every sample inside the box and in a fixed slot, so the line slides as
// samples come and never flickers past the top; errors beyond ±3 ms are marked on the edge.
function Timing({ samples }: { samples: number[] }) {
  const w = 320;
  const h = 96;
  const g = timingGeometry(samples, w, h);
  const now = samples.at(-1) ?? 0;
  return (
    <svg
      className="g-timing-svg"
      width="100%"
      height={h}
      viewBox={`0 0 ${w} ${h}`}
      preserveAspectRatio="none"
      role="img"
      aria-label={`Sync error over the last minute, now ${now.toFixed(2)} ms`}
    >
      {g.zone.map((zy) => (
        <line key={zy} x1="0" x2={w} y1={zy} y2={zy} stroke="var(--g-ring)" strokeDasharray="2 5" vectorEffect="non-scaling-stroke" />
      ))}
      {g.line && (
        <path
          d={g.line}
          fill="none"
          stroke="var(--g-acc)"
          strokeWidth="1.7"
          strokeLinecap="round"
          strokeLinejoin="round"
          vectorEffect="non-scaling-stroke"
        />
      )}
      {g.beyond.map((b) => (
        <path
          key={b.x}
          d={b.up ? `M${b.x - 3},${b.y + 4}L${b.x},${b.y}L${b.x + 3},${b.y + 4}` : `M${b.x - 3},${b.y - 4}L${b.x},${b.y}L${b.x + 3},${b.y - 4}`}
          fill="none"
          stroke="var(--g-warn)"
          strokeWidth="1.5"
          strokeLinecap="round"
          vectorEffect="non-scaling-stroke"
        />
      ))}
    </svg>
  );
}

export function Home() {
  const { state, telemetry, history, act, call, events } = useHuysync();
  const go = useNav();
  const members = state?.group.members ?? [];
  const empty = !!state && members.length === 0;
  // Opened by an empty group, the wizard stays until the user is done: adding the first output must not hide it.
  const [setup, setSetup] = useState(false);
  useEffect(() => {
    if (empty) setSetup(true);
  }, [empty]);
  const [open, setOpen] = useState<Record<string, boolean>>({});
  const [sel, setSel] = useState<string | null>(null);
  const [confirm, setConfirm] = useState<string | null>(null);
  const [availOpen, setAvailOpen] = useState(false);
  const [listed, setListed] = useState<Listed[]>([]);
  const refresh = useCallback(async () => {
    try {
      setListed(
        ((await call("device.list", {})) as { outputs?: Listed[] }).outputs ??
          [],
      );
    } catch {
      setListed([]);
    }
  }, [call]);
  const last = events[0];
  useEffect(() => void refresh(), [refresh, last, members.length]);
  if (!state) return null;
  if (empty || setup)
    return <Wizard onDone={empty ? undefined : () => setSetup(false)} />;

  const first = members[0]!;
  const selected = sel && members.includes(sel) ? sel : first;
  const isOpen = (id: string) => open[id] ?? id === first;
  const dev = (id: string): TelemetryDevice | undefined =>
    telemetry?.devices.find((d) => d.id === id);
  const kindOf = (id: string) => listed.find((l) => l.id === id)?.kind;
  const model = haloModel(
    members.map((id) => ({ id, err: dev(id)?.sync_error_ms ?? 0 })),
  );
  const n = members.length;
  const title =
    n === 1
      ? "Playing"
      : model.verdict === "together"
        ? "In sync"
        : model.verdict === "drifting"
          ? "Drifting"
          : "Out of sync";
  const playing = state.source?.kind ? sourceLook(state.source.kind) : null;
  const source = sourceTitle(state.source?.kind ?? "", state.source?.name);
  const scene = state.group.scene?.current;
  // The halo already says how far apart they are; the words say what that means.
  const meaning =
    n < 2
      ? "One speaker: nothing to keep in step"
      : model.verdict === "together"
        ? "Closer than ears can tell apart"
        : model.verdict === "drifting"
          ? "A little apart, being corrected"
          : "Pulling them back together";
  const available = listed.filter((l) => !l.in_group && !l.zone);
  const allOpen = members.every(isOpen);
  const o: OutputSettings | undefined = state.outputs[selected];
  const d = dev(selected);
  const lipsync = telemetry?.engine.lipsync_ms ?? state.engine.lipsync_ms;

  return (
    <div className="g-home g-home-main">
      <div className="g-col">
        <section
          className="g-card g-hero"
          aria-label="Sync and volume"
          data-testid="sync-hero"
        >
          <Halo model={model} />
          <div className="g-hero-text">
            <span
              className="g-wide g-hero-title"
              style={{ color: model.spread > 1.5 ? undefined : "var(--g-ink)" }}
            >
              {title}
            </span>
            <span className="g-hero-meaning">{meaning}</span>
            <span className="g-hero-facts">
              <span className="g-hero-fact" data-testid="hero-source">
                <svg viewBox="0 0 24 24" aria-hidden="true">
                  <path d={playing?.icon ?? "M5 9.5h3l4-4v13l-4-4H5z"} />
                </svg>
                {source}
                {scene ? <span className="g-c-tertiary">{` · ${scene}`}</span> : null}
              </span>
              {lipsync !== undefined && (
                <span
                  className="g-hero-fact"
                  title="Video players hold the picture back this long, so lips and voices meet"
                >
                  <svg viewBox="0 0 24 24" aria-hidden="true">
                    <path d="M3.5 6.5h12v11h-12zM15.5 10.5l5-3v9l-5-3" />
                  </svg>
                  {`Video waits ${lipsync.toFixed(0)} ms`}
                </span>
              )}
            </span>
          </div>
          <div className="g-hero-vol">
            <GainSlider
              label="Volume, all speakers"
              gain={state.engine.volume}
              onSend={(g) => void act("group.set_volume", { gain: g })}
              testId="master-volume"
            />
          </div>
        </section>

        <section
          className="g-card g-speakers"
          aria-label="Speakers in this zone"
        >
          <div className="g-speakers-head">
            <span className="g-label">Speakers in this zone</span>
            <span className="g-label" style={{ color: "var(--g-ink-2)" }}>
              {n}
            </span>
            <button
              type="button"
              className="g-btn g-btn-ghost g-btn-sm"
              style={{ marginLeft: "auto" }}
              onClick={() =>
                setOpen(Object.fromEntries(members.map((id) => [id, !allOpen])))
              }
            >
              {allOpen ? "Fold all" : "Open all"}
            </button>
          </div>
          {members.map((id) => {
            const out = state.outputs[id]!;
            const t = dev(id);
            const on = id === selected;
            const opened = isOpen(id);
            const ok = (t?.state ?? out.state) === "locked";
            return (
              <div
                key={id}
                className="g-ri"
                data-on={on}
                data-testid={`row-${id}`}
              >
                <div className="g-ri-head">
                  <button
                    type="button"
                    className="g-hb"
                    aria-pressed={on}
                    aria-label={`${out.name}: select`}
                    onClick={() => setSel(id)}
                  >
                    <SpeakerIcon kind={kindOf(id)} />
                    <span className="g-ri-name">
                      <span>{out.name}</span>
                      <span className="g-c-tertiary g-s-sm">
                        {out.muted
                          ? "muted"
                          : `lag ${out.latency_ms.toFixed(0)} ms, ${SOURCE_WORDS[out.latency_source] ?? out.latency_source}`}
                      </span>
                    </span>
                    <span className="g-ri-state">
                      <i
                        style={{
                          background: ok ? "var(--g-ok)" : "var(--g-warn)",
                        }}
                      />
                      <span className="g-num">{t?.state ?? out.state}</span>
                    </span>
                    <span className="g-num g-ri-vol">{db(out.gain)}</span>
                  </button>
                  <button
                    type="button"
                    className="g-chev"
                    aria-expanded={opened}
                    aria-label={`${out.name}: ${opened ? "fold" : "open"}`}
                    onClick={() => setOpen({ ...open, [id]: !opened })}
                  >
                    <Chevron open={opened} />
                  </button>
                </div>
                {opened && (
                  <div className="g-ri-body">
                    <GainSlider
                      label="Volume"
                      gain={out.gain}
                      onSend={(g) =>
                        void act("output.set_gain", { id, gain: g })
                      }
                      testId={`gain-${id}`}
                      inline
                    />
                    <div className="g-ri-meta">
                      <span>
                        Lag{" "}
                        <b className="g-num">{out.latency_ms.toFixed(0)} ms</b>
                      </span>
                      <span>
                        Clock{" "}
                        <b className="g-num">
                          {t
                            ? `${t.trim_ppm >= 0 ? "+" : ""}${t.trim_ppm.toFixed(0)} ppm`
                            : "—"}
                        </b>
                      </span>
                      <span>
                        Measured{" "}
                        <b>
                          {SOURCE_WORDS[out.latency_source] ??
                            out.latency_source}
                        </b>
                      </span>
                    </div>
                    {confirm === id ? (
                      <div className="g-confirm g-thin">
                        <span>{`Remove ${out.name} from this zone? Add it back any time from Available.`}</span>
                        <button
                          type="button"
                          className="g-btn g-btn-ghost g-btn-sm"
                          onClick={() => setConfirm(null)}
                        >
                          Keep
                        </button>
                        <button
                          type="button"
                          className="g-btn g-btn-sm g-btn-bad"
                          data-testid={`remove-${id}`}
                          onClick={() =>
                            void act("group.remove", { id }).then(() =>
                              setConfirm(null),
                            )
                          }
                        >
                          Remove
                        </button>
                      </div>
                    ) : (
                      <div className="g-ri-actions">
                        <button
                          type="button"
                          className="g-btn g-btn-secondary g-btn-sm"
                          aria-pressed={out.muted}
                          onClick={() =>
                            void act("output.mute", { id, muted: !out.muted })
                          }
                        >
                          {out.muted ? "Unmute" : "Mute"}
                        </button>
                        <button
                          type="button"
                          className="g-btn g-btn-secondary g-btn-sm"
                          onClick={() =>
                            void act(
                              "calibration.start",
                              { devices: [id] },
                              `measuring ${out.name}`,
                            )
                          }
                        >
                          Re-measure
                        </button>
                        <button
                          type="button"
                          className="g-btn g-btn-danger g-btn-sm"
                          style={{ marginLeft: "auto" }}
                          onClick={() => setConfirm(id)}
                        >
                          Remove from zone
                        </button>
                      </div>
                    )}
                  </div>
                )}
              </div>
            );
          })}
          {(state.group.joining ?? []).map((j) => (
            <div key={`joining-${j.id}`} className="g-hb g-joining" data-testid={`joining-${j.id}`} aria-busy="true">
              <span className="g-orb g-joining-orb" aria-hidden="true">
                <span className="g-spin" />
              </span>
              <span className="g-ri-name">
                <span>{j.name}</span>
                <span className="g-c-tertiary g-s-sm">Joining: opening its connection; everything else carries on</span>
              </span>
            </div>
          ))}
          <button
            type="button"
            className="g-acc-h"
            aria-expanded={availOpen}
            onClick={() => setAvailOpen(!availOpen)}
          >
            <span className="g-label">Available</span>
            <span className="g-label" style={{ color: "var(--g-ink-2)" }}>
              {available.length}
            </span>
            <span style={{ marginLeft: "auto", color: "var(--g-ink-3)" }}>
              <Chevron open={availOpen} />
            </span>
          </button>
          {availOpen &&
            available.map((a) => (
              <div key={a.id} className="g-avail">
                <SpeakerIcon kind={a.kind} />
                <span className="g-ri-name">
                  <span>{a.name}</span>
                  <span className="g-c-tertiary g-s-sm">{a.kind}</span>
                </span>
                <button
                  type="button"
                  className="g-btn g-btn-secondary g-btn-sm"
                  aria-label={`Add ${a.name} to this zone`}
                  data-testid={`add-${a.id}`}
                  onClick={() =>
                    void act("group.add", { id: a.id }, `${a.name} added`)
                  }
                >
                  Add
                </button>
              </div>
            ))}
          {availOpen && available.length === 0 && (
            <div className="g-c-tertiary" style={{ padding: "8px 14px" }}>
              Every output is playing somewhere.
            </div>
          )}
        </section>
      </div>

      <aside
        className="g-card g-inspector"
        aria-label="Selected speaker"
        data-testid="inspector"
      >
        {o ? (
          <>
            <div className="g-insp-head">
              <SpeakerIcon kind={kindOf(selected)} />
              <div className="g-ri-name">
                <span
                  className="g-wide"
                  style={{ fontSize: 16, fontWeight: 650 }}
                >
                  {o.name}
                </span>
                <span className="g-c-tertiary g-s-sm">
                  {kindOf(selected) ?? "output"}
                </span>
              </div>
            </div>
            <div className="g-c-secondary" style={{ marginTop: 14 }}>
              {(d?.state ?? o.state) === "locked"
                ? "In sync with the others"
                : `State: ${d?.state ?? o.state}`}
            </div>
            <div className="g-thin g-timing">
              <div className="g-row-between">
                <span className="g-label">Timing, last minute</span>
                <span
                  className="g-num"
                  style={{ fontWeight: 600, fontSize: 12.5 }}
                >{`${(d?.sync_error_ms ?? 0) >= 0 ? "+" : ""}${(d?.sync_error_ms ?? 0).toFixed(2)} ms`}</span>
              </div>
              <Timing samples={history.get(selected) ?? []} />
              <div
                className="g-row-between g-c-tertiary"
                style={{ fontSize: 11.5 }}
              >
                <span>60 s ago</span>
                <span>dotted: 1 ms either side</span>
                <span>now</span>
              </div>
            </div>
            <div className="g-meta-list">
              <div>
                <span>Lag</span>
                <b className="g-num">{o.latency_ms.toFixed(0)} ms</b>
              </div>
              <div>
                <span>Measured</span>
                <b>{SOURCE_WORDS[o.latency_source] ?? o.latency_source}</b>
              </div>
              <div>
                <span>Clock</span>
                <b className="g-num">
                  {d ? `${d.trim_ppm.toFixed(0)} ppm` : "—"}
                </b>
              </div>
              <div>
                <span>Battery</span>
                <b className="g-num">
                  {d?.battery !== undefined
                    ? `${d.battery.toFixed(0)} %`
                    : "mains"}
                </b>
              </div>
            </div>
            <details className="g-insp-more">
              <summary>Solo, polarity, balance, channels, spectrum</summary>
              <div className="g-stack">
                {d?.spectrum_db && (
                  <Spectrum
                    db={d.spectrum_db}
                    height={90}
                    ariaLabel={`spectrum of ${o.name}`}
                  />
                )}
                <Switch
                  label="Solo: only this one plays"
                  value={o.solo}
                  onChange={(v) =>
                    void act("output.solo", { id: selected, solo: v })
                  }
                  data-testid={`solo-${selected}`}
                />
                <Switch
                  label="Polarity inverted"
                  value={o.inverted}
                  onChange={(v) =>
                    void act("output.set_polarity", {
                      id: selected,
                      inverted: v,
                    })
                  }
                />
                <Slider
                  label="Balance"
                  value={o.balance}
                  min={-1}
                  max={1}
                  step={0.05}
                  formatValue={(b) =>
                    Math.abs(b) < 0.01
                      ? "centre"
                      : `${Math.round(Math.abs(b) * 100)} % ${b < 0 ? "left" : "right"}`
                  }
                  onChange={() => {}}
                  onChangeEnd={(b) =>
                    void act("output.set_balance", { id: selected, balance: b })
                  }
                />
                <SegmentedControl
                  label="Channels"
                  size="sm"
                  value={o.route}
                  onChange={(r) =>
                    void act("output.set_route", {
                      id: selected,
                      route: r as "stereo",
                    })
                  }
                >
                  <SegmentedControlItem value="stereo" label="Stereo" />
                  <SegmentedControlItem value="left" label="Left" />
                  <SegmentedControlItem value="right" label="Right" />
                  <SegmentedControlItem value="mono" label="Mono" />
                </SegmentedControl>
                <div className="g-matrix">
                  <span className="g-label">
                    How much of the source&apos;s left and right goes to each
                    side
                  </span>
                  <LiveSlider
                    label="L to L"
                    value={o.matrix.ll}
                    min={-1}
                    max={1}
                    step={0.05}
                    onSend={(v) =>
                      void act("output.set_matrix", {
                        id: selected,
                        ...o.matrix,
                        ll: v,
                      })
                    }
                  />
                  <LiveSlider
                    label="R to L"
                    value={o.matrix.lr}
                    min={-1}
                    max={1}
                    step={0.05}
                    onSend={(v) =>
                      void act("output.set_matrix", {
                        id: selected,
                        ...o.matrix,
                        lr: v,
                      })
                    }
                  />
                  <LiveSlider
                    label="L to R"
                    value={o.matrix.rl}
                    min={-1}
                    max={1}
                    step={0.05}
                    onSend={(v) =>
                      void act("output.set_matrix", {
                        id: selected,
                        ...o.matrix,
                        rl: v,
                      })
                    }
                  />
                  <LiveSlider
                    label="R to R"
                    value={o.matrix.rr}
                    min={-1}
                    max={1}
                    step={0.05}
                    onSend={(v) =>
                      void act("output.set_matrix", {
                        id: selected,
                        ...o.matrix,
                        rr: v,
                      })
                    }
                  />
                </div>
              </div>
            </details>
            <div className="g-insp-actions">
              <button
                type="button"
                className="g-btn g-btn-secondary g-btn-big"
                onClick={() =>
                  void act(
                    "calibration.start",
                    { devices: [selected] },
                    `measuring ${o.name}`,
                  )
                }
              >
                Re-measure
              </button>
              <button
                type="button"
                className="g-btn g-btn-secondary g-btn-big"
                onClick={() => go("tune")}
              >
                Tune by ear
              </button>
              <button
                type="button"
                className="g-btn g-btn-danger g-btn-big"
                style={{ gridColumn: "1 / -1" }}
                onClick={() => {
                  setOpen({ ...open, [selected]: true });
                  setConfirm(selected);
                }}
              >
                Remove from zone
              </button>
            </div>
          </>
        ) : (
          <div
            className="g-c-tertiary"
            style={{ margin: "auto", textAlign: "center" }}
          >
            Pick a speaker to see its timing.
          </div>
        )}
      </aside>
    </div>
  );
}
