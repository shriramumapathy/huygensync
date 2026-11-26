# HuygenSync API reference

Generated from the daemon's own declarations (`huysyncctl api-schema --markdown`); do not edit by hand. The
message format is described in `docs/ARCHITECTURE.md`, section 12.

## Methods

### `api.schema`

Every method with its parameters and their limits, and every event type.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `format` | choice | no | `json`, `markdown` | absent: json |

### `calibration.cancel`

Cancels a calibration job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `job` | integer | yes | 1 to 9223372036854775807 |  |

### `calibration.report`

The result of the last calibration.

No parameters.

### `calibration.start`

Measures each output's delay with test sweeps and the microphone. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `devices` | array | no | at most 32 items | device ids; absent: the whole group |
| `mic` | choice | no | `computer`, `phone` | phone: the paired phone that is listening, at the seat |

### `calibration.verify`

Measures one output again without changing anything, to check a calibration. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |

### `config.get`

The saved settings, in the configuration file's sections.

No parameters.

### `config.set`

Merges settings into the saved configuration; what the running engine can take is applied at once.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `values` | object | yes |  | any subset of what config.get returns; checked by the configuration |

### `device.connect`

Bluetooth: connect the device with this address. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `address` | string | yes | at most 17 bytes | AA:BB:CC:DD:EE:FF |

### `device.disconnect`

Bluetooth: disconnect the device with this address. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `address` | string | yes | at most 17 bytes | AA:BB:CC:DD:EE:FF |

### `device.forget`

Bluetooth: forget the device with this address. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `address` | string | yes | at most 17 bytes | AA:BB:CC:DD:EE:FF |

### `device.list`

Every output the daemon can play on, and the Bluetooth devices it knows.

No parameters.

### `device.pair`

Bluetooth: pair the device with this address. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `address` | string | yes | at most 17 bytes | AA:BB:CC:DD:EE:FF |

### `device.rename`

Gives an output the name every interface shows for it; an empty name gives it back its own. Saved in the configuration.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `name` | string | yes | at most 64 bytes | empty: its own name again |

### `device.scan`

Starts or stops looking for Bluetooth devices. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `on` | boolean | no |  | absent: on |

### `device.set_codec`

Switches a Bluetooth speaker to another codec, one of the "codecs" device.list shows for it. The speaker drops out for a moment while it switches. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `codec` | choice | yes | `sbc`, `aac`, `aptx`, `aptx_hd`, `ldac` |  |

### `device.trust`

Bluetooth: trust the device with this address. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `address` | string | yes | at most 17 bytes | AA:BB:CC:DD:EE:FF |

### `engine.set_latency_mode`

How far ahead of the speakers the group plays: a named mode, or 'custom' with a value.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `mode` | choice | yes | `low`, `balanced`, `safe`, `custom` |  |
| `ms` | number | no | 0 to 2500 | only with mode 'custom' |

### `engine.set_resampler_quality`

The resampler used by outputs added from now on.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `quality` | choice | yes | `fast`, `balanced`, `best` |  |

### `engine.shutdown`

Stops the daemon; the desktop gets its outputs back.

No parameters.

### `engine.status`

What the engine is doing now, and the group's sync level.

No parameters.

### `eq.presets`

The named equaliser curves, with their bands.

No parameters.

### `group.add`

Adds an output to the group. A speakers group then measures itself unless told not to.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `latency_ms` | number | no | 0 to 2000 | the output's own delay, if known; absent: the best stored or reported value |
| `calibrate` | boolean | no |  | absent: true |

### `group.configure`

What the group is made of, whether joining it starts a measurement, whether outputs it had before join again by themselves, whether Bluetooth codecs are chosen automatically so the group fits the radio, and whether timing is checked quietly while music plays.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `kind` | choice | no | `speakers`, `earphones` |  |
| `auto_calibrate` | boolean | no |  |  |
| `auto_join` | boolean | no |  |  |
| `codec_policy` | choice | no | `fixed`, `auto` |  |
| `start_source` | choice | no | `loopback`, `capture`, `none` | what the main zone plays when the daemon starts |
| `self_heal` | boolean | no |  | check timing quietly while music plays; the microphone listens |

### `group.list`

The group's members with their live status, and the engine's.

No parameters.

### `group.list_profiles`

The names of the saved profiles.

No parameters.

### `group.load_profile`

Replaces the group with a saved profile.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 64 bytes |  |

