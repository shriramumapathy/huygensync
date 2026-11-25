// The daemon, for React: one connection per page, the state as the daemon publishes it, the latest
// telemetry, and `act` for anything that changes something (errors become the page's message).
import {
  createContext,
  useCallback,
  useContext,
  useEffect,
  useMemo,
  useRef,
  useState,
  type ReactNode,
} from "react";

import { BridgeSocket, webview } from "./bridge";
import {
  ApiError,
  deviceName,
  HuysyncClient,
  onThisComputer,
  guestToken,
  pairCode,
  pairDevice,
  readToken,
  type ConnectionState,
  type SocketLike,
} from "./client";
import type { MethodName, Methods } from "./methods.gen";
import {
  appendHistory,
  applyStateEvent,
  type DaemonState,
  type Telemetry,
} from "./store";

export interface Notice {
  text: string;
  tone: "info" | "warning" | "error" | "success";
  at: number;
  /** Puts back what the change did; the toast offers it as "Undo". */
  undo?: () => void;
  /** Notices with the same key are one toast that changes ("Night mode on", then "off"), not a pile. */
  key?: string;
}

export interface Huysync {
  connection: ConnectionState;
  /** When the connection is down: when the next try is due (ms since the epoch) and how long that wait is. */
  retryAt: { at: number; wait: number } | null;
  /** Try to reach the daemon again now. */
  reconnect(): void;
  state: DaemonState | null;
  telemetry: Telemetry | null;
  history: Map<string, number[]>;
  notice: Notice | null;
  /** A request whose reply the caller wants; a refusal throws. */
  call<M extends MethodName>(method: M, params: Methods[M]): Promise<unknown>;
  /** A change made from a control: a refusal is shown, not thrown. Returns the reply, or null. `zone`: made
   * in another zone than the one shown (moving a speaker between zones). */
  act<M extends MethodName>(
    method: M,
    params: Methods[M],
    done?: string,
    zone?: string,
  ): Promise<unknown>;
  say(text: string, tone?: Notice["tone"], undo?: () => void, key?: string): void;
  /** This session's changes the daemon confirmed, newest first (at most 30): Settings shows them. */
  changes: Notice[];
  events: Record<string, unknown>[];
  zone: string;
  /** Talk to another zone from now on: its state, its telemetry, its events. */
  setZone(zone: string): void;
  /** On a phone: pairs with the code shown on the computer. Null when it worked, else why not. */
  pair(code: string): Promise<string | null>;
  /** This page is on the computer itself (the daemon says so), not a paired phone. */
  computer: boolean;
  /** A guest (P20): a listener changes only their own output; null for a phone or the computer. */
  guest: { kind: "listener" | "speaker"; output?: string } | null;
}

const Ctx = createContext<Huysync | null>(null);

export function useHuysync(): Huysync {
  const v = useContext(Ctx);
  if (!v) throw new Error("useHuysync outside HuysyncProvider");
  return v;
}

function storage(): Storage | null {
  try {
    return window.sessionStorage;
  } catch {
    return null;
  }
}

// A paired phone's device token lasts across browser restarts (the computer's session token does not).
const DEVICE_TOKEN = "huysync-device-token";
function deviceToken(): string {
  try {
    return window.localStorage.getItem(DEVICE_TOKEN) ?? "";
  } catch {
    return "";
  }
}

