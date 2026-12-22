# @long-apps/cli

Create, run, build and package [Long](https://github.com/BBOSdotAI/long) desktop apps: a web frontend with a Rattle backend. **Linux x86-64 only** (WSL2 included).

```bash
sudo apt install build-essential pkg-config libgtk-3-dev libwebkit2gtk-4.1-dev xz-utils file
npx @long-apps/cli setup      # download and verify the pinned Rattle toolchain
npx @long-apps/cli init my-app
cd my-app && pnpm install && pnpm long dev
```

`pnpm long build` makes a release binary; `pnpm long package` makes a `.deb` and an `.AppImage`.

Apps are built with `rattle link --unproved`: nothing about a shipped binary is proved.

Licensed under Apache-2.0 OR MIT.
