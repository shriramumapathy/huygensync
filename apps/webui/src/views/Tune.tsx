// Each output's lag, by ear: for earphones, which the microphone cannot measure. Play test ticks, then
// raise the lag of the output you hear last until both land together.
import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { Button, Card, Heading, Text } from "../ui/kit";
import { seriesVar } from "../ui/themes";
import { LiveSlider } from "./controls";
import { LipsyncCard } from "./Lipsync";

const STEPS = [-10, -1, 1, 10];

export function Tune() {
  const { state, act } = useHuysync();
  if (!state) return null;
  const ids = state.group.members;
  return (
    <>
      <Card padding={4}>
        <div className="hs-panel-title">
          <div style={{ display: "flex", flexDirection: "column", gap: 4 }}>
            <Heading level={3}>Tune by ear</Heading>
            <Text color="secondary" size="sm">
              Play the ticks, then raise the lag of the output you hear last
              until both land together. Values are saved per device.
            </Text>
          </div>
          <Button
            label="Play test ticks"
            variant="primary"
            clickAction={async () =>
              void (await act(
                "source.select",
                { kind: "click" },
                "ticks playing",
              ))
            }
          />
        </div>
      </Card>
      <Card padding={0}>
        <div className="g-scroll">
          <table className="g-table" style={{ minWidth: 980 }}>
            <thead>
              <tr>
                <th>Output</th>
                <th className="g-right">Lag</th>
                <th>Adjust</th>
                <th />
                <th>Fine trim</th>
              </tr>
            </thead>
            <tbody>
              {ids.map((id, i) => {
                const o = state.outputs[id];
                if (!o) return null;
                const set = (v: number) =>
                  void act("output.set_latency", {
                    id,
                    latency_ms: Math.min(2000, Math.max(0, v)),
                  });
                const name = outputName(id, o);
                return (
                  <tr key={id} data-testid={`tune-${id}`}>
                    <td>
                      <div
                        className="hs-row"
                        style={{ gap: 12, flexWrap: "nowrap" }}
                      >
                        <span
                          className="g-series"
                          style={{ background: seriesVar(i) }}
                        />
                        <span
                          style={{ display: "flex", flexDirection: "column" }}
                        >
                          <span style={{ fontWeight: 600 }}>{name}</span>
                          <span className="g-label">{`from ${o.latency_source}`}</span>
                        </span>
                      </div>
                    </td>
                    <td className="g-right">
                      <span
                        className="g-kpi-value"
                        style={{ justifyContent: "flex-end", fontSize: 22 }}
                      >
                        {o.latency_ms.toFixed(0)}
                        <span className="g-kpi-unit">ms</span>
                      </span>
                    </td>
                    <td style={{ minWidth: 220 }}>
                      <LiveSlider
                        label={`Lag of ${name}`}
                        inline
                        value={o.latency_ms}
                        min={0}
                        max={1000}
                        step={1}
                        format={(v) => `${v.toFixed(0)} ms`}
                        onSend={set}
                      />
                    </td>
                    <td>
                      <div
                        className="hs-row"
                        style={{ gap: 4, flexWrap: "nowrap" }}
                      >
                        {STEPS.map((s) => (
                          <button
                            key={s}
                            type="button"
                            className="g-toggle"
                            aria-label={`${s > 0 ? "Raise" : "Lower"} the lag of ${name} by ${Math.abs(s)} ms`}
                            onClick={() => set(o.latency_ms + s)}
                          >
                            {`${s > 0 ? "+" : ""}${s}`}
                          </button>
                        ))}
                      </div>
                    </td>
                    <td style={{ minWidth: 220 }}>
                      <LiveSlider
                        label={`Fine trim of ${name}`}
                        inline
                        value={o.trim_ms}
                        min={-50}
                        max={50}
                        step={0.5}
                        format={(v) => `${v > 0 ? "+" : ""}${v.toFixed(1)} ms`}
                        onSend={(v) =>
                          void act("output.set_trim", { id, trim_ms: v })
                        }
                        testId={`trim-${id}`}
                      />
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        </div>
      </Card>
      <LipsyncCard />
    </>
  );
}
