import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";

import {
  ApiError,
  deviceName,
  guestToken,
  HuysyncClient,
  pairCode,
  pairDevice,
  readToken,
  type SocketLike,
} from "./client";

class FakeSocket implements SocketLike {
  readyState = 0;
  sent: Record<string, unknown>[] = [];
  onopen: ((ev: unknown) => void) | null = null;
  onclose: ((ev: unknown) => void) | null = null;
  onmessage: ((ev: { data: unknown }) => void) | null = null;
  constructor(readonly url: string) {}
  send(data: string) {
    this.sent.push(JSON.parse(data));
  }
  close() {
    this.readyState = 3;
    this.onclose?.({});
  }
  open() {
    this.readyState = 1;
    this.onopen?.({});
  }
  deliver(m: unknown) {
    this.onmessage?.({ data: JSON.stringify(m) });
  }
}

describe("the client speaks JSON-RPC over one socket", () => {
  let sockets: FakeSocket[];
  let states: string[];
  let telemetry: unknown[];
  let events: unknown[];
  let client: HuysyncClient;
  beforeEach(() => {
    vi.useFakeTimers();
    sockets = [];
    states = [];
    telemetry = [];
    events = [];
    client = new HuysyncClient(
      (t) => `ws://h/api/ws?token=${t}`,
      {
        onState: (s) => states.push(s),
        onTelemetry: (f) => telemetry.push(f),
        onEvent: (e) => events.push(e),
      },
      (u) => {
        const s = new FakeSocket(u);
        sockets.push(s);
        return s;
      },
    );
  });
  afterEach(() => vi.useRealTimers());

  it("sends requests, matches replies, and passes notifications on", async () => {
    client.connect("ab");
    expect(sockets[0]?.url).toBe("ws://h/api/ws?token=ab");
    await expect(client.call("state.get", {})).rejects.toThrow("not connected");
    sockets[0]!.open();
    const ok = client.call("output.set_gain", { id: "spk0", gain: 0.5 });
    const bad = client.call("output.set_gain", { id: "spk0", gain: 9 });
    const [a, b] = sockets[0]!.sent;
    expect(a).toMatchObject({
      jsonrpc: "2.0",
      huysync: 1,
      method: "output.set_gain",
      params: { id: "spk0", gain: 0.5 },
    });
    sockets[0]!.deliver({
      jsonrpc: "2.0",
      id: b!.id,
      error: {
        message: "gain must be within 0..4",
        data: { kind: "out_of_range" },
      },
    });
    sockets[0]!.deliver({ jsonrpc: "2.0", id: a!.id, result: { gain: 0.5 } });
    sockets[0]!.deliver({
      jsonrpc: "2.0",
      method: "telemetry",
      params: { t_ms: 1 },
    });
    sockets[0]!.deliver({
      jsonrpc: "2.0",
      method: "event",
      params: { type: "scene", name: "x" },
    });
    sockets[0]!.onmessage?.({ data: "not json" });
    await expect(ok).resolves.toEqual({ gain: 0.5 });
    await expect(bad).rejects.toMatchObject({ kind: "out_of_range" });
    expect(telemetry).toEqual([{ t_ms: 1 }]);
    expect(events).toEqual([{ type: "scene", name: "x" }]);
    expect(states).toEqual(["connecting", "open"]);
  });

  it("fails what is pending when the daemon goes away, and reconnects", async () => {
    client.connect("ab");
    sockets[0]!.open();
    const p = client.call("state.get", {});
    sockets[0]!.close();
    await expect(p).rejects.toBeInstanceOf(ApiError);
    expect(states.at(-1)).toBe("closed");
    vi.advanceTimersByTime(2000);
    expect(sockets).toHaveLength(2);
    // A socket that never opens: a stopped daemon or an old token. Retried more slowly.
    sockets[1]!.close();
    expect(states.at(-1)).toBe("refused");
    vi.advanceTimersByTime(4999);
    expect(sockets).toHaveLength(2);
    vi.advanceTimersByTime(1);
    expect(sockets).toHaveLength(3);
    client.close();
    vi.advanceTimersByTime(10000);
    expect(sockets).toHaveLength(3);
  });

  it("names the zone in every request once one is chosen", () => {
    client.connect("ab");
    sockets[0]!.open();
    void client.call("state.get", {}).catch(() => {});
    client.zone = "kitchen";
    void client.call("state.get", {}).catch(() => {});
    expect(sockets[0]!.sent[0]).not.toHaveProperty("zone");
    expect(sockets[0]!.sent[1]).toMatchObject({
      zone: "kitchen",
      method: "state.get",
    });
    client.close();
  });

  it("sends one request to another zone without changing its own", () => {
    client.connect("ab");
    sockets[0]!.open();
    client.zone = "kitchen";
    void client.call("group.add", { id: "spk" }, "patio").catch(() => {});
    void client.call("group.remove", { id: "spk" }, "main").catch(() => {});
    void client.call("state.get", {}).catch(() => {});
    expect(sockets[0]!.sent[0]).toMatchObject({
      zone: "patio",
      method: "group.add",
    });
    expect(sockets[0]!.sent[1]).not.toHaveProperty("zone");
    expect(sockets[0]!.sent[2]).toMatchObject({ zone: "kitchen" });
    client.close();
  });

  it("without a token it does not try", () => {
    client.connect("");
    expect(sockets).toHaveLength(0);
    expect(states).toEqual(["no-token"]);
  });
});

