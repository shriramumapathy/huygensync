// HuygenSync web UI. Plain ES module, no build step, no external assets. It only talks to the daemon's
// API over one WebSocket. Device names come from nearby devices and are untrusted: they are only ever
// placed with textContent, never as HTML.

const $ = (id) => document.getElementById(id);
const el = (tag, props = {}, ...children) => {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (k === 'class') e.className = v;
    else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
    else e[k] = v;
  }
  for (const c of children) e.append(c instanceof Node ? c : document.createTextNode(String(c)));
  return e;
};

// --- connection ---------------------------------------------------------------------------------------
// The token arrives in the address (#token=...) and is kept for this tab only. A new address opened in the
// same tab changes only the fragment, so the page is not reloaded: readToken() is called again for that.
function readToken() {
  const m = location.hash.match(/token=([0-9a-f]{64})/);
  if (m) {
    try { sessionStorage.setItem('huysync-token', m[1]); } catch { /* private window: keep it in memory */ }
    history.replaceState(null, '', location.pathname);  // keep the token out of the address bar
    return m[1];
  }
  try { return sessionStorage.getItem('huysync-token') || ''; } catch { return ''; }
}
let token = readToken();

let ws = null;
let nextId = 1;
const pending = new Map();
const history_ = new Map();  // device id -> [{t, e}]
const HISTORY_S = 30;

function message(text, isError = false) {
  const f = $('messages');
  f.replaceChildren(el('span', { class: isError ? 'error' : '' }, text));
}

function call(method, params = {}) {
  return new Promise((resolve, reject) => {
    if (!ws || ws.readyState !== WebSocket.OPEN) return reject(new Error('not connected'));
    const id = nextId++;
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ jsonrpc: '2.0', huysync: 1, id, method, params }));
  });
}

async function act(method, params) {
  try {
    const r = await call(method, params);
    await refresh();
    return r;
  } catch (e) {
    message(e.message, true);
    return null;
  }
}

let retry = null;
function connect() {
  clearTimeout(retry);
  if (!token) {
    $('status').textContent = 'no session token: open the address huysyncd printed at start-up';
    return;
  }
  const socket = new WebSocket(`ws://${location.host}/api/ws?token=${token}`);
  ws = socket;
  let opened = false;
  socket.onopen = async () => {
    opened = true;
    $('status').textContent = 'connected';
    message('');
    try {
      await call('telemetry.subscribe', { rate_hz: 10 });
      await loadStatic();
      await refresh();
    } catch (e) {
      message(e.message, true);
    }
  };
  socket.onclose = () => {
    if (ws !== socket) return;  // replaced by a newer connection (a new token)
    for (const p of pending.values()) p.reject(new Error('disconnected'));
    pending.clear();
    if (opened) {
      $('status').textContent = 'disconnected, retrying…';
    } else {
      // Closed before it opened: the daemon is not running, or it did not accept this token (each start
      // of the daemon makes a new one). The browser does not say which, so say both.
      $('status').textContent = 'not connected';
      message('Cannot connect. If huysyncd is running, this session token is no longer valid: ' +
        'open the address it printed at start-up.', true);
    }
    retry = setTimeout(connect, opened ? 2000 : 5000);
  };
  socket.onmessage = (ev) => {
    const m = JSON.parse(ev.data);
    if (m.id !== undefined && pending.has(m.id)) {
      const p = pending.get(m.id);
      pending.delete(m.id);
      if (m.error) p.reject(new Error(`${m.error.data?.kind ?? 'error'}: ${m.error.message}`));
      else p.resolve(m.result);
    } else if (m.method === 'telemetry') {
      onTelemetry(m.params);
    } else if (m.method === 'event') {
      onEvent(m.params);
    }
  };
}

// --- rendering -----------------------------------------------------------------------------------------
// The group's skew is the daemon's own figure; the basis says whether the latencies under it were measured.
function syncText(g) {
  if (!g || !g.sync || g.sync.verdict === 'idle') return '';
  const words = { in_sync: 'in sync', acceptable: 'acceptable', out_of_sync: 'OUT OF SYNC', settling: 'settling' };
  return ` · ${g.sync.skew_ms.toFixed(2)} ms apart (${words[g.sync.verdict] || g.sync.verdict}, latencies ` +
    `${g.sync.basis}) · ${g.kind}`;
}

