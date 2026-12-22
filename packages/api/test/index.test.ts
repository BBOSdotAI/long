// Unit tests of @long-apps/api against a test bridge (pure TS logic; the real bridge is covered by e2e).
import assert from 'node:assert/strict';
import { beforeEach, test } from 'node:test';
import { confirmDialog, invoke, listen, LongError, messageDialog } from '../src/index.ts';

type Invoke = (cmd: string, args: unknown) => Promise<unknown>;
const globals = globalThis as Record<string, unknown>;
const page = new EventTarget();
globals.addEventListener = page.addEventListener.bind(page);

let listeners: ((message: string) => void)[] = [];
function useBridge(invokeImpl: Invoke): void {
  globals.__long = {
    invoke: invokeImpl,
    listen(callback: (message: string) => void) {
      listeners.push(callback);
      return () => { listeners = listeners.filter((known) => known !== callback); };
    },
  };
}
const send = (message: string) => { for (const callback of [...listeners]) callback(message); };
const codeOf = async (promise: Promise<unknown>) => {
  const error = await promise.then(() => null, (e: unknown) => e);
  assert.ok(error instanceof LongError, `expected a LongError, got ${String(error)}`);
  return error.code;
};

beforeEach(() => {
  delete globals.__long;
  listeners = [];
});

test('resolves with the command result', async () => {
  useBridge(async (cmd, args) => ({ cmd, args }));
  assert.deepEqual(await invoke('greet', { name: 'Ada' }), { cmd: 'greet', args: { name: 'Ada' } });
});

test('maps errors to LongError codes', async () => {
  useBridge(async (cmd) => {
    if (cmd === 'denied') throw Object.assign(new Error('not allowed'), { code: 'permission_denied' });
    throw new Error('long ipc: HTTP 413');
  });
  assert.equal(await codeOf(invoke('denied')), 'permission_denied');
  assert.equal(await codeOf(invoke('big')), 'transport');
});

test('rejects without a bridge', async () => {
  assert.equal(await codeOf(invoke('greet')), 'no_bridge');
  assert.throws(() => listen('tick', () => {}), LongError);
});

test('times out, and ignores a late reply', async () => {
  let answer: (value: unknown) => void = () => {};
  useBridge(() => new Promise((resolve) => { answer = resolve; }));
  assert.equal(await codeOf(invoke('slow', null, { timeoutMs: 10 })), 'timeout');
  answer('late');
});

test('rejects pending calls when the page unloads', async () => {
  useBridge(() => new Promise(() => {}));
  const call = invoke('forever');
  page.dispatchEvent(new Event('pagehide'));
  assert.equal(await codeOf(call), 'page_unloaded');
});

test('listen filters by event name, skips bad messages, and stops', () => {
  useBridge(async () => null);
  const got: unknown[] = [];
  const stop = listen('tick', (payload) => got.push(payload));
  send('{"event":"tick","payload":{"n":1}}');
  send('{"event":"other","payload":2}');
  send('not json');
  send('null');
  stop();
  send('{"event":"tick","payload":3}');
  assert.deepEqual(got, [{ n: 1 }]);
});

test('messageDialog and confirmDialog invoke path-free native dialog commands', async () => {
  const calls: Array<{ cmd: string; args: unknown }> = [];
  useBridge(async (cmd, args) => {
    calls.push({ cmd, args });
    return cmd === 'long.dialog.confirm' ? true : null;
  });
  assert.equal(await messageDialog('Saved', { title: 'Info', kind: 'info' }), null);
  assert.equal(await confirmDialog('Continue?', { title: 'Confirm', buttons: 'yes_no' }), true);
  assert.deepEqual(calls, [
    { cmd: 'long.dialog.message', args: { message: 'Saved', title: 'Info', kind: 'info' } },
    { cmd: 'long.dialog.confirm', args: { message: 'Continue?', title: 'Confirm', buttons: 'yes_no' } },
  ]);
});
