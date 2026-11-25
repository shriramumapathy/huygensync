---
title: Scenes
summary: What a scene holds, crossfades and schedules.
areas: sound/scenes
order: 7
---
A scene is a named snapshot of the group's sound: volume, group equalizer, compressor and night mode, loudness and voice settings. Applying one crossfades from the current values over a given time (default about a second), so nothing jumps. A scene can be scheduled at a minute of the day; the daemon applies it when its wall clock reaches it.

```sh
huysyncctl scene save Late
huysyncctl scene apply Late 2000
huysyncctl scene schedule Late 22:30
huysyncctl scene schedule Late off
```

Scenes do not change which outputs play: that is a profile (see [Settings](#settings)).

API: `scene.save`, `scene.apply`, `scene.list`, `scene.schedule`.
