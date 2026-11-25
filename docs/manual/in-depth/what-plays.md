---
title: Sources
summary: Every source kind, the ingest resampler and the mixer.
areas: sound/source
order: 9
---
## Kinds

| Kind | What it reads |
|---|---|
| tone, click, ramp, silence | Generated |
| file | A WAV file, pulled at the master rate |
| pipe | Raw PCM written by another program |
| network | A stream from another computer, with a sender key |
| loopback | The desktop's sound: a PipeWire sink named after the zone, read from its monitor |
| capture | An ALSA capture device |
| mix | Several of these, each with its own gain |

```sh
huysyncctl source list
huysyncctl source select file path=/home/me/song.wav
huysyncctl source mix tone:0.2 file:0.8 --duck 0
huysyncctl source stop
```

## At start

`[group] start_source` names what the main zone plays when the daemon starts: `loopback` (the default), `capture` or `none`. The other zones start silent. A kind this daemon does not have (no PipeWire, so no loopback) leaves the zone silent. While the loopback plays, its sink is the one the desktop lists, under the zone's name and above the sound cards' own sinks in priority, so the desktop's volume keys and sound settings reach it.

```sh
huysyncctl group start-source none
```

API: `group.configure` with `start_source`.

## Clocks

A live source with its own clock (network, capture) passes through one adaptive resampler at ingest, driven by the ingest buffer's fill level: that is the only place a source's clock difference is absorbed, so it never reaches the outputs. Files and generated sources need none.

## The mixer

`mix` plays several sources at once; `--duck N` makes source N lower the others by 12 dB while it sounds above a threshold.

On the computer itself, **Choose a file…** opens the desktop's file chooser through xdg-desktop-portal (`source.pick_file`: the reply waits for the person, and other requests are answered meanwhile); a phone types the path.

API: `source.list`, `source.select` (kind `mix` with its parts), `source.set_mix_gain`, `source.stop`, `source.pick_file`.
