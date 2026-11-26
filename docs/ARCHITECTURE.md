# HuygenSync — C++ Architecture

Nov 12, 2026 · Shriram Umapathy

> Product name: **HuygenSync**. Command and package prefix: `huysync`. Tagline: *an odd sympathy between speakers*.
> The proof of concept this design replaces lives at https://github.com/Shriram-10/embedded-project-bluetooth-synchroniser-relay (`sync_v12.c`, `sidecar.py`, `commands.txt`). Line numbers in section 2 refer to that repository at commit `f0a7b2e`.

## 1. Summary

HuygenSync becomes a platform-neutral C++20 core library with thin Linux and Windows backends, one control and telemetry API, and three frontends: a CLI, a web UI and a native Windows app. Development cost is not a constraint in this design.

The audit of `sync_v12.c` produced three conclusions that shape everything below.

- **v12 synchronises by a side effect.** Every speaker's ALSA buffer sits full, and a PID loop holds every read head at the same distance behind the producer. The loop never uses a measured playback position.
- **The quantity the PID regulates is common to all speakers.** It is the mismatch between the audio source's clock and the host's clock. v12 corrects it once per speaker, independently, with audible jumps.
- **The only per-speaker unknown is latency downstream of the host:** codec, radio link, the speaker's own buffer and DSP. Host timing APIs such as `snd_pcm_wait` cannot see it. Acoustic measurement can, and so can delay reports and cached history.

The new design therefore has one master timeline, a measured playback position per device, correction by fine resampling instead of jumps, and a latency estimator that fuses several sources with a confidence value.

**Non-goals for the first release:** multi-room over a network (Snapcast already does this), AirPlay or Chromecast receivers, and video playback.

## 2. Audit of v12

v12 has 27 findings across security, concurrency, audio correctness, control and calibration. Line numbers refer to `sync_v12.c` at commit `f0a7b2e`. The right-hand column names the design element that removes each one.

### Worth keeping

- A single-producer ring with one read head per speaker.
- Crossfading across discontinuities.
- Offsets normalised so the fastest speaker is zero, with a per-MAC cache.
- A wake tone before the measurement chirp, to open amplifier mute gates.
- Cross-correlation in the frequency domain.

### Security

| # | Finding | Lines | Fixed by |
| --- | --- | --- | --- |
| 1 | Shell injection as root. `ADD <mac>` is copied into `system("bluetoothctl pair %s")`. Any local user can send it over UDP; the sidecar exposes it on `0.0.0.0:5000` without auth. | 883–892, 1228–1236; `sidecar.py` 57 | BlueZ over D-Bus, no shell; typed and validated API (§8, §12) |
| 2 | Raw PCM accepted from any host on port 9878. | 390 | Authenticated network source, localhost by default (§9) |
| 3 | Delay-line overflow. The buffer holds 2 s; the length is never clamped. An `OFFSET` above 2000 ms writes past it. | 955, 1205–1221, 1360–1377, 1678 | No delay line; offsets are bounded timeline targets (§6) |
| 4 | Telemetry JSON does not escape device names, which nearby devices control. The `pos += snprintf` arithmetic is unsafe; it stays in bounds today only because of the current size limits. | 1254–1281 | Real JSON serialiser (§12) |
| 5 | `VOLUME` is unclamped; gain can be negative or 100×. | 1244 | Range-checked parameters (§12) |
| 6 | The whole process runs at `SCHED_FIFO 99`, including the UI, FFT and child `bluetoothctl` processes. | `commands.txt` | Per-thread priorities via rtkit or `CAP_SYS_NICE` (§5) |

### Concurrency and lifecycle

| # | Finding | Lines | Fixed by |
| --- | --- | --- | --- |
| 7 | `active` is never cleared after start-up. A dead speaker's writer spins on a failing `snd_pcm_writei` at real-time priority, and the UI never shows it as disconnected. | 583–590, 1606, 1698 | Device state machine with timeouts (§8) |
| 8 | Hot-plug copies a whole `Speaker`, mutex included, over a slot whose old writer thread may still run. The old PCM handle and delay line leak. | 961 | Outputs are owned objects; add and remove are messages to the engine (§5) |
| 9 | Writer threads are detached. Shutdown sleeps 500 ms and closes PCMs that may still be in use. | 1746–1754, 1766–1775 | `std::jthread` with stop tokens, joined before close (§5) |
| 10 | Unsynchronised shared state: `write_pos`, `eof`, `ring_read_pos`, `gain`, `delay_line_frames`, `found_devs`, `offset_cache`. `volatile` is not atomicity. | 148, 426, 524, 561, 572, 686, 1275 | Atomics for scalars, message queues for the rest (§5) |
| 11 | `engine_lock` is held across terminal `printf`, and the reader takes it for every TCP chunk. A slow SSH session stalls ingest. | 423, 1484–1543 | Audio threads take no locks; UI is a separate client (§5, §13) |
| 12 | `popen`, `system` and a 6 s calibration run inside the control loop, so PID and keyboard freeze. Calibration and scan can also start from two threads at once. | 1197, 1331, 1341 | Serialised control executor; long work runs as jobs (§12) |

### Audio correctness

| # | Finding | Lines | Fixed by |
| --- | --- | --- | --- |
| 13 | A `recv` that times out with partial data discards it. Frame alignment can break for the rest of the connection, and one second of silence counts as a disconnect. | 418–440 | Framed source protocol with byte-exact reassembly (§9) |
| 14 | One lagging speaker makes the producer drop audio for all speakers. | 434 | Per-output overrun handling (§5) |
| 15 | A rewind can underflow `ring_read_pos` just after start. | 524 | Signed 64-bit timeline positions (§5) |
| 16 | Changing an offset changes the delay-line length mid-stream. This clicks, and lengthening replays stale audio. | 572–581 | Offset changes are slewed by the resampler (§6) |
| 17 | Gain has no ramp and hard-clips. | 561–570 | Ramped gain and a soft limiter (§10) |
| 18 | Negotiated rate and buffer size are never read back. Rate conversion is left to ALSA's `plug` layer. | 347–354 | Open the raw device; HuygenSync owns conversion (§8) |
| 19 | `--source` and stdin are parsed but never read; only TCP feeds the ring. | 375, 1704–1719 | Pluggable sources (§9) |

### Control loop

| # | Finding | Lines | Fixed by |
| --- | --- | --- | --- |
| 20 | The PID runs at 50 Hz on a value smoothed over about 2 s. Corrections accumulate before the measurement responds. | 1425–1437 | Controller bandwidth matched to the estimator (§6) |
| 21 | Each correction is a jump of up to 512 frames (10.7 ms), applied to one speaker at a time. Speakers are briefly misaligned on every correction. | 518–535 | Rate correction; one shared source correction (§6) |
| 22 | `snd_pcm_delay` is measured but unused. `floor_frames`, `headroom_frames`, `xruns` and `samples` are never used or updated. | 593, 654, 1638 | Measured position drives the loop (§6) |
| 23 | After an underrun the buffer refills and the PID rewinds about 170 ms in small hops. Recovery takes seconds and repeats audio. | 583–590 | Timestamped resync (§6) |
| 24 | Offset normalisation is written four times. Calibration resets `session_base_shift`, so cached offsets of absent speakers end up on a different baseline. | 937–952, 1139, 1207–1223, 1363–1379 | One offset store with an absolute reference (§11) |

### Calibration (parked on purpose)

The chirp is generated and correlated but never played: `ping_pos` is set at line 1061 and nothing reads it. That is intentional, so these are notes for when it returns.

| # | Finding | Lines |
| --- | --- | --- |
| 25 | The peak is taken from the rectified raw correlation, which oscillates at the chirp's carrier. It should be taken from the envelope. | 1125–1131 |
| 26 | The strongest peak wins, not the earliest. There is no confidence test, and the result is applied and cached unconditionally. | 1148, 1198 |
| 27 | One 1.5 kHz band per speaker. Speaker 5 sits at 13.5–15 kHz and speaker 8 at 22.5–24 kHz, the Nyquist limit. The microphone's negotiated rate is never checked. | 1001–1002, 1038 |

