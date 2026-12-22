# long-platform ABI v0.2

This is the C ABI between the Long runtime, written in Rattle, and `long-platform`, the thin C layer over GTK3 + WebKitGTK 4.1 (and later Win32/WebView2 and Cocoa/WKWebView).

| | |
|---|---|
| Header | [`platform/include/lng_platform.h`](../../platform/include/lng_platform.h) |
| Rattle declaration | [`platform/lng-sys/src/lib.rt`](../../platform/lng-sys/src/lib.rt) |
| Layout test | [`platform/tests/abi-layout/run.sh`](../../platform/tests/abi-layout/run.sh) |
| Ownership rules | [ownership.md](ownership.md) |
| Trust boundary | [../security/trust-boundary.md](../security/trust-boundary.md) |

Status: **v0.2 (2026-12-22).** A minor version adds functions or event kinds. A major version changes or removes them. All v0.1 structs and functions remain binary-identical.

## Constraints from Rattle FFI

- The ABI uses only numbers, raw pointers, `extern "C" fn`, and `repr(C)` structs with no `align`. There are no unions and no C enums: kinds are `uint32_t`, and Rattle checks a `kind` against the known values before using it.
- A Rattle `&[u8]` parameter is passed as C's `(const uint8_t *ptr, size_t len)`. A pointer + length pair inside a struct is a pair of raw fields that is never NULL; empty text is a valid pointer with length 0.
- A panic in Rattle ends the process. C must never `longjmp` or unwind through a Rattle frame.
- Text is UTF-8 and never assumed to end in NUL. C rejects malformed UTF-8 with `LNG_E_INVALID`.

## Lifecycle

States: `NEW` -> (`lng_init`) `READY` -> (`lng_run`) `RUNNING` -> (`lng_run` returns) `READY` -> (`lng_shutdown`) `STOPPED`.

**Main thread** is the thread that called `lng_init`. A call marked "main" that is made from any other thread returns `LNG_E_THREAD` and changes nothing.

## Functions

Every function that returns `int32_t` returns `LNG_OK` or an `LNG_E_*` code, and returns `LNG_E_STOPPED` once the state is `STOPPED`. Stateless accessors (`lng_abi_version`, `lng_last_error`, `lng_bundle_asset_*`) may be called in any state.

| Function | Thread | Ownership and notes |
|---|---|---|
| `lng_abi_version()` | any | `(major << 16) \| minor`. Rattle refuses to start on a different major. |
| `lng_last_error(buf, len)` | any | Copies the calling thread's last error message, truncated to `len`, and returns its full length. The message is thread-local. |
| `lng_init()` | becomes main | Called once, in `NEW`, otherwise `LNG_E_STATE`. Registers the `long` scheme and the bridge. |
| `lng_set_event_handler(fn, user)` | main | Only in `READY`. C borrows `user` until `lng_shutdown` returns. `fn` must not be NULL. |
| `lng_set_limits(max_ipc_body, max_pending)` | main | Only in `READY`. A body over the limit gets a 413 from C and is never delivered. Past `max_pending` unanswered requests, C answers 503. Defaults: 1 MiB, 256. |
| `lng_run()` | main | Blocks. Delivers `APP_READY` first, then returns after `lng_quit`. A nested call gets `LNG_E_STATE`. |
| `lng_quit()` | main | Makes `lng_run` return at the next loop turn. Does not destroy windows. |
| `lng_post_to_main(task, user)` | **any** | On `LNG_OK`, C owns `user` until it calls `task(user, cancelled)` exactly once. On any error, C does not take `user`. The task runs from the loop top, never inline (see rule D3). |
| `lng_shutdown()` | main | Only in `READY`, after `lng_run` returns. Follows rules S1-S6. |
| `lng_window_create(opts, *out)` | main | C copies `opts->title`. Writes a new handle to `*out`. |
| `lng_window_set_title(w, ptr, len)` | main | C copies the text. Returns `LNG_E_GONE` if the window is dead. |
| `lng_window_set_size(w, width, height)` | main | Logical pixels. |
| `lng_window_set_visible(w, visible)` | main | `visible` is 0 or 1. Any other value is `LNG_E_INVALID`. |
| `lng_window_destroy(w)` | main | Destroys the window and its webview. `WINDOW_DESTROYED` / `WEBVIEW_DESTROYED` arrive later, queued. A second call returns `LNG_E_GONE` with no effect. |
| `lng_webview_create(w, opts, *out)` | main | At most one per window in v0, otherwise `LNG_E_STATE`. C copies `opts->url`. The webview dies with its window. |
| `lng_webview_navigate(wv, ptr, len)` | main | C copies the URL. The policy check still runs: Rattle gets a `NAVIGATION_REQUEST`. |
| `lng_webview_post_message(wv, generation, ptr, len)` | main | C copies the bytes and passes them as a string argument to the bridge's fixed receive function, never by building script text. If `generation` is 0 or does not match the current committed generation, C returns `LNG_E_GONE` and drops the message. |
| `lng_navigation_decide(decision, allow)` | main | Answers one `NAVIGATION_REQUEST`, once. Returns `LNG_E_GONE` for an unknown, answered or cancelled id. |
| `lng_scheme_respond(req, status, mime, headers, count, body, len)` | main | Answers one `SCHEME_REQUEST` or `IPC_MESSAGE`, once. C copies everything. Headers (CSP included) come from Rattle. On IPC responses C adds `Access-Control-Allow-Origin: long://app` unless Rattle set that header (clarified 2026-12-21: dev builds answer a dev-server origin). Returns `LNG_E_GONE` for an unknown, answered or cancelled id. |
| `lng_window_set_menu(w, items, count)` | main | v0.2. Replaces or clears (`count == 0`) the window menu bar above the WebView. Validates acyclic `parent_id` references and accelerators. |
| `lng_dialog_file(parent, opts, *out_id)` | main | v0.2. Opens a non-blocking native file/folder/save chooser (`parent` may be 0). Result arrives as `DIALOG_RESULT` (`id = *out_id`). Never runs a nested loop. |
| `lng_dialog_message(parent, opts, *out_id)` | main | v0.2. Opens a non-blocking native info/warning/error/confirm dialog (`parent` may be 0). Result arrives as `DIALOG_RESULT`. |
| `lng_tray_set(opts, menu, count)` | main | v0.2. Registers a Linux D-Bus `StatusNotifierItem` + `com.canonical.dbusmenu` tray icon. Returns `LNG_E_PLATFORM` if no `StatusNotifierWatcher` owns the bus name. |
| `lng_tray_clear()` | main | v0.2. Unregisters the tray objects and releases the dedicated SNI bus name. |
| `lng_bundle_asset_count()` | any | v0.2. Number of `.incbin` embedded assets (`0` via weak fallback in `platform/common/bundle-stub.c` when unbundled). |
| `lng_bundle_asset_ptr(index)` | any | v0.2. Non-NULL pointer to read-only bytes for asset `index` (empty sentinel if out of range or 0-length). |
| `lng_bundle_asset_len(index)` | any | v0.2. Byte length of asset `index` (`0` if out of range). |

