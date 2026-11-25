---
title: Lip sync
summary: The figure players are told, how it is made, and the camera check.
areas: sound/lip
order: 8
---
:::figure lipsync The players are told how late the sound is, and hold the picture back by as much.:::

## The figure

Video players need to hold the picture back by the time between handing sound to HuygenSync and it being heard: the group latency `G`, which is at least the slowest output's latency, plus the ingest path, plus any lip-sync trim. Now: {live:lipsync}.

Players that ask (HuygenSync's own, and the mpv and VLC add-ons) receive it and follow its changes. Others need it copied into their audio delay setting.

## The camera check

The test page flashes and clicks at once, repeatedly. A phone films it; the daemon finds the flashes in the video and the clicks in the soundtrack and reports how far apart they are. The difference becomes the lip-sync trim, saved as `[engine] lipsync_trim_ms`.

```sh
huysyncctl lipsync trim 20      # picture held back 20 ms more than the group needs
```

The phone sends its result itself; `huysyncctl lipsync check JSON` does the same with a result in hand.

API: `lipsync.set_trim`, `lipsync.check`; the figure is `lipsync_ms` in `engine.status`.
