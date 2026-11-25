---
title: Zones
summary: An engine per zone, routing, and one zone per output.
areas: settings/zones
order: 12
---
Each zone is a group with its own engine, source, control thread, jobs and time line. The API routes a request to a zone by its `zone` field (`--zone NAME` from the terminal); without one it goes to the main zone. An output plays in one zone at a time: adding it to a second is refused until it leaves the first.

:::figure zones Each zone has its own engine, its own time line and its own source.:::

```sh
huysyncctl zone list
huysyncctl zone create patio
huysyncctl --zone patio group add ID
huysyncctl zone remove patio
```

Zones are saved; their engines start with the daemon.

API: `zone.list`, `zone.create`, `zone.remove`.
