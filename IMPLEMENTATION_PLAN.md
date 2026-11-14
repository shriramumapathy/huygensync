# HuygenSync implementation plan

One preflight step with the owner present, then fourteen phases that run unattended. Each phase is small
enough to finish and verify on its own. Complete them in order. Finish a phase, pass the gate in `CLAUDE.md`,
update `PROGRESS.md`, commit, and start the next one without waiting.

- Design reference: `docs/ARCHITECTURE.md` (section numbers below refer to it).
- Working rules, code standards and the gate: `CLAUDE.md`.
- The C proof of concept is reference only:
  https://github.com/Shriram-10/embedded-project-bluetooth-synchroniser-relay

## Ground rules for every phase

1. **Interface, fake, test, implementation**, in that order. No implementation lands without a test that
   runs against a fake.
2. **Nothing in a phase may need hardware, root or real time** to pass its tests.
3. **Exit criteria are checks, not intentions.** Each one must be shown by a named test or script.
4. **Earlier phases stay green.** The gate always runs the whole suite.
5. A phase that cannot be completed because of a missing system library is finished to the interface-plus-fake
   level, recorded under "Needs a human", and does not block later phases.

## Phase map

| Phase | Title | Depends on | Can be fully tested here |
| --- | --- | --- | --- |
| 0 | Scaffold and tooling | - | Yes |
| 1 | Core primitives | 0 | Yes |
| 2 | Sync mathematics | 1 | Yes |
| 3 | DSP chain | 1 | Yes |
| 4 | Engine and simulated devices | 1, 2, 3 | Yes |
| 5 | Control and telemetry API | 4 | Yes |
| 6 | Configuration and persistence | 4 | Yes |
| 7 | Latency estimator and calibration | 4, 6 | Yes, with a simulated room |
| 8 | Audio sources | 4 | Yes |
| 9 | Linux backends | 4 | Partly: logic and null devices only |
| 10 | Daemon and CLI | 5, 6, 8, 9 | Yes, with the fake backend |
| 11 | Web UI | 10 | Yes for the server; UI by smoke test |
| 12 | Packaging | 10 | Build only |
| 13 | Windows | 4, 5 | No: written and compile-checked in CI only |

Target repository layout (create directories as phases need them):

```text
huysync/
  include/huysync/<module>/   public interfaces and value types
  core/<module>/              implementations: util, timeline, sync, dsp, calibration, engine, api, config
  backends/                   fake, alsa, pipewire, bluez, bluealsa, wasapi, winrt_bt
  sources/                    file, pipe, network, capture, loopback
  apps/                       huysyncd, huysyncctl, webui, windows
  tests/                      unit, sim, integration, hardware, support
  scripts/  cmake/  packaging/  docs/
```

---

## Preflight: everything that needs the owner, up front

**Goal.** Find every blocker for every later phase now, get one approval, and never need the owner again.
This is the only step where you wait for a person. Do it before any project code exists.

**1. Write `scripts/preflight.sh`.** It only inspects; it installs and changes nothing. It prints one line
per item (`OK`, `MISSING` or `OPTIONAL-MISSING`), then a summary, and exits non-zero if a required item is
missing. It detects the distribution (`apt`, `dnf` or `pacman`) and prints **one** install command covering
everything missing. Check all of these:

| Needed for | Check | Debian/Ubuntu package | Required |
| --- | --- | --- | --- |
| All phases | C++20 compiler (GCC 11+ or Clang 14+) | `build-essential` or `clang` | Yes |
| All phases | CMake 3.22+ | `cmake` | Yes |
| All phases | Ninja | `ninja-build` | Yes |
| All phases | `pkg-config`, `git` | `pkg-config git` | Yes |
| The gate | ASan, UBSan and TSan runtimes: compile and run a one-line program with each | part of GCC; `libasan libubsan libtsan` on Fedora | Yes |
| The gate | `clang-format`, `clang-tidy` | `clang-format clang-tidy` | Recommended |
| Phase 9 | ALSA headers | `libasound2-dev` | Recommended |
| Phase 9 | PipeWire headers | `libpipewire-0.3-dev` | Recommended |
| Phase 9 | sd-bus headers for BlueZ | `libsystemd-dev` | Recommended |
| Phase 8 | FFmpeg libraries | `libavformat-dev libavcodec-dev libavutil-dev libswresample-dev` | Optional |
| Phase 3 | libsamplerate | `libsamplerate0-dev` | Optional |
| Phase 11 | A headless browser for one page-load test | `chromium` or `firefox` | Optional |
| Phase 12 | Package builders | `dpkg-dev rpm` | Optional |

