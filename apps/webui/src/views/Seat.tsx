// Measure from where you sit (P22): on a paired phone over HTTPS, the phone's microphone records the test
// sweeps at the seat and streams them to the computer, which measures with them as with its own
// microphone. Echo cancellation, noise suppression and automatic gain are switched off: they would change
// the sweeps. The phone listens for three seconds (matching its clock to the computer's) before the
// measurement starts, and stops when it ends.
import { useCallback, useEffect, useRef, useState } from "react";

import { MicChunker } from "../speaker/mic";
import { ClockSync, RATE } from "../speaker/player";

const DEVICE_TOKEN = "huysync-device-token";

function token(): string {
  try {
    return window.localStorage.getItem(DEVICE_TOKEN) ?? "";
  } catch {
    return "";
  }
}

/** Whether this page can measure: a phone (not the computer itself) on HTTPS with a microphone. */
export function canMeasureHere(onComputer: boolean): boolean {
  return (
    !onComputer &&
    window.isSecureContext &&
    !!navigator.mediaDevices?.getUserMedia
  );
}

export type SeatPhase = "idle" | "listening" | "measuring" | "error";

/** Listens, then calls `begin` (which starts the job); `stop` ends it. */
export function useSeatMic(begin: () => Promise<void>) {
  const [phase, setPhase] = useState<SeatPhase>("idle");
  const [error, setError] = useState("");
  const stopRef = useRef<(() => void) | null>(null);
  useEffect(() => () => stopRef.current?.(), []);

  const stop = useCallback(() => {
    stopRef.current?.();
    stopRef.current = null;
    setPhase("idle");
  }, []);

  const start = useCallback(async () => {
    setError("");
    let stream: MediaStream;
    try {
      stream = await navigator.mediaDevices.getUserMedia({
        audio: {
          echoCancellation: false,
          noiseSuppression: false,
          autoGainControl: false,
          channelCount: 1,
        },
      });
    } catch {
      setError("The microphone was not allowed.");
      setPhase("error");
      return;
    }
    setPhase("listening");
    const ctx = new AudioContext({ sampleRate: RATE });
    await ctx.resume();
    const sync = new ClockSync();
    const chunker = new MicChunker();
    const ws = new WebSocket(`wss://${location.host}/api/mic?token=${token()}`);
    ws.binaryType = "arraybuffer";
    const source = ctx.createMediaStreamSource(stream);
    // ScriptProcessor rather than a worklet: it runs everywhere, and its fixed delay is the same for every
    // speaker, so it cancels out of the measurement.
    const proc = ctx.createScriptProcessor(1024, 1, 1);
    proc.onaudioprocess = (e) => {
      if (!sync.ready || ws.readyState !== WebSocket.OPEN) return;
      const ts = ctx.getOutputTimestamp();
      if (ts.contextTime === undefined || ts.performanceTime === undefined)
        return;
      const input = e.inputBuffer.getChannelData(0);
      const capturedAt = e.playbackTime - input.length / RATE; // context time of the first sample
      const perfMs = ts.performanceTime + (capturedAt - ts.contextTime) * 1000;
      for (const b of chunker.push(
        new Float32Array(input),
        sync.toDaemonNs(perfMs),
      ))
        ws.send(b);
    };
    source.connect(proc);
    proc.connect(ctx.destination); // silent: a ScriptProcessor only runs while connected
    const ping = () => {
      if (ws.readyState === WebSocket.OPEN)
        ws.send(JSON.stringify({ t: "ping", c: performance.now() }));
    };
    const timers = [window.setInterval(ping, 250)];
    ws.onmessage = (e) => {
      if (typeof e.data !== "string") return;
      const m = JSON.parse(e.data) as { t?: string; c?: number; d?: number };
      if (m.t === "pong" && typeof m.c === "number" && typeof m.d === "number")
        sync.add(m.c, performance.now(), m.d);
    };
    const end = () => {
      timers.forEach((t) => window.clearInterval(t));
      ws.close();
      stream.getTracks().forEach((t) => t.stop());
      void ctx.close();
    };
    stopRef.current = end;
    ws.onclose = () => {
      if (stopRef.current === end) stop();
    };
    // Three seconds of listening: the clocks are matched and the computer has the phone's drift.
    timers.push(
      window.setTimeout(() => {
        setPhase("measuring");
        begin().catch(() => {
          setError("The measurement did not start.");
          stop();
        });
      }, 3000),
    );
  }, [begin, stop]);

  return { phase, error, start, stop };
}
