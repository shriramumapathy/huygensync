# Windows: everything, not a cut-down port (U21)

The owner, 2026-11-26: Watch, the phone remote, Home Assistant, AirPlay and Spotify, and the takeover "are
really important features. The app is almost nothing without them … We gotta figure this out."

Nothing on Windows has been compiled or run from the development machine. Every item below is "written,
not verified" until a person runs it on a Windows PC (the CI job only compiles).

## The takeover and WASAPI shared mode: the real difference

On Linux, "the takeover" is three things.

1. **Owning each device.** HuygenSync writes into the sound card's own buffer (ALSA `hw:`). Nothing mixes,
   resamples or adds delay in between, so the time a sample leaves is known exactly.
2. **Routing the desktop's sound through HuygenSync.** Every application plays into the zone's sink, so
   all of it is delayed and kept in step. No program reaches a speaker directly, out of step.
3. **Giving everything back** on exit, whatever the exit.

**WASAPI shared mode** does none of these. Our stream goes through Windows' audio engine, which:

- mixes it with other programs;
- may resample it to the device's format;
- runs the driver's "enhancements".

The position is still reported well (with a QPC timestamp), so sync is possible. But other programs still
play to those speakers out of step, the engine adds its own latency and jitter, and nothing routes the
desktop's sound to us.

The Windows equivalents exist:

| Linux takeover | Windows equivalent | Cost |
| --- | --- | --- |
| Own each device | WASAPI **exclusive** mode: bypasses the engine, like `hw:` | Work only. Most wired, USB and HDMI outputs allow it; Bluetooth generally does not (it stays shared); a person can forbid it per device |
| Route the desktop's sound | (a) Point the default output at an output HuygenSync does not play on, capture it with WASAPI loopback, put the default back on exit. Uses the long-stable but undocumented `IPolicyConfig` (as EarTrumpet and SoundSwitch do). Needs a spare output. (b) A **virtual audio device**, "HuygenSync" in the volume menu, as the PipeWire sink is on Linux | (a) Work only. (b) A kernel driver, which Microsoft must sign: an EV code-signing certificate (about $300–500 a year) and a free Partner Center account |
| Give it back | The same journal and undo as on Linux: the default device, exclusive streams, the volume | Work only |

Windows is not closed. The one real gate is that drivers must be signed, which is money and paperwork,
not code.

## Done in U21: making the app feel like a Windows program

All written on Linux and never compiled.

- **Mica:** on Windows 11 22H2 and later, the window takes the Mica backdrop and the page draws its
  ground see-through (`data-shell="mica"`).
- **Windows' accent:** the app reads it (and follows changes), and Appearance offers a "Windows" accent
  inside the app.
- **Native title bar:** it keeps Windows' own caption, dark or light with the page. With Mica it takes no
  colour of ours.
- **Windows' file dialog:** "Choose a file…" (sound and Watch) opens `IFileOpenDialog` in the app.
- **Notifications:** warnings and errors also go out as Windows notifications through the
  notification-area icon, but only while the window is hidden or behind others.
- **Installer:** NSIS, per user, no administrator (`packaging/windows/huysync.nsi`). It adds a Start menu
  entry, starts the app at login in the notification area, checks for the WebView2 runtime, and uninstalls
  cleanly. The CI job builds it. Installing without a service: the app starts the engine itself (no
  window) when none answers, and stops it on Quit. This also keeps the engine in the person's own session,
  where loopback of their sound works; a Windows service lives in session 0.
- **Icon:** the mark on the dark tile, from the tray's own renderer (`scripts/make_windows_icon.py`).

Not done: code signing of the installer and programs. SmartScreen warns about an unsigned installer until
it is signed. That needs the owner's certificate.

## The plan for the missing features

Each step ends with the Linux gate green (the shared code is tested there), the Windows CI job
compiling, and a checklist for a person on a Windows PC.

### W2. Sockets on Windows (unlocks the phone remote, guests, Home Assistant, Watch's network side)

Every network piece is POSIX sockets underneath: the HTTP/WebSocket server, TLS over it (mbedTLS, which
builds on Windows), the MQTT client, the guest speakers, the media server, SSDP/DLNA and Cast's mDNS. The
logic above the sockets is platform-free. The steps:

