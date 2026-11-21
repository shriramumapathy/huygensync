// Speaker layouts: one choice sets every output's role, matrix and crossover (stereo, party, a pair, with
// or without a sub, or surround from stereo: 3.0 to 5.1). A plan shows where each speaker should stand.
import { useState } from "react";
import {
  Button,
  Card,
  Heading,
  SegmentedControl,
  SegmentedControlItem,
  Text,
} from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { LiveSlider } from "./controls";
import { place } from "./positions";

const LAYOUTS = [
  {
    value: "stereo",
    label: "Stereo",
    about: "left and right alternate across the outputs",
  },
  {
    value: "party",
    label: "Party",
    about: "every output plays everything, in mono",
  },
  {
    value: "pair",
    label: "Pair",
    about: "the first two are left and right; the rest play both",
  },
  {
    value: "stereo_sub",
    label: "Stereo + sub",
    about: "stereo, and one output plays only the lows",
  },
  {
    value: "pair_sub",
    label: "Pair + sub",
    about: "a pair, and one output plays only the lows",
  },
  {
    value: "3.0",
    label: "3.0",
    about:
      "front left, right and centre, in the group's order: voices come from the middle",
  },
  {
    value: "3.1",
    label: "3.1",
    about: "3.0, and one output plays only the lows",
  },
  {
    value: "5.0",
    label: "5.0",
    about:
      "3.0, then rear left and right playing the room's ambience from stereo",
  },
  {
    value: "5.1",
    label: "5.1",
    about: "5.0, and one output plays only the lows",
  },
] as const;
const MIN_OUTPUTS: Record<string, number> = {
  "3.0": 3,
  "3.1": 4,
  "5.0": 5,
  "5.1": 6,
};
const SHORT: Record<string, string> = {
  front_left: "FL",
  front_right: "FR",
  front_centre: "C",
  rear_left: "RL",
  rear_right: "RR",
  sub: "Sub",
  left: "L",
  right: "R",
  centre: "M",
  full: "LR",
};

/** Where each output stands for its role now, from above; the listener is in the middle. */
function Plan({
  speakers,
}: {
  speakers: { id: string; role: string; name: string }[];
}) {
  const placed = place(speakers);
  return (
    <svg
      viewBox="-1.1 -1.1 2.2 2.2"
      width="220"
      height="220"
      role="img"
      aria-label="Where the speakers stand"
      data-testid="layout-plan"
    >
      <rect
        x="-0.5"
        y="-1.05"
        width="1"
        height="0.08"
        rx="0.02"
        fill="currentColor"
        opacity="0.35"
      />
      <circle
        cx="0"
        cy="0"
        r="0.8"
        fill="none"
        stroke="currentColor"
        opacity="0.15"
        strokeWidth="0.01"
      />
      <circle cx="0" cy="0" r="0.06" fill="currentColor" opacity="0.6" />
      {placed.map((p) => (
        <g key={p.id} transform={`translate(${p.x} ${p.y})`}>
          <title>{`${speakers.find((s) => s.id === p.id)?.name ?? p.id}: ${p.role}`}</title>
          <circle r="0.11" fill="var(--g-accent, #4f7cff)" opacity="0.85" />
          <text y="0.035" textAnchor="middle" fontSize="0.1" fill="#fff">
            {SHORT[p.role] ?? "?"}
          </text>
        </g>
      ))}
    </svg>
  );
}
type Layout = (typeof LAYOUTS)[number]["value"];

export function LayoutCard() {
  const { state, act } = useHuysync();
  const members = state?.group.members ?? [];
  const [layout, setLayout] = useState<Layout>("stereo");
  const [hz, setHz] = useState(100);
  const [sub, setSub] = useState<string>("");
  const withSub =
    layout === "stereo_sub" ||
    layout === "pair_sub" ||
    layout === "3.1" ||
    layout === "5.1";
  const tooFew = members.length < (MIN_OUTPUTS[layout] ?? 0);
  const speakers = members.map((id) => ({
    id,
    role: state?.outputs[id]?.role ?? "full",
    name: outputName(id, state?.outputs[id]),
  }));
  const about = LAYOUTS.find((l) => l.value === layout)?.about ?? "";
  return (
    <Card padding={4} className="hs-wide" data-testid="layout">
      <Heading level={4}>Speaker layout</Heading>
      <Text color="secondary" size="sm">
        Sets every output&apos;s role, channels and crossover at once.
      </Text>
      <div style={{ margin: "10px 0" }}>
        <SegmentedControl
          label="Layout"
          value={layout}
          onChange={(v) => setLayout(v as Layout)}
        >
          {LAYOUTS.map((l) => (
            <SegmentedControlItem
              key={l.value}
              value={l.value}
              label={l.label}
            />
          ))}
        </SegmentedControl>
      </div>
      <Text color="secondary" size="sm">
        {tooFew
          ? `${layout} needs ${MIN_OUTPUTS[layout]} outputs in the group.`
          : about}
      </Text>
      {members.length > 0 && <Plan speakers={speakers} />}
      {withSub && (
        <>
          <div style={{ margin: "10px 0" }}>
            <SegmentedControl
              label="Sub"
              value={sub || members[members.length - 1] || ""}
              onChange={setSub}
            >
              {members.map((id) => (
                <SegmentedControlItem
                  key={id}
                  value={id}
                  label={outputName(id, state?.outputs[id])}
                />
              ))}
            </SegmentedControl>
          </div>
          <LiveSlider
            label="Crossover"
            value={hz}
            min={40}
            max={250}
            step={5}
            format={(v) => `${v} Hz`}
            onSend={setHz}
          />
        </>
      )}
      <div style={{ marginTop: 10 }} />
      <Button
        label="Apply layout"
        variant="primary"
        isDisabled={members.length === 0 || tooFew}
        data-testid="apply-layout"
        clickAction={async () =>
          void (await act(
            "group.set_layout",
            withSub
              ? { layout, crossover_hz: hz, ...(sub ? { sub } : {}) }
              : { layout },
            `layout ${layout} applied`,
          ))
        }
      />
    </Card>
  );
}
