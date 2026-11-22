// Tune by ear, as the board draws it: pick the speaker you line up against (Reference) and the one you
// move (Adjust); play the test clicks; move the slider (or nudge it) until the two clicks merge into one.
// The slider is the adjusted speaker's fine trim; its lag (for earphones, which no microphone measures)
// is under it. Every change applies at once and is saved per device. Beside it, every speaker's trim.
import { useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { Text } from "../ui/kit";
import { seriesVar } from "../ui/themes";
import { LiveSlider } from "./controls";

const NUDGES = [-10, -1, 1, 10];
const TRIM = 50; // output.set_trim's range, either side

export function Tune() {
  const { state, act } = useHuysync();
  const ids = state?.group.members ?? [];
  const [ref, setRef] = useState<string | null>(null);
  const [adj, setAdj] = useState<string | null>(null);
  if (!state) return null;
  const reference = ref && ids.includes(ref) ? ref : (ids[0] ?? null);
  const adjusted =
    adj && ids.includes(adj) && adj !== reference
      ? adj
      : (ids.find((id) => id !== reference) ?? null);
  const clicking = state.source.kind === "click";
  const o = adjusted ? state.outputs[adjusted] : undefined;
  const r = reference ? state.outputs[reference] : undefined;
  const name = (id: string | null) =>
    id ? outputName(id, state.outputs[id]) : "–";
  const setTrim = (v: number) => {
    if (!adjusted) return;
    void act("output.set_trim", {
      id: adjusted,
      trim_ms: Math.min(TRIM, Math.max(-TRIM, Math.round(v * 2) / 2)),
    });
  };
  // Each speaker's measured lag is already made up for; what the ear changes is the trims' difference.
  // A larger trim says the speaker is slower, so it is fed sooner: it sounds earlier.
  const offset = o && r ? o.trim_ms - r.trim_ms : 0;

  return (
    <div className="g-home">
      <section className="g-card g-pad g-tune" aria-label="Tune">
        <div className="g-tune-pick">
          <span className="g-label">Reference</span>
          <div className="g-chips" role="radiogroup" aria-label="Reference">
            {ids.map((id) => (
              <button
                key={id}
                type="button"
                role="radio"
                className="g-chip"
                aria-checked={id === reference}
                data-testid={`tune-ref-${id}`}
                onClick={() => {
                  setRef(id);
                  if (id === adjusted) setAdj(reference);
                }}
              >
                {name(id)}
              </button>
            ))}
          </div>
          <span className="g-label">Adjust</span>
          <div className="g-chips" role="radiogroup" aria-label="Adjust">
            {ids
              .filter((id) => id !== reference)
              .map((id) => (
                <button
                  key={id}
                  type="button"
                  role="radio"
                  className="g-chip"
                  aria-checked={id === adjusted}
                  data-testid={`tune-adjust-${id}`}
                  onClick={() => setAdj(id)}
                >
                  {name(id)}
                </button>
              ))}
          </div>
        </div>

        {adjusted && o ? (
          <>
            <div className="g-tune-figure">
              <span className="g-tune-end">
                <i
                  style={{
                    background: seriesVar(ids.indexOf(reference ?? "")),
                  }}
                />
                {name(reference)}
              </span>
              <span className="g-tune-mid">
                <span className="g-num g-tune-ms">{`${offset > 0 ? "+" : ""}${offset.toFixed(1)} ms`}</span>
                <span className="g-c-tertiary g-s-sm">
                  {Math.abs(offset) < 0.5
                    ? "together"
                    : offset > 0
                      ? `${name(adjusted)} plays earlier`
                      : `${name(adjusted)} plays later`}
                </span>
              </span>
              <span className="g-tune-end">
                <i style={{ background: seriesVar(ids.indexOf(adjusted)) }} />
                {name(adjusted)}
              </span>
            </div>
            <LiveSlider
              label={`Fine trim of ${name(adjusted)}`}
              value={o.trim_ms}
              min={-TRIM}
              max={TRIM}
              step={0.5}
              format={(v) => `${v > 0 ? "+" : ""}${v.toFixed(1)} ms`}
              onSend={setTrim}
              testId={`trim-${adjusted}`}
            />
            <div
              className="g-tune-scale g-c-tertiary g-s-sm"
              aria-hidden="true"
            >
              <span>{`${TRIM} ms later`}</span>
              <span>0</span>
              <span>{`${TRIM} ms earlier`}</span>
            </div>
            <div className="g-chips g-tune-nudges">
              {NUDGES.map((s) => (
                <button
                  key={s}
                  type="button"
                  className="g-btn g-btn-secondary g-btn-sm g-num"
                  aria-label={`${s > 0 ? "Earlier" : "Later"} by ${Math.abs(s)} ms`}
                  onClick={() => setTrim(o.trim_ms + s)}
                >
                  {`${s > 0 ? "+" : ""}${s}`}
                </button>
              ))}
            </div>
            <details className="g-insp-more">
              <summary>{`Its lag: ${o.latency_ms.toFixed(0)} ms (for earphones, set by ear)`}</summary>
              <LiveSlider
                label={`Lag of ${name(adjusted)}`}
                value={o.latency_ms}
                min={0}
                max={1000}
                step={1}
                format={(v) => `${v.toFixed(0)} ms`}
                onSend={(v) =>
                  void act("output.set_latency", {
                    id: adjusted,
                    latency_ms: Math.min(2000, Math.max(0, v)),
                  })
                }
              />
            </details>
          </>
        ) : (
          <Text color="tertiary">Tuning needs two speakers in this zone.</Text>
        )}
        <div className="g-tune-actions">
          <button
            type="button"
            className="g-btn g-btn-primary g-btn-big"
            aria-pressed={clicking}
            data-testid="tune-clicks"
            onClick={() =>
              void (clicking
                ? act("source.stop", {}, "clicks stopped")
                : act("source.select", { kind: "click" }, "clicks playing"))
            }
          >
            {clicking ? "Stop the clicks" : "Play test clicks"}
          </button>
          <Text color="tertiary" size="sm">
            Saved as you go, for each speaker.
          </Text>
        </div>
      </section>
      <aside className="g-card g-inspector" aria-label="Current trims">
        <span className="g-label">Current trims</span>
        <div className="g-meta-list">
          {ids.map((id, i) => {
            const x = state.outputs[id];
            if (!x) return null;
            return (
              <div key={id} data-testid={`tune-${id}`}>
                <span className="g-tune-end">
                  <i style={{ background: seriesVar(i) }} />
                  {name(id)}
                </span>
                <b className="g-num">{`${x.trim_ms > 0 ? "+" : ""}${x.trim_ms.toFixed(1)} ms, lag ${x.latency_ms.toFixed(0)}`}</b>
              </div>
            );
          })}
        </div>
        <Text color="tertiary" size="sm">
          Listen for one click. If you hear two close together, move the slider
          until they merge into one.
        </Text>
      </aside>
    </div>
  );
}
