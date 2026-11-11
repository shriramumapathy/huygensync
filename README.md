# HuygenSync

*An odd sympathy between speakers.*

HuygenSync plays one audio stream on several speakers at once and keeps them in time with each other. The
speakers can be Bluetooth speakers of different brands, the laptop's own speakers, the headphone jack, HDMI
or USB outputs, in any mix.

In 1665 Christiaan Huygens hung two pendulum clocks on the same beam and found that they fell into step on
their own. He called it "an odd kind of sympathy". This project does the same for loudspeakers.

> **Status: under construction.** This repository is a clean C++20 rewrite of a working proof of concept.
> See `PROGRESS.md` for what is built and verified so far. Nothing here has been run on real speakers yet
> unless `PROGRESS.md` says so.

## What it does

- **Any outputs, one group.** Pick Bluetooth, built-in, jack, HDMI and USB outputs and play to all of them.
- **Stays in sync.** Each output's real playback position is measured and steered by tiny changes in
  playback speed, so corrections are inaudible.
- **Calibrates itself.** A short sweep per speaker, recorded by the laptop's microphone, measures the delay
  each speaker adds on its own. Results are cached per device.
- **Several sources.** System audio, files, a pipe, a network sender or a capture device.
- **Per-speaker control.** Volume, left/right/mono routing, equaliser and delay trim.
- **Three ways to drive it.** A command-line tool, a web UI on the same machine, and a Windows desktop app.

## How it works, briefly

1. Audio from the source is resampled once onto a master timeline driven by the computer's monotonic clock.
2. Every output has its own thread that reads the timeline and writes to its device.
3. For each device, HuygenSync measures how many frames are queued and when, and predicts when each frame
   will become sound.
4. A controller compares that with the schedule and adjusts a per-output resampler by a fraction of a percent.
5. Delay inside the speaker itself (codec, radio, its own buffer) cannot be seen from the computer. That part
   comes from calibration, cached measurements and Bluetooth delay reports.

The full design is in [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

## Building

Requirements: a C++20 compiler (GCC 11+ or Clang 14+), CMake 3.22+, Ninja recommended.

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release -LE hardware
```

Optional backends are built when their development packages are present and skipped with a message when
they are not:

| Backend | Debian/Ubuntu package |
| --- | --- |
| ALSA | `libasound2-dev` |
| PipeWire | `libpipewire-0.3-dev` |
| BlueZ over D-Bus | `libsystemd-dev` |
| File decoding beyond WAV | `libavformat-dev libavcodec-dev libswresample-dev` |

## Trying it without any hardware

The daemon can run against simulated speakers, which is also how the test suite works.

```sh
./build/release/apps/huysyncd/huysyncd --backend fake &
./build/release/apps/huysyncctl/huysyncctl device list
./build/release/apps/huysyncctl/huysyncctl top
```

## Using it

```sh
huysyncd                                   # start the daemon (or enable the systemd user unit)
huysyncctl device list                     # every output the system offers
huysyncctl device scan                     # look for Bluetooth speakers
huysyncctl group add <device-id> ...       # choose the outputs
huysyncctl source select system            # or: file <path>, pipe, network
huysyncctl calibration start               # measure and align
huysyncctl top                             # live view
```

The web UI is served on `http://127.0.0.1:<port>` when enabled in the config. It is reachable from the same
machine only.

Exact commands may change while the project is being built; `huysyncctl --help` is authoritative.

## Repository layout

```text
include/huysync/   public interfaces and value types
core/              platform-neutral implementation: timeline, sync, dsp, calibration, engine, api, config
backends/          fake, alsa, pipewire, bluez, bluealsa, wasapi, winrt_bt
sources/           file, pipe, network, capture, loopback
apps/              huysyncd, huysyncctl, webui, windows
tests/             unit, sim, integration, hardware
docs/              ARCHITECTURE.md and design notes
```

The core never includes a platform header. Backends implement core interfaces; applications wire them together.

## Testing

Tests need no hardware and no real time. Simulated outputs have configurable clock error, latency, jitter
and failures, and a virtual clock drives them, so sync behaviour is checked deterministically.

```sh
./scripts/gate.sh          # debug, ASan+UBSan, TSan and release builds, all tests, layering and format checks
```

Tests labelled `hardware` need real speakers and are not part of the default run.

## Platform support

| Platform | State |
| --- | --- |
| Linux (laptop or desktop, PipeWire or ALSA) | Primary target |
| Windows 10 and 11 | Code written against the same core; not yet verified on a Windows machine |

## Documents

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md): design, audit of the proof of concept, and the reasoning.
- [`IMPLEMENTATION_PLAN.md`](IMPLEMENTATION_PLAN.md): the build phases and their exit criteria.
- [`CLAUDE.md`](CLAUDE.md): working rules for AI-assisted development in this repository.
- `PROGRESS.md`: current state.

## Origin

HuygenSync grew out of an embedded-systems project that synchronised five mixed Bluetooth speakers from one
C program:
<https://github.com/Shriram-10/embedded-project-bluetooth-synchroniser-relay>. That code is kept there as a
reference; none of it is reused here.

## Licence

Not chosen yet. Until a licence file is added, all rights are reserved by the author.