1. A small `net` layer: socket, listen, accept, connect, poll, non-blocking, close, error text. One POSIX
   implementation (today's code, moved) and one Winsock. Core still names neither.
2. Port each user to it: `backends/http`, `backends/tls`, `backends/mqtt`, `backends/webaudio`,
   `backends/upnp`, `backends/cast`. The Linux tests run against the POSIX side unchanged.
3. On Windows the service gets an HTTP listener on 127.0.0.1, as on Linux, so the phone remote (LAN, with
   the daemon's own certificate authority), guests, `/manual` and Watch's player page work.
4. The Windows firewall asks once when the remote is turned on; the manual says so.

**Progress (2026-11-26, branch feat/u21-windows):** steps 1 and 2 are done.
- `backends/net` is in place: POSIX tested here; Winsock written, never compiled.
- The web server and TLS, the media server, MQTT, DLNA and Cast are on it, and CMake builds them on
  Windows.
- Every network test passes on Linux.

**Step 3 is done too (39bc1bf), written but never compiled.** `huysyncd` reaches the operating system
through `apps/huysyncd/platform.hpp`, with a POSIX side (tested here) and a Windows side.

- `--backend wasapi` (the default on Windows) gives WASAPI outputs, WinRT Bluetooth, WASAPI loopback and
  the default microphone.
- The Windows app starts `huysyncd --backend wasapi --http`, so the web server, the phone remote, guests,
  Home Assistant and the TV finders run on Windows as on Linux.
- The old `huysync-service` is no longer used by the app.

What a person must check on a Windows PC, in order:
1. The CI job compiles.
2. The app starts the daemon and the page says "connected".
3. Sound plays on two outputs.
4. The phone remote opens from a phone on the same Wi-Fi (Windows' firewall asks once).
5. Home Assistant connects to a broker.

### W3. Watch on Windows

Written (W3): when pkg-config finds no FFmpeg on Windows, CMake fetches FFmpeg's LGPL shared build
(`HUYSYNC_FFMPEG_WIN_URL`, the "latest" BtbN build by default; pin it to a dated release for a
reproducible build), links its import libraries and installs its DLLs and licence beside the program.

FFmpeg exists for Windows (LGPL DLLs beside the program: allowed, linked dynamically and never vendored).
With W2's sockets the media server, Cast and DLNA follow, and the player page runs in WebView2 or any
browser. Choosing the screen: the Window Management API works in WebView2.

### W4. Takeover on Windows, without a driver

**Progress (2026-11-26):**
- **Done:** steps 2 and 3, written and partly tested.
  - The core action `redirect_default_output` (tested here).
  - The choice of the spare output, `choose_spare` (tested here).
  - The Windows takeover: IPolicyConfig sets the default for all three roles; undo puts it back only
    while it is still the spare.
  - The provider never offers the spare.
  - The daemon takes over at start, or releases with `--no-takeover`.
  - The Windows calls have never been compiled or run.
- **Never unsynced (owner, 2026-11-27: "I don't want unsynced audio"):** the spare is only ever a
  virtual audio cable (VB-CABLE, free; VoiceMeeter's inputs), which makes no sound of its own. HDMI,
  S/PDIF, line out and speakers are never chosen. With no cable installed the default is left alone and
  Settings → Health says to install VB-CABLE (tests w4_06, w4_08).
- **Open:**
  - Step 1, exclusive mode per output, is written and opt-in (`huysyncd --wasapi-exclusive`), never run.
    - Polled, not event-driven, so the queue is measured as in shared mode.
    - Formats are tried best first: float, then 32-bit, then 24 in 32 (written as 32-bit, since Windows
      keeps those bits high), then 16-bit. This mapping is tested here.
    - Windows' "buffer size not aligned" is retried at the aligned size.
    - Any failure falls back to shared mode.

1. Exclusive mode per output where the device allows it, falling back to shared with a note in the UI
   ("shared: other programs can play here too").
2. The desktop's sound: the default output is pointed at a spare output (`IPolicyConfig`), captured with
   WASAPI loopback, and put back from the journal on any exit, crash included (the same journal as
   Linux).
3. Settings shows what is held, as on Linux.

### W5. The virtual audio device (needs the owner)

A signed kernel driver gives "HuygenSync" its own entry in Windows' volume menu, and lets players be told
the delay (lip sync without add-ons). The design notes exist. It needs the Windows Driver Kit, the
certificate and Partner Center. Until then W4 does the job when a spare output exists.

### W6. AirPlay and Spotify

**Done (2026-11-26), as instructions:** with the takeover (W4) routing the desktop's sound through
HuygenSync, any receiver that plays to Windows' default output is synced with no code of ours. That
covers the Spotify app, librespot, and shairport-sync in WSL2 with mirrored networking.
`packaging/receivers/WINDOWS.md` gives the steps. Not done: showing what they play (Windows' media
session manager in place of MPRIS).

- **Spotify Connect:** librespot builds and runs on Windows (MIT). As on Linux it is the owner's to
  install, and it plays into HuygenSync (a pipe or the loopback).
- **AirPlay:** there is no maintained native Windows receiver. Choices:
  - shairport-sync under WSL2, playing into HuygenSync over the network source;
  - a receiver written for HuygenSync. That is AirPlay 2's protocol and a large piece of work, but the
    protocol is documented by the open-source projects.

  The first works now; the second is a project.

## Decisions for the owner

1. **The driver (W5):** buy an EV code-signing certificate and open a Partner Center account, or stay
   driverless (W4) for now?
2. **`IPolicyConfig` (W4):** use an undocumented but long-stable Windows interface to switch the default
   output?
3. **AirPlay (W6):** WSL2 with shairport-sync first, or a receiver of our own?
4. **Signing the installer:** the same certificate as the driver would do.
