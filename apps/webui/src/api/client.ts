// The connection to the daemon: one WebSocket carrying JSON-RPC requests, replies, "telemetry" frames and
// "event" notifications. Typed by the generated method list, so a call the daemon does not know, or with
// a parameter it would refuse by type, does not compile.
import type { MethodName, Methods } from "./methods.gen";

export interface SocketLike {
  readyState: number;
  send(data: string): void;
  close(): void;
  onopen: ((ev: unknown) => void) | null;
  onclose: ((ev: unknown) => void) | null;
  onmessage: ((ev: { data: unknown }) => void) | null;
}

export type SocketFactory = (url: string) => SocketLike;

export type ConnectionState =
  "no-token" | "connecting" | "open" | "closed" | "refused";

export class ApiError extends Error {
  constructor(
    readonly kind: string,
    message: string,
  ) {
    super(message);
  }
}

export interface ClientHandlers {
  onState(state: ConnectionState): void;
  onTelemetry(frame: unknown): void;
  onEvent(event: Record<string, unknown>): void;
  /** After a connection closed: the next try is due at `at` (ms since the epoch), `wait` ms from now. */
  onRetry?(at: number, wait: number): void;
}

const OPEN = 1;

export class HuysyncClient {
  private socket: SocketLike | null = null;
  private nextId = 1;
  private pending = new Map<
    number,
    { resolve: (v: unknown) => void; reject: (e: Error) => void }
  >();
  private retry: ReturnType<typeof setTimeout> | null = null;
  private opened = false;
  private stopped = false;
  private token: string | null = null;
  /** The zone requests go to; empty: main (the field is left out, as for a daemon without zones). */
  zone = "";

  constructor(
    private readonly url: (token: string) => string,
    private readonly handlers: ClientHandlers,
    private readonly factory: SocketFactory = (u) =>
      new WebSocket(u) as unknown as SocketLike,
    private readonly retryMs = { afterOpen: 2000, neverOpened: 5000 },
  ) {}

  connect(token: string): void {
    this.stopped = false;
    this.token = token;
    if (this.retry) clearTimeout(this.retry);
    if (!token) {
      this.handlers.onState("no-token");
      return;
    }
    const s = this.factory(this.url(token));
    this.socket = s;
    this.opened = false;
    this.handlers.onState("connecting");
    s.onopen = () => {
      this.opened = true;
      this.handlers.onState("open");
    };
    s.onclose = () => {
      if (this.socket !== s) return; // replaced by a newer connection
      for (const p of this.pending.values())
        p.reject(new ApiError("disconnected", "the daemon went away"));
      this.pending.clear();
      // Closed before it opened: the daemon is not running, or this token is from an earlier start.
      this.handlers.onState(this.opened ? "closed" : "refused");
      if (!this.stopped) {
        const wait = this.opened ? this.retryMs.afterOpen : this.retryMs.neverOpened;
        this.retry = setTimeout(() => this.connect(token), wait);
        this.handlers.onRetry?.(Date.now() + wait, wait);
      }
    };
    s.onmessage = (ev) => this.receive(String(ev.data));
  }

  /** Try again now instead of at the next retry (after a connection closed). */
  retryNow(): void {
    if (this.token !== null && !this.stopped && (this.socket?.readyState ?? 3) >= 2) this.connect(this.token); // closing or closed
  }

  close(): void {
    this.stopped = true;
    if (this.retry) clearTimeout(this.retry);
    this.socket?.close();
  }

  /** `zone`: send this one request to another zone than the one this client talks to ('main': the main one). */
  call<M extends MethodName>(
    method: M,
    params: Methods[M],
    zone?: string,
  ): Promise<unknown> {
    return new Promise((resolve, reject) => {
      const s = this.socket;
      if (!s || s.readyState !== OPEN) {
        reject(new ApiError("disconnected", "not connected"));
        return;
      }
      const id = this.nextId++;
      this.pending.set(id, { resolve, reject });
      const req: Record<string, unknown> = {
        jsonrpc: "2.0",
        huysync: 1,
        id,
        method,
        params,
      };
      const to = zone === undefined ? this.zone : zone === "main" ? "" : zone;
      if (to) req.zone = to;
      s.send(JSON.stringify(req));
    });
  }

