# Roadmap

What is decided but not built yet, in the order it is meant to happen. Each item says why it waits and what
"done" means. Items leave this page when they ship (PROGRESS.md records them then).

## Before release

### Measuring earphones and Bluetooth speakers to 0.1 ms (owner: "the last feature to test and implement")
The microphone measurement itself now holds still (U12 part 4: in-band shape check, a timebase fitted
through every chunk, every repeat in the report). What remains:
- **An earphone mode.** One output at a time, with a prompt: "hold one bud, speaker side, against the
  microphone", distance taken as zero. Earphones groups no longer skip the microphone; they measure this way.
- **Repeated sweeps with their spread** (five by default), so a figure comes with how far to trust it.
- **Re-measure after every reconnect or dropout.** A Bluetooth sink sets its buffer up again each time, so a
  stored lag can be milliseconds off after it; also warn when BlueALSA's reported delay moves.
- **A loopback check.** A cable from the headphone jack to the microphone jack measures the computer's own
  path electrically, sample-exact: proof of the microphone path itself.
- Known on the owner's buds: in-ear detection silences a bud held to the microphone; the prompt says so.
Done when: two runs on the same speaker agree within 0.1 ms on the owner's laptop, buds included.

(The manual and a `group.add` that never holds up other requests shipped in U17: see PROGRESS.md.)

## After release

- **Lip sync with the TV, and Android TV**: proposed in `docs/ANDROID_TV_PLAN.md`. Lip sync needs the
  picture to wait, which only the player can do: the computer as the player (works now), or the TV's
  sound on Line-in with a small delay ("Follow the TV", TV-1). The Android TV app (a screen, a speaker, a
  spike on the TV as the hub) does not make lip sync work. Waits for the owner to choose.
- **Watch** (U18, built, waiting for the owner's check): `docs/WATCH_PLAN.md`. Next: a flash-and-click
  test pattern for the picture delay; subtitles and the sound track's choice; re-encoding pictures a TV
  cannot decode.
- **Windows parity**: `docs/PLATFORMS.md` lists what works where and proposes W1 to W4.

### LE Audio
The standard makes earbuds play each sample at a signalled instant (the presentation delay), so the latency
is a contract instead of a guess, and an earbud's microphone can run with the music. BlueALSA 4.3.1 does not
stream LE Audio; it needs another path (PipeWire's, or BlueZ's ISO sockets directly) and earbuds that offer
it (the owner's Nord Buds 4 Pro do not advertise it).

### Receivers and integrations seen working
AirPlay and Spotify Connect receivers and the MQTT bridge are written and tested against fakes only (part 3).
They need a test on real receivers and a real broker.

## From the UI audit
Open items from docs/UI_AUDIT.md that were not fixed before the owner's review are listed there, with the
screenshot that shows each.
