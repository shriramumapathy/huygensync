# Progress

**Status:** Phase 5 in progress
**Model:** claude-opus-5-5 (Fable 5.2 was not the session model; work started on Opus 5.5)
**Last gate:** 2026-11-12, debug+asan+tsan+release+clang+static checks, PASS

## Preflight
Completed: 2026-11-12 01:28   Owner's answer: installed
Present: GCC 15.2, Clang 21.1, CMake 4.2, Ninja, pkg-config, git, ASan/UBSan/TSan runtimes, clang-format,
clang-tidy, ALSA, PipeWire and sd-bus headers, FFmpeg libraries, libsamplerate, Firefox (snap), dpkg-dev, rpm.
Missing: nothing.   Push to remote: not configured (commits stay local).
Network: CMake FetchContent works (Catch2 v3.7.1 fetched during preflight).

## Current phase
Phase 5: Control and telemetry API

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

## Decisions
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
- 0: Catch2 v3 over doctest: richer matchers and generators; test-only, BSL-1.0.
- 0: clang-tidy config is provided but not part of the gate (CLAUDE.md gate does not list it); run by hand.
- 0: check_forbidden.sh (no system/popen/exec, volatile, detach, bluetoothctl) runs in the gate from phase 0.

## Deferred

## Needs a human

## Written, not verified

## Dependencies
- Catch2 v3.7.1 (BSL-1.0), tests only, FetchContent.
- libsamplerate (BSD-2-Clause), optional, system package, only in huysync_backend_samplerate.