Also check and report: free disk space (at least 5 GB), CPU core count, whether a git remote is configured,
and `git config user.name` / `user.email`.

**2. Trigger every kind of action once.** The aim is that any permission prompt from the tooling appears
now. In a scratch directory under the repository (deleted afterwards):

- configure, build and run a one-file CMake project with a test, through `cmake` and `ctest`;
- fetch one dependency with CMake `FetchContent` (this proves network access for dependencies);
- build and run a tiny program under each sanitizer;
- run a shell script from `scripts/`;
- make a first commit containing the planning documents and `scripts/preflight.sh`;
- if a remote is configured, push that commit.

**3. Send the owner one message.** Keep it short and complete:

- what is present and what is missing, grouped as required, recommended, optional;
- the single install command, in a code block, for them to run in their own terminal;
- what will be reduced if they skip the recommended or optional items (which backend or test);
- anything else that failed in step 2 (push rejected, no git identity, no network);
- a request to pick "always allow" on the permission prompts they just saw;
- the sentence: "Reply 'done' after installing, or 'skip' to continue with what is here."

**4. Wait for the reply.** Then re-run `scripts/preflight.sh`.

**5. Record it.** Write the "Preflight" section of `PROGRESS.md`: what is present, what is still missing,
whether pushing works, and the owner's answer. From here on, ask nothing.

**Exit criteria.**
- `scripts/preflight.sh` reports no required item missing, or the owner answered "skip".
- The first commit exists (and is pushed, if a remote works).
- `PROGRESS.md` has a completed "Preflight" section.

**Rules.** Never run `sudo` yourself. Never install anything outside the repository. If a later phase
discovers a need that preflight missed, do not ask: defer that part, list it under "Needs a human", add
the missing check to `scripts/preflight.sh`, and continue.

---

## Phase 0: Scaffold and tooling

**Goal.** An empty project that builds, tests, lints and reports progress.

**Build.**
- CMake (3.22+) project, C++20, one target per module, `CMakePresets.json` with `debug`, `release`, `asan`
  (ASan + UBSan), `tsan`.
- Test framework through `FetchContent` (Catch2 v3 or doctest). Fall back to a vendored single header if the
  fetch fails. `ctest` labels: `unit`, `sim`, `integration`, `hardware`.
- `.clang-format`, `.clang-tidy`, `.editorconfig`, `.gitignore`.
- `scripts/check_layering.sh`: fails if anything under `core/` or `include/` includes a platform header or
  names a backend. `scripts/check_format.sh`. `scripts/gate.sh` runs the whole gate from `CLAUDE.md`.
- GitHub Actions workflow: Linux GCC and Clang jobs running the gate; a `windows-latest` job placeholder.
- `PROGRESS.md` in the format from `CLAUDE.md`. Copy `README.md` and `docs/` into place if not present.

**Tests.** One trivial test per preset proving the harness and the sanitizers are live (a deliberately leaky
test run under ASan in a self-check script must fail).

**Exit criteria.**
- `scripts/gate.sh` passes on a clean checkout.
- `check_layering.sh` fails when a platform header is added to `core/` (shown by a script self-test).

---

## Phase 1: Core primitives

**Goal.** The lock-free and timing building blocks everything else stands on (architecture section 5).

