# Long

Long is a desktop app framework in the style of Tauri: a web frontend (React, or anything Vite builds) in the system WebView, and a backend written in [Rattle](https://github.com/anthropics/rattle). The page calls Rattle commands with `invoke`, over a `long://` scheme.

**Status: v0.2 (Linux x86-64).** Runs on Linux x86-64 with GTK 3 and WebKitGTK 4.1 (Ubuntu 24.04 / WSL2) with async worker commands, multi-window management, native dialogs, menus, D-Bus system tray, NX-safe `.incbin` asset embedding, standalone CLI bundling, and `.deb` / `.AppImage` packaging. Read [Limitations](#limitations) before relying on it.

## Quickstart

Prerequisites on Ubuntu 24.04 (or WSL2):

1. System packages: `sudo apt install build-essential pkg-config libgtk-3-dev libwebkit2gtk-4.1-dev xvfb xauth dbus-x11 xz-utils file`
2. Node 22+ (Node 26 in this workspace via `scripts/install-node.sh`) and pnpm (`export PATH="$HOME/.local/node/bin:$PATH"`).
3. The pinned Rattle toolchain — either download the SHA-256-verified release archive via `long setup` (installs into `~/.cache/long/toolchain/<sha>`), or bootstrap locally with `scripts/build-rattle.sh` into `~/rattle-toolchain/<sha>`. See [docs/toolchain.md](docs/toolchain.md).

Run, build, and package the React example:

```bash
pnpm install
pnpm build
cd examples/react
pnpm long dev                     # Vite dev server + dev build loading http://localhost:5173/
pnpm long build                   # release binary: examples/react/build/greet_react
pnpm long package --format all    # .deb + .AppImage under examples/react/build/packages/
```

Start a new app from the repo root with `node packages/cli/bin/long.mjs init ~/my-app`, or, outside this repo, with `npx @long-apps/cli init my-app`.

## Writing an app

The frontend calls commands through `@long-apps/api`:

```ts
import { confirmDialog, invoke, listen, LongError } from '@long-apps/api';

const greeting = await invoke<string>('greet', { name: 'Ada' }); // rejects with a LongError
const stop = listen<{ n: number }>('tick', (payload) => console.log(payload.n));
const ok = await confirmDialog('Are you sure?', { title: 'Delete' }); // opt-in
```

The backend registers sync and async commands, startup windows, menus, tray icons, and explicit `.allow(...)` rules in `src-rattle/src/main.rt`:

```rust
fn main() -> u8 {
    bundle::apply(App::builder())
        .title("Greet")
        .command("greet", greet).allow("greet")
        .run()
}
```

App build and packaging metadata (`identifier`, `productName`, `version`, `maintainer`, `icon`, `build`, `bundle`) lives in `long.config.json`; security policy (`allow`, origins, CSP) always stays compiled in `src-rattle/src/main.rt`. See [docs/runtime.md](docs/runtime.md).

## Layout

| Path | What |
|---|---|
| `platform/` | `long-platform` ABI v0.2: C layer over GTK3 + WebKitGTK 4.1 + D-Bus tray ([ABI](docs/abi/long-platform.md)) |
| `runtime/` | Rattle runtime: `ipc-protocol`, `permissions`, `long` (async pool, multi-window, dialogs/menus/tray), build & `.incbin` bundle scripts |
| `packages/api`, `packages/cli` | `@long-apps/api` (`invoke`, `listen`, `messageDialog`, `confirmDialog`, `LongError`) and `@long-apps/cli` (`long setup/init/dev/build/package`) |
| `examples/` | `react` (template with `long.config.json` and icon), `greet` (minimal backend) |
| `tests/e2e` | End-to-end tests: React dev/test/release builds and standalone `.deb`/`.AppImage` packaging |
| `spike/` | Phase 1 FFI spikes and the Rattle CLI build script |

## Tests

```bash
pnpm build && pnpm typecheck && pnpm test  # TS build, typecheck, @long-apps/{api,cli} unit tests
make -C platform check                     # C: unit, loop, UI (dialogs/menus/tray) and WebKit e2e (also ASAN=1, RELEASE=1)
bash platform/tests/abi-layout/run.sh      # C11, C17, C++17, and Rattle ABI v0.2 layout checks
bash runtime/tests/run.sh                  # Rattle: protocol, permissions, assets, IPC, async, multi-window, e2e, crash
pnpm test:e2e                              # React dev/test/release + standalone CLI .deb/.AppImage packaging under xvfb
```

CI (`.github/workflows/ci.yml`) runs the entire matrix plus a live `dpkg -i` verification on `ghcr.io/bbosdotai/long-toolchain:3237c1496bb7`.

## Limitations

- **Unproved.** Every app is built with `rattle link --unproved`. Rattle's proofs give no guarantee for a Long binary, and nothing has been proved about Long's own crates yet ([verification status](docs/security/verification-status.md), [trust boundary](docs/security/trust-boundary.md)).
- **FFI contracts are axioms.** Nothing proves that the C layer or WebKitGTK keeps the contracts that Rattle declares for them.
- **Pinned toolchain.** Rattle is pinned to one upstream commit and checked by SHA-256 ([toolchain](docs/toolchain.md)). It is an experimental language, and upstream is not maintained for Long.
- **Linux x86-64 only.** Windows (WebView2) and macOS (WKWebView) remain deferred pending Rattle fork PE/Mach-O maturity.
- **A panic is a crash.** A panic in Rattle code (main thread or async worker) ends the process (`SIGILL`) after one diagnostic line. Commands should return `Err`.
- **Releases.** `@long-apps/api` and `@long-apps/cli` share one version and are published by the `publish` workflow (`.github/workflows/publish.yml`), which authenticates with npm trusted publishing (no token).

## License

Licensed under either of [Apache License 2.0](LICENSE-APACHE-2.0) or [MIT license](LICENSE-MIT), at your option. Unless you state otherwise, any contribution you intentionally submit for inclusion in Long is dual licensed as above, without any additional terms or conditions.
