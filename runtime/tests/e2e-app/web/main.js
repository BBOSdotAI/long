// Drives every IPC case against the Rattle runtime, then reports with `test.done`.
const long = window.__long;
const results = [];
const expect = (name, ok, detail) => results.push({ name, ok: !!ok, detail: String(detail ?? '') });

// The subframe posts what its own fetch to long://ipc/ got; a silent frame shows up as missing.
const fromFrame = new Promise((resolve) => {
  window.addEventListener('message', (event) => resolve(event.data));
  setTimeout(() => resolve({ status: 'missing' }), 5000);
});

async function raw(body) { // bypasses the bridge, to send what it never would
  const response = await fetch('long://ipc/', { method: 'POST', referrerPolicy: 'unsafe-url', body });
  let json = null;
  try { json = await response.json(); } catch (e) { /* not JSON */ }
  return { status: response.status, json };
}

async function failure(cmd, args) {
  try { await long.invoke(cmd, args); return { code: 'no error' }; } catch (e) { return e; }
}

async function run() {
  if ((await long.invoke('test.mode')) === 'crash') { await long.invoke('test.panic'); return; }

  expect('greet', (await long.invoke('greet', { name: 'Ada' })) === 'Hello, Ada!');
  expect('handler Err', (await failure('greet', {})).code === 'bad_args');
  expect('unknown command', (await failure('nope')).code === 'unknown_command');
  expect('permission denied', (await failure('secret')).code === 'permission_denied');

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

  expect('CSP blocks inline script', window.inlineRan !== true);
  let evalRan = false;
  try { eval('evalRan = true'); } catch (e) { /* refused by CSP */ }
  expect('CSP blocks eval', !evalRan);

  const frame = await fromFrame;
  expect('subframe not main frame', frame.status === 403 && frame.code === 'not_main_frame', JSON.stringify(frame));

  location.href = 'https://blocked.example/';
  await new Promise((resolve) => setTimeout(resolve, 300));
  expect('navigation blocked', location.href.startsWith('long://app/'), location.href);

  expect('still alive', (await long.invoke('greet', { name: 'again' })) === 'Hello, again!');
}

run()
  .catch((e) => expect('no exception', false, e && e.stack))
  .finally(() => long.invoke('test.done', results));
