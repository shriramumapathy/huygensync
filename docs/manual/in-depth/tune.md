---
title: Tune by ear
summary: Lag, trim, the latency map, and what a trim changes.
areas: tune
order: 11
---
:::figure clocks Ears hear a tenth of a millisecond; the clocks hold what you set.:::

## Lag and trim

An output's [[lag]] is its estimated downstream latency, from the best source the estimator has. A [[trim]] is added on top by hand, within ±500 ms. The engine is given lag + trim, clamped to 0 to 2000 ms; nothing else forms that sum, so a new measurement replaces the lag and keeps your trim.

## The latency map

Each output is a lane on a shared axis; its marker sits at lag + trim. The reference (the star) is the output the others are matched against. The map zooms from ±2 s to ±2 ms, where one sample at 48 kHz is a visible tick, with ticks on a 1, 2, 5 progression. A marker moves at once in the page (the change is sent coalesced, the last value winning) and its lane shimmers while the output re-locks.

```sh
huysyncctl tune                 # the same, in the terminal, with the arrow keys
huysyncctl output trim ID 12.5
huysyncctl output latency ID 180
```

Changing a trim changes that output's target time only; the controller slews to it (or resyncs, past 40 ms). If the output becomes the slowest, the group latency moves and the whole group jumps together.

API: `output.set_trim`, `output.set_latency`.
