# Verification status

What has been proved about Long, crate by crate. Read [trust-boundary.md](trust-boundary.md) first: nothing proved here covers a shipped app.

Status: **2026-12-21, nothing is proved.** Every crate, and every app, is built with `rattle link --unproved`.

| Crate | Proofs | Tests instead |
|---|---|---|
| `ipc_protocol` | none | `runtime/tests/protocol-test`: tables, escaping, envelope, 20,000 fuzz inputs |
| `permissions` | none | `runtime/tests/permissions-test`: decision table, empty policy |
| `long` | none; it calls FFI, so it cannot get a verdict | `runtime/tests/long-test` and the e2e app |
| `lng_sys` | none; FFI contracts are axioms | `platform/tests/abi-layout` |

## Before claiming a proof

- **A proof covers a crate, never the binary.** The app links proved and unproved crates and C, and is built with `--unproved`.
- **Proofs are post-MVP and optional (RT#15).** The pure crates were kept free of FFI and `unsafe` so that proofs remain possible.
- **How to try one.** Proofs need the Bazel build, since the CLI path (`spike/build.sh`) has no `--proved` flag. A crate with `proved = False` skips its own proofs and those of its dependencies. Tests inside a proved crate are proved too, so they belong in `unproved_tests`.
- **What to record here.** The crate, the upstream commit, the statement proved (for example: `evaluate` returns `Allow` only for a listed origin and a listed command), and what it does not cover.