### `group.night_mode`

Night mode: quiet passages come up and loud ones go down, for listening at a low volume.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `on` | boolean | yes |  |  |

### `group.remove`

Takes an output out of the group.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |

### `group.save_profile`

Saves the group as it is now under a name.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 64 bytes |  |

### `group.set_compressor`

The group's compressor, on every output after the equalisers. Absent members are unchanged.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `enabled` | boolean | no |  |  |
| `threshold_db` | number | no | -60 to 0 |  |
| `ratio` | number | no | 1 to 20 |  |
| `knee_db` | number | no | 0 to 24 |  |
| `attack_ms` | number | no | 0.1 to 200 |  |
| `release_ms` | number | no | 5 to 3000 |  |
| `makeup_db` | number | no | 0 to 24 | absent: unchanged |

### `group.set_eq`

The equaliser every output plays through, after its own: bands or a named curve, and whether it is skipped. A member that is left out keeps its value.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `bands` | array | no | at most 10 items |  |
| `bands[].type` | choice | yes | `peaking`, `low_shelf`, `high_shelf`, `low_pass`, `high_pass` |  |
| `bands[].frequency_hz` | number | yes | 20 to 20000 |  |
| `bands[].q` | number | yes | 0.1 to 20 |  |
| `bands[].gain_db` | number | no | -24 to 12 | absent: 0; ignored by the pass filters |
| `preset` | choice | no | `flat`, `bass_boost`, `bass_cut`, `treble_boost`, `warm`, `bright`, `vocal`, `loudness`, `small_speaker` |  |
| `bypass` | boolean | no |  |  |

### `group.set_layout`

Gives every output a role: stereo (all full), party (all centre), pair (left, right, ...), stereo_sub and pair_sub (one output is the sub, the others are high-passed), or surround from stereo in the group's order: 3.0 (front left, right, centre), 5.0 (and rear left, right), 3.1 and 5.1 (and a sub). Surround needs that many outputs.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `layout` | choice | yes | `stereo`, `party`, `pair`, `stereo_sub`, `pair_sub`, `3.0`, `3.1`, `5.0`, `5.1` |  |
| `crossover_hz` | number | no | 20 to 20000 | where the sub takes over; absent: 100 |
| `sub` | device_id | no | 1 to 128 printable characters | the output that is the sub; absent: the last one |

### `group.set_voice`

Clearer dialogue (a presence lift on the centre, the sides lowered, by `amount` 0..1) and a mono downmix, on everything the source plays. Absent fields keep their value.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `dialogue` | boolean | no |  |  |
| `amount` | number | no | 0 to 1 |  |
| `mono` | boolean | no |  |  |

### `group.set_volume`

The volume of the whole group, as a linear gain.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `gain` | number | yes | 0 to 4 |  |

### `group.sleep`

Sleep timer: after this many minutes the volume fades out and the source stops. 0 cancels.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `minutes` | number | yes | 0 to 720 |  |
| `fade_s` | number | no | 0 to 300 | absent: 30, or the whole time if shorter |

### `hearing.list`

The saved hearing profiles, with their points and equalisers.

No parameters.

### `hearing.save`

Saves a hearing check under a name: for 3 to 8 frequencies, the quietest level heard. Returns the equaliser made from it. Not a medical test.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 64 bytes |  |
| `points` | array | yes | at most 8 items |  |

### `hearing.tone`

Plays a test tone on one output, for a hearing check: one ear or both, at a level in dBFS.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `hz` | number | yes | 125 to 8000 |  |
| `level_db` | number | yes | -100 to -6 |  |
| `ear` | choice | no | `left`, `right`, `both` |  |
| `ms` | number | no | 200 to 3000 |  |

### `job.cancel`

Cancels a queued or running job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `job` | integer | yes | 1 to 9223372036854775807 |  |

### `job.status`

The last reported state of a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `job` | integer | yes | 1 to 9223372036854775807 |  |

### `lipsync.check`

Measures how far the sound is from the picture, from a phone that filmed the lip-sync test page and recorded the room: when each frame was captured and how bright it was, and the loudness of what it heard. Changes nothing; trim_ms says what lipsync.set_trim would take.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `video` | array | yes | at most 4000 items | [[capture time ms, brightness], ...] in order |
| `audio_t0_ms` | number | yes | 0 to 1000000000000 | the phone's time of the first loudness value |
| `audio_step_ms` | number | yes | 0.25 to 20 |  |
| `audio` | array | yes | at most 100000 items | loudness values, one per step |

