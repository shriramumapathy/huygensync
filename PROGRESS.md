# Progress

**Status:** Part 3: P15-P27 done and the P28 Auracast spike written (tested against fakes, never on hardware or a phone); P28's broadcast and track B (Android) wait for the owner (see "Needs a human"). Part 2 P0-P14 done. Every milestone waits for the owner's hardware test before it is merged. Engine seen on the owner's hardware 2026-11-14: takeover,
two Bluetooth earphones playing locked 0.5 ms apart on the host side, `huysyncctl tune` setting the lag by
ear. Not yet seen on real hardware: a successful acoustic calibration, release after a kill, the mixer
restore, the instance lock, the M0 measurement log.
**Model:** claude-fable-5-2 for the redesign and part 2 up to the middle of P4; switched to claude-opus-5-5 in P4 (2026-11-15, the owner switched it). The fourteen phases were built on claude-opus-5-5.
**Last gate:** 2026-11-27 (feat/u21-windows: U20 TUI, U21, W2-W6), debug asan tsan release clang + layering + forbidden + format + parity + packaging + web UI check, PASS 586/586 each (clang re-run after a one-line fix; hardware tests not in the gate; Windows code not compiled here)

## Preflight
Completed: 2026-11-12 01:28   Owner's answer: installed
Present: GCC 15.2, Clang 21.1, CMake 4.2, Ninja, pkg-config, git, ASan/UBSan/TSan runtimes, clang-format,
clang-tidy, ALSA, PipeWire and sd-bus headers, FFmpeg libraries, libsamplerate, Firefox (snap), dpkg-dev, rpm.
Missing: nothing.   Push to remote: origin = https://github.com/shriramumapathy/huygensync.git added 2026-11-12; push works (gh credentials with workflow scope); main pushed 2026-11-12.
Network: CMake FetchContent works (Catch2 v3.7.1 fetched during preflight).
Re-run 2026-11-14 (redesign; read-only checks added for BlueALSA): `bluealsa` daemon and the ALSA plugin are
installed, `bluealsa.service` is disabled and inactive, `/etc/group` lists the owner in `audio` but the
running session does not have the group yet (log out and in), and `/etc/polkit-1/rules.d` is not readable
without root, so whether the polkit rule is installed is unknown. Nothing required or optional is missing.

## Current phase
Part 2: product. Plan approved by the owner 2026-11-14 (`IMPLEMENTATION_PLAN.md`, "Part 2"). Branches
`feat/pN-<name>`, each started from the one before; nothing pushed. Milestones waiting for the owner's test
before they are merged into `impl/phase-work`: P0, P1, P2, P3, P4, P5, P6, P7, P8, P9, P10, P11, P12, P13, P14.
- [x] P0 Groundwork: `CLAUDE.md`, plan part 2, architecture sections 10, 12, 13, 16 (`feat/p0-groundwork`)
- [x] P1 State and events (`feat/p1-state-events`, `bb60e42`); tested against fakes
- [x] P2 Mixer and meters; `huysyncctl ui` (`feat/p2-mixer-meters`); tested against fakes
- [x] P3 Frequency: crossover, group EQ, presets, A/B, copy, roles and layouts, EQ screen
      (`feat/p3-frequency`); tested against fakes
- [x] P4 Hot-plug: auto-join, rejoin, fade-in, health, battery, Devices screen (`feat/p4-hotplug`);
      tested against fakes
- [x] P5 Scenes and dynamics: scenes with crossfade and schedule, sleep timer, night-mode compressor,
      loudness normalisation (`feat/p5-scenes-dynamics`); tested against fakes
- [x] P6 Room correction: response and level from a wide sweep, proposed EQ and gains, apply and undo
      (`feat/p6-room-correction`); tested against a simulated room
- [x] P7 Web UI: React, TypeScript, Vite, Astryx; every area of the TUI plus a wizard (`feat/p7-web-ui`);
      checked in headless Chrome against the simulated daemon
- [x] P8 Windows shell, packaging, doctor (`feat/p8-windows-packaging-doctor`); the Windows app is written,
      not verified