**Build** (`util`, `timeline`):
- Strong types: `Frames`, `TimelinePos` (signed 64-bit), `SampleRate`, `DeviceId`, `Gain`, `Duration` aliases.
- `Result<T>` and a typed `Error`.
- `Clock` interface; `SystemClock` (monotonic) and `FakeClock` (manually advanced virtual time).
- `TimelineRing`: single writer, many readers, float32 stereo, atomic write position, per-reader positions,
  overrun detected by the reader, never by blocking the writer.
- `SpscQueue<T>`, `Mailbox<T>` (latest-value, wait-free), `SeqLock<T>` snapshot.
- `Waiter`: wake-up primitive with a portable condition-variable implementation behind an interface.
- `AudioFormat` and sample-format conversion (S16, S24, S32, F32; interleaved).

**Tests.**
- Ring: wrap-around correctness, multiple readers at different offsets, overrun reported to the lagging
  reader only, positions beyond 2^32 frames.
- Queues, mailbox, seqlock: two-thread stress tests run under TSan; no torn reads.
- `FakeClock`: time moves only when advanced; waiters wake at the right virtual time.
- Format conversion: round-trip and clipping cases.
- Regression: `finding_10_no_unsynchronised_shared_state`, `finding_14_slow_reader_does_not_drop_audio_for_others`,
  `finding_15_positions_never_underflow`.

**Exit criteria.** All of the above pass under `debug`, `asan` and `tsan`.

---

## Phase 2: Sync mathematics

**Goal.** The timing model and controllers as pure, single-threaded, fully testable code (section 6).

**Build** (`sync`):
- `DelayLockedLoop`: second-order loop mapping frame count to clock time; outputs smoothed position and
  rate ratio.
- `Schedule`: `T(n) = T0 + n / rate + G`; group latency `G` from the largest downstream latency, buffer
  target and headroom; latency modes Low, Balanced, Safe, and explicit milliseconds.
- `OutputTimingModel`: predicted sound time from `{position written, frames queued, timestamp, L_d}`.
- `SyncController`: the three-band policy (hold under 0.5 ms; PI trim of the resample ratio with normal and
  catch-up limits; hard resync above 40 ms or after an underrun).
- `IngestRateController`: source-clock tracking from filtered buffer fill.
- `OffsetStore` logic: absolute latencies in, normalised targets out, one function.

**Tests.**
- DLL: locks to a clean clock; reduces injected wake-up jitter by a large factor; tracks a +/-200 ppm device.
- Controller, closed loop against a simulated device model: converges from 30 ms within the time the
  architecture implies; no overshoot beyond a stated bound; ratio never leaves its clamp; one hard resync
  for a 200 ms step, not a series.
- Schedule: latency modes produce the documented ordering; adding a slower device raises `G` for the group.
- Offset normalisation: fastest device is zero; removing it renormalises; bounds enforced.
- Regression: `finding_03_offset_is_bounded`, `finding_20_controller_matches_estimator_bandwidth`,
  `finding_21_no_per_device_jumps_for_common_error`, `finding_24_single_normalisation_path`.

**Exit criteria.** All pass; no test uses real time.

---

## Phase 3: DSP chain

**Goal.** Per-output processing with click-free parameter changes (section 10).

**Build** (`dsp`):
- `Resampler` interface; a built-in variable-ratio polyphase implementation with no external dependency;
  an optional libsamplerate adapter behind a CMake option.
- `Router` (stereo, left, right, mono), `GainRamp` (20 ms ramp), `BiquadEq` (up to ten bands, crossfaded
  coefficient changes), `SoftLimiter`, `Dither`.
- `OutputChain`: fixed order route, EQ, gain, limiter, resampler, format. Real-time safe; all memory
  allocated at construction.

**Tests.**
- Resampler: sine in, sine out at the right frequency for ratios 0.995 to 1.005 and 48k to 44.1k; output
  frame count over a long run matches the ratio; ratio changes mid-stream are continuous.