function renderStatus(s) {
  $('status').textContent = `source: ${s.source || 'none'}${s.source_active ? '' : ' (idle)'} · group latency ` +
    `${s.group_latency_ms.toFixed(0)} ms · ${s.outputs} output(s)` + syncText(s.group);
  $('latency-mode').value = s.latency_mode;
  $('latency-ms').hidden = s.latency_mode !== 'custom';
}

function slider(label, min, max, step, value, onchange) {
  const input = el('input', { type: 'range', min, max, step, value });
  input.addEventListener('change', () => onchange(Number(input.value)));
  return el('label', {}, label, input);
}

function eqBands(gainLow, gainHigh) {
  const bands = [];
  if (gainLow !== 0) bands.push({ type: 'low_shelf', frequency_hz: 150, q: 0.7, gain_db: gainLow });
  if (gainHigh !== 0) bands.push({ type: 'high_shelf', frequency_hz: 6000, q: 0.7, gain_db: gainHigh });
  return bands;
}

function renderMembers(members) {
  const cards = members.map((m) => {
    const low = m.eq.find((b) => b.type === 'low_shelf')?.gain_db ?? 0;
    const high = m.eq.find((b) => b.type === 'high_shelf')?.gain_db ?? 0;
    // A matrix set elsewhere that is none of the presets is shown as "custom"; it cannot be chosen here.
    const routes = ['stereo', 'left', 'right', 'mono'].concat(m.route === 'custom' ? ['custom'] : []);
    const route = el('select', {}, ...routes.map((r) => el('option', { value: r, selected: r === m.route, disabled: r === 'custom' }, r)));
    route.addEventListener('change', () => act('output.set_route', { id: m.id, route: route.value }));
    const trim = el('input', { type: 'number', min: -500, max: 500, step: 0.5, value: m.trim_ms ?? 0 });
    trim.addEventListener('change', () => act('output.set_trim', { id: m.id, trim_ms: Number(trim.value) }));
    const mute = el('input', { type: 'checkbox', checked: m.muted });
    mute.addEventListener('change', () => act('output.mute', { id: m.id, muted: mute.checked }));
    return el('div', { class: 'card' },
      el('div', { class: 'title' }, el('span', {}, m.name), el('span', { class: `badge ${m.state}` }, m.state)),
      el('div', { class: 'metrics', id: `metrics-${m.id}` },
        `error ${m.sync_error_ms.toFixed(2)} ms · latency ${m.latency_ms.toFixed(1)} ms (${m.latency_source})`),
      slider('Gain', 0, 2, 0.01, m.gain, (v) => act('output.set_gain', { id: m.id, gain: v })),
      el('label', {}, 'Mute', mute),
      el('label', {}, 'Route', route),
      el('label', {}, 'Trim ms', trim),
      slider('Bass dB', -12, 12, 0.5, low, (v) => act('output.set_eq', { id: m.id, bands: eqBands(v, high) })),
      slider('Treble dB', -12, 12, 0.5, high, (v) => act('output.set_eq', { id: m.id, bands: eqBands(low, v) })),
      el('div', { class: 'row' },
        el('button', { onclick: () => startJob('calibration.verify', { id: m.id }) }, 'Verify'),
        el('button', { onclick: () => act('group.remove', { id: m.id }) }, 'Remove')));
  });
  $('members').replaceChildren(...cards);
}

