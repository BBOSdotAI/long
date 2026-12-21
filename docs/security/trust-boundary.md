# Trust boundary

This page says what Long trusts, what it checks, and what nobody has proved. Read it before claiming that Long apps are "verified".

## Components

| Component | Language | Trust |
|---|---|---|
| Web content (HTML/JS/CSS in the WebView) | JS | **Untrusted.** Treat it like a remote web page, even when it ships inside the app. |
| WebKitGTK / WebView2 / WKWebView, GTK, libc | C/C++ | **Trusted, not verified.** Their bugs are our bugs. |
| `long-platform` (`platform/`) | C | **Trusted, not verified.** It is small by design and holds no policy. |
| Long runtime + app backend | Rattle | Compiled with `rattle build --unproved`. **No theorem covers the shipped binary.** |
| Pure crates (`ipc-protocol`, `permissions`) | Rattle | May get proofs later. A proof covers that crate's logic only (see below). Current status: [verification-status.md](verification-status.md). |

## What C enforces (transport, no policy)

- The `Origin` header and the frame URI come from WebKit, and C passes them as separate fields. JS cannot set them.
- The bridge is injected into the top frame only.
- Size limits: an IPC body over `max_ipc_body` is refused in C, before any copy into Rattle.
- One answer per request id; ids are never reused; stale handles and generations are refused.
- No event handler re-entry, and no callbacks from inside a `lng_*` call (rules D1-D4).
- Native -> JS messages are passed as string arguments and never concatenated into script.

## What Rattle decides (policy)

- Which origins and frames may call which commands (the permission allowlist).
- Every navigation, including new-window requests, through `NAVIGATION_REQUEST`.
- Response headers, CSP included, for every `long://` response.
- Whether a window closes on `WINDOW_CLOSE_REQUESTED`.

## What we do not claim

- **The shipped binary is unproved.** It is built with `--unproved`, so Rattle makes no safety guarantee for it. Upstream warns that even safe code may corrupt memory in such a build.
- **Proofs do not carry over.** A proof of a pure crate (for example, that the permission check refuses an unlisted command) is a statement about that crate's MIR under a verdict. It says nothing about the `--unproved` binary that links it. Words like "proved" in Long docs refer to the crate, never to an app.
- **FFI contracts are unchecked.** Nothing proves that C meets the contracts declared in `lng_sys`, or that C hands Rattle valid values (bounded `kind`, valid UTF-8, live pointers, right lengths). Rattle validates `kind` and UTF-8 at runtime. Every other aspect of the C side is trusted.
- **The WebView sandbox is the platform's.** Long adds no isolation of its own beyond the platform's process model and the checks above.
- **Supply chain.** The toolchain is pinned by commit and SHA-256 ([toolchain.md](../toolchain.md)). The checksums prove the files are unchanged since packaging, not that the compiler is correct.