describe("the session token", () => {
  const t = "a".repeat(64);
  it("comes from the address and is remembered for the tab", () => {
    const store = new Map<string, string>();
    const storage = {
      getItem: (k: string) => store.get(k) ?? null,
      setItem: (k: string, v: string) => void store.set(k, v),
    };
    expect(readToken(`#token=${t}`, storage)).toEqual({
      token: t,
      fromHash: true,
    });
    expect(readToken("", storage)).toEqual({ token: t, fromHash: false });
    expect(readToken("#token=short", null)).toEqual({
      token: "",
      fromHash: false,
    });
  });
});

describe("pairing a phone", () => {
  it("finds the code in the address", () => {
    expect(pairCode("#pair=K7Q2MX9P")).toBe("K7Q2MX9P");
    expect(pairCode("#token=" + "a".repeat(64))).toBeNull();
    expect(pairCode("#pair=<script>")).toBeNull();
    // Guest links (P20) carry the key itself: 64 lower-case hex digits, nothing else.
    expect(guestToken("#guest=" + "ab".repeat(32))).toBe("ab".repeat(32));
    expect(guestToken("#guest=" + "ab".repeat(32) + "c")).toBeNull();
    expect(guestToken("#guest=" + "AB".repeat(32))).toBeNull();
    expect(guestToken("#pair=K7Q2MX9P")).toBeNull();
  });
  it("names the device from its browser", () => {
    expect(
      deviceName(
        "Mozilla/5.0 (Linux; Android 14; CPH2621 Build/UP1A) AppleWebKit",
      ),
    ).toBe("CPH2621");
    expect(
      deviceName("Mozilla/5.0 (iPhone; CPU iPhone OS 17_0 like Mac OS X)"),
    ).toBe("iPhone");
    expect(deviceName("Mozilla/5.0 (X11; Linux x86_64)")).toBe("browser");
  });
  it("keeps a well-formed token and reports a refusal", async () => {
    const ok = await pairDevice("K7Q2MX9P", "p", async () => ({
      status: 200,
      json: async () => ({ token: "b".repeat(64) }),
    }));
    expect(ok).toEqual({ token: "b".repeat(64) });
    const wrong = await pairDevice("K7Q2MX9P", "p", async () => ({
      status: 403,
      json: async () => ({ error: "that code is not the one shown" }),
    }));
    expect(wrong).toEqual({ error: "that code is not the one shown" });
    const odd = await pairDevice("K7Q2MX9P", "p", async () => ({
      status: 200,
      json: async () => ({ token: "nope" }),
    }));
    expect("error" in odd).toBe(true);
  });
});

describe("after the daemon goes away", () => {
  it("says when it tries again, and tries at once when asked", () => {
    vi.useFakeTimers();
    vi.setSystemTime(1000);
    const sockets: FakeSocket[] = [];
    const retries: [number, number][] = [];
    const client = new HuysyncClient(
      (t) => `ws://h/api/ws?token=${t}`,
      { onState: () => {}, onTelemetry: () => {}, onEvent: () => {}, onRetry: (at, wait) => retries.push([at, wait]) },
      (u) => {
        const s = new FakeSocket(u);
        sockets.push(s);
        return s;
      },
    );
    client.connect("tok");
    sockets[0]!.open();
    sockets[0]!.close();
    expect(retries).toEqual([[3000, 2000]]); // it had been open: back soon
    client.retryNow();
    expect(sockets).toHaveLength(2);
    expect(sockets[1]!.url).toContain("token=tok");
    client.retryNow(); // still connecting: not a second socket
    expect(sockets).toHaveLength(2);
    sockets[1]!.close();
    expect(retries[1]).toEqual([6000, 5000]); // never opened: the daemon is not there, wait longer
    client.close();
    vi.useRealTimers();
  });
});
