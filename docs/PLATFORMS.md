# What works where

Status on 2026-11-25. "Tested" means the gate's tests against fakes; "on hardware" means seen working on
the owner's machine. Windows code is compiled by the CI's windows-latest job and its core tests pass there,
but **nothing has run on a Windows machine with real audio**: every Windows cell below is at best
"written, compiled, never run".

| Feature | Linux | Windows |
|---|---|---|
| The engine: one time line, sync, resampling, per-output EQ and dynamics | Tested; on hardware | Same code; compiled, never run |
| Wired, HDMI and USB outputs | ALSA `hw:`, held exclusively; on hardware | WASAPI shared mode, or exclusive mode with `--wasapi-exclusive` (falls back to shared); never run |
| Bluetooth speakers | BlueALSA: SBC, AAC, aptX, aptX HD, LDAC, codec per speaker, the codec governor; on hardware | Windows' own Bluetooth stack (WinRT): scan, pair, connect; **no codec choice** (Windows picks); never run |
| Taking the outputs from the desktop, and giving them back | Yes (the journal, the mixer); on hardware | Written (W4): the desktop's default output moves to a virtual audio cable (VB-CABLE) that HuygenSync captures, through the same journal; never to anything audible, and with no cable the default is left alone. Exclusive mode per output is opt-in. Never compiled or run |
| The computer's sound (loopback) | A PipeWire sink named after the zone; never run on the owner's desktop yet | WASAPI loopback of the virtual cable the takeover sends the desktop to, so nothing plays undelayed; without a cable it is not routed. Never run |
| Lip sync: players told the delay | The PipeWire sink reports it; mpv and VLC add-ons | mpv and VLC through the add-ons; HuygenSync's own player (Watch); every other player through HuygenSync's own driver (W5, `driver/windows/huysync_vad`), which reports the delay as the device's. The driver is written, never compiled or run, and installs on a normal PC only once Microsoft signs it (needs an EV certificate) |
| Lip-sync check (camera, phone) | Needs the phone remote | Needs the phone remote, which Windows lacks (below) |
| Acoustic measurement (microphone) | ALSA capture; tested against fakes, no acoustic success on hardware yet | WASAPI capture; never run |
| The web interface | Served by the daemon on 127.0.0.1 | Inside the Windows app (WebView2, over a named pipe); never run |
| Watch: a video's picture on a screen or TV, its sound on the speakers | This computer's screens (its own player), Google Cast and DLNA TVs; tested against fakes and a browser, never on a real TV | Written (W2, W3): the media server, Cast and DLNA through `backends/net`, FFmpeg's LGPL DLLs fetched by the Windows build; never compiled or run |
| Picking a file to play with a dialog | The desktop's file chooser (xdg-desktop-portal); new, never run on the desktop | Windows' own file dialog in the app (U21); never compiled or run |
| Phone remote, guests' phones, HTTPS | Yes | Written (W2): the same daemon and web server through `backends/net` (Winsock); never compiled or run |
| Home Assistant (MQTT) | Yes | Written (W2), through `backends/net`; never compiled or run |
| AirPlay and Spotify receivers | Through shairport-sync / spotifyd and MPRIS | Written (W6): any receiver that plays to Windows' default output is captured through the takeover (W4): the Spotify app, librespot, shairport-sync in WSL2; `packaging/receivers/WINDOWS.md`. What they play is not shown (no MPRIS). Never tried |
| Terminal interface (`huysyncctl ui`) | Yes | **No** (built for Unix) |
| Command line (`huysyncctl`) | Yes | Yes, over the named pipe; never run |
| Tray | StatusNotifier and MPRIS; never run | The app's tray menu; never compiled with a Windows SDK here |
| The manual | Web, `/manual`, `man huysync` | In the app; no man page |

## Closing the gap on Windows (proposed, not started)

- **W1. Run what exists.** The nine checks in PROGRESS.md "Written, not verified" on a Windows PC, fixed
  until they pass. Nothing else on Windows means much until this is done.
- **W2. The network features.** Port the HTTP transport, TLS, MQTT and the guest-speaker backend to
  Winsock (most of their logic is platform-free; their sockets are POSIX), so the phone remote,
  guests, Home Assistant and `/manual` work there. The app opens Windows' own file dialog
  (`IFileOpenDialog`) for "Choose a file…".
- **W3. Timing quality.** WASAPI exclusive mode per output where the device allows it (the nearest thing
  to holding an output), measured against shared mode on real hardware.
- **W4. Lip sync and the computer's sound.** The virtual audio endpoint (a signed driver: needs the
  Windows Driver Kit and code signing, which the owner provides) so other programs play into HuygenSync
  and players are told its delay. Until then, lip sync on Windows is by the add-ons and the trim only.

Bluetooth codec choice and taking outputs from the desktop are Linux features by the nature of Windows:
Windows does not let a program choose a speaker's codec or hold an output from the rest of the system.
