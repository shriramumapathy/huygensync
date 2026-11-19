// Inside the Windows app the page is not served by the daemon: the app shows it in WebView2 and carries the
// API's messages between the page and the service's named pipe. This is the page's end of that channel,
// shaped like a WebSocket so the client does not know the difference.
//   page -> app:  the JSON-RPC text, or {"huysync_bridge":"hello"} when a connection starts
//   app -> page:  the service's lines as they are, or {"huysync_bridge":"open"|"closed"}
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
