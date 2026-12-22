// Frontend API of a Long app: call Rattle commands and listen to the events they emit. It wraps
// the bridge that long-platform injects into the top frame (`window.__long`).

interface Bridge {
  invoke(cmd: string, args: unknown): Promise<unknown>;
  listen(callback: (message: string) => void): () => void;
}

/** A failed `invoke`. `code` is the command's own error code, a framework code
 * (`unknown_command`, `permission_denied`, `busy`, ...), or one of `no_bridge`, `transport`,
 * `timeout`, `page_unloaded`. */
export class LongError extends Error {
  readonly code: string;

  constructor(code: string, message: string) {
    super(message);
    this.name = 'LongError';
    this.code = code;
  }
}

export interface InvokeOptions {
  /** Reject with `timeout` after this many milliseconds. Default 30 000; 0 disables the timer. */
  timeoutMs?: number;
}

export interface MessageDialogOptions {
  title?: string;
  kind?: 'info' | 'warning' | 'error';
  timeoutMs?: number;
}

export interface ConfirmDialogOptions {
  title?: string;
  buttons?: 'ok_cancel' | 'yes_no';
  timeoutMs?: number;
}

const pending = new Set<(error: LongError) => void>();
let unloadHooked = false;

function bridge(): Bridge {
  const found = (globalThis as { __long?: Bridge }).__long;
  if (!found) throw new LongError('no_bridge', 'not running inside a Long app');
  return found;
}

function toLongError(error: unknown): LongError {
  if (error instanceof LongError) return error;
  const { code, message } = (error ?? {}) as { code?: unknown; message?: unknown };
  return new LongError(typeof code === 'string' ? code : 'transport', typeof message === 'string' ? message : String(error));
}

// A reply that arrives after the page is gone is lost, so callers learn it now (RT#5).
function hookUnload(): void {
  if (unloadHooked) return;
  unloadHooked = true;
  globalThis.addEventListener?.('pagehide', () => {
    for (const fail of [...pending]) fail(new LongError('page_unloaded', 'the page is unloading'));
  });
}

/** Calls the Rattle command `cmd` with JSON-serializable `args` and resolves with its result. */
export function invoke<T = unknown>(cmd: string, args?: unknown, options: InvokeOptions = {}): Promise<T> {
  return new Promise<T>((resolve, reject) => {
    let reply: Promise<unknown>;
    try {
      reply = bridge().invoke(cmd, args);
    } catch (error) {
      reject(toLongError(error));
      return;
    }
    hookUnload();
    const ms = options.timeoutMs ?? 30_000;
    const timer = ms > 0 ? setTimeout(() => fail(new LongError('timeout', `${cmd} got no reply`)), ms) : undefined;
    const settle = () => {
      if (timer !== undefined) clearTimeout(timer);
      pending.delete(fail);
    };
    const fail = (error: LongError) => {
      settle();
      reject(error);
    };
    pending.add(fail);
    reply.then(
      (data) => {
        settle();
        resolve(data as T);
      },
      (error: unknown) => fail(toLongError(error)),
    );
  });
}

/** Calls `callback` with the payload of each `event` that a command emits to this page.
 * Returns a function that stops listening. */
export function listen<T = unknown>(event: string, callback: (payload: T) => void): () => void {
  return bridge().listen((raw) => {
    let message: { event?: unknown; payload?: unknown } | null;
    try {
      message = JSON.parse(raw);
    } catch {
      return;
    }
    if (message?.event === event) callback(message.payload as T);
  });
}

/** Shows a native message dialog (opt-in via `with_message_dialogs().allow("long.dialog.message")`). */
export function messageDialog(message: string, options: MessageDialogOptions = {}): Promise<null> {
  const { timeoutMs = 0, ...rest } = options;
  return invoke<null>('long.dialog.message', { message, ...rest }, { timeoutMs });
}

/** Shows a native confirm dialog returning a boolean (opt-in via `allow("long.dialog.confirm")`). */
export function confirmDialog(message: string, options: ConfirmDialogOptions = {}): Promise<boolean> {
  const { timeoutMs = 0, ...rest } = options;
  return invoke<boolean>('long.dialog.confirm', { message, ...rest }, { timeoutMs });
}
