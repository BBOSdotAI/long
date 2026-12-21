#!/usr/bin/env bash
# Builds a Long app: long-platform, the target's `bundle` crate (runtime/gen-bundle.sh), the
# runtime crates and the app crate, linked into $OUT_ROOT/NAME/NAME. The app's main calls
# `bundle::apply(App::builder())`.
# Usage: runtime/build-app.sh APP_DIR NAME [--web WEB_DIR] [--test] [--dev URL]
# A build without --test or --dev is a release build and links the release long-platform, which
# never enables devtools (RT#10). Env: OUT_ROOT (default ~/long-build/apps).
set -euo pipefail
root=$(realpath "$(dirname "$0")/..")
app=$(realpath "$1"); name=$2; shift 2
export OUT_ROOT=${OUT_ROOT:-$HOME/long-build/apps}

release=1
for arg in "$@"; do if [[ $arg == --test || $arg == --dev ]]; then release=0; fi; done
if (( release )); then
  make -s -C "$root/platform" RELEASE=1; platform=$HOME/long-build/platform-release
else
  make -s -C "$root/platform"; platform=$HOME/long-build/platform
fi
bash "$root/runtime/gen-bundle.sh" "$OUT_ROOT/$name-gen/bundle" "$@"

# 1 MiB foreign stack: WebKit and GTK run on it (Phase 1 measurement, docs/toolchain.md).
DEPS="$root/platform/lng-sys $root/runtime/ipc-protocol $root/runtime/permissions $root/runtime/long $OUT_ROOT/$name-gen/bundle" \
LDFLAGS="$platform/liblng-platform.a" FOREIGN_STACK=$((1 << 20)) CRATE=$name \
  bash "$root/spike/build.sh" "$app" gtk+-3.0 webkit2gtk-4.1 libsoup-3.0 javascriptcoregtk-4.1