## Events

`LngEvent` is 112 bytes. The header file is normative for field meanings. A field that a kind does not use is zero, and its text pairs are empty.

| Kind | handle | id | Other fields | Rattle must |
|---|---|---|---|---|
| `APP_READY` | 0 | 0 | | create the first window |
| `WINDOW_CLOSE_REQUESTED` | window | 0 | | call `lng_window_destroy`, or ignore the event to keep the window. C never closes a window on its own. |
| `WINDOW_RESIZED` | window | 0 | `width`, `height` | |
| `WINDOW_DESTROYED` | window | 0 | | drop its state; the handle is dead |
| `WEBVIEW_DESTROYED` | webview | 0 | | drop its state; its pending requests are already cancelled |
| `IPC_MESSAGE` | webview | request | `origin`, `uri` (frame), `generation`, `flags`, `data` (body) | check the origin first (the boundary), then the main-frame flag, then answer with `lng_scheme_respond` |
| `NAVIGATION_REQUEST` | webview | decision | `uri` (target), `action`, `flags`, `generation` | call `lng_navigation_decide`. Subframe loads arrive here too. New-window requests are denied unless Rattle allows them, and v0 opens no second WebView even when allowed. |
| `SCHEME_REQUEST` | webview | request | `uri`, `method`, `data`, `generation` | answer with `lng_scheme_respond` (assets for `long://app/...`) |
| `WEBVIEW_COMMITTED` | webview | 0 | `generation` (v0.2) | track the committed navigation generation for cross-window `emit_to`/`emit_all` |
| `DIALOG_RESULT` | parent window | dialog id | `action` (`1` accepted, `0` cancelled), `data` (binary/framed: NUL-separated `'\0'` valid UTF-8 paths; empty on cancel/message) | wake the waiting async worker and copy any selected paths |
| `MENU_CLICKED` | window | 0 | `action` (`item_id`) | invoke the registered menu handler |
| `TRAY_ACTIVATE` | 0 | 0 | `action` (`0`) | invoke the registered tray handler (`TrayEvent::Activate`) |
| `TRAY_MENU_CLICKED` | 0 | 0 | `action` (`item_id`) | invoke the registered tray handler (`TrayEvent::Menu(id)`) |

Ids are `uint64_t`, start at 1 and are never reused within a process. Handles pack a slot index and a generation, so a dead handle never matches a new window.

### Delivery rules