function renderDevices(list) {
  const rows = list.outputs.map((d) => el('tr', {},
    el('td', {}, d.name), el('td', {}, d.kind), el('td', {}, d.backend),
    el('td', {}, d.in_group ? 'in group' : el('button', { onclick: () => act('group.add', { id: d.id }) }, 'Add'))));
  $('devices').tBodies[0].replaceChildren(...rows);
  const bt = list.bluetooth.map((d) => {
    const actions = el('td', {});
    if (!d.paired) actions.append(el('button', { onclick: () => act('device.pair', { address: d.address }) }, 'Pair'));
    else if (!d.connected) actions.append(el('button', { onclick: () => act('device.connect', { address: d.address }) }, 'Connect'));
    else actions.append(el('button', { onclick: () => act('device.disconnect', { address: d.address }) }, 'Disconnect'));
    const state = d.connected ? 'connected' : d.paired ? 'paired' : 'nearby';
    return el('tr', {}, el('td', {}, d.address), el('td', {}, d.name), el('td', {}, state), actions);
  });
  $('bluetooth').tBodies[0].replaceChildren(...bt);
}

function renderReport(r) {
  const rows = (r.devices ?? []).map((d) => el('tr', {},
    el('td', {}, d.id), el('td', {}, d.ok ? 'ok' : 'failed'),
    el('td', {}, d.ok ? d.measured_ms.toFixed(2) : '–'), el('td', {}, d.ok ? d.error_ms.toFixed(2) : '–'),
    el('td', {}, d.reason)));
  $('cal-report').tBodies[0].replaceChildren(...rows);
}

function renderOwnership(o) {
  const box = $('ownership');
  box.hidden = !o.available;
  if (!o.available) return;
  const owned = o.state === 'owned';
  $('ownership-state').textContent = owned
    ? `HuygenSync holds the outputs (${o.held.length}). Other programs play through the "HuygenSync" sink.`
    : 'The outputs are with the desktop.';
  $('takeover').hidden = owned && o.problems.length === 0;
  $('release').hidden = !owned;
  $('ownership-problems').replaceChildren(...o.problems.map((p) => el('li', {}, p)));
  box.className = o.problems.length ? 'banner warn' : 'banner';
}

async function refresh() {
  const [status, group, devices, profiles, ownership] = await Promise.all([
    call('engine.status'), call('group.list'), call('device.list'), call('group.list_profiles').catch(() => ({ profiles: [] })),
    call('ownership.get').catch(() => ({ available: false })),
  ]);
  renderOwnership(ownership);
  renderStatus(status);
  renderMembers(group.members);
  renderDevices(devices);
  $('profiles').replaceChildren(...profiles.profiles.map((p) =>
    el('li', {}, p, ' ', el('button', { onclick: () => act('group.load_profile', { name: p }) }, 'Load'))));
}

async function loadStatic() {
  const s = await call('source.list');
  $('source-kind').replaceChildren(...s.kinds.map((k) => el('option', { value: k.kind, title: k.description }, k.kind)));
}

// --- live data -----------------------------------------------------------------------------------------
function onTelemetry(t) {
  const now = t.t_ms / 1000;
  for (const d of t.devices) {
    if (!history_.has(d.id)) history_.set(d.id, []);
    const h = history_.get(d.id);
    h.push({ t: now, e: d.sync_error_ms });
    while (h.length && h[0].t < now - HISTORY_S) h.shift();
    const m = $(`metrics-${d.id}`);
    if (m) m.textContent = `error ${d.sync_error_ms.toFixed(2)} ms · latency ${d.latency_ms.toFixed(1)} ms (${d.latency_source})`;
  }
  drawGraph(now);
}

const COLORS = ['#58a6ff', '#3fb950', '#d29922', '#f778ba', '#a371f7', '#79c0ff', '#ffa657', '#56d364'];
function drawGraph(now) {
  const c = $('graph');
  const g = c.getContext('2d');
  const w = c.width;
  const h = c.height;
  g.clearRect(0, 0, w, h);
  const range = 5;  // +/- ms shown
  g.strokeStyle = '#2d333b';
  g.beginPath();
  g.moveTo(0, h / 2);
  g.lineTo(w, h / 2);
  g.stroke();
  g.fillStyle = '#8a93a3';
  g.fillText(`+${range} ms`, 4, 12);
  g.fillText(`-${range} ms`, 4, h - 4);
  let i = 0;
  for (const [id, pts] of history_) {
    g.strokeStyle = COLORS[i++ % COLORS.length];
    g.beginPath();
    pts.forEach((p, k) => {
      const x = w - ((now - p.t) / HISTORY_S) * w;
      const y = h / 2 - (Math.max(-range, Math.min(range, p.e)) / range) * (h / 2 - 2);
      if (k === 0) g.moveTo(x, y); else g.lineTo(x, y);
    });
    g.stroke();
    g.fillStyle = g.strokeStyle;
    g.fillText(id, w - 160, 14 * i);
  }
}

