// Keyboard shortcuts: the daemon's table (the same keys in every window of the web UI, the Windows app and
// the phone), what each action does here, and the Settings card that changes them.
import { useCallback, useEffect, useState } from "react";
import { Button, Card, Heading, Text } from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";
import type { DaemonState } from "../api/store";

export interface ShortcutRow {
  id: string;
  label: string;
  web?: string;
  default_web?: string;
  tui?: string;
  default_tui?: string;
}

const SLEEP_STEPS = [0, 15, 30, 60, 90];
const VOLUME_STEP_DB = 1;

/** The table, asked for when connected and again whenever any window changes it. */
export function useShortcutTable(): ShortcutRow[] {
  const { call, connection, events } = useHuysync();
  const [rows, setRows] = useState<ShortcutRow[]>([]);
  const load = useCallback(async () => {
    try {
      setRows(
        ((await call("shortcuts.get", {})) as { actions: ShortcutRow[] })
          .actions,
      );
    } catch {
      setRows([]); // an older daemon: no shortcuts beyond the area numbers
    }
  }, [call]);
  useEffect(() => {
    if (connection === "open") void load();
  }, [connection, load]);
  const last = events[0];
  useEffect(() => {
    if (last?.type === "shortcuts_changed") void load();
  }, [last, load]);
  return rows;
}

type Act = ReturnType<typeof useHuysync>["act"];
type Call = ReturnType<typeof useHuysync>["call"];

/** Runs one action against the state as it is now. */
export async function runShortcut(
  id: string,
  state: DaemonState,
  act: Act,
  call: Call,
): Promise<void> {
  switch (id) {
    case "night":
      await act("group.night_mode", { on: !state.group.night });
      return;
    case "loudness":
      await act("source.set_loudness", {
        enabled: !state.source.loudness.enabled,
      });
      return;
    case "sleep": {
      const now = state.group.sleep_minutes;
      const next = SLEEP_STEPS.find((m) => m > now) ?? 0;
      await act(
        "group.sleep",
        { minutes: next },
        next ? `Sleep in ${next} min` : "Sleep timer off",
      );
      return;
    }
    case "dialogue":
      await act("group.set_voice", {
        dialogue: !(state.group.voice?.dialogue ?? false),
      });
      return;
    case "mono":
      await act("group.set_voice", {
        mono: !(state.group.voice?.mono ?? false),
      });
      return;
    case "volume_up":
    case "volume_down": {
      const factor = Math.pow(
        10,
        (id === "volume_up" ? VOLUME_STEP_DB : -VOLUME_STEP_DB) / 20,
      );
      const gain = Math.min(4, Math.max(0, state.engine.volume * factor));
      await act("group.set_volume", { gain });
      return;
    }
    case "next_scene":
    case "previous_scene": {
      const names = (
        (await call("scene.list", {})) as { scenes: { name: string }[] }
      ).scenes.map((s) => s.name);
      if (names.length === 0) return;
      const at = names.indexOf(state.group.scene.current);
      const step = id === "next_scene" ? 1 : -1;
      const next = names[(at + step + names.length) % names.length]!;
      await act("scene.apply", { name: next }, `Scene: ${next}`);
      return;
    }
    default:
      return;
  }
}

export function ShortcutsCard() {
  const { act } = useHuysync();
  const rows = useShortcutTable().filter((r) => r.web !== undefined);
  const [capturing, setCapturing] = useState<string | null>(null);
  useEffect(() => {
    if (!capturing) return;
    const onKey = (e: KeyboardEvent) => {
      e.preventDefault();
      e.stopPropagation();
      if (e.key !== "Escape" && e.key.length === 1)
        void act(
          "shortcuts.set",
          { ui: "web", action: capturing, key: e.key },
          `${capturing}: ${e.key}`,
        );
      setCapturing(null);
    };
    window.addEventListener("keydown", onKey, { capture: true });
    return () =>
      window.removeEventListener("keydown", onKey, { capture: true });
  }, [capturing, act]);
  return (
    <Card padding={5} data-testid="shortcuts">
      <Heading level={3}>Keyboard shortcuts</Heading>
      <Text color="secondary">
        The same keys in every window. 1 to 6 open the areas and cannot be
        changed.
      </Text>
      <div style={{ marginTop: 12 }}>
        {rows.map((r) => (
          <div
            key={r.id}
            className="hs-row"
            style={{ justifyContent: "space-between", marginTop: 6 }}
          >
            <span>{r.label}</span>
            <span className="hs-row" style={{ gap: 8 }}>
              <kbd
                className="g-num"
                style={{ minWidth: 24, textAlign: "center" }}
              >
                {capturing === r.id ? "…" : r.web}
              </kbd>
              <Button
                label={capturing === r.id ? "Press a key" : "Change"}
                size="sm"
                variant="ghost"
                clickAction={async () =>
                  setCapturing(capturing === r.id ? null : r.id)
                }
              />
            </span>
          </div>
        ))}
      </div>
      <div style={{ marginTop: 12 }}>
        <Button
          label="Reset to the defaults"
          singleFlight
          size="sm"
          variant="secondary"
          clickAction={async () =>
            void (await act(
              "shortcuts.reset",
              { ui: "web" },
              "Shortcuts reset",
            ))
          }
        />
      </div>
    </Card>
  );
}
