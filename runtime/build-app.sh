#!/usr/bin/env bash
# Builds a Long app: long-platform, the app's embedded assets, the runtime crates and the app
# crate, linked into $OUT_ROOT/NAME/NAME. The app crate uses the assets as `assets::FILES`.
# Usage: runtime/build-app.sh APP_DIR WEB_DIR NAME
# Env: OUT_ROOT (default ~/long-build/apps); RELEASE=1 links the release long-platform (RT#10).
set -euo pipefail
root=$(realpath "$(dirname "$0")/..")
app=$(realpath "$1"); web=$2; name=$3
export OUT_ROOT=${OUT_ROOT:-$HOME/long-build/apps}

if [[ ${RELEASE:-} == 1 ]]; then
  make -s -C "$root/platform" RELEASE=1; platform=$HOME/long-build/platform-release
else
  make -s -C "$root/platform"; platform=$HOME/long-build/platform
fi
bash "$root/runtime/embed-assets.sh" "$web" "$OUT_ROOT/$name-gen/assets"

# 1 MiB foreign stack: WebKit and GTK run on it (Phase 1 measurement, docs/toolchain.md).
DEPS="$root/platform/lng-sys $root/runtime/ipc-protocol $root/runtime/permissions $root/runtime/long $OUT_ROOT/$name-gen/assets" \
LDFLAGS="$platform/liblng-platform.a" FOREIGN_STACK=$((1 << 20)) CRATE=$name \
  bash "$root/spike/build.sh" "$app" gtk+-3.0 webkit2gtk-4.1 libsoup-3.0 javascriptcoregtk-4.1
