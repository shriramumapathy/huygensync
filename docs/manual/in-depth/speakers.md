---
title: Outputs, Bluetooth and codecs
summary: Providers, joining without blocking, Bluetooth operations, codecs and the radio.
areas: speakers
order: 3
---
:::figure codecs Small packets often (SBC, AAC) or large ones seldom (LDAC): the radio has room for only so much.:::

## Where outputs come from

Each backend is a provider that lists its devices and reports them appearing, going and changing: ALSA for wired, HDMI and USB outputs, BlueALSA for Bluetooth, guests' browsers for phones. `huysyncctl devices` lists them all.

## Joining a group

`group.add` checks the output on the daemon's control thread, lists it as joining, then finds and opens its device on a worker thread of its own, and hands it to the engine back on the control thread. Opening a Bluetooth link can take hundreds of milliseconds; meanwhile every other request is answered. The reply comes when the output is in, with its status and whether a calibration was started. If the group changed meanwhile (the output was removed, a profile loaded, the outputs given back) the opened device is closed and the request answers `cancelled`.

```sh
huysyncctl group add ID [LATENCY_MS] [--no-calibrate]
huysyncctl group remove ID
huysyncctl rename ID "Patio"
```

## Bluetooth

```sh
huysyncctl scan on
huysyncctl pair AA:BB:CC:DD:EE:FF
huysyncctl trust AA:BB:CC:DD:EE:FF
huysyncctl connect AA:BB:CC:DD:EE:FF
huysyncctl forget AA:BB:CC:DD:EE:FF
```

Operations go to BlueZ over D-Bus and finish in the background; their outcome arrives as an event.

## Codecs

A Bluetooth speaker may offer SBC, AAC, aptX, aptX HD or LDAC, if BlueALSA was built with them. Better codecs cost latency and radio time. `huysyncctl codec ID aac` switches one; its latency changes with it, so a measured value is per codec. With `group codecs auto` the governor picks codecs so that the whole group fits the radio's capacity, and says why it chose each.

## Rejoining and checking

With `group auto-join on`, an output the group had before joins again when its provider reports it back, with its saved settings, and without a measurement (it would interrupt the music). With `group heal on` the microphone checks timing now and then during playback and corrects small changes.

API: `device.list`, `group.add`, `group.remove`, `device.scan`, `device.pair` and the other Bluetooth operations, `device.set_codec`, `device.rename`, `group.configure`.
