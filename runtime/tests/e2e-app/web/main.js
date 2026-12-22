// Drives sync & async IPC cases against the Rattle runtime, then reports with `test.done`.
const long = window.__long;
const results = [];
const expect = (name, ok, detail) => results.push({ name, ok: !!ok, detail: String(detail ?? '') });

const fromFrame = new Promise((resolve) => {
  window.addEventListener('message', (event) => resolve(event.data));
  setTimeout(() => resolve({ status: 'missing' }), 5000);
});

async function raw(body) {
  const response = await fetch('long://ipc/', { method: 'POST', referrerPolicy: 'unsafe-url', body });
  let json = null;
  try { json = await response.json(); } catch (e) { /* not JSON */ }
  return { status: response.status, json };
}

async function failure(cmd, args) {
  try { await long.invoke(cmd, args); return { code: 'no error' }; } catch (e) { return e; }
}

async function runReloadPhase() {
  const prior = JSON.parse(sessionStorage.getItem('e2e_results') || '[]');
  for (const item of prior) results.push(item);
  await new Promise((r) => setTimeout(r, 350));
  const reply = await long.invoke('greet', { name: 'reloaded' });
  expect('stale async close_window aborted on reload', reply === 'Hello, reloaded!', reply);
  // Queue slow async jobs right before closing to exercise shutdown cancellation + worker join.
  for (let i = 0; i < 6; i++) long.invoke('slow.echo', { ms: 200, text: `q${i}` }).catch(() => {});
  await long.invoke('test.done', results);
}

async function run() {
  if (location.search === '?reloaded') { await runReloadPhase(); return; }
  const m = await long.invoke('test.mode');
  if (m === 'crash') { await long.invoke('test.panic'); return; }
  if (m === 'crash-async') { await long.invoke('test.panic.async'); return; }

  expect('greet', (await long.invoke('greet', { name: 'Ada' })) === 'Hello, Ada!');
  expect('handler Err', (await failure('greet', {})).code === 'bad_args');
  expect('unknown command', (await failure('nope')).code === 'unknown_command');
  expect('permission denied', (await failure('secret')).code === 'permission_denied');
  expect('dialog message denied by default', (await failure('long.dialog.message', { message: 'hi' })).code === 'permission_denied');
  expect('dialog confirm bad_args rejected', (await failure('long.dialog.confirm', { message: 'x'.repeat(5000) })).code === 'bad_args');

  let r = await raw('{not json');
  expect('malformed JSON', r.status === 400 && r.json && r.json.ok === false && r.json.id === null
    && r.json.error.code === 'bad_request', JSON.stringify(r));
  r = await raw(JSON.stringify({ id: 'x1', cmd: 'greet', args: {}, origin: 'long://app' }));
  expect('unknown envelope field', r.status === 400 && r.json.error.code === 'bad_request', JSON.stringify(r));
  r = await raw('"' + 'x'.repeat(2 * 1024 * 1024) + '"');
  expect('oversized payload', r.status === 413, r.status);

  const tricky = '</script><!--\u2028\u2029"\\\u0000\u{1f600}';
  expect('escaping round trip', (await long.invoke('echo', { text: tricky })).text === tricky);

  const tick = new Promise((resolve) => long.listen(resolve));
  await long.invoke('emit');
  const message = JSON.parse(await tick);
  expect('emit', message.event === 'tick' && message.payload.n === 1, JSON.stringify(message));

  // Async non-blocking + mid-flight progress emit.
  const steps = [];
  let slowFinished = false;
  const stopProgress = long.listen((rawMsg) => {
    const parsed = JSON.parse(rawMsg);
    if (parsed.event === 'progress') steps.push(parsed.payload.step);
  });
  const slowPromise = long.invoke('slow.echo', { ms: 210, progress: true, text: 'done' }).then((val) => {
    slowFinished = true;
    return val;
  });
  let syncBeforeSlow = 0;
  for (let i = 0; i < 10; i++) {
    if ((await long.invoke('greet', { name: `n${i}` })) === `Hello, n${i}!` && !slowFinished) syncBeforeSlow++;
  }
  const slowReply = await slowPromise;
  stopProgress();
  expect('async non-blocking sync IPC', syncBeforeSlow === 10 && slowReply === 'done', `${syncBeforeSlow}/${slowReply}`);
  expect('async progress emit ordered', steps.join(',') === '1,2,3', steps.join(','));

  // RTv2#8 saturation: > 64 slow jobs get busy while sync IPC + assets keep succeeding (no 503).
  const burst = [];
  for (let i = 0; i < 72; i++) burst.push(long.invoke('slow.echo', { ms: 120, text: `b${i}` }).then(() => 'ok', (e) => e.code || 'err'));
  await new Promise((resolve) => setTimeout(resolve, 25));
  const syncDuringBurst = await long.invoke('greet', { name: 'burst' });
  const assetOk = await new Promise((resolve) => {
    const link = document.createElement('link');
    link.rel = 'stylesheet';
    link.href = 'long://app/index.html?burst=1';
    link.onload = () => resolve(true);
    link.onerror = () => resolve(false);
    document.head.appendChild(link);
  });
  const outcomes = await Promise.all(burst);
  const busyCount = outcomes.filter((o) => o === 'busy').length;
  const transportErrs = outcomes.filter((o) => o !== 'ok' && o !== 'busy').length;
  expect('async saturation busy without 503',
    busyCount >= 1 && transportErrs === 0 && syncDuringBurst === 'Hello, burst!' && assetOk,
    `busy=${busyCount},err=${transportErrs},sync=${syncDuringBurst},asset=${assetOk}`);

  expect('CSP blocks inline script', window.inlineRan !== true);
  let evalRan = false;
  try { eval('evalRan = true'); } catch (e) { /* refused by CSP */ }
  expect('CSP blocks eval', !evalRan);

  const frame = await fromFrame;
  expect('subframe not main frame', frame.status === 403 && frame.code === 'not_main_frame', JSON.stringify(frame));

  location.href = 'https://blocked.example/';
  await new Promise((resolve) => setTimeout(resolve, 300));
  expect('navigation blocked', location.href.startsWith('long://app/'), location.href);

  // Multi-window: open listener-only secondary, emit_to before secondary invokes, pong back & close secondary.
  let pongPayload = null;
  const stopPong = long.listen((rawMsg) => {
    const parsed = JSON.parse(rawMsg);
    if (parsed.event === 'pong') pongPayload = parsed.payload;
  });
  const openedFrom = await long.invoke('win.open');
  for (let i = 0; i < 40 && !pongPayload; i++) {
    await new Promise((resolve) => setTimeout(resolve, 50));
    await long.invoke('win.ping', { token: 'mw42' });
  }
  stopPong();
  const mainAlive = await long.invoke('greet', { name: 'main' });
  expect('multi-window emit_to & close secondary',
    openedFrom === 'main' && pongPayload && pongPayload.label === 'secondary' && pongPayload.token === 'mw42' && mainAlive === 'Hello, main!',
    JSON.stringify({ openedFrom, pongPayload, mainAlive }));

  // RTv2#3: launch slow.close, reload mid-flight, verify reloaded page stays open.
  sessionStorage.setItem('e2e_results', JSON.stringify(results));
  long.invoke('slow.close', { ms: 250 }).catch(() => {});
  await new Promise((resolve) => setTimeout(resolve, 30));
  location.href = 'long://app/index.html?reloaded';
}

run().catch((e) => {
  expect('no exception', false, (e && (e.stack || e.message)) || JSON.stringify(e));
  long.invoke('test.done', results);
});
