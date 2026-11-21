// The group and the engine: kind, automatic measurement and joining, latency mode, quality, profiles,
// and who holds the outputs.
import { useCallback, useEffect, useState } from "react";
import {
  Badge,
  Button,
  Card,
  Heading,
  SegmentedControl,
  SegmentedControlItem,
  Switch,
  Text,
  TextInput,
} from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";
import { ShortcutsCard } from "./Shortcuts";
import { AdvancedCards } from "./Advanced";
import { Appearance } from "../ui/Appearance";
import { RemoteCard } from "./Remote";
import { ReceiversCard } from "./Receivers";
import { HomeAssistantCard } from "./HomeAssistant";
import { ZonesCard } from "./Zones";

interface Finding {
  code: string;
  severity: "error" | "warning" | "info";
  title: string;
  fix: string;
}

function Doctor() {
  const { call } = useHuysync();
  const [findings, setFindings] = useState<Finding[] | null>(null);
  const run = useCallback(async () => {
    try {
      setFindings(
        ((await call("system.doctor", {})) as { findings: Finding[] }).findings,
      );
    } catch {
      setFindings(null);
    }
  }, [call]);
  useEffect(() => void run(), [run]);
  return (
    <Card padding={5} className="hs-wide" data-testid="doctor">
      <div className="hs-panel-title">
        <Heading level={3}>Health check</Heading>
        <Button
          label="Check again"
          size="sm"
          variant="secondary"
          clickAction={run}
        />
      </div>
      {findings?.length === 0 && (
        <Text color="secondary">
          Nothing wrong found: the outputs are held, playing and in sync.
        </Text>
      )}
      {findings?.map((f) => (
        <div
          key={f.code + f.title}
          style={{ padding: "6px 0" }}
          data-testid={`finding-${f.code}`}
        >
          <div className="hs-row">
            <Badge
              variant={
                f.severity === "error"
                  ? "error"
                  : f.severity === "warning"
                    ? "warning"
                    : "neutral"
              }
              label={f.severity}
            />
            <Text weight="semibold">{f.title}</Text>
          </div>
          <Text color="secondary" size="sm">
            {f.fix}
          </Text>
        </div>
      ))}
    </Card>
  );
}

export function Settings() {
  const { state, act, call, computer } = useHuysync();
  const [profiles, setProfiles] = useState<string[]>([]);
  const [name, setName] = useState("");
  const refresh = useCallback(async () => {
    try {
      setProfiles(
        ((await call("group.list_profiles", {})) as { profiles: string[] })
          .profiles,
      );
    } catch {
      setProfiles([]);
    }
  }, [call]);
  useEffect(() => void refresh(), [refresh]);
  if (!state) return null;
  const own = state.ownership as {
    available?: boolean;
    state?: string;
    problems?: string[];
  };
  return (
    <div className="hs-masonry">
      <div
        className="g-narrow-only g-card"
        style={{ padding: 0, border: 0, background: "transparent" }}
      >
        <Appearance />
      </div>
      <Doctor />
      <ShortcutsCard />
      <ZonesCard />
      <RemoteCard />
      <ReceiversCard />
      <HomeAssistantCard />
      <Card padding={5}>
        <Heading level={3}>Group</Heading>
        <div style={{ margin: "12px 0" }}>
          <SegmentedControl
            label="Kind"
            value={state.group.kind}
            onChange={(v) =>
              void act("group.configure", {
                kind: v as "speakers" | "earphones",
              })
            }
          >
            <SegmentedControlItem value="speakers" label="Speakers" />
            <SegmentedControlItem value="earphones" label="Earphones" />
          </SegmentedControl>
        </div>
        <Switch
          label="Measure when an output joins"
          value={state.group.auto_calibrate}
          onChange={(v) => void act("group.configure", { auto_calibrate: v })}
        />
        <Switch
          label="Known outputs rejoin by themselves"
          value={state.group.auto_join}
          onChange={(v) => void act("group.configure", { auto_join: v })}
        />
        <div style={{ marginTop: 12 }}>
          <Button
            label="Measure latencies now"
            variant="secondary"
            clickAction={async () =>
              void (await act("calibration.start", {}, "calibration started"))
            }
          />
        </div>
      </Card>
      <Card padding={5}>
        <Heading level={3}>Engine</Heading>
        <div style={{ margin: "12px 0" }}>
          <SegmentedControl
            label="Latency"
            value={state.engine.latency_mode}
            onChange={(v) =>
              void act("engine.set_latency_mode", {
                mode: v as "low" | "balanced" | "safe",
              })
            }
          >
            <SegmentedControlItem value="low" label="Low" />
            <SegmentedControlItem value="balanced" label="Balanced" />
            <SegmentedControlItem value="safe" label="Safe" />
          </SegmentedControl>
        </div>
        <SegmentedControl
          label="Resampler"
          value={state.engine.resampler_quality}
          onChange={(v) =>
            void act("engine.set_resampler_quality", {
              quality: v as "fast" | "balanced" | "best",
            })
          }
        >
          <SegmentedControlItem value="fast" label="Fast" />
          <SegmentedControlItem value="balanced" label="Balanced" />
          <SegmentedControlItem value="best" label="Best" />
        </SegmentedControl>
        <Text color="secondary">{`group latency ${state.engine.group_latency_ms.toFixed(0)} ms`}</Text>
      </Card>
      <Card padding={5}>
        <Heading level={3}>Profiles</Heading>
        <Text color="secondary">
          A profile is who plays: the members and their settings.
        </Text>
        <div className="hs-row" style={{ margin: "10px 0" }}>
          {profiles.map((p) => (
            <Button
              key={p}
              label={p}
              variant="secondary"
              size="sm"
              clickAction={async () =>
                void (await act(
                  "group.load_profile",
                  { name: p },
                  `loaded ${p}`,
                ))
              }
            />
          ))}
        </div>
        <div className="hs-row" style={{ alignItems: "flex-end" }}>
          <TextInput
            label="Save the group as"
            value={name}
            onChange={setName}
          />
          <Button
            label="Save"
            variant="primary"
            isDisabled={!name.trim()}
            clickAction={async () => {
              await act(
                "group.save_profile",
                { name: name.trim() },
                "profile saved",
              );
              setName("");
              await refresh();
            }}
          />
        </div>
      </Card>
      <Card padding={5}>
        <Heading level={3}>Outputs</Heading>
        {own.available === false ? (
          <Text color="secondary">
            This daemon does not take outputs from the desktop.
          </Text>
        ) : (
          <>
            <Badge
              variant={own.state === "owned" ? "success" : "neutral"}
              label={
                own.state === "owned"
                  ? "held by HuygenSync"
                  : "with the desktop"
              }
            />
            {(own.problems ?? []).map((p) => (
              <Text key={p} color="secondary">
                {p}
              </Text>
            ))}
            <div
              className="hs-row"
              style={{ marginTop: 10, display: computer ? undefined : "none" }}
            >
              <Button
                label="Take over"
                size="sm"
                variant="secondary"
                clickAction={async () =>
                  void (await act("ownership.takeover", {}))
                }
              />
              <Button
                label="Give back"
                size="sm"
                variant="ghost"
                clickAction={async () =>
                  void (await act("ownership.release", {}))
                }
              />
            </div>
          </>
        )}
      </Card>
      <AdvancedCards />
    </div>
  );
}
