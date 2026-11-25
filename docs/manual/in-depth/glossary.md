---
title: Terms
summary: The terms the daemon and this manual use.
areas: manual
order: 18
---
- **Halo**: Home's view of every output's sync error on a ±5 ms scale.
- **Together zone**: ±1 ms of the target time.
- **Spread**: the largest minus the smallest sync error among the playing outputs.
- **Lag**: an output's downstream latency estimate, from its best source.
- **Trim**: a manual correction added to the lag, within ±500 ms.
- **Group latency**: how far ahead of sound the group plays: the slowest output plus host buffer and headroom.
- **Delay-locked loop**: the filter that turns an output's wake-up times into a smooth position and rate.
- **Zone**: a group with its own engine, source and time line.
