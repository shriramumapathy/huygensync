# What depends on the hardware

HuygenSync is written for Linux machines in general (Ubuntu, Debian and others), not for one model. A few
features can only work where the hardware or the installed system allows them. Each is detected when the
daemon runs; where it is missing, the daemon falls back to what is listed under "Elsewhere" and says so in
`huysyncctl doctor` and Settings. Nothing in the code names a vendor or a model.

| Feature | Needs | Elsewhere | How to tell |
|---|---|---|---|
| Headphones as an output of their own, beside the speakers | an HDA codec whose headphone pin reaches a DAC that no speaker pin needs, and the one-time `sudo ./scripts/setup_independent_headphones.sh` plus a restart | the jack route: speakers, headphones, both or auto, switched, one stream | `huysyncd --headphones`; Settings > Outputs; doctor `output.headphones_can_split` |
| Headphones join and leave the group as they are plugged in | the card's "Headphone Jack" control | the Headphones output is always listed | Speakers lists Headphones only while plugged in |
| Automatic jack route (headphones take over when plugged in) | the codec's "Auto-Mute Mode" control | the route is set by hand | Settings > Outputs |
| The mixer prepared at takeover and restored after | ALSA simple-mixer controls with the common names (Master, Speaker, Headphone, Capture, ...) | the mixer is left as the desktop left it; doctor says the outputs may be muted | `huysyncctl ownership` |
| Bluetooth codecs beyond SBC (AAC, aptX, aptX HD, LDAC) | BlueALSA built with them (`sudo ./scripts/install_bluealsa.sh`) **and** a speaker that supports them | SBC | `./scripts/preflight.sh` lists BlueALSA's codecs; `huysyncctl devices` shows each speaker's choices |
| Earbud battery from BlueZ | the device reports `org.bluez.Battery1` (the GATT battery service, or a battery plugin in BlueZ) | the hands-free report below, or no figure | `huysyncctl devices`, BATTERY |
| Earbud battery over the hands-free link | BlueALSA running its HFP-AG profile (the install script sets it) and earbuds that send battery AT reports | no figure | as above |
| Calibration with a microphone | any capture device the daemon can open | tune by ear | doctor |
| Real-time priority | rtkit, or real-time limits for the `audio` group | normal priority with larger buffers | the daemon's log at start |
| The phone remote | a network the phone shares with the computer | the computer's own web UI | Settings > Phone remote |

## Seen on real machines

- **HP laptop, Realtek ALC236, Ubuntu 26.04 (2026-11-24).** The headphone pin (0x21) reaches DACs 0x02 and
  0x03 and the speaker pin (0x14) only 0x02, so the jack can be an output of its own (`huysyncd
  --headphones`: `card 0 needs_setup`). Before the setup both DACs take the same stream. After PipeWire
  lets go, it leaves "Headphone" at volume 0 and "Auto-Mute Mode" Disabled; the takeover now raises the
  headphone level and the jack route sets automatic muting. After the setup ("Alt Analog" present,
  "Independent HP" Enabled) the two outputs appear separately, but with headphones plugged in PipeWire
  had left "Speaker" at 0 %, so the speakers played silence; the takeover now raises any output level
  left at the bottom of its range (loudspeakers to 0 dB, headphones and master to 80 %) and release
  puts it back.
- **OnePlus Nord Buds 4 Pro on that laptop (BlueZ 5.85, BlueALSA 4.3.1 from Ubuntu).** No
  `Battery1` while the takeover holds Bluetooth, and no LE battery service among their services (no
  0x180F), so the BlueZ route cannot give a figure for them; they offer Hands-Free (0x111E), so the
  hands-free route can, once BlueALSA runs HFP-AG. Ubuntu's BlueALSA package offers SBC only.
