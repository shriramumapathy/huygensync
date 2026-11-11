# Progress

**Status:** Phase 1 in progress
**Model:** claude-opus-5-5 (Fable 5.2 was not the session model; work started on Opus 5.5)
**Last gate:** 2026-11-12, debug+asan+tsan+release+static checks, PASS

## Preflight
Completed: 2026-11-12 01:28   Owner's answer: installed
Present: GCC 15.2, Clang 21.1, CMake 4.2, Ninja, pkg-config, git, ASan/UBSan/TSan runtimes, clang-format,
clang-tidy, ALSA, PipeWire and sd-bus headers, FFmpeg libraries, libsamplerate, Firefox (snap), dpkg-dev, rpm.
Missing: nothing.   Push to remote: not configured (commits stay local).
Network: CMake FetchContent works (Catch2 v3.7.1 fetched during preflight).

## Current phase
Phase 1: Core primitives (see below once started)

## Done
### Phase 0: Scaffold and tooling
Built: CMake project with `huysync_module`/`huysync_test` helpers, presets debug/release/asan/tsan (Ninja),
Catch2 v3.7.1 via FetchContent with per-test-case ctest entries and labels, .clang-format/.clang-tidy/
.editorconfig/.gitignore, scripts gate.sh, check_layering.sh (with --self-test), check_forbidden.sh,
check_format.sh, check_sanitizers.sh (leaking/racing programs must fail under asan/tsan), CI workflow.
Tests: 1 unit, sanitizer self-check programs.   Commit: see git log "phase 0"

## Decisions
- 0: Catch2 v3 over doctest: richer matchers and generators; test-only, BSL-1.0.
- 0: clang-tidy config is provided but not part of the gate (CLAUDE.md gate does not list it); run by hand.
- 0: check_forbidden.sh (no system/popen/exec, volatile, detach, bluetoothctl) runs in the gate from phase 0.

## Deferred

## Needs a human

## Written, not verified

## Dependencies
- Catch2 v3.7.1 (BSL-1.0), tests only, FetchContent.