### `lipsync.set_trim`

Adds a correction to the delay players are told to hold the picture back by (from a lip-sync check, or by eye). Saved.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `trim_ms` | number | yes | -500 to 500 |  |

### `mqtt.status`

Home Assistant through an MQTT broker: whether it is on ([mqtt] in the configuration), connected, to which broker, and what went wrong.

No parameters.

### `output.bypass_eq`

Skips one output's equaliser without losing it, to compare with and without.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `bypass` | boolean | yes |  |  |

### `output.copy_eq`

Gives one output the equaliser of another.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `from` | device_id | yes | 1 to 128 printable characters |  |
| `to` | device_id | yes | 1 to 128 printable characters |  |

### `output.mute`

Silences one output, or lets it play again.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `muted` | boolean | yes |  |  |

### `output.response`

The gain over frequency of one output's crossover and equalisers (its own and the group's), as they are now: the curve to draw.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `points` | integer | no | 2 to 512 | absent: 64 |

### `output.set_balance`

Turns one side of an output down: -1 left only, 0 centre, 1 right only.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `balance` | number | yes | -1 to 1 |  |

### `output.set_crossover`

The band one output plays: a high-pass, a low-pass, or both, Linkwitz-Riley. A member that is left out keeps its value.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `high_pass_hz` | number | no | 0 to 20000 | 0: off; otherwise 20..20000 |
| `low_pass_hz` | number | no | 0 to 20000 | 0: off; otherwise 20..20000 |
| `slope_db` | integer | no | 24 to 48 | per octave: 24 or 48 |

### `output.set_eq`

Replaces one output's equaliser. An empty list switches it off.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `bands` | array | yes | at most 10 items |  |
| `bands[].type` | choice | yes | `peaking`, `low_shelf`, `high_shelf`, `low_pass`, `high_pass` |  |
| `bands[].frequency_hz` | number | yes | 20 to 20000 |  |
| `bands[].q` | number | yes | 0.1 to 20 |  |
| `bands[].gain_db` | number | no | -24 to 12 | absent: 0; ignored by the pass filters |

### `output.set_eq_preset`

Replaces one output's equaliser with a named curve (see eq.presets).

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `preset` | choice | yes | `flat`, `bass_boost`, `bass_cut`, `treble_boost`, `warm`, `bright`, `vocal`, `loudness`, `small_speaker` |  |

### `output.set_gain`

One output's volume, as a linear gain.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `gain` | number | yes | 0 to 4 |  |

### `output.set_hearing`

Plays one output through a saved hearing profile, or (`off`) through none. It is kept apart from the output's own equaliser.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `profile` | string | no | at most 64 bytes |  |
| `off` | boolean | no |  |  |

### `output.set_latency`

States one output's own delay, as a manual measurement; it is saved for the device.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `latency_ms` | number | yes | 0 to 2000 |  |

### `output.set_matrix`

How much of the source's left and right one output plays on each of its sides: left = ll*L + lr*R, right = rl*L + rr*R.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `ll` | number | yes | -1 to 1 |  |
| `lr` | number | yes | -1 to 1 |  |
| `rl` | number | yes | -1 to 1 |  |
| `rr` | number | yes | -1 to 1 |  |

### `output.set_polarity`

Flips the sign of what one output plays, for a speaker wired or placed out of phase.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `inverted` | boolean | yes |  |  |

### `output.set_role`

Makes one output the full, left, right, centre or sub speaker, or one place of surround from stereo (front_left, front_right, front_centre, rear_left, rear_right): sets its matrix, crossover and upmix. Balance and polarity stay.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `role` | choice | yes | `full`, `left`, `right`, `centre`, `sub`, `front_left`, `front_right`, `front_centre`, `rear_left`, `rear_right` |  |
| `crossover_hz` | number | no | 20 to 20000 | where the sub takes over; absent: 100 |
| `with_sub` | boolean | no |  | a sub plays below crossover_hz, so this output is high-passed there; absent: false |

### `output.set_route`

Which of the source's channels one output plays, by name: a preset of the matrix.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `route` | choice | yes | `stereo`, `left`, `right`, `mono` |  |

### `output.set_trim`

A correction added to one output's delay, set by ear. Kept apart from the measured delay.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `trim_ms` | number | yes | -500 to 500 |  |

