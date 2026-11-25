// Speaker layouts: one choice sets every output's role, matrix and crossover (stereo, party, a pair, with
// or without a sub, or surround from stereo: 3.0 to 5.1). Beside the controls, a plan of the room from
// above shows where each speaker should stand for the layout picked: picking another moves the speakers
// to their new places before anything is applied, each sending a soft cone of sound towards the listener.
import { useEffect, useState } from "react";
import {
  Badge,
  Button,
  SegmentedControl,
  SegmentedControlItem,
  Text,
} from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { LiveSlider } from "./controls";
import { place } from "./positions";
import { hasSub, layoutOf, layoutRoles, type LayoutName } from "./layoutRoles";

const LAYOUTS = [
  {
    value: "stereo",
    label: "Stereo",
    about: "every output plays both channels, left and right",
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
const ROLE_WORDS: Record<string, string> = {
  front_left: "front left",
  front_right: "front right",
  front_centre: "centre",
  rear_left: "rear left",
  rear_right: "rear right",
  sub: "sub (the lows)",
  left: "left",
  right: "right",
  centre: "mono",
  full: "stereo",
};

/** The room from above, the screen at the top and the listener in the middle: each speaker where it should
 * stand for its role, a cone of sound turned to the listener. Speakers glide to new places as the layout
 * changes (a CSS transition on each one's transform; still under reduced motion). */
function Plan({
  speakers,
}: {
  speakers: { id: string; role: string; name: string }[];
}) {
  const placed = place(speakers);
  return (
    <svg
      className="g-plan"
      viewBox="-1.2 -1.25 2.4 2.45"
      role="img"
      aria-label={`Where the speakers stand: ${placed
        .map((p) => `${speakers.find((s) => s.id === p.id)?.name ?? p.id} ${ROLE_WORDS[p.role] ?? p.role}`)
        .join(", ")}`}
      data-testid="layout-plan"
    >
      <defs>
        <linearGradient id="g-cone" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0" stopColor="var(--g-acc)" stopOpacity="0.45" />
          <stop offset="1" stopColor="var(--g-acc)" stopOpacity="0" />
        </linearGradient>
        <radialGradient id="g-floor">
          <stop offset="0" stopColor="var(--g-acc)" stopOpacity="0.10" />
          <stop offset="1" stopColor="var(--g-acc)" stopOpacity="0" />
        </radialGradient>
      </defs>
      <rect className="g-plan-room" x="-1.12" y="-1.17" width="2.24" height="2.29" rx="0.14" />
      <rect className="g-plan-screen" x="-0.42" y="-1.1" width="0.84" height="0.05" rx="0.025" />
      <text className="g-plan-note" x="0" y="-0.96" textAnchor="middle">
        screen
      </text>
      <circle cx="0" cy="0" r="0.8" fill="url(#g-floor)" />
      {[0.8, 0.55, 0.3].map((r) => (
        <circle key={r} className="g-plan-ring" cx="0" cy="0" r={r} />
      ))}
      {/* The listener: a head with its ears, facing the screen. */}
      <g className="g-plan-you">
        <circle r="0.075" />
        <ellipse cx="-0.08" cy="0.005" rx="0.018" ry="0.03" />
        <ellipse cx="0.08" cy="0.005" rx="0.018" ry="0.03" />
        <path d="M-0.02,-0.07 L0,-0.1 L0.02,-0.07" />
      </g>
      {placed.map((p) => {
        const deg = (Math.atan2(-p.y, -p.x) * 180) / Math.PI - 90;
        const name = speakers.find((s) => s.id === p.id)?.name ?? p.id;
        return (
          <g
            key={p.id}
            className="g-plan-spk"
            data-role={p.role}
            style={{ transform: `translate(${p.x}px, ${p.y}px)` }}
          >
            <title>{`${name}: ${ROLE_WORDS[p.role] ?? p.role}`}</title>
            <g className="g-plan-turn" style={{ transform: `rotate(${deg}deg)` }}>
              {p.role !== "sub" && <path className="g-plan-cone" d="M-0.05,0.06 L-0.2,0.42 Q0,0.5 0.2,0.42 L0.05,0.06 Z" fill="url(#g-cone)" />}
            </g>
            <circle className="g-plan-puck" r="0.105" />
            <text className="g-plan-tag" y="0.034" textAnchor="middle">
              {SHORT[p.role] ?? "?"}
            </text>
          </g>
        );
      })}
    </svg>
  );
}

export function LayoutCard() {
  const { state, act } = useHuysync();
  const members = state?.group.members ?? [];
  const roles = members.map((id) => state?.outputs[id]?.role ?? "full");
  // The daemon says which layout the group is in ("" when the roles were set one by one); the roles say
  // which output is its sub.
  const told = state?.group.layout ?? "";
  const fit = layoutOf(roles);
  const now = told && LAYOUTS.some((l) => l.value === told)
    ? { layout: told as LayoutName, sub: fit?.layout === told ? fit.sub : members.length - 1 }
    : fit;
  const [layout, setLayout] = useState<LayoutName>(now?.layout ?? "stereo");
  const [hz, setHz] = useState(100);
  const [sub, setSub] = useState<string>("");
  // The card opens on the layout the group is in.
  const nowName = now?.layout;
  useEffect(() => {
    if (nowName) setLayout(nowName);
  }, [nowName]);
  const withSub = hasSub(layout);
  const tooFew = members.length < (MIN_OUTPUTS[layout] ?? 0);
  const subId = sub || members[members.length - 1] || "";
  const preview = layoutRoles(layout, members.length, Math.max(0, members.indexOf(subId)));
  const speakers = members.map((id, i) => ({
    id,
    role: tooFew ? roles[i]! : preview[i]!,
    name: outputName(id, state?.outputs[id]),
  }));
  const applied = now?.layout === layout && (!withSub || members[now.sub] === subId);
  const about = LAYOUTS.find((l) => l.value === layout)?.about ?? "";
  const label = (v: string) => LAYOUTS.find((l) => l.value === v)?.label ?? v;
  return (
    <section className="g-card g-stage-card" aria-labelledby="layout-h" data-testid="layout">
      <div className="g-stage-ctl">
        <div className="g-stage-head">
          <h3 className="g-h g-h3" id="layout-h">
            Speaker layout
          </h3>
          <Badge label={now ? `Now: ${label(now.layout)}` : "Set one by one"} />
        </div>
        <Text color="secondary" size="sm">
          Sets every output&apos;s role, channels and crossover at once. The plan shows where each should stand.
        </Text>
        <SegmentedControl
          label="Layout"
          value={layout}
          onChange={(v) => setLayout(v as LayoutName)}
        >
          {LAYOUTS.map((l) => (
            <SegmentedControlItem
              key={l.value}
              value={l.value}
              label={l.label}
            />
          ))}
        </SegmentedControl>
        <p className={`g-stage-about${tooFew ? " g-warn-text" : ""}`} aria-live="polite">
          {tooFew
            ? `${label(layout)} needs ${MIN_OUTPUTS[layout]} outputs in the group; it has ${members.length}.`
            : about}
        </p>
        {withSub && members.length > 1 && (
          <>
            <SegmentedControl label="Sub" size="sm" value={subId} onChange={setSub}>
              {members.map((id) => (
                <SegmentedControlItem
                  key={id}
                  value={id}
                  label={outputName(id, state?.outputs[id])}
                />
              ))}
            </SegmentedControl>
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
        <div className="g-stage-actions">
          <Button
            label={applied ? "Applied" : "Apply layout"}
            variant="primary"
            isDisabled={members.length === 0 || tooFew || applied}
            data-testid="apply-layout"
            clickAction={async () =>
              void (await act(
                "group.set_layout",
                withSub
                  ? { layout, crossover_hz: hz, ...(sub ? { sub } : {}) }
                  : { layout },
                `${label(layout)} applied`,
              ))
            }
          />
          {!applied && !tooFew && members.length > 0 && (
            <span className="g-stage-hint">Shown on the plan; nothing changes until you apply it.</span>
          )}
        </div>
      </div>
      <div className="g-stage">
        {members.length > 0 ? (
          <Plan speakers={speakers} />
        ) : (
          <span className="g-stage-empty">Add speakers to the group to see where they go.</span>
        )}
      </div>
    </section>
  );
}
