---
title: Receivers and Home Assistant
summary: AirPlay and Spotify Connect into the sink, and MQTT discovery.
areas: settings/receivers, settings/mqtt
order: 14
---
## Receivers

An AirPlay receiver (shairport-sync) and a Spotify Connect receiver (librespot), installed as system packages by you, play into the HuygenSync input like any desktop program. The daemon never starts them; `huysyncctl receivers` reports whether each is installed and running, and what it plays (from its metadata where it gives any).

## Home Assistant

With a broker configured under `[mqtt]` (address, user, password; off by default, outbound only), the daemon publishes discovery messages so Home Assistant creates entities: volume, mute, night mode, the source, scenes, the sync verdict. Commands from Home Assistant go through the same API as everything else.

```sh
huysyncctl mqtt           # on, connected, and why not
huysyncctl config set mqtt.enabled=true mqtt.host=192.168.1.10
```

API: `receivers.list`, `mqtt.status`.