const jobs = new Map();
function onEvent(e) {
  if (e.type === 'job' && e.op) {
    // A Bluetooth operation: say how it ended instead of leaving the button looking as if nothing happened.
    if (e.state === 'failed') message(`${e.op} ${e.address}: ${e.message || 'failed'}`, true);
    else if (e.state === 'done') message(`${e.op} ${e.address}: done`);
    else message(`${e.op} ${e.address}…`);
    if (e.state === 'done' || e.state === 'failed') refresh();
  } else if (e.type === 'job' && jobs.has(e.job) && jobs.get(e.job).startsWith('ownership.')) {
    if (e.state === 'running') message(e.message || 'working…');
    if (['done', 'failed', 'cancelled'].includes(e.state)) {
      jobs.delete(e.job);
      message(e.state === 'done' ? '' : `${e.kind} ${e.state}: ${e.message}`, e.state !== 'done');
      refresh();
    }
  } else if (e.type === 'job' && jobs.has(e.job)) {
    const p = $('cal-progress');
    p.hidden = false;
    p.value = e.progress ?? 0;
    $('cal-state').textContent = e.state === 'running' ? (e.message || 'running') : e.state;
    if (e.state === 'done') renderReport(e.result);
    if (['done', 'failed', 'cancelled'].includes(e.state)) {
      jobs.delete(e.job);
      p.hidden = true;
      if (e.state !== 'done') message(`${e.kind} ${e.state}: ${e.message}`, true);
      refresh();
    }
  } else if (e.type === 'device_state' || e.type === 'group_changed' || e.type === 'calibration_applied' ||
    e.type === 'ownership_changed') {
    refresh();
  }
}

async function startJob(method, params = {}) {
  try {
    const r = await call(method, params);
    jobs.set(r.job, method);
    if (method.startsWith('calibration.')) $('cal-state').textContent = 'starting…';
  } catch (e) {
    message(e.message, true);
  }
}

// --- controls ------------------------------------------------------------------------------------------
$('calibrate').addEventListener('click', () => startJob('calibration.start'));
$('scan').addEventListener('click', () => act('device.scan', { on: true }));
$('volume').addEventListener('change', (e) => act('group.set_volume', { gain: Number(e.target.value) }));
$('quality').addEventListener('change', (e) => act('engine.set_resampler_quality', { quality: e.target.value }));
$('latency-mode').addEventListener('change', (e) => {
  $('latency-ms').hidden = e.target.value !== 'custom';
  if (e.target.value !== 'custom') act('engine.set_latency_mode', { mode: e.target.value });
});
$('latency-ms').addEventListener('change', (e) => act('engine.set_latency_mode', { mode: 'custom', ms: Number(e.target.value) }));
$('profile-save').addEventListener('click', () => {
  const name = $('profile-name').value.trim();
  if (name) act('group.save_profile', { name });
});
$('source-select').addEventListener('click', () => {
  const kind = $('source-kind').value;
  const arg = $('source-arg').value.trim();
  const params = {};
  if (kind === 'file') params.path = arg;
  else if (kind === 'tone' && arg) params.frequency = Number(arg);
  act('source.select', { kind, params });
});

$('takeover').addEventListener('click', () => startJob('ownership.takeover'));
$('release').addEventListener('click', () => startJob('ownership.release'));

window.addEventListener('hashchange', () => {
  const next = readToken();
  if (!next || next === token) return;
  token = next;
  const old = ws;
  ws = null;
  if (old) old.close();
  connect();
});

connect();