### `output.solo`

While any output is soloed, only the soloed ones play.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | device_id | yes | 1 to 128 printable characters |  |
| `solo` | boolean | yes |  |  |

### `ownership.get`

What the daemon holds, and what it could not take or give back.

No parameters.

### `ownership.release`

Empties the group and gives the outputs back to the desktop. Returns a job.

No parameters.

### `ownership.set_jack_route`

Where a sound card that has both built-in speakers and a headphone jack sends its sound. They share one stream, so they are switched, not played separately: auto lets plugged-in headphones take over from the speakers. Saved, and applied to every card the daemon holds.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `route` | choice | yes | `auto`, `speakers`, `headphones`, `both` |  |

### `ownership.takeover`

Takes the outputs from the desktop. Returns a job.

No parameters.

### `receivers.list`

AirPlay and Spotify Connect receivers that play into HuygenSync: whether each is installed, set up to play into the HuygenSync sink, running, and what it plays. HuygenSync never starts them.

No parameters.

### `remote.invite`

A guest link: a listener changes only their own output (silent disco), a speaker only plays the group's sound (P21). Lasts `hours` (0: until revoked; at most 48). Only from this computer.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `kind` | choice | yes | `listener`, `speaker` |  |
| `output` | string | no | at most 128 bytes |  |
| `name` | string | no | at most 64 bytes |  |
| `hours` | number | no | 0 to 48 |  |

### `remote.pair`

A one-time code (5 minutes) a phone enters, or opens as a link, to pair. Only from this computer.

No parameters.

### `remote.revoke`

A paired device may no longer connect.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `id` | string | yes | at most 16 bytes |  |

### `remote.status`

The phone remote: whether this computer listens on the network, where, and the paired devices.

No parameters.

### `room.apply`

Applies the proposal: each measured output gets the proposed equaliser (in place of its own) and gain. room.undo puts back what they had.

No parameters.

### `room.measure`

Measures each output's frequency response and level at the microphone with a wide sweep, and proposes an equaliser and gains (room.proposal). Changes nothing. Returns a job.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `devices` | array | no | at most 32 items | device ids; absent: the whole group |
| `mic` | choice | no | `computer`, `phone` | phone: the paired phone that is listening, at the seat |

### `room.proposal`

The last room measurement's proposal: per output the equaliser, the gain, and the response before and as it would be after.

No parameters.

### `room.undo`

Puts back the equalisers and gains the outputs had before room.apply.

No parameters.

### `scene.apply`

Crossfades to a saved scene. Outputs of the scene that are not in the group are listed as missing; outputs of the group that are not in the scene keep their settings.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 64 bytes |  |
| `crossfade_ms` | number | no | 0 to 30000 | absent: 2000 |

### `scene.list`

The saved scenes, with the time of day each is applied at, if any.

No parameters.

### `scene.save`

Saves how the group sounds now as a scene: each output's settings, the volume, the group's equaliser, compressor and loudness. A time it had is kept.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 64 bytes |  |

### `scene.schedule`

Applies a scene every day at a local time (HH:MM), with a 3 s crossfade. An empty time clears it.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 64 bytes |  |
| `at` | string | yes | at most 5 bytes | HH:MM, or empty |

### `shortcuts.get`

Every action that has a key, with its key in each interface and the default.

No parameters.

### `shortcuts.reset`

Puts the keys of one interface (or of both) back to their defaults.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `ui` | choice | no | `web`, `tui` |  |

### `shortcuts.set`

Gives an action another key in one interface. A key another action has, or one the interface keeps for itself, is refused.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `ui` | choice | yes | `web`, `tui` |  |
| `action` | string | yes | at most 32 bytes |  |
| `key` | string | yes | at most 4 bytes |  |

### `source.list`

The kinds of source that can be selected, and the current one.

No parameters.

### `source.pick_file`

Opens the desktop's file chooser on this computer and answers with the file picked (cancelled if the dialog was closed). The computer only.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `kind` | choice | no | `audio`, `video` | which files it offers; absent: audio |

### `source.select`

Replaces what the group plays.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `kind` | string | yes | at most 32 bytes | one of the kinds source.list returns |
| `params` | object | no |  | depends on the kind; checked by the source |

### `source.set_loudness`

Source loudness normalisation: tracks of different loudness end at the same level.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `enabled` | boolean | no |  |  |
| `target_lufs` | number | no | -40 to -5 | absent: unchanged |