- [x] P9 Source mixer, lip-sync (`feat/p9-mixer-lipsync`). Owner's direction (2026-11-18): general platform-level support first
      (the HuygenSync sink reports the group latency so players delay their picture by themselves), and
      mpv and VLC integration as add-ons (they read the daemon's lipsync.json in $XDG_RUNTIME_DIR/huysync
      and set the player's audio delay; no subprocess, no network). Show the figure in the UIs too.
- [ ] P10 Phone remote (blocked: needs the owner's approval to bind beyond localhost)
- [x] P11 Zones (`feat/p11-zones`, started from P9); tested in simulation
- [x] P12 Parity: every feature in every interface (`feat/p12-parity`, started from P11; owner's request
      2026-11-18)
- [x] P13 Glaze: the redesign the owner chose on the design canvas (`feat/p13-glaze`, from P12; 2026-11-19)
- [x] P10 Phone remote (`feat/p10-remote`, from P13; approved by the owner 2026-11-19)
- [x] P14 Bluetooth codec choice from every interface (`feat/p14-codec`, from P10; owner's request
      2026-11-21); tested against fakes and recorded BlueALSA replies, never on a speaker

Part 3: from great to amazing (plan approved 2026-11-21, `IMPLEMENTATION_PLAN.md` "Part 3").
- [x] P15 Automatic codec choice and per-codec latency memory (`feat/p15-codec-auto`, from P14); tested
      against fakes. SBC-XQ deferred (below)
- [x] P16 Battery-aware groups (`feat/p16-battery`, from P15); tested against fakes
- [x] P17 Hearing and dialogue (`feat/p17-hearing`, from P16); tested against fakes
- [x] P18 Shortcuts and quick controls (`feat/p18-shortcuts`, from P17); MPRIS and the tray compiled, never
      run here (they would register on the owner's live desktop session)
- [x] P19 HTTPS on the LAN (`feat/p19-https`, from P18); tested on 127.0.0.1, never with a phone
- [x] P20 Guest scopes and silent disco (`feat/p20-guests`, from P19); tested on 127.0.0.1, never with phones
- [x] P21 Guests' phones as speakers (`feat/p21-guest-speakers`, from P20); tested against a simulated
      browser and in headless Chrome, never on a phone
- [x] P22 Measure from where you sit (`feat/p22-measure-from-seat`, from P21); tested against a simulated
      room and phone, never with a phone's microphone
- [x] P23 Self-healing sync (`feat/p23-self-healing`, from P22); tested against a simulated room with
      noise for music, never with speakers
- [x] P24 Lip-sync check with the phone (`feat/p24-lipsync-check`, from P23); tested against synthetic
      films, never with a phone and a screen
- [x] P25 AirPlay and Spotify Connect receivers (`feat/p25-receivers`, from P24); the MPRIS reader is
      written, not run against real receivers
- [x] P26 Surround from stereo (`feat/p26-surround`, from P25); tested against fakes, never heard on
      speakers
- [x] P27 Home Assistant over MQTT (`feat/p27-mqtt`, from P26); tested against a broker made up in the
      test on 127.0.0.1, never with Mosquitto or Home Assistant
- [~] P28 Auracast broadcast (`feat/p28-auracast-spike`, from P27): the spike is written; the broadcast
      itself waits for the owner to run it (as planned)
- [ ] Track B: Android app A0 to A3 (after P24)

Earlier, kept for the open items:
Redesign: daemon-owned outputs. Plan approved by the owner 2026-11-13. Work is on branch `impl/phase-work`.
Commits are local; nothing has been pushed since the owner said not to push without being asked.
- [x] Step 0: `CLAUDE.md` and `docs/ARCHITECTURE.md` rewritten (backends table, Ownership section, M2/M4)
- [ ] Step 1: measure on real speakers through BlueALSA + ALSA (milestone M0). **Owner runs it**: the
      measurement program is written (`tests/hardware/owned_outputs_hw_test.cpp`), never run.
- [x] Step 2: `--backend auto|owned|fake`; BlueALSA `DeviceProvider`
- [x] Step 3: `DeviceOwnership` interface, fake, journal, sd-bus implementation, `huysyncd --release`
- [x] Step 4: PipeWire is input only; output device and provider deleted
- [x] Step 5: ownership in the API, `huysyncctl` and web UI; token bugs; Bluetooth commands report results
- [x] Step 6: docs, preflight checks for BlueALSA, package recommendations, polkit rule file
- [ ] Step 7: **owner** verifies on speakers: takeover, sync, `kill -9`, restore
- [x] Owner's requests of 2026-11-14: mixer of a held card set and restored; automatic calibration when an
      output joins; group kind `speakers | earphones`; sync level per group in status, `top` and the web UI.
      All tested against fakes only.

## Done
### Phase 0: Scaffold and tooling
Built: CMake project with `huysync_module`/`huysync_test` helpers, presets debug/release/asan/tsan (Ninja),
Catch2 v3.7.1 via FetchContent with per-test-case ctest entries and labels, .clang-format/.clang-tidy/
.editorconfig/.gitignore, scripts gate.sh, check_layering.sh (with --self-test), check_forbidden.sh,
check_format.sh, check_sanitizers.sh (leaking/racing programs must fail under asan/tsan), CI workflow.
Tests: 1 unit, sanitizer self-check programs.   Commit: see git log "phase 0"

### Phase 1: Core primitives
Built: strong types (Frames, TimelinePos, SampleRate, DeviceId, Gain, Duration/TimePoint on a HostClock
with no now()), Result<T>/Status with typed ErrorCode, Clock + Waiter interfaces, SystemClock, FakeClock
(virtual time; waiters wake when advanced past their deadline), SpscQueue, Mailbox (triple buffer),
SeqLock, TimelineRing + TimelineReader, AudioFormat and S16/S24/S24in32/S32/F32 conversion.
Tests: 27 unit (incl. finding_10, finding_14, finding_15; two-thread stress tests run under TSan).
Commit: see git log "phase 1"

### Phase 2: Sync mathematics
Built: DelayLockedLoop (variable frames per update, 0.5 Hz lock for 2 s then 0.1 Hz), Schedule
(T(n)=T0+n/48k+G), latency modes and group_latency (custom value validated, not clamped), OutputTiming +
sync_error, SyncController (hold/PI trim/catch-up/hard resync), IngestRateController (filtered fill, PI,
slew-limited), OffsetStore (absolute values, one normalisation function).
Tests: 22 unit incl. closed-loop sim (converges from 30 ms in < 9 s; overshoot < 1 ms; steady < 0.5 ms;
one resync for a 200 ms step), finding_03, finding_20, finding_21, finding_24.   Commit: git log "phase 2"

### Phase 3: DSP chain
Built: Resampler interface with exact fractional position(); built-in cubic (fast), Kaiser sinc 32 taps
beta 8 (balanced) and 64 taps beta 10 (best); Router (crossfaded), GainRamp (20 ms), SoftLimiter (tanh knee,
bit-exact below 0.89), TPDF Dither, BiquadEq (10 RBJ bands, 20 ms crossfade, validated settings),
OutputChain (pull model through InputFetcher); optional libsamplerate adapter in backends/samplerate.
Tests: 15 unit (SNR at 1 kHz for 0.995..1.005 and 48k->44.1k: fast > 90 dB, balanced > 80 dB (measured
81-92), best > 100 dB; long-run frame count; ratio-change continuity; no allocation in render;
finding_16, finding_17) + 1 libsamplerate test.   Commit: git log "phase 3"

### Phase 4: Engine and simulated devices
Built: interfaces OutputDevice/DeviceProvider/BluetoothManager/AudioSource/Subscription (huysync_device);
engine (huysync_engine): OutputChannel (seqlock timing, mailboxes, atomic state), TimelineFetcher
(crossfaded seeks), OutputWorker (wait/timing/DLL/params/seek/render/write/publish; parks in Lost),
IngestWorker (frame reassembly, conversion, resampling, pulled pacing, live rate control, source hand-over
and retirement queues), SyncWorker (error, controller, Priming/Locked/Degraded), Engine (composition,
supervisor with exponential backoff reconnect, deterministic step mode, threaded mode with jthreads).
Fakes (huysync_backend_fake): FakeOutput (true-rate consumption, ppm, latency, wake/timestamp jitter,
pointer granularity, stall/disconnect/reconnect/underrun scripts, sound log, probe), FakeSource (sine/ramp/
impulses/silence, pulled/live, ppm, bursts, stalls, odd-sized reads, EOS), FakeProvider, FakeBluetooth.
Measured in sim (all against fakes, virtual time): 8 mixed outputs (44.1/48/96 kHz, +/-200 ppm, 40-250 ms
latency, 2 ms wake jitter) worst skew 0.48 ms over 30 s; +/-100 ppm live source absorbed at ingest (mean trim
103/-95 ppm), no output resyncs; disconnect+return recovers < 3 s with others < 2 ms; stalled output parks.
Tests: 24 sim/unit incl. finding_07, 08, 09, 11, 22, 23; 100x hot add/remove under TSan.
Commit: git log "phase 4"

### Phase 5: Control and telemetry API
Built (huysync_api): JSON-RPC-style protocol with version field (nlohmann/json; size and nesting limits;
replace-on-invalid-UTF-8 dump), ParamReader (types, ranges, unknown-field rejection), CommandExecutor
(single control thread or deterministic run_pending, periodic tick), JobManager (FIFO single worker,
progress, cancel), TelemetryHub (per-client rate <= 20 Hz), InProcessTransport, ApiServer with command
groups engine/source/device/group/output/calibration/telemetry/job; Services injection points
(providers, Bluetooth, SourceFactory, ProfileStore, LatencyDatabase, CalibrationService, shutdown).
huysync_backend_posix: UnixSocketTransport (0600 socket, SO_PEERCRED uid check, newline framing, slow
clients dropped) and UnixSocketClient.
Tests: 20 unit + 1 integration (Unix socket in a temp dir) incl. finding_01, 04, 05, 12; malformed corpus.
Commit: git log "phase 5"

### Phase 6: Configuration and persistence
Built (huysync_config): FileSystem interface + std implementation; FileStore (validated keys, temp file +
rename, sweep of crash leftovers, quarantine of corrupt files); Config (TOML schema 2, strict keys, range
validation, migration from schema 1); FileConfigService (config.get/config.set, atomic, no overwrite of a
corrupt file); TomlProfileStore (one TOML per profile, collision-free file names); DeviceDatabase (JSON,
absolute latency per device/codec/rate, source ranking, reconnect counts); XDG and Windows Paths (env
injected; Windows untested); importer for bluealsa_offsets.cache. util::WallClock for stored timestamps.
huysync_backend_posix: PosixFileSystem (fsync file + directory, 0600 files, 0700 dirs).
Tests: 15 unit + 1 integration, incl. crash between write and rename, corrupt/truncated rejection,
migration, and save -> restart -> load reproducing the same targets.   Commit: git log "phase 6"

### Phase 7: Latency estimator and calibration
Built: huysync_calibration (radix-2 FFT, exponential sweep 400 Hz-8 kHz with pilot noise, analyser:
reference-whitened GCC inside the band, analytic envelope, earliest peak within 10 dB, peak-to-floor gate,
sweep-match gate, clip detection, 3 repeats / median / 2 ms spread); sync::LatencyEstimator (acoustic >
cached > delay report > database, value/stddev/confidence); CaptureDevice interface; engine probe injection
after the DSP chain (timeline-addressed, kept alive until played) and engine::CalibrationRun (duck, staggered
probes per repeat, continuous recording, analysis against the schedule); api::AcousticCalibrator (job,
cancellable, injectable idle) and the API apply step (estimator, offsets, device database) with latency
source/confidence in device status; FakeMic room simulator (distance, reflections, noise, low-pass, clipping,
any rate).
Measured in sim (fakes only): 8 speakers, differences recovered within 0.25 ms; skew at the listening
position > 50 ms before, < 2 ms after calibrating; 44.1 kHz mic; ducked programme; louder reflection.
Tests: 8 unit + 6 sim + 2 API incl. finding_25, finding_26, finding_27.   Commit: git log "phase 7"

### Phase 8: Audio sources
Built (huysync_sources): WAV parser and source (PCM 16/24/32, float, EXTENSIBLE, odd chunks, streamed
size), tone/silence, pipe/stdin with declared format and clock, framed TCP network source (localhost by
default, pairing token, declared format, byte-exact reassembly, pauses never disconnect, one sender at a
time) and NetworkSender, CaptureSource adapter, LoopbackProvider interface, DefaultSourceFactory
(tone, silence, file, pipe, network, capture, loopback). huysync_source_ffmpeg: optional FFmpeg decoder,
separate library. Ingest: source switching fades out 10 ms and in 10 ms (cut after 50 ms for a stalled live
source).
Tests: 6 unit + 5 integration (real pipes and loopback TCP) + 2 engine, incl. finding_02, finding_13,
finding_19, click-free switching, FFmpeg decode.   Commit: git log "phase 8"

### Phase 9: Linux backends
Built, each behind its own CMake option that switches off when its library is missing:
- ALSA (huysync_backend_alsa): hw: playback and capture, RAII PCM, poll + eventfd wait with timeout, one
  snd_pcm_status per wake (delay + monotonic htstamp), negotiated parameters read back, xrun recovery,
  provider enumerating cards. COMPILED; RUN against the ALSA "null" PCM (no sound); real cards UNVERIFIED.
- BlueZ (huysync_backend_bluez): sd-bus BluetoothManager (GetManagedObjects, Pair/Trust/Connect/Disconnect/
  RemoveDevice/discovery, change signals, MediaTransport1.Delay). COMPILED; parsing tested with recorded
  payloads; never connected to the system bus here: UNVERIFIED.
- BlueALSA (huysync_backend_bluealsa): raw bluealsa PCM type via a validated ALSA config, on the ALSA
  backend. COMPILED; config builder tested; UNVERIFIED.
- PipeWire (huysync_backend_pipewire): sink enumeration and change notifications, one pinned pw_stream per
  sink fed through a lock-free ring, timing from pw_stream_get_time_n, "HuygenSync" virtual sink + monitor
  capture as the loopback source. COMPILED; pure logic tested; never run against PipeWire: UNVERIFIED.
- posix: (from phase 5/6) Unix socket transport, durable filesystem: run in integration tests.
Tests: 12 unit + 2 integration (ALSA null PCM, incl. finding_18); hardware tests written for ALSA, BlueZ and
PipeWire (label "hardware", not run).   Commit: git log "phase 9"

### Phase 10: Daemon and CLI
Built: huysyncd (composition root: backend selection auto|pipewire|alsa|fake, stores under XDG or given
dirs, services, Unix socket + in-process event logger, signalfd shutdown, rtkit request per audio thread
through the engine's on_thread_start hook, logfmt logger thread with journald priorities); huysyncctl
(every API group, --json, calibrate/verify --wait, top [--once], diagnose [--out], exit codes 0/1/2/3).
Tests: 3 unit + 4 integration (real daemon process with the fake backend on a temp socket: full scripted
session incl. calibration against the fake room and profile save/load, client disconnecting mid-request,
SIGTERM clean shutdown, CLI usage/absent daemon). Passes under all presets incl. ASan and TSan.
Commit: git log "phase 10"

### Phase 11: Web UI
Built: huysync_webui (backends/http): HTTP/1.1 + WebSocket (RFC 6455) transport written in-house (SHA-1,
base64, framing, fragmentation), 127.0.0.1 only, Host check (DNS rebinding), per-session random token
(WebSocket ?token= / RPC Bearer), exact Origin check, strict CSP, fixed static allowlist, POST /api/rpc,
bounded flush on stop. apps/webui: static single-page app (plain HTML/CSS/JS module, no build step, no
external assets, textContent only): device picker, Bluetooth pairing, per-speaker gain/mute/route/trim/
bass/treble, volume, latency mode, resampler, sources, calibration with progress and report, profiles,
live sync graph from telemetry. huysyncd --http [PORT] serves it and logs the URL with the token.
Tests: 4 unit + 2 integration (token required, wrong origin, missing origin, foreign Host, non-localhost
bind refused, static files local-only and typed, RPC, a WebSocket session whose telemetry matches the
engine). Browser: the page loaded and rendered in headless Firefox 148 (snap) against a fake-backend daemon
(screenshot checked); the screenshot is taken at load, so a live WebSocket session in a real browser was
NOT observed. Commit: git log "phase 11"

### Phase 12: Packaging
Built: install rules (core libraries as huysync::<module> + umbrella huysync::huysync, public headers,
exported CMake package with version file), programs, web UI (found relative to the installed binary),
systemd user unit, man pages huysyncd(1)/huysyncctl(1), CPack .deb and .rpm, Arch PKGBUILD (untested),
CHANGELOG.md. scripts/check_packaging.sh (now in the gate): install into a temp prefix and check the tree,
build and run an external consumer via find_package(huysync), build the .deb (contents checked) and .rpm.
Nothing installed on the system.   Commit: git log "phase 12"

### Phase 13: Windows (written, not verified)
Written: backends/wasapi (shared-mode event render, IAudioClock timing, MMDevice provider with
IMMNotificationClient, default-capture and loopback capture), backends/winrt_bt (DeviceWatcher scan,
PairAsync/UnpairAsync; connect reports unsupported), backends/winpipe (named-pipe transport with a
current-user DACL, and client), apps/windows/service (service host + --console, MMCSS "Pro Audio" and COM
MTA per engine thread), apps/windows/tray (API client + WinUI 3 window skeleton, built in Visual Studio),
huysyncctl on Windows via the named pipe, docs/windows-virtual-audio-driver.md (design only), CI
windows-latest job (configure, build, unit+sim tests). Every Windows file carries the UNTESTED header.
Portable logic (endpoint classification, UTF-8/16, QPC/position conversion, BT address conversion) is
compiled and unit-tested on Linux (4 tests). Linux builds compile no Windows source.
Commit: git log "phase 13"

### After the phases: continuous integration on GitHub
Remote: https://github.com/shriramumapathy/huygensync (branch main). The first CI runs found what this
machine could not show; all of it is fixed in one commit ("ci: make the GitHub workflow pass"):
- Windows, compiled for the first time: clang-format had sorted Windows SDK headers out of dependency
  order, and some files lacked standard includes MSVC does not pull in transitively. Every Windows target
  (WASAPI, WinRT Bluetooth, named pipe, huysync-service.exe, huysyncctl.exe, the tray client library) now
  compiles with /W4 /WX, and the 153 unit and simulation tests pass on windows-latest. Compiling is not
  running: nothing has touched Windows audio or Bluetooth.
- Ubuntu 24.04 toolchain (GCC 13, Clang 18, PipeWire 1.0): PipeWire macros use GNU statement expressions
  (that one Clang warning is disabled for the PipeWire target only); GCC 13 -Warray-bounds false positives
  in three initializer-list assignments; Clang's TSan runtime defines operator new statically, so sanitizer
  builds count allocations through the sanitizer malloc hook (a self-check test proves the counter counts).
- A real race in JobManager: a fast job's "queued" event could be emitted after its "done" event and
  overwrite it. Exposed by TSan scheduling in the local gate; fixed, and the test passed 30 repeat runs.
- Formatting is pinned to clang-format 21 (`.clang-format-version`); CI installs 21 from PyPI so the format
  check runs there too. Locally it skips with a note if another version is installed.

### First run on real speakers (2026-11-13)
The owner ran huysyncd on PipeWire with Bluetooth speakers. Adding a Bluetooth output killed the daemon
(SIGKILL, no log line). Cause, fixed and covered by `rt_spin_01_graph_delay_larger_than_the_buffer_target`:
- The output thread gets real-time priority from rtkit, which requires RLIMIT_RTTIME (200 ms of CPU without
  blocking); exceeding it is a SIGKILL from the kernel.
- A PipeWire Bluetooth sink reports a graph delay larger than the 40 ms buffer target. The engine counted
  it in the queue it fills, so it wrote nothing; the backend reported "ready" because its own ring was
  below target. The thread never blocked: 9,987 empty iterations per 10 s in simulation, a tight loop on
  hardware.
- Same root, second bug: the group latency ignored the graph delay, so such a sink would have been asked to
  play audio not yet received (676 ms skew in simulation).
Fix: `TimingSnapshot::frames_fixed` separates the graph delay from the fillable queue; the engine fills only
the fillable part, the PipeWire backend's wait uses the same measure, and the observed fixed delay is added
to each output's latency for the group schedule (5 ms hysteresis). FakeOutput gained `graph_delay` and an
`idle_ready_waits` probe. Not yet re-verified on the speakers.
Why the C proof of concept never hit it: its writers called blocking `snd_pcm_writei` on BlueALSA PCMs.
A blocking write sleeps inside the kernel until there is room, so a writer cannot spin; there was no graph
delay in its accounting at all (it never read the queue, finding 22); and it ran under `chrt` SCHED_FIFO
without RLIMIT_RTTIME, so even a busy thread would not have been killed (finding 6).
Also found by the gate that day: yesterday's JobManager race fix let two concurrent submissions enqueue
out of id order (the queue is FIFO by id). submit() is now serialised by its own mutex; 200 debug and 50
TSan repeats of the test pass.

### Redesign: the daemon owns its outputs (steps 0, 2-6)
Built: `device::DeviceOwnership`; core `OwnershipCoordinator` over a `TakeoverPlatform` with a journal
(`takeover.journal` in the state store) written before every action and replayed backwards on release, on a
failed start and after a kill; `backends/fake` simulated desktop with failure and kill injection;
`backends/linux_ownership` over sd-bus (ReserveDevice1 card reservations, the one WirePlumber file
`90-huysync-takeover.conf`, systemd unit start/stop/restart, speaker reconnect); BlueALSA `DeviceProvider`
(one output per connected A2DP sink); `huysyncd --backend auto|owned|fake`, `--no-takeover`, `--release`,
`--capture-device`; PipeWire output device and provider deleted; API `ownership.get / takeover / release`
with an `ownership_changed` event; `huysyncctl ownership | takeover | release`; `pair | trust | connect |
disconnect | forget` wait for and report their result (`--no-wait` to return at once); web UI ownership
banner, Bluetooth results shown, a new `#token=` in the same tab is picked up, a refused token is reported;
`scripts/preflight.sh` looks for BlueALSA, the `audio` group and the polkit rule; man pages; systemd unit
`ExecStopPost`; polkit rule file; package recommendations; M0 measurement program (hardware label).
Tests (fakes, or a private `dbus-daemon` in a temp directory; no desktop bus, no device): unit
`ownership_01..12` and `ownership_15`, journal round trip, takeover naming and config-file logic, BlueALSA
provider, option parsing, API ownership commands, CLI parsing and rendering; sim `ownership_13`,
`ownership_14` (kill at every point, restart, everything restored); integration `ownership_16` (card
reservation), `ownership_17` (`--release` with no record), and the scripted `huysyncctl` session against
`huysyncd --backend fake` now covers pair, connect (success and failure), ownership, release and takeover.
215 tests outside the hardware label.
Commits: `76b37d4` (step 0), `4000bb3` (steps 2-4), steps 5-6 in the commit after it (see git log).

### Part 2, P1: State and events
Built: API schema as data (`include/huysync/api/schema.hpp`: `ParamSpec`, `MethodSpec`, `Args`, `check`);
every method registered with its declaration and validated by the executor before its handler runs;
`api.schema` (JSON or Markdown) and the event catalogue; `state.get` and `state` events (merge patch and
revision, sent after any request, task or tick that changed the state); `Entitlements` interface, consulted
per method area, with `FakeEntitlements`; `huysyncctl state` and `api-schema [--markdown]`; committed
`docs/API.md` and `docs/api-schema.json` with `scripts/update_api_docs.sh`.
Tests (fakes only): sim `sim_state` (a mirror client over a 21-step session with takeover, group, outputs,
source, profile and release equals a fresh `state.get` after every step; one change gives one event with
only that member; a minute of playing gives none; diff/patch round trip); unit `schema_test` (`check`; every
method and every declared parameter, 190+ generated bad requests, each refused with the declared kind and
naming the member, none reaching a handler; entitlement refusal; the committed reference is current); CLI
parsing. 254 tests outside the hardware label.
For the owner to try (no speakers needed): `huysyncctl state`, change a gain, `huysyncctl state` again;
`huysyncctl api-schema --markdown | less`.

### Part 2, P2: Mixer and meters
Built: `dsp::MixMatrix` (2x2 matrix, balance, polarity, ramped; the routes stereo/left/right/mono are its
presets and a matrix that is none of them reads `custom`), solo across the group, `dsp::Meter` (peak, RMS,
limiter gain reduction per output through a lock-free snapshot), a 24-band spectrum computed on the
telemetry thread for clients that ask (`telemetry.subscribe {spectrum:true}`); API `output.set_matrix`,
`set_balance`, `set_polarity`, `solo`, all in `state.get`, profiles and telemetry (`engine.volume` added);
`huysyncctl output matrix|balance|polarity|solo`; `huysyncctl ui` on FTXUI with Dashboard, Mixer and Tune
screens, keyboard and mouse (`ui_model` pure, `ui_view*` drawing, `ui_app` terminal and daemon); the old web
page shows a custom matrix instead of calling it stereo.
Tests (fakes only): unit `mix_matrix_test` (sums sample for sample, ramp step bound), `meter_test` (a known
sine within 0.1 dB), `mixer_test`, `spectrum_test`, `apps_ui_test` (18 cases: keys, mouse, throttling, drawn
screens at 80 and 110 columns), CLI parsing; integration `ui_19` (the interface in a pseudo-terminal: keys
change gain, mute, solo, balance, matrix, polarity, lag and group volume of the fake daemon; quitting leaves
the alternate screen and ends the solo) and `ui_20` (SIGHUP, SIGTERM, SIGINT, SIGQUIT each end it with exit
0 and the solo undone; no terminal is exit 2; the daemon going away is exit 3). 292 tests outside the
hardware label.
Not seen by a person: the interface has only been drawn into test screens and a pseudo-terminal; nobody has
looked at it in a real terminal emulator, and nothing of P2 has played on a speaker.
For the owner to try, with the daemon running and a group playing:
`huysyncctl ui` (F2 Mixer: change volume and balance and listen; `s` solo; `i` polarity on one of two
speakers side by side should thin the bass; `x` then right arrow feeds the other channel in; the meters and
spectrum should move with the music; `q` and check the terminal is normal). Then
`huysyncctl output matrix ID 0.5 0.5 0.5 0.5` (mono) and `huysyncctl output route ID stereo`.

### Part 2, P3: Frequency
Built: `dsp::BiquadCascade` (the filtering shared by the equalisers and the crossover, double precision,
crossfaded changes), `dsp::Crossover` (Linkwitz-Riley high-pass and low-pass per output, 24 or 48 dB per
octave), a second equaliser per chain for the group, bypass for each, `dsp::chain_response_db` (the curve
of a chain from its parameters), nine equaliser presets, speaker roles (full, left, right, centre, sub) and
layouts (stereo, party, pair, stereo_sub, pair_sub) that set the matrix and crossover of each output. Chain
order now `matrix -> crossover -> EQ -> group EQ -> gain -> limiter -> meter -> resampler -> dither`.
API: `output.set_crossover`, `set_role`, `set_eq_preset`, `bypass_eq`, `copy_eq`, `response`,
`group.set_eq`, `group.set_layout`, `eq.presets`; all of it in `state.get`, telemetry and profiles (old
profiles load). CLI: `huysyncctl output crossover|role|preset|eq-bypass|copy-eq|response`,
`group eq|layout`, `presets`. `huysyncctl ui` has a fourth screen, EQ (F4): the drawn response of the
selected output, its bands, crossover, role, presets, A/B and copy/paste, for the output or the group.
Tests (fakes only): unit `crossover_test` (low-pass plus high-pass sum flat within 0.1 dB; slopes),
`response_test` (the computed curve equals the measured response of the chain within 0.5 dB at 31 points;
the layout table), `alloc_test` extended (no allocation with crossover and group EQ), `api/frequency_test`
(ranges, layouts, a sub 76.4 dB down at 900 Hz, presets, bypass, copy, late joiner, profiles), CLI parsing
and tables, `apps_ui_test` `ui_21`..`ui_27` (EQ model and screen); integration `ui_19` now also adds a
band, a high-pass and a bypass through the pseudo-terminal and checks the bypass ends with the screen.
Not seen by a person: nothing of P3 has played on a speaker, and the EQ screen has only been drawn into
test screens and a pseudo-terminal.
For the owner to try, with a group playing:
`huysyncctl ui`, F4. `p` steps through the presets (listen: bass_boost, vocal); space switches the
equaliser off and on to compare; `a` adds a band, up/down its gain, `,` `.` its frequency; `g` switches to
the group's equaliser (every speaker changes); `h` raises a high-pass (bass disappears from that speaker),
`H` takes it back. With three outputs: `huysyncctl group layout stereo_sub --sub ID` and check that the
sub plays only bass and the other two none of it; `huysyncctl group layout stereo` puts it back.

### Part 2, P4: Hot-plug
Built: the API subscribes to every provider's change notifications. A member that was lost and is reported
back is reopened at once (`Engine::retry_output`). An output the group had before joins by itself with its
settings (gain, mute, matrix, balance, polarity, EQ, crossover, trim), which the daemon keeps in
`members.toml` (`config::TomlMemberStore`, written at most once a second and on stop); unknown devices are
only announced. New `device_changed` event; `group_changed` carries `auto: true` for automatic joins.
`[group] auto_join` (default on), `group.configure auto_join`, `huysyncctl group auto-join on|off`;
`state.get` has `group.auto_join` and `group.waiting` (known outputs not here now). `group.remove` forgets
an output; a loaded profile makes its members the known ones. Fade-in (`EngineConfig::fade_in`, 300 ms in
the daemon) whenever an output starts to play. Health per output (`api::HealthTracker`, `rate_health`:
good/fair/poor from underruns, resyncs, reconnects in the last minute and whether it is away) and battery
(BlueZ `Battery1` `Percentage`) in telemetry, `group.list` and `device.list` (also `rssi`, `audio_sink`,
`known`). `huysyncctl ui` has a fifth screen, Devices (F5): outputs and Bluetooth devices with add,
remove, scan, pair, connect, disconnect, trust, forget and auto-join; the top bar was tightened to fit five
tabs in 80 columns. `huysyncctl devices` and `group list` show battery, signal and health.
Engine fix found by the exit-criterion test: when a slower output joined, the group latency grew by 40 ms
and the existing outputs followed it one by one (one resynced, one slewed for seconds), 40 ms apart. Now
the sync thread makes every output jump at once, and addresses the jump to one timeline position (where
ingest is), which each output makes inside the block that reaches it (`SyncCommand::seek_at`): heard
together whatever their latencies. The engine was split (`engine.cpp`, `engine_outputs.cpp`,
`engine_impl.hpp`), and profile members are read and written by shared code (`member_settings.cpp`).
Tests (fakes only): sim `sim_hotplug` (11 cases: fade-in on join and after a drop-out; `retry_output`;
the group-latency step keeps two outputs within 2 ms; the P4 exit criteria through the API: a known
speaker that appears plays 311 ms later (limit 3 s), the others stay within the 10 ms target and never
underrun while it joins, drops out and rejoins; an unknown one is only announced; start-up join with saved
settings; `group.remove` forgets; auto-join off and on; a profile's missing member joins when it appears);
unit `health_test`, `health_api_test`, `processors_test` (gain jump, chain fade-in), `database_test`
(members.toml round trip, quarantine of a damaged file), `config_test` (`auto_join`), `bluez_logic_test`
(battery), `rt_test` (an addressed seek, no locks or allocation), `apps_test` (CLI and tables),
`apps_ui_test` (Devices model and screen: refresh, keys, refusals, hostile names, mouse).
Not seen by a person: nothing of P4 has run with real speakers coming and going.
For the owner to try, with a group of two or three speakers playing:
1. `huysyncctl ui`, F5: the outputs and Bluetooth devices, with battery where the speaker reports it.
2. Switch one Bluetooth speaker off. The others keep playing; the speaker shows `lost` and health `poor`.
   Switch it back on: it reconnects (BlueALSA) and plays again, fading in, within a few seconds.
3. `huysyncctl shutdown`, start `huysyncd` again: the speakers that were in the group join by themselves
   once they are connected, with the volume and EQ they had.
4. `huysyncctl group remove ID`, switch that speaker off and on: it does not come back.
5. `huysyncctl group auto-join off`: a known speaker that reconnects is only listed as "known".

### Part 2, P5: Scenes and dynamics
Built: `dsp::Compressor` (feed-forward, stereo-linked, soft knee, peak detector, attack/release on the
gain in dB, makeup; `night_mode()` preset) in every output's chain after the group EQ, shared by the group
(`Engine::set_compressor`), its reduction in the meter (`compressor_db`). `dsp::LoudnessNormalizer` and
`integrated_loudness` (ITU-R BS.1770 K-weighting and gating) on the ingest thread, before the timeline
(`Engine::set_loudness`; estimate and gain in `engine.status` and telemetry). Scenes (`core/api/scenes.cpp`):
`scene.save|apply|list|schedule`, crossfade in even dB steps (matrix linear, polarity at the end, the rest at
the start), the stored state set exactly at the end, outputs not in the group reported as missing; daily
schedule from a local time (`WallClock::local_offset_seconds`, `std::chrono::current_zone`); scenes stored
like profiles in `scenes/` (`TomlProfileStore` takes a directory). `group.sleep` (fade over the last 30 s in
dB steps to -60 dB, then `source.stop`, volume put back), `group.night_mode`, `group.set_compressor`,
`source.set_loudness`, `source.stop`; new events `scene`, `sleep`; `state.get` has `group.compressor`,
`group.night`, `group.scene`, `group.sleep_minutes`, `source.loudness`. CLI: `scene ...`, `night`,
`compressor`, `loudness`, `sleep`, `source stop`. `huysyncctl ui` Dashboard: a "sound" line (scene, night,
loudness with its gain, sleep left) and keys 1-9, n, u, z.
Found and fixed by the exit-criterion test: a sample of 1.0000001 left an output (resampling a limited
signal overshoots between samples); the chain now clamps to full scale after dither.
Tests (fakes only): unit `compressor_test` (static curve within 0.5 dB of its definition from -60 to -1 dB
for two settings, knee shape, night mode, attack and release, validation), `loudness_test` (BS.1770
reference sine levels within 0.1 LU; two tracks 20 LU apart end within 1 LU of each other and of the target,
measured 0.06 LU apart; silence holds; a track 15 LU quieter is followed; gain limits),
`processors_test` (nothing over full scale at 44.1, 48 and 96 kHz), `alloc_test` (compressor, no
allocation), `database_test` (scenes directory), CLI and UI tests (`ui_sound_*`); sim `sim_scenes` (a scene
switch with +12 dB gains, a matrix, an EQ band, a crossover, the compressor and loudness reaches the stored
state exactly and never passes full scale while the limiter works; missing members; sleep timer fade, stop,
cancel; a scheduled scene at a local time with a time-zone offset; night mode and compressor reach every
output including a later joiner).
Not seen by a person: nothing of P5 has played on a speaker.
For the owner to try, with music playing on the group:
1. `huysyncctl night on` and turn the volume down: speech in a film stays understandable; `night off`.
2. `huysyncctl loudness on`, then play a quiet recording followed by a loud one: within a few seconds both
   sound about as loud.
3. Set the group up one way, `huysyncctl scene save Day`; change volumes and EQ, `scene save Evening`;
   `scene apply Day 3000`: a smooth three-second change, no jump or click.
4. `huysyncctl ui`, Dashboard: 1 and 2 switch those scenes; n, u and z show on the "sound" line.
5. `huysyncctl sleep 1`: after 30 s the volume starts to fall, after a minute the music stops; `huysyncctl
   status` shows the volume back where it was.

### Part 2, P6: Room correction
Built: `calibration::measure_response` / `average` / `level_db` (deconvolution of the recorded sweep, 1/6
octave on a fixed grid, 50 Hz to 16 kHz), `dsp::fit_correction` (greedy peaking bands where the response
is furthest from its average, widths from the deviation, gains refined together, boost and cut limits
enforced on the whole curve), `corrected_db`, `deviation_db`, `level_match`. `engine::room_plan()` (1 s
sweep 50 Hz to 16 kHz, two repeats, `measure_response`) and the response and level per device in the
calibration report. `CalibrationService::measure_room` (AcousticCalibrator). API `room.measure` (a job),
`room.proposal`, `room.apply`, `room.undo`, event `room`, `group.room` in `state.get`. CLI `room [--wait]
| show | apply | undo`. Fake microphone: a colour (frequency response) per speaker and an optional
band-limited reading of each fake output (`FakeOutput::heard`, windowed sinc).
Found and fixed: the calibration probe was mixed in with linear interpolation between samples, which lost
up to 2 dB at 10 kHz depending on timing (on real speakers too); it is six-point Lagrange now. The latency
calibration tests are unchanged and pass.
Tests (fakes only): unit `response_test` (a filtered sweep is measured within 0.08 dB of the filter),
`room_correction_test` (three rooms corrected to within 0.4 dB of flat; a 20 dB dip gets at most the
6 dB boost, or 3 dB when asked; level matching); sim `sim_room` (three coloured speakers at different
levels in a simulated room, through the API: measurement within 0.24 dB of the true response, the true
response through the proposal within 0.4 dB of flat from 100 Hz to 10 kHz (target 2 dB), levels at the
microphone within 0.01 dB (target 1 dB), boosts at most 6 dB, apply sets exactly the proposal, undo puts
back what was there); CLI parsing and table.
Not seen by a person: no real microphone has measured a real room; how the laptop's own microphone
colours the result is unknown (it is the same for every speaker, so levels are unaffected, but the
equaliser would also correct the microphone).
For the owner to try, with the speakers where they normally stand and the laptop at the listening place:
1. `huysyncctl room --wait`: sweeps play on each speaker in turn; the table shows how far each is from
   flat now and after.
2. `huysyncctl room apply`, play music; `huysyncctl output eq-bypass ID on` and `off` to compare one
   speaker with and without; `huysyncctl room undo` if it sounds worse.

### Part 2, P7: Web UI
Built: `apps/webui/` is a React 19 + TypeScript + Vite project on Astryx 0.7.16 (`@astryxdesign/core`,
`theme-neutral`, MIT) in dark mode. Screens: Overview (sync hero, source picker, output cards with level
meter, sync sparkline, health, battery, spectrum), Mixer, Equalizer (Canvas curve of the output's
equaliser, crossover and the group's, as it will play; bands; presets; A/B; roles), Scenes & sound,
Room (before/after curves, apply, undo), Devices (outputs, Bluetooth, auto-join), Tune, Settings
(group, engine, profiles, ownership), first-run wizard. Client: `HuysyncClient` (JSON-RPC over one
WebSocket, reconnects, token from the address), merge-patch state store, throttled live sliders,
`src/api/methods.gen.ts` generated from `docs/api-schema.json`. The built bundle is in `dist/` (committed)
and the daemon now serves it (`HUYSYNC_WEBUI_DIR` default, install rules, `favicon.svg` route). The
hand-written page of phase 11 is removed (it is in git history). `scripts/check_webui.sh` runs in the gate:
generated client current, `tsc`, ESLint, Vitest, build, and `e2e/run.mjs` (headless Chrome through
puppeteer-core, which downloads nothing, against `huysyncd --backend fake`, every request outside
127.0.0.1 refused). CI installs the packages with `npm ci --ignore-scripts`.
Found and fixed by the browser run: the wizard disappeared after the first output was added; the
connection state was a dot without words; Astryx inserted an inline `<style>` the page's security policy
blocks (its popover rules now ship in `style.css`); the browser's favicon request was a 404.
Tests: Vitest 15 (filters equal to the daemon's designs, merge patches and revisions, the client against
a fake socket, axes, no `innerHTML` or `eval` in our source); browser run 11 checks (wizard, three outputs
added, tone playing and the sync figure shown, a volume key reaching the daemon, the drawn curve equal to
`output.response` within 3e-10 dB, a scene saved and applied, night mode, room tab, devices, tune,
settings, no sideways scroll at 390 px, no console error, page error or outside request). The HTTP
integration test now checks the bundle's references and that it fetches nothing elsewhere; its old check
for the word innerHTML in `app.js` moved to `src/safety.test.ts` (React's runtime contains the word).
Not seen by a person: the page has only been driven by the test and looked at in its screenshots.
For the owner to try: start the daemon with `--http`, open the address it prints, and use each tab while
music plays; tell me what looks wrong or feels slow.

### Part 2, P8: Windows shell, packaging, doctor
Built: `api::diagnose` and `system.doctor` (stable codes; ownership problems classified by the
coordinator's own words), `huysyncctl doctor` (exit 1 on an error; names a daemon that is not running),
the Settings tab's health check. Windows: `apps/windows/shell/main.cpp` (`huysync-app`: WebView2 window,
virtual host for the bundle, tray icon with Open and Quit, a pipe thread forwarding between the page and
`huysync-service`), `NamedPipeClient::try_receive` (never blocks, so the app's writes are not held up by
a read), the WebView2 SDK fetched in CMake on Windows only, the bundle copied next to the program; the
WinUI 3 stub (`apps/windows/tray`) removed. Web: `BridgeSocket` (the page's end of that channel, chosen
when `window.chrome.webview` exists). Packaging: the install tree and the .deb/.rpm carry the built web
bundle (`index.html`, `app.js`, `style.css`, `favicon.svg`), checked by `check_packaging.sh`, which also
fails if sources or `node_modules` would be installed.
Tests: unit `doctor_test` (every seeded fault of the simulated desktop and group named: no Bluetooth
service, a busy card, a mixer that fails, an empty group, no source, no microphone, a lost output, a
muted one, assumed delays, zero volume, the outputs given back; each ownership message's code; a healthy
group has no finding), CLI parsing and rendering (also with no daemon), web `bridge.test.ts` (the client
over the bridge: hello, open, requests and replies, events, close), browser run (the health check lists
exactly the daemon's findings). `huysyncctl doctor` run by hand against `--backend fake` and against no
daemon.
Written, not verified: everything under `apps/windows/` and `backends/winpipe/` (not compiled here; CI
compiles it only after a push). Not built: a Windows installer (MSIX or WiX).
For the owner to try: `huysyncctl doctor` with the daemon running, stopped, and with a speaker switched
off; the Settings tab shows the same list.

### Part 2, P9: Source mixer, lip-sync
Built: `source::LatencyReporter`; `api::lipsync_latency` (group latency + ingest lead) and `tick_lipsync`
(reports a change of 1 ms or more), `lipsync_ms` in `state.get`, `engine.status` and telemetry; the
PipeWire loopback reports it as the "HuygenSync" sink's `SPA_PARAM_ProcessLatency` (shared state taken
after the PipeWire lock, so a report never touches a sink being destroyed); `config::LipsyncFile` writes
`huysync/lipsync.json` next to the control socket and removes it on stop; `addons/mpv/huysync-lipsync.lua`
and `addons/vlc/huysync_lipsync.lua` read it and set the audio delay (only their own part; a hand-set
delay stays), with `addons/README.md` (how to check the platform way first). Shown in `huysyncctl
status`, the TUI dashboard and the web Overview. `sources::MixSource` (up to 8 sources at 48 kHz, live
gains through a shared `MixControl`, ducking with threshold, depth, attack, release; allocation-free
read), the `mix` kind in `DefaultSourceFactory`, `SourceFactory::set_mix_gain`/`mix_state`,
`source.set_mix_gain`, `source.mix` in the state, `huysyncctl source mix ... --duck N` and `mix-gain`,
sliders per source on the web Overview.
Tests (fakes only): `lipsync_test` (the reported figure equals the group latency + lead after a join of a
slower output, a latency-mode change and a removal, and is not repeated when unchanged), `database_test`
(the file's text, removal on the way out, never removing a file it did not write; the add-ons read the
same file and key), `mix_source_test` (the mix equals the weighted sum, worst difference 0, with a mono
16-bit child converted; a gain change applies at once; ducking: -7.6 dB after one attack time, -11.9 dB
after five (depth -12), held while the voice speaks, two thirds back after one release time and all
back after six; refusals; sources of different lengths; a source delivering in pieces leaves no gap;
the factory builds a mix from API parameters), CLI parsing, UI rendering, browser run (the Overview shows
the figure the daemon reports). By hand against `--backend fake`: the file follows the group and goes
away on stop; a mix plays and its gain changes.
Written, not verified: the PipeWire latency report (whether players see it), both add-ons (no Lua, mpv
or VLC here).
For the owner to try:
1. With the daemon playing system audio: `pactl list sinks | grep -A40 HuygenSync | grep -i latency`
   should show about `huysyncctl status`'s lip-sync figure.
2. Play a clip with clear lip movements in mpv. If lips and voice match, nothing more is needed; if not,
   install `addons/mpv/huysync-lipsync.lua` and try again (see `addons/README.md`).
3. `huysyncctl source mix loopback capture:1.5 --duck 1` and speak into the microphone: the music drops
   and comes back.

### Part 2, P11: Zones
Built: `api::detail::Zone` (a zone's handler context, executor, jobs, telemetry and tick; the handlers
are unchanged), the API server as a router over zones (`"zone"` request member, events and telemetry
tagged and sent to the clients that talk to that zone, `zone.list`, `zone.create`, `zone.remove`, event
`zone_changed`), `ApiServerConfig::make_engine` (the daemon makes each new zone's engine like the first),
`ServerContext::held_elsewhere` (an output plays in one zone at a time; `device.list` names the zone that
has it), `api::ZoneStore` and `config::TomlZoneStore` (`zones.toml`), `huysyncctl --zone NAME` and
`zone list|create|remove`, the web UI's zone switcher (requests carry the zone; the screens wait for the
new zone's state; telemetry and events of other zones are ignored) and Zones card; the wizard and the
Devices tab show outputs that play in another zone.
Tests (simulation only): `sim_zones` (two zones of two outputs each, each with its own ramp, both
within the 10 ms target: 0.036 and 0.025 ms; each has its own members, volume and latency mode; a
latency change in main leaves the other zone in sync; an output in main is refused to another zone with
main's name, and freed when its zone is removed; main cannot be removed, nor a zone by itself; events
reach only the clients that talk to a zone; stored zones come back, invalid names skipped),
`database_test` (zones.toml round trip, damaged file set aside), CLI parsing and rendering, web client
test (the zone in every request), browser run (create a zone, switch to it, see its empty group, switch
back).
Not seen by a person: zones have never played on real speakers.
For the owner to try: `huysyncctl zone create kitchen`; `huysyncctl --zone kitchen group add ID` for
one speaker and `huysyncctl --zone kitchen source select tone`; the main group keeps playing its own
source on the other speakers; the web UI's header switches between the two.

### Part 2, P12: every feature in every interface (owner's request, 2026-11-18)
An audit found user-facing API methods that some interfaces could not reach: the terminal UI about 40
(calibration, room correction, profiles, scene save and schedule, layouts, ownership, zones, doctor, ...),
the web UI about 15 (layouts, EQ copy, trim, calibration report and verify, configuration, jobs,
shutdown), the CLI 2. The plan had promised a terminal UI covering every function; it did not.
Built: `scripts/check_parity.py` in the gate (a user-facing method missing from any interface fails it;
exceptions are listed with reasons). Terminal UI: Room screen (F6: calibrate, verify the selected output,
stop, measure the room, apply, undo, the report and proposal), System screen (F7: health, ownership with
take over / give back, latency mode, resampler, stop source, zones with w for the next, engine status), a
`:` command line that runs any huysyncctl command through the CLI's own parser and shows the answer as
the CLI prints it (Tab completion, history, `help`, `use ZONE`), zone switching (`huysyncctl --zone NAME
ui` and while running; what the interface set up in the old zone is put back). Web UI: latency
calibration card (start, stop, progress from job.status, report, verify per output), speaker layout
card, EQ copy, fine trim, configuration editor (config.get/set, types kept), engine status with what
the takeover holds, stopping the daemon (asks first); the Bluetooth operations name their methods whole.
CLI: `calibrate cancel JOB`, `codec ID NAME`. The two-line top bar of the terminal UI fits seven tabs in
80 columns.
Tests: apps_ui_panels_test (command line: requests as the CLI's, refusals, completion, history, editing;
Room and System keys and reads; zone switching; every screen in 80 columns with the line open),
ui_21 in a pseudo-terminal against the fake daemon (command line, System's latency key, a zone made,
entered and given a speaker), CLI parsing, web unit test (configuration values keep their types),
browser run (copy EQ, party layout, trim, calibration card, configuration, engine status).
Found: `device.set_codec` is a stub in every backend (answers "unsupported"). The CLI command says so;
the web UI shows no button for it (Deferred).
Parity now: 70 user-facing methods; CLI 70, terminal UI 70 (44 by screen keys, the rest from its command
line), web 68 plus 2 done otherwise (the EQ curve computed in the browser; the codec stub).
For the owner to try: `huysyncctl ui`, F6 and F7, `:help`, `:zone list`; the web UI's Room tab (latency
calibration with the real microphone) and Settings (configuration, engine status).

### Part 2, P13: Glaze, the redesign (owner's direction, 2026-11-19)
The owner rejected two design directions on the canvas (https://claude.ai/artifact/WyAWcRVJcFK7yTwFZNKcZq:
a generic dark dashboard, then a hardware look) and chose the third: "smooth, glazed interior, heavy
theming, function over style", asking for tasteful proportions and working dark and light modes.
Built: `apps/webui/src/ui/` (themes.ts: six themes as data; ThemeProvider: CSS variables on <html>,
Auto following the system, glass full/reduced/off, density, kept in this browser only; kit.tsx: Card,
Button, Badge, StatusDot, SegmentedControl, Switch, TextInput, Slider (inline variant), ProgressBar,
Banner, all native elements with ARIA state; Appearance), a new shell (glass sidebar with areas on keys
1-8, zone, appearance and connection; glass toolbar with the sync badge and volume; notices as toasts),
Overview as key figures + one sync chart for every output + source + outputs table, Mixer as a table with
route and matrix opening under a row, Settings in balanced columns, charts drawn in theme colours and
redrawn on a theme change. Astryx, its theme and StyleX are removed: the page depends on React only
(bundle 1.2 MB to 309 kB: script 851 kB to 295 kB, stylesheet 349 kB to 14 kB). Terminal UI: Palette by role in the same six themes (24-bit), `ui --theme`,
`HUYSYNC_THEME`, `:theme`; titles bold in the value colour, the accent only on the current tab, the
selection and the value the keys change; panel lines styled label/value; `source.list` and `zone.list`
renderers (no raw JSON; one output id per line).
Tests: themes.test.ts (44: AA contrast of every text level on material and glass over each wallpaper's
extremes, accent on material, text on accent), browser run (every theme applies with the right scheme and
text colour, screenshots of four screens in Dusk and Porcelain; phone width: names the overflowing
elements when it fails), apps tests (renderers, theme resolution incl. COLORFGBG, `ui --theme`,
`:theme`). Seen by me: screenshots of every web screen in Porcelain and Dusk, and the terminal UI in Dusk
and Porcelain captured from a pseudo-terminal against the simulated daemon.
Then: Devices (outputs and Bluetooth as tables) and Tune (one row per output: lag, slider, steps, fine
trim) to match; the Windows app's title bar follows the page's theme (dark mode and caption colours
through DWM; written, not compiled). Not seen by a person yet.

### Part 4, U18: Watch: a video's picture on the TV, its sound on every speaker (2026-11-26, branch `feat/u18-watch`)
Built unattended overnight from the owner's request; plan and adversarial review in `docs/WATCH_PLAN.md`.
Waiting for the owner's check; started from feat/u17-polish; nothing pushed.
- **Engine:** the source anchor (the time-line position of the source's frame 0, true across skips), so
  the media time heard is known to a sample (tested against what a simulated speaker plays: within 1 ms).
- **FFmpeg:** a file's sound opened at a media time (sample-accurate); `probe_media` (container, codecs,
  size, length, measured from the packets when the file does not say it).
- **The Watch session** (`core/api/watch_session.cpp`): `watch.open|play|pause|seek|stop|targets|show_on|
  picture_delay`, the state's `watch`, telemetry's media time heard; the end of a film; another source
  pauses it; picture delays remembered per screen and TV; `TvFollower` keeps the sound with a TV's clock.
- **Media server** (`backends/http/media_server.cpp`): the opened file over plain HTTP by a 256-bit token,
  byte ranges, 127.0.0.1 always, the home network only while a TV is the target and only for that TV.
- **TVs:** DLNA (`backends/upnp`: SSDP, description, AVTransport, RenderingControl mute) and Google Cast
  (`backends/cast`: mDNS, CASTV2 over TLS with a new TLS client, the Default Media Receiver, muted). Only
  with real devices; the simulated daemon searches no network.
- **Web:** the Watch area (Choose a video…, recent, transport, picture delay, where the picture plays) and
  HuygenSync's own player at `/watch` (silent, steered to the sound every frame, full screen on a chosen
  screen); CLI `huysyncctl watch ...`; the terminal interface's Sound list; a Watch topic in both versions
  of the manual with a new figure.
- **Tests:** unit (follower, media logic, DLNA text, Cast framing and mDNS, the player's clock and steering),
  sim (the session with fake TVs: Cast-like 400 ppm fast within 0.2 s over two minutes, DLNA-like whole
  seconds within 0.16 s, a TV starting at 0 sent to 5:00, a refusing TV), integration (FFmpeg seek and
  probe; the media server over sockets; DLNA against a fake renderer; Cast against a fake receiver over
  TLS), the browser run with a real video recorded by the browser (the picture within 80 ms of the sound;
  seen at 10 to 53 ms). Against fakes only: **never on a real TV, Chromecast or DLNA renderer.**
- **Commits:** 37c47e8 (plan), 4a0e899, 77b9c00. Gate: all five presets, 569 tests each, and every check,
  pass (the asan/tsan/release/clang half run with HUYSYNC_TEST_JOBS=2 after the OOM killer took the
  terminal at 4 tests at once). Audit: 0 findings in 156 pages. Design canvas: version 57, a "U18, Watch"
  board, Watch in the App v2 boards' navigation.
- **Deferred:** a flash-and-click test pattern for the picture delay (set by eye, with `[` `]` and the
  player's readout); subtitles and the choice of sound track; re-encoding pictures a TV cannot decode;
  Windows (see docs/PLATFORMS.md).

### Part 4, U17: the owner's ten UI issues, a drawn scrollbar, group.add off the control thread, the manual (2026-11-25, branch `feat/u17-polish`)
Plan approved by the owner (2026-11-25). Waiting for the owner's review. On top of feat/u14-ui-foundation;
nothing pushed. Tested against the simulated daemon and in headless Chrome, not on the owner's screen or
speakers.
- **The ten issues (Issues/ISSUE_1..10.png):**
  - 1: the header is three columns (the command bar on the page's centre line, 0.0 px off in the browser
    run); the shrunk title sits on the bar's line; the sidebar is sticky again (a late
    `position: relative` had undone it).
  - 2: the command bar is the page's search on Speakers (usePageSearch): live filter, lit letters, the
    page's matches first, arrows/Enter/Escape; the filter (with counts) and Find speakers in the list's
    own toolbar.
  - 3: Settings' sections in the app sidebar under Settings, with a sliding marker; the page strip only
    where the sidebar is icons or closed.
  - 4: Home's hero as a grid; the volume a band across the card's foot, every edge 22 px.
  - 5: the timing chart drawn inside its box (it reached 6 units above it), samples in fixed slots, runs
    beyond ±3 ms marked once.
  - 6: notices as one condensed stack (newest in front, two peeking, "+N", open on hover/focus/tap, the
    clock stopped while open), same-key notices replace (Night on/off is one toast).
  - 7: Speaker layout and Hearing check with a stage: a room plan that previews the layout (roles mirror
    the daemon's layout_roles) and a live audiogram.
  - 8: lip sync as two lanes, names in their own column, the figure drawn to scale.
  - 9: no glow on every visit (usePresence ignores the first loaded list); a soft sweep for a speaker that
    joins while watched.
  - 10: guests rebuilt (views/guests): an empty state with the way to Settings, one invite flow (tiles,
    lifetime chips, large QR, Copy, Share, countdown), eight seats; the colliding `.g-guest` rule removed.
- **Scrollbar (owner's addition):** one drawn host for every area that scrolls (capture-phase scroll
  events), a glass capsule clear of the header, fade, hover, drag (accent, a little stretch), click to page,
  the section's name while dragging and notches from `[data-scroll-label]`; the browser's bars hidden
  everywhere, back in forced-colors.
- **Found on the way:**
  - the hearing check's `freq()` called itself: "Start the check" overflowed the stack;
  - every sheet was fixed to its card, not the window (entrance animations kept an identity transform);
    sheets render at the end of the body, the animations fill backwards;
  - a hidden toast caught clicks.
- **group.add off the control thread:** CommandExecutor gives a handler its reply to answer later
  (`CallContext::defer`, `Respond`; a dropped one answers "cancelled"); a DeviceOpener per zone finds and
  opens devices; Engine::prepare_output / PreparedOutput::open / commit_output; the group's state changes
  stay on the control thread. Used by group.add, hot-plug rejoins and group.load_profile (one reply after
  the last member). Joining outputs are in `state.group.joining` (the UI shows "Joining…"); an add that the
  group no longer wants when it opens (removed, a profile loaded, released) is closed and answers
  "cancelled"; ownership.release starts behind what the opener holds. engine.status lists
  `answered_later`. The CLI says "joining ID ..." on a terminal. ARCHITECTURE §12 updated.
- **The manual:** docs/manual/{everyday,in-depth} (18 topics each, counterparts linked), generated by
  scripts/gen-manual.mjs (no dependency) into an element tree (no HTML is ever inserted) and
  packaging/man/huysync.7 (installed to man7; no groff warnings). In the app: a sheet with Everyday / In
  depth, contents, search, glossary terms on hover, live figures, "Try it", copyable commands; the "?" in
  every header and the ? key open the topic for where you are (Sound's tab, Settings' section);
  `help <topic>` in the command bar; /manual is a page of its own that needs no daemon. A cover: Huygens'
  two pendulums settling into step.
- **agent-browser** (owner's exception, CLAUDE.md) used to look at every fix by eye at 1920 × 950.
- **Tests:**
  - C++: executor_14-16 (deferred replies, not holding up another client, cancelled when dropped),
    group_add_01-06 (joining listed, double add, remove cancels and closes, a profile wins, a profile
    replies once, not found), engine prepare/commit (closes when dropped, only once, only open); the hot-
    plug sim test checks `joining` in the device event (the join now finishes after it), and /manual is
    served.
  - vitest: toastStack, Motion arrivals, timing geometry, layoutRoles, scrollGeometry, the manual (every
    place has a topic in both versions, no inline styles or handlers, glossary, search, addresses), the
    generator (escaping, links, blocks, the element tree).
  - browser run: header line-up, sticky sidebar, the Settings navigation, search, no glow on arrival, one
    Night toast, the scrollbar (shows, fades, drags, names the section), guests' seats and links, the
    manual ("?", counterpart, live figures, Try it, help, /manual without a token); it waits for a sheet to
    settle or go before clicking (two races in the test itself).
- **Checks:** the gate above; `npm run audit` 0 findings in 156 pages. `npm run perf` still over its budget
  at 4 × CPU slowdown (Settings p95 26-38 ms, run to run; Speakers and Home barely scroll), as in U14;
  hiding the drawn scrollbar made no measurable difference, so it is not the cause.
- **Design canvas:** App v2 boards regenerated from the template; three new boards (the ten issues before
  and after, the manual, the new parts), version 53.
- **Commits:** e8d734a, 385953d, 39c129a, 4fce000 (UI), e267441 (group.add and the manual). Waiting for the
  owner; nothing pushed.
- **The owner's second look (2026-11-25):**
  - **A stopped daemon** (05d79c7): it shows in the command bar's place, at its size; the page dims and goes
    inert. "HuygenSync has stopped" with a ring to the next try and Try now; "Reconnecting" while trying;
    "HuygenSync restarted" when the address answers and the socket does not (a new token).
  - **What plays at start:** `[group] start_source` = loopback (default) | capture | none, for the main zone;
    `group.configure`, `huysyncctl group start-source`, Settings, Group. A kind the daemon lacks leaves it
    silent.
  - **The desktop's name for it:** the PipeWire sink is named after the zone ("Main zone"), not
    "HuygenSync", and sits above the cards' sinks in priority, so the volume keys and the volume pop-up
    reach it. "Dummy Output" came from no sink at all (nothing played loopback); loopback at start ends
    that. UNVERIFIED on the owner's desktop.
  - **No plumbing on screen:** sources by what they are ("This computer's sound"), in the web interface,
    the tray and the terminal interface (`api::source_words`, `ui/sources.ts`); the loopback source is now
    named `loopback:<zone>`. Bluetooth addresses, output ids and drivers moved into a "Technical details"
    fold. Text is not selectable by default; fields, commands, links, addresses and the manual's text are.
  - **Halo and wording:** what the figure means ("Closer than ears can tell apart") and two small labels
    (what plays, "Video waits N ms") in place of the together-zone line; removing a speaker no longer
    says it "stays paired".
  - **What plays:** tiles with a name, a line and an icon per source, the usual ones first.
  - **Guests' art:** the phones circled a point off the drawing (CSS turns a view box about its corner);
    drawn about its real centre now, and inside its box.
  - **The manual:** Back and Forward (Alt+arrows), reading settings (text size, line length, panel width,
    tips, still pictures), tips that were floating over the contents (a class shared with the glossary's
    card) are part of the text again and can be hidden; the glossary card sits under its term with a close
    button; twelve moving figures (`:::figure NAME:::`), placed in 20 topics and used in Room and Zones
    while they are unused; the cover sets Huygens' clocks beside your speakers, line by line, with the
    clocks on one beam (settling as mirror images, as his did) or on separate walls.
  - **Configuration:** a real editor: a control per setting, words for each, the file's name one step
    away, a dot for what differs from a fresh install with a reset, "At the next start" where that is so,
    a bar of unsaved changes (old → new), ranges checked before Save, a filter, and the file as TOML.
  - **The header's bar** (issue 7): it reached 12 px over the sidebar's rounded corner and ended in a ruled
    line that sliced the cards scrolling under it; it keeps to the content column now and its foot fades.
  - **Android TV:** a proposal in `docs/ANDROID_TV_PLAN.md`; nothing built.
  - **Commits:** 05d79c7 (a stopped daemon), 0e2fffb (the rest); the design canvas at version 55 with a
    "U17, the second look" board. Gate: all five presets, 544 tests each, and every check, pass; audit 0.
- **The owner's third look (2026-11-25):**
  - "No Main zone, no sound after a restart": the owner ran the main checkout's daemon
    (`huysync/build/release`, branch feat/u12-hardware-and-ui) with this branch's web interface, so none of
    U17's daemon changes were there. To try them: `huysync-ui/build/release/apps/huysyncd/huysyncd`.
  - **Choose a file…:** `source.pick_file` opens the desktop's file chooser through xdg-desktop-portal
    (`backends/portal`, sd-bus; one dialog at a time; a deferred reply, so nothing waits); the simulated
    daemon's chooser opens nothing and picks `--fake-pick FILE`. The CLI and TUI name the file, as before.
    UNVERIFIED on the owner's desktop.
  - **The manual:** the cover piled up and showed on other topics (it and the article body had the same
    React key); the text column is centred with "On this page" beside it where there is room, and the
    cover keeps its own width, so no reading setting squeezes it; a hidden tip folds to a strip where it was
    and opens again from there ("Tips: Folded" folds them all); the arrows in the link buttons are drawn
    and centred (the renderer dropped `aria-hidden`, so the old rule never matched).
  - **Lip sync with the TV:** the analysis and "Follow the TV" (TV-1) in `docs/ANDROID_TV_PLAN.md`.
  - **Windows:** `docs/PLATFORMS.md`, what works where (much of it does not on Windows) and W1 to W4.
  - **Tests:** start source (config, persistence, the zone's label), `source_words`, the tray and TUI
    wording, the CLI; vitest for the editor's rules, source names, figures and tips; browser run for the
    stopped daemon, the manual's Back, tips and glossary card, the editor, and no plumbing on any page.

### Part 4, U13-U16: the UI rebuilt, responsive, never blocking; audited (2026-11-24/25, branch `feat/u14-ui-foundation`)
Waiting for the owner's review. Commits on top of feat/u12-hardware-and-ui; nothing pushed.
- **U13 canvas:** the page "App v2" on the design canvas (44 boards: six screens x dark/light x 390, 1366,
  2560; Home at 3440 and 1920, Speakers at 1024; Components; Motion), one template generated per board
  (memory canvas-v2-boards). Brought in step with the code at the end (header, Home, Tune, Settings,
  Speakers' filters; version 52).
- **U14 foundation:**
  - api/actions.ts: optimistic values, one request per control, the latest wins, rollback with a reason;
  - Buttons stay clickable while their request runs (singleFlight for one-shot actions);
  - a title that shrinks over an opaque frosted bar;
  - the browser's scrollbar hidden, a themed overlay bar;
  - sidebar, then icon rail (861-1199 px), then tab bar;
  - toasts in a stack, with Undo; Night with clear feedback;
  - first-connect skeleton and a reconnecting bar; per-card skeletons;
  - the page rises in and the sidebar's pill slides (CSS; View Transitions dropped, see Decisions);
  - cards fade in on scroll; rolling digits;
  - kit: DataTable (subgrid rows), Stepper (a held button stops safely and says what changed),
    Slider v2 (bubble, detents for a dragging pointer), Tooltip, Menu, Sheet, Skeleton, EmptyState,
    ProgressRing, usePresence;
  - touch targets of 40-44 px on touch screens;
  - a 4K-sized window at 100 % scales the app by 1.5;
  - the daemon times every API handler (`slow_api` in engine.status).
- **U15 screens:**
  - Tune by ear is a latency map (zoom ±2 ms to ±2 s, drag or keys, the full ±500 ms trim);
  - Room: a DataTable, and measuring as a progress ring;
  - Settings: a rail with scrollspy;
  - Phone remote and guests rebuilt;
  - Home in three columns from 1500 px;
  - Speakers: search, a heading row, an arrival glow, details as a sheet on narrow screens;
  - the source forms in a sheet.
- **U16:** docs/UI_AUDIT.md (156 pages at 13 sizes and zooms, both themes: no finding left after the
  fixes), `npm run audit`, `npm run perf`; docs/ROADMAP.md (measuring earphones, the manual, group.add off
  the control thread, LE Audio).
- **CLI:** a short `output` command says what is missing; Bluetooth IDs fit the calibration and room tables.
- **Tests:**
  - vitest: actions, the latency map's scale;
  - browser run: Room's alignment, the trim range, zoom, the hidden scrollbar, the opaque header, the
    Settings rail;
  - unit: executor timing, CLI.
- **Not done:** group.add still runs on the control thread (ROADMAP); real touch and the browser's own zoom
  gesture were emulated, not tried.

### Part 4, U12 (part 4): calibration on the owner's laptop gave numbers that made no sense (2026-11-24)
- Owner's runs (jobs 1-21) read back through job.status:
  - `calibrate report` / `calibrate job N` started runs over outputs named "report", "job", "20";
  - the laptop speakers' sweeps were found at +2.2 ms (three within 0.14 ms, 23 dB above the floor)
    and rejected: the shape check (match 0.02-0.05) ran over the whole band, swamped by rumble, hum
    and offset below it;
  - the headphones measured 0.68 to 1.84 ms across runs (spread ~0.1 ms within each run, the repeats
    drifting +0.05 ms each): the recording was anchored to its first chunk at the nominal 48 kHz.
- Fixed:
  - the CLI family;
  - the match is taken in the analysis band;
  - each chunk keeps its measured time and `calibration::fit_timebase` fits the start and the
    true rate through all of them;
  - the report keeps every repeat's arrival, match and peak-to-floor.
- Tests: cli_calibrate_family_words_are_commands_not_outputs, "low rumble, hum and a DC offset do not
  hide a clear arrival" (failed before: match 0.044), timebase_01..03, sim "a microphone with its own
  clock and jittery timestamps measures the same every time" (fails without the fit: spread 0.19 ms).
- remote_06 failed once under tsan (gate): it assumed one write arrives as one block; blocks go out
  as frames are ready. Reproduced 1 in 120 under load, fixed in the test, 0 in 200 after.
- Not yet: measuring earphones (one at a time, a bud held to the microphone); the buds were silent at
  the microphone in every run (wear detection, probably).
- Gate 2026-11-24: all presets and checks PASS.

### Part 4, U12 (part 3): stopping with independent headphones left the desktop stuck (2026-11-24)
- Owner's log: "did NOT take over ... cannot set the mixer control \"Independent HP\": Device or resource
  busy". The kernel refuses to change Independent HP while a stream is open on the codec. At shutdown the
  engine had stopped its threads but kept its devices open while the outputs were given back, so the
  mixer could not be restored; the record stayed, PipeWire took the card back, and every later start gave
  up on the old record. Fixed: `Engine::close_outputs()` before release; and when only mixer records are
  left, the takeover takes the cards first (PipeWire lets go), puts the mixer back, reads it again and
  records it afresh. Tests: ownership_24, ownership_25, close_outputs.
- BlueALSA installer: libfdk-aac check failed under pipefail (fixed), systemd-dev was missing, the
  rfcomm tool needed readline (dropped), and codecs beyond SBC/AAC need `-c` (added; `--service-only`).
  Installed on the owner's machine; codecs not yet seen live (BlueALSA did not start, see above).
- Gate 2026-11-24 18:3x: debug, asan, tsan, release, clang, layering, forbidden, format, parity,
  packaging, webui: PASS.

### Part 4, U12 (part 2): the owner's first try of part 1 (2026-11-24)
- Owner: Speakers and Headphones listed apart (the setup script worked: "Alt Analog" present,
  "Independent HP" Enabled) but the speakers were silent: card "Speaker" volume 0 %. Fixed in
  `mixer_targets` (any silent output level raised; test mixer_10). Battery missing and preflight
  showing SBC only: `install_bluealsa.sh` had not been run (Ubuntu's package still installed);
  preflight's summary now repeats it as an "Optional upgrade" line.
- U13 started: the canvas page "App v2" (44 boards: six screens x dark/light x 390/1366/2560, Home at
  3440 and 1920, Speakers at 1024, Components, Motion), one template generated per board. Waiting for
  the owner's review before any web UI code.
- Gate 2026-11-24: debug, asan, tsan, release, clang, layering, forbidden, parity, packaging,
  sanitizers, webui all pass; format failed on comment alignment only, fixed by clang-format 21 and
  re-checked (check_format OK, 495 files).

### Part 4, U12 (part 1): hardware the owner approved (2026-11-24, branch `feat/u12-hardware-and-ui`)
Built, generic for any Linux machine (owner: "Don't make it HP specific"):
- Headphones as an output of their own: `hda_logic` reads any HDA codec's wiring (/proc/asound/cardN/
  codec#M) and says whether the headphone pin reaches a DAC no speaker needs; each card's answer
  (ready | needs_setup | not_possible) in `ownership.get`, doctor (`output.headphones_can_split`),
  Settings > Outputs, the CLI and the terminal; `huysyncd --headphones` prints it for scripts.
  `scripts/setup_independent_headphones.sh` (owner, sudo; `--undo`) writes the kernel's `indep_hp` hint
  for every capable codec and never edits a file it did not write. Once the kernel makes the jack's own
  PCM ("Alt Analog"): it is listed as "Headphones" and the main analog PCM as "Speakers"; the takeover
  records "Independent HP", turns it on with automatic muting off; the ALSA provider now watches every
  card's control events and lists Headphones only while plugged in (it had no hotplug before).
- Earbud battery: from BlueALSA's hands-free link (`org.bluealsa.RFCOMM1.Battery`) when BlueZ has no
  Battery1. Option 2 (the LE battery service) needs no code: Battery1 is already read; these buds do
  not offer it (no 0x180F) and BlueZ 5.85's Bearer.LE1 has no Connect, recorded in docs/HARDWARE.md.
- `scripts/install_bluealsa.sh` (owner, sudo; `--uninstall`; `--no-aac`): BlueALSA v4.3.1 from source
  with AAC, aptX, aptX HD, LDAC, LC3-SWB and the HFP-AG profile, in place of Ubuntu's SBC-only package;
  its drop-in sorts after the owner's own override.conf. Its configure flags are written from BlueALSA's
  documentation, not checked against the 4.3.1 source here (no download allowed); it stops at the
  first error, before anything is removed. preflight lists BlueALSA's codecs and profiles.
- docs/HARDWARE.md: what works only on some machines, and what was seen on the owner's.
Tests: hda_01..05 (a real ALC236 description and four synthetic layouts, labelled), mixer_09,
alsa_jack_01, battery_01, headphones_01 (API and doctor), CLI rendering; hardware: speakers and
headphones of one card play at once (skips without such a card).
Not verified on hardware: everything in this entry needs the owner to run the two scripts and restart.

### Part 4, U11: the owner's first report from real speakers (2026-11-24)
Owner: wired earphones in the headphone jack stay silent and only the laptop speakers play; the volume keys
do not change the group volume; many UI features "not functional".
Found (read-only, on the owner's laptop and daemon): the ALC236's speakers and headphone jack are one PCM
(hw:PCH,0); after PipeWire lets go, "Headphone" is at volume 0 (-65 dB) and "Auto-Mute Mode" is Disabled,
and the takeover only turned switches on. The volume keys set the HuygenSync sink's volume, but its
monitor is taken before that volume and nothing linked the two. BlueALSA 4.3.1 has no Manager1.GetPCMs
(ObjectManager only), so no speaker ever had a codec: CODEC blank, codec switching and the automatic codec
policy inert. Built:
- Jack route (auto | speakers | headphones | both): `ownership.set_jack_route`, `[ownership] jack_route`,
  `huysyncctl jack`, Settings > Outputs in the web UI, `j` on the terminal's System screen. The mixer step
  records and restores "Auto-Mute Mode" (a new enumerated control kind, `en`) and raises a headphone
  volume the sound server left at or under 10 % of its range to 80 % (about -13 dB on the ALC236); auto
  turns the codec's automatic muting on. They cannot play different things: one stream.
- Volume keys: `source::DesktopVolume` (PipeWire: watches the sink's Props, sets channelVolumes and mute),
  `VolumeEcho` keeps our own changes from bouncing back; the main zone follows it, and `group.set_volume`
  and a loaded profile set it.
- BlueALSA 4: PCMs read through GetManagedObjects and InterfacesAdded/Removed, GetPCMs kept for 3.x.
  Seen working against the owner's BlueALSA with a read-only probe: the buds read codec SBC, 1 choice.
- CLI tables keep a space between columns (`group list` ran an id into the state).
Tests: mixer_05..08, ownership_22..23, volume_01..04, bluealsa_4_pcms_are_listed_through_the_object_manager,
the jack in the API, CLI and terminal tests. Audit: every UI-facing method called against the simulated
daemon (138 calls; the failures were the sweep's own parameters), and the browser run passes.
Then (owner, same day): every source the daemon offers has a button on Sound > What plays; file, pipe,
network and mix open a form under the buttons (path and loop; FIFO and PCM format; port, format and a
fresh 64-digit sender key; two or more sources and which one ducks the others). mix had a button that
always failed (it sent no sources). The chosen Sound tab was white on near-white in the dark themes
(`--g-knob` behind light ink): it now uses the selection tint, as the design does (14.7:1 measured).
The design canvas "HuygenSync UI redesign" gained what the app had and it lacked: Sound's Listening and
What plays tabs (sources, their forms, the mix levels) and Settings' Outputs section (headphone jack,
take over / give back), on all twelve App artboards. Tests: the browser run checks a button per source,
the network key, a file and a mix playing, and the chosen tab's contrast.
Not verified on hardware: the jack route and the volume keys (need the owner's daemon restarted on this
build). Not possible here: codec choice (this BlueALSA has SBC only), earbud battery (no Battery1: HFP is
not handled during the takeover).

### Part 4, U10: the brand, and every feature in every interface enforced
Built: the mark (two pendulum clocks on one beam) as the favicon, and three more with its bobs in the
colour of the sync level (favicon-ok, -drift, -out), served and installed beside the page; the page's
tab shows the one that fits as telemetry changes. huysync-tray draws the mark itself (IconPixmap at 22, 32
and 48 px, no theme icon), bobs green, amber or red, grey when idle or not connected, and says NewIcon when
the level changes. The terminal's header puts the mark's two bobs under its beam in the same colour.
check_parity.py no longer counts the terminal's ':' (in force since U9): every one of the 88 methods is
named in the CLI's, the terminal's and the web's own sources (the web does two in the browser, as before).
Tests: the tray icon (size, a clear corner, opaque bobs of the level's colour), the static files served,
the browser run walks every area at 1440, 1024 and 390 px in dark and light with nothing wider than the
window, and checks the tab's icon; terminal snapshots of every section at 80x24, 120x40, 124x40, 200x60.
Not verified: the tray icon on a real KDE or GNOME panel (tested against the pure drawing only).

### Part 4, U9: every feature in the terminal without ':'
Built: o in every section opens its further actions (a letter or Enter picks one) and the action's form:
labelled fields, text, numbers, choices (←→) and JSON, Tab between them, Enter sends, Esc closes; the
selected speaker filled in where one is asked for; the reply under it, a line per member; stopping the
daemon asks for a second Enter. Now: rename, fine trim, hearing profile, the compressor, a source's level
in the mix, profiles (save, load, list), the saved members. Speakers: rename, pair, connect, disconnect,
trust, forget. Sound: scenes (save, schedule), the layout, copy an equalizer, a response, the presets, the
hearing check (tone, save, list), lip sync (correction, check). Room: a job's state, cancel it. Tune: fine
trim. System: the configuration (read, change), zones (new, remove), the phone remote (status, pair, invite,
revoke), the web address, receivers, Home Assistant, keys (change, reset), stop the daemon.
check_parity.py no longer counts the terminal's ':' command line: all 88 methods are named in the
terminal's own sources (U10's rule, in force from here).
Tests: the list and a form (rename with the speaker filled in, a UTF-8 name and Backspace), checks of what
is typed (a number, a needed field, JSON), a refusal shown, the second Enter for stopping the daemon, a
list reply shown whole, every section's list naming API methods.
Not done: Speakers, Sound, Room, Tune and System keep their earlier layouts inside the new shell; drawing
each as the terminal board does (folding zones with an inspector, the four-band equalizer with block
figures, the measuring steps, the click lanes, the health and sources tables) is left to do.

### Part 4, U8: the terminal's shell and Now
Built: the terminal board's six sections, Now, Speakers, Sound, Room, Tune, System (Tab and Shift-Tab, 1 to
6, F1 to F6; the old seven tabs are gone). The header: the mark, the sections with their glyphs, the live
figure (✓ 0.42 ms, ⚠ or ✗ by the spread), and under it the zone, how many speakers, what plays, the scene
and the volume. Now: a Sync box with the halo in braille (a ring per speaker, its bead turned by its error,
the together zone on top), the verdict and who is off, the spread over the last minute as a braille
sparkline (the worst of each half second); a Source and engine box (source, scene, listening, latency,
ingest, lip sync, sleep); Speakers in the zone with each one's link, lag, offset, a −5..+5 ms lane with
the together zone heavier, volume and battery; the selected one opens with its clock and how it was
measured, and r measures it, x removes it from the zone (x again; any other key keeps it), Enter opens its
details (the old Mixer: volume, balance, matrix, route, polarity, mute, solo, meters, spectrum; Esc back).
Sound is the equalizer with the scene and listening line; s applies the next scene (the digits are the
sections now). Tune's step is , and . (the digits are the sections). The footer gives each section's keys.
Tests: navigation (Tab, Shift-Tab, digits, F-keys, Enter and Esc, Enter as FTXUI passes it: "\n"), Now
drawn at 124x40 (the header, the figure, the halo text, the engine, the lane, the opened row), every
section and the details drawn at 1x1 to 200x60 with hostile names, the next-scene key (first, next, wrap,
none, refused), the listening line on Now and Sound; a snapshot test that writes every section at 80x24,
124x40 and 200x60 to HUYSYNC_UI_SNAPSHOTS; the pty tests drive Enter, 5 and 3 in a real terminal. Tests
changed with the design, none loosened: the screens and keys they named are the ones that moved.
Seen by me: the snapshots at 80x24 and 124x40. Not seen in the owner's terminal emulator.
Deviations: the board's big block figures are not used on Now (the figure sits under the halo); the link
column says bt, wired or phone, not the codec (telemetry has no codec; Speakers shows it).

### Part 4, U7: the phone's five tabs
Built: at phone width the tab bar is the board's: Now (Home), Speakers, Sound, Send, More; Room, Tune by
ear and Settings are under More (which stays lit while one of them is open), with the computer the phone
is connected to and what HuygenSync is. Send says what a browser can do: play the group's sound on this
phone from a guest link the computer makes (a paired phone may not make one: remote.invite is the
computer's), measure from the seat with its microphone (Room); this phone's own sound and its microphone
into the speakers need the Android app (track B, not built) and it says so. Guest and listener pages keep
their own limited views. Number keys 1 to 6 still open the six desktop areas.
Tests: browser run (the phone's bar reads Now, Speakers, Sound, Send, More; Send names the Android app;
Room, Tune and Settings reached through More on the phone).

### Part 4, U6: Settings to the board
Built: Settings as the board draws it: Appearance first, then a folding section per part of the setup,
each with a line saying how it stands: Group (kind, measure when a speaker joins, rejoin, measure now),
Engine (latency, resampler, the engine's status, what was taken from the desktop, stop the daemon),
Profiles, Zones, Phone remote (pairing, guests, silent disco), Receivers, Home Assistant, Keyboard
shortcuts, Outputs (take over, give back: the computer only), Health check (how many findings), and on
the computer Configuration. Beside them, Recent changes: this session's changes the daemon confirmed,
with their time (kept by the connection, newest first, at most 30). Closed sections stay on the page,
hidden, so what they loaded stays. The cards inside a section lose their own frame.
Deviations: the board's Preview card (sample controls in the chosen look) is not drawn; the page itself
shows the look as it changes. Recent changes has no Undo: not every change has an inverse in the API.
Tests: browser run (sections opened before their parts are used: receivers, Home Assistant, profiles,
engine, configuration, health check, zones, phone remote; a phone still sees none of the computer's own
controls).

### Part 4, U5: Room and Tune by ear to the board
Built: Room. Measure the room: idle text and Start measuring, a progress bar with the step and Stop while
it runs, then a row per speaker (lag, spread, result: set, off by N ms for a check, or why it failed) with
Verify; the seat note when a phone measured. Room correction: an On switch (apply, or put back as it was),
Measure the room's sound / Measure again, the speaker drawn picked by chips, measured and with correction,
its unevenness before and after and its level. Beside them: the microphone (the computer's, or this phone
at the seat on a paired phone over HTTPS), checking timing while music plays and its last check, and the
earlier measurements. Tune by ear: Reference and Adjust chips, the two speakers either side of the figure
(the trims' difference: lag is already made up for), the adjusted speaker's fine trim with a scale and
nudges (a larger trim plays earlier), its lag for earphones folded under it, Play test clicks / Stop the
clicks, and every speaker's trim beside it. The old Calibration card is gone, its parts placed above.
Deviations: the board's live input-level meter is not drawn (the daemon reports no microphone level
outside a measurement); the board's single Start measuring is two here, timing and the room's sound,
because they are two jobs with two results.
Tests: browser run (a row per speaker plus the header; the seat choice disabled on the computer and chosen
on a paired phone; a trim moved by keys from Tune after picking reference and adjust).

### Part 4, U4: Sound to the board
Built: Sound as tabs (Equalizer, Listening, Scenes, Lip sync, What plays). Equalizer as the board draws
it: the target named in the title, an On switch (off compares with it bypassed), the presets as chips
(the one in use marked), the curve on ±12 dB (deeper when a crossover cuts), a row per band (kind,
frequency, a gain slider; picked: kind, frequency, width, remove), Add a band; beside it Applies to (all
speakers, each speaker, with what each has: flat, a preset, custom, off) and night mode and even loudness;
under it, for one speaker, copy its equalizer and its crossover and role. Listening: night mode with the
compressor, loudness with its target, dialogue and mono, the sleep timer, the layout with surround and its
plan, the hearing check. Scenes: each with Apply (In use when it is), its daily time edited in place, Save
the current sound; the active scene and what it holds. Lip sync: what video is delayed by, large, Copy the
figure, how it is made (slowest speaker with margin, read-ahead, the correction), then the test page, the
phone's film and the correction by hand (moved here from Tune by ear). What plays: the source card. A solid
base colour under the wallpaper for pages longer than the window.
Deviations: the board's Players list is not drawn (the daemon does not know which players listen); the
text names the ones that ask it. The board's band handles on the curve are marks, not draggable.
Tests: browser run through the tabs (source from What plays, the equalizer target from Applies to, the
layout from Listening, scenes saved and applied, night mode, the lip-sync figure equal to what players are
told, the phone's Film on Sound's Lip sync).

### Part 4, U3: Speakers to the board
Built: Speakers as the board draws it: every output by zone in folding sections (this zone first, other
zones, not in a zone), a filter (All, Bluetooth, Wired, HDMI), Find speakers (a spinner while it looks),
Nearby not paired (Pair), Bluetooth speakers paired but not connected; the inspector: name (Rename, new
method `device.rename`, saved in the config's [names], shown by every interface; an empty name gives it
back its own), the zone as chips (moving a speaker takes it out of one zone and adds it to the other:
`act`/`call` take a zone for one request), connection, codec (the choice when it has several; why, when
codecs are automatic), lag, measured, clock, battery; Re-measure, Trust, Disconnect, Forget (confirmed).
Under the list the group's switches (automatic codecs, rejoin, self-heal) and guests' phones as speakers
(listed with Revoke, and the link to make). The old Devices screen is gone. The boards' fonts, Mona Sans
and JetBrains Mono, now ship inlined (owner approved, OFL; CSP `font-src 'self' data:`).
Found and fixed: removing a speaker while the room was measured crashed `huysyncd --backend fake` (the
simulated room's microphone read the freed output: ASan heap-use-after-free, found by the new browser
check moving a speaker between zones). The fake provider now hands the engine a handle around a shared
FakeOutput and the room holds what it hears. Real microphones never pointed at outputs.
Tests: device.rename through the API (state, list, event, back to its own, refusals), the config's
[names] (round trip, an empty name drops it, limits), the CLI's rename, a speaker removed mid-measurement
(the regression), the fake provider's shared ownership, one request to another zone (client), CSP allows
data: fonts and no scripts; browser run (rename from the inspector, move to the patio zone and back,
the filter), and it now prints the page's errors, its last notice and the daemon's last lines when it stops.
Also: the man page no longer says no backend can switch codecs (P14 made it possible).

### Part 4, U2: Home to the board
Built: Home as the board draws it. The sync halo (halo.ts, pure: a bead per speaker on its own ring,
turned 75° · tanh(error / 4 ms), off when more than 1 ms from the middle speaker; the tone from ok to amber
by 3 ms to bad by 8 ms; the figure is how far apart they are), with the status ("In sync", "Drifting",
"Out of sync"), what plays and the scene, the together-zone legend, what video players are told, and the
group volume. Speakers in this zone as rows that fold (volume, lag, clock, how it was measured, mute,
re-measure, remove with a confirmation); Open all / Fold all; Available (outputs no zone plays, with
Add). The inspector for the selected speaker: its state, its timing over the last minute with the
together zone dotted, lag, measured, clock, battery, and in its details everything the old mixer had for
one output (solo, polarity, balance, channels, the custom matrix: the parity check caught it missing) and its spectrum; Re-measure, Tune by ear, Remove. The
first-run wizard stays for an empty zone. What plays (the test sources, Stop, the inputs' levels) moved to
Sound; the old Overview and Mixer screens are gone, their parts placed as above.
Tests: halo (4: angles and the cap, off beads, the verdicts, the tone), browser run (the source chosen on
Sound; the sync figure and what video is told on Home; a speaker's volume from its folding row by keys).

### Part 4, U1: the web frame to the boards
Built: the look of the "App, every screen" boards: a mode (auto, dark, light), six accents (sand, glacier,
lilac, sage, rose, graphite) and a frost level make every token (themes.ts), replacing the six Glaze
themes; thick, regular and thin glass over a wallpaper tinted by the accent. The frame: a sidebar with
the mark (the two pendulums), the zones with their count and state, New zone, the setup areas and the
phone remote's card; a header per page with the sidebar button, the title, the command bar (an area's
name goes there; any API method runs with key=value parameters, suggested from api.schema), Night and
Sleep; toasts at the foot of the page; at phone width a tab bar of the six areas. Areas: Home (the zone),
Speakers, Sound, Room, Tune by ear, Settings (1 to 6), with the old screens inside them until U2-U6 redraw
each; old ?tab= addresses still land. Appearance moved to Settings: mode, accent, frost, sidebar, reduced
motion (also the system's), compact tables. The kit (cards, buttons, segments, switches, sliders, fields,
badges, tables) in the boards' shapes. The group volume ("Volume, all speakers") on Home.
Tests: themes (171: every mode and accent at both frost ends, text on cards and the sidebar at AA, the
accent standing out, text on the accent), browser run (each mode and accent applies; every area shot in
dark and light; zones by their own attribute; the phone through its tab bar).
Deviations from the boards, on purpose: three shades nudged to pass AA (dark ink3 0.58 to 0.63, light ok
#1F7A52 to #1A6C48, light sand warn #B4542A to #A34820); system fonts instead of Mona Sans and JetBrains
Mono until the owner approved them (added in U3); a sync pill and a microphone pill
in the header where the boards have none.

### Part 4, U0: the blank web page
Found: every build directory had cached the pre-P7 web UI folder (`apps/webui`, the sources), so huysyncd
started without --webui-dir served a page that loads `src/main.tsx`, which no browser runs: blank. The
browser run passes --webui-dir and the packaging check reads the installed copy, so nothing saw it.
Built: CMake puts a cached folder without the built bundle right (with a message); the server answers
a folder without index.html and app.js with a 503 page that says how to fix it, and the daemon logs it.
Tests: integration webui_01 (the build default serves /, /app.js and /style.css; it fails on the old
setting) and webui_02 (a folder with only sources says so). Plan for the rest of the UI work:
IMPLEMENTATION_PLAN.md, Part 4 (U1 to U10).

### Part 3, P28: Auracast, the spike
Built: `backends/bluez/auracast_probe` (read only: opens and closes one Bluetooth ISO socket; reads the
adapter's ExperimentalFeatures and Media1 SupportedUUIDs and whether BlueALSA is on the system bus) and
its pure `verdict` (stops: no adapter, no ISO sockets in the kernel, BlueZ without its ISO experimental
feature, no broadcast source; a note when BlueALSA shares the adapter). `hardware_auracast_spike`
(labelled hardware, never in the gate) prints what it found and fails saying what stops it.
Tests: unit auracast_01 (the verdict). Not run here: it reads the real adapter, which only the owner may
ask for. The broadcast itself (LC3 through FetchContent, an "auracast" output through BlueZ's broadcast
source) is not started until the spike says go, as the plan says.

### Part 3, P27: Home Assistant over MQTT
Built: `backends/mqtt` with no new dependency: `mqtt_codec` (MQTT 3.1.1: CONNECT with user, password and
a will, PUBLISH at QoS 0 and 1 both ways, PUBACK, SUBSCRIBE, PINGREQ, DISCONNECT; an incremental decoder
that refuses anything a broker does not send, QoS 2, or more than 256 KiB; topic matching),
`home_assistant` (pure: the snapshot from state.get, group.list, scene.list and zone.list, taking any of
them missing or odd; discovery for volume (number), night mode, sleep (30 min) and each speaker's mute
(switches), scene and zone (selects), sync spread and each speaker's battery and health (sensors);
states; commands turned into API requests, anything else ignored), `MqttBridge` (an API transport with one
client restricted like a paired phone; its own thread with TCP, keepalive, the will "offline", only
changed states published, discovery again when speakers come or go, reconnects from 1 s to 30 s apart, an
unexpected error reported rather than taking the daemon down). `[mqtt]` in the configuration (enabled,
host, port, user, node, discovery_prefix; off by default; validated; no password key: the password is
the file mqtt-password beside it, used only when readable by its owner alone). `mqtt.status`; CLI
`mqtt`; web Home Assistant card in Settings (status; broker settings on the computer).
Tests: unit mqtt 01 to 04 and 07 (packet bytes, partial and malformed input, discovery and states,
commands and what is ignored, missing answers), config (round trip, refusals including a password key),
API (mqtt.status), CLI; integration mqtt 05 and 06 (a broker in the test: will and user in CONNECT,
discovery and states, a QoS 1 command acknowledged and done, volume, an unknown command ignored,
"offline" and DISCONNECT on stop; an unreachable broker reported); browser run (the card says off; the
computer can set the broker).
Not verified: with Mosquitto and Home Assistant. Found and fixed on the way: the mapping threw on an
answer not yet received, on the bridge's thread, which ended the process.

### Part 3, P26: surround from stereo
Built: `dsp::Upmix` (real-time safe, allocates only when built), a stage before each output's matrix: front
(left and right less the centre), centre (the mid scaled by the sides' short-term correlation, 50 ms),
rear (the side, low-passed at 7 kHz, 12 ms late, two all-passes of 5.3 and 7.9 ms, the right inverted);
part none is bit-exact; a change crossfades over 20 ms. `ChainParams::upmix`, saved with each member and
in scenes. Roles front_left, front_right, front_centre, rear_left, rear_right (read back from matrix,
crossover and upmix, like the others); layouts 3.0, 3.1, 5.0, 5.1 in the group's order, extra outputs
another left-right pair, refused with too few outputs (`min_outputs`); the API takes its choices from the
DSP's lists. Web: the four layouts in the layout card (disabled with too few outputs) and a plan of where
each output stands for its role (fronts at 30°, rears at 110°, sub ahead to the right). Terminal UI: `r`
cycles every role; the EQ screen draws where the outputs stand. The rears' delay and level for the room
come from calibration and room correction as for any output.
Tests: unit upmix 01 to 05 (bit-exact pass-through; mono only in the centre, fronts and rears under 1%;
unrelated sides leave the centre under 15%; the rears silent for the first 12 ms and their two sides
correlated under 0.5; a part change without a jump), surround_01 (places, extras, every role reads back,
5.1 recognised), surround_02 (API: 5.0 refused with three outputs; 3.0 plays a tone only from the centre,
fronts under 0.01; the place is saved), surround_03 (a scene keeps the places), TUI map, web unit
(positions), browser run (5.1 disabled with three outputs; 3.0 applied and drawn; back to party).
Not verified: on speakers. How the extracted centre and the rears sound has not been listened to.
The browser run showed that the notices after two quick actions can lie over a button for a few seconds;
the test now clicks through the page, and the notices are left as they are.

### Part 3, P25: AirPlay and Spotify Connect receivers
Built: nothing new in the audio path: shairport-sync, spotifyd or librespot, installed by the owner, play
into the HuygenSync sink the daemon already captures; the daemon never starts, stops or changes them.
`packaging/receivers/` (installed under the docs): `shairport-sync.conf` (PulseAudio backend to the
"HuygenSync" sink, MPRIS and metadata on), `spotifyd.conf`, `librespot.service` (a user unit), a README
with the steps and why Chromecast cannot be offered (Snapcast or DLNA as alternatives). `api::ReceiverMonitor`
and the pure `receiver_states` (installed, routed when its config names the sink, running when its MPRIS
player is on the session bus, playing with artist and title; spotifyd preferred over librespot; bus names
matched with case, dashes and instance suffixes ignored); `backends/mpris` (sd-bus, the user bus, 200 ms
timeouts, read only; built with sd-bus); a fake with a playing AirPlay for the simulated daemon, which never
reads the session bus. `receivers.list` (with the Chromecast note); the doctor's `receiver.*.not_routed`
(warning) and `not_running` (info, with the systemctl command). CLI `receivers`; web Receivers card in
Settings (asks every 5 s while shown).
Tests: unit receivers (sorting, routing, preference, instance names, JSON), doctor findings, API
(receivers.list with and without a monitor), CLI; packaging check (the examples are installed); browser
run (Settings shows what AirPlay plays and that Spotify is not installed).
Written, not verified: the sd-bus MPRIS reader (never run against shairport-sync or spotifyd here; tests do
not touch the session bus) and the example configs (never used with the programs).

### Part 3, P24: lip-sync check with the phone
Built: `calibration/av_sync` (pure): `flash_schedule` (about every 1.5 s, each 0-99 ms later in a cycle,
so a camera does not catch every flash at the same point of its frame), `flash_rises` (found at the
halfway crossing, then timed by the lit block's centroid less half its area, which no exposure time
changes), `click_onsets`, `av_offset` (nearest click within half a period; the mean of the middle half;
at least 10 pairs and a spread under 15 ms). `lipsync.check` (frames and a loudness envelope in, the
offset and a proposed correction out; changes nothing) and `lipsync.set_trim` (-500 to 500 ms, saved as
`[engine] lipsync_trim_ms`, added to what players are told; state `engine.lipsync_trim_ms`). CLI
`lipsync trim MS`, `lipsync check JSON`. Web UI: a Lip-sync card in Tune: on the computer a full-screen
test page (black, a 100 ms white flash with a 2 kHz click on the beat; the click leaves through
HuygenSync, the flash is held back by the figure players are told, as a player would); on a paired phone
over HTTPS "Film the screen" (25 s, camera at up to 60 fps with each frame's capture time, the microphone
without processing timed by the soonest-arriving batch less the delay the browser reports); the result
and "Use it"; ±1 and ±10 ms by hand.
Tests: unit av_sync 01 to 03 (a synthetic camera with half-frame exposure and noise: at 60 fps within
2 ms at every phase and offset tried, with 15% of frames dropped within 3 ms, at 30 fps within 5 ms; too
few flashes, none, or no clicks refused), lipsync API (a check finds 40 ms within 3, changes nothing; the
trim reaches the players and the state; out of range and unordered films refused), config, CLI, web unit
(schedule, brightness, envelope, sample clock), browser run (the test page opens and closes; a nudge
reaches the daemon; a paired phone offers to film).
Not verified: with a phone and a screen. Where a browser does not report its microphone's delay, the
result includes it (tens of ms on some phones); the flash is shown on the refresh nearest its moment,
which can be up to half a frame off.

### Part 3, P23: self-healing sync
Built: `engine::quiet_plan` (two four-second sweeps at 0.03 of full scale, the music not turned down; the
shape-match gate lowered to 0.02, the earliest-peak window narrowed to 6 dB, both sweeps must agree within
1 ms); `CalibrationService::check` (AcousticCalibrator: one output, changes nothing). `api::SelfHeal`
(pure): triggers (codec change, reconnect, three dropouts within 10 s, a reported delay that moved by more
than 2 ms) checked 20 s after the last one; every output once every 20 minutes; one check at a time, the
same output at most every 2 minutes; a result corrects only when valid in both sweeps, within 1 ms of each
other, 20 dB clear of the floor and at least 0.5 ms off, by at most 2 ms a check. Server (`heal.cpp`):
`[group] self_heal` (off by default), `group.configure self_heal`; only outputs playing within 0.5 ms of
where the engine wants them are checked, never during a calibration or in an earphones group; the engine's
own remaining offset is taken off the measured error (its controller leaves about 0.25 ms after a change,
which a check would otherwise correct twice); state `group.self_heal` {enabled, listening, last}; event
`self_heal` (listening on and off, with the outcome). CLI `group heal on|off`, shown in `group list`;
terminal UI `S` on Devices and "◉ mic listening" in the top bar; web UI "Check timing while music plays"
in Devices and a "Microphone listening" badge in the header. Fake source "noise" (seeded, stateless)
stands in for music.
Tests: unit self_heal (settling, one at a time, two-minute spacing, round robin, the trust gates and the
cap), CLI, terminal UI (S, the indicator on and off); sim self_heal 01 to 04 (two speakers of full-scale
noise, about 26 dB over the sweep at the microphone: a 3.83 ms error found within 0.1 ms; a reconnect
checked after it settles and closed over two checks of 2.0 and 1.83 ms to within 0.2 ms, the other
speaker never moved; three speakers, about 27.5 dB: refused and nothing changed; off by default, nothing
listens); browser run (the switch reaches the daemon and back).
Not verified: with speakers and real music. Real music has less energy in the sweep's band than white
noise, so the margin should be larger, but that is not measured.

### Part 3, P22: measure from where you sit
Built: `backends/webaudio/phone_mic`: `MicFeed` (a paired phone's microphone over `/api/mic`: 20 ms blocks of
16-bit 48 kHz mono, each stamped with this computer's time of its first sample as the phone's pings
estimate it; the stamps are fitted to a line by least squares and the samples resampled onto this
computer's clock along it, so the calibrator gets exact 48 kHz with contiguous times, drift corrected and
stamp jitter smoothed; a gap before reading starts again, during reading is an error; a minute at most
waiting) and `PhoneMics` (the newest phone listens; a `CaptureDevice` over it). HTTP transport: `/api/mic`
for a paired phone only (never a guest); binary WebSocket messages accepted on that connection only.
`CalibrationService::calibrate` and `measure_room` take the microphone ("" this computer's, "phone");
the calibrator's mic factory takes it too. `api::anchor_seat`: a phone's figures share one unknown delay
(its input latency and clock-sync error); it is taken from the best-known output (a computer-microphone
measurement, then a delay report), or, with none, the group's average is kept (`anchored` false, so
lip-sync keeps its figure). `calibration.start` and `room.measure` take `mic`: "computer" | "phone"; the
report says `mic`, `anchored`, `anchor`, `shift_ms`. CLI `calibrate --phone`, `room --phone`. Web UI: on
a paired phone over HTTPS, "Measure from here" in the calibration and room cards (microphone with echo
cancellation, noise suppression and automatic gain off; three seconds of listening to match clocks, then
the job; stops when it ends); the report says what it was set against.
Tests: unit phone_mic (block format and limits, a 200 ppm phone 37 ms late resampled within one frame and
1% of the tone, reads contiguous, gaps, waiting and the phone going), seat_anchor (best-known anchor; the
average kept), http_parse (binary only where accepted), CLI; sim seat 01 to 04 (a phone on the sofa 1, 3.5
and 2 m from three speakers, its clock 37 ms off and 80 ppm fast, stamps jittered: offsets at the seat
within 0.15 ms of the truth, anchored to the speaker with a delay report; with nothing known the average
kept and offsets within 0.15 ms; stamps jittered by 3 ms per block: two speakers refused, left unchanged,
none wrong); integration remote_07 (a guest's key refused; a paired phone's blocks reach the
calibrator's device); browser run (a paired phone on HTTPS shows "Measure from here").
Not verified: with any phone's microphone. A phone's real stamp jitter is unknown; at 3 ms per block the
sweeps are refused, not mismeasured.

### Part 3, P21: guests' phones as speakers
Built: `backends/webaudio` (pure C++): `StreamPeer` (one browser: the output thread pushes frames into a
lock-free queue; the web server's thread sends them as numbered blocks, 20 ms of 16-bit 48 kHz stereo,
answers clock pings with this computer's time and keeps the latest play report in a seqlock),
`WebAudioOutput` (an `OutputDevice`: its buffer is the browser's 150 ms jitter buffer plus the engine's
target; what has played comes from the reports, extrapolated at 48 kHz; the jitter buffer and the
browser's output latency are fixed delay, so the engine's loop follows the phone's clock like any
device's), `GuestSpeakers` (a `DeviceProvider`, `guest:<id>`, at most 8; a guest who reconnects takes
over their output, which reopens on the new connection). HTTP transport: `/api/stream`, a WebSocket only
for a `speaker` grant, same origin; audio is collected every 10 ms while a guest streams (the output
threads may not make system calls), at most 256 KiB waiting per phone. `authorise_device` returns a
`DeviceGrant` (id, name, scope). Revoking a device now closes its open connections too
(`RemoteAccess::revision`), for phones and listeners as well as speakers. Daemon: guest speakers exist
while the phone remote is on. Web UI: a speaker guest sees "Play here" (tap to join; an AudioContext at
48 kHz; pings matched by the quickest round trips and their median; each block scheduled by its frame
number from an anchor 150 ms after the first; a report every 250 ms from `getOutputTimestamp`); the
computer's Phone remote card has "Guests' phones as speakers" (a link and a QR code). CLI: `remote invite
speaker [HOURS]` (from P20).
Tests: unit webaudio (block format and clipping, reports and pings checked, generations never mixed, the
output's buffer and timing from reports, limit and reconnect), sim guest_speaker 01 and 02 (a simulated
browser: clock 80 ppm fast with 20+15 ms network jitter: worst 0.53 ms from a wired output; 150 ppm slow
with 30+60 ms jitter and pings 2 ms off: worst 2.48 ms; target 10 ms), integration remote_06 (a speaker
over the listener: a listener's key refused, blocks arrive, pongs, a report reaches the timing, a revoke
closes the stream), remote_access (revision), web unit (clock sync, block parsing, scheduling), browser
run (a speaker link opens "Play here"; after the tap the daemon lists `guest:` as an output).
Not verified: on any phone. The sim's skew is the clock-sync error by construction; what a phone's pings
reach over real Wi-Fi is unknown.

### Part 3, P20: guest scopes and silent disco
Built: `RemoteDevice::scope` ("" a paired phone, `listener:<output id>`, `speaker`) and `expires_at`, kept in
remotes.toml (older files load as phones); `RemoteAccess::invite` (a guest token made on this computer,
up to 48 hours or until revoked; expired guests make room); `api::parse_scope` and `api::grant_allows`: a
listener may read the state and change only their own output (gain, mute, EQ and presets, balance,
hearing profile, test tones), a guest speaker may only read (its stream comes in P21); a scope this build
does not know lets nobody in. `Transport::scope`; the HTTP transport keeps each connection's scope; the
API server refuses what a guest may not do and tells a page who it is (`caller`: listener with `output`,
or speaker). `remote.invite` (this computer only) returns the links (`#guest=<key>`); `remote.status`
lists each device's scope and end; event `remote_changed` with `invited`. CLI `remote invite listener
OUTPUT [HOURS] | speaker [HOURS]`, guests in `remote`. Web UI: a `#guest=` link becomes the page's device
key; a listener sees only "your headphones" (volume, mute, presets, hearing profile; no group volume, no
areas, no group shortcuts); the computer's Phone remote card has "Silent disco" (pick the output, make the
link, a QR code) and lists guests with their scope and end. `onThisComputer` no longer takes HTTPS to mean
the computer (phones use HTTPS now; the Windows app is told by its host name).
Tests: remote_access (guest scope, end, refusals, an unknown stored scope), grants (a listener's own output
only, nothing group-wide; a speaker nothing; a phone everything), config (scope and end stored; an older
file), integration remote_04 (a guest over the listener: own output allowed, group volume and another
output refused, `caller` listener), CLI, web unit (guest key parsing), browser run (a guest link opens
the listener page without the group volume, the key leaves the address bar).
Not verified: with phones. Silent disco itself is the earphones group kind; nothing in the engine changed.

### Part 3, P19: HTTPS on the LAN
Built: `backends/tls` (Mbed TLS): `make_authority` (EC P-256, ten years), `issue_server` (397 days, the
computer's private IPv4 addresses and `<hostname>.local`, serverAuth), `inspect` (dates, names, SHA-256
fingerprint), `needs_reissue` (30 days before the end, or other addresses), `mobileconfig` (an iOS profile
installing the authority as a root), `LocalAuthority` (files in the config directory's `tls/`, keys 0600,
written whole and renamed; the authority is kept, the server certificate issued again when needed), and
`TlsServer`/`TlsSession` on the transport's non-blocking sockets (TLS 1.2 and 1.3). The phone listener
tells TLS from plain HTTP by the first byte on one port: TLS gets the page, the API and pairing (Origin
`https://`, CSP `wss://`); plain HTTP gets only the setup page (steps for iPhone and Android, the
fingerprint, a link to the HTTPS address), `/authority.crt` and `/huysync.mobileconfig`. `[api]
remote_tls = true` by default; when the authority cannot be set up the remote stays plain HTTP and the log
says why. `remote.status` gives `https`, `setup_urls` and `fingerprint`; the web UI's Phone remote card
shows a QR code of the setup page and the fingerprint; `huysyncctl remote` prints them. CLAUDE.md lists
the network behaviour the owner approved for part 3.
Tests: tls_test (the authority, the server certificate and its names, reissue rules, files and key
modes, a full TLS handshake and data both ways with a client trusting the authority, a wrong name
refused, the profile), integration remote_05 (on 127.0.0.1: plain HTTP gets the setup page, certificate
and profile and not the pairing endpoint; HTTPS gets the page with a wss CSP; a client trusting another
authority is refused), CLI rendering. The test clients ignore only certificate dates (the real clock is
not a test's).
Not verified: with a phone (Android's and iOS's own steps to trust an authority). The certificate is made
at the daemon's start: if the computer's address changes while it runs, phones see a warning until a
restart.

### Part 3, P18: shortcuts and quick controls
Built: `api::ShortcutTable` (`include/huysync/api/shortcuts.hpp`): named actions (night, loudness, sleep,
dialogue, mono; in the web UI also volume up and down and next and previous scene) with a key per
interface, keys an interface keeps for itself refused, clashes refused naming the other action; stored in
`[shortcuts]` (`web_<action>`, `tui_<action>`); `shortcuts.get`, `shortcuts.set`, `shortcuts.reset`, event
`shortcuts_changed`. Terminal UI: asks at the start and on the event, a changed key works and the old one
does nothing, the help line shows the keys. Web UI: the keys work in every window; Settings, Keyboard
shortcuts: press a key to change one, reset. CLI `shortcuts`, `shortcuts set|reset`. `system.web_url`
(this computer only; refused to a paired phone) and `huysyncctl web`. `huysync-tray` (apps/huysync-tray): a
client of the daemon's socket like huysyncctl, with a pure, tested model (what MPRIS and the menu show,
what each click sends) and an sd-bus part: MPRIS2 (`org.mpris.MediaPlayer2.huysync`; play/pause mutes and
unmutes the group, next/previous scenes, volume), a StatusNotifierItem with a dbusmenu (open the web UI
through the desktop portal, mute, night mode, clearer dialogue, next scene, sleep, quit), reconnecting when
the daemon comes back; installed with an XDG autostart entry. The Windows app's tray menu is drawn from the
same model, from the telemetry its page already receives; its requests' replies are kept from the page.
Tests: shortcuts_test (defaults, moves, refusals, stored form, clashes keep the default), API (get, set,
refused, reset, event), config, CLI, terminal UI (a moved key, an unusable one ignored, asked again on the
event), tray_model_test (playing, paused as mute, stopped; volume capped for MPRIS; scenes wrap; menu
toggles and the sleep steps; disabled while away).
Not verified: the bus part and the Windows menu, on any desktop. Next scene in the Windows menu stays
disabled (the shell does not ask for the scene list).

### Part 3, P17: hearing and dialogue
Built: `dsp::VoiceProcessor` (`include/huysync/dsp/voice.hpp`) on the ingest thread after the loudness
normaliser: clearer dialogue (mid/side; a presence lift at 2.5 kHz on the mid, up to +6 dB, and the side
lowered up to -6 dB, by `amount`) and a mono downmix; it glides, allocates nothing and is bit-exact when
off. `Engine::set_voice/voice`. `dsp::hearing_eq`: 3 to 8 frequencies with the quietest level heard become
an EQ relative to the best one, half the difference, 12 dB at most (peaking an octave wide, a high shelf
at 6 kHz and above). A per-output hearing EQ stage in the output chain after the output's own EQ
(`ChainParams::hearing`), remembered with the output. Probes take an ear mask (left, right, both), so test
tones play one ear at a time. API: `group.set_voice`, `hearing.tone`, `hearing.save`, `hearing.list`,
`output.set_hearing`; `state.get` and telemetry carry `group.voice`, outputs carry `hearing`; profiles in
the state store's `hearing` directory. CLI: `voice ...`, `hearing tone|save|list`, `output hearing`;
terminal UI: `D` dialogue and `M` mono on the dashboard, the rest from `:`; web UI: a Dialogue card and a
step-by-step hearing check (louder by 5 dB until heard, six frequencies, save, use on an output) in Sound.
Tests: voice (bit-exact off, presence +6 dB, sides -6 dB, low centre untouched, mono), no allocation (voice
and the chain with a hearing EQ), hearing_eq (relative boosts, cap, shelf, rejects), API (voice in state;
save, list, apply, kept with the member, off, unknown profile, tones in one ear that finish), CLI, terminal.
Not verified: by ear. The presence and side amounts are reasonable starting points, not tuned on real mixes.
Not done: removing a hearing profile (the store has no remove; saving under the same name replaces it).

### Part 3, P16: battery-aware groups
Built: `api::BatteryWatch` (`include/huysync/api/battery_watch.hpp`): levels warn 20 %, low 10 %, leave 5 %,
charged at 30 %, each reported once, with 3 % hysteresis on the way back; time left from the whole current
discharge once it spans five minutes and two values (Bluetooth speakers report coarsely), reset by
charging. `[group] battery_warn / battery_low / battery_leave / battery_rejoin` (leave 0: never),
validated in order. `tick_battery` on the zone's tick: event `battery` with the daemon's own words
(`text`); at leave the speaker fades over 3 s (even steps in dB) and leaves the group, only when another
output keeps playing; what is remembered for its return keeps its own volume; at charged it joins again
(when auto-join is on). Taking it out by hand cancels the return. Members and telemetry carry
`battery_level` and `battery_minutes_left`. Terminal UI: the event's words on any screen; web UI: a warning
notice (a new tone) and "about N min" next to the battery; CLI: "12% (41 min)" in group lists.
Tests: battery_watch_test (levels and hysteresis, leave and charged once, ignored readings, time left and
charging, thresholds), API (warn, low, leave, fade, removal, rejoin with its own volume; alone it is never
faded), config, CLI and terminal UI.
Not verified: speakers' real battery reporting (some report only 4 levels; the time left then waits).

### Part 3, P15: automatic codec choice (plan approved 2026-11-21)
Built: `LatencyDatabase` keyed by codec (`lookup(id, codec)`, `record(id, codec, ...)`; a record for the
asked codec beats one stored without a codec); `codec_of` and `seed_from_database` in the API; after a
switch the old codec's measured delay is dropped and the new codec's is used when it was measured before
(event `codec_changed` with `latency_ms`), otherwise measured again or asked for, as in P14.
`api::plan_codecs` and `api::CodecGovernor` (`include/huysync/api/codec_governor.hpp`): best codec each
speaker offers; a weak (under -75 dBm) or struggling link held to AAC or SBC; the group fitted into an
airtime budget (1200 kbit/s) by stepping the costliest speaker down; switches only when the group's
Bluetooth members change, or when one has been poor for 60 s (then only to a cheaper codec), never during
a calibration, at most once per speaker per 10 minutes. `[group] codec_policy = "fixed" | "auto"`,
`group.configure codec_policy`, in `state.get` and the group summary; `device.list` gives the governor's
`codec_reason`. Switching moved to `core/api/codecs.cpp` (`start_codec_switch`, `tick_codecs` on the
zone's tick). CLI `group codecs auto|fixed`; terminal UI Devices `C` and a codecs line with the reason;
web UI Devices "Choose codecs automatically" and the reason under each codec.
Tests: codec_governor_test (best offered, budget fitting, weak and struggling links, nothing to choose;
governor: no change no switch, calibration blocks, rate limit, struggle timing, switched clears it), API
(policy auto switches on join with a reason event and then stays still; a codec measured before keeps its
delay after switching away and back), config round trip and an invalid policy, CLI parsing and
rendering, terminal `C` with a refusal put back.
Not verified: the bitrates and the 1200 kbit/s budget are typical A2DP figures, not measurements; the
owner's speakers will say whether the budget is right.

### Part 2, P14: Bluetooth codec choice (owner's request 2026-11-21)
Built: `BluetoothDevice::codec / codec_name / codecs` and `BluetoothManager::select_codec` (default:
unsupported, so Windows, where the system chooses, says so), `BluetoothOp::kSelectCodec`,
`device::codec_from_string`. The BlueZ manager also talks to BlueALSA on the same bus: `Manager1.GetPCMs`
for each speaker's playback PCM and codec, `PCM1.GetCodecs` for what can be chosen, `PCM1.SelectCodec`
to switch; it follows `PCMAdded`/`PCMRemoved`, a `Codec` property change and BlueALSA starting or stopping
(`NameOwnerChanged`). Pure parsing in `bluez_logic` (playback PCMs only, codec lists in three shapes,
names matched without case, at most 32 names of 32 bytes). `device.set_codec` is real: checks the speaker
is connected and offers the codec, returns a job; on success the output reopens at once and, when the
group measures by itself, is measured again (event `codec_changed` with `job`), otherwise the event says
to measure it (`measure`). `device.list` shows `codec` and `codecs` on outputs and Bluetooth devices.
CLI: a CODEC column ("sbc (aac ldac)"); `huysyncctl codec ID NAME` as before. Terminal UI, Devices: a codec
column ("sbc +2") and `v` for the next codec the speaker offers, with what happens next in the status
line. Web UI (and the Windows app and the phone remote, which show it): a codec choice per output in
Devices and a note after a switch. `check_parity.py` no longer exempts `device.set_codec`.
Tests: bluez_logic (PCMs from a recorded GetPCMs reply, codec list shapes and floods, name mapping,
codec state on devices and cleared again), API (list shows codecs; switch, same codec, not offered with
the offered list, bare address, no choice, refused by the speaker, not connected; measure hint),
terminal (v sends the next codec, unknown names dropped, event message, no choice), CLI rendering
(control characters stripped).
Not verified: any real switch. It needs BlueALSA 4 or later; aptX and LDAC appear only when BlueALSA was
built with libopenaptx and libldac. Whether a switch while playing needs the PCM closed first is not
known from here: the output is reopened either way (the engine's lost-output path, then `retry_output`).

### Part 2, P10: phone remote (approved by the owner 2026-11-19)
Built: `api::RemoteAccess` (one-time 8-character codes from a 32-letter alphabet, 5 minutes, once,
cancelled after 5 wrong tries; 256-bit device tokens; SHA-256 digests only stored; revoke; 32 devices at
most), `util::sha256`, `config::TomlRemoteStore` (remotes.toml), `Transport::restricted` and
`api::restricted_method` (a paired device may not stop the daemon, change the configuration, take or give
back outputs, pair or revoke, remove a zone), `remote.status` (with `caller`), `remote.pair`,
`remote.revoke`, event `remote_changed`; the web server's second listener (private peers only, Host and
Origin of this machine's address, device tokens only, POST /api/pair); `huysyncd --remote [PORT]`,
`--remote-bind`, `[api] remote / remote_port`; `huysyncctl remote | remote pair | remote revoke ID`; the
web UI's Phone remote card (QR code with qrcode-generator, MIT; code, addresses, countdown, paired
devices, revoke), pairing from `#pair=CODE` or a typed code, the device token kept in localStorage, the
computer-only controls hidden on a phone, a phone layout (areas in one scrolling row, appearance in
Settings).
Found and fixed: replying to a refused request from inside a transport's delivery deadlocked (the HTTP
server delivers one-shot requests while holding its lock); refusals and "no such zone" now reply from the
main zone's executor. The same latent deadlock was in the "no such zone" path since P11.
Found by the P10 gate under load: the daemon's fake room recorded silence while a fake output's thread ran
late (an output's sound log only grows when its thread calls the device), so the scripted calibration
failed once in 14 gates. `FakeOutput::settled_until()` now says how far the log is final, and the daemon's
`FakeMic` (`wait_for_outputs`) records no further: a late thread delays the recording instead. Test
`fake_room_01_...`; the daemon test passed 3 of 3 with every core busy (it had passed alone before).
Tests: remote_access_test (pairing once, digest stored, restart, revoke; expiry, guessing ends pairing,
replacing codes; the restricted methods), sha256 vectors, http integration remote_04 (listener on
loopback: page served, API refused without a device token, session token refused, wrong code refused,
right code once, token works, engine.shutdown and remote.pair refused, foreign Origin refused, revoked
token refused), CLI parsing and rendering, web unit tests (code in the address, device name, pairing
results), browser run (pair a second page from the QR card's code, its own persistent token, sees the
group, cannot stop the daemon, is not shown computer-only controls, revoked is shut out). Tests keep the
phone listener on 127.0.0.1 (--remote-bind), as CLAUDE.md asks.
Not done: encryption (plain HTTP on the home network; a self-signed certificate would be refused by
phones' browsers). Never run with a real phone.
For the owner to try: `huysyncd --remote --http`, open the web UI, Settings, Phone remote, Pair a phone,
scan the QR code with the phone (same Wi-Fi).

## Decisions
- U18: the picture follows the sound on this computer's player (the daemon knows the media time heard to a
  sample); the sound follows the picture on a TV (it plays by its own clock and cannot be steered finely).
- U18: TVs get the original file (byte ranges, muted on the TV), not a re-encode: no GPU encoder is
  assumed, and most TVs decode more than a browser does.
- U17: the file to play is picked by the desktop's own file chooser (xdg-desktop-portal), not by uploading
  it from the browser: the daemon needs a path it can read, and the portal is the dialog people know.
- U17: the main zone starts with loopback by default (`[group] start_source`), so the desktop always has
  the HuygenSync sink to play into; the sink carries the zone's name.
- U17: another zone's source is named from its stream name (`loopback:`, `capture:`, `network:`), not read
  from that zone's context: zone.list runs on the main zone's thread.
- U17: deferred replies over a reply-shaped job: a handler takes its reply (CallContext::defer) and answers
  later with the request's id, because every client already matches replies by id; nothing in any transport
  or client changed.
- U17: a DeviceOpener per zone (one thread, in order) rather than the job queue: a calibration job can run
  for seconds, and an add must not wait behind it. Opens are one at a time, not parallel: one adapter's
  Bluetooth links open one at a time anyway.
- U17: the engine's output is still built on the control thread (it reads the group's gain, equaliser and
  compressor, the control thread's to read); only open() moves.
- U17: at start-up the known outputs still join at once (before the first client sees the state); hot-plug
  and group.configure join off the control thread.
- U17: the manual is an element tree drawn through an allowlist, not HTML: the web UI's rule (no
  innerHTML, a test enforces it) stays without exception.
- U17: the bundle stays one file (the daemon serves three): the manual adds 33 kB gzipped (app.js 542 kB,
  166 kB gzipped); Vite's size note stays rather than raising its limit.
- U17: Settings' sections live in the app sidebar (one column of navigation); the page strip remains for the
  icon rail and a closed sidebar.
- U14: View Transitions were tried for page changes and dropped: while one waits for its first frame the browser holds back rendering and input, which froze the page in a headless browser (and would in any window not drawing frames). The same motion is plain CSS: the page rises in as it mounts, a pill slides behind the sidebar's items.
- U14: detents on sliders catch a dragging pointer only, so an arrow key always moves by its step (a 0 dB detent had swallowed 0.5 dB key steps).
- U14: on touch screens (`pointer: coarse`) controls are 40 px and main buttons 44 px; the mouse layout keeps its density.
- U12: at takeover every output level left at the bottom of its range is raised (loudspeakers to 0 dB, headphones and master to 80 %), not only Headphone: with independent headphones PipeWire had left "Speaker" at 0 % and the speakers played silence (owner's report, 2026-11-24). Recorded first, put back on release.
- U12: AAC through fdk-aac is accepted by the owner (2026-11-24): a system library BlueALSA links, built by scripts/install_bluealsa.sh; libhuysync links none of the codec libraries.
- U12: whether a jack can be split is worked out from the codec's own wiring (pins, mixers, selectors, DACs), never from vendor or model names, so any HDA codec the generic driver handles gets the same answer.
- U11: a silent headphone level is raised to 80 % of its range (only if at or under 10 %), because the sound server zeroes the inactive path and nothing else would restore it; the group volume still governs the level digitally.
- U11: the desktop's mute shows as group volume 0 (no separate mute state), the simplest mapping that keeps every interface in agreement.
- U3: Mona Sans and JetBrains Mono (SIL OFL 1.1; the owner approved them on 2026-11-22, an exception to
  CLAUDE.md's licence list for these two fonts) are inlined into style.css, Latin only (138 kB of woff2),
  because the daemon serves three files; the CSP gains `font-src 'self' data:` and nothing else; the
  licence text is installed beside the bundle (fonts-LICENSE.txt). npm packages @fontsource-variable/
  mona-sans and jetbrains-mono 5.3.0, installed with --ignore-scripts.
- P27: the bridge is an API transport with a restricted client, so Home Assistant can do no more than a
  paired phone, and every command goes through the same validation as any other client's.
- P27: the broker password lives in its own owner-only file, never in the configuration TOML, which is
  shown by config.get.
- P26: a time-domain upmix (correlation-scaled mid, delayed decorrelated side) rather than a frequency-domain
  one: no FFT on the output threads, a few operations per sample, and nothing to tune per room.
- P26: the existing mono "centre" role (party) keeps its meaning; surround gets its own front_centre.
- P25: receivers are looked at only when a client asks (`receivers.list`, the doctor), not watched: the
  daemon keeps no session-bus connection open for them.
- P24: the phone sends each frame's brightness and a 2 ms loudness envelope, not the film: a few hundred
  kilobytes instead of tens of megabytes, and the analysis stays in tested C++.
- P24: each flash is timed by its centroid and area rather than by interpolating a threshold crossing,
  which depends on the camera's unknown exposure (2 to 9 ms off in the synthetic films).
- P23: a check corrects by at most 2 ms and only after both sweeps agree: a wrong small step is cheaper than
  a wrong large one, and a real error is closed over a few checks.
- P23: the engine's own remaining offset (its sync controller's dead band) is taken off a check's error, so
  the latency is not corrected for where the controller chose to stop.
- P22: the phone's recording is streamed while the measurement runs (a CaptureDevice), not uploaded after
  it: the existing calibration and room runs measure with it unchanged.
- P22: the phone's samples are resampled onto this computer's clock along a least-squares line through
  their stamps, because the calibration run takes the first time and exact 48 kHz after it.
- P21: 16-bit PCM over the existing WebSocket rather than Opus or WebRTC: no codec dependency, 1.5 Mbit/s
  is nothing on a LAN, and the browser can schedule raw buffers exactly.
- P21: the browser tells what has played (`getOutputTimestamp` on this computer's clock) rather than the
  daemon guessing from what it sent: the engine's loop then treats a phone like any other device.
- P21: the web server collects guest audio every 10 ms while a guest streams instead of being woken by the
  output thread, which may not make system calls.
- P19: Mbed TLS (Apache-2.0, fetched by FetchContent and pinned by hash) rather than OpenSSL as planned:
  OpenSSL's development files are not installed here, Mbed TLS needs nothing installed, so HTTPS is built
  and tested in the gate instead of being "written, not verified".
- P19: Mbed TLS is built with its self tests off and its own locking on (cmake/mbedtls_user_config.h):
  ThreadSanitizer found the self tests' global counters raced between two TLS threads, and the PSA key
  store is shared by every session.
- P19: TLS and plain HTTP on one port, told apart by the first byte, so a phone that does not trust the
  authority yet still reaches the setup page at the same address.
- P15: a manual codec choice while the policy is auto stands for the governor's 10 minutes and may then be
  changed when the group changes, rather than switching the policy off behind the user's back.
- P15: the governor acts on the zone's tick from the control thread and asks the same switch a client
  does; a refused switch waits out the same 10 minutes instead of being retried at once.
- P14: codec choice lives in `BluetoothManager` (as the architecture's interface sketch had it) and the
  BlueZ manager talks to BlueALSA itself, on its bus thread, rather than a second D-Bus connection in the
  BlueALSA backend: one event loop, one parser.
- P14: after a switch the speaker is measured again only when the group measures by itself; otherwise the
  UIs say to. A codec changes the delay by tens of milliseconds, so keeping the old figure silently would
  leave the group audibly out of sync.
- P10: the fake room waits for the fake outputs' logs (opt-in, the daemon only) rather than the outputs
  logging ahead of their threads: deterministic tests step outputs before reading and stay unchanged.
- P10: a separate listener for phones rather than opening the computer's: its rules (who, which Host and
  Origin, which tokens, which methods) cannot loosen the computer's own.
- P10: device tokens are stored as SHA-256 digests; the phone keeps its token in localStorage (it must
  survive a browser restart), the computer's session token stays in sessionStorage.
- P10: plain HTTP on the local network, said so in the man page and here; TLS with a self-signed
  certificate would make every phone browser refuse or warn.
- P13: HuygenSync's own small component kit replaces Astryx: heavy theming (wallpaper, glass, material,
  every state colour per theme) does not fit a design system with one neutral theme, and the kit is ten
  components on native elements.
- P13: the theme choice is kept in the browser (localStorage), per viewer, not in the daemon: two people
  may like different themes; nothing breaks without it.
- P13: the fonts in the design (Onest, JetBrains Mono) are not bundled: they are under the SIL Open Font
  Licence, which CLAUDE.md's list does not name. The page names them first and falls back to the system's
  fonts. See Needs a human.
- P12: the terminal UI reaches CLI-only functions through a command line using the CLI's parser rather
  than a screen per function: one grammar, already tested, nothing to keep in step; screens were added
  where watching matters (calibration and room jobs, health, ownership, zones).
- P12: the web UI hides the codec choice instead of showing a button that always fails.
- P11: a zone is the whole of what the API used to hold for its one group (a `Zone` object), and the
  server routes between zones; every handler stays as it was and works in every zone.
- P11: the extra zones share main's devices, sources and stores, but auto-join (remembered members) and
  the lip-sync report on the HuygenSync sink stay with main: one system-audio sink, one set of known
  speakers.
- P11: a client hears a zone's events once it has sent that zone a request; a request without a zone is
  main's, so existing clients see what they saw before.
- P9 (owner, 2026-11-18): lip-sync at platform level first, mpv and VLC add-ons as an extra. The add-ons
  read a file the daemon keeps rather than calling `huysyncctl` or the network API: no subprocess, no
  token, nothing a page or another user could reach.
- P9: the lip-sync file lives next to the control socket, so a test daemon (which always passes
  `--socket` in its own directory) never touches the real daemon's file.
- P9: the mixer is a source kind built by the source factory, not an API object: the sources module
  depends on the API, so the API reaches a playing mix only through `SourceFactory::set_mix_gain`.
- P9: every source of a mix must run at 48 kHz; resampling each one inside the mix is left for later.
- P8: the Windows app shows the web bundle from a WebView2 virtual host and reaches the service through
  WebView2's message channel and the existing named pipe, rather than porting the HTTP server to
  Windows: no network port on Windows at all, and the page needs only a second socket-shaped transport.
- P8: ownership problems keep their wording; doctor classifies them by the words the coordinator uses,
  and a test drives the real coordinator over the fake desktop so the two cannot drift apart unseen.
- P7: Astryx over Radix + Tailwind: MIT, works offline (pre-built CSS, no build plugin), React 19. It is a
  beta (0.7.16); the version is pinned in the lockfile.
- P7: the built bundle is committed so users and packagers need no Node; the gate rebuilds it, so a
  commit made after a green gate carries a bundle that matches its sources.
- P7: TypeScript is held at 6.0 because typescript-eslint does not support 7 yet.
- P7: the daemon's content security policy stays strict (no 'unsafe-inline'); the one inline style
  Astryx makes is moved into the stylesheet at build time instead.
- P6: room correction replaces each output's own equaliser rather than adding to it: the measurement is
  of the bare speaker (the probe bypasses the chain), so the proposal is the whole correction. The user's
  own changes go in the group equaliser, which stays.
- P6: levels are matched by turning louder speakers down, never up: no speaker is pushed into its limiter.
- P6: the room view in `huysyncctl ui` is not built; `huysyncctl room show` prints the figures and the web
  UI (P7) draws the before and after curves.
- P5: the compressor is one setting for the whole group (each output runs its own detector on what it
  plays); per-output compressors were not asked for and would make night mode harder to switch.
- P5: loudness normalisation runs once, on the source, before the timeline: every output gets the same
  gain, and it costs one K-weighting filter instead of one per output.
- P5: scenes do not change membership and profiles do not hold dynamics: a scene is "how it sounds", a
  profile "who plays". Dynamics and loudness are not in the config file either; a restart starts with
  them off. Kept in scenes instead.
- P5: the sleep timer stops the source rather than muting, and puts the volume back, so the next play is
  not silent.
- P4: an output that joins by itself is not measured with the microphone: it had its latency before, and
  a sweep would interrupt the music.
- P4: the list of known outputs is replaced by a loaded profile's members, and `group.remove` forgets one:
  what the user did last decides who comes back.
- P4: health thresholds: poor when away, reconnected twice, or six underruns plus resyncs in a minute; fair
  for anything less than that but more than nothing. Chosen, not measured; adjust after real use.
- P4: a change of the group latency makes every output jump at a common timeline position instead of
  leaving it to each controller (see the P4 entry above). The jump is audible as a short skip, once, when
  a slower output joins or the slowest one leaves.
- P3: filters run in double precision (a 20 Hz biquad at 48 kHz is too noisy in float).
- P3: the crossover is Linkwitz-Riley of order 4 or 8 only (24 or 48 dB/octave): those are the ones whose
  low and high parts sum flat.
- P3: roles and layouts are not stored. A role is the name of a matrix-and-crossover combination and is
  recognised from the parameters, like routes in P2; anything else reads `custom`.
- P3: equaliser bypass is for comparing: it is not saved in profiles, and a bypass set in `ui` ends when
  the interface closes.
- P3: `group.set_layout` with a sub and no `sub` given takes the last output of the group.
- P3: the EQ screen computes the curve itself from the same `dsp` functions the daemon uses, so it follows
  a held key without a round trip; `output.response` gives other clients the same numbers.
- P3: on the EQ screen the arrows belong to the bands (left/right choose, up/down gain) and `j`/`k` choose
  the output.
- P2: FTXUI v6.1.9 (MIT) for `huysyncctl ui`, fetched, static, in `huysyncctl` only, install rules off;
  `HUYSYNC_TUI=OFF` or a failed fetch leaves `ui` saying it is not in this build. `tune` keeps its own
  renderer and stays as a command.
- P2: the interface is laid out for 80 columns (78 inside the frame); narrower terminals squeeze it.
- P2: solo is for the moment: not saved in profiles, and a solo set in `ui` is undone when it closes.
- P2: values changed with a held key are sent at most every 60 ms, and telemetry older than an own change
  is ignored for 400 ms, so a slider does not jump back while it is dragged.
- P2: `ui` takes SIGINT, SIGTERM, SIGHUP and SIGQUIT off the process through a signalfd and leaves in
  order (terminal restored, solos undone, exit 0); FTXUI's own handlers do not cover SIGHUP and SIGQUIT.
- P2: the spectrum is computed outside the output threads, only while a subscriber asked for it.
- P2: `core/engine/engine.cpp` is 538 lines (508 before P2), `ui_model.cpp` 424: over the ~400 guide; the
  engine file is split when P4 (hot-plug) reworks the output lifecycle.
- P1: the state event is a JSON merge patch computed by comparing the whole state after each piece of work,
  not an event written by each handler: a handler cannot forget one, and changes the engine makes by itself
  are covered. Cost: one state build per tick on the control thread (a few small JSON objects).
- P1: the entitlement check comes before validation and is keyed by the method's area (`output`, `group`,
  ...); finer keys can be added to `MethodSpec` when there is something to sell.
- P1: `source.kind` in the state is what `source.select` last chose; a source set another way shows its
  name with an empty kind.
- P1: the old events (`group_changed`, `source_changed`, ...) stay; the web page and `tune` still use them.
- part 2 (owner, 2026-11-14): no accounts, cloud or licence checks; one `Entitlements` seam. Audio control
  and the TUI before the web and Windows UIs. Commit per green gate on `feat/pN-<name>`; merge after the
  owner's test; no push. Web UI on React with Astryx "or some nice framework".
- part 2: the Windows UI becomes a WebView2 shell around the web UI instead of a separate WinUI 3 app, so
  there is one interface to design and test and the Windows-only code stays thin.
- part 2: the terminal UI uses FTXUI (MIT) through FetchContent; models and renderers stay pure. Node is
  already on this machine (v25.9 through nvm), so the owner has nothing to install for P7.
- gate: the `integration_daemon` tests now run one at a time (`RUN_SERIAL`). They run a real daemon in real
  time; under TSan, in parallel with other tests and with the owner's live daemon and a browser running,
  "a scripted session" failed twice (calibration: "the arrival does not look like the sweep") and passed
  alone twice. No assertion or threshold was changed.
- by-ear tuning (owner's request, 2026-11-14: two earbuds were about half a second apart, both with no
  known downstream latency): `huysyncctl tune`, a raw-mode terminal screen written with plain escape
  sequences (no curses dependency). Model and frame renderer are pure and unit-tested (`tune_01`..`06`);
  `terminal.cpp` is the only part that touches the terminal and is not covered by a test. It sets
  `output.set_latency`, at most one request per 120 ms. New `click` source to tune against. The proof of
  concept could not be read for inspiration (the repository answered 404), so the screen is a new design.
  Run end to end against the fake daemon in a pseudo-terminal; not yet used on real earbuds.
- one daemon per state directory: an exclusive `flock` on `<state>/huysyncd.lock`, taken before the takeover
  and held until after the release; `huysyncd --release` takes it too. The socket check came after the
  takeover, so a daemon started while another was still releasing could work on the same takeover record
  (seen in the owner's runs of 2026-11-14: a second daemon found the card held by the first, took Bluetooth,
  failed on the socket, and on exit stopped BlueALSA under the first daemon).
- third hardware run (2026-11-14): the daemon started but did not take over ("outputs: with the desktop").
  A record from the earlier run held "reconnect speaker 28:04:C6:68:87:A1"; the earbuds were off, the
  reconnect failed (`br-connection-page-timeout`), the record stayed, and the rule "restore before taking
  over" then refused every takeover. Now a speaker that does not reconnect at release is reported and
  dropped from the record (test `ownership_21`). The start-up log no longer says "took over" when it did not.
- mixer (2026-11-14, owner approved the rule change): step 3 of the takeover, last, only on cards that were
  reserved. Targets: playback switches on, capture switch on, capture volume 60 % of its range (maximum gain
  clipped the calibration recording), boosts at minimum; playback volumes untouched. What was found is
  stored in the journal entry (`prepare_mixer`, detail up to 4096 bytes) and written back at release. A
  mixer that cannot be set is a reported problem, not a failed takeover.
- group kind: one setting for the daemon's group (`[group] kind`), `speakers` or `earphones`, not a second
  group object: the daemon has one group. The owner asked for earphones as a first-class kind and did not
  say which microphone functions they want, so the kind only decides how latencies are found: an earphones
  group is never measured with room sweeps. The kind is set by hand; it is not guessed from the device.
- automatic calibration: after `group.add`, one whole-group run is started unless it is switched off, no
  calibrator exists, the kind is earphones, a latency was given, the output already has a measured latency,
  the caller passed `calibrate: false`, or the output is alone in the group (nothing to be in sync with;
  the run starts when the second one joins). A run still queued is shared rather than repeated.
- sync level: spread of `sync_error_ms` over the playing outputs; 5 ms tight, 10 ms the target (the owner's
  "under 5-10 ms per group"). It is an electrical figure, so it is always shown with its basis (measured /
  reported / assumed, weakest output wins) rather than presented as what is heard.
- second hardware run (2026-11-14): with three outputs every output flapped locked/degraded (wired output
  28 resyncs, trims at +/-5000 ppm, group latency moving 480-830 ms). Cause: a BlueALSA PCM reports its
  codec and transport delay with milliseconds of noise; the output thread took it as sync error and the
  engine adopted every change over 5 ms into the group latency. Fix: the output thread averages the fixed
  delay (about 1 s; a step over 20 ms is followed at once) and the engine re-adopts it only past 20 ms.
  Regression test `hw_run_01_noisy_bluetooth_delay_does_not_move_the_group`. Tested against the fake only;
  the owner had not yet rerun on speakers when this was written.
- `huysyncctl ... --wait` gave up after one reply timeout (10 s) without a job event, so a long calibration
  failed in the CLI while the daemon was still working (seen once in the gate under load, tsan). It now
  asks the daemon for its status on a quiet timeout and keeps waiting while it answers. Test added to the
  daemon integration test (fails without the fix).
- file sources take `loop=true` (owner's request): `LoopSource` reopens the file at each end, because
  `AudioSource` has no rewind; chosen over adding a seek to the interface (smaller, works for every decoder).
- system audio is the existing `loopback` source (the "HuygenSync" PipeWire sink); not yet run on the
  owner's desktop under takeover.
- first hardware run (2026-11-14, owner's laptop): takeover succeeded on the real desktop (card 0, WirePlumber
  Bluetooth monitor, bluealsa.service, two earbuds). Two bugs found and fixed, fixes covered by unit tests only,
  not yet re-run on speakers: (1) ALSA output refused mono devices; the owner's BlueALSA override forces mono;
  the output now downmixes. (2) calibration microphone opened ALSA "default" (PipeWire, which has lost the
  card) and the drop check trusted jittery per-chunk timestamps; the daemon now opens the card's own capture
  device when it holds the cards, and capture chunks go on a continuous timeline (break = overrun or >50 ms).
- hardware test: HUYSYNC_HW_OUTPUTS is separated by ';' because ALSA ids contain commas.
- Redesign 2-4: done as one commit because deleting the PipeWire output (4) and selecting backends (2) touch
  the same composition root as ownership (3).
- Redesign 4: `TimingSnapshot::frames_fixed` is kept (the plan said to remove it). The BlueALSA delay is
  downstream delay of exactly that kind and the spin guard depends on it; removing it would re-open the bug
  that killed the daemon. Revisit after step 1 shows what the BlueALSA plugin reports.
- Redesign 2: `BluetoothDevice::audio_sink` (from the A2DP sink UUID) decides what the BlueALSA provider
  lists, so a connected keyboard or mouse is never offered as a speaker.
- Redesign 3: both unit names, `bluealsa.service` and `bluez-alsa.service`, are tried; distributions differ.
  This machine has `bluealsa.service`.
- Redesign 3: with `--backend fake` ownership is simulated in memory (fake desktop, in-memory store), so the
  simulated daemon can never write a journal or a WirePlumber file.
- Redesign 3: `--capture-device` added because "default" may be a PipeWire PCM that behaves differently once
  the cards are reserved; the owner can name a `hw:` device.
- Redesign 3: the systemd unit got `ReadWritePaths=%E %S` so the daemon can write its WirePlumber file and
  state under the unit's sandbox. Not verified under systemd.
- Redesign 5: `ownership.release` empties the group first (on the control thread), then gives the outputs
  back: an output that is still open would keep its card or speaker busy and the desktop could not have it.
- Redesign 5: `to_string(OwnershipState)` lives in the device module, next to the type, so the API does not
  have to link the ownership implementation.
- Redesign 5: the fake Bluetooth manager completes requests at once in the simulated daemon
  (`set_immediate`); tests that step it by hand are unchanged.
- Redesign 5: the browser gives no reason when a WebSocket is refused, so the page cannot tell "daemon not
  running" from "token refused"; when the socket closes before it opened, the message names both and retries
  more slowly.
- Redesign 6: the polkit rule is shipped as documentation (`share/doc/huysync/`), not installed into
  `/etc`: a package that silently grants a systemd permission is the owner's call, not the build's.
- Redesign: the owner went to sleep without answering the three approvals (run the takeover here, connect
  to and play on the speakers, leave the speakers on). No answer is not approval: the takeover, the real
  daemon and every hardware test were left unrun.
- Redesign (2026-11-13, owner's decision): no sound server in the output path. Bluetooth through BlueALSA,
  wired through ALSA `hw:`, PipeWire as input only, PipeWire output backend deleted. The daemon takes the
  devices over on start and restores them on stop. This reverses the architecture's "PipeWire first" table,
  which I had followed without doing the M0 measurement it asked for. The daemon as its own A2DP endpoint is
  a later optional stage.
- Redesign: pushing is now owner-initiated only (`CLAUDE.md` Git section changed to match).
- 1: Lock-free structures store payloads as atomics (ring samples, seqlock words) with release/acquire
  per word instead of fences: GCC rejects atomic_thread_fence under TSan, and this keeps TSan exact.
- 1: Waiter::notify() takes a mutex; it is only used for stop requests and timers, never from RT threads.
- 1: Spsc/Mailbox/SeqLock live in `util`; ring and formats in `timeline`.
- 2: The DLL runs in the output thread (cheap, RT-safe) and publishes its mapping; the sync thread computes
  the error and publishes a *trim* on top of the DLL rate rather than an absolute ratio. Equivalent to the
  architecture's "sync publishes ratios" but the output always uses its freshest rate estimate.
- 2: Sync error is computed for the next frame to be written, so a trim shows up in the next measurement
  with no lag; finding_20 is tested as "no measurement lag + no oscillation" rather than a bandwidth ratio.
- 2: Catch-up authority (0.5 %) applies above 2 ms, normal (0.1 %) between 0.5 and 2 ms; Kp = 1/s.
- 2: In the hold band the integral leaks away (tau 10 s): "ratio returns to the measured device rate".
- 2: DLL lock bandwidth 0.5 Hz (not wider): a 4 Hz lock turned +/-0.5 ms timestamp jitter into rate errors
  of thousands of ppm that the controller then chased (seen in the closed-loop sim).
- 2: A coarse hardware pointer biases the host-side estimate by up to half a pointer step (64 frames ->
  ~0.5 ms measured). This is inherent; calibration absorbs it. Tested and documented, not hidden.
- 3: Resampler ratio = input (timeline) frames per output frame; interpolation is centred so position()
  is exactly the timeline position of the next device frame.
- 3: The libsamplerate adapter lives in backends/samplerate (layering: core may not include external
  library headers). Its position excludes libsamplerate's constant group delay; documented in its header.
- 13 (revised after CI): MSVC builds use /W4 /WX like -Werror elsewhere. C4324 (padding from our
  deliberate alignas(64)) is disabled and _CRT_SECURE_NO_WARNINGS is defined (C4996 on getenv); both were
  the only warnings MSVC reported.
- 13: On Windows, connecting A2DP speakers is left to Windows (they appear as WASAPI endpoints once
  paired); the WinRT manager scans, pairs and forgets.
- 13: The Windows service does not serve the web UI (the HTTP transport is POSIX sockets); the tray app is
  the Windows UI, as in the architecture.
- 12: libhuysync is shipped as static module libraries plus an INTERFACE umbrella target; core modules
  take warning flags as private compile options and private dependencies as BUILD_INTERFACE so the
  exported package carries no build-only targets.
- 12: The package licence field says "TBD": the licence is an open decision in the architecture.
- 11: HTTP/WebSocket is implemented in-house (~600 lines) rather than adding a library: the needs are
  small (localhost, one page, JSON text frames) and every line is covered by tests.
- 11: The session token travels in the URL fragment (never sent in HTTP requests), is moved to
  sessionStorage, and removed from the address bar.
- 11: Transports flush queued replies (bounded, ~1 s) when stopped: under load the reply to "shutdown" was
  lost when the daemon closed the socket first (found by the ASan gate run, exit code 3).
- 10: Signals are blocked first thing in main(), before the logger thread exists (found: SIGTERM was
  delivered to the logger thread and killed the process), and read through a signalfd.
- 10: Calibration waits up to 10 s for its outputs to lock before playing sweeps (found when a script
  calibrated right after adding outputs).
- 10: Job progress events are throttled to 5 % steps (they flooded the log every 20 ms).
- 10: mlockall is not called: with the default RLIMIT_MEMLOCK it fails, and MCL_FUTURE can make later
  allocations fail. All audio buffers are preallocated anyway. Revisit for appliance installs.
- 10: FakeOutput has an opt-in mutex-guarded sound log (shared_log) so the fake-backend daemon's simulated
  microphone can read it from the calibration job thread. Off in every real-time test.
- 9: Backends take the injected Clock for timestamps before a stream runs (ALSA htstamp is 0 then);
  both are CLOCK_MONOTONIC on Linux.
- 9: Test binaries run through `env -u LD_LIBRARY_PATH` (CMake CROSSCOMPILING_EMULATOR): this machine's
  shell exports LD_LIBRARY_PATH to a Nix alsa-lib built against another glibc, which crashed ALSA-linked
  tests. Tests now use the libraries they were linked with.
- 9: The PipeWire output asks PipeWire for the sink's rate and lets it convert other formats; it pins the
  stream to its sink (node.dont-reconnect) because an automatic move would break sync.
- 9: C macros with compound literals (SD_BUS_ERROR_NULL, SPA_POD_BUILDER_INIT) are replaced by C++
  equivalents; Clang rejects them under -Wpedantic.
- 8: Source switching is a 10 ms fade-out then a 10 ms fade-in, not an overlapping crossfade: it is
  click-free (tested) and needs no second source pulled in parallel. Recorded as a simplification.
- 8: The network source declares its format up front and rejects senders with any other format; the
  ingest resampler is built when the source is selected, so the format cannot change per sender.
- 8: FFmpeg (LGPL) lives in huysync_source_ffmpeg, a separate library the daemon links dynamically; it is
  never compiled into libhuysync. Mono files stay mono (ingest duplicates at full level; swr would -3 dB).
- 7: Correlation is whitened by the reference spectrum (sweep deconvolution) instead of plain PHAT on the
  cross-spectrum: PHAT turned a direct path 6 dB below a reflection into ~12 dB below it, out of reach of
  the "earliest within 10 dB" rule (found by the reflection test). Peaks stay as sharp; levels stay linear.
- 7: Added a sweep-match gate (normalised correlation >= 0.2 at the detected arrival): a programme
  transient (the test ramp's wrap) whitened into a 42 dB peak that passed every other gate.
- 7: Calibration measures e = arrival - schedule.sound_time(P) for outputs already steered with their
  current estimate L, so the new latency is L + e; travel to the listening position is included on purpose.
- 7: Orchestration is split by the layering rules: pure DSP in calibration/, the run in engine/, the job
  and apply step in api/. Engine control methods are mutex-serialised so a calibration job may call them.
- 7: calibration.verify is a one-sweep run that reports the remaining error and applies nothing.
- 6: huysync_config depends on huysync_api (it implements the API's ProfileStore, LatencyDatabase and
  ConfigService). No cycle: api does not depend on config.
- 6: Wall-clock timestamps (measured_at) come from an injected util::WallClock, separate from the monotonic
  Clock that drives audio.
- 6: A corrupt config or device database is reported and left on disk; the daemon runs on defaults, and
  the device database can be quarantined (*.corrupt) before new data is written.
- 6: Legacy offsets were relative to the fastest speaker of their session; they are imported with a 50 ms
  stddev and source "imported" and never replace a better record.
- 5: Bluetooth operations return the backend's own job id ("bt-N") and report through events; JobManager
  is for HuygenSync's own long work (calibration). Both appear to clients as "job" events.
- 5: Profile store, latency database and calibration are interfaces in huysync_api's Services; Phase 6/7
  provide implementations and the daemon wires them. Commands without a service answer "unavailable".
- 5: The API keeps an OffsetStore (absolute latency + trim); the engine is given their sum.
- 5: device.set_codec answers "unsupported" until a backend can change codecs.
- 5: Unix socket: chmod 0600 after bind plus a SO_PEERCRED uid check on every accept, instead of umask
  (process-global state).
- 4: The DLL relocks in 0.5 s (not 2 s) after a reset that kept a trusted rate (reconnect, underrun).
- 4: Supervisor doubles the reconnect backoff on every attempt (successful or not) and resets it only once
  the output is Locked again; a device that reopens but keeps stalling backs off to 2 s.
- 4: Priming -> Locked needs 300 ms in Priming, no pending seek and |error| < 40 ms; Locked -> Degraded
  above 5 ms; back below 2 ms. Before its DLL is locked an output only gets gross (> 40 ms) resyncs.
- 4: Initial output position is computed from the schedule at the first timing snapshot, so outputs start
  aligned without a resync.
- 4: Hard resync seeks of more than a quarter ring are done as a reset (muted situations only).
- 4: OutputDevice gained interrupt() (not in the architecture sketch) so stop() never waits for a timeout.
- 4: Real-time check (finding_11) interposes pthread_mutex_lock in its test binary; this cannot run under
  ASan/TSan (they intercept the symbol), so there only allocation counting runs. Recorded as a WARN.
- 4: A Clang debug preset was added to scripts/gate.sh (beyond the four in CLAUDE.md) after Clang caught a
  warning GCC did not.
- 3: Balanced sinc widened from 24 taps/beta 6.5 to 32/8.0 after the SNR test measured 75 dB at drift ratios.
- final: the clean-clone gate must run on disk: /tmp here is a 5.4 GB tmpfs and five build trees (4.2 GB)
  filled it (ar and cpack failed with I/O errors, not code errors). It now runs in build/clean-clone.
- ci: clang-format output differs between major versions, so the version is pinned (21) and the check
  skips with a note rather than failing on another version.
- 0: Catch2 v3 over doctest: richer matchers and generators; test-only, BSL-1.0.
- 0: clang-tidy config is provided but not part of the gate (CLAUDE.md gate does not list it); run by hand.
- 0: check_forbidden.sh (no system/popen/exec, volatile, detach, bluetoothctl) runs in the gate from phase 0.

## Deferred
- U17: a guest's seat on Speakers was checked with links only: no guest phone joined in the browser run
  (the seats' filled state is drawn from code, seen in no screenshot). Needs a phone.
- U17: the WASAPI provider is now called from the opener thread too, relying on the implicit MTA as the
  executor thread already did (written, not compiled on Windows).
- U14: `group.add` runs on the control thread (20-27 ms on the simulated backend, longer for a Bluetooth speaker): every other request waits behind it. Moving it off needs asynchronous replies in the command executor; in docs/ROADMAP.md. Every other handler measured under 5 ms.
- U12/U14: measuring earphones and Bluetooth speakers to 0.1 ms (an earphone mode, repeats with spread, re-measure after reconnects, a loopback check): the owner's call to do it last; in docs/ROADMAP.md.
- P27: TLS to the broker (the plan's "OpenSSL from P19": P19 used Mbed TLS for the server side only; a TLS
  client is its own work). Changing [mqtt] takes effect when the daemon starts again.
- P26: true 5.1 input still needs a six-channel timeline and the owner's approval (as planned).
- P24: the phone's microphone delay is only taken out where the browser reports it; the Android app (A3)
  is to measure it.
- P23: the quiet sweep is refused once music is about 27 dB over it at the microphone (white noise in the
  sim); a longer sweep or a louder one would reach further and is not tried.
- P22: one phone listens at a time; a second replaces the first. The anchor ignores the anchor's own
  distance from the seat (a delay report has none in it): the absolute figure can be a few ms off, the
  offsets between speakers are not.
- P21: a guest phone adds about 150 ms (its jitter buffer) plus its output latency to the group's delay,
  because every output waits for the slowest. A smaller buffer needs measurements on real Wi-Fi.
- P21: the phone's acoustic delay (speaker to ear) is not measured; P22 (measure from the seat) or tuning
  by ear sets it. AudioWorklet playback (smoother, HTTPS only) is not used.
- P15: SBC-XQ (SBC at a high bitpool) is not offered. BlueALSA chooses it from its own start-up option
  (`--sbc-quality=xq`) or from a raw A2DP configuration blob in `SelectCodec`; neither can be checked here
  without a speaker. Needs: the owner's BlueALSA version and one speaker to try it on.
- P14: SBC-XQ (SBC at a high bitpool) and codecs we have no name for (FastStream, LC3plus, Opus) are shown
  but cannot be chosen.
- P3: the compressor of the planned chain order is P5's; the chain has no slot for it yet.
- P3: `apps/huysyncctl/ui_eq_model.cpp` (about 410 lines) is over the size guide. (The engine was split
  in P4.)
- P4: radio-load warning before adding a speaker that will not fit: not built; needs measurements of how
  many streams one adapter carries (milestone M0).
- P4: the ALSA provider does not report changes: a USB sound card plugged in shows up in the next
  `device.list` but is not announced and a known one does not join by itself until the daemon restarts.
  Needs udev or ALSA control-device monitoring in the backend.
- P8: `integration_ownership:ownership_16` failed once in a gate run (2026-11-18): the private
  dbus-daemon it starts printed no address within 10 s. Not reproduced in 12 parallel runs or the next
  gates. The test now reports whether the bus exited (and its stderr) or stayed silent; watch for a repeat.
  Same run, found and fixed: `system.doctor` iterated over part of a temporary (ASan: heap-use-after-free).
- P11: the TUI talks to one zone (`huysyncctl --zone NAME ui`) and has no zone switcher; scenes and
  profiles are shared by all zones (a scene applied in a zone sets that zone's members it names).
- P11: two zones that both play system audio capture the same sink; each zone can have its own sink only
  with one virtual sink per zone in the PipeWire backend (not built).
- P9: mixing sources at other rates than 48 kHz (each would need its own resampler), and clock-drift
  correction between two live sources in one mix (a microphone and system audio from different
  devices drift apart slowly; the mix plays what each delivers).
- P9: the TUI shows the lip-sync figure but has no mixer controls; the web Overview and the CLI have them.
- P8: Windows installer (MSIX or WiX) and code signing: not written; needs a Windows machine and a
  certificate.
- P6: the laptop microphone's own response is not corrected for (no calibration file support).
- P6: the correction is fitted at one listening position; averaging several positions (moving the
  laptop between measurements) is not built.
- P5: the compressor computes a logarithm and a power per sample; fine for a handful of outputs, worth a
  table or a block-rate gain if many outputs or a small board are the target.
- P5: the scenes screen of the plan's TUI is the Dashboard's 1-9 keys and its "sound" line; a screen for
  editing scenes is left to the web UI (P7).
- P4: codec and bitrate per speaker (plan idea 8) are not shown: BlueALSA exposes them, the provider does
  not read them yet.
- P3: `Engine::set_group_eq` has no unit test of its own; it is covered through the API tests.
- earphones' own microphones (the owner's "additional functions because those things have mikes"): not
  built. On Bluetooth a headset microphone needs HFP/SCO, which replaces A2DP on that device while it is
  open, so music and microphone cannot run together on one pair. Needs the owner to say which functions
  they want (asked 2026-11-14, no answer yet).
- earphones kind is not detected from BlueZ (`Icon` = audio-headset / audio-headphones); set by hand.
- 6: The bluealsa_offsets.cache format was inferred from the architecture (per-MAC offset in ms); the PoC
  repository was not consulted (CLAUDE.md forbids downloads other than build dependencies). The parser
  accepts space, '=' or ',' separators. Needs one real cache file to confirm.

- 2026-11-13: `integration_daemon: a scripted session drives the daemon through huysyncctl` failed once
  ("calibration failed") in a gate run that overlapped leftover processes from a stopped gate run. It then
  passed 5/5 alone and 3/3 in full parallel debug runs, and in every other preset. Cause not found; it runs
  a real daemon in real time, so it is load-sensitive. Watch for a repeat before calling it flaky or fixed.

## Needs a human
- U12: run `sudo ./scripts/install_bluealsa.sh` and `sudo ./scripts/setup_independent_headphones.sh`, restart, then check: buds show a battery, A2DP keeps playing; Speakers and Headphones listed apart and playing at once; plugging/unplugging makes Headphones join and leave; `./scripts/preflight.sh` lists AAC/aptX/LDAC.
- P28: run the Auracast spike: `ctest --preset debug -L hardware -R auracast --output-on-failure -V` and
  send the "auracast:" lines. If it fails, P28 stops with that finding; if it passes, say so and the
  broadcast is built next.
- Track B (the Android app, A0 to A3): install the Android command-line tools, SDK, NDK and JDK 17, and say
  whether Gradle may run inside apps/android/ (CLAUDE.md is to say so in A0).
- P27: a broker (Mosquitto or Home Assistant's add-on), `[mqtt]` as the README shows and mqtt-password
  (chmod 600), restart the daemon: say whether HuygenSync appears in Home Assistant by itself and whether
  volume, a scene and night mode work from there.
- P26: with three to six speakers placed as the web plan shows, Layout 3.0 or 5.1, play a film or music:
  say whether voices come from the centre, whether the rears sound like room rather than a second front,
  and whether switching layouts clicks.
- P25: install shairport-sync (and nqptp) and spotifyd or librespot, use the files in packaging/receivers/,
  then `huysyncctl receivers`: say whether each shows as running and playing into HuygenSync, and whether
  the artist and title appear while a phone plays to it.
- P24: on the computer, Tune, Lip-sync, "Show the test page" on the TV (its sound through HuygenSync); on a
  paired phone over HTTPS, Tune, "Film the screen" from the sofa. Say what it measured twice in a row, and
  whether "Use it" makes a film in mpv or VLC look right.
- P23: `huysyncctl group heal on` while music plays at a normal level; unplug and replug one speaker; within
  a minute the top bar shows the microphone listening, then `huysyncctl group list` shows the check's
  outcome. Say whether the sweep was audible under the music and whether anything jumped.
- P22: `huysyncd --remote`, pair a phone, open the HTTPS address, Room, "Measure from here" while
  sitting where you listen. Say whether the phone asked for the microphone, whether the measurement
  finished, and whether the speakers sound together at the seat afterwards.
- P21: `huysyncd --remote`; Settings, Phone remote, "Guests' phones as speakers", make the link, scan it
  with a phone, tap Join, then add the phone to the group in Devices. Say how far it is off by ear (tune
  it with `huysyncctl tune`), whether it stays in time over ten minutes, and whether it stops when the
  screen locks.
- P20: with two Bluetooth headphones in an earphones group: Settings, Phone remote, Silent disco, make a
  link for one, scan it with another phone: say whether that phone changes only those headphones.
- P19: `huysyncd --remote --http`; on a phone, open the setup address `huysyncctl remote` prints, install the
  certificate as it says, compare the fingerprint, then open the HTTPS address and pair. Say which steps
  your phone actually showed.
- P18: install, log in again (or run `huysync-tray`): the media controls of the desktop show HuygenSync and
  play/pause mutes the group; on KDE (or GNOME with AppIndicator) the tray icon's menu works; Settings,
  Keyboard shortcuts: change night mode to another key and press it in the web UI and in `huysyncctl ui`.
- P17: Sound, Dialogue, on with a film or a podcast: say whether voices come forward without sounding
  thin, and what amount sounds right. Sound, Hearing check on headphones: say whether the tones are
  comfortable to start from (-70 dBFS) and whether the result sounds better.
- P16, with a speaker running on battery: watch `huysyncctl group list` for "N% (M min)"; let it run down
  (or set `[group] battery_leave` near its charge) and say whether it fades out smoothly and comes back
  when charged.
- P15, with two or more Bluetooth speakers: `huysyncctl group codecs auto`, then add a speaker to the
  group: `huysyncctl devices` shows the codecs it chose and why; say whether the group plays without
  dropouts, and whether a lighter budget than 1200 kbit/s would be needed.
- P14, on a real speaker with BlueALSA 4+: `huysyncctl devices` shows the CODEC column; `huysyncctl codec
  bluealsa:AA:.. aac` (a codec the list offers) switches it, the speaker drops out for a moment and comes
  back in sync after the re-measurement. Say whether the speaker kept playing.
- Look at the redesign (P13) in a real browser, in a dark and a light theme, and say what to change.
- On real hardware after this change: `amixer -c0 sget Master` / `Speaker` / `Capture` while the daemon
  runs (switches on, capture near 60 %) and again after `shutdown` (as before); adding outputs to a speakers
  group starts a calibration by itself; `huysyncctl top` shows the sync line.
- **Redesign steps 1 and 7: the first run on real speakers.** Exact commands, in order, with what to expect
  and how to undo the takeover by hand: `docs/HANDOVER.md`, "The first things to try". In short: log out and
  in (for the `audio` group), make sure the polkit rule is installed
  (`sudo install -m 0644 packaging/polkit/50-huysync-bluealsa.rules /etc/polkit-1/rules.d/`), start
  `huysyncd`, read `huysyncctl ownership`, run `hardware_owned_outputs`, then group, calibrate, shutdown,
  `kill -9` and `huysyncd --release`.
- Unknowns that run settles: does WirePlumber give a card up over ReserveDevice1; is restarting WirePlumber
  enough to drop its Bluetooth monitor and does the desktop recover cleanly; does polkit let the daemon
  start BlueALSA; does the BlueALSA plugin report a usable delay; do the speakers reattach to BlueALSA and
  later to the desktop without a race; does the calibration microphone open after the takeover; does the
  systemd unit's `ExecStopPost` / `ReadWritePaths` work.
- The M0 measurements listed in docs/HANDOVER.md (reconnect variance, delay reports, acoustic reference).
- Web UI in a real browser: the ownership banner, Take over / Give back, a second `#token=` address in the
  same tab, and the message for a refused token. Only a syntax check was possible here.
- Windows: the checklist under "Written, not verified".
- Choose the project licence (architecture "Decisions needed"); packages currently say "TBD".
- The shell environment on this machine sets LD_LIBRARY_PATH to /nix/store/...-alsa-lib-1.2.16.1/lib, built
  against a different glibc; ALSA-linked programs (including huysyncd) crash with "undefined symbol
  __pointer_chk_guard" when it is set. Tests unset it; run the daemon with `env -u LD_LIBRARY_PATH` or fix
  the profile.
- Run the other hardware tests by hand: `ctest --preset debug -L hardware` (ALSA card, BlueZ, PipeWire
  input; they play silence only; `hardware_owned_outputs` skips unless `HUYSYNC_HW_OUTPUTS` is set).

## Written, not verified
- W5 (2026-11-28), HuygenSync's virtual audio driver, never compiled or run:
  - `driver/windows/huysync_vad`: WaveRT render endpoint "HuygenSync" that reports the group latency as its
    codec delay, plus the control device \\.\HuygenSyncAudio;
  - `apps/windows/vad_setup`, which installs it;
  - `backends/wasapi/vad_backend.cpp` (reads it, tells it the delay).
  - Its protocol checks are tested on Linux (w5_01 to w5_03).
  - The CI job `windows-driver` compiles it; it is not signed.
- Windows lip sync through the mpv and VLC add-ons (they read %LOCALAPPDATA%\HuygenSync\huysync\lipsync.json).
- P25: `backends/mpris/receiver_monitor.cpp` (MPRIS over sd-bus) and `packaging/receivers/` (example
  settings for shairport-sync, spotifyd, librespot).
- P18: `apps/huysync-tray/tray_bus.cpp` (MPRIS2, StatusNotifierItem, dbusmenu, OpenURI portal) and the
  Windows tray menu in `apps/windows/shell/main.cpp`: compiled (Linux) or written (Windows), never run.
Windows (compiled by the windows-latest CI job, unit+sim tests pass there; never run against Windows
audio or Bluetooth):
- backends/wasapi/wasapi_backend.*, backends/winrt_bt/winrt_bluetooth.*, backends/winpipe/*,
  apps/windows/service/service_main.cpp, huysyncctl's Windows client path.
- P9, never run: the PipeWire sink's latency report (`backends/pipewire/pipewire_backend.cpp`,
  `SinkLatency`), `addons/mpv/huysync-lipsync.lua`, `addons/vlc/huysync_lipsync.lua`.
- P13: the Windows app's title bar following the theme (apply_theme in apps/windows/shell/main.cpp,
  DWM attributes 20, 35, 36; linked with dwmapi): never compiled.
- P8, never compiled anywhere yet (CI compiles it only after a push): apps/windows/shell/main.cpp
  (huysync-app), NamedPipeClient::try_receive, the WebView2 FetchContent in apps/windows/CMakeLists.txt.
- Checks a human must run on Windows: (1) [done: CI compiles and runs the core tests]; (2) `huysync-service
  --console` starts and `huysyncctl status` answers over the pipe; (3) `huysyncctl devices` lists the
  WASAPI endpoints with correct kinds; (4) adding two endpoints plays a tone in sync (`top` shows locked,
  error < 1 ms); (5) `calibrate --wait` with the laptop mic; (6) `scan on` then `pair ADDRESS` on a
  speaker; (7) loopback source plays system audio; (8) install as a service (`sc create`) and stop it
  cleanly; (9) `huysync-app` shows the web UI, says "connected" while the service runs and
  "reconnecting…" when it is stopped, every tab works, the tray icon hides and shows the window.
- The virtual audio driver: design notes only (docs/windows-virtual-audio-driver.md).
- packaging/arch/PKGBUILD: never built with makepkg.
- Web UI in a real browser beyond first render (WebSocket session, controls) - not observed.
- backends/pipewire (input only: virtual sink + loopback): compiled, logic unit-tested, never run.
(Corrected 2026-11-18 from the hardware runs of 2026-11-14 recorded under Decisions; the list had not been
updated after them.)
- backends/bluez (sd-bus manager): on the owner's laptop it reconnected speakers during the takeover runs
  (one reconnect failed with the earbuds off, `br-connection-page-timeout`, which led to ownership_21).
  Scan, pair, trust and forget from the API: never run on hardware.
- backends/bluealsa: opened and played on the owner's two earbuds (locked 0.5 ms apart on the host side).
  The later fixes (mono downmix, averaged noisy delay) are tested against fakes only; not re-run.
- backends/linux_ownership: the takeover ran on the owner's laptop (card 0 reserved, WirePlumber's
  Bluetooth monitor dropped, bluealsa.service started). Never run: release after a kill (`huysyncd
  --release` against a real journal); restoring the mixer at release.
- packaging/systemd/huysyncd.service (`ExecStopPost`, `ReadWritePaths`) and
  packaging/polkit/50-huysync-bluealsa.rules: written, never installed or exercised.
- tests/hardware/owned_outputs_hw_test.cpp (M0 measurement): compiles, never run.
- Web UI ownership banner and token handling: syntax-checked, never seen in a browser.
- backends/alsa on real cards: the owner's wired output played in the three-output run of 2026-11-14 (it
  flapped, fixed since; not re-run).
- backends/linux_ownership/card_mixer.cpp (ALSA simple mixer: read, set, restore): setting was seen on the
  owner's card 2026-11-14 (Master and Speaker on, Capture 60 %, boosts 0, found settings in the record);
  putting the settings back at release has not been checked on the card yet.
- Automatic calibration on join, the earphones kind and the sync level: tested against fakes. On real
  speakers the sync level's skew has been seen under 1 ms by hand (owner's `top` output), but the figure is
  electrical; no acoustic measurement has succeeded on hardware yet, so "in sync" has basis `reported` or
  `assumed` there, not `measured`.

## Dependencies
- Windows only (W3, 2026-11-26): FFmpeg LGPL shared build (BtbN FFmpeg-Builds), fetched by CMake on Windows, linked dynamically, DLLs and its licence installed beside the program; never vendored.
- P7 web UI (apps/webui, npm, lockfile committed, installed with --ignore-scripts): react and react-dom
  19 (MIT), qrcode-generator 1.4.4 (MIT, P10); since P13 nothing else ships in the bundle (Astryx, its theme, StyleX, lucide-react and
  intl-messageformat removed); dev only: vite (MIT), @vitejs/plugin-react (MIT), typescript
  (Apache-2.0), vitest (MIT), eslint and typescript-eslint (MIT), eslint-plugin-react-hooks (MIT), globals
  (MIT), puppeteer-core (Apache-2.0, drives the installed Chrome, downloads nothing), @types/* (MIT).
  All 251 packages in the lockfile carry permissive licences (checked by script on install).
- FTXUI v6.1.9 (MIT), FetchContent, linked statically into huysyncctl only (`huysyncctl ui`).
- Mbed TLS 3.6.2 (dual Apache-2.0 or GPL-2.0-or-later; used under Apache-2.0), FetchContent (URL + SHA256),
  linked statically into huysync_backend_tls (HTTPS for the phone remote, P19). `HUYSYNC_TLS=OFF` leaves it
  out.
- Catch2 v3.7.1 (BSL-1.0), tests only, FetchContent.
- nlohmann/json v3.11.3 (MIT), header-only, FetchContent (URL + SHA256), used by huysync_api.
- toml++ v3.4.0 (MIT), header-only, FetchContent, used by huysync_config.
- FFmpeg libavformat/libavcodec/libavutil/libswresample (LGPL-2.1+), system packages, dynamically linked
  only into huysync_source_ffmpeg (optional, never part of libhuysync).
- alsa-lib (LGPL-2.1), libpipewire (MIT), libsystemd/sd-bus (LGPL-2.1): system libraries, dynamically
  linked only by the backend libraries (not compiled into libhuysync's core).
- libsamplerate (BSD-2-Clause), optional, system package, only in huysync_backend_samplerate.

### U19: the mark, sharper and in motion (feat/u19-mark, waiting for the owner)
Built: one drawing (apps/webui/src/ui/mark.ts) for the sidebar mark, favicons, desktop icon
(packaging/icons/huysync.svg, installed into hicolor; the tray's autostart entry uses it) and docs/brand
(still and motion, dark and light), written by scripts/gen-brand.mjs (build fails when stale); the tray
draws the same shape in pixels. Motion: two coupled oscillators falling into step within two swings.
Tests: 7 vitest, tray icon test extended. Gate: five presets, 569 each, pass. Commit 55deda2.
Canvas version 58: "U19, the mark" board; the App v2 boards' sidebar carries the new mark.


### U20: the terminal interface, redone (feat/u20-tui, waiting for the owner)
- **Built:** terminal-native, as the owner chose.
  - Seven tabs as the web's (1–7, F1–F7), the web's six accents dark or light, one line of keys with `?`
    for all.
  - Home, Speakers, Watch (new), Room, Tune by ear and Settings drawn from data in words: no ids,
    addresses, "cached" or codes.
  - Home is laid out by width (130/96).
  - Fixed: inside tmux it quit at once (tmux's reply to a query held a `q`).
- **Not done:** the Sound screen and a speaker's details keep their old look; width tests for every
  screen; a "Terminal" board on the canvas.
- **Commits:** 9fc9913, 94665ad, 725fcba, 0ecdc4e, 5bebdfa, fe042f3.
- **Tests:** unit_apps_ui (46), unit_apps. The full gate has not run on these.

### U21 and W2: Windows like a Windows program, and the network on Windows (feat/u21-windows)
- **U21 (838f711), every part UNTESTED, never compiled:**
  - Mica, the Windows accent, the native title bar.
  - Windows' file dialog and notifications.
  - An NSIS per-user installer; the app starts the engine itself.
  - An app icon. docs/WINDOWS_PLAN.md.
- **W2:**
  - `backends/net` (a10c2a6).
  - Moved onto it: the web server and TLS (9db332c), the media server (eeceb0b), MQTT (7817674), DLNA
    (8617309) and Cast (79c6e35).
  - Built on Windows (6e467a5).
  - Every network test passes on Linux. Winsock is written, never compiled.
- **Next:** W2 step 3, one daemon for both systems behind a platform seam (WINDOWS_PLAN.md), then W4
  (the takeover without a driver) and W6 (librespot, AirPlay through WSL2).
- **Owner, 2026-11-26:**
  - No money for signing now; use what works.
  - `IPolicyConfig`, WSL2 for AirPlay and the no-driver takeover are approved.
  - Signing: SignPath (free for open source) if HuygenSync is open source; otherwise unsigned.
- **Also:** the xrun fix (u19, 4a62db0) on the owner's laptop: 0 xruns in about 27 minutes.
  - Wired outputs resynced in one burst (19:03) while this machine compiled; the cause is not found yet.
  - A reconnect of the buds still moves the group (about 4 resyncs each).
  - Stopping huysyncd leaves Bluetooth earphones disconnected when they were connected after the
    takeover (the release only reconnects speakers it took over). Not fixed yet.
