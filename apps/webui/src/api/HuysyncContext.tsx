// The daemon, for React: one connection per page, the state as the daemon publishes it, the latest
// telemetry, and `act` for anything that changes something (errors become the page's message).
import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState, type ReactNode } from 'react';

import { BridgeSocket, webview } from './bridge';
import { ApiError, HuysyncClient, readToken, type ConnectionState, type SocketLike } from './client';
import type { MethodName, Methods } from './methods.gen';
import { appendHistory, applyStateEvent, type DaemonState, type Telemetry } from './store';

export interface Notice {
  text: string;
  tone: 'info' | 'error' | 'success';
  at: number;
}

export interface Huysync {
  connection: ConnectionState;
  state: DaemonState | null;
  telemetry: Telemetry | null;
  history: Map<string, number[]>;
  notice: Notice | null;
  /** A request whose reply the caller wants; a refusal throws. */
  call<M extends MethodName>(method: M, params: Methods[M]): Promise<unknown>;
  /** A change made from a control: a refusal is shown, not thrown. Returns the reply, or null. */
  act<M extends MethodName>(method: M, params: Methods[M], done?: string): Promise<unknown>;
  say(text: string, tone?: Notice['tone']): void;
  events: Record<string, unknown>[];
}

const Ctx = createContext<Huysync | null>(null);

export function useHuysync(): Huysync {
  const v = useContext(Ctx);
  if (!v) throw new Error('useHuysync outside HuysyncProvider');
  return v;
}

function storage(): Storage | null {
  try {
    return window.sessionStorage;
  } catch {
    return null;
  }
}

export function HuysyncProvider({ children }: { children: ReactNode }) {
  const [connection, setConnection] = useState<ConnectionState>('connecting');
  const [state, setState] = useState<DaemonState | null>(null);
  const [telemetry, setTelemetry] = useState<Telemetry | null>(null);
  const [syncHistory, setHistory] = useState(new Map<string, number[]>());
  const [notice, setNotice] = useState<Notice | null>(null);
  const [events, setEvents] = useState<Record<string, unknown>[]>([]);
  const clientRef = useRef<HuysyncClient | null>(null);
  const stateRef = useRef<DaemonState | null>(null);

  const say = useCallback((text: string, tone: Notice['tone'] = 'info') => setNotice({ text, tone, at: Date.now() }), []);

  const reload = useCallback(async () => {
    const c = clientRef.current;
    if (!c) return;
    const s = (await c.call('state.get', {})) as DaemonState;
    stateRef.current = s;
    setState(s);
  }, []);

  useEffect(() => {
    // Inside the Windows app the API arrives through WebView2, not a WebSocket, and needs no token.
    const wv = webview();
    const client = new HuysyncClient(
      (t) => `${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/api/ws?token=${t}`,
      {
        onState: (s) => {
          setConnection(s);
          if (s === 'open') {
            void client
              .call('telemetry.subscribe', { rate_hz: 12, spectrum: true })
              .then(() => reload())
              .catch((e: Error) => say(e.message, 'error'));
          }
        },
        onTelemetry: (f) => {
          const frame = f as Telemetry;
          setTelemetry(frame);
          setHistory((h) => appendHistory(h, frame));
        },
        onEvent: (e) => {
          setEvents((list) => [e, ...list].slice(0, 50));
          if (e.type === 'state') {
            const r = applyStateEvent(stateRef.current, e as unknown as { revision: number; patch: unknown });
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
      client.connect('bridge');
      return () => client.close();
    }
    const { token, fromHash } = readToken(location.hash, storage());
    if (fromHash) window.history.replaceState(null, '', location.pathname); // keep the token out of the address bar
    client.connect(token);
    const onHash = () => {
      const t = readToken(location.hash, storage());
      if (t.fromHash) {
        window.history.replaceState(null, '', location.pathname);
        client.connect(t.token);
      }
    };
    window.addEventListener('hashchange', onHash);
    return () => {
      window.removeEventListener('hashchange', onHash);
      client.close();
    };
  }, [reload, say]);

  const call = useCallback(<M extends MethodName>(method: M, params: Methods[M]) => {
    const c = clientRef.current;
    if (!c) return Promise.reject(new ApiError('disconnected', 'not connected'));
    return c.call(method, params);
  }, []);

  const act = useCallback(
    async <M extends MethodName>(method: M, params: Methods[M], done?: string) => {
      try {
        const r = await call(method, params);
        if (done) say(done, 'success');
        return r;
      } catch (e) {
        say(e instanceof Error ? e.message : String(e), 'error');
        return null;
      }
    },
    [call, say],
  );

  const value = useMemo(
    () => ({ connection, state, telemetry, history: syncHistory, notice, call, act, say, events }),
    [connection, state, telemetry, syncHistory, notice, call, act, say, events],
  );
  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}