## 3. Why v12 works, and what that implies

v12 stays in sync because every stream is paced by one clock, the host's, and every buffer is equally full. Understanding that explains both its stability and its limits.

### What the code actually does

1. Each writer thread blocks in `snd_pcm_writei`. In steady state its ALSA buffer is full, so each write waits for the device to consume one period.
2. BlueALSA paces A2DP encoding from the host's monotonic clock. All Bluetooth streams therefore consume at the same rate on the host side. This is from knowledge of BlueALSA's design and should be confirmed by measurement in milestone M0.
3. The PID holds `write_pos − ring_read_pos` at 12 periods for every speaker. With equal buffer sizes, the frame leaving each ALSA buffer is the same frame, within the 1 ms deadband.
4. What remains is each speaker's downstream latency. It is roughly constant per connection, and `hw_offset_ms` absorbs it by hand.

### Three consequences

**The PID regulates the wrong thing.** Ring distance changes only when the producer and the host disagree about time: the Android sender's clock, Wi-Fi bursts, a stalled socket. That error is identical for every speaker. Correcting it N times, at N different moments, creates the inter-speaker error the system exists to prevent.

**Alignment depends on an assumption nobody checks.** If one buffer is not full, after an underrun or with a different negotiated size, that speaker is early by the shortfall. The code has the number that would reveal this (`snd_pcm_delay`) and does not use it.

**Speakers do not drift against each other on the host.** With A2DP the source is the clock master, and each speaker absorbs its own crystal error in its jitter buffer. Long-term stability across 5 speakers follows from this. It will not hold for wired outputs: a sound card, HDMI or USB device has its own clock and does drift.

### Design principles derived from this

1. **One timeline.** Every frame has a position on a master timeline and a scheduled presentation time.
2. **Measure position, do not infer it.** Each output reports queued frames with a timestamp.
3. **Separate common from differential error.** Source-clock mismatch is fixed once, at ingest. Per-device error is fixed per output.
4. **Correct by rate, not by jumps.** Jumps are a last resort for errors too large to slew.
5. **Downstream latency is an estimate with a source and a confidence,** not a single number typed by hand.
6. **Audio threads never lock, allocate, log or wait on I/O.**
7. **No shell, no string protocols.** System services are reached through their APIs; commands are typed and validated.
8. **The core knows nothing about ALSA, BlueZ or WASAPI.**

## 4. System overview

```text
+---------------------+  +---------------------+  +---------------------+
| huysyncctl CLI and  |  | Web UI on the same  |  | Windows desktop app |
| dashboard           |  | laptop              |  |                     |
+----------+----------+  +----------+----------+  +----------+----------+
           |                        |                        |
+----------v------------------------v------------------------v----------+
| Control and telemetry API: local socket or named pipe, HTTP/WebSocket |
+-----------------------------------+-----------------------------------+
                                    |
+-----------------------------------v-----------------------------------+
| libhuysync core (platform-neutral C++20)                              |
|                                                                       |
|  [Sources] ------> [Master timeline] ------> [Output chain per device]|
|  file, pipe,       one clock,                route, EQ, gain,         |
|  network, loopback one ring buffer           resampler                |
|                                                                       |
|  [Sync controller] [Latency estimator] [Device manager] [Config+store]|
|  DLL + PI per dev  reports, cache, mic hot-plug, reconn  profiles     |
+----------------+--------------------------------------+---------------+
                 |                                      |
+----------------v-----------------+  +-----------------v---------------+
| Linux backends                   |  | Windows backends                |
| ALSA, BlueALSA, ownership,       |  | WASAPI, WinRT Bluetooth,        |
| BlueZ over D-Bus                 |  | virtual audio endpoint          |
+----------------+-----------------+  +-----------------+---------------+
                 |                                      |
+----------------v--------------------------------------v---------------+
| Bluetooth speakers, built-in speakers, headphone jack, HDMI, USB      |
+-----------------------------------------------------------------------+
```

Frontends talk only to the API. The core talks only to backend interfaces. Audio flows left to right through the master timeline; the four lower components steer it without touching the audio path.

### Repository layout

```text
huysync/
  core/            libhuysync: no platform headers
    timeline/      ring buffer, positions, schedule
    sync/          delay-locked loop, controller, latency estimator
    dsp/           resampler, EQ, gain, limiter, routing
    calibration/   sweep generation, correlation, confidence gate
    engine/        threads, output lifecycle, parameter mailboxes
    api/           message schema, command executor, telemetry
    config/        config, profiles, device database
  backends/
    alsa/  bluealsa/  bluez/  linux_ownership/
    pipewire/      input only: the virtual sink's monitor
    wasapi/  winrt_bt/
    fake/          simulated devices for tests
  sources/         file, pipe, network, capture, loopback
  apps/
    huysyncd/  huysyncctl/  webui/  windows/
  drivers/windows/ virtual audio endpoint
  packaging/       deb, rpm, image, msi
  tests/           unit, simulation, hardware-in-loop
```

## 5. Audio engine

The engine is a set of single-purpose threads that share only lock-free structures. Internal audio is 32-bit float, stereo, 48 kHz.

### Threads

| Thread | Count | Priority | Does | May block on |
| --- | --- | --- | --- | --- |
| Ingest | 1 | Real-time, medium | Reads the source, converts format, resamples to the master clock, writes the timeline ring | The source |
| Output | 1 per device | Real-time, high | Waits for the device, reads the ring, runs the DSP chain and resampler, writes | The device, with a timeout |
| Sync | 1 | Normal | Reads each output's timing snapshot, runs estimators and controllers, publishes new ratios and targets | A 10 ms timer |
| Control | 1 | Normal | Executes API commands one at a time; owns device add and remove | Its command queue |
| Workers | Pool | Low | Calibration analysis, discovery, file decode, persistence | Anything |
| Frontend I/O | 1 | Normal | Sockets, WebSocket, telemetry fan-out | The network |

Real-time priority is requested per thread through rtkit on desktop Linux, `CAP_SYS_NICE` on appliances and MMCSS on Windows. Nothing runs under `sudo chrt`.

### Shared structures

- **Timeline ring.** One writer, many readers. The write position is a `std::atomic<int64_t>` frame count that never wraps in practice. Each reader owns its read position. A reader that falls more than the ring length behind detects it and resyncs alone; the writer never waits or drops.
- **Parameter mailboxes.** Control and sync publish to each output thread through single-slot atomics or a small single-producer queue: resample ratio, target offset, gain, EQ coefficients, routing. The output thread picks them up at a period boundary.
- **Timing snapshots.** Each output thread publishes `{timeline position written, frames queued, timestamp, xruns}` through a sequence-locked struct. Readers retry on a torn read; the writer never waits.
- **Wakeups.** Readers wait on a futex or eventfd signalled by the writer. There are no `usleep` polling loops.

### Lifecycle

An `Output` object owns its device handle, its thread and its DSP state. Adding a device builds the object off the audio path, then hands it to the engine in a single message. Removing one requests stop, joins the thread, then closes the handle. Slots are never reused in place, so finding 8 cannot recur.

All buffers are allocated when an output is created. Memory is locked with `mlockall` on Linux. The output path has no heap use after start.

## 6. Synchronisation

Every output is steered so that timeline frame *n* becomes sound at the same instant on every device. The master clock is the host's monotonic clock: `CLOCK_MONOTONIC` on Linux, QPC on Windows.

### The timing model

```latex
t_{\text{sound}}(d, n) = t_{\text{write}}(d, n) + \frac{Q_d}{f_d} + L_d
```

`Q_d` is the number of frames queued on the host for device *d* when frame *n* is written. `f_d` is the device's real consumption rate. `L_d` is everything after the host: codec, radio, the speaker's buffer and DSP. The first two terms are measurable on the host. `L_d` is not; §7 covers it.

