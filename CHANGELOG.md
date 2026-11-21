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
- The mixer of a sound card the daemon holds is set at takeover (playback and capture switches on, capture
  gain 60 %, microphone boost off) and put back as it was found at release. Not yet seen on a real card.
- Groups have a kind, `speakers` or `earphones` (`huysyncctl group kind`). A speakers group is measured
  automatically when an unmeasured output joins (`group auto-calibrate on|off`, `group add ID
  --no-calibrate`); an earphones group is never measured with test sweeps.
- `status`, `group list`, `top` and the web UI show the group's sync level: how many milliseconds apart the
  playing outputs are, against a 10 ms target, and whether the latencies under that figure were measured,
  reported by the devices or assumed.
- `huysyncctl tune`: a full-screen display for setting each output's lag by ear with the arrow keys, for
  outputs that cannot be measured with the microphone (earphones). New `click` source (a tick every
  `period_ms`) to tune against. Run against the simulated daemon only.
- Only one `huysyncd` can work on a state directory; a second one, or `--release` while a daemon runs,
  refuses with a clear message instead of interfering with the takeover.
- Mixer: each output has a 2x2 matrix (how much of the source's left and right it plays on each side),
  balance, polarity and solo; `stereo`, `left`, `right` and `mono` are presets of the matrix. Telemetry
  carries peak and RMS levels, limiter gain reduction and, on request, a 24-band spectrum per output.
  `huysyncctl output matrix|balance|polarity|solo`. Tested against simulated outputs only.
- `huysyncctl ui`: a full-screen interface with Dashboard, Mixer and Tune screens, keyboard and mouse.
  Tested in a pseudo-terminal against the simulated daemon only.
- Frequency: a crossover per output (Linkwitz-Riley high-pass and low-pass, 24 or 48 dB per octave), an
  equaliser for the whole group on top of each output's own, nine presets, bypass for comparing, copying
  an equaliser between outputs, and the response curve of an output (`output.response`). Speaker roles
  (full, left, right, centre, sub) and group layouts (stereo, party, pair, stereo_sub, pair_sub) set the
  matrix and crossover for you. `huysyncctl output crossover|role|preset|eq-bypass|copy-eq|response`,
  `huysyncctl group eq|layout`, `huysyncctl presets`, and an EQ screen (F4) in `huysyncctl ui` with the
  curve drawn. Tested against simulated outputs only.
- Phone remote: `huysyncd --remote` (or `[api] remote = true`) serves the web UI to paired phones on the
  local network. A phone pairs with a one-time code shown as a QR code in Settings (or `huysyncctl remote
  pair`); it keeps its own token, which can be revoked (`huysyncctl remote revoke ID`). Private addresses
  only; a paired phone cannot stop the daemon, take or give back outputs, change the configuration, remove
  zones or pair others. Not encrypted: for a trusted network.
- Glaze, a new look for the web UI and the terminal UI: glass sidebar and toolbar over a themed
  wallpaper, near-solid panels for everything you read, six themes (Dusk, Porcelain, Graphite, Moss,
  Ember, Sand; Auto follows the system's light or dark), glass full/reduced/off, compact tables, keys 1-8
  for the areas. Overview and Mixer are tables now: every output's state, lag, error, drift, level, volume
  and toggles on one row; one chart shows every output's sync error. Astryx is removed (the page depends on
  React only; the bundle went from 1.2 MB to 309 kB). The terminal UI gets the same themes and colour
  roles (`ui --theme NAME`, `HUYSYNC_THEME`, `:theme NAME`), the source list no longer prints raw JSON, and
  zone outputs are listed one per line instead of cut off.
- Every feature in every interface: the terminal UI gets Room (calibration, verify, stop; room measure,
  apply, undo) and System (health, ownership, latency mode, resampler, stop source, zones) screens and a
  `:` command line that runs any huysyncctl command; the web UI gets latency calibration (start, stop,
  progress, report, verify), speaker layouts, EQ copy, fine trim, the configuration file, engine status,
  what the takeover holds, and stopping the daemon; the CLI gets `calibrate cancel` and `codec`.
  `scripts/check_parity.py` in the gate keeps it so.
- Bluetooth codec choice: `device.list` shows each speaker's codec and the ones it can switch to, and
  `device.set_codec` switches it through BlueALSA (4 or later); the speaker is measured again afterwards
  when the group measures by itself. In the CLI (`devices`, `codec`), the terminal UI (Devices, `v`) and the
  web UI (Devices). Tested against fakes only.
- Automatic codec choice (`group codecs auto`): each Bluetooth speaker gets the best codec it offers that
  still lets the whole group fit the radio, a lighter one when its signal is weak or it keeps dropping
  out; switching back to a codec measured before reuses that measurement. Tested against fakes only.
- Battery-aware groups: warnings at 20 % and 10 % with the time left, a speaker at 5 % fades out of the
  group instead of cutting out, and joins again at 30 %. Thresholds in `[group]`. Tested against fakes only.
- Hearing and dialogue: clearer dialogue (voices forward, the sides back) and mono for the whole group; a
  hearing check (tones one ear at a time) whose result becomes a per-output equaliser kept apart from the
  output's own. Not a medical test. Tested against fakes only.
- Shortcuts and quick controls: keyboard shortcuts the same in every window, changeable (web UI Settings,
  `huysyncctl shortcuts`); `huysync-tray` puts HuygenSync in the desktop's media controls (MPRIS) and adds a
  tray icon with a menu; the Windows tray menu gets the same items. The tray has never run here.
- HTTPS for the phone remote: the daemon makes its own certificate authority once; phones trust it from a
  setup page on the same address (an iOS profile or an Android certificate, with a fingerprint to compare),
  then use HTTPS. Mbed TLS, fetched. Tested on 127.0.0.1 only, never with a phone.
- Home Assistant over MQTT (off by default): volume, mute, scene, zone, night mode, sleep, sync and
  batteries appear by themselves through MQTT discovery; `[mqtt]` in the configuration, the password in an
  owner-only file, `huysyncctl mqtt`. Plain MQTT on the LAN. Tested against a broker made up in the test.
- Surround from stereo: layouts 3.0, 3.1, 5.0 and 5.1 give outputs a front, centre or rear place; the
  centre plays what both sides share and the rears the ambience, held back a little. The web UI draws where
  each speaker stands; so does the terminal UI. Tested against fakes, not yet listened to.
- AirPlay and Spotify Connect: example settings for shairport-sync, spotifyd and librespot that play into
  HuygenSync (`packaging/receivers/`); `huysyncctl receivers`, Settings → Receivers and the doctor say
  whether each is installed, routed, running and what it plays. The daemon never starts them. Chromecast
  cannot be offered. Not yet used with the real programs.
- Lip-sync check: the computer shows a flashing, clicking test page on the TV; a paired phone films it
  from the sofa and the daemon proposes a correction to the delay video players are told
  (`huysyncctl lipsync trim MS`). Tested against synthetic films only.
- Self-healing sync (off by default): while music plays, a speaker is checked with a quiet sweep under it
  after a codec change, a reconnect or dropouts, and every 20 minutes; a trusted result corrects its delay
  by at most 2 ms at a time (`huysyncctl group heal on|off`; the UIs show when the microphone listens).
  Tested against a simulated room only.
- Measure from where you sit: a paired phone on HTTPS records the test sweeps at the seat ("Measure from
  here"; `huysyncctl calibrate --phone`, `room --phone`); its own delay cancels out, and the result is set
  against an output whose delay is known. Tested against a simulated room and phone only.
- Guests' phones as speakers: a guest scans a link, taps Join, and their phone becomes one of the group's
  outputs, kept in time from what its browser reports (`huysyncctl remote invite speaker`). Revoking a
  device now also closes its open connections. Tested against a simulated browser and in headless Chrome,
  never on a phone.
- Guests and silent disco: the computer makes a guest link (QR code) for one person's own headphones;
  their phone changes only those, for up to 48 hours or until revoked (`huysyncctl remote invite`). Tested
  on 127.0.0.1 only.
- Zones: several groups at once, each with its own outputs, source and settings (`zone.list`,
  `zone.create`, `zone.remove`; a `"zone"` member on any request; `huysyncctl --zone NAME`, `huysyncctl
  zone ...`; a zone switcher and a Zones card in the web UI). An output plays in one zone at a time. Zones
  are kept across restarts. Tested in simulation only.
- Lip-sync: the latency players should allow for (the group latency plus the ingest lead) is reported on
  the "HuygenSync" PipeWire sink and in `$XDG_RUNTIME_DIR/huysync/lipsync.json`, shown as `lipsync_ms` in
  status, telemetry and every UI. mpv and VLC add-ons (`addons/`) apply it where the platform does not.
  The PipeWire part and the add-ons have never run.
- Source mixer: `source.select` kind `mix` plays up to eight sources with their own gains
  (`source.set_mix_gain`) and can duck the others while a voice speaks; `huysyncctl source mix` and
  `source mix-gain`; sliders on the web Overview.
- `huysyncctl doctor` (`system.doctor`), also in the web UI's Settings: what is wrong and what to do,
  from the takeover's problems, the group, the source and every output; it reports a daemon that is not
  running too.
- Windows: the desktop app is now a WebView2 window with a notification-area icon showing the web UI,
  talking to the service over its named pipe (replaces the WinUI 3 stub). Written on Linux; never compiled.
- Web UI rebuilt with React, TypeScript and Vite on the Astryx design system: Overview (sync figure, source
  picker, every output live with meters, sync history, health and battery, spectrum), Mixer, Equalizer
  (the drawn curve is what plays, presets, A/B, crossover and roles), Scenes & sound, Room (before and
  after curves, apply, undo), Devices, Tune, Settings, and a first-run wizard. Its API client is generated
  from the API schema. Checked by `scripts/check_webui.sh` (types, lint, unit tests, build, and every tab
  in headless Chrome against the simulated daemon, offline) as part of the gate. Never used by a person
  on real speakers yet.
- Room correction: `room [--wait] | show | apply | undo` (`room.measure`, `room.proposal`, `room.apply`,
  `room.undo`): a wide sweep measures each speaker's response and level at the microphone; the proposal
  flattens 100 Hz to 10 kHz with boosts capped at +6 dB and evens out the levels by turning the louder
  speakers down. The calibration probe is now interpolated with six-point Lagrange (it lost up to 2 dB at
  10 kHz). Tested against a simulated room only; never with a real microphone.
- Scenes and dynamics: `scene save|apply|list|schedule` (a scene is how the group sounds: each output's
  settings, the volume, the group's equaliser, compressor and loudness; applied with a crossfade, reaching
  the stored state exactly; optionally every day at a local time). A compressor shared by the group with
  a night-mode setting (`night on|off`, `compressor ...`), source loudness normalisation after BS.1770
  (`loudness on [TARGET] | off`), a sleep timer (`sleep MINUTES | off`) and `source stop`. The Dashboard
  of `huysyncctl ui` shows them and switches them (1-9 scenes, n, u, z). Nothing over full scale leaves
  an output any more (a clamp after the resampler). Tested against simulated outputs only.
- Hot-plug: an output the group had before joins again by itself when its device appears, with the
  settings it had (kept in `members.toml` in the state directory); one that drops out is reopened as soon
  as its device is reported back; unknown devices are announced as `device_changed` events. Outputs fade
  in over 300 ms when they start to play. When a slower output joins and the group latency grows, every
  output jumps at the same timeline position, so the group stays together. `[group] auto_join`,
  `huysyncctl group auto-join on|off`. Health per output (good, fair, poor from the last minute) and the
  battery of Bluetooth speakers that report it, in `group list`, `devices`, telemetry and a Devices screen
  (F5) of `huysyncctl ui` with scan, pair, connect, disconnect, trust, forget, add and remove. Tested
  against simulated devices only.
- API: `state.get` returns everything that can be set, with a revision; every change, whoever made it, is
  announced as a `state` event carrying a JSON merge patch. `api.schema` returns every method's parameters
  and limits and every event type; requests are checked against those declarations before a handler runs.
  `huysyncctl state`, `huysyncctl api-schema [--markdown]`; `docs/API.md` and `docs/api-schema.json` are
  generated from it and checked by a test.
- Windows: WASAPI, WinRT Bluetooth and named-pipe backends, service and tray client. Compiled with MSVC in
  CI, where the unit and simulation tests pass; never run against Windows audio or Bluetooth.
- CI: GitHub Actions runs the full gate (GCC and Clang, all sanitizers, packaging, layering and format
  checks) and the Windows build and tests on every push.
