# Changelog

## 0.1.0 (unreleased)

First implementation of the C++ rewrite. See `PROGRESS.md` for what is verified and how.

- Core: master timeline, per-output measured position (delay-locked loop), rate-trim synchronisation with
  hard resync, ingest rate control for live sources, DSP chain (routing, EQ, gain ramp, limiter, resampler,
  dither).
- Calibration: staggered exponential sweeps, reference-whitened correlation, envelope peak picking,
  earliest-peak and confidence gates; latency estimator.
- Control: JSON-RPC style API over a Unix socket and a localhost WebSocket; huysyncctl; web UI.
- Persistence: TOML config and profiles, JSON device database, atomic writes.
- Sources: WAV, FFmpeg (optional), pipe/stdin, authenticated network source, capture and loopback.
- Linux backends: ALSA, BlueZ over D-Bus, BlueALSA, PipeWire as an input (compiled; see PROGRESS.md for
  what ran).
- Redesign after the first run on real speakers: the daemon owns its outputs while it runs. Bluetooth
  speakers are played through BlueALSA and wired outputs through ALSA `hw:` devices; the PipeWire output
  backend is removed and PipeWire only feeds audio in through the "HuygenSync" sink.
- Takeover and release: sound cards are reserved with `org.freedesktop.ReserveDevice1`, the session's
  Bluetooth audio is switched off with one WirePlumber file, BlueALSA is started and the speakers are
  reconnected. Every action is journalled before it is made and undone on exit, on a signal, on a failed
  start and, after a kill, by the next start or `huysyncd --release`. Tested against fakes only.
- `huysyncd --backend auto|owned|fake`, `--no-takeover`, `--release`, `--capture-device`.
- `huysyncctl ownership`, `takeover`, `release`; `pair`, `trust`, `connect`, `disconnect` and `forget` now
  wait for the operation and report how it ended (`--no-wait` for the old behaviour).
- Web UI: a banner showing who holds the outputs, with any problem and what to do about it; Bluetooth
  results are shown; a new `#token=` address opened in the same tab is picked up; a rejected token is
  reported instead of "disconnected, retrying".
- Windows: WASAPI, WinRT Bluetooth and named-pipe backends, service and tray client. Compiled with MSVC in
  CI, where the unit and simulation tests pass; never run against Windows audio or Bluetooth.
- CI: GitHub Actions runs the full gate (GCC and Clang, all sanitizers, packaging, layering and format
  checks) and the Windows build and tests on every push.
