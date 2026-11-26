import { describe, expect, it } from 'vitest';

import {
  BridgeSocket,
  onShellSystem,
  shellNotify,
  shellPickFile,
  themeMessage,
  webview,
  type ShellSystem,
  type WebViewLike,
} from './bridge';
import { HuysyncClient } from './client';

class FakeWebView implements WebViewLike {
  posted: string[] = [];
  listeners: ((e: { data: unknown }) => void)[] = [];
  postMessage(m: unknown) {
    this.posted.push(String(m));
  }
  addEventListener(_t: 'message', l: (e: { data: unknown }) => void) {
    this.listeners.push(l);
  }
  removeEventListener(_t: 'message', l: (e: { data: unknown }) => void) {
    this.listeners = this.listeners.filter((x) => x !== l);
  }
  fromApp(data: unknown) {
    for (const l of [...this.listeners]) l({ data });
  }
}

describe('the Windows app bridge looks like a WebSocket to the client', () => {
  it('is found only inside WebView2', () => {
    expect(webview({})).toBeNull();
    expect(webview(undefined)).toBeNull();
    const wv = new FakeWebView();
    expect(webview({ chrome: { webview: wv } })).toBe(wv);
  });

  it('says hello, opens when the app says so, and carries requests and replies', async () => {
    const wv = new FakeWebView();
    const states: string[] = [];
    const events: unknown[] = [];
    const client = new HuysyncClient(
      () => 'unused',
      { onState: (s) => states.push(s), onTelemetry: () => {}, onEvent: (e) => events.push(e) },
      () => new BridgeSocket(wv),
    );
    client.connect('bridge');
    expect(JSON.parse(wv.posted[0]!)).toEqual({ huysync_bridge: 'hello' });
    await expect(client.call('state.get', {})).rejects.toThrow('not connected');
    wv.fromApp('{"huysync_bridge":"open"}');
    expect(states).toEqual(['connecting', 'open']);
    const reply = client.call('engine.status', {});
    const req = JSON.parse(wv.posted[1]!);
    expect(req.method).toBe('engine.status');
    wv.fromApp(JSON.stringify({ jsonrpc: '2.0', id: req.id, result: { running: true } }));
    wv.fromApp({ jsonrpc: '2.0', method: 'event', params: { type: 'scene' } }); // an object, not text
    await expect(reply).resolves.toEqual({ running: true });
    expect(events).toEqual([{ type: 'scene' }]);
    wv.fromApp('{"huysync_bridge":"closed"}');
    expect(states.at(-1)).toBe('closed');
    expect(wv.listeners).toHaveLength(0);
    client.close();
  });
});

describe('themeMessage', () => {
  it('names the scheme and the caption colours for the Windows title bar', () => {
    expect(JSON.parse(themeMessage('dark', '#07080D', '#F2F3F8'))).toEqual({
      huysync_bridge: 'theme',
      scheme: 'dark',
      caption: '#07080D',
      text: '#F2F3F8',
    });
  });
});

describe('the Windows app gives the page what a Windows program has', () => {
  it('asks for the window\'s accent and Mica, and hears when they change', () => {
    const wv = new FakeWebView();
    const seen: ShellSystem[] = [];
    const stop = onShellSystem((x) => seen.push(x), wv);
    expect(wv.posted).toContain(JSON.stringify({ huysync_bridge: 'system?' }));
    wv.fromApp(JSON.stringify({ huysync_bridge: 'system', accent: '#0078D4', mica: true }));
    expect(seen).toEqual([{ accent: '#0078D4', mica: true }]);
    wv.fromApp(JSON.stringify({ huysync_bridge: 'system', accent: 'blue"; drop', mica: 'yes' }));
    expect(seen[1]).toEqual({ accent: '', mica: false });  // not a colour, not true: neither is taken
    stop();
    wv.fromApp(JSON.stringify({ huysync_bridge: 'system', accent: '#112233', mica: true }));
    expect(seen).toHaveLength(2);
  });

  it('opens Windows\' file dialog and answers each request with its own reply', async () => {
    const wv = new FakeWebView();
    const a = shellPickFile('audio', wv);
    const v = shellPickFile('video', wv);
    const asked = wv.posted.map((m) => JSON.parse(m) as { huysync_bridge: string; id: number; kind: string });
    const [pa, pv] = asked.filter((m) => m.huysync_bridge === 'pick_file');
    expect(pa!.kind).toBe('audio');
    expect(pv!.kind).toBe('video');
    wv.fromApp(JSON.stringify({ huysync_bridge: 'reply', id: pv!.id, path: 'C:\\Films\\a.mkv' }));
    wv.fromApp(JSON.stringify({ huysync_bridge: 'reply', id: pa!.id, path: '' }));  // cancelled
    await expect(v).resolves.toBe('C:\\Films\\a.mkv');
    await expect(a).resolves.toBeNull();
  });

  it('sends notifications, and does nothing in a browser', async () => {
    const wv = new FakeWebView();
    shellNotify('HuygenSync', 'Buds lost', wv);
    expect(JSON.parse(wv.posted[0]!)).toEqual({ huysync_bridge: 'notify', title: 'HuygenSync', body: 'Buds lost' });
    shellNotify('x', 'y', null);
    await expect(shellPickFile('audio', null)).resolves.toBeNull();
  });
});
