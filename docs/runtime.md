# Long runtime (Rattle)

The runtime is the Rattle side of a Long app. It owns all framework policy: which commands exist and who may call them, what `long://app/` serves, which navigations load, and the lifecycle over [long-platform](abi/long-platform.md).

| Crate | Path | Notes |
|---|---|---|
| `lng_sys` | `platform/lng-sys` | `extern "C"` declarations of the ABI. The only crate with FFI. |
| `ipc_protocol` | `runtime/ipc-protocol` | JSON reader and escaping writer, IPC envelope. Pure: no FFI, no `unsafe`. |
| `permissions` | `runtime/permissions` | `Policy::evaluate(origin, command)`, deny by default. Pure. |
| `long` | `runtime/long` | `App` builder, event handler, IPC dispatch, asset server. The crate apps use. |

## An app

```rust
use long::{App, CommandError, Ctx, Json};

fn greet(_ctx: &mut Ctx, args: &Json) -> Result<Json, CommandError> {
    match args.get("name") {
        Some(Json::String(name)) => Ok(Json::String(format!("Hello, {name}!"))),
        _ => Err(CommandError::new("bad_args", "greet needs a string `name`")),
    }
}

fn main() -> u8 {
    bundle::apply(App::builder()).title("Greet").command("greet", greet).allow("greet").run()
}
```

- `command` registers a handler. `allow` lets pages call it. A registered command that is not allowed answers `permission_denied`.
- There are no macros: every command is registered by hand in `main`.
- Handlers registered with `command` are sync and run on the main thread. `Ctx::emit(event, payload)` sends `{"event","payload"}` to the calling page's `window.__long.listen` callbacks, and `Ctx::close_window()` closes the window. Both take effect after the reply.
- Handlers registered with `command_async` run on a bounded worker thread pool (`App::workers(n)`, default `4`, max `32`). Total in-flight async jobs are capped at `64` (below C's `max_pending = 256`) so bursts return `200` `{"ok":false,"error":{"code":"busy",...}}` without starving sync IPC or `long://app/` assets. `AsyncCtx::emit` delivers immediately via `lng_post_to_main` (and `emit_to`/`emit_all` deliver mid-flight only while the caller's webview generation still matches); `AsyncCtx::close_window` and queued window actions (`open_window`, `close_window_label`, `set_window_*`) execute after the reply only if `lng_scheme_respond` succeeds (`LNG_OK`, aborting on stale-reload `LNG_E_GONE`).
- **Native dialogs, menus & system tray (ABI v0.2):**
  - File/folder/save dialogs (`AsyncCtx::{pick_file, pick_files, pick_folder, save_file}` with `FileDialog`) stay strictly Rattle-only so raw host paths never cross into untrusted JS (`RT#9` / `RTv2#4`). `AsyncCtx::message_box` opens a non-blocking native alert/confirm dialog.
  - Opt-in `App::with_message_dialogs()` registers path-free `long.dialog.message` (`-> null`) and `long.dialog.confirm` (`-> bool`) async commands, which still obey deny-by-default `.allow(...)` rules and pair with `messageDialog` / `confirmDialog` in `@long-apps/api`.
  - `App::menu(Menu, on_click)` attaches a native window menubar above the WebView; `App::tray(TrayConfig, on_event)` exports a Linux D-Bus `StatusNotifierItem` + `com.canonical.dbusmenu` tray icon, auto-disabling `App::keep_alive_in_tray(true)` if no `StatusNotifierWatcher` owns the session bus. Menu and tray callbacks receive `MenuTrayCtx` (`quit_app`, `open_window`, `close_window_label`, `set_window_visible`, `emit_to`, `emit_all`).
- `run()` returns the exit status: 0, or 1 if long-platform failed or a handle outlived shutdown.

`bundle` is generated per build target by `runtime/gen-bundle.sh` (Rattle has no `include_bytes!` and no build scripts). Release and test assets are embedded in read-only memory via relative `.incbin` directives in `bundle_assets.S` (with `.section .note.GNU-stack,"",@progbits` and `-Wl,-z,noexecstack` so binaries keep a non-executable `GNU_STACK RW`, measured at `92.5 MB` peak RSS for a 16 MiB bundle), exposed through strong C symbols in `bundle_assets.c` (`lng_bundle_asset_{count,ptr,len}`, with weak empty fallbacks in `platform/common/bundle-stub.c` for non-bundled targets like `long-test`) and registered via `App::bundle_assets(NAMES)`. `long.config.json` stores build and packaging metadata only; origins, CSP, and command permissions always remain compiled in Rattle `main.rt`. `bundle::apply` sets what differs between targets:

| Target | Assets | Adds | long-platform |
|---|---|---|---|
| release | embedded | nothing | release: devtools always off |
| test (`--test`) | embedded | the command `long.test.report`, which prints `long-test-report: <args JSON>` and closes the window | debug |
| dev (`--dev URL`) | none: the page comes from the Vite server | `App::dev_server(URL)`: loads `http://localhost:PORT/`, allows exactly that origin and its navigations, devtools on | debug |

