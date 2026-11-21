// Lip-sync check (P24). On the computer: a test page for the screen you watch, flashing white with a click
// on an uneven beat; the click goes out through HuygenSync, and the flash is held back by what players are
// told, as a player would. On a paired phone over HTTPS: film that screen for 25 seconds; the daemon finds
// how far each click is from its flash and proposes a correction. By hand: nudge the correction.
import { useCallback, useEffect, useRef, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import {
  Envelope,
  FLASH_MS,
  flashSchedule,
  luma,
  SampleClock,
} from "../lipsync/film";
import { RATE } from "../speaker/player";
import { Badge, Button, Card, Heading, Text } from "../ui/kit";
import { canMeasureHere } from "./Seat";

const FILM_MS = 25000;

interface CheckResult {
  ok: boolean;
  offset_ms: number;
  spread_ms: number;
  events: number;
  fps: number;
  reason: string;
  trim_ms: number;
}

/** The test page: full screen, black, a white flash with a click on the beat. */
function TestPage({
  lipsyncMs,
  onClose,
}: {
  lipsyncMs: number;
  onClose: () => void;
}) {
  const [lit, setLit] = useState(false);
  const host = useRef<HTMLDivElement>(null);
  useEffect(() => {
    const ctx = new AudioContext();
    let raf = 0;
    let stopped = false;
    void host.current?.requestFullscreen?.().catch(() => undefined);
    void ctx.resume().then(() => {
      if (stopped) return;
      const start = ctx.currentTime + 1;
      const flashes: number[] = []; // when each flash should be seen, on performance.now()
      for (let k = 0; k < 40; k++) {
        const at = start + flashSchedule(k) / 1000;
        const osc = ctx.createOscillator();
        const gain = ctx.createGain();
        osc.frequency.value = 2000;
        gain.gain.setValueAtTime(0.8, at);
        gain.gain.exponentialRampToValueAtTime(0.001, at + 0.03);
        osc.connect(gain).connect(ctx.destination);
        osc.start(at);
        osc.stop(at + 0.04);
        flashes.push(at);
      }
      const frame = (now: number) => {
        // When the click leaves this browser, on performance.now(), plus what players are told to wait.
        const ts = ctx.getOutputTimestamp();
        const toPerf = (t: number) =>
          (ts.performanceTime ?? now) +
          (t - (ts.contextTime ?? ctx.currentTime)) * 1000;
        // On the screen refresh nearest the moment: half a frame early counts.
        const on = flashes.some((t) => {
          const seen = toPerf(t) + lipsyncMs;
          return now + 8 >= seen && now + 8 < seen + FLASH_MS;
        });
        setLit(on);
        raf = requestAnimationFrame(frame);
      };
      raf = requestAnimationFrame(frame);
    });
    return () => {
      stopped = true;
      cancelAnimationFrame(raf);
      void ctx.close();
      if (document.fullscreenElement)
        void document.exitFullscreen().catch(() => undefined);
    };
  }, [lipsyncMs]);
  return (
    <div
      ref={host}
      data-testid="lipsync-test-page"
      onClick={onClose}
      style={{
        position: "fixed",
        inset: 0,
        zIndex: 1000,
        background: lit ? "#fff" : "#000",
        cursor: "pointer",
      }}
    >
      <span
        style={{
          position: "absolute",
          bottom: 16,
          left: 16,
          color: "#666",
          fontSize: 14,
        }}
      >
        Film this with the phone. Click to close.
      </span>
    </div>
  );
}

/** Films the screen and records the room on the phone, then asks the daemon what it saw. */
async function film(
  onProgress: (s: string) => void,
): Promise<Record<string, unknown>> {
  const stream = await navigator.mediaDevices.getUserMedia({
    video: {
      facingMode: "environment",
      frameRate: { ideal: 60 },
      width: { ideal: 640 },
    },
    audio: {
      echoCancellation: false,
      noiseSuppression: false,
      autoGainControl: false,
      channelCount: 1,
    },
  });
  const video = document.createElement("video");
  video.muted = true;
  video.playsInline = true;
  video.srcObject = stream;
  await video.play();
  const canvas = document.createElement("canvas");
  canvas.width = 32;
  canvas.height = 24;
  const g = canvas.getContext("2d", { willReadFrequently: true })!;
  const frames: [number, number][] = [];
  const ctx = new AudioContext({ sampleRate: RATE });
  await ctx.resume();
  const env = new Envelope(ctx.sampleRate);
  const clock = new SampleClock(ctx.sampleRate);
  const proc = ctx.createScriptProcessor(1024, 1, 1);
  proc.onaudioprocess = (e) => {
    env.push(new Float32Array(e.inputBuffer.getChannelData(0)));
    clock.arrived(env.samples, performance.now());
  };
  ctx.createMediaStreamSource(stream).connect(proc);
  proc.connect(ctx.destination); // silent: a ScriptProcessor only runs while connected
  const began = performance.now();
  await new Promise<void>((resolve) => {
    const onFrame = (now: number, meta: { captureTime?: number }) => {
      g.drawImage(video, 0, 0, canvas.width, canvas.height);
      const t = meta.captureTime ?? now;
      if (!frames.length || t > frames[frames.length - 1]![0])
        frames.push([
          t,
          luma(
            g.getImageData(0, 0, canvas.width, canvas.height).data,
            canvas.width,
            canvas.height,
          ),
        ]);
      onProgress(`Filming… ${Math.ceil((FILM_MS - (now - began)) / 1000)} s`);
      if (now - began < FILM_MS) video.requestVideoFrameCallback(onFrame);
      else resolve();
    };
    video.requestVideoFrameCallback(onFrame);
  });
  const settings = stream.getAudioTracks()[0]?.getSettings() as
    { latency?: number } | undefined;
  stream.getTracks().forEach((t) => t.stop());
  await ctx.close();
  return {
    video: frames,
    audio_t0_ms: Math.max(0, clock.firstMs((settings?.latency ?? 0) * 1000)),
    audio_step_ms: 2,
    audio: env.values.map((v) => Math.round(v * 10000) / 10000),
  };
}

export function LipsyncCard() {
  const { state, act, call, computer } = useHuysync();
  const [testing, setTesting] = useState(false);
  const [busy, setBusy] = useState("");
  const [result, setResult] = useState<CheckResult | null>(null);
  const engine = state?.engine;
  const trim = engine?.lipsync_trim_ms ?? 0;
  const check = useCallback(async () => {
    setResult(null);
    try {
      const data = await film(setBusy);
      setBusy("Looking at the film…");
      setResult((await call("lipsync.check", data as never)) as CheckResult);
    } catch {
      setResult({
        ok: false,
        reason: "The camera or microphone was not allowed.",
        offset_ms: 0,
        spread_ms: 0,
        events: 0,
        fps: 0,
        trim_ms: trim,
      });
    }
    setBusy("");
  }, [call, trim]);
  return (
    <Card padding={4} data-testid="lipsync">
      <div className="hs-panel-title">
        <div style={{ display: "flex", flexDirection: "column", gap: 4 }}>
          <Heading level={3}>Lip-sync</Heading>
          <Text color="secondary" size="sm">
            {`Video players are told ${(engine?.lipsync_ms ?? 0).toFixed(0)} ms`}
            {trim ? `, of which ${trim.toFixed(1)} ms is a correction.` : "."}
          </Text>
        </div>
        <div className="hs-row">
          {computer && (
            <Button
              label="Show the test page"
              variant="secondary"
              data-testid="lipsync-show"
              clickAction={async () => setTesting(true)}
            />
          )}
          {canMeasureHere(computer) && (
            <Button
              label={busy || "Film the screen"}
              variant="primary"
              isLoading={!!busy}
              data-testid="lipsync-film"
              clickAction={check}
            />
          )}
          {[-10, -1, 1, 10].map((d) => (
            <Button
              key={d}
              label={`${d > 0 ? "+" : ""}${d}`}
              size="sm"
              variant="ghost"
              clickAction={async () =>
                void (await act("lipsync.set_trim", { trim_ms: trim + d }))
              }
            />
          ))}
        </div>
      </div>
      <Text color="secondary" size="sm">
        Open the test page on the computer and show it full screen on the screen
        you watch; then, on a paired phone, film it from your seat. If the sound
        is still early, press −; late, press +.
      </Text>
      {result && (
        <div
          className="hs-row"
          style={{ marginTop: 10 }}
          data-testid="lipsync-result"
        >
          {result.ok ? (
            <>
              <Badge
                variant="success"
                label={`Sound ${Math.abs(result.offset_ms).toFixed(1)} ms ${result.offset_ms >= 0 ? "late" : "early"}`}
              />
              <Text
                color="secondary"
                size="sm"
              >{`${result.events} flashes, spread ${result.spread_ms.toFixed(1)} ms, camera ${result.fps.toFixed(0)} fps`}</Text>
              <Button
                label="Use it"
                size="sm"
                variant="primary"
                clickAction={async () =>
                  void (await act(
                    "lipsync.set_trim",
                    { trim_ms: result.trim_ms },
                    "lip-sync corrected",
                  ))
                }
              />
            </>
          ) : (
            <Badge variant="warning" label={result.reason || "No result"} />
          )}
        </div>
      )}
      {testing && (
        <TestPage
          lipsyncMs={engine?.lipsync_ms ?? 0}
          onClose={() => setTesting(false)}
        />
      )}
    </Card>
  );
}
