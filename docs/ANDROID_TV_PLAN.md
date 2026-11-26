# HuygenSync on Android TV: a proposal

Status: proposed 2026-11-25, not approved, nothing built. For the owner to choose from.

## The goal: lip sync with the TV (the owner, 2026-11-25)

"I want to lip sync with the TV; I don't mind whether the speakers are on a computer or on the TV."

For lips and voices to meet, the **picture has to wait** for the sound: speakers in sync with each other
are still late against the screen by the group's delay (tens of milliseconds wired, 150 to 250 ms with
Bluetooth). Only the player showing the picture can make it wait, and it does so only for a delay it is
told. That decides what each route can do, wherever the speakers are plugged in:

| Route | Every app, Netflix included | Lip sync | What it needs |
|---|---|---|---|
| **A. The computer plays the video** (on the TV over HDMI, or sent to it over Cast or DLNA) | Any file on the computer | **Yes**, with any speakers, Bluetooth too. Built into HuygenSync as **Watch** (U18, `docs/WATCH_PLAN.md`): its own player follows the sound on a screen of the computer; a Cast or DLNA TV plays the picture and the sound follows the TV | Built 2026-11-26; the owner's check on hardware |
| **B. The TV's apps, speakers on the computer** | Yes: the TV's sound comes out of its optical or HDMI ARC output into a USB input on the computer (HuygenSync's Line-in) | **Only as good as the delay is small**: the TV's app is not told, so the picture does not wait. Wired speakers at Low latency stay under the point where most people notice (sound later than picture by about 125 ms, ITU-R BT.1359); Bluetooth speakers go past it | A USB S/PDIF (optical) or HDMI ARC input on the computer; "Follow the TV" below |
| **C. The TV's apps, speakers on the TV** (HuygenSync as an Android TV app) | No: streaming apps forbid capturing their sound | No better than B: Android tells players only about its own audio route, and an app cannot become that route | T3/T4 below; not useful for lip sync |

**Recommendation.** For full lip sync with any speakers: route A (the computer as the player). For the
TV's own apps: route B with wired speakers, and a small new milestone:

- **TV-1, "Follow the TV":** a source preset for the TV's sound on Line-in with the lowest safe latency;
  the whole delay from the TV's output to the speakers measured once (the lip-sync check, with the TV
  showing the test pattern) and shown on Home ("Sound is 62 ms behind the picture: below what people
  notice"); a warning when a Bluetooth speaker in the group pushes it past 125 ms, with the choice of
  leaving that speaker out while following the TV. Linux; needs only a USB input.

The Android TV app (below) stays useful as a remote on the big screen (T1) and as a speaker (T2), but it
is not what makes lip sync work.

## What "running on Android TV" can mean

A TV can take three parts in HuygenSync. They differ a great deal in risk, so the plan takes them in
order of how sure we can be that they work, and stops to ask before the uncertain one.

| | The TV is | What the owner gets | Risk |
|---|---|---|---|
| **1. The screen** | A remote, built for the sofa | HuygenSync's controls on the big screen, worked with the TV remote's D-pad | Low |
| **2. A speaker** | One output in a group a Linux computer runs | The TV's own speakers (or its soundbar on HDMI ARC) in step with the rest | Medium |
| **3. The hub** | The machine HuygenSync runs on | No computer needed: the TV plays to its own outputs and to speakers | High, and partly impossible (below) |

The recommendation: build 1 and 2, run a short spike on 3, and decide on 3 from what the spike measures.

## What Android allows, and what it does not

These limits decide the plan, so they come first.

- **No exclusive hold of outputs.** HuygenSync on Linux holds every output it plays through. Android has no
  such thing for an app: the audio policy owns routing. An app can ask for a device per stream
  (`AudioTrack.setPreferredDevice`, AAudio's device id), but whether two streams may play at once to two
  devices (HDMI and a Bluetooth speaker, say) depends on the device's audio policy. It has to be measured
  on real TVs.
- **One Bluetooth speaker at a time, mostly.** Stock Android connects audio to one A2DP sink at once. A TV
  that plays to two Bluetooth speakers is the exception, not the rule. So the TV as the hub reaches its
  own outputs and one Bluetooth speaker; more speakers come over the network (guest speakers, part 2).
- **Other apps' sound is often not capturable.** `AudioPlaybackCapture` (Android 10 and later) can record
  what other apps play, but only from apps that allow it, only after the user agrees on screen for each
  session (MediaProjection), and never protected content. Netflix and most paid streaming services will
  be silent. HuygenSync on the TV could play what it is sent (AirPlay, Spotify Connect, a file, the
  network sender) far more reliably than what the TV's own apps play.
- **Timing is good enough to sync.** AAudio (Android 8.1 and later) gives low-latency streams, and
  `AudioTrack.getTimestamp` / `AAudioStream_getTimestamp` tell when a frame was heard at the device, which
  is what the engine's delay-locked loop needs. HDMI and Bluetooth add delay the TV does not always
  report, so the existing acoustic measurement (a phone's microphone, P22) stays the way to measure it.

## The plan

Each step ends like a part-2 milestone: its own branch, tests against fakes in the gate, a hardware
check by the owner, a merge only after that.

### T0. Groundwork (shared with track B, the phone app)

- An `android-arm64` CMake preset that builds `libhuysync` (core) with the NDK. Core includes no platform
  header, so it should build as it is; the layering check proves it stays that way.
- `apps/android/` gains a TV module next to the phone app: Kotlin, AndroidX, Jetpack Compose for TV
  (Apache-2.0), a Leanback launcher entry, no touch screen required.
- A CI job that builds the APK. Gradle runs only inside `apps/android/`, as CLAUDE.md says for track B.
- The owner installs: the Android command-line tools, SDK, NDK, JDK 17, and `adb` access to their TV
  (developer options, network debugging).

### T1. The TV as the screen (low risk)

- The web interface in a WebView, loaded from the app's own copy of the bundle, paired the way a phone is
  (P10): the TV shows a code, the computer confirms it. No certificate step, as the app trusts the
  daemon's authority itself.
- A **ten-foot mode** in the web interface, chosen by the app (and by `?tv=1` for testing in a browser):
  - D-pad focus that moves between controls by position (spatial navigation), with a clear focus ring;
  - larger type and targets, no hover-only controls, Back closes what is open;
  - Home laid out for a wide screen at a distance: the halo large, volume on the remote's keys.
- The TV remote's volume keys and media keys go to the group (as the desktop's do now).
- **Tests:** the web ten-foot mode in the browser run (every page reachable with arrow keys and Enter
  alone, nothing focusable lost off screen); the app's pairing against the fake daemon; the TV itself in
  the owner's check.

### T2. The TV as a speaker (medium risk)

- A native player in the app that joins a group as a guest speaker (P20/P21's protocol), so the TV's
  speakers or its HDMI soundbar play in step with the computer's speakers.
- The player keeps time the way the engine does: AAudio stream, its timestamps fed to the same
  delay-locked loop (core, built with the NDK in T0), its rate trimmed by the same resampler. The C++ is
  core's; the Kotlin is only the stream and the network.
- Its delay measured once with a phone's microphone (P22), stored per output and per HDMI mode.
- A TV that joins this way appears under Speakers as "Living-room TV", not a guest link.
- **Tests:** the player's timing loop against a fake AAudio stream with set clock errors, in the sim tests;
  on the owner's TV: sync to the group within the architecture's figures, measured with a phone.

### T3. Spike: can the TV be the hub? (two weeks at most, then a decision)

Questions, each answered by a measurement on at least two TVs (for example a Chromecast with Google TV
and the owner's own TV):

1. Can two streams play at once to HDMI and a Bluetooth speaker, each held to its own timing?
2. How stable are AAudio's timestamps on HDMI and on Bluetooth, over an hour?
3. Does `AudioPlaybackCapture` work on the TV at all, and from which of the owner's apps?
4. How much processor time does the engine take with three outputs, on the weakest TV?

**Go** if 1 and 2 hold on both TVs. Then T4 builds an `AAudioProvider` backend (behind the same
`OutputDevice` and `DeviceProvider` interfaces, written with its fake first) and runs the engine as an
Android foreground service, with the TV's outputs, one Bluetooth speaker and network speakers. **No go**
otherwise: the TV stays a screen and a speaker, and the finding is written in the architecture.

## What changes in the architecture

- Section 8 (devices): an AAudio backend, if T3 says go; no ownership on Android (nothing to take over or
  give back, which the Ownership rules then do not reach).
- Section 13 (frontends): the TV app and the ten-foot mode.
- The dependency rules are unchanged: core stays free of Android headers; the backend and the app depend
  on core.

## Order and size

| Step | Needs from the owner | Rough size |
|---|---|---|
| T0 | The Android tools installed; the TV in developer mode | Small |
| T1 | A look on the TV | Medium (most of it is the ten-foot mode in the web interface) |
| T2 | A phone to measure the TV's delay | Medium to large |
| T3 | Two TVs for an evening | Small, and a decision |
| T4 | Only if T3 says go | Large |

T1's ten-foot mode helps on its own, too: a browser on any TV or a large monitor across the room.

## Open questions for the owner

- Which TV (or streaming stick) will it be tested on?
- Is the TV's own sound (its apps) the reason for this, or is HuygenSync on the TV enough? Answering this
  says whether T3 matters at all.
- Does the TV join the phone app in one APK, or ship as its own?
