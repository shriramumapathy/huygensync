---
title: Ownership
summary: The takeover, its journal, the mixer, and giving back.
areas: settings/outputs
order: 16
---
:::figure takeover Every step out is written down first, so every step back can be made, even after a crash.:::

## Why it takes the outputs

Sync to a fraction of a millisecond needs the device's own timing, without a sound server's buffering in the path. So while it runs, the daemon has exclusive use of what it manages: Bluetooth speakers through BlueALSA, wired outputs through ALSA `hw:` devices. PipeWire stays as an input: desktop programs play into HuygenSync.

## How it takes them, and gives them back

Every takeover step is written to a journal before it is made, and each has an undo: reserve the sound cards over D-Bus, set the held cards' mixers (recording what they were), write one WirePlumber file of its own so the desktop leaves those devices alone, restart WirePlumber, start BlueALSA, reconnect speakers. Giving back runs the undos in reverse: on exit, on a signal, on a failed start, and from the journal after a kill (`huysyncd --release`). The daemon creates only its own, named files and never edits one it did not create.

Before the outputs go back, the group is emptied and every device closed; a release waits for any device still opening.

```sh
huysyncctl ownership
huysyncctl release
huysyncctl takeover
huysyncctl jack auto
```

## The headphone jack

On many HDA codecs the speakers and the jack share one DAC, and auto-mute switches between them; `jack auto|speakers|headphones|both` sets that. Some codecs can give the jack a DAC of its own: `huysyncd --headphones` says whether each card can, and `scripts/setup_independent_headphones.sh` (run once, with sudo, by you) sets it up; the jack then becomes an output of its own.

API: `ownership.get`, `ownership.takeover`, `ownership.release`, `ownership.set_jack_route`.
