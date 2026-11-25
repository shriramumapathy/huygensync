# CLAUDE.md

Instructions for Claude Code working in this repository. Read this file fully before doing anything.

## What this project is

HuygenSync plays one audio stream on several speakers at once and keeps them in sync: Bluetooth speakers of
different brands, built-in speakers, the headphone jack, HDMI and USB outputs. Command and package prefix:
`huysync`. Tagline: "an odd sympathy between speakers".

While the daemon runs it has **exclusive control of every output it manages**: Bluetooth through BlueALSA,
wired outputs through ALSA `hw:` devices. No sound server sits in the output path. Other applications lose
direct access to those devices for that time; that is accepted. In return, stopping the daemon, however it
stops, must restore the desktop's defaults with no manual step. PipeWire is used only as an input.

It is a clean C++20 rewrite of a working C proof of concept. The proof of concept is **reference only**:

- https://github.com/Shriram-10/embedded-project-bluetooth-synchroniser-relay
- Files there: `sync_v12.c` (engine), `sidecar.py` (Flask bridge), `commands.txt` (setup notes).
- Do not copy its structure, its globals, its locking, its PID loop or its shell calls. `docs/ARCHITECTURE.md`
  section 2 lists 27 defects in it and section 3 explains why it works anyway. Read it for *behaviour*
  (what the user sees, which ALSA and BlueALSA calls matter), never for *design*.
- If you cannot reach that repository, carry on. Everything you need is in `docs/`.

## Read these first, in this order

1. `docs/ARCHITECTURE.md`: the design. It is the source of truth for *what* to build.
2. `IMPLEMENTATION_PLAN.md`: the phases. It is the source of truth for *what order* and *when a phase is done*.
3. `PROGRESS.md`: where the work stands. Create it in Phase 0 if it does not exist.

The fourteen phases and the redesign are finished. Current work is **part 2** of the plan ("Part 2: product",
milestones P0 to P11, at the end of `IMPLEMENTATION_PLAN.md`), approved by the owner on 2026-11-14. Every
rule in this file that speaks of a "phase" applies to a part-2 milestone in the same way.

If the plan and the architecture disagree, follow the architecture and record the conflict in `PROGRESS.md`.

## Preflight: the one time you talk to the owner

Everything that needs a human happens **first, in one go**, while the owner is still at the keyboard. Do this
before Phase 0 and before writing any project code. The steps are in `IMPLEMENTATION_PLAN.md` under "Preflight".

In short:

1. Create and run `scripts/preflight.sh`. It checks every tool and library that any later phase needs and
   changes nothing on the system.
2. Trigger every kind of action you will need later, once, so that any permission prompt appears now and
   not at 3 a.m.: configure and build a throwaway CMake project, run a test, fetch one dependency over the
   network, create a commit, and push to the remote if one exists.
3. Send the owner **one message** with: what is present, what is missing, the **single command** that
   installs everything missing, and any other approval you need. Ask them to choose "always allow" for the
   permission prompts they saw.
4. Wait for their reply. This is the only point in the whole job where you wait for a person.
5. The owner runs the install command themselves, in their own terminal. You never run `sudo`, even here.
6. Re-run `scripts/preflight.sh`, record the result in `PROGRESS.md` under "Preflight", and start Phase 0.

If the owner says "skip" or "continue anyway", proceed with what is installed: each backend whose library is
missing is built to the interface-and-fake level and listed under "Needs a human". If `PROGRESS.md` already
has a completed "Preflight" section, do not repeat it and do not ask again.

## How to work: unattended, phase by phase

After preflight the owner is asleep or away. **From then on, do not ask for confirmation between phases and
do not stop to ask questions.**

For every phase in `IMPLEMENTATION_PLAN.md`, in order:

1. Read the phase. Write its task list into `PROGRESS.md` under "Current phase".
2. Implement it. Interfaces first, then tests against fakes, then implementations.
3. Build and run the full gate (see "The gate"). Fix everything it reports.
4. Do not start the next phase while the gate is red. A phase is done only when its exit criteria in the plan
   are met **and** every earlier phase's tests still pass.
5. Update `PROGRESS.md`: mark the phase done, list what was built, list decisions taken, list anything deferred.
6. Commit (see "Git"). Then start the next phase immediately.

When a decision is yours to make, make it: pick the simplest option consistent with the architecture, write one
line in `PROGRESS.md` under "Decisions" saying what you chose and why, and continue.

When you are blocked (a missing system library, hardware you do not have, something that needs root):

