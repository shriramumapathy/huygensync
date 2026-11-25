---
title: Getting started
summary: What runs where, the first run, and the three ways to control it.
areas: home
order: 1
---
HuygenSync is a daemon, `huysyncd`, with three front ends that do the same things: this web interface, the terminal interface (`huysyncctl ui`) and the command line (`huysyncctl`). Every action in one has its equivalent in the others; this version of the manual gives the command for each.

:::figure clocks Every speaker keeps its own time, a little fast or slow. The time line nudges each one back.:::

## The pieces

- **huysyncd** holds the outputs, plays the sound and keeps every output on one time line. It answers requests on a local socket and, with `--http`, serves this interface on 127.0.0.1.
- **huysyncctl** talks to it from the terminal. `huysyncctl` alone prints every command.
- The **phone remote** (`--remote`, off by default) serves the same interface to phones on the home network.

## The first run

The first page asks the group's kind, its outputs and its source. The same from the terminal:

```sh
huysyncctl group kind speakers
huysyncctl group add bluealsa:AA:BB:CC:DD:EE:FF
huysyncctl source select tone
```

Adding the second output to a speakers group starts one acoustic calibration of the whole group, unless the output already has a measured [[lag]] or you pass `--no-calibrate`. See [Measuring the room](#room).

## Where the timing comes from

Each output's sound time is when it was written, plus what is still queued on the host, plus its own downstream latency (codec, radio, the speaker's buffer). The first two are measured continuously; the third is estimated, then measured. [How sync works](#home) has the detail.

## Ownership

While running, the daemon has exclusive use of the outputs it manages: Bluetooth through BlueALSA, wired outputs through ALSA `hw:` devices, with no sound server in between. However it stops, it restores the desktop's defaults. See [Taking over the outputs](#outputs).
