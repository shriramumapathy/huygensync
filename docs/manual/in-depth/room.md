---
title: Acoustic measurement
summary: The sweep, the analysis, the confidence gate, verify, the phone, and room correction.
areas: room
order: 10
---
Acoustic measurement is the only source of an output's latency that sees the whole chain: codec, radio, the speaker's own buffer and DSP. The estimator ranks five sources and keeps a confidence for each output:

:::figure room One sweep per speaker. Its arrival is the earliest peak close to the strongest, so a loud echo is not taken for it.:::

| Source | Role |
|---|---|
| Acoustic measurement | Ground truth |
| Cached measurement, by device, codec and rate | The default at connect |
| A2DP delay report | What the speaker declares |
| Device database | Typical values for a model and codec |
| Manual trim | The listener's ear |

## The procedure

Every output plays the same exponential sweep, 400 Hz to 8 kHz, after a short pilot noise that wakes amplifier gates, staggered on the master time line. One recording captures them all. For each, arrival minus scheduled time is its latency plus sound travel plus a constant of the microphone path; only differences matter, so the constant cancels and the microphone needs no clock agreement with the outputs.

The analysis correlates with PHAT weighting, takes the envelope of the analytic signal, and the earliest peak within 10 dB of the strongest (a reflection can be stronger than the direct sound). A result needs a clear peak; three repeats, the median, and a spread above 2 ms rejects the run. A failed run changes nothing.

```sh
huysyncctl room --wait          # measure; propose room correction
huysyncctl calibrate --wait     # timing only
huysyncctl calibrate ID --wait  # one output
huysyncctl calibrate verify ID --wait   # one sweep, after a reconnect
huysyncctl calibrate report
huysyncctl room apply
huysyncctl room undo
```

`--phone` records with the microphone of a phone showing "Measure from here", so the alignment is for that seat; the phone's clock is fitted against the computer's.

## Room correction

From the same recording, each output's response at the microphone is smoothed and inverted, gently and within limits, and the levels are matched. It is a proposal until applied, and `room undo` puts back what it replaced.

API: `calibration.start`, `calibration.verify`, `calibration.report`, `calibration.cancel`, `room.measure`, `room.proposal`, `room.apply`, `room.undo`.
