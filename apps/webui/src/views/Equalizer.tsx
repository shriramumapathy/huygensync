// The equalizer as the Sound board draws it: one card with its target, an On switch (off compares with
// the equalizer bypassed), the presets as chips, the curve as it will sound (an output's crossover and the
// group's equalizer included), and a row per band (its kind, frequency and gain; picked, its details);
// beside it what it applies to (every speaker, or one) and the two listening switches. Under it, for one
// speaker: copy its equalizer to another, and its crossover and role.
import { useEffect, useMemo, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { Curve } from "../charts/Curve";
import {
  crossoverDb,
  eqDb,
  logSpaced,
  type Band,
  type BandType,
  type Crossover,
} from "../dsp/eq";
import {
  SegmentedControl,
  SegmentedControlItem,
  Switch,
  Text,
} from "../ui/kit";
import { LiveSlider } from "./controls";

const GROUP = "__group__";
const HZ = logSpaced(20, 20000, 240);
// Named as a mixing desk names them: a low-pass filter cuts the highs.
const TYPES: { value: BandType; label: string }[] = [
  { value: "peaking", label: "Bell" },
  { value: "low_shelf", label: "Low shelf" },
  { value: "high_shelf", label: "High shelf" },
  { value: "high_pass", label: "Low cut" },
  { value: "low_pass", label: "High cut" },
];
const ROLES = ["full", "left", "right", "centre", "sub"] as const;
const typeLabel = (t: BandType) => TYPES.find((x) => x.value === t)?.label ?? t;
const hzText = (hz: number) =>
  hz >= 1000
    ? `${(hz / 1000).toFixed(hz % 1000 ? 1 : 0)} kHz`
    : `${Math.round(hz)} Hz`;
const dbText = (db: number) => `${db > 0 ? "+" : ""}${db.toFixed(1)} dB`;
const hasGain = (t: BandType) => t !== "low_pass" && t !== "high_pass";

// The picked band's details: its kind, frequency and width, and Remove.
function BandDetails({
  band,
  index,
  onChange,
  onRemove,
}: {
  band: Band;
  index: number;
  onChange: (b: Band) => void;
  onRemove: () => void;
}) {
  return (
    <div className="g-band-details g-thin" data-testid={`band-${index}`}>
      <SegmentedControl
        label={`Band ${index + 1}, kind`}
        size="sm"
        value={band.type}
        onChange={(t) => onChange({ ...band, type: t as BandType })}
      >
        {TYPES.map((t) => (
          <SegmentedControlItem key={t.value} value={t.value} label={t.label} />
        ))}
      </SegmentedControl>
      <LiveSlider
        label="Frequency"
        value={Math.log10(band.frequency_hz)}
        min={Math.log10(20)}
        max={Math.log10(20000)}
        step={0.005}
        format={(v) => hzText(10 ** v)}
        onSend={(v) => onChange({ ...band, frequency_hz: Math.round(10 ** v) })}
      />
      <LiveSlider
        label="Width (Q)"
        value={band.q}
        min={0.1}
        max={10}
        step={0.05}
        format={(v) => v.toFixed(2)}
        onSend={(v) => onChange({ ...band, q: v })}
      />
      <button
        type="button"
        className="g-btn g-btn-ghost g-btn-sm g-band-remove"
        onClick={onRemove}
      >
        Remove this band
      </button>
    </div>
  );
}

export function Equalizer() {
  const { state, act, call } = useHuysync();
  const ids = state?.group.members ?? [];
  const [target, setTarget] = useState<string>(GROUP);
  const [picked, setPicked] = useState<number | null>(null);
  const [presets, setPresets] = useState<{ name: string; about: string }[]>([]);
  useEffect(() => {
    void call("eq.presets", {})
      .then((r) =>
        setPresets(
          (r as { presets: { name: string; about: string }[] }).presets,
        ),
      )
      .catch(() => setPresets([]));
  }, [call]);
  const isGroup = target === GROUP || !state?.outputs[target];
  const out = isGroup ? undefined : state?.outputs[target];
  const groupEq = state?.group.eq;
  const bands: Band[] = useMemo(
    () => (isGroup ? groupEq?.bands : out?.eq) ?? [],
    [isGroup, groupEq, out],
  );
  const bypass = isGroup ? !!groupEq?.bypass : !!out?.eq_bypass;
  const crossover: Crossover | undefined = out?.crossover;
  const presetNow = isGroup ? groupEq?.preset : out?.eq_preset;

  const curve = useMemo(() => {
    const own = HZ.map((f) => eqDb(bypass ? [] : bands, f));
    const total = HZ.map(
      (f, i) =>
        (own[i] ?? 0) +
        (isGroup
          ? 0
          : crossoverDb(crossover, f) +
            (groupEq?.bypass ? 0 : eqDb(groupEq?.bands ?? [], f))),
    );
    return { own, total };
  }, [bands, bypass, isGroup, crossover, groupEq]);
  const low = Math.min(-12, ...curve.total.map((d) => Math.floor(d / 6) * 6));

  const send = (next: Band[]) => {
    if (isGroup) void act("group.set_eq", { bands: next });
    else void act("output.set_eq", { id: target, bands: next });
  };
  const preset = (name: string) => {
    if (isGroup) void act("group.set_eq", { preset: name as never });
    else
      void act("output.set_eq_preset", { id: target, preset: name as never });
  };
  const setOn = (on: boolean) => {
    if (isGroup) void act("group.set_eq", { bypass: !on });
    else void act("output.bypass_eq", { id: target, bypass: !on });
  };
  const pick = (t: string) => {
    setTarget(t);
    setPicked(null);
  };
  const noteFor = (id: string) => {
    const o = state?.outputs[id];
    if (!o) return "";
    if (o.eq_bypass) return "off";
    return o.eq.length === 0
      ? "flat"
      : (o.eq_preset ?? "custom").replace("_", " ");
  };
  const targetName = isGroup
    ? "every speaker"
    : outputName(target, state?.outputs[target]);

  return (
    <div className="g-home g-sound-eq">
      <div className="g-col">
        <section
          className="g-card g-pad g-eq"
          aria-label="Equalizer"
          data-testid="equalizer"
        >
          <div className="g-eq-head">
            <span className="g-wide g-eq-title">Equalizer</span>
            <span className="g-c-tertiary g-s-sm">{`for ${targetName}`}</span>
            <span className="g-eq-on">
              <Switch
                label="On"
                value={!bypass}
                onChange={setOn}
                data-testid="eq-on"
              />
            </span>
          </div>
          <div className="g-chips g-eq-presets" aria-label="Presets">
            {presets.map((p) => (
              <button
                key={p.name}
                type="button"
                className="g-chip"
                aria-pressed={presetNow === p.name}
                title={p.about}
                onClick={() => preset(p.name)}
              >
                {p.name.replace("_", " ")}
              </button>
            ))}
          </div>
          <div className="g-eq-curve g-thin">
            <Curve
              ariaLabel="equalizer response"
              top={12}
              bottom={low}
              height={236}
              series={[
                ...(isGroup
                  ? []
                  : [
                      {
                        hz: HZ,
                        db: curve.total,
                        color: "var(--g-ink-2)",
                        label: "as it plays",
                        dashed: true,
                      },
                    ]),
                {
                  hz: HZ,
                  db: curve.own,
                  color: "var(--g-acc)",
                  label: "this equalizer",
                  fill: true,
                },
              ]}
              marks={bands.map((b) => ({
                hz: b.frequency_hz,
                db: eqDb(bypass ? [] : bands, b.frequency_hz),
              }))}
            />
          </div>
          <div className="g-bands">
            {bands.map((b, i) => (
              <div key={i} className="g-band" aria-current={picked === i}>
                <button
                  type="button"
                  className="g-chip g-band-name"
                  aria-pressed={picked === i}
                  aria-expanded={picked === i}
                  onClick={() => setPicked(picked === i ? null : i)}
                >
                  {typeLabel(b.type)}
                </button>
                <span className="g-num g-c-secondary">
                  {hzText(b.frequency_hz)}
                </span>
                {hasGain(b.type) ? (
                  <LiveSlider
                    label={`Band ${i + 1} gain`}
                    inline
                    value={b.gain_db ?? 0}
                    min={-12}
                    max={12}
                    step={0.5}
                    format={dbText}
                    onSend={(v) =>
                      send(
                        bands.map((x, j) =>
                          j === i ? { ...x, gain_db: v } : x,
                        ),
                      )
                    }
                  />
                ) : (
                  <span className="g-c-tertiary g-s-sm">
                    {`cuts ${b.type === "high_pass" ? "below" : "above"}`}
                  </span>
                )}
                {picked === i && (
                  <BandDetails
                    band={b}
                    index={i}
                    onChange={(nb) =>
                      send(bands.map((x, j) => (j === i ? nb : x)))
                    }
                    onRemove={() => {
                      setPicked(null);
                      send(bands.filter((_, j) => j !== i));
                    }}
                  />
                )}
              </div>
            ))}
            {bands.length === 0 && (
              <Text color="tertiary" size="sm">
                Flat: no bands. Pick a preset, or add a band.
              </Text>
            )}
            <button
              type="button"
              className="g-btn g-btn-secondary g-btn-sm g-band-add"
              disabled={bands.length >= 10}
              data-testid="add-band"
              onClick={() => {
                send([
                  ...bands,
                  { type: "peaking", frequency_hz: 1000, q: 1, gain_db: 0 },
                ]);
                setPicked(bands.length);
              }}
            >
              Add a band
            </button>
          </div>
        </section>

        {!isGroup && ids.length > 1 && (
          <section className="g-card g-pad" data-testid="copy-eq">
            <span className="g-label">Copy this equalizer</span>
            <div className="g-chips">
              {ids
                .filter((id) => id !== target)
                .map((id) => (
                  <button
                    key={id}
                    type="button"
                    className="g-btn g-btn-secondary g-btn-sm"
                    onClick={() =>
                      void act(
                        "output.copy_eq",
                        { from: target, to: id },
                        `copied to ${outputName(id, state?.outputs[id])}`,
                      )
                    }
                  >
                    {`to ${outputName(id, state?.outputs[id])}`}
                  </button>
                ))}
            </div>
          </section>
        )}
        {!isGroup && out && (
          <section className="g-card g-pad" aria-label="Crossover and role">
            <span className="g-label">Crossover and role</span>
            <Text color="tertiary" size="sm">
              A sub plays only the lows; the others then leave them out.
            </Text>
            <div className="g-stack g-stack-tight">
              <SegmentedControl
                label="Role"
                size="sm"
                value={out.role ?? "full"}
                onChange={(r) =>
                  void act("output.set_role", {
                    id: target,
                    role: r as (typeof ROLES)[number],
                  })
                }
              >
                {ROLES.map((r) => (
                  <SegmentedControlItem key={r} value={r} label={r} />
                ))}
              </SegmentedControl>
              <LiveSlider
                label="High-pass (0: off)"
                value={crossover?.high_pass_hz ?? 0}
                min={0}
                max={500}
                step={5}
                format={(v) => (v === 0 ? "off" : `${v} Hz`)}
                onSend={(v) =>
                  void act("output.set_crossover", {
                    id: target,
                    high_pass_hz: v,
                  })
                }
              />
              <LiveSlider
                label="Low-pass (0: off)"
                value={crossover?.low_pass_hz ?? 0}
                min={0}
                max={500}
                step={5}
                format={(v) => (v === 0 ? "off" : `${v} Hz`)}
                onSend={(v) =>
                  void act("output.set_crossover", {
                    id: target,
                    low_pass_hz: v,
                  })
                }
              />
            </div>
          </section>
        )}
      </div>

      <aside className="g-card g-inspector g-eq-aside" aria-label="Applies to">
        <span className="g-label">Applies to</span>
        <div className="g-targets" role="radiogroup" aria-label="Equalizer of">
          <button
            type="button"
            role="radio"
            className="g-target"
            aria-checked={isGroup}
            data-testid="eq-target-group"
            onClick={() => pick(GROUP)}
          >
            <span>All speakers</span>
            <span className="g-num g-c-tertiary">
              {groupEq?.bypass
                ? "off"
                : (groupEq?.bands.length ?? 0) === 0
                  ? "flat"
                  : (groupEq?.preset ?? "custom").replace("_", " ")}
            </span>
          </button>
          {ids.map((id) => (
            <button
              key={id}
              type="button"
              role="radio"
              className="g-target"
              aria-checked={!isGroup && target === id}
              data-testid={`eq-target-${id}`}
              onClick={() => pick(id)}
            >
              <span>{outputName(id, state?.outputs[id])}</span>
              <span className="g-num g-c-tertiary">{noteFor(id)}</span>
            </button>
          ))}
        </div>
        <span className="g-label g-insp-label">Listening</span>
        <div className="g-stack g-stack-tight">
          <Switch
            label="Night mode: lifts quiet parts, tames loud ones"
            value={state?.group.night ?? false}
            onChange={(v) => void act("group.night_mode", { on: v })}
          />
          <Switch
            label="Even out loudness between songs and sources"
            value={state?.source.loudness.enabled ?? false}
            onChange={(v) => void act("source.set_loudness", { enabled: v })}
          />
        </div>
      </aside>
    </div>
  );
}
