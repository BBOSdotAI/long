# long-platform ownership rules

These rules apply to every function in [long-platform.md](long-platform.md). They describe who frees what and how long a pointer stays valid.

## Memory crossing the boundary

| Direction | Rule |
|---|---|
| Rattle -> C: text, URLs, bodies, headers, option structs | **Borrowed for the call only.** C copies anything it keeps. Rattle may free or reuse the bytes as soon as the call returns. |
| C -> Rattle: `LngEvent` and every pointer inside it | **Borrowed until the handler returns.** Rattle copies anything it keeps. Rattle never frees these. |
| C -> Rattle: `lng_last_error` | Written into a buffer that Rattle owns. |
| Opaque `user` given to `lng_set_event_handler` | Owned by Rattle. C holds it, without using it, until `lng_shutdown` returns (rule S6). |
| Opaque `user` given to `lng_post_to_main` | Moves to C on `LNG_OK`. It comes back through exactly one `task(user, cancelled)` call. On an error return, C never took it. |

Allocation and freeing never cross the boundary. Each side frees only what it allocated.

## Handles and ids

- **Owner.** C owns every window, webview, pending request and pending decision. Rattle holds only `uint64_t` values that do not own anything.
- **Handles** pack a slot index and a generation:
  - 0 is never valid;
  - a slot that is reused gets a new generation, so a stale handle returns `LNG_E_GONE` and never reaches another window.
- **Request and decision ids** count up from 1 and are never reused within a process.
- **Answer exactly once.** Each id is answered once. A late or duplicate answer returns `LNG_E_GONE`.
- **Dead webview.** When a webview dies, C first answers 503 to all its pending requests and ignores its pending decisions. Only then does it deliver `WEBVIEW_DESTROYED`.
- **Toolkit destruction** (the window manager, or GTK cascading from a parent) always shows up as a queued `*_DESTROYED` event. It never happens as a hidden side effect during a Rattle call (rule D1).

## Threads

- `lng_post_to_main`, `lng_abi_version` and `lng_last_error` may be called from any thread. Everything else is main-thread only.
- Values that are not `Send` in Rattle (such as `Rc` or `&Cell`) must not travel in a posted `user` to another thread. A posted task runs on the main thread, so it may hold main-thread state; the `user` itself is created on the posting thread.
