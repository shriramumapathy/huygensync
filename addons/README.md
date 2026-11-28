# Player add-ons

UNTESTED: written without mpv, VLC or Lua at hand; never run.

HuygenSync's speakers play a little later than a video player expects: the group latency, often 200 to
300 ms with Bluetooth. Lips then move before the voice is heard.

**First, the platform way.** huysyncd reports that latency on the "HuygenSync" sink, and players that ask
their sink how late it is (mpv, VLC, browsers) hold the picture back by themselves. Check it:

1. Start huysyncd and play into the "HuygenSync" output.
2. `pactl list sinks | grep -A40 HuygenSync | grep -i latency` should show about the figure that
   `huysyncctl state | grep lipsync_ms` prints.
3. Play a clip with clear lip movements (a news reader) in mpv. If lips and voice match, you need nothing
   here.

**If they do not match**, use the add-on for your player. It reads the same figure from a small file the
daemon keeps up to date (`$XDG_RUNTIME_DIR/huysync/lipsync.json`, removed when the daemon stops) and sets
the player's audio delay. It only adds its own part: a delay you set by hand stays.

| Player | Install | Notes |
| --- | --- | --- |
| mpv | copy `mpv/huysync-lipsync.lua` to `~/.config/mpv/scripts/` | follows changes every second; `script-opts/huysync-lipsync.conf`: `enabled=no`, `extra_ms=40` |
| VLC 3 or 4 | copy `vlc/huysync_lipsync.lua` to `~/.local/share/vlc/lua/extensions/`, then View > HuygenSync lip-sync | applies when a video starts |

Do not use an add-on when the platform way already works: the picture would be held back twice.

## Windows

Both add-ons work on Windows too (UNTESTED there). Windows gives players no way to learn HuygenSync's
delay from the sound device without a driver, so on Windows these add-ons are how mpv and VLC keep the
picture in step. huysyncd writes the figure to `%LOCALAPPDATA%\HuygenSync\huysync\lipsync.json`.

- mpv: copy `mpv/huysync-lipsync.lua` into `%APPDATA%\mpv\scripts\`.
- VLC: copy `vlc/huysync_lipsync.lua` into `%APPDATA%\vlc\lua\extensions\`, restart VLC and enable it
  under View.