- Gain and EQ changes produce no step larger than a stated bound between adjacent samples.
- Limiter never exceeds full scale; unity gain path is bit-transparent where it should be.
- A test allocator proves `OutputChain::process` performs no allocation.
- Regression: `finding_16_offset_change_does_not_click`, `finding_17_gain_is_ramped_and_limited`.

**Exit criteria.** All pass under all presets.

---

## Phase 4: Engine and simulated devices

**Goal.** The whole pipeline running against fake devices, proving sync end to end (sections 5, 6, 8).

**Build** (`engine`, `backends/fake`, interfaces in `include/`):
- Interfaces: `OutputDevice`, `DeviceProvider`, `BluetoothManager`, `AudioSource`.
- `FakeOutput`: configurable native rate, clock error (ppm), downstream latency, wake-up jitter, buffer
  size, scripted underruns, stalls and disconnects. It records what it "played" against true virtual time,
  so tests can measure real skew independently of the engine's own estimate.
- `FakeSource` (test tones, impulses, a source clock with ppm error, bursts and stalls), `FakeProvider`,
  `FakeBluetooth`.
- `OutputWorker` (one thread per device: wait, snapshot, read ring, chain, write), `IngestWorker`,
  `SyncThread`, device state machine (Discovered ... Locked, Degraded, Lost) with reconnect and backoff.
- `Engine`: owns everything; add and remove outputs through messages; clean, joined shutdown.
- A deterministic test mode where workers are stepped by `FakeClock` instead of free-running.

**Tests** (`sim`):
- Eight fake outputs with different rates, latencies and ppm errors converge; measured skew between any
  two stays under 2 ms after convergence.
- A source with a +/-100 ppm clock error is absorbed at ingest; no output performs a hard resync.
- One output disconnects and returns: it recovers within 3 s of virtual time and the others' skew is unaffected.
- One output stalls forever: marked Lost by timeout; its thread does not spin; others continue.
- Hot add and remove while playing, repeated 100 times, under TSan: no leaks, no races.
- Shutdown during playback joins every thread.
- Regression: `finding_07_dead_device_is_marked_lost`, `finding_08_no_slot_reuse`,
  `finding_09_threads_are_joined`, `finding_11_audio_threads_take_no_locks`, `finding_22_measured_position_drives_control`,
  `finding_23_fast_recovery_after_underrun`.

**Exit criteria.** All `sim` tests pass under `debug`, `asan`, `tsan`. This is the most important gate in
the plan: do not proceed with a weakened threshold.

---

## Phase 5: Control and telemetry API

**Goal.** One typed protocol for every frontend (section 12).

**Build** (`api`):
- Message schema (request, response, event, telemetry, job) with a version field; JSON through a real
  library (for example nlohmann/json). Validation with types and ranges; rejection, not silent clamping.
- `CommandExecutor`: single control thread, serialised execution, publishes to the engine through mailboxes.
- `JobManager`: long operations with progress events and cancellation.
- `TelemetryHub`: subscriptions with a rate; snapshots from seqlock data.
- `Transport` interface; `UnixSocketTransport`; an in-process transport for tests.
- Command groups: `engine`, `source`, `device`, `group`, `output`, `calibration`, `telemetry`.

**Tests.**
- Every command: valid case, each invalid case, effect visible in engine state.
- Two clients issuing overlapping long jobs are serialised.
- Telemetry arrives at the requested rate in virtual time and matches engine state.
- Malformed input corpus (truncated, wrong types, huge numbers, hostile strings, deep nesting) never
  crashes and never reaches the engine; run under ASan.
- Socket transport round-trip in a temp directory; permissions are owner-only.
- Regression: `finding_01_no_shell`, `finding_04_json_is_escaped`, `finding_05_parameters_are_range_checked`,
  `finding_12_commands_are_serialised`.

**Exit criteria.** All pass; `grep` proves no `system(` or `popen(` in the tree (script check added to the gate).

---

## Phase 6: Configuration and persistence

