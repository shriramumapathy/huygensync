// What a guest speaker sees (P21): one button that turns this phone into one of the group's speakers. The
// browser only plays sound after a tap, so nothing starts by itself. Audio comes over its own WebSocket
// (/api/stream) as numbered blocks; pings keep this phone's clock matched to the computer's, and reports
// say what has played and when, so the daemon keeps this phone in time with the others.
import { useEffect, useRef, useState } from "react";
import { Button, Card, Heading, Text } from "../ui/kit";

import {
  ClockSync,
  parseBlock,
  RATE,
  reportMessage,
  Schedule,
} from "../speaker/player";

const DEVICE_TOKEN = "huysync-device-token";

function token(): string {
  try {
    return window.localStorage.getItem(DEVICE_TOKEN) ?? "";
  } catch {
    return "";
  }
}

type Phase = "idle" | "starting" | "playing" | "stopped";

export function Speaker() {
  const [phase, setPhase] = useState<Phase>("idle");
  const [underruns, setUnderruns] = useState(0);
  const stop = useRef<(() => void) | null>(null);
  useEffect(() => () => stop.current?.(), []);

  const start = async () => {
    setPhase("starting");
    const ctx = new AudioContext({ sampleRate: RATE, latencyHint: "playback" });
    await ctx.resume();
    const sync = new ClockSync();
    const schedule = new Schedule();
    const ws = new WebSocket(
      `${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/api/stream?token=${token()}`,
    );
    ws.binaryType = "arraybuffer";
    let pings = 0;
    const ping = () => {
      if (ws.readyState === WebSocket.OPEN)
        ws.send(JSON.stringify({ t: "ping", c: performance.now() }));
      pings += 1;
    };
    const timers = [
      // Quick pings at first to match the clocks, then now and then to keep them matched.
      window.setInterval(() => (pings < 10 ? ping() : undefined), 300),
      window.setInterval(ping, 3000),
      window.setInterval(() => {
        if (
          !sync.ready ||
          ws.readyState !== WebSocket.OPEN ||
          schedule.generation < 0
        )
          return;
        const ts = ctx.getOutputTimestamp();
        if (ts.contextTime === undefined || ts.performanceTime === undefined)
          return;
        // The output timestamp already says when that frame leaves the speaker: no extra latency to add.
        ws.send(
          reportMessage(
            schedule,
            ts.contextTime,
            sync.toDaemonNs(ts.performanceTime),
            0,
          ),
        );
        setUnderruns(schedule.underruns);
      }, 250),
    ];
    ws.onopen = () => {
      setPhase("playing");
      ping();
    };
    ws.onmessage = (e) => {
      if (typeof e.data === "string") {
        const m = JSON.parse(e.data) as { t?: string; c?: number; d?: number };
        if (
          m.t === "pong" &&
          typeof m.c === "number" &&
          typeof m.d === "number"
        )
          sync.add(m.c, performance.now(), m.d);
        return;
      }
      const b = parseBlock(e.data as ArrayBuffer);
      if (!b) return;
      const buf = ctx.createBuffer(2, b.left.length, RATE);
      buf.copyToChannel(b.left, 0);
      buf.copyToChannel(b.right, 1);
      const src = ctx.createBufferSource();
      src.buffer = buf;
      src.connect(ctx.destination);
      src.start(schedule.place(b, ctx.currentTime));
    };
    const end = () => {
      timers.forEach((t) => window.clearInterval(t));
      ws.close();
      void ctx.close();
      setPhase("stopped");
    };
    ws.onclose = () => end();
    stop.current = end;
  };

  return (
    <Card padding={5} data-testid="speaker">
      <Heading level={3}>Play here</Heading>
      <Text color="secondary">
        This phone becomes one of the speakers, in time with the others. Keep it
        unlocked and its screen on; turn its volume up.
      </Text>
      <div style={{ marginTop: 16 }}>
        {phase === "idle" || phase === "stopped" ? (
          <Button
            label={phase === "stopped" ? "Join again" : "Tap to join"}
            variant="primary"
            clickAction={start}
            data-testid="speaker-join"
          />
        ) : (
          <Button
            label="Stop"
            variant="secondary"
            clickAction={async () => stop.current?.()}
          />
        )}
      </div>
      {phase === "playing" && (
        <Text color="secondary" size="sm">
          {underruns
            ? `Playing. The network was too slow ${underruns} times.`
            : "Playing."}
        </Text>
      )}
    </Card>
  );
}
