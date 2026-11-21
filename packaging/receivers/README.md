# AirPlay and Spotify Connect into HuygenSync

HuygenSync does not receive AirPlay or Spotify itself. These programs do, and play into the
**HuygenSync** sink that the daemon captures, so whatever a phone casts plays on every speaker in time.
Install them from your distribution; the daemon never starts, stops or changes them. Each is off until you
enable it, listens on your network only, and shows up in `huysyncctl receivers` and in Settings → Receivers.

| Receiver | Program | Files here |
| --- | --- | --- |
| AirPlay 2 | `shairport-sync` (built with AirPlay 2) and `nqptp` | `shairport-sync.conf` |
| Spotify Connect | `spotifyd` | `spotifyd.conf` |
| Spotify Connect | `librespot` | `librespot.service` |

## AirPlay (shairport-sync)

```sh
mkdir -p ~/.config/shairport-sync
cp shairport-sync.conf ~/.config/shairport-sync/
systemctl --user enable --now nqptp.service shairport-sync.service   # or the system units your distribution ships
```

The packaged unit reads `/etc/shairport-sync.conf`; copy the file there instead if you use it.

## Spotify Connect

spotifyd:

```sh
mkdir -p ~/.config/spotifyd && cp spotifyd.conf ~/.config/spotifyd/
systemctl --user enable --now spotifyd.service
```

or librespot:

```sh
mkdir -p ~/.config/systemd/user && cp librespot.service ~/.config/systemd/user/
systemctl --user daemon-reload && systemctl --user enable --now librespot.service
```

## Not offered

- **Chromecast**: only devices Google certifies may receive a cast, so HuygenSync cannot be one.
- **Alternatives** that work the same way (they play into the HuygenSync sink): a Snapcast client, or a
  DLNA/UPnP renderer such as gmrender-resurrect or upmpdcli.
