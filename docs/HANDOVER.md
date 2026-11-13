# HuygenSync: hand-over

Nov 14, 2026. Written after the redesign that followed the first run on real speakers. `PROGRESS.md` has the
detail, every decision taken and why, and what was deferred.

## The short version

The fourteen phases of `IMPLEMENTATION_PLAN.md` were built and tested against simulated devices. The first
run on real Bluetooth speakers, through PipeWire, killed the daemon, and showed that PipeWire decides when
audio is consumed and the daemon can only watch. The output side was redesigned (owner's decision,
2026-11-13): **while the daemon runs it owns every output**. Bluetooth speakers are played through BlueALSA,
wired outputs through ALSA `hw:` devices, and PipeWire is only an input (the "HuygenSync" sink that other
programs play into). At start the daemon takes the outputs from the desktop; when it stops, however it
stops, it gives them back.

All of that is written, builds warning-free on GCC and Clang, and passes the gate (debug, ASan+UBSan, TSan,
release and Clang builds, about 215 tests, plus the layering, forbidden-call, format and packaging checks).

**None of the redesign has run on a real desktop or a real speaker.** The takeover was tested against a
simulated desktop and, for the sound-card reservation, a private D-Bus daemon in a temporary directory. The
steps under "The first things to try" are the first real run, and they are yours.

## What works, and how it was verified

| Part | Verified by |
| --- | --- |
| Sync engine | Simulation on virtual time with fake devices that have real clock error (+/-200 ppm), different native rates (44.1/48/96 kHz), 40-250 ms latency, wake-up jitter and coarse pointers. Eight such outputs converge and stay within 0.48 ms of each other. A +/-100 ppm source is absorbed at ingest with no output resync. Disconnect, return, stall and underrun recovery are all tested. True skew is measured from what each fake "played", not from the engine's own estimate. |
| Calibration | A simulated room: distances, reflections louder than the direct path, noise, low-passed or 44.1 kHz microphone, clipping, programme audio. Eight speakers' latency differences come out within 0.25 ms. Uncalibrated skew above 50 ms drops below 2 ms after calibrating. |
| Real-time rules | A test proves one output-loop and ingest iteration takes no mutex and allocates nothing. TSan is clean on every multi-threaded test, including the real daemon process. |
| Daemon + CLI | Integration tests run the real `huysyncd --backend fake` process on a temp socket and drive it with `huysyncctl`. The session covers adding devices, selecting a source, setting gain and trim, calibrating against the simulated room, saving and loading a profile, and shutting down. A client disconnecting mid-request and SIGTERM are covered too. |
| Web UI | The HTTP/WebSocket server is tested: token, Origin, Host, localhost-only bind, static files, RPC, and telemetry matching the engine. The page renders in headless Firefox. A live session in a real browser was **not** observed, and that includes the ownership banner and the token handling added in the redesign (the script passes a syntax check only). |
| Persistence | Atomic writes (including a simulated crash between write and rename), corrupt and truncated files rejected without overwriting, schema migration, and save -> restart -> load reproducing the same targets. |
| Sources | WAV in six layouts, pipe/stdin fed by a writer, and the network source over loopback TCP (fragmentation, pauses, reconnect, wrong token). FFmpeg decode. Click-free source switching. |
| Ownership (takeover and release) | The coordinator and its journal run against a simulated desktop: order of actions, undo newest-first, refusal when a configuration file of the same name is not ours, a failure at every action, and a kill before and after every action followed by a restart that restores everything. The sd-bus card reservation runs against a private `dbus-daemon`: taken from a holder that agrees, refused by one that does not, given back, and freed when the process dies. `huysyncd --release` with nothing recorded changes nothing. **Never run against a real WirePlumber, systemd, polkit or BlueALSA.** |
| `huysyncctl ownership / takeover / release`, Bluetooth commands reporting their result | The real `huysyncd --backend fake` process driven by `huysyncctl` in the integration test. |
| ALSA | Run against the ALSA `null` device only (no sound). Real cards: unverified. |
| BlueALSA outputs, BlueZ, PipeWire input | Compiled; parsing, naming and classification logic unit-tested with recorded data. **Never run.** |
| Packaging | `.deb` and `.rpm` built and inspected; installed CMake package consumed by an external project. Nothing was installed on the system. The Arch PKGBUILD was never built. |
| Windows | Compiles with MSVC (`/W4 /WX`) in the GitHub `windows-latest` job, where the 153 unit and simulation tests pass. The WinUI 3 window is not built by CMake. **Never run against Windows audio or Bluetooth.** |

## Needs your speakers (milestone M0 and beyond)

1. Confirm that BlueALSA paces a Bluetooth stream from the host clock (architecture section 3), and see what
   delay it reports. `tests/hardware/owned_outputs_hw_test.cpp` prints rate, queue and underruns per output.
2. Confirm that WirePlumber gives a sound card up when asked through `ReserveDevice1`, that restarting
   WirePlumber is enough to drop its Bluetooth monitor, and that the speakers come back to the desktop after
   release without touching them.
3. Confirm that the polkit rule lets the daemon start and stop BlueALSA, and which unit name this
   distribution uses (`bluealsa.service` here; the code also tries `bluez-alsa.service`).
