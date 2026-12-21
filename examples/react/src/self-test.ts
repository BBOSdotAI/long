// Test builds only: uses the page like a person would, then hands the results to the test-only
// command `long.test.report`, which prints them and closes the window (RT#10).
import { invoke, LongError } from '@long-apps/api';

async function waitFor<T>(read: () => T | null | undefined, what: string): Promise<T> {
  for (let i = 0; i < 100; i++) {
    const value = read();
    if (value) return value;
    await new Promise((done) => setTimeout(done, 50));
  }
  throw new Error(`timed out waiting for ${what}`);
}

async function typeAndGreet(name: string): Promise<string> {
  const input = await waitFor(() => document.querySelector<HTMLInputElement>('#name'), 'the input');
  const reply = document.querySelector('#reply')!;
  const before = reply.textContent;
  // React tracks the value through the native setter, so set it there and fire `input`.
  Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value')!.set!.call(input, name);
  input.dispatchEvent(new Event('input', { bubbles: true }));
  input.form!.requestSubmit();
  return waitFor(() => (reply.textContent !== before ? reply.textContent : null), 'the reply');
}

async function errorCode(call: Promise<unknown>): Promise<string> {
  return call.then(() => 'no error', (error: unknown) => (error instanceof LongError ? error.code : String(error)));
}

async function selfTest(): Promise<Record<string, unknown>> {
  const greeting = await typeAndGreet('Long'); // waits for React's first render
  return {
    origin: location.origin,
    title: document.querySelector('h1')?.textContent,
    greeting,
    emptyName: await typeAndGreet(' '),
    unknown: await errorCode(invoke('nope')),
  };
}

selfTest()
  .catch((error: unknown) => ({ error: String(error) }))
  .then((report) => invoke('long.test.report', report));
