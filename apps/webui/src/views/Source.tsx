// What plays: the source's name, whether it is sounding, the scene, night mode and loudness, the test
// sources to pick from (and Stop), and each input's level when several are mixed. On Sound, above the
// equalizer, until U4 gives it its own place.
import { useEffect, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { Badge, Button, Card, Heading, Text } from "../ui/kit";
import { GainSlider } from "./controls";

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
  return (
    <Card padding={4} data-testid="source-card">
      <div className="hs-panel-title">
        <span className="g-label">Playing</span>
        <Badge
          variant={e?.source_active ? "success" : "neutral"}
          label={e?.source_active ? "playing" : "silent"}
        />
      </div>
      <Heading level={3}>{e?.source || "Nothing selected"}</Heading>
      <Text color="secondary" size="sm">
        {[
          state?.group.scene.current
            ? `scene ${state.group.scene.current}${state.group.scene.crossfading ? " (crossfading)" : ""}`
            : null,
          state?.group.night ? "night mode" : null,
          state?.source.loudness.enabled && e?.loudness_gain_db !== undefined
            ? `loudness ${e.loudness_gain_db > 0 ? "+" : ""}${e.loudness_gain_db.toFixed(1)} dB`
            : null,
        ]
          .filter(Boolean)
          .join(" · ") || "no scene · night mode off"}
      </Text>
      <div className="hs-row" style={{ gap: 6 }}>
        {kinds
          .filter(
            (k) => !["file", "pipe", "network", "capture"].includes(k.kind),
          )
          .map((k) => (
            <Button
              key={k.kind}
              label={k.kind}
              tooltip={k.description}
              size="sm"
              variant={state?.source.kind === k.kind ? "primary" : "secondary"}
              data-testid={`source-${k.kind}`}
              clickAction={async () =>
                void (await act("source.select", { kind: k.kind }))
              }
            />
          ))}
        <Button
          label="Stop"
          size="sm"
          variant="ghost"
          clickAction={async () => void (await act("source.stop", {}))}
        />
      </div>
      {(state?.source.mix ?? []).map((m, i) => (
        <GainSlider
          key={`${m.kind}-${i}`}
          label={`${i}: ${m.kind}`}
          gain={m.gain}
          onSend={(g) => void act("source.set_mix_gain", { index: i, gain: g })}
          testId={`mix-${i}`}
        />
      ))}
    </Card>
  );
}
