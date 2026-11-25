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

### The manual (post-testing, pre-release)
Two versions of one manual, each page linked to its counterpart in the other:
- **Everyday**: casual, no jargon, task-led ("play music on two speakers", "the sound is out of sync").
- **In depth**: how sync, lag and trim, calibration, codecs and ownership work, with the CLI equivalent of
  every action.
Reachable from a "?" in every page's header (opening that page's section), from the command bar
(`help <topic>`), at `/manual` served by the daemon, and as `man huysync`.
Done when: every screen's "?" opens a section that exists, and every Everyday page links to its In depth page.

### Moving `group.add` off the control thread
Measured (U14): `group.add` takes 20 to 27 ms on the simulated backend (it enumerates the providers and opens
the device), longer for a Bluetooth speaker on real hardware; every other request waits behind it. Every
other handler stays under 5 ms. Needs asynchronous replies in the command executor (a handler that answers
later), because every interface expects the reply to describe the new output. `engine.status` lists any slow
handler as `slow_api`.
Done when: adding a speaker never delays another request by more than 5 ms.

## After release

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