export function HuysyncProvider({ children }: { children: ReactNode }) {
  const [connection, setConnection] = useState<ConnectionState>("connecting");
  const [retryAt, setRetryAt] = useState<{ at: number; wait: number } | null>(null);
  const [state, setState] = useState<DaemonState | null>(null);
  const [telemetry, setTelemetry] = useState<Telemetry | null>(null);
  const [syncHistory, setHistory] = useState(new Map<string, number[]>());
  const [notice, setNotice] = useState<Notice | null>(null);
  const [changes, setChanges] = useState<Notice[]>([]);
  const [events, setEvents] = useState<Record<string, unknown>[]>([]);
  const clientRef = useRef<HuysyncClient | null>(null);
  const reconnect = useCallback(() => clientRef.current?.retryNow(), []);
  const stateRef = useRef<DaemonState | null>(null);
  const [zone, setZoneState] = useState("main");
  // Until the daemon says, the page's own address decides (a phone never uses loopback).
  const [computer, setComputer] = useState(onThisComputer);
  const [guest, setGuest] = useState<Huysync["guest"]>(null);
  const zoneRef = useRef("main");

  const say = useCallback((text: string, tone: Notice["tone"] = "info", undo?: () => void, key?: string) => {
    const n: Notice = { text, tone, at: Date.now(), undo, key };
    setNotice(n);
    if (tone === "success") setChanges((c) => [n, ...c].slice(0, 30));
  }, []);

  const reload = useCallback(async () => {
    const c = clientRef.current;
    if (!c) return;
    const s = (await c.call("state.get", {})) as DaemonState;
    stateRef.current = s;
    setState(s);
  }, []);

  const pairWith = useCallback(async (code: string): Promise<string | null> => {
    const r = await pairDevice(
      code.trim(),
      deviceName(navigator.userAgent),
      (body) =>
        fetch("/api/pair", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body,
        }),
    );
    if ("error" in r) return r.error;
    try {
      window.localStorage.setItem(DEVICE_TOKEN, r.token);
    } catch {
      /* a private window: this page keeps it in memory */
    }
    clientRef.current?.connect(r.token);
    return null;
  }, []);

  useEffect(() => {
    // Inside the Windows app the API arrives through WebView2, not a WebSocket, and needs no token.
    const wv = webview();
    const client = new HuysyncClient(
      (t) =>
        `${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/api/ws?token=${t}`,
      {
        onState: (s) => {
          setConnection(s);
          if (s === "open") setRetryAt(null);
          if (s === "open") {
            void client
              .call("telemetry.subscribe", { rate_hz: 12, spectrum: true })
              .then(() => reload())
              .catch((e: Error) => say(e.message, "error"));
            void client
              .call("remote.status", {})
              .then((r) => {
                const who = r as { caller?: string; output?: string };
                setComputer(
                  who.caller === "computer" || who.caller === undefined,
                );
                setGuest(
                  who.caller === "listener" || who.caller === "speaker"
                    ? { kind: who.caller, output: who.output }
                    : null,
                );
              })
              .catch(() => {});
          }
        },
        onRetry: (at, wait) => setRetryAt({ at, wait }),
        onTelemetry: (f) => {
          const frame = f as Telemetry & { zone?: string };
          if (frame.zone && frame.zone !== zoneRef.current) return; // the zone left a moment ago
          setTelemetry(frame);
          setHistory((h) => appendHistory(h, frame));
        },
        onEvent: (e) => {
          if (typeof e.zone === "string" && e.zone !== zoneRef.current) return; // another zone's
          setEvents((list) => [e, ...list].slice(0, 50));
          // A speaker running down, leaving to charge, or back: the daemon says it in words.
          if (e.type === "battery" && typeof e.text === "string")
            say(e.text, e.change === "charged" ? "success" : "warning");
          if (e.type === "state") {
            const r = applyStateEvent(
              stateRef.current,
              e as unknown as { revision: number; patch: unknown },
            );
            if (r.stale) {
              void reload();
            } else if (r.state !== stateRef.current) {
              stateRef.current = r.state;
              setState(r.state);
            }
          }
        },
      },
      wv ? (): SocketLike => new BridgeSocket(wv) : undefined,
    );
    clientRef.current = client;
    if (wv) {
      client.connect("bridge");
      return () => client.close();
    }
    // A guest link: its key is this device's token from now on.
    const invited = guestToken(location.hash);
    if (invited) {
      window.history.replaceState(null, "", location.pathname);
      try {
        window.localStorage.setItem(DEVICE_TOKEN, invited);
      } catch {
        /* a private window: this page keeps it in memory */
      }
      client.connect(invited);
      return () => client.close();
    }
    // A phone opened the pairing address: trade the code for this device's own token first.
    const code = pairCode(location.hash);
    if (code) {
      window.history.replaceState(null, "", location.pathname);
      void pairWith(code).then((why) => {
        if (why) say(why, "error");
      });
      return () => client.close();
    }
    const { token, fromHash } = readToken(location.hash, storage());
    if (fromHash) window.history.replaceState(null, "", location.pathname); // keep the token out of the address bar
    client.connect(token || deviceToken());
    const onHash = () => {
      const t = readToken(location.hash, storage());
      if (t.fromHash) {
        window.history.replaceState(null, "", location.pathname);
        client.connect(t.token);
      }
    };
    window.addEventListener("hashchange", onHash);
    return () => {
      window.removeEventListener("hashchange", onHash);
      client.close();
    };
  }, [reload, say, pairWith]);

  const call = useCallback(
    <M extends MethodName>(method: M, params: Methods[M], zone?: string) => {
      const c = clientRef.current;
      if (!c)
        return Promise.reject(new ApiError("disconnected", "not connected"));
      return c.call(method, params, zone);
    },
    [],
  );

  const act = useCallback(
    async <M extends MethodName>(
      method: M,
      params: Methods[M],
      done?: string,
      zone?: string,
    ) => {
      try {
        const r = await call(method, params, zone);
        if (done) say(done, "success");
        return r;
      } catch (e) {
        say(e instanceof Error ? e.message : String(e), "error");
        return null;
      }
    },
    [call, say],
  );

  const setZone = useCallback(
    (next: string) => {
      const c = clientRef.current;
      if (!c || next === zoneRef.current) return;
      void (async () => {
        await c.call("telemetry.unsubscribe", {}).catch(() => null); // from the zone being left
        c.zone = next === "main" ? "" : next;
        zoneRef.current = next;
        // Nothing of the old zone stays on screen: the screens wait for the new zone's state.
        stateRef.current = null;
        setState(null);
        setZoneState(next);
        setTelemetry(null);
        setHistory(new Map());
        setEvents([]);
        try {
          await c.call("telemetry.subscribe", { rate_hz: 12, spectrum: true });
          await reload();
        } catch (e) {
          say(e instanceof Error ? e.message : String(e), "error");
        }
      })();
    },
    [reload, say],
  );

  const value = useMemo(
    () => ({
      connection,
      retryAt,
      reconnect,
      state,
      telemetry,
      history: syncHistory,
      notice,
      call,
      act,
      say,
      changes,
      events,
      zone,
      setZone,
      pair: pairWith,
      computer,
      guest,
    }),
    [
      connection,
      retryAt,
      reconnect,
      state,
      telemetry,
      syncHistory,
      notice,
      call,
      act,
      say,
      changes,
      events,
      zone,
      setZone,
      pairWith,
      computer,
      guest,
    ],
  );
  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}
