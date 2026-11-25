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
| capture | An ALSA capture device |
| mix | Several of these, each with its own gain |

```sh
huysyncctl source list
huysyncctl source select file path=/home/me/song.wav
huysyncctl source mix tone:0.2 file:0.8 --duck 0
huysyncctl source stop
```

## Clocks

A live source with its own clock (network, capture) passes through one adaptive resampler at ingest, driven by the ingest buffer's fill level: that is the only place a source's clock difference is absorbed, so it never reaches the outputs. Files and generated sources need none.

## The mixer

`mix` plays several sources at once; `--duck N` makes source N lower the others by 12 dB while it sounds above a threshold.

API: `source.list`, `source.select` (kind `mix` with its parts), `source.set_mix_gain`, `source.stop`.
