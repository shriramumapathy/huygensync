# Windows virtual audio endpoint: design notes

Status (2026-11-28): **written, never compiled or run.** The owner asked for it. The CI job
`windows-driver` compiles it with Visual Studio and the WDK. Installing it on a normal PC needs
Microsoft's attestation signature, which needs an EV certificate. Until then it runs only on a PC in
test-signing mode.

Where it lives:

- `driver/windows/huysync_vad/`: the driver (WaveRT and PortCls, WDM), its INF, and the protocol header
  shared with huysyncd. Written from Microsoft's documentation, not from its samples, whose licence
  (MS-PL) is not on this project's list.
- `apps/windows/vad_setup/`: `huysync-vad-setup install|remove`, which creates the root device
  `ROOT\HuygenSync`.
- `backends/wasapi/vad_backend.cpp`: huysyncd reads the output's sound and tells the driver the delay.
- `backends/wasapi/vad_logic.cpp`: the checks on everything the driver returns (tested on Linux, w5_02 and
  w5_03).

How it fits the takeover (W4): when the driver is installed, the takeover moves Windows' default output to
"HuygenSync" in preference to any virtual cable (w5_01). Players then play into it, and huysyncd reads
the sound from the driver instead of using WASAPI loopback.

## Trying it before it is signed (the owner's PC only)

1. `bcdedit /set testsigning on` as administrator. Secure Boot must be off, which is a firmware setting.
   Restart. Windows shows "Test Mode" on the desktop.
2. Download the `huygensync-driver-testsigned` artifact from the `windows-driver` CI job.
3. Trust the WDK test certificate that signed it, as the WDK's documentation describes.
4. As administrator: `huysync-vad-setup install huysync_vad.inf`.
5. "HuygenSync" appears among the outputs. Start huysyncd, play a video in a browser, and compare the
   lip sync with and without the driver.

Undo: `huysync-vad-setup remove`, then `bcdedit /set testsigning off`, and turn Secure Boot back on.

## Open questions for that test

- Whether players use the reported delay. The driver reports it as the device's codec delay
  (`KSRTAUDIO_HWLATENCY`), which Windows adds into `IAudioClient::GetStreamLatency`. Players that only
  use `IAudioClock` positions may ignore it. If so, the next step is packet mode
  (`IMiniportWaveRTOutputStream`), whose presentation position can trail by the group delay.
- Whether a change in delay reaches a stream that is already open. Windows may read the latency only
  when a stream opens, so a player may need to reopen its output after the group changes.

## Why a driver

Applications on Windows play to an *endpoint*. For "play anything on the HuygenSync group" HuygenSync must
appear as an endpoint named "HuygenSync". WASAPI loopback (the driverless fallback) captures what another
endpoint plays, but that endpoint also plays the audio itself, undelayed and out of sync with the group.

## Shape

- A virtual audio driver (WaveRT, PortCls) exposing one render endpoint "HuygenSync" (stereo, 48 kHz
  float; Windows' engine converts anything else) and no physical output.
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
