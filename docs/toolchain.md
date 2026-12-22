# Toolchain

Long builds its backend with the Rattle compiler from upstream `anthropics/rattle`, pinned to one commit. The fork `openrattleorg/rattle` is tracked for Windows/macOS but not used.

## Pinned versions

| Item | Value |
|---|---|
| Upstream | `anthropics/rattle` |
| Commit | `3237c1496bb7566637d2bacf51c67d8c984d4e56` (2026-12-17, "Initial release") |
| Bazelisk | `v1.25.0` |
| Distro | Ubuntu 24.04 (WSL2 on Windows 11) |
| WebKitGTK | >= 2.40 (`libwebkit2gtk-4.1-dev`) |
| npm scope | `@long-apps` (`@long` is already owned on npm; `@long-apps/api` and `@long-apps/cli` verified free) |
| Release archive | `rattle-toolchain-3237c1496bb7.tar.xz` (`toolchain-3237c1496bb7` GitHub Release) |
| Archive SHA-256 | `1e5c2254754409134ecd21b1be08b850fb1e2a052a402a6d07973ba4e367ac50` |

## Requirements

- x86-64 with AVX2, gcc, Bash >= 4.4, coreutils >= 8.31, rustup for the bootstrap. Apps built by the CLI path (below) need only `cc` and pkg-config; Bazel `cc_deps` would link Rust's std into every image.
- Bootstrap: 4-6h on 12 cores, 32 GiB memory (RAM + swap), ~10 GB disk. Dev builds: 16 GiB.
- Work on the Linux filesystem (`~`), never `/mnt/d`.
- Do not share AnTT or Bazel caches between machines.

## Procedure

### Quick install (`long setup`)

Run `long setup` (or `long setup --from <URL_OR_PATH>`) to download `rattle-toolchain-3237c1496bb7.tar.xz`, verify its archive SHA-256 **before** extraction, reject links or traversal entries, verify all 44 pinned file hashes, and install atomically into `~/.cache/long/toolchain/<sha>`. `spike/build.sh` looks up `$TOOLCHAIN`, then `~/rattle-toolchain/<sha>`, then `~/.cache/long/toolchain/<sha>`.

### Bootstrap from source

1. Windows, elevated PowerShell: `scripts/setup-wsl.ps1` (writes `.wslconfig`: `memory=26GB`, `swap=32GB`, `processors=12`, `networkingMode=mirrored` because NAT mode lost outbound TCP on this host after the bootstrap; installs Ubuntu 24.04). Reboot if asked.
2. Inside WSL, in `tmux`: copy `scripts/build-rattle.sh` to `~` and run it. It bootstraps, packages `~/rattle-toolchain/<sha>/` (compiler + std `.rti` with the `.rtc/.rtg/.rts/.rtb/.rto` files rattle reads beside it + `SHA256SUMS`) and runs smoke tests. A rerun reuses an existing `build/rattle`; `--force` bootstraps again.
3. If bootstrap is OOM-killed: it cannot resume. Retry once on a >= 32 GiB AVX2 cloud box, then copy the artifact back.
4. Paste `SHA256SUMS` below. Verify with `sha256sum -c` before every use.

## Artifact hashes

Built 2026-12-21 on local WSL, 171 MB. Smoke tests passed: `//tests/programs/cat` (proved) and `bank` (`--unproved`).