### `source.set_mix_gain`

The volume of one source of the mix that plays now (source.select kind "mix").

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `index` | integer | yes | 0 to 7 |  |
| `gain` | number | yes | 0 to 4 |  |

### `source.stop`

Stops what the group plays (it fades out).

No parameters.

### `state.get`

Everything a frontend can change, with a revision; later changes arrive as 'state' events.

No parameters.

### `system.doctor`

What is wrong, if anything, and what to do about it.

No parameters.

### `system.web_url`

The web UI's address on this computer, ready to open (it carries the session token).

No parameters.

### `telemetry.subscribe`

Starts (or changes the rate of) this client's telemetry notifications.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `rate_hz` | number | yes | 0.1 to 20 |  |
| `spectrum` | boolean | no |  | true: each output's spectrum is included; absent: false |

### `telemetry.unsubscribe`

Stops this client's telemetry notifications.

No parameters.

### `watch.open`

Opens a video to watch: its picture on a screen or TV, its sound on the group. The computer only.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `path` | string | yes | at most 4096 bytes |  |

### `watch.pause`

Pauses the video; Play goes on from there.

No parameters.

### `watch.picture_delay`

How late a screen or TV shows the picture (its own processing), so the sound waits for it.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `ms` | number | yes | -500 to 2000 |  |
| `target` | string | no | at most 256 bytes | absent: the current one |

### `watch.play`

Plays the opened video from where it stands.

No parameters.

### `watch.seek`

Moves to a time in the video.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `s` | number | yes | 0 to 10000000 | seconds from the start |

### `watch.show_on`

Where the picture plays: "screen", or a TV's id from watch.targets.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `target` | string | yes | at most 256 bytes |  |

### `watch.stop`

Stops and closes the video.

No parameters.

### `watch.targets`

Where a picture can play: this computer's screens and the TVs found.

No parameters.

### `zone.create`

A new zone with no outputs and no source.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 32 bytes |  |

### `zone.list`

The zones: each a group with its own outputs and source.

No parameters.

### `zone.remove`

Stops a zone and frees its outputs. Ask another zone (main) to do it.

| Parameter | Type | Required | Allowed | Notes |
| --- | --- | --- | --- | --- |
| `name` | string | yes | at most 32 bytes |  |

## Events

Sent to every client as `event` notifications; `type` says which.

| Type | Meaning |
| --- | --- |
| `state` | The controllable state changed: {revision, patch}, a merge patch on what state.get returns. |
| `group_changed` | An output was added (auto: true when a known output joined by itself) or removed, the group was configured, or a profile was loaded. |
| `source_changed` | Another source was selected. |
| `device_state` | One output changed state (starting, locked, degraded, ...). |
| `device_changed` | A device appeared, went away, changed or was renamed: {change, id, name, kind, known, in_group}. Known devices were in the group before and join again by themselves; unknown ones are only announced. |
| `job` | A job was queued, made progress, or ended; its result is in the last one. |
| `codec_changed` | A Bluetooth speaker now plays another codec ({id, codec}). In the group, it takes the delay measured before with that codec ({latency_ms}), or is measured again ({job}), or, when the group does not measure by itself, the event says it should be ({measure}). |
| `battery` | A speaker's battery crossed a threshold ({id, percent, change: warn | low | leave | charged, level, minutes_left, text}). At leave it fades out of the group when another output keeps playing; at charged it joins again. |
| `shortcuts_changed` | The keyboard shortcuts changed: the whole table, as shortcuts.get returns it. |
| `self_heal` | A quiet check of one output's timing began ({id, listening: true, why}: the microphone is on) or ended ({id, listening: false, reason, error_ms, corrected_ms when its delay was moved}). |
| `calibration_applied` | The results of a calibration were taken over as the outputs' delays. |
| `ownership_changed` | The outputs were taken from the desktop or given back. |
| `scene` | A scene began to crossfade ({name, crossfade_ms}) or reached its stored state ({name, done}). |
| `room` | A room measurement finished ({measured}), or its proposal was applied ({applied: [ids]}) or undone ({undone: [ids]}). |
| `zone_changed` | A zone was created ({created: name}) or removed ({removed: name}). |
| `remote_changed` | A paired device was revoked ({revoked: id}) or a guest invited ({invited: id}). |
| `sleep` | The sleep timer ran out: the volume faded and the source stopped ({ended: true}). |