**Goal.** Settings, profiles and the device database (section 11).

**Build** (`config`):
- `Store` interface with a filesystem implementation using write-temp-then-rename.
- Config (TOML, versioned schema, defaults, validation), profiles (one file per group), device database
  (JSON: per device, codec and rate: latency mean, variance, source, measured-at, reconnect count).
- XDG paths on Linux behind a `Paths` interface; a Windows implementation written but untested.
- Importer for the proof of concept's `bluealsa_offsets.cache`.
- Wire into the API: load and save profile, get and set config.

**Tests.** Round-trips; schema migration from an older version; corrupt and truncated files are rejected
with a clear error and never overwrite good data; a simulated crash between write and rename leaves the
old file intact; importer handles the legacy format.

**Exit criteria.** All pass. A group saved, engine restarted (in test), and loaded reproduces the same targets.

---

## Phase 7: Latency estimator and calibration

**Goal.** Downstream latency from fused sources, and a robust acoustic measurement (section 7).

**Build** (`sync`, `calibration`):
- `LatencyEstimator`: ranks acoustic measurement, cached measurement, delay report, device database and
  manual trim; keeps a value, variance and source per device.
- FFT (a small permissively licensed library, or a self-contained radix-2 implementation).
- Sweep generator (exponential, 400 Hz to 8 kHz, pilot noise before it), staggered scheduling on the
  master timeline, injection after each output's DSP chain.
- Analyser: PHAT-weighted correlation, analytic-signal envelope, earliest peak within 10 dB of the maximum,
  peak-to-floor confidence, three repeats with median, 2 ms spread rejection.
- `CaptureDevice` interface and `FakeMic`: a simulated room that sums each fake output's emitted signal
  through a configurable impulse response (direct path plus reflections), propagation delay, noise, and
  optional band-limiting.
- Calibration job in the API with progress and a report.

**Tests.**
- Clean room: recovered latency differences within 0.25 ms of the configured truth for eight outputs.
- A reflection 6 dB louder than the direct path: the earliest peak is still chosen.
- Low signal-to-noise, a silent speaker, or a clipped recording: the run is rejected and no stored value changes.
- Programme audio playing during the sweep with ducking: still within tolerance.
- A capture device at 44.1 kHz is handled correctly.
- Estimator: precedence and fallbacks; a failed calibration leaves the previous estimate in place.
- Regression: `finding_25_peak_from_envelope`, `finding_26_earliest_peak_and_confidence_gate`,
  `finding_27_shared_band_and_rate_checked`.

**Exit criteria.** All pass. End-to-end sim: eight fake outputs with unknown latencies, calibrate, then
measured skew under 2 ms.

---

## Phase 8: Audio sources

**Goal.** Real inputs behind `AudioSource` (section 9).

**Build** (`sources`):
- WAV file reader (built in). FFmpeg-based decoder behind a CMake option, off if the libraries are absent.
- Pipe and stdin source with a declared format.
- Network source: framed TCP (format header, length-prefixed blocks), pairing token, localhost by default.
- Source switching with a crossfade; format conversion at ingest.
- `CaptureSource` and loopback interfaces (implementations arrive with the backends in Phase 9).

**Tests.** WAV fixtures in several formats; a pipe fed by a test writer; network source over loopback in
the test process with fragmented and partial packets, a wrong token, an abrupt disconnect and a one-second
pause that must not drop the client; switching sources mid-stream is click-free.
Regression: `finding_02_network_source_requires_token`, `finding_13_partial_reads_keep_frame_alignment`,
`finding_19_declared_sources_actually_work`.

**Exit criteria.** All pass.

---

## Phase 9: Linux backends

**Goal.** Real devices behind the interfaces, with as much as possible verified without hardware (section 8).

**Build** (`backends/`), each behind its own CMake option that turns off when its library is missing:
- `alsa`: `hw:` playback and capture, RAII handles, `snd_pcm_wait` with timeout, one `snd_pcm_status`
  read per wake for the timing snapshot, negotiated parameters read back.
