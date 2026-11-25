---
title: How sync works, and Home
summary: The time line, the delay-locked loop, the controller, the spread and the halo.
areas: home
order: 2
---
:::figure drift One output late on the time line, steered back until it meets the others at the same moment.:::

## One time line

Timeline frame *n* is due to become sound at `T(n) = T0 + n / 48000 + G` on every output. `G`, the group latency, is the largest output latency in the group plus a host buffer target and headroom. Every output is steered to meet `T(n)`.

## What each output is measured by

Each output thread waits on its device with a timeout, reads the device's status (frames available, delay, timestamp) once per wake-up, and feeds the pair *(frames consumed, timestamp)* to a delay-locked loop. The loop turns jittery wake-ups into a smooth playback position and the device's real rate, the clock shown on Home in parts per million.

## The controller

| Error | Action |
|---|---|
| Under 0.5 ms | Hold; the ratio returns to the device's rate |
| 0.5 to 40 ms | A PI controller trims the resample ratio, ±0.1 % normally, ±0.5 % to catch up |
| Over 40 ms, or after an underrun | A hard resync: jump to the right position, crossfaded |

A change of `G` (a slower output joins) moves every output by the same step at the same timeline position, so the group jumps together instead of falling apart.

## The spread and the halo

The [[spread]] is the largest minus the smallest sync error among the playing outputs, now {live:spread}, with {live:speakers} speakers. The verdict ({live:verdict}) is `in_sync` at 5 ms or less, `acceptable` to 10 ms, otherwise `out_of_sync`; `settling` while an output locks. It carries a basis, the weakest among the outputs: `measured`, `reported` or `assumed`. The spread is the daemon's own figure: it equals what is heard only if each output's [[lag]] is right, which is what measuring is for.

The [[halo]] draws each output's error on a ±5 ms scale; the [[together zone]] arc is ±1 ms.

```sh
huysyncctl status      # engine status, the group's verdict and spread
huysyncctl top         # live dashboard
huysyncctl group volume 0.8
huysyncctl night on
huysyncctl sleep 30
```

API: `engine.status`, `group.list`, `telemetry.subscribe` (the halo's live figures), `group.set_volume`, `group.night_mode`, `group.sleep`.