A release binary contains no dev origin and no test command (RT#10): they exist only in generated code, and nothing at run time (no env var, no flag) adds an origin. `tests/e2e` checks the release binary for these markers.

Apps with a frontend use the CLI ([README](../README.md)). Without one, in WSL:

```bash
runtime/build-app.sh examples/greet/src-rattle greet --web examples/greet/web
~/long-build/apps/greet/greet
```

`build-app.sh APP_DIR NAME [--web DIR] [--test] [--dev URL]` builds content-hashed long-platform (`~/long-build/platform-<hash>{-release}`), a per-target `bundle` crate (`$OUT_ROOT/<name>-<mode>`), the runtime crates and the app with `spike/build.sh`, using a 1 MiB foreign stack. Symlinks in the web directory are skipped.

## IPC

A request is `fetch("long://ipc/", POST)` with the envelope `{"id","cmd","args"}` ([transport](abi/long-platform.md#ipc-transport)). `long::ipc::handle` checks, in this order:

| Check | Refusal | Status |
|---|---|---|
| `Origin` is allowed (`long://app`, plus the dev server in a dev build); the body is not read before this | `origin_denied` | 403 |
| main-frame flag (advisory on Linux) | `not_main_frame` | 403 |
| envelope: JSON, depth <= 64, `id` 1-64 of `[A-Za-z0-9_-]`, `cmd` 1-128 of `[A-Za-z0-9_.:-]`, no other field | `bad_request` | 400 |
| command is registered | `unknown_command` | 200 |
| command is allowed | `permission_denied` | 200 |
| async pool has 64 jobs in flight | `busy` | 200 |
| handler returns `Err(CommandError)` | its `code` | 200 |

Every body is JSON: `{"id","ok":true,"data"}` or `{"id","ok":false,"error":{"code","message"}}`, with `id` null for 403 and 400. Bodies over the limit (1 MiB by default) get 413 from C and never reach Rattle. 403 and 400 refusals are logged to stderr.

The JSON writer escapes `<`, `>`, `&`, U+2028 and U+2029 as well as quotes, backslashes and control characters, so a reply is inert inside HTML or script. A `Json::Number` is written only if its text is a JSON number, and as `null` otherwise. The parser rejects invalid UTF-8, lone surrogates and duplicate keys.

## Pages and navigation

- `long://app/<path>` is served from the embedded table. The path is percent-decoded once, and each segment must be a plain name: no empty segment, no `.` or `..`, no `\` or NUL ([RT#13](../runtime/long/src/assets.rt)). A path ending in `/` serves its `index.html`. Methods other than GET get 405.
- Every `long://app` response carries this CSP (`long::assets::CSP`):
  `default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; font-src 'self'; connect-src long://ipc; object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'`.
  Inline scripts and `eval` do not run. Under this CSP an opaque-origin (sandboxed) frame runs no script at all.
- Navigations load only `long://app/...` URLs (and the dev server's, in a dev build), in any frame. Everything else, new windows included, is refused and logged.
- A reply to an allowed origin carries `Access-Control-Allow-Origin` with that origin, so a dev-server page can read it. C answers everything else with `long://app`.

## Lifecycle and shutdown

`APP_READY` initializes the system tray (if configured) and opens all windows configured via `App::window(WindowConfig::new(label)...)` (or a default `"main"` window at `long://app/`). Each window has a unique label (`[A-Za-z0-9_-]`, 1–64 chars) and a validated relative path (`RT#13` / no `@fs`). `LNG_EV_WEBVIEW_COMMITTED` tracks each window's committed navigation generation so `Ctx` / `AsyncCtx` can inspect `window_label()` and call `emit_to`, `emit_all`, `open_window`, `close_window_label`, `set_window_title`, `set_window_size`, and `set_window_visible` across windows. `WINDOW_CLOSE_REQUESTED` destroys the window. The runtime keeps handle ids only: it removes each one on `WINDOW_DESTROYED` / `WEBVIEW_DESTROYED`, and calls `lng_quit` when none is left (unless `keep_alive_in_tray(true)` is active on a session with a live `StatusNotifierWatcher`, in which case `MenuTrayCtx::quit_app()` drains all windows and quits). Then `run` calls `lng_shutdown`, wakes any dialog waiters, joins the worker pool, checks that no handle is left, and drops the app state ([RT#6](abi/long-platform.md#shutdown-rules)). `LNG_E_GONE` from a call is not an error: the window, page or request went away first.

## Panics

A panic in Rattle code, a command included, ends the process with SIGILL. Rattle has no unwinding, so no destructor runs and the page gets no reply. In a plain (non-Rust-dialect) crate `panic!` prints nothing and `std::panic::set_hook` is not called. Instead, long-platform catches SIGILL and SIGTRAP (Rattle's stack overflow) on an alternate stack and writes one line to stderr before the process dies as usual:

```
long: fatal: SIGILL, a panic in Rattle code, while handling IPC_MESSAGE
long: fatal: SIGILL, a panic in Rattle code, in an async command
```

Main-thread stack overflow uses an alternate signal stack (`sigaltstack`); async workers run on standard 8 MiB pthread stacks with the 1 MiB foreign stack reserve. Return `Err` for anything a caller can cause. The runtime itself panics only on a programming error at startup: registering one command name twice or setting `workers(0)`.

## Tests

`runtime/tests/run.sh` builds and runs, in WSL:

- `protocol-test`: accept and reject tables, escaping, the envelope, and 20,000 random or mutated inputs (the parser must not crash, and what it accepts must round-trip).
- `permissions-test`: an (origin, command) -> decision table, and the empty policy.
- `long-test`: asset paths and media types, and `ipc::handle` with origins that a page cannot produce.
- the greet example, built only.
- `e2e-app` under xvfb on the real long-platform: greet, each structured error, opt-in dialog permission and argument checks, malformed and oversized bodies, escaping, emit, non-blocking async commands, progress emits, `"busy"` backpressure without HTTP 503, multi-window spawn/`emit_to`/close, stale-reload `close_window` abort, mid-flight shutdown cancellation, menu/tray wiring with watcher-less `keep_alive_in_tray` fallback, CSP, a subframe, a blocked navigation, and a clean exit with no live handles. Additional runs invoke sync (`--crash`) and async (`--crash-async`) panicking commands and expect the fatal crash lines.