- `pipewire`: one stream per sink, timing from the stream clock, a virtual sink named "HuygenSync" as a
  loopback source, device enumeration and change notifications.
- `bluez`: scan, pair, trust, connect and delay reports over D-Bus (sd-bus). No `bluetoothctl`.
- `bluealsa` (optional, low priority): raw `bluealsa` PCM type, not the `plug` wrapper.
- Keep OS calls in thin adapter classes. Put parsing, state handling and timing conversion in plain
  functions that take data, so they can be unit tested without the OS.

**Tests.**
- Unit tests for every piece of extracted logic (parameter negotiation results, D-Bus property parsing with
  recorded payloads, state transitions, error mapping).
- `integration`: ALSA backend against the `null` PCM plugin if ALSA is present; skipped with a recorded note
  otherwise. No sound is produced.
- `hardware`-labelled tests for real sinks, Bluetooth and PipeWire graphs: written, not run.
- Regression: `finding_18_negotiated_parameters_are_read_back`.

**Exit criteria.** Unit tests pass. Every backend either builds or reports cleanly why it is disabled.
`PROGRESS.md` states exactly which backends were compiled, which were run against a null device, and which
are unverified.

**Do not** scan, pair, connect or play on real devices. Do not touch the running sound server.

---

## Phase 10: Daemon and CLI

**Goal.** Usable programs (section 13).

**Build** (`apps/huysyncd`, `apps/huysyncctl`):
- `huysyncd`: composition root wiring core, config, API and the selected backends; `--backend fake` for
  tests and demos; structured logging from a non-real-time thread; clean signal handling.
- `huysyncctl`: scriptable commands for every API group, JSON and human output, `huysyncctl top` live
  dashboard, `huysyncctl diagnose` bundle.
- Real-time priority requested through rtkit when available, never assumed.

**Tests** (`integration`): start the daemon with the fake backend on a temp socket; drive a full session
through `huysyncctl` (add devices, select a source, play, change gain and offsets, calibrate against the
fake room, save and load a profile, shut down); assert on outputs and exit codes. Daemon survives a
client that disconnects mid-request. `SIGTERM` leads to a clean, joined shutdown.

**Exit criteria.** The scripted session passes under `debug` and `asan`.

---

## Phase 11: Web UI

**Goal.** A browser UI on the same laptop (sections 12, 13).

**Build.**
- Embedded HTTP and WebSocket transport implementing `Transport` (a small permissively licensed
  header-only library is fine). Localhost only. Per-session token. Origin check.
- A static single-page app in `apps/webui/` with no build step required to run (plain HTML, CSS and
  JavaScript modules): device picker, group and profile editing, per-speaker gain, routing, EQ and trim,
  live sync graph from telemetry, guided calibration using the laptop microphone through the daemon.
- Served by `huysyncd` when enabled in config.

**Tests.** HTTP and WebSocket API tests in-process: token required, wrong origin rejected, non-localhost
bind refused, telemetry stream matches engine state. A smoke test fetches the app's static files and
checks they load and reference only local assets. If a headless browser is available, one scripted page
load; otherwise record that the UI was not exercised in a browser.

**Exit criteria.** Server tests pass. `PROGRESS.md` says whether the UI was opened in a real browser.

---

## Phase 12: Packaging

**Goal.** Installable artefacts (section 14).

**Build.** Install rules; CPack for `.deb` and `.rpm`; a systemd user unit; man pages for both programs;
an exported CMake package so `libhuysync` can be embedded; an AUR recipe; a `CHANGELOG.md`.

**Tests.** `cmake --install` into a temp prefix produces the expected tree; the installed CMake package
is consumed by a tiny external test project; packages build (not installed: that needs root).

**Exit criteria.** Artefacts build. Nothing is installed on the system.

---

## Phase 13: Windows (written, not verified)

**Goal.** The Windows side implemented against the same interfaces, clearly marked untested (section 8).