The schedule is `T(n) = T0 + n / 48000 + G`, where `G` is the group latency. `G` is the largest `L_d` in the group plus a host buffer target plus headroom. It is the "startup offset" setting, exposed as Low, Balanced and Safe presets and as a number.

### Measuring the host side: where `snd_pcm_wait` fits

v12 learns timing implicitly, from when a blocking write returns. The new output loop makes it explicit.

1. Wait for the device with `snd_pcm_wait` (or `poll` on its descriptors) and a timeout. A timeout marks the device as stalled instead of hanging the thread.
2. On wake, read `snd_pcm_status` once. It returns available frames, delay and a timestamp taken together.
3. Feed the pair *(frames consumed, timestamp)* to a delay-locked loop. This is the standard technique from JACK: a second-order loop that turns jittery wake-up times into a smooth mapping between sample count and system time. The original paper reports jitter reduced by about a factor of 100.
4. The loop yields two numbers per device: the smoothed playback position and the rate ratio `f_d / 48000`.
5. Write only as many frames as the buffer target calls for. Buffers are held at a chosen level, not left to fill. A Bluetooth output keeps a deeper level (Low 80 ms, Balanced 120 ms, Safe 200 ms, against 20, 40 and 80 ms for the others), and `G` covers it. BlueALSA's ALSA plugin moves our buffer on from a thread of its own (`pcm-io`) in bursts; with 40 ms queued, that thread falling behind under load and then catching up drained the buffer, and the underrun moved the speaker's own jitter buffer off its calibrated delay (found on hardware, 2026-11-26). The daemon also has rtkit raise every `pcm-io` thread to the output threads' priority, since rtkit's priority does not pass to threads the plugin starts.

This gives exact host-side alignment without any acoustic measurement, continuous drift tracking for wired outputs, and stall detection. It replaces the part of v12 that relied on full buffers.

**What it cannot do.** With BlueALSA the PCM pointer advances when the plugin hands audio to the daemon, in period-sized steps. Nothing on the host observes the sound leaving the speaker. So `snd_pcm_wait` is a better answer to *when did the host release this frame* and no answer to *how long the speaker took*. It does narrow the error to the differences between the speakers' own latencies. Timing alone is therefore the default first tier: a group starts in rough sync with no test signal, and calibration refines it. M0 measures how close timing alone gets on the five test speakers.

On Windows the same loop is fed by `IAudioClock::GetPosition`, which returns a device position with a QPC timestamp.

### Control

The sync thread computes, per device, the error between predicted and scheduled sound time for the next frame to be written.

| Error | Action |
| --- | --- |
| Under 0.5 ms | Hold. Ratio returns to the measured device rate. |
| 0.5 ms to 40 ms | PI controller trims the resample ratio. Normal authority is ±0.1 %; catch-up authority is ±0.5 %, which closes 20 ms in 4 s without audible pitch change. |
| Over 40 ms, or after an underrun | Hard resync: compute the correct timeline position from the model, crossfade to it. One step, no hunting. |

An offset change from the user or from calibration changes the target, and the same controller slews to it. There is no delay line.

A change of `G` itself is different: an output with a longer latency joins, or the slowest one leaves, and every output is off by the same step at once. Left to the controllers, one output just over the resync threshold jumps while another just under it slews for seconds, and the group falls apart. So the sync thread makes every output jump by its error, and addresses the jump to one timeline position, the one ingest is writing at that moment, which no output has rendered yet. Each output makes the jump inside the block that reaches that position. Outputs that jump at the same timeline position are heard to jump together whatever their latencies; outputs that jumped at the same moment would be heard as far apart as their latencies differ (40 ms in the hot-plug simulation before this was done). Because every such step is a resync on every output, `G` does not follow a device's delay while playing: it is recomputed when the group or the mode changes, and otherwise only grows (with 20 ms to spare) when a device's delay no longer fits. A Bluetooth output's reported delay changes after an underrun or a stream restart; followed down and up again, it made the wired outputs jump over and over (found on hardware, 2026-11-26).

### The source side

A live source with its own clock (network sender, capture device, loopback) passes through one adaptive resampler at ingest. Its ratio is driven by the filtered fill level of the ingest buffer. This is the single place where source-clock mismatch is absorbed, so it never reaches the outputs. File sources are pulled at the master rate and need no resampler.

### Resampler

One variable-ratio resampler per output also converts 48 kHz to the device's native rate, so a 44.1 kHz A2DP link costs nothing extra. It sits behind an interface. libsamplerate and soxr are the candidates; a custom polyphase filter is an option if profiling demands it.

## 7. Downstream latency and calibration

`L_d` comes from a latency estimator that ranks five sources and keeps a confidence for each device. Acoustic measurement is the only source that sees the whole chain, so it is designed to be robust enough to trust.

### Sources of `L_d`

| Source | Sees | Needs | Role |
| --- | --- | --- | --- |
| Acoustic measurement | The full chain, plus sound travel to the microphone | A microphone and a few seconds of test signal | Ground truth |
| Cached measurement, keyed by device, codec and rate | The last ground truth | A previous calibration | Default at connect; carries a variance |
| A2DP delay report | What the speaker declares about itself | A speaker that implements AVDTP delay reporting | Prior when no measurement exists |
| Device database | Typical latency for a model and codec | A shipped or community table | Prior for unknown devices |
| Manual trim | The listener's ear | A click-track helper in the UI | Fallback and fine adjustment |

### The group: kind, automatic measurement, sync level

A group has a **kind**, stored in the configuration (`[group] kind`):

- `speakers` (default): the outputs are heard in a room. When an output without a measured latency joins a
  group of two or more, the daemon starts one acoustic calibration of the whole group by itself
  (`[group] auto_calibrate`, on by default). An output that joins by itself (hot-plug, below) is not measured. Requests that arrive before that run starts share it. No run is
  started when a latency was given by hand, when the output already has a measured latency, or when the
  caller says not to.
- `earphones`: the outputs sit in or on the ears, where a room microphone cannot hear them. The daemon never
  starts test sweeps for this kind; latencies come from the delay reports, the cache, the database or manual
  setting: `huysyncctl tune` is a terminal screen for setting each output's lag by ear against test ticks.
  Functions that use the earphones' own microphones are not designed yet: on Bluetooth they need the hands-free
  profile, which cannot run at the same time as A2DP on one device.

The **sync level** of a group is reported in `engine.status`, `group.list` and telemetry: the spread
(largest minus smallest) of the sync error over the outputs that are playing. The target is **10 ms**, and
5 ms or less is reported as tight: `in_sync` (<= 5 ms), `acceptable` (<= 10 ms), `out_of_sync`, `settling`
while an output has not locked, `idle` for an empty group. The spread is the daemon's own figure: it says how
well each output follows the position the daemon asked of it, and equals what is heard only if the
latencies are right. So the level carries a **basis**, the weakest among the playing outputs: `measured`
(acoustic or cached measurement), `reported` (delay report) or `assumed` (database or default).