- **D1.** C never calls the event handler from inside a `lng_*` call. Events raised during a call, such as GTK's synchronous `destroy` (seen in Phase 1 spike B), are queued.
- **D2.** The queue is drained from an idle source at the top of the loop, in the order the events were raised.
- **D3.** Posted tasks run from the same drain, after the events that are already queued. Neither handlers nor tasks ever run inline.
- **D4.** The handler is never re-entered. A `lng_*` call made inside the handler can only queue further events.
- **D5.** Event pointers are valid only until the handler returns. Rattle copies what it keeps.
- **D6.** Close requests from the window manager (`delete-event`) are always stopped in C and turned into `WINDOW_CLOSE_REQUESTED`.

### Shutdown rules

- **S1.** Rattle calls `lng_shutdown` only after `lng_run` has returned.
- **S2.** The state becomes `STOPPED` first. From then on, `lng_post_to_main` from any thread returns `LNG_E_STOPPED` and does not take `user`.
- **S3.** C answers 503 to every pending scheme and IPC request, ignores every pending navigation decision, closes pending native dialogs, and unregisters the tray.
- **S4.** C destroys the remaining windows. Their destroy events are discarded, not delivered.
- **S5.** C calls every queued task with `cancelled = 1`, so Rattle can free each `user`.
- **S6.** C clears the event handler and returns. Only then may Rattle drop the handler's `user`.

## IPC transport

JS -> native:
- Requests are `fetch("long://ipc/", { method: "POST", body })` from the bridge that C injects into the **top frame only**. Subframes get no bridge.
- `IPC_MESSAGE` carries the `Origin` header that WebKit sets (JS cannot forge it). Phase 1 measured it as `long://app` on 1003 of 1003 requests.
- It also carries the frame URI, the main-frame flag and the navigation generation, each as its own field.

The envelope is transport only:

```json
{ "id": "k3J9x0Qe7Vb2", "cmd": "app.greet", "args": { "name": "Ada" } }
```

- `id` is 96 random bits from `crypto.getRandomValues`, not a counter. The reply echoes it.
- The reply is the body of that same fetch response, status 200:
  - success: `{ "id": "...", "ok": true, "data": ... }`
  - failure: `{ "id": "...", "ok": false, "error": { "code": "...", "message": "..." } }`
- Statuses 4xx and 5xx are transport failures, such as over the limit, cancelled, or a bad envelope.
- Rattle never trusts an origin, a frame or a generation found inside `args`.

Native -> JS: `lng_webview_post_message` hands the string to the bridge's receive function. Events that the page started go back as fetch responses, so they stay bound to their request.

## Linux implementation (`platform/linux`)

- **Dependencies:** GTK 3, WebKitGTK 4.1 >= 2.40 (checked by `lng_init`, which otherwise returns `LNG_E_PLATFORM`), and libsoup 3. On Ubuntu 24.04: `libgtk-3-dev libwebkit2gtk-4.1-dev`. Headless tests need `xvfb` and `dbus-x11` (WebKit's processes need a session bus).
- **Build and test:**
  - `make -C platform` builds `~/long-build/platform/liblng-platform.a`.
  - `make -C platform check` runs the unit, loop, UI (dialogs/menus/tray), and WebKit e2e tests. Add `ASAN=1` for ASan + UBSan + LSan with [`tests/lsan.supp`](../../platform/tests/lsan.supp), or `RELEASE=1` for a release build.
  - `platform/tests/abi-layout/run.sh` links the Rattle layout test against the library.
- **Crash line:** `lng_init` installs SIGILL and SIGTRAP handlers on an alternate stack. A Rattle panic (SIGILL) or stack overflow (SIGTRAP) prints nothing by itself, so C writes `long: fatal: ...` to stderr, naming the event kind being handled, and the process then dies under the previous action.
- **Main-frame flag:**
  - IPC: the flag is set when the request's `Referer` (the bridge sends the full URL) equals the page URL (ignoring any `#fragment`). JS can only blank the referrer or name another same-origin URL, so the flag is advisory. The `Origin` header is the security boundary.
  - Navigation: WebKitGTK does not expose the frame of a navigation, so `NAVIGATION_REQUEST` never sets `LNG_F_MAIN_FRAME` on Linux.
- **Measured** (e2e harness, Ubuntu 24.04, WebKitGTK 2.52.6, xvfb):
  - 10,000 IPC roundtrips with no ASan, UBSan or LSan finding.
  - Neither a same-origin nor a cross-origin subframe gets the bridge. Raw IPC from the cross-origin frame carries `Origin: long://other`.
  - A reply to a request from before a reload returns `LNG_E_GONE`.
  - Over-limit bodies get 413.
  - No handles or requests are left after `lng_shutdown`.

## Out of scope for v0.2

Multiple webviews per window, custom user scripts, Windows (WebView2), and macOS (WKWebView).
