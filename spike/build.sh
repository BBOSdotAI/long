#!/usr/bin/env bash
# Builds one spike with the Rattle CLI path: bodies -> object -> imports -> cc image -> link.
# Usage: spike/build.sh DIR [PKG_CONFIG_MODULE]...   (env: FOREIGN_STACK bytes, OUT_ROOT)
# Output: $OUT_ROOT/<name>/<name>, where <name> is DIR's basename with '-' as '_'.
set -euo pipefail

RATTLE_SHA=${RATTLE_SHA:-3237c1496bb7566637d2bacf51c67d8c984d4e56}
TOOLCHAIN=${TOOLCHAIN:-$HOME/rattle-toolchain/$RATTLE_SHA}
OUT_ROOT=${OUT_ROOT:-$HOME/long-spike}
STD=(core os access heap global alloc std)
LIB=$TOOLCHAIN/library

src=$(realpath "$1"); shift
name=$(basename "$src" | tr - _)
out=$OUT_ROOT/$name
mkdir -p "$out"
rattle() { "$TOOLCHAIN/rattle" "$@" --crate-name "$name" --library-crates "$(IFS=,; echo "${STD[*]}")"; }

exports=(); objects=()
for c in "${STD[@]}"; do exports+=("$LIB/$c.rtg"); objects+=("$LIB/$c.rts"); done

start=$SECONDS
rattle bodies --output "$out/$name.rtb" --export-output "$out/$name.rtg" \
  --interface "$LIB/core.rti" --interface "$LIB/std.rti" \
  --codegen-interface "$LIB/core.rtc" --codegen-interface "$LIB/std.rtc" "$src/src/main.rt"
rattle object --output "$out/$name.rts" "$out/$name.rtb" "${exports[@]}"
objects+=("$out/$name.rts")
rattle imports --output "$out/imports.o" "${objects[@]}"

cflags=(); libs=()
if (( $# )); then read -ra cflags <<<"$(pkg-config --cflags "$@")"; read -ra libs <<<"$(pkg-config --libs "$@")"; fi
shopt -s nullglob; shims=("$src"/*.c); shopt -u nullglob
cc -O1 -g "${cflags[@]}" "$out/imports.o" "${shims[@]}" "${libs[@]}" -lpthread -o "$out/image"

stack=(); [[ -n ${FOREIGN_STACK:-} ]] && stack=(--foreign-stack "$FOREIGN_STACK")
rattle link --unproved --output "$out/$name" --image "$out/image" "${stack[@]}" "${objects[@]}"
echo "built $out/$name in $((SECONDS - start))s, $(stat -c %s "$out/$name") bytes"
