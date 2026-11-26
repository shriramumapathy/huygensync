# Watch: video on the TV, sound on the speakers, in step

Asked by the owner on 2026-11-25: "Make [the computer playing video] native to the app; let the app play
all kinds of video on the TV, over the ways of connecting the TV supports, wired and wireless." Built
unattended the same night; this file is the plan, its adversarial review, and what was decided.

## What the owner gets

A **Watch** page. Choose a video (the desktop's file chooser, or a recent one), choose where the picture
goes, press Play. The picture plays on the TV; the sound plays on every speaker HuygenSync holds; lips and
voices meet. Play, pause, seek and volume from the page, the phone remote, or the keyboard.

Where the picture can go:

| Medium | How | The TV needs | Sync |
|---|---|---|---|
| **Wired: the TV as a screen of this computer** (HDMI, DisplayPort, USB-C, an HDMI cable through an AV receiver) | HuygenSync's own player window, full screen on the screen you pick | Nothing | Tight: the picture is steered to the sound it hears, every frame (playback rate trimmed, a seek past 0.25 s) |
| **Wireless: Google Cast** (Chromecast, Google TV, Android TV, TVs with Chromecast built in) | The TV's own media player is sent the video's address on this computer; it fetches the file | Being on the same network | Good: the TV reports its position to the millisecond about twice a second; the sound follows it |
| **Wireless: DLNA / UPnP** (most Samsung, LG, Sony, Philips, Panasonic TVs, many Android TVs) | The same, through the TV's media renderer | Being on the same network, DLNA on (often "Screen share" or "Media renderer") | Fair: the TV reports whole seconds; the sound follows it to within about a tenth of a second, and a picture-delay trim takes up the rest |

The picture's own delay (a TV's processing, tens of milliseconds) is one **picture delay** per screen or
TV, set by eye against a flash-and-click test pattern in the player, remembered for that screen.

Not included, and why:
- **Miracast** (Wi-Fi Direct screen mirroring): needs Wi-Fi Direct group ownership through
  wpa_supplicant, which takes the network interface and needs privileges the daemon does not have.
- **AirPlay video**: the protocol needs Apple's pairing; no permissively licensed implementation exists.
- **Sound on the TV as well**: the TV is muted (or sent the picture without sound); its speakers can join
  the group as an output through HDMI on the computer instead.

## Parts

1. **Media in the daemon** (C++, core and sources):
   - `probe_media(path)`: container, duration, video codec and size, whether there is sound (FFmpeg).
   - The FFmpeg source opens at a start time (a seek), so the sound can start anywhere in a film.
   - The engine reports its **source anchor**: the time-line position of the source's frame 0, kept true
     across under-runs. With the schedule's `sounding_position(now)` it gives **the media time being heard
     now**, exact to a sample.
2. **The watch session** (`core/api/watch.cpp`): `watch.open {path}`, `watch.play`, `watch.pause`,
   `watch.seek {s}`, `watch.stop`, `watch.targets`, `watch.show_on {target}`, `watch.picture_delay
   {target, ms}`. Pausing stops the sound and keeps the place; playing reopens the source at it. The state
   carries title, duration, place, playing, target; telemetry carries the media time heard now. The sound
   is the group's source while watching ("Watching: Film.mkv").
3. **The media server** (`backends/http/media_server`): plain HTTP, GET and HEAD with byte ranges, only
   `/media/<token>`, a 32-byte random token per opened video, nothing else; on 127.0.0.1 always, on the
   home network only while a TV is the target; streams from the file in chunks; at most 8 connections.
4. **Targets**, each behind one core interface (`api::VideoTarget`, `api::TargetFinder`) with a fake:
   - this computer's player (no backend: the web page is the player);
   - DLNA (`backends/upnp`): SSDP search, the device description, AVTransport (SetAVTransportURI, Play,
     Pause, Seek, Stop, GetPositionInfo), RenderingControl SetMute;
   - Google Cast (`backends/cast`): mDNS discovery, CASTV2 over TLS (the receiver's certificate is its
     own, self-signed), the Default Media Receiver: LAUNCH, LOAD, PLAY, PAUSE, SEEK, GET_STATUS, the
     receiver's volume muted; heartbeat.
5. **Following the TV**: a pure `TvFollower` takes the TV's position reports (whole seconds for DLNA,
   milliseconds for Cast) and the media time heard, estimates the offset, and asks for a re-seek of the
   sound only when it is off by more than 120 ms (Cast) or 150 ms (DLNA) for two reports running.
6. **The web interface**: a **Watch** area (sidebar, the phone's bar under More, the command bar's
   "watch"); the player page `/watch` (the same bundle) with a steering loop (`playbackRate` within ±5 %,
   seek past 0.25 s), full screen on a chosen screen where the browser offers the Window Management API,
   the test pattern, and keys (Space, ←/→ 10 s, F, Escape).
7. **The CLI and the terminal interface**: `huysyncctl watch open|play|pause|seek|stop|targets|show-on`,
   a Watch line on the dashboard, for parity.
8. **The manual**: a Watch topic in both versions, with a figure; the platforms table; the TV plan
   pointing here.

## Adversarial review

Each attack, and what the plan does about it.

1. **"The browser cannot play half the files people have (MKV, HEVC, AC-3)."** True for the computer's
   player: Chrome plays MP4 and WebM (H.264, VP9, AV1; HEVC where the hardware decodes it), and many MKVs
   with those codecs. AC-3 sound does not matter: the player is muted and HuygenSync decodes the sound
   with FFmpeg, which reads them all. The probe says what the picture is; the page warns before playing
   ("This browser may not show HEVC video; a TV over Cast or DLNA may") instead of failing silently.
   Re-encoding video is out: it needs a GPU encoder to be watchable and is a project of its own (deferred).
