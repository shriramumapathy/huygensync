// Home, as the board draws it: the zone's sync halo with what it means and the group's volume; the
// speakers in this zone as rows that fold open (volume, lag, clock, how it was measured, mute,
// re-measure, remove); the outputs that could join; and beside them the selected speaker: its timing over
// the last minute, its figures, and everything the old mixer had for one output (solo, polarity,
// balance, route).
import { useCallback, useEffect, useState } from "react";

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
import { Halo } from "./Halo";
import { haloModel } from "./halo";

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
const SOURCE_WORDS: Record<string, string> = {
  delay_report: "its own report",
  acoustic: "by microphone",
  manual: "by hand",
  default: "a guess",
  database: "from before",
  cached: "from before",
};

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

function SpeakerIcon({ kind }: { kind?: string }) {
  const d =
    kind === "bluetooth"
      ? "M8 3h8a3 3 0 0 1 3 3v12a3 3 0 0 1-3 3H8a3 3 0 0 1-3-3V6a3 3 0 0 1 3-3zM12 11.5a3 3 0 1 0 0 6 3 3 0 0 0 0-6zM12 7h.01"
      : kind === "hdmi"
        ? "M5 5h14a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2zM9 20h6"
        : kind === "jack"
          ? "M4 16v-4a8 8 0 0 1 16 0v4M4 15h3v5H5a1 1 0 0 1-1-1zM20 15h-3v5h2a1 1 0 0 0 1-1z"
          : "M4 6h5v12H4zM15 6h5v12h-5zM6.5 14h.01M17.5 14h.01M6.5 9h.01M17.5 9h.01";
  return (
    <span className="g-orb g-thin" aria-hidden="true">
      <svg
        width="17"
        height="17"
        viewBox="0 0 24 24"
        fill="none"
        stroke="currentColor"
        strokeWidth="1.8"
        strokeLinecap="round"
        strokeLinejoin="round"
      >
        <path d={d} />
      </svg>
    </span>
  );
}

// The last minute of one speaker's sync error, the together zone (±1 ms) dotted.
function Timing({ samples }: { samples: number[] }) {
  const w = 320;
  const h = 96;
  const pts = samples.slice(-120);
  const y = (e: number) => h / 2 - Math.max(-3, Math.min(3, e)) * 18;
  const line = pts
    .map(
      (e, i) =>
        `${i === 0 ? "M" : "L"}${((i / Math.max(1, pts.length - 1)) * w).toFixed(1)},${y(e).toFixed(1)}`,
    )
    .join(" ");
  return (
    <svg
      width="100%"
      height={h}
      viewBox={`0 0 ${w} ${h}`}
      preserveAspectRatio="none"
      role="img"
      aria-label={`Sync error over the last minute, now ${(pts.at(-1) ?? 0).toFixed(2)} ms`}
      style={{ display: "block", overflow: "visible" }}
    >
      <line
        x1="0"
        x2={w}
        y1={y(1)}
        y2={y(1)}
        stroke="var(--g-ring)"
        strokeDasharray="2 5"
      />
      <line
        x1="0"
        x2={w}
        y1={y(-1)}
        y2={y(-1)}
        stroke="var(--g-ring)"
        strokeDasharray="2 5"
      />
      {line && (
        <path
          d={line}
          fill="none"
          stroke="var(--g-acc)"
          strokeWidth="1.7"
          strokeLinecap="round"
          vectorEffect="non-scaling-stroke"
        />
      )}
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
  const source = state.source?.name ? state.source.name : "Nothing playing";
  const scene = state.group.scene?.current;
  const statusText =
    n === 1
      ? `${source}${scene ? `, ${scene} scene` : ""}`
      : model.verdict === "together"
        ? `${source}${scene ? `, ${scene} scene` : ""}, every speaker within ${Math.max(0.1, model.spread).toFixed(1)} ms`
        : `${model.figure} ms between the furthest two; HuygenSync is pulling them together`;
  const legend =
    model.verdict === "together" || n < 2
      ? "Inside the together zone, ±1 ms"
      : model.verdict === "drifting"
        ? "Just outside the together zone"
        : "Far outside the together zone";
  const available = listed.filter((l) => !l.in_group && !l.zone);
  const allOpen = members.every(isOpen);
  const o: OutputSettings | undefined = state.outputs[selected];
  const d = dev(selected);
  const lipsync = telemetry?.engine.lipsync_ms ?? state.engine.lipsync_ms;

  return (
    <div className="g-home">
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
            <span className="g-c-secondary">{statusText}</span>
            <span className="g-hero-legend">
              <i />
              {legend}
            </span>
            {lipsync !== undefined && (
              <span className="g-c-tertiary g-s-sm">{`video players are told ${lipsync.toFixed(0)} ms`}</span>
            )}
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
                        <span>{`Remove ${out.name} from this zone? It stays paired and appears under Available.`}</span>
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