**Build.**
- `backends/wasapi`: shared-mode, event-driven render per endpoint; `IAudioClock` timing snapshots;
  MMDevice enumeration with notifications; loopback capture source.
- `backends/winrt_bt`: scan, pair and connect through WinRT.
- Named-pipe `Transport`; Windows `Paths`; MMCSS thread priority.
- `apps/windows`: a service host for the core, and a WinUI 3 tray app skeleton that speaks the API.
- `docs/windows-virtual-audio-driver.md`: design notes for the virtual endpoint driver. Do not write the driver.
- CI: a `windows-latest` job that configures and compiles these targets.

**Tests.** Any logic that is not a direct OS call lives in core and is tested on Linux. Windows-only unit
tests are written and wired into the Windows CI job.

**Exit criteria.**
- Linux gate still fully green; Linux builds never compile Windows sources.
- Every Windows file carries the `UNTESTED` header.
- `PROGRESS.md` lists all of it under "Written, not verified", with the specific checks a human must run on
  a Windows machine.

---

## After the last phase

1. Run the full gate once more from a clean clone.
2. Bring `README.md` in line with what was actually built: mark each feature as working, simulated only, or
   unverified.
3. Write `docs/HANDOVER.md`: what works, what was verified only against fakes, what needs hardware (the
   five-speaker Bluetooth rig), what needs Windows, and the first three things the owner should try.
4. Set the status line in `PROGRESS.md` to "all phases done" with the date.

## Checks only the owner can do

These were milestone M0 in the architecture. Prepare the tooling for them; do not attempt them.

- Confirm on real speakers that BlueALSA paces Bluetooth streams from the host clock
  (`tests/hardware/owned_outputs_hw_test.cpp` prints the numbers).
- Measure how much each speaker's latency changes across 20 reconnects.
- Find out which speakers send A2DP delay reports.
- Compare timing-only alignment against an acoustic reference.
- Run the `hardware`-labelled tests.

## Redesign after the first hardware run (2026-11-13)

The fourteen phases above delivered a PipeWire output path. On real speakers it could not do the job, and
the owner decided that the daemon owns its outputs instead. `docs/ARCHITECTURE.md` is rewritten to match and
remains the source of truth; where a phase above still says "PipeWire first" for outputs, the architecture
wins. The redesign ran as these steps (state and results in `PROGRESS.md`):

| Step | What | Verified here |
| --- | --- | --- |
| 0 | `CLAUDE.md` and architecture rewritten | documents |
| 1 | Measure on the owner's speakers through BlueALSA and ALSA (milestone M0) | no: owner runs it |
| 2 | `--backend auto\|owned\|fake`; BlueALSA device provider | unit tests against fakes |
| 3 | `DeviceOwnership`: coordinator, journal, fake, sd-bus implementation, `huysyncd --release` | unit and sim tests against a fake desktop; card reservation on a private D-Bus daemon |
| 4 | PipeWire becomes input only | gate |
| 5 | Ownership in the API, `huysyncctl` and web UI; token bugs; Bluetooth commands report their result | unit and integration tests against the simulated daemon |
| 6 | Documents, preflight checks for BlueALSA, package recommendations, polkit rule | gate |
| 7 | Owner verifies on speakers: takeover, sync, `kill -9`, restore | no: owner runs it |

## Part 2: product (approved 2026-11-14)

The engine holds two Bluetooth earphones in lock on the owner's laptop. Part 2 turns it into something
people would choose to use: complete control of the audio, one interactive terminal UI, a designed web UI
that is also the Windows UI, hot-plugging, and the features below. The owner's decisions: no accounts,
cloud or licence checks yet (one `Entitlements` seam only); audio control and the TUI before the web and
Windows UIs; commits per green gate on `feat/pN-<name>`, merged after the owner has tested.

Rules for every milestone, in addition to "Ground rules for every phase":