BlueZ exposes the delay report as the `Delay` property of [MediaTransport1](https://manpages.ubuntu.com/manpages/resolute/man5/org.bluez.MediaTransport.5.html), in tenths of a millisecond, alongside a `DelayReporting` flag. Coverage and honesty among low-cost speakers are unknown; milestone M0 surveys the five test speakers. A latency database is not a new idea: [AmpMe is reported to use one](https://whatsyourtech.ca/?p=34214).

### Why acoustic measurement is hard, and the answer to each problem

| Problem | Effect in v12's scheme | Design answer |
| --- | --- | --- |
| One band per speaker | Bands run out at 5 speakers. Each speaker is measured where its group delay differs, so the comparison is biased. | Every speaker plays the same sweep, 400 Hz to 8 kHz. Speakers are separated in time, not frequency. |
| Codec and small drivers | High bands are removed by SBC or not reproduced. | The sweep stays inside the band every A2DP codec and small driver passes. |
| Amplifier mute gates and fade-in | The start of a signal is swallowed. | Keep v12's idea: about 700 ms of low-level pilot noise before each sweep. |
| Room reflections | A reflection can be stronger than the direct sound. The strongest peak is then late by milliseconds. | PHAT-weighted correlation to sharpen peaks; take the earliest peak within 10 dB of the maximum. |
| Carrier-cycle ambiguity | Peak-picking on a rectified band-limited correlation can land on the wrong cycle. | Take the envelope of the analytic signal. In the frequency domain this is zeroing the negative frequencies before the inverse FFT. |
| No confidence test | A missed detection writes a random offset to the cache. | Require a peak-to-floor ratio. Repeat three times and take the median. Reject a spread above 2 ms. A failed run changes nothing. |
| Programme audio is playing | Music masks the probe. | Duck the programme by 12 to 20 dB during the sweep, or pause it. A 300 ms sweep over 7.6 kHz has about 33 dB of processing gain. |
| Speaker nonlinearity and limiters | Distortion products smear the peak. | Exponential sweeps place harmonic distortion at separate times after deconvolution, away from the main peak. Play at a moderate level. |
| Microphone position | Sound travels about 2.9 ms per metre. A microphone beside one speaker favours it. | Decide what is being aligned: arrival at the listening position. Use the laptop's built-in microphone, with the laptop at the listening position. A USB microphone is optional. |
| Microphone clock and rate | A 44.1 kHz microphone read as 48 kHz scales every delay by 8 %. | Read back the negotiated rate and resample. Drift over a 6 s capture is under 0.3 ms at 50 ppm. |
| Latency changes on reconnect | A cached value may be stale by an unknown amount. | Store a variance per device. Offer a one-sweep verify after reconnect. |
| The test is audible | Users avoid running it. | Eight speakers finish in about 6 s. An inaudible mode is a research item, below. |

Reverberation is the dominant error source in the time-delay literature. [Reflections can exceed the direct path](https://ict.usc.edu/pubs/HYBRID%20ALGORITHM%20FOR%20ROBUST,%20REAL-TIME%20SOURCE%20LOCALIZATION%20IN%20REVERBERANT%20ENVIRONMENTS.pdf) when the source is directional or obstructed, which describes a portable speaker facing away from the microphone.

### The procedure

1. The engine schedules one sweep per speaker on the master timeline, staggered by a known interval. Each sweep is mixed in after that speaker's DSP chain, so it travels the same path as music.
2. One continuous recording captures all of them.
3. For each speaker: arrival time minus scheduled time equals `L_d` plus travel time plus a constant from the microphone path. The constant is the same for every speaker and cancels in the differences.
4. Results pass the confidence gate, then go to the estimator and the device database.

Because only differences matter, the microphone needs no clock agreement with the outputs. The daemon records directly from the laptop's capture device, so no browser audio processing is involved.

For larger groups, sweeps can overlap. The [multiple exponential sweep method](https://aes2.org/publications/elibrary-page/?id=14190) interleaves and overlaps sweeps for many loudspeakers and reports a fourfold reduction in measurement time. Plain staggering is the first implementation.

### Alternatives considered

- **Host timing only (`snd_pcm_wait`, `snd_pcm_delay`).** Necessary and adopted in §6, but blind past the host.
- **Delay reports only.** Free and silent, but optional in the standard and self-declared. Used as a prior.
- **Programme audio as the probe.** All speakers play the same signal, so one microphone cannot tell them apart. Two research routes exist: a low-level pseudo-noise signature per speaker integrated over minutes, or watching the autocorrelation of the microphone signal while nudging one speaker's delay by a known amount. Either would allow silent, continuous tracking. Neither is committed; both are slotted after the first Windows release.
- **PipeWire's `combine.latency-compensate`.** It [uses delay buffers to match stream latencies](https://docs.pipewire.org/page_module_combine_stream.html), and so depends on what each device reports. It is the baseline HuygenSync must beat, not a replacement.

## 8. Device layer

Every output, Bluetooth or wired, implements one interface, and the user picks any mix of them into a group. The core sees no platform types.

### Interfaces

```cpp
struct DeviceInfo {
  DeviceId id;            // stable: BT address, endpoint id, or card+device
  DeviceKind kind;        // bluetooth, builtin, jack, hdmi, usb, virtual
  std::string name;
  std::vector<uint32_t> rates;
  std::vector<Codec> codecs;                  // bluetooth only
  std::optional<Duration> reported_latency;   // delay report, if any
};

class OutputDevice {
 public:
  virtual Result<StreamFormat> open(const StreamRequest&) = 0;
  virtual WaitResult wait_writable(Duration timeout) = 0;
  virtual TimingSnapshot timing() = 0;        // queued frames + timestamp
  virtual Result<size_t> write(std::span<const float> frames) = 0;
  virtual void close() = 0;
};

class DeviceProvider {            // one per backend
 public:
  virtual std::vector<DeviceInfo> enumerate() = 0;
  virtual Subscription on_change(DeviceCallback) = 0;
  virtual std::unique_ptr<OutputDevice> create(const DeviceId&) = 0;
};

class BluetoothManager {          // scan, pair, trust, connect, codec
  // asynchronous; every call returns a job with progress events
};
```

### Device state machine

Discovered, Paired, Connecting, Opening, Priming, Locked, Degraded, Lost. A write error or a `wait_writable` timeout moves a device to Lost. Lost devices reconnect with backoff and rejoin through Priming, where they are muted until within 40 ms of schedule. Every transition is an event on the API.

### Hot-plug

Providers report devices that appear, go away or change. The API answers on its control thread:

- A member of the group that was lost and is reported back is reopened at once, not when its backoff runs out.
- An output the group had before (it is **known**) joins by itself with the settings it had: gain, mute, matrix, balance, polarity, equaliser, crossover, trim. The daemon keeps that list in `members.toml` in its state directory, written at most once a second and when it stops. Taking an output out with `group.remove` forgets it; loading a profile makes the profile's members the known ones, so a member missing at that moment joins when it appears. `[group] auto_join` (on by default) switches this off; then devices are only announced. No acoustic measurement is started by an automatic join: the output had its latency before, and a sweep would interrupt the music.
- Anything else is only announced, as a `device_changed` event with `known` and `in_group`.
- An output that starts to play, after joining or after a drop-out, fades in over 300 ms (the daemon's setting; `EngineConfig::fade_in`).
- Each output carries a **health** rating, `good`, `fair` or `poor`, from what went wrong in the last minute (underruns, resyncs, reconnects, and whether it is away now), and the battery level of a Bluetooth speaker that reports one (BlueZ `Battery1`).

The ALSA provider does not report changes (a USB sound card plugged in is seen by the next `device.list`, not announced); the BlueALSA provider does.

### Linux backends

| Backend | For | Notes |
| --- | --- | --- |
| ALSA | Built-in speakers, headphone jack, HDMI, USB | `hw:` devices opened directly. These have independent clocks; the per-output resampler tracks them. |
| BlueALSA | Every Bluetooth speaker | Opens the raw `bluealsa` PCM type. The [predefined `bluealsa` PCM is a `plug` wrapper](https://manpages.ubuntu.com/manpages/noble/man7/bluealsa-plugins.7.html) that converts silently, which v12 used. BlueALSA is MIT-licensed and runs as its own service. |
| BlueZ over D-Bus | Scan, pair, trust, connect, delay reports | Through sd-bus. Replaces every `bluetoothctl` call. |
| Ownership | Taking the outputs from the desktop sound server and giving them back | Through sd-bus. See "Ownership" below. |
| PipeWire (input only) | Audio from other applications | The "HuygenSync" virtual sink and its monitor, read as a source. PipeWire is never an output. |

**Why no sound server in the output path** (decided 2026-11-13, replacing the earlier "PipeWire first" design). The first run on real speakers went through one `pw_stream` per sink. PipeWire decides when audio is consumed, how large the quantum is and what its Bluetooth node buffers; the daemon could only observe that afterwards. A Bluetooth sink showed a graph delay larger than the whole buffer target. v12 worked because it owned the devices. So while the daemon runs it has exclusive control of every output it manages, and other applications reach those speakers only through the HuygenSync sink. This is an accepted cost. The condition attached to it is that stopping the daemon restores the desktop exactly.

A later, optional stage replaces BlueALSA with the daemon as its own A2DP endpoint (BlueZ `MediaEndpoint1`, SBC through the system's shared `libsbc`, its own packet pacing). The Bluetooth output stays behind `OutputDevice` so that this is a swap, not a redesign.

### Ownership

`DeviceOwnership` is a core interface with a fake; the Linux implementation uses sd-bus, and ALSA's mixer interface for step 3.

Takeover, in this order:

1. **Wired cards.** Claim `org.freedesktop.ReserveDevice1.Audio<N>` on the session bus and ask the holder to release. This is the reservation protocol the sound server already honours for JACK. Nothing is written to disk, and the card goes back by itself when the daemon's bus name disappears, including after `SIGKILL`.
2. **Bluetooth.** The sound server's Bluetooth monitor and BlueALSA cannot both hold A2DP. The daemon writes one file of its own, `~/.config/wireplumber/wireplumber.conf.d/90-huysync-takeover.conf`, which disables the monitor; restarts `wireplumber.service` and starts `bluealsa.service` through systemd's D-Bus API; then reconnects the speakers that were connected.
3. **Mixer.** Last, and only for cards reserved in step 1: the playback switches (Master, Speaker, Headphone and the like) are turned on, the capture switch is turned on, the capture volume is set to 60 % of its range and microphone boosts to their minimum. Playback volumes are not changed. The settings found before takeover are stored in the journal entry and written back at release. A mixer that cannot be set is reported as a problem and does not fail the takeover.

Rules:

- Every action is written to a journal in the state directory **before** it is made, and every action has a tested undo. Release is the journal replayed backwards. An undo that fails stays in the journal and is tried again, with one exception: a speaker that does not reconnect to the desktop (switched off, out of range) is reported and dropped from the journal, because no later try can succeed and nothing of the desktop's is left changed.
- Release runs on normal exit, on `SIGINT` and `SIGTERM`, and when start-up fails part-way. After a kill the journal survives: the next start, or `huysyncd --release`, restores first. The systemd user unit runs `huysyncd --release` in `ExecStopPost`.
- The daemon never edits or deletes a file it did not create, and refuses to take over if a file with its takeover name exists that it did not write.
- The user is told what to expect: desktop audio drops for about a second at takeover and at release, and Bluetooth speakers reconnect.

Not yet measured, to be settled in M0: whether restarting WirePlumber is the only way to drop its Bluetooth monitor; whether starting `bluealsa.service` from a user session needs a polkit rule installed by the package; whether the BlueALSA ALSA plugin reports delay finely enough or the daemon must use BlueALSA's D-Bus PCM interface.

### Windows backends

| Component | API | Notes |
| --- | --- | --- |
| Outputs | WASAPI shared mode, event-driven | One render client per endpoint. Each connected Bluetooth speaker is its own endpoint. |
| Timing | `IAudioClock` | Position plus QPC timestamp, feeding the same loop as §6. |
| Enumeration | MMDevice with notifications | Covers built-in, jack, HDMI, USB and Bluetooth endpoints. |
| Bluetooth | WinRT `Windows.Devices.Enumeration` and `Windows.Devices.Bluetooth` | Scan, pair and connect. |
| System audio | A signed virtual audio endpoint driver | Applications play to "HuygenSync"; the service reads it. WASAPI loopback is the driverless fallback, with the limit that the looped-back device itself plays undelayed. |

### Radio capacity

Five speakers on one adapter is a measured result, not a guaranteed limit. Not built yet: a warning before adding a speaker that will not fit. The device manager supports several adapters and assigns speakers across them. A bitrate governor lowers codec quality as the number of streams per adapter grows, and reports why.

## 9. Audio sources

Sources implement one `AudioSource` interface and can be switched while playing, with a crossfade.

| Source | Clock | Notes |
| --- | --- | --- |
| System audio | Host | The "HuygenSync" virtual sink on PipeWire, read through its monitor (PipeWire is an input here, never an output), or the virtual endpoint on Windows. The sink reports the group latency, so video players that honour sink latency can delay their picture. |
| File or playlist | Pulled | Decoded with FFmpeg's libraries on a worker thread. No ingest resampler needed. |
| Pipe or stdin | Sender | Raw PCM with a declared format. Restores the `ffmpeg … \| huysyncd` workflow from `commands.txt`. |
| Network | Sender | A small framed protocol over TCP: format header, then length-prefixed blocks. Requires a pairing token. This replaces the open port 9878. |
| Capture device | Device | Line-in, a USB turntable, an HDMI extractor. |
| Plugin | Varies | A stable C ABI for third-party sources such as a Spotify Connect or AirPlay receiver. Not in the first release. |

Each source declares rate, channels and sample format. Ingest converts to the internal format, so 44.1 kHz and 24-bit inputs are accepted.

### Watch: sound for a picture (U18)

A video's sound is an ordinary pulled source (FFmpeg, opened at a media time). The ingest keeps the
**source anchor**: the time-line position of the current source's frame 0 (frames written from it,
counted back from the write position, so it stays true across a forward skip). With the schedule's
`sounding_position(t)` it gives the media time heard at `t`, which is all a picture needs to follow the
sound (HuygenSync's own player) or the sound needs to follow a picture played elsewhere (a TV, through
`TvFollower`, by re-seeking the source). The TVs (Google Cast, DLNA) and the media server that hands them
the file are backends behind `api::TvFinder`, `api::VideoTarget` and `api::MediaServer`
(`include/huysync/api/watch.hpp`). Plan and review: `docs/WATCH_PLAN.md`.

## 10. Per-output processing and quality

Each output runs the same fixed chain, and every stage is adjustable while playing. Stages marked (P*n*) are
part 2 of the implementation plan and are not built yet.

1. **Matrix.** A 2x2 gain matrix from the source's left and right to the output's left and right, with
   balance and polarity. The four fixed routes (stereo, left only, right only, mono sum) are presets of it.
   (P2; today the four routes are the only choices.)
2. **Crossover.** Optional Linkwitz-Riley high-pass and low-pass per output, so that one speaker can carry the
   bass and the others the rest. (P3)
3. **Equaliser.** Up to ten parametric bands as biquads, with presets. Coefficient changes are crossfaded. A
   second equaliser of the same kind is shared by the whole group. (group EQ: P3)
4. **Dynamics.** A compressor shared by the group: feed-forward, stereo-linked, soft knee, with attack,
   release and makeup gain. Its static curve (output level against a steady input level) is exactly its
   definition; attack and release only set how fast it gets there. Night mode is one setting of it
   (threshold -30 dB, ratio 4, knee 10 dB, 9 dB makeup): quiet passages come up, loud ones go down.
5. **Gain.** Ramped over 20 ms. A group master volume scales all outputs.
6. **Level match and room correction.** A room measurement (`room.measure`) plays a one-second sweep from
   50 Hz to 16 kHz on each speaker, twice, and divides what the microphone heard by the sweep (1/6-octave
   smoothing): each speaker's frequency response and level at the listening position. Because the sweep
   is mixed in after the chain, this is the speaker and the room alone. The proposal (`room.proposal`)
   holds, per speaker, an equaliser of up to eight peaking bands that flattens 100 Hz to 10 kHz (boosts
   capped at +6 dB, cuts at -15 dB, deviations under 0.75 dB left alone) and a gain that brings it down to
   the quietest speaker, with the response before and as it would be after. `room.apply` puts the
   equalisers in place of the outputs' own and sets the gains; `room.undo` puts back what was there. In
   the simulated room the corrected responses end within 0.4 dB of flat and the levels within 0.01 dB.
   The probe is interpolated with six-point Lagrange when it is mixed in: a straight line between samples
   lost up to 2 dB at 10 kHz, which a correction would then have boosted.
7. **Limiter.** A soft limiter in place of v12's hard clip.
8. **Resampler.** Drift and rate conversion, from §6.
9. **Format.** Dither to the device's bit depth, then a clamp to full scale: resampling a limited signal
   can overshoot slightly between its samples (seen in the scene tests at 1.0000001), and nothing beyond
   full scale is handed to a device.

All parameters of the chain travel as one fixed-size value through a mailbox, so the output thread never
waits. What is computed for display only (peak and RMS level, limiter gain reduction, a block of samples for
the spectrum) leaves the output thread through a lock-free snapshot; the spectrum itself is computed on a
thread that is not real-time. (P2)

**Roles and layouts.** A layout names what each speaker is (left, right, centre, subwoofer, full) and sets
the matrix and crossover of each from that. (P3)

**Source loudness.** Before the timeline, the ingest thread can even out the loudness of what plays
(ITU-R BS.1770 K-weighting; the estimate follows the 3 s short-term loudness with a 3 s time constant; gain
within -20..+15 dB towards a target, -18 LUFS by default). Silence and moments 20 LU under the short-term
loudness do not move it. Two tracks 20 LU apart end within 0.1 LU of each other in the unit test.

**Scenes.** A scene is a named snapshot of how the group sounds: each output's settings (gain, mute,
matrix, balance, polarity, equaliser, crossover, trim), the group's volume, equaliser, compressor and
loudness. Applying one crossfades: gains and the volume move in even decibel steps and matrices linearly
over the crossfade (2 s by default), equalisers, crossovers and the dynamics are set at the start (they
crossfade by themselves), a polarity flip happens at the end, and at the end everything is set exactly as
stored. A scene does not change who is in the group (profiles do); outputs it does not know keep their
settings, and members it has that are not in the group are reported as missing. A scene can be applied
every day at a local time (`scene.schedule`, with a 3 s crossfade). Scenes are stored like profiles, in
`scenes/` in the state directory.

**Sleep timer.** After the chosen time the group's volume fades out over the last 30 s (even decibel steps
down to -60 dB), the source stops, and the volume is put back for the next time.

### Quality settings

| Setting | Choices | Trade-off |
| --- | --- | --- |
| Bluetooth codec | Whatever the backend and speaker both offer: SBC at several bitrates, AAC, aptX, LDAC | Higher bitrate uses more radio time, which limits the speaker count |
| Codec policy | Fixed, or automatic with the bitrate governor | Automatic keeps a large group stable |
| Resampler quality | Fast, Balanced, Best | CPU per output |
| Latency mode | Low, Balanced, Safe, or a number in ms | Lower latency leaves less margin for radio dropouts |
| Output rate | Native, or forced | Native avoids a second conversion |

## 11. Configuration and persistence

Settings live in three stores, and every value can also be changed at run time through the API.

| Store | Format | Holds |
| --- | --- | --- |
| Config | TOML, versioned schema | Defaults: latency mode, resampler quality, API binding, sources, controller gains |
| Profiles | TOML, one per group | A named group such as "Living room": member devices, routing, gain, EQ, trims |
| Scenes | TOML, one per scene | How the group sounds: each output's settings, volume, group EQ, compressor, loudness, an optional time of day |
| Known outputs | TOML, one file (`members.toml`) | Each output the group has had, with its settings, for hot-plug |
| Device database | JSON | Per device, codec and rate: latency mean, variance, source, time measured, reconnect count |

Paths follow each platform: `/etc/huysync` and the XDG state directory on Linux, `%ProgramData%` and `%AppData%` on Windows. Writes go to a temporary file and are renamed into place, so a crash cannot leave a half-written file.

Latencies are stored as absolute values, not relative to a session baseline. Normalisation to the fastest device happens in one function when a group starts or changes. This removes finding 24. A one-time importer reads `bluealsa_offsets.cache`.

## 12. Control and telemetry API

One message protocol serves the CLI, the web UI and the Windows app, over two transports. The Flask sidecar and the UDP text protocol are retired.

### Transports

| Transport | Used by | Access control |
| --- | --- | --- |
| Unix domain socket on Linux, named pipe on Windows | CLI, TUI, Windows app | File permissions or pipe ACL |
| HTTP and WebSocket from an embedded server | Web UI in a browser on the same laptop | Bound to localhost only. A per-session token stops other local users and web pages from calling it. |

### Message kinds

Messages are JSON, modelled on JSON-RPC 2.0, with a version field.

- **Request and response.** `group.add_device`, `device.set_gain`, `engine.set_latency_mode` and so on. Every parameter has a type and a range; out-of-range input is rejected, not clamped silently.
- **Jobs.** Scan, pair, calibrate and verify return a job id at once. Progress, result and cancellation arrive as events.
- **Events.** State changes: device state, group membership, source change, job progress, warnings.
- **Telemetry.** A client subscribes with a rate, up to 20 Hz. Each snapshot carries, per device: sync error in ms, resample ratio in ppm, queued ms, underruns, state, latency estimate with its source and confidence. Per engine: source level, ring fill, group latency.

**One state, every frontend (P1).** `state.get` returns everything a user can change: the group, every
output's chain parameters, the source, scenes. Each request that changes something is followed by an event
carrying the changed part. A frontend holds one copy of that state, applies events to it and draws it; it
never reconstructs state from telemetry. Telemetry carries only what is measured.

As built: the daemon keeps the state it last announced. After every executed request, posted task and tick
it builds the state again; if it differs, it sends one `state` event `{revision, patch}`, where `patch` is a
JSON merge patch (RFC 7386: members to set, `null` for members to remove) and `revision` goes up by one.
Nothing is sent when nothing changed, so a change made by the engine itself (an output that locks or drops)
is announced the same way as one a client asked for. No value in the state is ever `null`. `state.get`
returns the state with its revision; a client that sees a gap in the revisions asks again.

**The schema is data (P1).** Each method's parameters, types and ranges are declared once, where the handler
is registered. The same declaration validates requests, is exported by `huysyncctl api-schema`, and generates
the web client's types and the API reference. A test fails if a handler accepts what its declaration does not.

As built: the executor checks the request against the declaration before the handler runs, so a handler only
ever sees valid parameters. `api.schema` returns the declarations and the list of event types;
`docs/api-schema.json` and `docs/API.md` are that answer, committed, and a test fails when they are stale
(`scripts/update_api_docs.sh` rewrites them). The area before the dot in a method's name is its feature: the
executor asks `Entitlements` about it first and answers `permission` when it is not included. The daemon
passes no `Entitlements`, which allows everything.

### Command groups

| Group | Examples |
| --- | --- |
| `engine` | status, set latency mode, set resampler quality, shutdown |
| `source` | list, select, configure |
| `device` | list all outputs, scan, pair, connect, forget, set codec |
| `group` | add or remove a device, load or save a profile, set the group's kind, read its sync level |
| `output` | gain, mute, route, EQ, trim |
| `calibration` | start, verify, cancel, upload recording, last report |
| `telemetry` | subscribe, unsubscribe |

### Execution

All requests run on the control thread, one at a time. Two clients cannot start overlapping calibrations, and a scan cannot race a hot-plug. The control thread never touches audio buffers; it publishes parameters as described in §5.

Device I/O is the one thing that leaves the control thread. Adding an output (`group.add`, a profile's members, a known speaker coming back) used to find and open its device there, which held every other request for the length of the open: 20 to 30 ms on the simulated backend, hundreds on a Bluetooth link. Now each zone has a device opener, a worker thread of its own, and an add goes in steps: the checks on the control thread, which also lists the output as joining (`state.group.joining`); finding and creating the device on the opener; seeding its latency and building the engine's output on the control thread (`Engine::prepare_output`, which reads the group's gain and equaliser, the control thread's to read); opening it on the opener (`PreparedOutput::open`); and handing it to the engine on the control thread (`Engine::commit_output`). The request's reply is given then: the executor lets a handler take its reply (`CallContext::defer`) and answer later with the request's id, which clients match as they match any reply. Every change to the group still happens on the control thread, one at a time; meanwhile other requests are answered. An add that the group no longer wants when its device opens (the output was taken out, a profile replaced the group, the outputs were given back to the desktop) is dropped, and dropping it closes the device; `ownership.release` starts behind whatever the opener holds, so nothing is opening when the outputs go back. A reply that is never given (the daemon stopping with the work out) answers "cancelled".

The daemon can also expose counters on a Prometheus endpoint for long-running installs.

## 13. Frontends

No frontend contains engine logic; each is a client of the API in §12.

| Frontend | Platform | Built with | Scope |
| --- | --- | --- | --- |
| `huysyncd` | Linux | The core library | The daemon. Runs as a systemd user service. |
| `huysyncctl` | Linux, Windows | C++ | Scriptable commands; `top`, a live table; `tune`, lag by ear. |
| `huysyncctl ui` (P2 onward) | Linux | C++ with FTXUI (MIT) | The full interactive terminal UI: Now (with each speaker's details), Speakers, Sound, Room, Tune, System, and a `:` command line that runs the CLI's own parser. Keyboard and mouse. `tune` becomes one of its tabs. |
| Web UI (P7, redesigned in P13) | Any browser on the same machine | React 19, TypeScript and Vite, with HuygenSync's own small component kit (`src/ui/`, "Glaze": glass chrome over a themed wallpaper, near-solid material under content, six themes, dark and light); the curves, spectrum and meters are drawn on Canvas. Built once in `apps/webui/`; the bundle (`dist/`: `index.html`, `app.js`, `style.css`, `favicon.svg`) is committed and served by the daemon, so users need no Node. | Overview (sync, source, every output live, spectrum), Mixer, Equalizer (curve as it will play), Scenes & sound, Room (before and after), Devices, Tune, Settings, and a first-run wizard. |
| HuygenSync for Windows (P8) | Windows 10 and 11 | A Windows service hosting the core (`huysync-service`), and `huysync-app`: a WebView2 window with a notification-area icon showing the same web bundle from a local virtual host. The page's API messages go through WebView2's message channel to the app, which carries them over the service's named pipe (`apps/webui/src/api/bridge.ts` is the page's end, unit-tested on Linux) | One interface on every platform; the Windows-only code is one file of window, tray and pipe plumbing. The WinUI 3 stub is removed. Written on Linux, never compiled or run. |

Each terminal and web screen is split the same way: a pure model (state in, requests out), a pure renderer,
and a thin adapter for the terminal or the browser. The first two are unit-tested; the adapter is exercised
in a pseudo-terminal or a headless browser against the simulated daemon.

The web client's methods, parameter types and limits are generated from the API schema
(`scripts/gen-api.mjs` writes `src/api/methods.gen.ts` from `docs/api-schema.json`; the check fails when it
is stale), so a call the daemon would refuse by name or type does not compile. The page follows the state
with `state.get` and the `state` events' merge patches (asking again when a revision is missed) and
draws telemetry at 12 Hz. The equaliser curve is computed in the browser with the same filter designs as
the daemon; the browser test checks it against `output.response` (equal to 3e-10 dB). The page runs under
the daemon's content security policy (`default-src 'self'`, plus `font-src data:` for the two fonts inlined into the stylesheet): no inline
script or style, nothing fetched from another machine.

### Glaze: the look of the web UI and the terminal UI

Function first: tables, sliders and toggles that are the native elements they look like, every area on a
key (1 to 8), state as a dot and a word (filled, ring, cross: never colour alone). Frosted glass only on
the chrome (sidebar, toolbar, notices); everything you read sits on near-solid material, so text passes
WCAG AA on any wallpaper. A theme is the whole environment: wallpaper, glass, material, text levels, one
accent, state colours re-tuned for its contrast, and one colour per output. Six themes, two light
(Porcelain, Sand) and four dark (Dusk, Graphite, Moss, Ember), plus Auto (Dusk or Porcelain, following
the system); the viewer also picks how much glass (full, reduced, off) and the density. The themes live in
`apps/webui/src/ui/themes.ts`, become CSS variables on `<html>`, and are checked by `themes.test.ts` (every
text level on material and on glass, over the wallpaper's base and its strongest tint, at least 4.5:1).
The terminal UI uses the same themes by name (`huysyncctl ui --theme NAME`, `HUYSYNC_THEME`, `:theme`),
in 24-bit colour that FTXUI reduces for the terminal, with the same roles: values bright, labels quiet,
rules faint, the accent on the current tab, the selection and the value the keys change. Auto picks a
light theme on a light terminal (`COLORFGBG`). The fonts named (Onest, JetBrains Mono) are used when
installed; they are not bundled (licence: see PROGRESS.md), so the system UI and monospace fonts stand in.

### Lip-sync and the source mixer

A player that plays into HuygenSync is heard one *lip-sync latency* later: the group latency plus how far
ahead of the schedule a live source is written (`api::lipsync_latency`). Whenever it changes by a
millisecond or more the API tells every `source::LatencyReporter`:

- the PipeWire backend sets it as the "HuygenSync" sink's process latency (`SPA_PARAM_ProcessLatency`),
  so players that ask their sink how late it is hold the picture back by themselves (platform level,
  never run: whether PipeWire passes it on to the player is checked by the owner);
- `config::LipsyncFile` writes `huysync/lipsync.json` next to the control socket
  (`$XDG_RUNTIME_DIR/huysync/lipsync.json` normally) and removes it when the daemon stops; the mpv and VLC
  add-ons in `addons/` read it and set the player's audio delay, for setups where the platform figure
  does not reach the player.

`state.get`, `engine.status` and telemetry carry it as `lipsync_ms`, and every UI shows it, so it can be
typed into any other player too.

A source of kind `mix` (`sources::MixSource`) plays up to eight sources at once, each with its own gain
(changed while playing with `source.set_mix_gain`), and can duck: while one of them (the voice) is above a
threshold, the others go down by a set depth with an attack and a release. Every source of a mix must run
at 48 kHz; a live one that delivers less than asked adds silence for the rest of that block.

### The phone remote (P10)

Off unless the daemon is started with `--remote` (or `[api] remote = true`). Then the web server opens a
second listener, on port 7480 by default and on every address unless `--remote-bind` names one. It is a
separate listener so its rules cannot weaken the computer's own:

- **Who may connect:** private and link-local addresses only (10/8, 172.16/12, 192.168/16, 169.254/16;
  loopback for tests). Anyone else is closed on accept.
- **Host and Origin:** the Host must name one of this machine's private addresses (container and
  virtual-machine bridges are skipped), and the Origin must be that same host. The policy's
  `connect-src` names that host.
- **Tokens:** the session token does not work there. A phone pairs with an 8-character one-time code
  shown on the computer (`remote.pair`, from the web UI's Settings or `huysyncctl remote pair`). The code
  lasts five minutes, works once, and is cancelled after five wrong tries. The phone gets a 256-bit
  device token, which it keeps in its browser.
- **Storage:** only the SHA-256 digests of device tokens are stored (`remotes.toml`), and
  `remote.revoke` ends a device's access.
- **Restricted clients:** the transport marks these clients `restricted()`. The server refuses them
  `engine.shutdown`, `config.set`, `ownership.takeover` and `.release`, `remote.pair` and `.revoke`, and
  `zone.remove` (`api::restricted_method`). `remote.status` tells a page which kind of client it is, so
  a phone is not shown those controls.
- **No encryption:** the traffic is not encrypted (a browser would refuse a self-signed certificate,
  and a phone cannot be given one), so it is for a trusted home network. The documentation says so.

### Every feature in every interface

Each user-facing API method is reachable from the CLI, from the terminal UI and from the web UI (and so the
Windows app, which shows the web UI). `scripts/check_parity.py`, part of the gate, fails when one is not.
It counts a method as reached when its full name is written in that interface's sources (names are never
put together from pieces there). The terminal UI reaches the CLI's commands through its `:` command line,
which runs the CLI's own parser; its screens cover the rest by keys. Exceptions are listed in the script
with their reasons: plumbing every client uses (`state.get`, `telemetry.*`, `api.schema`), the EQ curve the
web UI computes itself.

### Zones

A zone is a group with its own engine, outputs and source; the daemon starts with one, `main`, and more
are made with `zone.create` (kept in `zones.toml` in the state directory). The API server holds a zone
for each: its handler context, command executor, jobs, telemetry and tick are the zone's, so every command
works the same in every zone. A request names its zone with a `"zone"` member next to `"huysync"`; without
one it goes to main, so clients that know nothing of zones are unchanged. Events and telemetry carry the
zone's name and go only to clients that have sent that zone a request. An output plays in one zone at a
time: adding one that another zone holds is refused with that zone's name, and `device.list` shows it.
The extra zones share the devices, sources and stores but not main's remembered members (auto-join) nor
the lip-sync report on the HuygenSync sink. `huysyncctl --zone NAME` and the web UI's zone switcher talk
to a zone; `zone.remove` (asked of another zone) stops one and frees its outputs.

### Doctor

`system.doctor` (and `huysyncctl doctor`, and the Settings tab's health check) turns what the daemon knows
into findings a person can act on, each with a stable code, a severity, a title and a fix: what the
takeover could not do (a busy card, a mixer, Bluetooth not available, a speaker that did not reconnect,
an incomplete release), outputs that are with the desktop, an empty group, outputs waiting to rejoin, no
source or a silent one, the volume at zero, lost, unstable or muted outputs, delays that are only assumed,
the group out of sync, and no microphone. `huysyncctl doctor` also reports a daemon that is not running.
The diagnosis is a pure function (`api::diagnose`).

## 14. Packaging and distribution

The build is CMake with C++20, dependencies through vcpkg, and CI on GCC, Clang and MSVC.

| Target | Package | Details |
| --- | --- | --- |
| Debian, Ubuntu | `.deb` in an apt repository | systemd user unit; real-time priority through rtkit. |
| Fedora, openSUSE | `.rpm` | Same unit. |
| Arch | AUR recipe | Community channel. |
| Windows | MSI built with WiX, published to winget | Installs the service, the app and the signed virtual audio driver. The driver needs an EV certificate and Microsoft attestation signing. |

The core library is also installable on its own, with headers and a CMake config, so other projects can embed it.

## 15. Testing and observability

The sync logic is tested without hardware, against simulated devices, so it runs in CI on every commit.

| Layer | Method |
| --- | --- |
| Core units | Ring, delay-locked loop, PI controller, latency estimator, offset store, API parser. Property-based tests for the ring and the parser. |
| Sync, simulated | `FakeOutput` devices with configurable clock error in ppm, latency, wake-up jitter, underruns and disconnects. Tests assert convergence time and steady-state skew. |
| Calibration, simulated | Synthetic room responses with reflections stronger than the direct path, an SBC encode and decode round trip, added noise and music. Tests assert error and that bad runs are rejected. |
| Memory and threads | AddressSanitizer, UndefinedBehaviorSanitizer and ThreadSanitizer builds in CI. Fuzzing on the API and the network source. |
| Hardware in the loop | A multichannel interface records every speaker through one clock. This measures true skew, independent of HuygenSync's own estimate. |
| Soak | 24 h on the five-speaker rig with scripted disconnects. |

### Targets to validate

These are goals to test, not measured results.

- Skew between speakers at the calibration position: 2 ms or less at the 95th percentile.
- Recovery after one speaker reconnects: under 3 s, with no effect on the others.
- No underruns in 24 h with five Bluetooth speakers.
- Eight outputs under 10 % of one laptop core.

### Observability

Structured logs go to journald or the Windows event log, written from a non-real-time thread through a lock-free queue. A `huysyncctl diagnose` command bundles config, device database, recent telemetry and logs for bug reports.

## 16. Roadmap

Eight milestones, ordered so that each one removes the largest remaining unknown.

1. **M0: Measure v12.** Add logging of `snd_pcm_delay` and status timestamps to the C code. Confirm that BlueALSA paces from the host clock. Record how much each of the five speakers' latency changes across 20 reconnects. Check which speakers send delay reports. Compare timing-only alignment against an acoustic reference. *Exit: the assumptions in §3 are confirmed or corrected.*
2. **M1: Core library.** Timeline ring, output chain, delay-locked loop, controller, resampler wrapper, fake devices, CI with sanitizers. *Exit: simulated eight-device group converges and holds.*
3. **M2: Linux parity.** ALSA and BlueALSA backends, device ownership (takeover and release), virtual sink as input, BlueZ over D-Bus, daemon, local socket, `huysyncctl`. *Exit: the five-speaker rig plays as stably as v12, with every finding in §2 closed.*
4. **M3: Latency estimator and calibration.** Delay reports, device database, staggered-sweep measurement, confidence gate, laptop-microphone capture. *Exit: calibration meets the skew target on the hardware rig.*
5. **M4: Desktop Linux.** Web UI, `.deb` and `.rpm` packages that depend on BlueALSA. *Exit: on a stock desktop the daemon takes over and restores the audio devices with no manual steps, including after `kill -9`.*
6. **M5: Product features.** Routing, EQ, level match, profiles, codec selection and bitrate governor, extra sources.
7. **M6: Windows.** WASAPI backend, WinRT Bluetooth, service, WinUI app, virtual audio driver, MSI. *Exit: the same group plays from a Windows PC.*
8. **M7: Next.** LE Audio and Auracast as an output backend, silent continuous tracking, source plugins.

**Part 2 (2026-11-14).** M5 is expanded into the product milestones P0 to P11 of `IMPLEMENTATION_PLAN.md`:
state and events, mixer and meters, crossover and EQ, hot-plug, scenes and dynamics, room correction, the
web UI, the Windows shell, a source mixer, and later a phone remote and zones. M6's WinUI app is replaced by
the WebView2 shell of §13.

## 17. Risks and open questions

| Risk | Why it matters | Mitigation |
| --- | --- | --- |
| Speaker latency changes on every reconnect | Cached values would be unreliable, and calibration would be needed often | M0 measures it. If large, verify-on-reconnect becomes the default. |
| Few speakers send honest delay reports | The silent prior is weak | Device database and cached measurements carry more weight |
| Radio airtime per adapter | Caps speaker count regardless of software | Multiple adapters, bitrate governor |
| Windows handling of several A2DP endpoints | Depends on the Bluetooth radio and driver | Test matrix of common chipsets early in M6 |
| Virtual audio driver signing | Gatekeeps the Windows release | Start the certificate and attestation process at M5 |
| Total latency of 200 to 400 ms | Video is out of lip-sync unless the player compensates | Report latency on the virtual sink; document players that honour it |
| Codec licensing | aptX, LDAC and AAC have licence terms | Use what the platform's Bluetooth stack already ships; bundle none |
| LE Audio replaces classic Bluetooth | Shrinks the problem HuygenSync solves | Add Auracast as a backend so mixed old and new groups work |

### Decisions needed

- [ ] Open-source licence for the core, and whether the Windows app shares it.
- [ ] Which laptop distributions to support at first release.

### Sources

- [BlueZ MediaTransport1 API](https://manpages.ubuntu.com/manpages/resolute/man5/org.bluez.MediaTransport.5.html): the `Delay` property.
- [bluealsa-plugins(7)](https://manpages.ubuntu.com/manpages/noble/man7/bluealsa-plugins.7.html): PCM types, `plug` wrapping, codec parameter.
- [PipeWire combine-stream](https://docs.pipewire.org/page_module_combine_stream.html): `combine.latency-compensate`.
- [Adriaensen, "Using a DLL to filter time"](http://kokkinizita.linuxaudio.org/papers/usingdll.pdf): the delay-locked loop.
- [Majdak, Balazs and Laback, multiple exponential sweep method](https://aes2.org/publications/elibrary-page/?id=14190).
- [Hybrid source localisation in reverberant environments](https://ict.usc.edu/pubs/HYBRID%20ALGORITHM%20FOR%20ROBUST,%20REAL-TIME%20SOURCE%20LOCALIZATION%20IN%20REVERBERANT%20ENVIRONMENTS.pdf): reflections stronger than the direct path.
- [AmpMe latency database](https://whatsyourtech.ca/?p=34214).
