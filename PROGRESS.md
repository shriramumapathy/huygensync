# Progress

**Status:** Phase 2 in progress
**Model:** claude-opus-5-5 (Fable 5.2 was not the session model; work started on Opus 5.5)
**Last gate:** 2026-11-12, debug+asan+tsan+release+static checks, PASS

## Preflight
Completed: 2026-11-12 01:28   Owner's answer: installed
Present: GCC 15.2, Clang 21.1, CMake 4.2, Ninja, pkg-config, git, ASan/UBSan/TSan runtimes, clang-format,
clang-tidy, ALSA, PipeWire and sd-bus headers, FFmpeg libraries, libsamplerate, Firefox (snap), dpkg-dev, rpm.
Missing: nothing.   Push to remote: not configured (commits stay local).
Network: CMake FetchContent works (Catch2 v3.7.1 fetched during preflight).

## Current phase
Phase 2: Sync mathematics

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

## Decisions
- 1: Lock-free structures store payloads as atomics (ring samples, seqlock words) with release/acquire
  per word instead of fences: GCC rejects atomic_thread_fence under TSan, and this keeps TSan exact.
- 1: Waiter::notify() takes a mutex; it is only used for stop requests and timers, never from RT threads.
- 1: Spsc/Mailbox/SeqLock live in `util`; ring and formats in `timeline`.
- 0: Catch2 v3 over doctest: richer matchers and generators; test-only, BSL-1.0.
- 0: clang-tidy config is provided but not part of the gate (CLAUDE.md gate does not list it); run by hand.
- 0: check_forbidden.sh (no system/popen/exec, volatile, detach, bluetoothctl) runs in the gate from phase 0.

## Deferred

## Needs a human

## Written, not verified

## Dependencies
- Catch2 v3.7.1 (BSL-1.0), tests only, FetchContent.
