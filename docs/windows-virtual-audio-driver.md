# Windows virtual audio endpoint: design notes

Status: design only. The driver is not written here (it needs the Windows Driver Kit and an EV
code-signing certificate with Microsoft attestation signing). The user-mode side that consumes it is the
WASAPI loopback path, which works without a driver; this note describes the driver that replaces it.

## Why a driver

Applications on Windows play to an *endpoint*. For "play anything on the HuygenSync group" HuygenSync must
appear as an endpoint named "HuygenSync". WASAPI loopback (the driverless fallback) captures what another
endpoint plays, but that endpoint also plays the audio itself, undelayed and out of sync with the group.

## Shape

- A virtual audio driver based on the WDK `SimpleAudioSample` (SYSVAD descendant), exposing one render
  endpoint "HuygenSync" (stereo, 48 kHz float, plus 44.1 kHz) and no physical output.
- Its render stream writes into a shared ring buffer. A paired, hidden capture endpoint (or a custom
  IOCTL interface) lets `huysync-service` read it.
- The service treats it exactly like the PipeWire virtual sink's monitor: a `LoopbackProvider` returning a
  `CaptureDevice` whose `read()` returns frames with QPC timestamps.

## Latency reporting

The endpoint reports the group latency `G` (architecture section 6) as its presentation latency through
`IMiniportWaveRTStream::GetPosition`/`KSPROPERTY_RTAUDIO_PRESENTATION_POSITION`, so players that honour
endpoint latency (most video players) delay the picture to match the speakers.

## Clocking

The service is the clock master: the driver's position advances with the frames the service consumes, so
an application playing to "HuygenSync" is paced by the group, and source-clock error is absorbed by the
ingest rate controller as for any live source.

## Signing and installation

- EV certificate, attestation signing through the Partner Center, a catalog file, and an INF installing the
  device under `ROOT\HuygenSync`. The MSI (WiX) installs it with `pnputil /add-driver ... /install`.
- Start this process early (architecture risk table: "Virtual audio driver signing").

## What a human must check

The endpoint appears in Sound settings; an application plays to it; `huysync-service` captures it with
the expected latency; the endpoint's reported latency changes when the group latency changes.