- Engine first, then API, then the TUI panel that shows it. The web UI (P7) is built once, on a finished API.
- Every UI is a client of the API and holds no engine logic. UI models and renderers are pure and unit-tested;
  only a thin adapter touches the terminal or the browser.
- New DSP stays inside the fixed chain, real-time safe, with parameters as one fixed-size value through the
  mailbox. Anything computed for display (meters, spectrum) leaves the output thread through a lock-free
  snapshot and is processed elsewhere.
- Each milestone ends with a hardware checklist for the owner in `PROGRESS.md`. Until they have run it, the
  milestone is reported as "tested against fakes".

| Milestone | Builds | Exit criteria (all against fakes unless stated) |
| --- | --- | --- |
| P0 Groundwork | `CLAUDE.md`, architecture sections 10, 12, 13, 16 and this part | Documents agree with each other; gate green |
| P1 State and events | `state.get` (the whole controllable state), a change event for every mutation, API schema as data with `huysyncctl api-schema`, `Entitlements` interface and fake | A client that applies events to a `state.get` snapshot always equals a fresh `state.get` (sim test over a scripted session); every registered method is in the schema and rejects what the schema rejects |
| P2 Mixer and meters | 2x2 matrix per output with balance and polarity (old route names kept as presets), solo, peak/RMS meters and spectrum in telemetry; `huysyncctl ui` with Dashboard, Mixer and Tune tabs | Matrix output equals the expected sums sample for sample; a matrix change ramps without a step larger than the gain ramp allows; meters read a known sine within 0.1 dB; the `ui` driven in a pseudo-terminal changes the fake daemon's state |
| P3 Frequency | Linkwitz-Riley crossover per output, group EQ, presets, A/B, copy; roles and layouts; EQ tab with the response curve | Low-pass plus high-pass of one crossover sum to flat magnitude within 0.1 dB; the drawn curve equals the measured response of the chain within 0.5 dB at 31 points; a layout sets the documented matrix and crossover for each role |
| P4 Hot-plug | Provider change notifications, auto-join of known outputs with saved settings, fade-in, drop-out and rejoin, battery and health; Devices tab | Sim: an output joins, drops and rejoins while the others stay inside the skew target and never underrun; a known speaker that appears is playing within 3 s of virtual time; an unknown one is only announced |
| P5 Scenes and dynamics | Scenes with crossfade, schedule, sleep timer; night-mode compressor; source loudness normalisation | A scene switch reaches the stored state exactly and never exceeds the limiter ceiling on the way; compressor static curve within 0.5 dB of its definition; loudness of two test tracks ends within 1 LU |
| P6 Room correction | Frequency response and level from the calibration sweep; proposed EQ and gains; before/after | Simulated room with a known response: the corrected response is within 2 dB of flat from 100 Hz to 10 kHz, and levels at the microphone within 1 dB; boosts are capped |
| P7 Web UI | React + TypeScript + Vite, Astryx if its licence and offline use allow (else Radix + Tailwind); every tab of the TUI plus a first-run wizard; client generated from the schema | `npm run check` (types, lint, unit tests) clean; headless browser run against the fake daemon exercises every tab; bundle served by the daemon with no network access |
| P8 Windows shell, packaging, doctor | WebView2 shell with tray icon replacing the WinUI stub; packages updated; `huysyncctl doctor` | Linux packages build and pass `check_packaging.sh`; `doctor` names each seeded fault of a fake desktop; Windows code compiles in CI only if a push is allowed, otherwise written and not verified |
| P9 Source mixer, lip-sync | Several sources with gains and ducking; latency reported on the "HuygenSync" sink | Mixed output equals the weighted sum; ducking attack and release as specified; sink latency property equals the group latency |
| P10 Phone remote | The web UI reachable on the local network, off by default, token and QR code | **Only after the owner approves binding beyond localhost.** |
| P11 Zones | Several groups, each with its own source | Two zones hold their skew targets independently in simulation |

Not in part 2: the Windows virtual audio driver, earphone microphones over HFP, accounts, cloud, payments.