```text
a46ce909b268eed4a19dc81205fc1759f08a30d4966e0dc1970d1a29964e3490  ./RATTLE_SHA
3a66cec6ec6030d3ed888d24510c1ec13aff11261e058b70171b6bb8b49a01d3  ./library/access.rtb
e717e390cd0a7f8154358cb2f3c501a21571704f02afa72df44abc6da01d98e9  ./library/access.rtc
935970fd30fe0ed303bd953528a44657d6ab8165fc70469fe57ac5ab3221c07f  ./library/access.rtg
1584ca1c6de7de1bccef0cd4bfd41cda4051c36f8ea0ebb06565c4a0717cd6fb  ./library/access.rti
f4ecf14ff1314ae05e701e48cacc8f3abfdec2502a937a0cb67a3ea172227eb5  ./library/access.rto
f4ecf14ff1314ae05e701e48cacc8f3abfdec2502a937a0cb67a3ea172227eb5  ./library/access.rts
58381a1d35b8473f446242e84d5ef9b746edf140346ef66eeaac01f618b1b1fd  ./library/alloc.rtb
2dccdb17b9ee1486699635279892ec766c5774299ac57fecde4f99564cdc5b10  ./library/alloc.rtc
b5c039551cb18e7e61cf955133c61c3568f31b4991ca70c77a4219169a045bc4  ./library/alloc.rtg
122208a6946567c6c336074bb0f53074a051e9141d88cbbf887ab2505fb882be  ./library/alloc.rti
1df00146f18657006acdf34fdc2c66b94fdea9096baabf1e0878c6b211c8727a  ./library/alloc.rto
1df00146f18657006acdf34fdc2c66b94fdea9096baabf1e0878c6b211c8727a  ./library/alloc.rts
0b3afc83d3168663c1900fc3a91344b5caf3eec4e33765a45cf63d55134c7582  ./library/core.rtb
8b9f12f552273e20905a72d6a8b59c8858a3cc97ea36010cb239e3426e61c99b  ./library/core.rtc
a06342577b2d8ad5b1c54a51c9bac8c8df60c8133af74c6bec3207a6a78fd761  ./library/core.rtg
92d491b809f5edd1659909b0862469c425d34cd38e239e80346180b1e60fb72f  ./library/core.rti
3af61476c1f8d3b726222eca4092b485dd29551b02ef90c42febcd224a843b77  ./library/core.rto
3af61476c1f8d3b726222eca4092b485dd29551b02ef90c42febcd224a843b77  ./library/core.rts
e22b234697ead5201437f6f2d018c6a099059b2f5721505da88b1dfb9120a6fe  ./library/global.rtb
5f824c2d07739a399fa5a409a017c6e24b3fc16812e364af089ec9a7881f1f78  ./library/global.rtc
783690d26357642d13b4ac8be9c4e64dce95df8e6de0231818eb781433e166f3  ./library/global.rtg
a5251724ccdd1a58098d25a646e088dbe7c414be1c87106e2b4edc10ae83404c  ./library/global.rti
c57087898ca8a815686ed37cc1260f22620bdc5886c0fe8dd9c3d89acd0810f7  ./library/global.rto
c57087898ca8a815686ed37cc1260f22620bdc5886c0fe8dd9c3d89acd0810f7  ./library/global.rts
b3864dbbbe795911ceee2e36e2c1c603d486425a941229d67e01889a2ebb4a2b  ./library/heap.rtb
7801466adcf7b558f4c21450c34e41c27876154b3596bc0b9ac3119686980f3d  ./library/heap.rtc
77f50307765ed04f005ab6329bfe4eaa32aff4ac992f97532c9cec903ba4d402  ./library/heap.rtg
b76e0a3f2737b2da54e5cb2a00e4273663532aa46b627bc363b20930ab7e688e  ./library/heap.rti
5902c7bc1a14767a8960d9d2b3dc804102df2d2bb42f75b0e0099cabb55f8078  ./library/heap.rto
5902c7bc1a14767a8960d9d2b3dc804102df2d2bb42f75b0e0099cabb55f8078  ./library/heap.rts
d4f815adfd0f84955b77b138eb75b5999236057268c666172de9cc5a0a7278cb  ./library/os.rtb
48528621ce0fe19663e1d2379e31639e97efab88dba97fad05de31278471b8e4  ./library/os.rtc
c0ecb15134b9e91f66b6894b333f6584d5f0305b306dedfac17bafc7245aa3ec  ./library/os.rtg
50ae54aba8a810ade5125b4b85cd0ac09496671e5d79880443ea09d1f66bd8df  ./library/os.rti
5ddd80a30a6b92bd48d834832aca72934b9bea1642cf66cebf11a3b2941799bc  ./library/os.rto
5ddd80a30a6b92bd48d834832aca72934b9bea1642cf66cebf11a3b2941799bc  ./library/os.rts
de9c1064eb914f6246e5f970175ff1406c0361b56debf2816074421a2257048d  ./library/std.rtb
b32af7b24f00ef4987db7a6d8aa2415c0a4fc381fe9b5d0acfd1fb76144354ee  ./library/std.rtc
cf0a1d5284319f8324cfd38a445e968a4a83187a74f9abcc285c0ba5281243a0  ./library/std.rtg
dfafd1846edf5a681edb5b5b4666ed3dd6dc5cb6e3bacf9b1bbd2df2f352d246  ./library/std.rti
a7f5a932d820c85eea0c2c98cec4dd5d918517351e46e8ed1c8e7ec0d7d02f0b  ./library/std.rto
a7f5a932d820c85eea0c2c98cec4dd5d918517351e46e8ed1c8e7ec0d7d02f0b  ./library/std.rts
f33002fbf311d44a0c1d4df229dbcbed5bdb06e401a992fb12f615fdc35747e0  ./rattle
```

## Measurements

| Item | Value |
|---|---|
| Host | Local WSL2, Ubuntu 24.04, 12 CPUs, 25 GiB RAM + 32 GiB swap |
| Bootstrap wall time | 138 min (2026-12-21) |
| Peak memory (RAM + swap, 5-min samples) | ~8.4 GB, swap unused |
| Stage 4 = stage 5, `build/rattle` sha256 | `f33002fbf311d44a0c1d4df229dbcbed5bdb06e401a992fb12f615fdc35747e0` |
| Spike build (CLI, dev) | 0-1 s each; binaries 149-282 KB |
| Asset embed (Phase 1 static array) | 1 MiB: 0.3 s, 182 MB peak RSS; 8 MiB: 1.7 s, 1.2 GB |
| Asset embed (v0.2 `.incbin`) | 16 MiB: 92.5 MB peak RSS (`GNU_STACK RW` via `.note.GNU-stack` + `-Wl,-z,noexecstack`) |

## Build path

CLI, decided by the Phase 1 spikes: `rattle bodies` -> `object` -> `imports` -> `cc -Wl,-z,noexecstack imports.o *.c *.o $(pkg-config ...)` (including `.incbin` asset objects compiled from generated `bundle_assets.S`) -> `rattle link --unproved --image` (see `spike/build.sh`). It needs only the packaged toolchain (no Bazel, no upstream checkout), and the image has no Rust std, so app developers don't need rustup. Set `--foreign-stack 1048576`; a value near `ulimit -s` traps at start. Details: [phase-01-go-no-go.md](reports/phase-01-go-no-go.md).
