<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/brand/huysync-motion-dark.svg">
    <img src="docs/brand/huysync-motion-light.svg" width="160" alt="The HuygenSync mark: two pendulums falling into step">
  </picture>
</p>

# HuygenSync

[![ci](https://github.com/shriramumapathy/huygensync/actions/workflows/ci.yml/badge.svg)](https://github.com/shriramumapathy/huygensync/actions/workflows/ci.yml)

*An odd sympathy between speakers.*

HuygenSync plays one audio stream on several speakers at once and keeps them in time with each other. The
speakers can be Bluetooth speakers of different brands, the laptop's own speakers, the headphone jack, HDMI
or USB outputs, in any mix.

In 1665 Christiaan Huygens hung two pendulum clocks on the same beam and found that they fell into step on
their own. He called it "an odd kind of sympathy". This project does the same for loudspeakers.

> **Status: implemented and tested against simulated devices; the new output path has not run on real
> speakers.** The first run on real speakers (through PipeWire) failed, and the output side was redesigned:
> while the daemon runs it owns every output itself, Bluetooth through BlueALSA and wired outputs through
> ALSA, and gives them back to the desktop when it stops. That takeover, and playing through BlueALSA, are
> written and tested against fakes only. The Windows code compiles in CI and its core tests pass there, but
> it has never run against Windows audio. The table below says exactly which is which; `docs/HANDOVER.md`
> lists what to try first.

## What works today

| Feature | State |
| --- | --- |
| Sync engine (timeline, measured position, rate trim, resync, ingest rate control) | Tested in simulation: 8 mixed outputs within 0.5 ms |
| DSP chain (routing, EQ, gain ramp, limiter, resampler, dither) | Tested (signal-level unit tests) |
| Acoustic calibration | Tested against a simulated room; never with a real microphone |
| Daemon, `huysyncctl`, Unix socket API | Working with the simulated backend (integration-tested end to end) |
| Web UI (React, own Glaze kit, six themes) | Every tab worked in headless Chrome against the simulated daemon (`scripts/check_webui.sh`); not yet used by a person against real speakers |
| Config, profiles, device database | Working (file tests incl. crash safety) |
| Sources: WAV, tone, pipe/stdin, network (token), FFmpeg files | Working (tested over real pipes and loopback TCP) |
| Taking the outputs from the desktop and giving them back | Logic tested against a simulated desktop, including a kill at every step; card reservation tested on a private D-Bus daemon; never run on a real desktop |
| ALSA backend (wired outputs) | Exercised against the ALSA null device only |
| BlueALSA outputs, BlueZ control, PipeWire input ("HuygenSync" sink) | Compiled, logic unit-tested, never run |
| Packaging (.deb, .rpm, CMake package, systemd user unit, man pages) | Built and inspected; not installed |
| Windows (WASAPI, WinRT Bluetooth, service) | Compiles in CI (MSVC); core tests pass on Windows; never run against Windows audio |
| Windows desktop app (WebView2 shell around the web UI) | Written on Linux; never compiled or run (CI compiles it only if the branch is pushed) |

## What it does

- **Any outputs, one group.** Pick Bluetooth, built-in, jack, HDMI and USB outputs and play to all of them.
- **Stays in sync.** Each output's real playback position is measured and steered by tiny changes in
  playback speed, so corrections are inaudible.
- **Calibrates itself.** A short sweep per speaker, recorded by the laptop's microphone, measures the delay
  each speaker adds on its own. Results are cached per device.
- **Several sources.** System audio, files, a pipe, a network sender or a capture device.
- **Per-speaker control.** Volume, left/right/mono routing, equaliser and delay trim.
- **Scenes and dynamics.** Save how the group sounds as a scene ("Movie", "Party", "Night") and switch
  with a crossfade, by hand or at a time of day. Night mode keeps quiet passages audible at a low volume,
  loudness normalisation evens out tracks of different loudness, and a sleep timer fades out and stops.
- **Lip-sync.** Video players are told how late the speakers play, so the picture waits for the sound;
  mpv and VLC add-ons do it where the system does not pass the figure on.
- **Several sources at once.** Mix system audio, a microphone and a file with their own volumes; music
  drops while someone speaks into the microphone.
- **Phone remote.** Off by default; `huysyncd --remote`, then pair a phone with the QR code in Settings:
  the same interface in the phone's browser, on your own network, with no app and no account.
- **Zones.** Several groups at once, each with its own speakers and its own music: the kitchen plays the
  radio while the living room plays a film.
- **Room correction.** One command measures every speaker at the listening position and proposes an
  equaliser that flattens it and gains that make them equally loud; apply it, compare, undo it.
- **Hot-plug.** A speaker the group had before joins again by itself when it appears, with its settings,
  fading in; one that drops out leaves the others undisturbed and is reopened as soon as it is back. Each
  output shows a health rating and, for Bluetooth speakers that report it, its battery.
- **Owns its outputs while it runs.** No sound server sits between HuygenSync and the speakers. Other
  programs keep playing by sending their sound to the "HuygenSync" sink. When the daemon stops, however it
  stops, the desktop gets its outputs back with no manual step.
- **Three ways to drive it.** A command-line tool and full-screen terminal UI, a designed web UI on the same
  machine (Overview, Mixer, Equalizer, Scenes & sound, Room, Devices, Tune, Settings, and a first-run
  wizard), and a Windows desktop app.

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

Requirements: a C++20 compiler, CMake 3.22+, Ninja recommended. CI builds with GCC 13, Clang 18 and MSVC
(Visual Studio 2022); development used GCC 15 and Clang 21. Older compilers may work but are not tested.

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
| PipeWire (input only: the "HuygenSync" sink) | `libpipewire-0.3-dev` |
| Bluetooth control and the takeover (D-Bus) | `libsystemd-dev` |
| File decoding beyond WAV | `libavformat-dev libavcodec-dev libswresample-dev` |

On Windows (from a Visual Studio 2022 developer prompt), the Windows backends and `huysync-service` are
built automatically:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build -L "unit|sim"
```

## Trying it without any hardware

The daemon can run against simulated speakers, which is also how the test suite works.

```sh
./build/release/apps/huysyncd/huysyncd --backend fake --http &   # prints the web UI address
./build/release/apps/huysyncctl/huysyncctl devices
./build/release/apps/huysyncctl/huysyncctl group add fake-0
./build/release/apps/huysyncctl/huysyncctl group add fake-1
./build/release/apps/huysyncctl/huysyncctl source select tone
./build/release/apps/huysyncctl/huysyncctl calibrate --wait        # against a simulated room
./build/release/apps/huysyncctl/huysyncctl top
./build/release/apps/huysyncctl/huysyncctl tune                    # the by-ear screen (q leaves)
```

## Using it

Bluetooth speakers need BlueALSA, installed once (Debian/Ubuntu names; nothing else needs root):

```sh
sudo apt-get install -y bluez-alsa-utils libasound2-plugin-bluez
sudo systemctl disable --now bluealsa.service        # HuygenSync starts it only while it runs
sudo usermod -aG audio "$USER"                       # then log out and in again
sudo install -m 0644 packaging/polkit/50-huysync-bluealsa.rules /etc/polkit-1/rules.d/
```

```sh
huysyncd                                   # start the daemon: it takes the outputs from the desktop
huysyncctl ownership                       # what it holds, and anything it could not take and why
huysyncctl devices                         # every output it can play on
huysyncctl scan on                         # look for Bluetooth speakers; then: pair / connect ADDRESS
huysyncctl group kind earphones            # only for earbuds/headphones: no test sweeps (default: speakers)
huysyncctl group add <device-id>           # choose the outputs (repeat); a speakers group measures itself
huysyncctl source select loopback          # system audio: play into the "HuygenSync" output
huysyncctl source select file path=/music/song.mp3 loop=true   # or: pipe ..., network token=..., tone
huysyncctl calibrate --wait                # measure again by hand with the laptop microphone
huysyncctl ui                              # full-screen: Now, Speakers, Sound, Room, Tune, System (1-6); ':' runs any command
huysyncctl group auto-join off             # outputs that appear are only announced (default: known ones rejoin)
huysyncctl scene save Movie                # how the group sounds now; later: scene apply Movie [CROSSFADE_MS]
huysyncctl scene schedule Night 22:30      # apply a scene every day at that local time
huysyncctl night on                        # night mode; loudness on [-18] evens out tracks; sleep 30
huysyncctl room --wait                     # measure the room (microphone); then: room apply | room undo
huysyncctl doctor                          # what is wrong, if anything, and what to do about it
huysyncctl source mix loopback capture:1.5 --duck 1   # system audio plus a microphone that ducks it
huysyncctl zone create kitchen             # another group; then: huysyncctl --zone kitchen group add ID
huysyncctl group layout stereo_sub --sub <device-id>   # one output plays the bass, the others the rest
huysyncctl tune                            # set each output's lag by ear (arrow keys); for earphones
huysyncctl top                             # live view, with the group's sync level (target: under 10 ms)
huysyncctl shutdown                        # stop; the desktop gets its outputs back
```

What to expect: desktop sound drops for about a second when the daemon starts and again when it stops, and
Bluetooth speakers reconnect both times. While it runs, other programs cannot open those outputs directly.
`huysyncctl release` and `huysyncctl takeover` do the same hand-over without stopping the daemon. If the
daemon is killed, the next `huysyncd` start, or `huysyncd --release`, puts everything back from its journal;
the systemd user unit does that by itself. `huysyncd --no-takeover` leaves the desktop alone and plays only
on what happens to be free.

The web UI is served on `http://127.0.0.1:<port>` with `huysyncd --http` (or `api.http = true` in the
config); the daemon logs the address with a one-session token. It is reachable from the same machine only.
`huysyncctl web` prints that address. `huysyncctl --help` and `man huysyncctl` list every command.

`huysync-tray` (started with the desktop session once installed) puts HuygenSync in the desktop's own media
controls and media keys (MPRIS: play/pause mutes the group, next/previous step through scenes) and adds a
tray icon with a menu (mute, night mode, clearer dialogue, next scene, sleep, open the web UI). KDE shows the
icon as it is; GNOME needs the AppIndicator extension for it, but shows the media controls either way.
Keyboard shortcuts are the same in every window and are changed in the web UI's Settings, with
`huysyncctl shortcuts set web|tui ACTION KEY`, or in `[shortcuts]` of the config.

If your shell sets `LD_LIBRARY_PATH` to a different glibc's libraries (some Nix profiles do), run the
programs with `env -u LD_LIBRARY_PATH`.

### AirPlay and Spotify Connect

HuygenSync does not receive them itself: `shairport-sync` (AirPlay 2) and `spotifyd` or `librespot`
(Spotify Connect) do, installed from your distribution and set up to play into the **HuygenSync** sink.
`packaging/receivers/` has the settings and a user unit; `huysyncctl receivers` and Settings → Receivers
show whether each is installed, playing into HuygenSync, and what it plays. The daemon never starts them.
Chromecast cannot be offered (only devices Google certifies may receive a cast); a Snapcast client or a
DLNA renderer playing into the sink works the same way.

### Home Assistant

Off until you set it up. In the configuration:

```toml
[mqtt]
enabled = true
host = "homeassistant.local"   # your MQTT broker (Mosquitto, or Home Assistant's add-on)
port = 1883
user = "huysync"
```

and put the broker password in `mqtt-password` beside the configuration, readable by you only
(`chmod 600`). After a restart HuygenSync appears in Home Assistant by itself (MQTT discovery): volume,
each speaker's mute, scene, zone, night mode, sleep, the sync spread, and each speaker's battery and health.
It cannot stop the daemon or change its configuration. `huysyncctl mqtt` says whether it is connected.
Plain MQTT on your network; TLS to the broker is not offered yet.

## Repository layout

```text
include/huysync/   public interfaces and value types
core/              platform-neutral implementation: timeline, sync, dsp, calibration, engine, api, config
backends/          fake, posix, http, alsa, bluealsa, bluez, linux_ownership, pipewire (input), samplerate,
                   wasapi, winrt_bt, winpipe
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
./scripts/gate.sh          # debug, ASan+UBSan, TSan, release and Clang builds, all tests, layering,
                           # forbidden-call, format and packaging checks
```

Tests labelled `hardware` need real speakers and are not part of the default run.

Every push runs the same gate on GitHub Actions (Ubuntu 24.04, GCC and Clang) plus a Windows build with
MSVC that runs the unit and simulation tests. Formatting is pinned to clang-format 21
(`.clang-format-version`); `./scripts/check_format.sh --fix` reformats.

## Platform support

| Platform | State |
| --- | --- |
| Linux (ALSA, BlueZ and BlueALSA; PipeWire or none for the desktop) | Primary target; built and tested here, not yet on real speakers |
| Windows 10 and 11 | Compiles in CI with MSVC and the core tests pass there; not yet run on a Windows machine with speakers |

## Documents

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md): design, audit of the proof of concept, and the reasoning.
- [`IMPLEMENTATION_PLAN.md`](IMPLEMENTATION_PLAN.md): the build phases and their exit criteria.
- [`CLAUDE.md`](CLAUDE.md): working rules for AI-assisted development in this repository.
- [`PROGRESS.md`](PROGRESS.md): what was built in each phase, decisions, deferred work.
- [`docs/HANDOVER.md`](docs/HANDOVER.md): what works, what is verified how, and what to try first.

## Origin

HuygenSync grew out of an embedded-systems project that synchronised five mixed Bluetooth speakers from one
C program:
<https://github.com/Shriram-10/embedded-project-bluetooth-synchroniser-relay>. That code is kept there as a
reference; none of it is reused here.

## Licence

Not chosen yet. Until a licence file is added, all rights are reserved by the author.