  private receive(text: string): void {
    let m: Record<string, unknown>;
    try {
      m = JSON.parse(text) as Record<string, unknown>;
    } catch {
      return; // not ours to understand
    }
    if (typeof m.id === "number" && this.pending.has(m.id)) {
      const p = this.pending.get(m.id)!;
      this.pending.delete(m.id);
      const err = m.error as
        { message?: string; data?: { kind?: string } } | undefined;
      if (err)
        p.reject(
          new ApiError(err.data?.kind ?? "error", err.message ?? "refused"),
        );
      else p.resolve(m.result);
    } else if (m.method === "telemetry") {
      this.handlers.onTelemetry(m.params);
    } else if (
      m.method === "event" &&
      typeof m.params === "object" &&
      m.params !== null
    ) {
      this.handlers.onEvent(m.params as Record<string, unknown>);
    }
  }
}

/** The session token arrives in the address (#token=...) and is kept for this tab only. */
/** The page is on this computer (its own address), not a phone on the network: the controls only this
 *  computer may use (stopping the daemon, taking the outputs, the configuration, pairing) are shown. */
export function onThisComputer(): boolean {
  if (typeof location === "undefined") return true;
  // app.huysync: the Windows app's own page. A phone may use HTTPS too now (P19), so the scheme says nothing.
  return (
    location.hostname === "127.0.0.1" ||
    location.hostname === "localhost" ||
    location.hostname === "app.huysync"
  );
}

/** The pairing code in an address a phone opened (#pair=CODE), if any. */
export function pairCode(hash: string): string | null {
  const m = /pair=([2-9A-HJ-NP-Za-hj-np-z-]{8,12})/.exec(hash);
  return m?.[1] ?? null;
}

/** The key in a guest link a phone opened (#guest=TOKEN, P20), if any. */
export function guestToken(hash: string): string | null {
  const m = /guest=([0-9a-f]{64})(?![0-9a-f])/.exec(hash);
  return m?.[1] ?? null;
}

/** A name the phone gives itself when it pairs: its platform, in a few words. */
export function deviceName(userAgent: string): string {
  if (/iPhone/.test(userAgent)) return "iPhone";
  if (/iPad/.test(userAgent)) return "iPad";
  const android = /Android[^;)]*;\s*([^;)]+?)(?:\s+Build|\))/.exec(userAgent);
  if (android?.[1]) return android[1].trim().slice(0, 40);
  if (/Android/.test(userAgent)) return "Android phone";
  return "browser";
}

/** Pairs this device with the code shown on the computer: the device token, or an error message. */
export async function pairDevice(
  code: string,
  name: string,
  post: (
    body: string,
  ) => Promise<{ status: number; json: () => Promise<unknown> }>,
): Promise<{ token: string } | { error: string }> {
  try {
    const r = await post(JSON.stringify({ code, name }));
    const body = (await r.json()) as { token?: string; error?: string };
    if (
      r.status === 200 &&
      typeof body.token === "string" &&
      /^[0-9a-f]{64}$/.test(body.token)
    )
      return { token: body.token };
    return { error: body.error ?? `pairing failed (${r.status})` };
  } catch {
    return { error: "the computer did not answer" };
  }
}

export function readToken(
  hash: string,
  storage: Pick<Storage, "getItem" | "setItem"> | null,
): {
  token: string;
  fromHash: boolean;
} {
  const m = /token=([0-9a-f]{64})/.exec(hash);
  if (m?.[1]) {
    try {
      storage?.setItem("huysync-token", m[1]);
    } catch {
      /* a private window: keep it in memory */
    }
    return { token: m[1], fromHash: true };
  }
  try {
    return { token: storage?.getItem("huysync-token") ?? "", fromHash: false };
  } catch {
    return { token: "", fromHash: false };
  }
}
