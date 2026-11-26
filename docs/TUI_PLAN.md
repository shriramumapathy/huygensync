# U20: the terminal interface, redone

The owner, 2026-11-26: "I just don't like the TUI at all. Needs quite some changes. Gotta look good."
Chosen direction: **terminal-native** (top tabs, dense, keyboard first, like htop or lazygit), with the
web app's areas, words and colours.

## What is wrong today (seen on the fake daemon at 150 x 44)

- Six tabs of its own (Now, Speakers, Sound, Room, Tune, System). There is no Watch screen. Guests, the
  phone remote, receivers, Home Assistant, zones, the hearing check and the manual can only be reached
  through `:` commands.
- It prints what the web UI hides: device ids (`fake-0`, `bluealsa:…`, MAC addresses), `cached`,
  "together zone", `[source.none]`, "holds speaker AA:BB:…", "huygensync" in lower case.
- Its own periwinkle accent and theme names (dusk, porcelain, moss…), not the brand's.
- Layout: one-line rows in full-width boxes, half the screen empty, and two lines of key hints.
- A bug: inside tmux it quits at once. tmux answers FTXUI's start-up query (DECRQSS) with a reply that
  contains `q`, and `q` quits.

## Shape

```
 ┃╲╱┃ HuygenSync   Home  Speakers  Sound  Watch  Room  Tune  Settings      ✓ 0.4 ms
 ──────────────────────────────────────────────────────────────────────────────────
 Main zone · 3 speakers · This computer's sound               vol ━━━━━━●──  0 dB
 ┌ In sync ───────────────────┐ ┌ Speakers ─────────────────────────────────────────┐
 │   ⣠⣤⣤⣄   0.4 ms apart      │ │ ● Speaker 1   Bluetooth  in step  66 ms  ━━━●──   │
 ...
 ↑↓ choose  ⏎ open  ←→ volume  m mute  ? all keys  q quit
```

- **Header:** the mark in four characters, the name, seven tabs (keys 1 to 7, Tab, F1 to F7), and the sync
  verdict on the right in its colour.
- **Zone line:** zone, speaker count, what plays in words (`api::source_words`), and the group volume.
- **Body:** cards with rounded corners, laid out by width. At 120 columns or more there are two columns;
  from 80 to 119 there is one; below 80 it is compact (no cards, just sections). Below 60 x 18 it shows
  "Make the window larger" and nothing else.
- **Footer:** one line of the five keys that matter here, then `? all keys`. `?` opens an overlay with
  every key on this screen and the manual's one-paragraph summary of the screen.
- **Colours:** the web's six accents (Sand, Glacier, Lilac, Sage, Rose, Graphite), dark or light (auto from
  COLORFGBG), the same hex values as `apps/webui/src/ui/themes.ts`. The old names stay as aliases.
  Truecolor when the terminal says so; 256 colours otherwise; NO_COLOR is respected.
- **Words:** the web's. Kinds are Bluetooth, Wired, HDMI, USB, Built-in; states are in step, joining, out
  of step, lost; a delay is measured, saved or estimated. No ids except in a speaker's details, under
  "Technical".

## Screens

1. **Home:** a sync card (the braille halo, the spread in ms, the last minute as a sparkline) beside the
   zone's speakers (state dot, name, kind, state, lag, volume bar). Under them, what plays and the source
   keys.
2. **Speakers:** three groups as on the web: In this zone, Available, Bluetooth nearby. Then guests (an
   invite link, with a QR code drawn in half-blocks, and the seats), then auto-join, codecs and self-heal
   as switches.
3. **Sound:** sub-tabs Equalizer, Listening, Scenes, Lip sync, What plays. The equaliser keeps its curve,
   redrawn with a filled area and the bands as handles.
4. **Watch (new):** open a file by path (with Tab completion) or from the recent list; transport and a
   position bar; where the picture plays (this computer's screens, TVs found); picture delay.
5. **Room:** a measure card (the speakers' lags as bars), room correction before and after as two curves.
6. **Tune by ear:** today's view, cleaned up: one row per speaker with the lag bar, the clicks key, step
   chips.
7. **Settings:** a section list on the left and the section on the right: Appearance (theme), Outputs and
   the desktop (takeover in words), Group, Zones, Phone remote, Receivers, Home Assistant, Profiles,
   Engine, Health, Keyboard.

## Work, in order (each step ends with the tests green and a commit)

1. **Chrome:** palette (web accents), header, zone line, footer, `?` overlay, width tiers, the "larger"
   message. Fix the tmux quit: terminal replies are dropped before key handling.
2. **Words:** one `ui_words` module (kinds, states, delay sources, takeover items) and every view on it.
3. **Home**, then **Speakers** (with guests), then **Watch**.
4. **Sound** sub-tabs, **Room**, **Tune by ear**.
5. **Settings** with its sections.
6. Look at it in a real terminal at 80 x 24, 120 x 36 and 200 x 55, in dark and light, through tmux. Each
   screen goes on the design canvas as a "Terminal" board.

## Tests

- View tests render every screen to a string at 60, 80, 120 and 200 columns and check that:
  - no line is wider than the screen;
  - no id or MAC address appears outside the details;
  - the tab names are the seven above;
  - each screen's key bar has at most one line.
- A model test feeds a DECRQSS reply (`ESC P 1 $ r 2 q ESC \`) and checks that it does not quit.
- `scripts/check_parity.py` keeps checking that every method is reachable.
- Watch's new keys are covered in `apps_ui_test`.

## Not in this round

- Mouse beyond what works today (clicks on tabs and rows).
- Images (sixel or kitty), since not every terminal has them.
- The Windows console. `huysyncctl ui` is built for Unix; the Windows app is the web UI in a window, and
  it has the web's screens minus those PLATFORMS.md marks "No".
