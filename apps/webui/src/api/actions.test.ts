import { describe, expect, it } from "vitest";
import { Coalescer } from "./actions";

function deferred<T>() {
  let resolve!: (v: T) => void;
  let reject!: (e: unknown) => void;
  const promise = new Promise<T>((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

const tick = () => new Promise((r) => setTimeout(r, 0));

describe("Coalescer", () => {
  it("sends at once when nothing is in flight for the key", async () => {
    const q = new Coalescer();
    const sent: number[] = [];
    await q.run("vol", async () => sent.push(1));
    expect(sent).toEqual([1]);
    expect(q.busy("vol")).toBe(false);
  });

  it("keeps one request in flight per key and sends only the latest of those that waited", async () => {
    const q = new Coalescer();
    const first = deferred<string>();
    const sent: string[] = [];
    const a = q.run("trim", () => {
      sent.push("a");
      return first.promise;
    });
    const b = q.run("trim", async () => {
      sent.push("b");
      return "b";
    });
    const c = q.run("trim", async () => {
      sent.push("c");
      return "c";
    });
    expect(sent).toEqual(["a"]);
    expect(q.busy("trim")).toBe(true);
    first.resolve("a");
    // Every caller hears the result of the value that was finally sent; "b" never went out.
    expect(await Promise.all([a, b, c])).toEqual(["c", "c", "c"]);
    expect(sent).toEqual(["a", "c"]);
    expect(q.busy("trim")).toBe(false);
  });

  it("does not hold one key behind another", async () => {
    const q = new Coalescer();
    const slow = deferred<void>();
    const sent: string[] = [];
    void q.run("a", () => {
      sent.push("a");
      return slow.promise;
    });
    await q.run("b", async () => {
      sent.push("b");
    });
    expect(sent).toEqual(["a", "b"]);
    slow.resolve();
  });

  it("passes a refusal to the callers and frees the key", async () => {
    const q = new Coalescer();
    await expect(q.run("x", () => Promise.reject(new Error("refused")))).rejects.toThrow("refused");
    expect(q.busy("x")).toBe(false);
    await expect(q.run("x", async () => 2)).resolves.toBe(2);
  });

  it("tells subscribers when a key becomes busy and idle", async () => {
    const q = new Coalescer();
    const seen: boolean[] = [];
    q.subscribe(() => seen.push(q.busy("k")));
    const d = deferred<void>();
    const p = q.run("k", () => d.promise);
    d.resolve();
    await p;
    await tick();
    expect(seen).toEqual([true, false]);
  });
});
