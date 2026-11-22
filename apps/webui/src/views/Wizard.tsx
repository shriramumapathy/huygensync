// First run: an empty group. Pick the outputs, say what they are, and choose what to play.
import { useEffect, useState } from "react";
import {
  Button,
  Card,
  Heading,
  SegmentedControl,
  SegmentedControlItem,
  Text,
} from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";

interface Listed {
  id: string;
  name: string;
  kind: string;
  in_group: boolean;
  zone?: string; // another zone plays it
}

export function Wizard({ onDone }: { onDone?: () => void }) {
  const { call, act, state } = useHuysync();
  const members = new Set(state?.group.members ?? []);
  const [outputs, setOutputs] = useState<Listed[]>([]);
  const [sources, setSources] = useState<
    { kind: string; description: string }[]
  >([]);
  useEffect(() => {
    void call("device.list", {}).then((r) =>
      setOutputs(((r as { outputs?: Listed[] }).outputs ?? []) as Listed[]),
    );
    void call("source.list", {}).then((r) =>
      setSources(
        (r as { kinds?: { kind: string; description: string }[] }).kinds ?? [],
      ),
    );
  }, [call]);
  return (
    <Card padding={6} data-testid="wizard">
      <Heading level={2}>Set up your group</Heading>
      <Text color="secondary">
        Three steps. Everything can be changed later.
      </Text>
      <div style={{ marginTop: 20 }}>
        <Heading level={4}>1. What are they?</Heading>
        <div style={{ marginTop: 8 }}>
          <SegmentedControl
            label="Group kind"
            value={state?.group.kind ?? "speakers"}
            onChange={(v) =>
              void act("group.configure", {
                kind: v as "speakers" | "earphones",
              })
            }
          >
            <SegmentedControlItem value="speakers" label="Speakers in a room" />
            <SegmentedControlItem value="earphones" label="Earphones" />
          </SegmentedControl>
        </div>
      </div>
      <div style={{ marginTop: 20 }}>
        <Heading level={4}>2. Pick the outputs</Heading>
        <div className="hs-row" style={{ marginTop: 8 }}>
          {outputs.length === 0 && (
            <Text color="secondary">
              No outputs found. Find one in Speakers.
            </Text>
          )}
          {outputs.map((o) => (
            <Button
              key={o.id}
              label={
                members.has(o.id)
                  ? `${o.name || o.id} ✓`
                  : o.zone
                    ? `${o.name || o.id} (in ${o.zone})`
                    : `Add ${o.name || o.id}`
              }
              isDisabled={members.has(o.id) || !!o.zone}
              variant="secondary"
              data-testid={`wizard-add-${o.id}`}
              clickAction={async () => {
                await act("group.add", { id: o.id }, `${o.name || o.id} added`);
              }}
            />
          ))}
        </div>
      </div>
      <div style={{ marginTop: 20 }}>
        <Heading level={4}>3. Choose what to play</Heading>
        <div className="hs-row" style={{ marginTop: 8 }}>
          {sources.map((s) => (
            <Button
              key={s.kind}
              label={s.kind}
              tooltip={s.description}
              variant={state?.source.kind === s.kind ? "primary" : "ghost"}
              clickAction={async () => {
                await act(
                  "source.select",
                  { kind: s.kind },
                  `playing ${s.kind}`,
                );
              }}
            />
          ))}
        </div>
      </div>
      <div className="hs-row" style={{ marginTop: 24 }}>
        <Button
          label="Done"
          variant="primary"
          isDisabled={!onDone}
          onClick={onDone}
          data-testid="wizard-done"
        />
        {!onDone && <Text color="secondary">Add at least one output.</Text>}
      </div>
    </Card>
  );
}
