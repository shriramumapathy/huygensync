---
title: Dynamics, voice, layouts and hearing
summary: The compressor and night mode, loudness, dialogue, layouts and roles, the hearing check.
areas: sound/listening
order: 6
---
## Night mode and the compressor

Night mode is a preset of the group compressor: a lower threshold and more makeup gain, so quiet parts come up and peaks go down.

```sh
huysyncctl night on
huysyncctl compressor threshold=-24 ratio=3 knee=6 attack=10 release=200 makeup=6
```

## Loudness

`loudness on [TARGET_LUFS]` measures what plays (integrated loudness, ITU-R BS.1770) and steers a slow gain towards the target, so programmes and tracks sit at a similar level.

## Voice

`voice dialogue on [AMOUNT]` lifts the centre (where dialogue sits) against the sides; `voice mono on` folds both channels into one.

## Layouts and roles

A layout sets every output's role, channel matrix and crossover at once, in group order.

| Layout | Roles |
|---|---|
| stereo | every output full range, both channels |
| party | every output the mono mix |
| pair, pair_sub | left, right, left, right ... |
| stereo_sub, pair_sub | one output takes the sub role, below the crossover |
| 3.0, 3.1, 5.0, 5.1 | front left, right, centre, then rears, upmixed from stereo |

```sh
huysyncctl group layout pair_sub 100 --sub ID
huysyncctl output role ID sub 80
huysyncctl output crossover ID hp=80 slope=24
```

## The hearing check

Tones at 250 Hz to 8 kHz, each from −70 dB up in 5 dB steps until heard, one ear or both. The quietest level heard at each frequency is a point; the profile boosts by half the loss, at most 12 dB, as an equalizer kept apart from the output's own.

```sh
huysyncctl hearing tone ID 1000 -60 left
huysyncctl hearing save Dad 250:-65 500:-60 1000:-55 2000:-50 4000:-40 8000:-30
huysyncctl output hearing ID Dad
```

API: `group.set_compressor`, `group.night_mode`, `source.set_loudness`, `group.set_voice`, `group.set_layout`, `output.set_role`, `output.set_crossover`, `hearing.tone`, `hearing.save`, `hearing.list`, `output.set_hearing`.