4. Measure how much each speaker's latency changes across 20 reconnects (sets how often to re-verify).
5. Find out which speakers send A2DP delay reports (`huysyncctl devices` shows `delay_report_ms`).
6. Compare timing-only alignment with an acoustic reference. A multichannel interface recording all
   speakers on one clock is the honest judge; the simulations cannot replace it.
7. Check that the calibration microphone still opens after the takeover (`--capture-device` names it).
8. The systemd user unit: `ExecStopPost=huysyncd --release` and its `ReadWritePaths` were never run.
9. The 24-hour soak with scripted disconnects (architecture section 15).

## Needs a Windows machine

The checklist is in `PROGRESS.md` under "Written, not verified". The CI job now compiles everything; what
remains is runtime: does `huysync-service --console` answer `huysyncctl status`; do WASAPI endpoints list,
play in sync and calibrate; does pairing work; does the tray app connect. The virtual audio driver exists
only as design notes (`docs/windows-virtual-audio-driver.md`).

## Decisions for you

- **Licence.** Still open (architecture "Decisions needed"); the packages say "TBD".
- **Which distributions to support first.**
- **mlockall.** Deliberately not called (see `PROGRESS.md`); revisit for appliance installs.

## Things on this machine worth knowing

Your shell exports `LD_LIBRARY_PATH` pointing at a Nix-built alsa-lib that was built against a
different glibc. Any ALSA-linked program, including `huysyncd`, crashes with
`undefined symbol: __pointer_chk_guard` while it is set. The tests clear it automatically. For your own
runs, use `env -u LD_LIBRARY_PATH huysyncd ...` or fix the profile.

## The first things to try

Once, with root (the first three lines look done on this machine as of 2026-11-14: `bluealsa` is installed
and its service is disabled; you are in the `audio` group in `/etc/group` but the running session does not
have it yet, so log out and in; I cannot see whether the polkit rule is installed):

```sh
sudo apt-get install -y bluez-alsa-utils libasound2-plugin-bluez
sudo systemctl disable --now bluealsa.service
sudo usermod -aG audio "$USER"          # then log out and in
sudo install -m 0644 packaging/polkit/50-huysync-bluealsa.rules /etc/polkit-1/rules.d/
./scripts/preflight.sh                  # the last lines say what it can see of the above
```

1. **The simulated group, end to end (5 minutes, no hardware, changes nothing on the desktop):**
   ```sh
   cmake --preset release && cmake --build --preset release
   env -u LD_LIBRARY_PATH build/release/apps/huysyncd/huysyncd --backend fake --http &
   C="env -u LD_LIBRARY_PATH build/release/apps/huysyncctl/huysyncctl"
   $C ownership; $C group add fake-0; $C group add fake-1; $C group add fake-2
   $C source select tone; $C calibrate --wait; $C top
   $C release; $C takeover; $C shutdown
   ```
   Open the web UI address printed in the daemon's log before shutting down; the banner at the top is new.
2. **The takeover, with nothing playing (plan step 1).** Connect both speakers in the desktop's settings
   first and play something through them, so you know the starting state. Then:
   ```sh
   env -u LD_LIBRARY_PATH build/release/apps/huysyncd/huysyncd --http --log-level debug &
   $C ownership        # expect: held by HuygenSync, the cards and both speakers listed, no problems
   $C devices          # expect: alsa:... outputs and bluealsa:41:42:5E:28:AF:E0, bluealsa:F8:BA:98:15:B9:C5
   ```
   Every "problem" line says what failed and what to do. Keep the daemon's log: it is the first real data.
3. **Measure the outputs (milestone M0).** With the daemon still holding the outputs and its group empty:
   ```sh
   HUYSYNC_HW_OUTPUTS="bluealsa:41:42:5E:28:AF:E0,bluealsa:F8:BA:98:15:B9:C5,<one alsa id from devices>" \
   HUYSYNC_HW_SECONDS=60 env -u LD_LIBRARY_PATH build/release/tests/hardware/hardware_owned_outputs
   ```
   It plays a quiet 440 Hz tone on each and prints, once a second, the device's rate against the host clock
   in ppm, the queue in ms and the underrun count. A steady rate within a few hundred ppm and a stable queue
   mean the design's assumption holds. Paste the output into `PROGRESS.md`.
4. **Sync.** `$C group add` each output, `$C source select tone` (or `loopback` and play music into the
   "HuygenSync" sink), `$C calibrate --wait` with the laptop at the listening position, `$C top`.
5. **Give back.** `$C shutdown`, then play something from a normal program to the same Bluetooth speaker:
   it should work with no manual step. Start the daemon again, `kill -9` it, and check that
   `env -u LD_LIBRARY_PATH build/release/apps/huysyncd/huysyncd --release` restores the desktop the same way.

If the desktop's sound does not come back, this undoes the takeover by hand (it is all the daemon changes):

```sh
rm -f ~/.config/wireplumber/wireplumber.conf.d/90-huysync-takeover.conf
sudo systemctl stop bluealsa.service
systemctl --user restart wireplumber.service
```

and reconnect the speakers in the desktop's settings. The record of what a killed daemon still holds is
`takeover.journal` in `~/.local/state/huysync/`; tell me what it contains if release did not work.