2. **"A TV plays the file's own sound too: double sound, out of step."** Every TV target is muted
   (DLNA SetMute, Cast volume muted) before Play and checked after; the computer's player is muted always.
   If the mute is refused, the page says so.
3. **"Serving files on the home network is a hole."** Only one file, the opened one, under a 256-bit
   random token that changes with every video; only while a TV is the target; GET/HEAD only; no listing;
   regular files only; symlinks resolved once at open. Bound to the address the TV is reached from, not
   to 0.0.0.0. Stopping or closing the video withdraws it. Tests use 127.0.0.1 only.
4. **"Pointing the daemon at any path lets a phone read files."** `watch.open` is the computer's only
   (restricted like `config.set`); a paired phone controls a video already open but cannot open one.
5. **"Hostile devices on the network."** SSDP replies and description XML, Cast and mDNS messages are
   size-capped and parsed defensively (bounded lengths, no recursion, no entity expansion); a malformed
   device is skipped, never trusted with anything but a URL to fetch.
6. **"The picture and the sound start at different times."** The computer's player steers continuously,
   so start-up does not matter. For TVs the sound waits for the TV to report Playing, then starts at the
   TV's position plus the measured offset; the follower corrects from there.
7. **"DLNA position is whole seconds; 'fair' is a euphemism."** The follower times the moments the
   reported second ticks over (polled every 100 ms), which places the TV's clock to about ±50 ms; the
   picture-delay trim covers the TV's processing. The table says "fair" and the manual says why.
8. **"Re-seeking the sound to follow the TV is audible."** It is a jump; so it happens rarely: only past
   the threshold for two reports running, never more than once in 5 s, with the engine's 10 ms fades.
   In practice two clocks running at real time drift by milliseconds an hour.
9. **"The engine's anchor breaks on an under-run or a source switch."** The anchor is recomputed whenever
   the ingest skips forward, from frames written and frames read; a switch sets it anew; it is published
   through a seqlock like the rest of the status. A test drives an under-run with a stalling fake source.
10. **"A long seek in a big file blocks the control thread."** Opening and seeking the FFmpeg source runs
   on the device-opener thread (the deferred replies built in U17), like opening a speaker.
11. **"The player window on the TV screen needs the session token; a second window is a second client."**
   It is a page of the same origin opened by the app, so it has the token; it subscribes to telemetry
   like any page and needs no new authentication.
12. **"Window Management API is Chrome-only and asks permission."** Where it is missing, the player opens
   a window and says "drag this to the TV and press F"; nothing depends on it.
13. **"CSP blocks video from another port."** The page's CSP gains `media-src` for the media server's
   loopback address and port only.
14. **"The control thread is held by network calls to a slow TV."** Every TV call runs on the target's own
   thread with a timeout (2 s), and its replies are deferred; the state shows "Connecting to the TV…".
15. **"Cast needs protobuf and TLS libraries."** Not protobuf: the CastMessage is six fields, encoded by
   hand (varint and length-delimited) and tested against known bytes. TLS: Mbed TLS is already fetched for
   the phone remote; a client session is added beside the server one. Linux only, like the phone remote.
16. **"No hardware to test on tonight."** True. Everything is tested against fakes: a fake DLNA renderer
   (SSDP and SOAP on 127.0.0.1) and a fake Cast receiver (TLS on 127.0.0.1, its own certificate) in the
   integration tests, the follower in sim tests with set clock offsets and jitter. On real TVs it is
   **unverified**, and the report says so.
17. **"Windows."** The media server and the targets use POSIX sockets; on Windows only the computer's
   own player would work, once W2 ports the HTTP server. `docs/PLATFORMS.md` says so.
18. **"Scope: three protocols in a night."** The order guarantees something whole at each step: (1) media,
   session, the computer's player; (2) DLNA; (3) Cast. Each ends with a green gate and a commit; what is
   not reached is listed as deferred, not half-shipped.
19. **"Subtitles, audio-track choice, chapters."** Deferred: the first sound track is played (the probe
   lists the others); text subtitles are a follow-up.
20. **"Phone as the screen."** Out of scope: a phone is a remote here; guest phones already have a
   listening mode.

## What was built (2026-11-26, branch `feat/u18-watch`)

All of parts 1 to 8, with these changes from the plan, found while building:
- **No flash-and-click test pattern.** Making the speakers click on the picture's flash needs a click
  source anchored like the film's sound; it was left out. The picture delay is set by eye instead, with
  `[` and `]` in the player and the player's own readout of how far its picture is from the sound.
- **The start seek moved into the session.** DLNA TVs take a seek only once they play; rather than wait in
  the backend (a sleep), the session sends a TV that starts elsewhere to where the film stood.
- **A file's length is measured when it does not say it** (a browser's recording, a saved stream): the
  probe reads the packets' times near the end; and the film ends when its sound's last frame is heard,
  length known or not.
- **The clock** is injected everywhere, the network timeouts included (the plan did not say).

Tested: the anchor against what a simulated speaker plays (within 1 ms); the session with fake TVs
(a Cast-like TV running 400 ppm fast kept within 0.2 s over two minutes; a DLNA-like TV reporting whole
seconds within 0.16 s, with and without a picture delay; a TV that starts at 0 sent to 5:00; a refusing
TV); the media server over real sockets; DLNA against a fake renderer and Cast against a fake receiver
over real TLS; the browser run with a real video (the picture within 80 ms of the sound).

Not tested: any real TV, Chromecast or DLNA renderer; the player full screen on a real HDMI TV; the
desktop's file chooser filtering videos. Those are the owner's checks.
