// Appearance, as the Settings board has it: the mode, the accent, how frosted the glass is, whether the
// sidebar is shown, reduced motion, and (kept from before) compact tables. Remembered in this browser.
import { useAppearance } from "./ThemeProvider";
import {
  Card,
  Heading,
  SegmentedControl,
  SegmentedControlItem,
  Slider,
  Switch,
  Text,
} from "./kit";
import { ACCENTS, ACCENT_IDS, type ModeChoice } from "./themes";

export function AppearanceCard() {
  const a = useAppearance();
  return (
    <Card padding={5} data-testid="appearance">
      <Heading level={3}>Appearance</Heading>
      <Text color="secondary" size="sm">
        Changes apply at once and are saved for you, in this browser.
      </Text>
      <div className="g-stack">
        <SegmentedControl
          label="Mode"
          value={a.mode}
          onChange={(m) => a.set({ mode: m as ModeChoice })}
          data-testid="mode"
        >
          <SegmentedControlItem value="auto" label="Auto" />
          <SegmentedControlItem value="dark" label="Dark" />
          <SegmentedControlItem value="light" label="Light" />
        </SegmentedControl>
        <div>
          <span className="g-label">Accent</span>
          <div
            className="g-accents"
            role="radiogroup"
            aria-label="Accent colour"
          >
            {ACCENT_IDS.map((id) => {
              const tone = ACCENTS[id][a.theme.mode];
              return (
                <button
                  key={id}
                  type="button"
                  role="radio"
                  aria-checked={a.accent === id && !(a.windowsAccent && a.shell?.accent)}
                  className="g-accent"
                  data-testid={`accent-${id}`}
                  onClick={() => a.set({ accent: id, windowsAccent: false })}
                >
                  <span
                    className="g-accent-dot"
                    style={{
                      background: `radial-gradient(circle at 35% 30%, ${tone.acc}, ${tone.g2})`,
                    }}
                  />
                  <span>{ACCENTS[id].label}</span>
                </button>
              );
            })}
            {a.shell?.accent ? (
              // Inside the Windows app: the accent colour chosen in Windows' own settings.
              <button
                type="button"
                role="radio"
                aria-checked={a.windowsAccent}
                className="g-accent"
                data-testid="accent-windows"
                onClick={() => a.set({ windowsAccent: true })}
              >
                <span className="g-accent-dot" style={{ background: a.shell.accent }} />
                <span>Windows</span>
              </button>
            ) : null}
          </div>
        </div>
        <Slider
          label="Frost"
          value={a.frost}
          min={0}
          max={100}
          step={5}
          formatValue={(v) =>
            v < 34 ? "clearer" : v > 66 ? "frostier" : "between"
          }
          onChange={(v) => a.set({ frost: v })}
          onChangeEnd={(v) => a.set({ frost: v })}
          data-testid="frost"
        />
        <Switch
          label="Sidebar (also the button beside every page title)"
          value={a.sidebar}
          onChange={(v) => a.set({ sidebar: v })}
        />
        <Switch
          label="Reduce motion (also follows your system setting)"
          value={a.reduceMotion}
          onChange={(v) => a.set({ reduceMotion: v })}
        />
        <Switch
          label="Compact tables"
          value={a.density === "compact"}
          onChange={(v) => a.set({ density: v ? "compact" : "comfortable" })}
        />
      </div>
    </Card>
  );
}
