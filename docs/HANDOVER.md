# HuygenSync: hand-over

Nov 12, 2026. Written at the end of the unattended build of all fourteen phases in `IMPLEMENTATION_PLAN.md`.
`PROGRESS.md` has the per-phase detail, every decision taken and why, and what was deferred.

## The short version

The whole design in `docs/ARCHITECTURE.md` is implemented in C++20: the core library, the Linux backends,
the daemon, the CLI, the web UI, packaging, and the Windows side. All of it builds warning-free on GCC and
Clang. The gate passes: debug, ASan+UBSan, TSan, release and Clang builds, about 190 tests, plus the
layering, forbidden-call, format and packaging checks. CI on GitHub is green: the same gate on Ubuntu
24.04 with GCC and with Clang (format check included, with clang-format 21), and an MSVC build of every
Windows target with warnings as errors, running the unit and simulation tests on Windows.

**None of it has played through a real speaker yet.** Everything below says how each part was verified.

## What works, and how it was verified

| Part | Verified by |
| --- | --- |
| Sync engine | Simulation on virtual time with fake devices that have real clock error (+/-200 ppm), different native rates (44.1/48/96 kHz), 40-250 ms latency, wake-up jitter and coarse pointers. Eight such outputs converge and stay within 0.48 ms of each other. A +/-100 ppm source is absorbed at ingest with no output resync. Disconnect, return, stall and underrun recovery are all tested. True skew is measured from what each fake "played", not from the engine's own estimate. |
| Calibration | A simulated room: distances, reflections louder than the direct path, noise, low-passed or 44.1 kHz microphone, clipping, programme audio. Eight speakers' latency differences come out within 0.25 ms. Uncalibrated skew above 50 ms drops below 2 ms after calibrating. |
| Real-time rules | A test proves one output-loop and ingest iteration takes no mutex and allocates nothing. TSan is clean on every multi-threaded test, including the real daemon process. |
| Daemon + CLI | Integration tests run the real `huysyncd --backend fake` process on a temp socket and drive it with `huysyncctl`. The session covers adding devices, selecting a source, setting gain and trim, calibrating against the simulated room, saving and loading a profile, and shutting down. A client disconnecting mid-request and SIGTERM are covered too. |
| Web UI | The HTTP/WebSocket server is tested: token, Origin, Host, localhost-only bind, static files, RPC, and telemetry matching the engine. The page renders in headless Firefox. A live session in a real browser was **not** observed. |
| Persistence | Atomic writes (including a simulated crash between write and rename), corrupt and truncated files rejected without overwriting, schema migration, and save -> restart -> load reproducing the same targets. |
| Sources | WAV in six layouts, pipe/stdin fed by a writer, and the network source over loopback TCP (fragmentation, pauses, reconnect, wrong token). FFmpeg decode. Click-free source switching. |
| ALSA | Run against the ALSA `null` device only (no sound). Real cards: unverified. |
| PipeWire, BlueZ, BlueALSA | Compiled; parsing and classification logic unit-tested with recorded data. **Never run.** |
| Packaging | `.deb` and `.rpm` built and inspected; installed CMake package consumed by an external project. Nothing was installed on the system. The Arch PKGBUILD was never built. |
| Windows | Compiles with MSVC (`/W4 /WX`) in the GitHub `windows-latest` job, where the 153 unit and simulation tests pass. The WinUI 3 window is not built by CMake. **Never run against Windows audio or Bluetooth.** |

## Needs the five-speaker Bluetooth rig (milestone M0 and beyond)

1. Confirm that PipeWire (and BlueALSA, if used) paces Bluetooth streams from the host clock: the
   architecture's section 3 assumption.
2. Measure how much each speaker's latency changes across 20 reconnects (sets how often to re-verify).
3. Find out which speakers send A2DP delay reports (`huysyncctl devices` shows `delay_report_ms` when BlueZ
   reports one).
4. Compare timing-only alignment with an acoustic reference. A multichannel interface recording all
   speakers on one clock is the honest judge; the simulations cannot replace it.
5. Run the hardware tests by hand: `ctest --preset debug -L hardware`. They enumerate ALSA cards, BlueZ
   and PipeWire, and play silence only.
6. The 24-hour soak with scripted disconnects (architecture section 15).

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

## The first three things to try

1. **The simulated group, end to end (5 minutes, no hardware):**
   ```sh
   cmake --preset release && cmake --build --preset release
   env -u LD_LIBRARY_PATH build/release/apps/huysyncd/huysyncd --backend fake --http &
   C="env -u LD_LIBRARY_PATH build/release/apps/huysyncctl/huysyncctl"
   $C group add fake-0; $C group add fake-1; $C group add fake-2
   $C source select tone; $C calibrate --wait; $C top
   ```
   Then open the web UI address printed in the daemon's log.
2. **One real wired output with ALSA:** `huysyncd --backend alsa`, then `huysyncctl devices`, add the
   built-in speakers and the headphone jack, play a WAV with `source select file path=...`, and watch `top`
   (errors should sit under 1 ms; the two outputs have independent clocks, so this exercises drift
   correction for real).
3. **Two Bluetooth speakers through PipeWire:** pair them in your desktop settings (or with
   `huysyncctl scan on` / `pair`), run `huysyncd` (it picks PipeWire), add both, then run
   `huysyncctl calibrate --wait` with the laptop at the listening position. Compare by ear before and after,
   and note the measured latencies: they are the first real data for item 3 of the M0 list.
