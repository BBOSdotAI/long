#!/usr/bin/env bash
# Builds a Long app: content-hashed long-platform, per-target `bundle` crate + .incbin assets
# (runtime/gen-bundle.sh), runtime crates and app crate, copied into $OUT_ROOT/NAME/NAME.
# Usage: runtime/build-app.sh APP_DIR NAME [--web WEB_DIR] [--test] [--dev URL]
# A build without --test or --dev is a release build and links the release long-platform (RT#10).
set -euo pipefail
root=$(realpath "$(dirname "$0")/..")
app=$(realpath "$1"); name=$2; shift 2
export OUT_ROOT=${OUT_ROOT:-$HOME/long-build/apps}

release=1; test_flag=0; dev_flag=0; web_dir=""
args=("$@")
i=0
while (( i < ${#args[@]} )); do
  case ${args[$i]} in
    --web) web_dir=$(realpath "${args[$((i + 1))]}"); i=$((i + 2)) ;;
    --dev) release=0; dev_flag=1; i=$((i + 2)) ;;
    --test) release=0; test_flag=1; i=$((i + 1)) ;;
    *) i=$((i + 1)) ;;
  esac
done

mode="release"
if (( dev_flag && test_flag )); then mode="dev-test"
elif (( dev_flag )); then mode="dev"
elif (( test_flag )); then mode="test"
fi

# RTv2#12: hash platform sources so npm pack 1985 mtimes never link stale .o files.
plat_hash=$( (cd "$root/platform" && find Makefile include common linux -type f | LC_ALL=C sort | xargs sha256sum) | sha256sum | cut -c1-12 )
if (( release )); then
  platform=$HOME/long-build/platform-${plat_hash}-release
  make -s -C "$root/platform" OUT="$platform" RELEASE=1
else
  platform=$HOME/long-build/platform-${plat_hash}
  make -s -C "$root/platform" OUT="$platform"
fi

target_out="$OUT_ROOT/${name}-${mode}"
bundle_dir="$target_out/bundle"
bash "$root/runtime/gen-bundle.sh" "$bundle_dir" "$@"

inc_dir=""
if [[ -n $web_dir && $dev_flag -eq 0 ]]; then inc_dir=$web_dir; fi

# 1 MiB foreign stack: WebKit and GTK run on it (Phase 1 measurement, docs/toolchain.md).
OUT_ROOT="$target_out" \
EXTRA_C_DIR="$bundle_dir" \
ASSET_INC_DIR="$inc_dir" \
DEPS="$root/platform/lng-sys $root/runtime/ipc-protocol $root/runtime/permissions $root/runtime/long $bundle_dir" \
LDFLAGS="$platform/liblng-platform.a" \
FOREIGN_STACK=$((1 << 20)) \
CRATE=$name \
  bash "$root/spike/build.sh" "$app" gtk+-3.0 webkit2gtk-4.1 libsoup-3.0 javascriptcoregtk-4.1

mkdir -p "$OUT_ROOT/$name"
tmp_bin="$OUT_ROOT/$name/.${name}.tmp.$$"
cp "$target_out/$name/$name" "$tmp_bin"
mv -f "$tmp_bin" "$OUT_ROOT/$name/$name"