- Do not stop. Do not use `sudo`. Do not work around it by weakening a test.
- Put the affected code behind its interface, make its CMake option switch itself off when the dependency is
  absent, add a test against a fake, record the blocker in `PROGRESS.md` under "Needs a human", and move on.

Stop only if continuing would destroy work or data, or if every remaining phase is blocked. In that case write
the reason at the top of `PROGRESS.md`.

## Model fallback

This work is intended to run on **Claude Fable 5.2**. If Fable 5.2 becomes unavailable or its usage limit is
reached, continue on **Claude Opus 5.5** (`claude-opus-5-5`) without waiting for the owner.

- If you can switch the model yourself, switch and continue.
- If the session ends instead, the next session (on either model) must be able to resume cold. This is why
  `PROGRESS.md` must be accurate after every phase and why every phase ends with a commit.
- A session that starts and finds `PROGRESS.md` present resumes from "Current phase". It does not restart.
- Record every model switch in `PROGRESS.md` with the phase it happened in.

## Architecture rules (not negotiable)

**Dependency direction.** Dependencies point inward only:

```
apps  ->  api, config  ->  engine  ->  sync, dsp, calibration  ->  timeline, util
backends (pipewire, alsa, bluez, bluealsa, wasapi, winrt, fake)  ->  core interfaces only
```

- `core/` never includes a platform header (`alsa/`, `pipewire/`, `dbus`, `windows.h`, `sys/socket.h`, ...)
  and never names a backend. A CI check greps for this; keep it passing.
- Backends depend on core interfaces. Core never depends on a backend. Apps wire them together.
- No cycles between modules. Each module is its own CMake target with explicit `PUBLIC`/`PRIVATE` links.

**Abstraction is separate from implementation.**

- Every boundary is a pure abstract interface in a public header: `OutputDevice`, `DeviceProvider`,
  `BluetoothManager`, `DeviceOwnership`, `AudioSource`, `Clock`, `Resampler`, `Transport`, `Store`.
- Public headers live in `include/huysync/<module>/`. Implementations live under `core/`, `backends/` and
  `sources/` and their headers are not installed.
- Construct through factories or dependency injection. No concrete backend type appears outside its own
  directory and the app's composition root.
- Time is always injected through `Clock`. No code outside a `Clock` implementation calls a system clock
  directly. This is what makes the simulation tests deterministic.
- Every interface has a fake in `backends/fake/` or `tests/support/`, written in the same phase as the interface.

**Ownership.** Taking devices from the desktop is the one place the daemon changes anything outside itself.

- Every takeover action is written to the journal before it is made, and has an undo covered by a test.
- Release runs on exit, on signals, on a failed start, and from the journal after a kill.
- The daemon creates only its own, named files and never edits or deletes one it did not create.
- All of it goes through D-Bus (sd-bus), except the mixer of a card the daemon holds, which goes through
  ALSA's mixer interface. The "never `system()`" rule below has no exception here.

**Real-time rules** for the ingest and output threads:

- No locks, no heap allocation, no logging, no file or socket I/O, no exceptions thrown, no system calls that
  can block other than the device wait with a timeout.
- Communicate through the lock-free structures from Phase 1: atomics, SPSC queues, mailboxes, seqlock snapshots.
- Allocate everything when the object is created. Mark real-time functions with a `HUYSYNC_RT` comment tag so
  they can be reviewed and grepped.

**Never, anywhere:** `system()`, `popen()`, shelling out to `bluetoothctl`; global mutable state; `volatile`
used for thread safety; detached threads; `sleep`-based synchronisation; string-built JSON; unchecked buffer
arithmetic; unvalidated external input.

## Code standards

- **Language:** C++20. Builds warning-free with `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` on
  GCC and Clang.
- **Naming:** types `PascalCase`; functions and variables `snake_case`; members `trailing_underscore_`;
  constants `kPascalCase`; namespaces `huysync::<module>`; files `snake_case.hpp` / `.cpp`.
- **Ownership:** RAII everywhere. `std::unique_ptr` by default, `std::shared_ptr` only when shared ownership is
  real. No raw `new`/`delete`. Wrap every C handle (`snd_pcm_t*`, file descriptors, D-Bus objects) in an RAII
  type in the backend that owns it.
- **Threads:** `std::jthread` with `std::stop_token`. Every thread is owned and joined by one object.
- **Errors:** recoverable failures return `Result<T>` (a small `expected`-style type from Phase 1) with a typed
  error. Exceptions only for programmer errors and construction failures, never on a real-time path.
