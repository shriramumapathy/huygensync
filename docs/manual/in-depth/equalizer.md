---
title: Equalizers
summary: The group equalizer, per-output equalizers, presets and what each costs.
areas: sound, sound/eq
order: 5
---
There are two equalizers in each output's chain: the group's, the same for every output, and the output's own. Both are parametric, up to ten bands each (peaking, low and high shelf, low- and high-pass; −24 to +12 dB), computed as biquads at the output's rate.

:::figure eq Up to ten bands, each a peak, a shelf or a cut, worked out per output.:::

```sh
huysyncctl presets
huysyncctl group eq preset warm
huysyncctl group eq bypass on
huysyncctl output preset ID small_speaker
huysyncctl output eq ID '[{"type":"peaking","frequency_hz":120,"gain_db":-4,"q":1.2}]'
huysyncctl output copy-eq FROM TO
huysyncctl output response ID     # the combined curve, for drawing it
```

The presets: flat, bass_boost, bass_cut, treble_boost, warm, bright, vocal, loudness, small_speaker.

Measuring the room can propose a per-output curve and level that flattens each speaker; see [Measuring the room](#room). A hearing profile is a third equalizer, kept apart from both; see [Listening](#listening).

API: `group.set_eq`, `output.set_eq`, `eq.presets`, `output.copy_eq`, `output.response`.
