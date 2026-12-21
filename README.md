# Long

Long is a desktop app framework in the style of Tauri: a web frontend (React, or anything Vite builds) in the system WebView, and a backend written in [Rattle](https://github.com/anthropics/rattle). The page calls Rattle commands with `invoke`, over a `long://` scheme.

**Status: Linux MVP.** It runs on Linux x86-64 with GTK 3 and WebKitGTK 4.1, developed under WSL2 (Ubuntu 24.04). Read [Limitations](#limitations) before relying on it.

## Quickstart

Prerequisites, inside WSL or Ubuntu 24.04:

1. System packages: `sudo apt install build-essential pkg-config libgtk-3-dev libwebkit2gtk-4.1-dev xvfb xauth dbus-x11`
2. The pinned Rattle toolchain in `~/rattle-toolchain/<sha>`, built once by `scripts/build-rattle.sh` (about 2 h and 9 GB of RAM; it needs rustup and Bazel for the bootstrap only). See [docs/toolchain.md](docs/toolchain.md).
3. Node 26 and pnpm: `scripts/install-node.sh`, then `export PATH="$HOME/.local/node/bin:$PATH"`. Run pnpm inside Linux, since the `node_modules` binaries are platform-specific.

Run the React example:

```bash
pnpm install
cd examples/react
pnpm long dev     # Vite dev server + a dev build of the app that loads it
pnpm long build   # release binary: examples/react/build/greet_react
```

Start a new app with `node packages/cli/src/cli.ts init ~/my-app` from the repo root.

## Writing an app

The frontend calls commands through `@long-apps/api`:

```ts
import { invoke, listen, LongError } from '@long-apps/api';

const greeting = await invoke<string>('greet', { name: 'Ada' }); // rejects with a LongError
const stop = listen<{ n: number }>('tick', (payload) => console.log(payload.n));
```

The backend registers each command, and allows it, in `src-rattle/src/main.rt`:

```rust
fn main() -> u8 {
    bundle::apply(App::builder()).title("Greet").command("greet", greet).allow("greet").run()
}
```

See [docs/runtime.md](docs/runtime.md) for commands, errors, the CSP, the navigation policy and build targets.

## Layout

| Path | What |
|---|---|
| `platform/` | `long-platform`, the C layer over GTK + WebKitGTK ([ABI](docs/abi/long-platform.md)) |
| `runtime/` | Rattle runtime: `ipc-protocol`, `permissions`, `long`, and the build scripts |
| `packages/api`, `packages/cli` | `@long-apps/api` (`invoke`, `listen`) and `@long-apps/cli` (`long init/dev/build`) |
| `examples/` | `react` (template and MVP), `greet` (no frontend build step) |
| `tests/e2e` | MVP end to end: test, dev and release builds of the React example |
| `spike/` | Phase 1 FFI spikes and the Rattle CLI build script |

## Tests

```bash
pnpm typecheck && pnpm test               # TS: types and @long-apps/api unit tests
make -C platform check                    # C: unit, loop and WebKit e2e (also ASAN=1, RELEASE=1)
bash runtime/tests/run.sh                 # Rattle: protocol, permissions, assets, IPC, e2e, crash
pnpm test:e2e                             # MVP: React -> invoke -> Rattle, dev origin, release checks
```

CI (`.github/workflows/ci.yml`) runs all of them in the image from `ci/toolchain.Dockerfile`.

## Limitations

- **Unproved.** Every app is built with `rattle link --unproved`. Rattle's proofs give no guarantee for a Long binary, and nothing has been proved about Long's own crates yet ([verification status](docs/security/verification-status.md), [trust boundary](docs/security/trust-boundary.md)).
- **FFI contracts are axioms.** Nothing proves that the C layer or WebKitGTK keeps the contracts that Rattle declares for them.
- **Pinned toolchain.** Rattle is pinned to one upstream commit and checked by SHA-256 ([toolchain](docs/toolchain.md)). It is an experimental language, and upstream is not maintained for Long.
- **Linux only.** Windows and macOS wait for the Rattle fork's PE and Mach-O backends.
- **A panic is a crash.** A panic in Rattle code, a command included, ends the process (SIGILL) after one log line. Commands should return `Err`.
- **MVP scope.** One window and one WebView. Commands are sync and run on the main thread. There are no dialogs, menus, tray icons or packaging yet. `@long-apps/*` is not on npm: the CLI works from this checkout.