- **Types over primitives:** strong types for frames, timeline positions, durations, sample rates, device ids
  and gains. Use `std::chrono` for time and `std::span` for buffers. Use signed 64-bit for timeline positions.
- **Size:** one class, one responsibility. If a file passes ~400 lines or a function ~60, split it.
- **Comments:** explain why, not what. Each public header starts with a short statement of the type's contract,
  its thread-safety, and whether it is real-time safe.
- **Formatting:** `.clang-format` and `.clang-tidy` from Phase 0 are authoritative. Run the formatter before
  each commit.
- **Dependencies:** as few as possible, permissive licences only (MIT, BSD, Apache-2.0, zlib, MPL-2.0). No
  GPL or LGPL code compiled into `libhuysync`. A backend may link dynamically to an LGPL library installed on
  the system (for example `libsbc`); it is never vendored or linked statically. Record each added dependency
  and its licence in `PROGRESS.md`. The same licence rule applies to every package shipped in the web bundle.
  One exception, approved by the owner on 2026-11-22: the fonts Mona Sans and JetBrains Mono (SIL OFL 1.1)
  may ship in the web bundle, with their licence text installed beside it.

## Testing

Tests are how phases are checked while nobody is watching. Treat a missing test as a missing feature.

- **No hardware, no network, no real time.** Default tests use only fakes: `FakeClock` (virtual time),
  `FakeOutput` (configurable clock error in ppm, latency, wake-up jitter, underruns, stalls, disconnects),
  `FakeSource`, `FakeBluetooth`, `FakeMic` with a simulated room. A sync test advances virtual time; it never
  sleeps.
- **Every phase adds:** unit tests for each new class, and at least one test that exercises the phase's work
  together with everything built before it.
- **Deterministic.** Seed every random generator. A flaky test is a failing test: fix the cause, never retry
  or loosen the threshold to make it pass.
- **Assert on numbers the architecture gives** (for example convergence within N seconds, skew under N ms).
  If a target cannot be met, do not change the number silently: record the measured value and the reason in
  `PROGRESS.md` under "Deferred".
- **Regression tests for the old defects.** Each of the 27 findings in architecture section 2 that applies to
  new code gets a test named after it (for example `finding_03_offset_is_bounded`).
- **Labels:** `unit`, `sim`, `integration`, `hardware`. `hardware` tests need real devices; write them, label
  them, and never run them in the gate.

### The gate

Run all of this at the end of every phase. All of it must pass before the phase is committed as done.

```sh
cmake --preset debug   && cmake --build --preset debug   && ctest --preset debug   -LE hardware
cmake --preset asan    && cmake --build --preset asan    && ctest --preset asan    -LE hardware   # ASan + UBSan
cmake --preset tsan    && cmake --build --preset tsan    && ctest --preset tsan    -LE hardware   # ThreadSanitizer
cmake --preset release && cmake --build --preset release && ctest --preset release -LE hardware
./scripts/check_layering.sh     # core includes no platform headers; no backend named in core
./scripts/check_format.sh       # clang-format 21 clean (skips with a note if version 21 is not installed)
```

If a tool is not installed (a sanitizer runtime, `clang-tidy`), run what is available, record what was
skipped in `PROGRESS.md`, and continue. Never mark a skipped check as passed.

## Environment and safety

Development happens on a Linux laptop. Assume no root and assume the laptop is someone's working machine.

- **You (Claude) never** run `sudo`, install system packages, or edit files outside this repository by hand.
  Packages are installed by the owner.
- **The daemon's takeover code** may do exactly what "Ownership" in `docs/ARCHITECTURE.md` lists (reserve
  ALSA cards, set and put back the mixer of the cards it holds, write its one WirePlumber file, restart
  WirePlumber, start and stop BlueALSA, reconnect speakers) and nothing else. Tests reach that code only through the fake.
- **You do not run the takeover, the real daemon against real devices, or any `hardware`-labelled test**
  unless the owner asks for it in that message. Outside of that, do not stop, mask or restart PipeWire,
  PulseAudio, WirePlumber, BlueZ or BlueALSA, and do not scan for, pair with, connect to or play audio on
  real devices.
- If a development library is missing (`libasound2-dev`, `libpipewire-0.3-dev`, `libsystemd-dev`, ...), the
  backend's CMake option turns itself off with a clear message, and the missing package is listed in
  `PROGRESS.md` under "Needs a human". Vendored or fetched header-only dependencies are fine.
