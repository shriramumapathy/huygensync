---
title: Watch
summary: The media time heard, the player's steering, Cast and DLNA, and what follows what.
areas: watch
order: 9.5
---
## How the picture meets the sound

The sound of the video is the zone's source: FFmpeg opens the file's first sound track at a media time (a seek to the key frame before it, then samples dropped to the exact one). The engine reports its **source anchor**, the time-line position of the source's frame 0, kept true when the ingest skips forward. With the schedule's `sounding_position(now)` that gives the media time being heard at any moment, to a sample. Telemetry carries it (`watch.position_s`, twelve times a second).

:::figure clocks Two clocks to keep together: the speakers' time line and the picture's.:::

**This computer's player** (`/watch`, muted) follows the sound. A smoothed clock turns the telemetry into "heard now"; every frame the player compares its `currentTime` with that plus the screen's picture delay, trims `playbackRate` within ±5 % for a gap under 0.25 s, and seeks past it.

**A TV** plays by its own clock, so the sound follows the TV. The sound starts when the TV first reports playing, at the TV's position plus the group latency. `TvFollower` then estimates the TV's media time from its reports and re-seeks the sound when it is off by more than 0.12 s (Cast) or 0.15 s (DLNA) in two reports running, never more than once in 5 s. DLNA reports whole seconds: the follower times the moment the reported second ticks over (polled every 0.1 s), which places the TV's clock to about ±0.05 s.

## The video's file

The media server serves the opened file over plain HTTP: GET and HEAD with byte ranges, only at `/media/<token>` with a 256-bit token new for every file, one request per connection, at most 8 at once. It listens on 127.0.0.1, and on the home network only while a TV is the target, answering that TV's address alone. Withdrawing or opening another file ends every transfer.

## Google Cast

Found by mDNS (`_googlecast._tcp.local`). CASTV2 over TLS on port 8009 (the receiver's own certificate is not checked: Cast devices carry Google's device certificates, and only the video's address is sent). The Default Media Receiver (`CC1AD845`) is launched, the receiver's volume muted, the video loaded at its start time; positions come from `GET_STATUS` to the millisecond.

## DLNA

Found by SSDP (`M-SEARCH` for `MediaRenderer:1`), then the device description. AVTransport: `SetAVTransportURI` with DIDL-Lite metadata, `Play`, `Pause`, `Seek` (REL_TIME), `Stop`, `GetPositionInfo`, `GetTransportInfo`; RenderingControl: `SetMute`. A TV that starts at the beginning is sent where the video stood once it plays.

## Not included

Miracast (Wi-Fi Direct needs privileges the daemon does not have), AirPlay video (Apple's pairing), re-encoding pictures a TV cannot decode, subtitles and the choice of sound track (the first is played). With the fake backend no TV is searched for: tests stay off the network.

```sh
huysyncctl watch open ~/Videos/film.mkv
huysyncctl watch targets
huysyncctl watch show-on cast:abcd1234
huysyncctl watch play
huysyncctl watch delay 40
```

API: `watch.open`, `watch.play`, `watch.pause`, `watch.seek`, `watch.stop`, `watch.targets`, `watch.show_on`, `watch.picture_delay`; the state's `watch`; telemetry's `watch`.
