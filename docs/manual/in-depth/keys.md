---
title: Shortcuts
summary: Default keys, your own, and where they are kept.
areas: settings/keys
order: 15
---
The web interface and the terminal interface each have a table of shortcuts: an action (night mode, sleep, volume up and down, mute, a scene) and a key. Defaults ship with the daemon; yours are kept in `[shortcuts]` in the configuration, separately for `web` and `tui`.

```sh
huysyncctl shortcuts
huysyncctl shortcuts set web night n
huysyncctl shortcuts reset web
```

Keys that are always there: 1 to 6 for the areas, ? for this manual, and the arrow keys on a focused control (Shift for a bigger step, Alt for a finer one).

API: `shortcuts.get`, `shortcuts.set`, `shortcuts.reset`.
