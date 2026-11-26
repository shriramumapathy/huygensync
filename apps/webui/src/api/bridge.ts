// Inside the Windows app the page is not served by the daemon: the app shows it in WebView2 and carries the
// API's messages between the page and the service's named pipe. This is the page's end of that channel,
// shaped like a WebSocket so the client does not know the difference.
//   page -> app:  the JSON-RPC text, or {"huysync_bridge":"hello"} when a connection starts
//   app -> page:  the service's lines as they are, or {"huysync_bridge":"open"|"closed"}
// And with the app itself (not the service), so the page feels like a Windows program:
//   page -> app:  {"huysync_bridge":"system?"}           app -> page: {"huysync_bridge":"system","accent","mica"}
//                 {"huysync_bridge":"pick_file","id","kind"}  ->  {"huysync_bridge":"reply","id","path"}
//                 {"huysync_bridge":"notify","title","body"}
import type { SocketLike } from './client';

export interface WebViewLike {
  postMessage(message: unknown): void;
  addEventListener(type: 'message', listener: (e: { data: unknown }) => void): void;
  removeEventListener(type: 'message', listener: (e: { data: unknown }) => void): void;
}

/** The WebView2 channel when the page runs inside the Windows app; null in a browser. */
export function webview(w: unknown = typeof window === 'undefined' ? undefined : window): WebViewLike | null {
  const wv = (w as { chrome?: { webview?: WebViewLike } } | undefined)?.chrome?.webview;
  return wv && typeof wv.postMessage === 'function' ? wv : null;
}

/** What the page tells the Windows app about the theme, so its title bar matches: light or dark, and the
 *  caption's colours (the wallpaper's ground and the text). */
export function themeMessage(scheme: 'dark' | 'light', caption: string, text: string): string {
  return JSON.stringify({ huysync_bridge: 'theme', scheme, caption, text });
}

/** What the Windows app says about its window: Windows' accent colour, and whether Mica is behind the page. */
export interface ShellSystem {
  accent: string;
  mica: boolean;
}

// One listener for the app's own messages, however many parts of the page ask.
const shell = {
  listening: new WeakSet<WebViewLike>(),
  system: null as ShellSystem | null,
  systemListeners: new Set<(s: ShellSystem) => void>(),
  pending: new Map<number, (path: string) => void>(),
  next: 1,
};

function listen(wv: WebViewLike): void {
  if (shell.listening.has(wv)) return;
  shell.listening.add(wv);
  wv.addEventListener('message', (e) => {
    const text = typeof e.data === 'string' ? e.data : JSON.stringify(e.data);
    if (!text.includes('"huysync_bridge"')) return;
    let m: { huysync_bridge?: unknown; accent?: unknown; mica?: unknown; id?: unknown; path?: unknown };
    try {
      m = JSON.parse(text) as typeof m;
    } catch {
      return;
    }
    if (m.huysync_bridge === 'system') {
      const accent = typeof m.accent === 'string' && /^#[0-9a-fA-F]{6}$/.test(m.accent) ? m.accent : '';
      shell.system = { accent, mica: m.mica === true };
      for (const f of shell.systemListeners) f(shell.system);
    } else if (m.huysync_bridge === 'reply' && typeof m.id === 'number') {
      const done = shell.pending.get(m.id);
      shell.pending.delete(m.id);
      done?.(typeof m.path === 'string' ? m.path : '');
    }
  });
}

/** Calls `f` with what the Windows app says about its window, now if known and whenever it changes (the
 *  accent changes in Windows' settings). Nothing happens in a browser. Returns the unsubscribe. */
export function onShellSystem(f: (s: ShellSystem) => void, wv: WebViewLike | null = webview()): () => void {
  if (!wv) return () => {};
  listen(wv);
  shell.systemListeners.add(f);
  if (shell.system) f(shell.system);
  else wv.postMessage(JSON.stringify({ huysync_bridge: 'system?' }));
  return () => shell.systemListeners.delete(f);
}

/** Windows' own file dialog, inside the Windows app: the path chosen, or null when cancelled. */
export function shellPickFile(kind: 'audio' | 'video', wv: WebViewLike | null = webview()): Promise<string | null> {
  if (!wv) return Promise.resolve(null);
  listen(wv);
  const id = shell.next++;
  return new Promise((resolve) => {
    shell.pending.set(id, (path) => resolve(path || null));
    wv.postMessage(JSON.stringify({ huysync_bridge: 'pick_file', id, kind }));
  });
}

/** A Windows notification (through the notification-area icon), inside the Windows app. */
export function shellNotify(title: string, body: string, wv: WebViewLike | null = webview()): void {
  wv?.postMessage(JSON.stringify({ huysync_bridge: 'notify', title, body }));
}

const CONNECTING = 0;
const OPEN = 1;
const CLOSED = 3;

export class BridgeSocket implements SocketLike {
  readyState = CONNECTING;
  onopen: ((ev: unknown) => void) | null = null;
  onclose: ((ev: unknown) => void) | null = null;
  onmessage: ((ev: { data: unknown }) => void) | null = null;
  private readonly listener = (e: { data: unknown }) => this.receive(e.data);

  constructor(private readonly wv: WebViewLike) {
    wv.addEventListener('message', this.listener);
    wv.postMessage(JSON.stringify({ huysync_bridge: 'hello' }));
  }

  send(data: string): void {
    if (this.readyState === OPEN) this.wv.postMessage(data);
  }

  close(): void {
    if (this.readyState === CLOSED) return;
    this.wv.removeEventListener('message', this.listener);
    this.readyState = CLOSED;
    this.onclose?.({});
  }

  private receive(data: unknown): void {
    if (this.readyState === CLOSED) return;
    const text = typeof data === 'string' ? data : JSON.stringify(data);
    if (text.includes('"huysync_bridge"')) {
      let state: unknown;
      try {
        state = (JSON.parse(text) as { huysync_bridge?: unknown }).huysync_bridge;
      } catch {
        return;
      }
      if (state === 'open' && this.readyState !== OPEN) {
        this.readyState = OPEN;
        this.onopen?.({});
      } else if (state === 'closed') {
        this.close();
      }
      return;
    }
    this.onmessage?.({ data: text });
  }
}
