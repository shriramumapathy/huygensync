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
- Linux backends: ALSA, PipeWire, BlueZ over D-Bus, BlueALSA (compiled; see PROGRESS.md for what ran).
- Windows: WASAPI, WinRT Bluetooth and named-pipe backends, service and tray client. Compiled with MSVC in
  CI, where the unit and simulation tests pass; never run against Windows audio or Bluetooth.
- CI: GitHub Actions runs the full gate (GCC and Clang, all sanitizers, packaging, layering and format
  checks) and the Windows build and tests on every push.
