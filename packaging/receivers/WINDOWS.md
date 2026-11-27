# AirPlay and Spotify Connect into HuygenSync on Windows

UNTESTED: written on Linux, never tried on a Windows PC.

On Windows, HuygenSync takes the desktop's sound by moving Windows' default output to a virtual audio
cable (install VB-CABLE, free, from vb-audio.com/Cable; it makes no sound of its own) and capturing it (docs/WINDOWS_PLAN.md, W4). So **any program that plays to the default output is heard on
every speaker, in time**. An AirPlay or Spotify receiver needs nothing from HuygenSync but to be
installed. As on Linux, HuygenSync never installs, starts or changes these programs; they are yours to add.

For this to work, two things must hold:
- the takeover is on (the default; `huysyncd --no-takeover` turns it off);
- Settings → What plays is "This computer's sound".

## Spotify Connect

Either of these appears in Spotify's device list on your phone as this computer.

- **The Spotify app for Windows** is itself a Spotify Connect device. Install it, sign in, leave it
  running.
- **librespot** (MIT), for a receiver without the app. Build it with `cargo install librespot`, or use a
  release build, then run:

  ```bat
  librespot --name "HuygenSync" --backend rodio --bitrate 320
  ```

  The rodio backend plays to Windows' default output, which HuygenSync captures. To start it with Windows,
  put a shortcut to that command in `shell:startup`.

## AirPlay

There is no maintained AirPlay 2 receiver that runs on Windows itself. The way that works today is
shairport-sync in WSL2, whose sound comes out of Windows' default output (WSLg) and so goes through
HuygenSync.

1. Install WSL2 and Ubuntu from the Microsoft Store (Windows 11, or Windows 10 with WSLg).
2. In Ubuntu: `sudo apt install shairport-sync`, and in `/etc/shairport-sync.conf` set
   `output_backend = "pa";`.
3. WSL2 sits behind Windows' network address translation, so phones on your Wi-Fi do not see its AirPlay
   announcement. On Windows 11 22H2 and later, turn on WSL's mirrored networking: put
   `[wsl2]` and `networkingMode=mirrored` in `%UserProfile%\.wslconfig`, then run `wsl --shutdown`.
4. Start it in Ubuntu: `shairport-sync -d` (or enable its service once systemd is on in WSL).

Your phone then lists the computer as an AirPlay speaker. Expect AirPlay's own delay of about two
seconds before HuygenSync's, as on any AirPlay receiver.

## What does not work yet on Windows

- Settings → Receivers, which shows what each receiver plays, reads Linux's MPRIS. Windows' equivalent
  (its media session manager) is not wired in, so the card says nothing there.
- Without a virtual audio cable HuygenSync leaves the default output alone (so nothing ever plays out of
  step) and the receivers play straight to it, not synced. Settings → Health says to install VB-CABLE.