- Network: fetching build dependencies through CMake `FetchContent` is allowed. If it fails, vendor a
  single-header alternative or defer the feature. Do not download or run anything else.
- Web UI toolchain (part 2): inside `apps/webui/` only, `npm ci` and `npm install` of permissively licensed
  packages are allowed, with the lockfile committed. Node itself is installed by the owner. Never install
  packages globally, never run a package's code outside `apps/webui/`, and never let a package's install
  script download a browser or a binary: use the browser already on the machine for headless checks.
  `node_modules/` is never committed; the built bundle the daemon serves is.
  One exception, approved by the owner on 2026-11-25: `agent-browser` (Apache-2.0, vercel-labs) is
  installed globally under the owner's nvm with its Claude Code skill, for looking at the web UI by eye.
  It drives the installed Chrome (`AGENT_BROWSER_EXECUTABLE_PATH=/usr/bin/google-chrome`); never run
  `agent-browser install`, and only open pages served by a test daemon on 127.0.0.1. The puppeteer
  scripts in `apps/webui/e2e/` stay the gate's checks.
- The daemon binds to localhost only, and only inside tests that pick a free port or a socket in a temp directory.
- Network behaviour the owner approved for part 3 (2026-11-21), each off by default and LAN only: the
  phone remote over HTTPS with the daemon's own certificate authority (P19), guest links on the remote
  listener (P20, P21), an outbound connection to an MQTT broker the owner configures (P27), and AirPlay and
  Spotify Connect receivers that the owner installs as separate system packages and that play into the
  HuygenSync sink (P25; the daemon never starts them). Tests still use 127.0.0.1 only, with free ports and
  certificates made in temp directories.

## Windows

Windows code is written in this repository but **cannot be built or run on this machine**.

- Implement it against the same core interfaces, in `backends/wasapi/`, `backends/winrt_bt/` and
  `apps/windows/`, guarded by `if(WIN32)` in CMake so Linux builds never see it.
- Keep every piece of logic that is not a direct OS call in core, where the Linux tests cover it. Windows
  files should be thin adapters.
- Add a `windows-latest` job to the CI workflow that configures and compiles the Windows targets. You cannot
  see its result from here; say so.
- Mark every Windows source file with a header comment: `// UNTESTED: written on Linux, never compiled locally.`
- In `PROGRESS.md`, list Windows work under "Written, not verified". Never describe it as working or tested.
- The virtual audio driver needs the Windows Driver Kit and code signing. Produce the design notes and the
  user-mode side only; do not attempt the driver itself.

## Git

- Work on the branch `main` if the repository is empty; otherwise on a branch named `impl/phase-work`. Never
  force-push. Never rewrite history.
- One commit per completed phase at minimum; smaller commits inside a phase are welcome when the gate is green.
- Message format: `phase N: <what was built>` with a body listing tests added and anything deferred.
- **Part 2:** each milestone is built on its own branch `feat/pN-<name>`, started from the previous
  milestone's branch. Commit there whenever the gate is green (message `pN: <what was built>`). A milestone
  is merged into `impl/phase-work` only after the owner has tested it on their hardware and said so; until
  then `PROGRESS.md` lists it as "waiting for the owner". Do not wait for that approval before starting the
  next milestone.
- **Do not push** unless the owner asks for a push in that message. Commit locally and say the commits are
  ready to push.
- Do not commit build directories, binaries, or secrets.

## PROGRESS.md format

Keep it short and current. It is the hand-off between sessions and models.

```markdown
# Progress

**Status:** Phase N in progress | all phases done | STOPPED: <reason>
**Model:** claude-fable-5-2 (switched to claude-opus-5-5 in phase N)
**Last gate:** <date/time>, <presets run>, <result>

## Preflight
Completed: <date/time>   Owner's answer: installed | skip
Present: ...   Missing: ...   Push to remote: works | not configured | failed

## Current phase
- [x] task
- [ ] task

## Done
### Phase 0: <title>
Built: ...   Tests: N unit, N sim   Commit: <hash>

## Decisions
- <phase>: chose X over Y because ...

## Deferred
- <phase>: <what>, <why>, <what is needed>

## Needs a human
- <missing package / hardware check / credential>

## Written, not verified
- <Windows files, hardware-only paths>
```

## Honesty

Report what is true. "Compiles" is not "works"; "tested against a fake" is not "tested on speakers". Say which
one applies, in commit messages and in `PROGRESS.md`. Do not delete or disable a failing test to get a green
gate. If something could not be finished, say so plainly and leave it visible.
