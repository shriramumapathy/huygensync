// Changes that never block the page. A control shows its new value at once (an overlay on the daemon's
// state), sends it in the background, and goes back to following the daemon once the daemon reports the
// same value. Per key (one control, one speaker's trim) only one request is in flight; values that arrive
// meanwhile replace each other, so dragging sends the latest value, not every value. A refusal rolls the
// control back and says why.
import { useCallback, useEffect, useRef, useState } from "react";

/** One request at a time per key; a task queued while one runs replaces the task queued before it. */
export class Coalescer {
  private readonly running = new Set<string>();
  private readonly queued = new Map<string, { task: () => Promise<unknown>; waiters: Waiter[] }>();
  private readonly listeners = new Set<() => void>();

  /** Resolves with the result of the task that finally ran for this key (this one, or a later one). */
  run<T>(key: string, task: () => Promise<T>): Promise<T> {
    return new Promise<T>((resolve, reject) => {
      const waiter: Waiter = { resolve: resolve as (v: unknown) => void, reject };
      if (!this.running.has(key)) {
        this.start(key, task, [waiter]);
        return;
      }
      const before = this.queued.get(key);
      this.queued.set(key, { task, waiters: [...(before?.waiters ?? []), waiter] });
    });
  }

  /** True while a request for this key is in flight or queued. */
  busy(key: string): boolean {
    return this.running.has(key) || this.queued.has(key);
  }

  subscribe(fn: () => void): () => void {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }

  private start(key: string, task: () => Promise<unknown>, waiters: Waiter[]): void {
    this.running.add(key);
    this.notify();
    let settled: Promise<unknown>;
    try {
      settled = Promise.resolve(task());
    } catch (e) {
      settled = Promise.reject(e);
    }
    settled.then(
      (v) => this.finish(key, waiters, (w) => w.resolve(v)),
      (e: unknown) => this.finish(key, waiters, (w) => w.reject(e)),
    );
  }

  private finish(key: string, waiters: Waiter[], settle: (w: Waiter) => void): void {
    this.running.delete(key);
    const next = this.queued.get(key);
    if (next) {
      this.queued.delete(key);
      // The earlier callers are answered by the newer value's result: theirs was never sent.
      this.start(key, next.task, [...waiters, ...next.waiters]);
      return;
    }
    waiters.forEach(settle);
    this.notify();
  }

  private notify(): void {
    this.listeners.forEach((fn) => fn());
  }
}

interface Waiter {
  resolve: (v: unknown) => void;
  reject: (e: unknown) => void;
}

/** The page's one queue: every control shares it, keyed by what it changes. */
export const actions = new Coalescer();

/** How long a shown value may wait for the daemon to report it before the daemon's value wins again. */
export const CONFIRM_MS = 1500;

function same<T>(a: T, b: T): boolean {
  if (typeof a === "number" && typeof b === "number") return Math.abs(a - b) < 1e-6;
  return Object.is(a, b);
}

/**
 * A value the user changes and the daemon owns. `shown` is the user's value from the moment it is set
 * until the daemon reports it (or CONFIRM_MS after the last request, whichever is first); `pending` is
 * true while a request is in flight. On a refusal the control goes back to the daemon's value and
 * `onError` says why.
 */
export function useLiveValue<T>(
  key: string,
  daemon: T,
  send: (v: T) => Promise<unknown>,
  onError?: (e: unknown) => void,
): { shown: T; pending: boolean; set: (v: T) => void } {
  const [local, setLocal] = useState<{ v: T } | null>(null);
  const [pending, setPending] = useState(false);
  const sendRef = useRef(send);
  const errRef = useRef(onError);
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  useEffect(() => {
    sendRef.current = send;
    errRef.current = onError;
  });
  useEffect(() => () => {
    if (timer.current) clearTimeout(timer.current);
  }, []);
  // The daemon caught up: follow it again.
  useEffect(() => {
    if (local && same(local.v, daemon) && !actions.busy(key)) setLocal(null);
  }, [daemon, local, key]);
  const set = useCallback(
    (v: T) => {
      setLocal({ v });
      setPending(true);
      if (timer.current) clearTimeout(timer.current);
      actions
        .run(key, () => sendRef.current(v))
        .then(
          () => {
            timer.current = setTimeout(() => setLocal(null), CONFIRM_MS);
          },
          (e: unknown) => {
            setLocal(null);
            errRef.current?.(e);
          },
        )
        .finally(() => setPending(actions.busy(key)));
    },
    [key],
  );
  return { shown: local ? local.v : daemon, pending, set };
}
