#!/usr/bin/env bash
# Builds one program with the Rattle CLI path: bodies -> object -> imports -> cc image -> link.
# Usage: spike/build.sh DIR [PKG_CONFIG_MODULE]...
# Env: DEPS="CRATE_DIR..." library crates (src/lib.rt) that DIR uses, in dependency order;
#      FOREIGN_STACK bytes; LDFLAGS for the image link; OUT_ROOT; CRATE names the program crate;
#      EXTRA_C_DIR directory of generated .c/.S files; ASSET_INC_DIR include dir for .incbin.
# Output: $OUT_ROOT/<name>/<name>.
set -euo pipefail

RATTLE_SHA=${RATTLE_SHA:-3237c1496bb7566637d2bacf51c67d8c984d4e56}
if [[ -z ${TOOLCHAIN:-} ]]; then
  if [[ -x "$HOME/rattle-toolchain/$RATTLE_SHA/rattle" ]]; then
    TOOLCHAIN=$HOME/rattle-toolchain/$RATTLE_SHA
  else
    TOOLCHAIN=$HOME/.cache/long/toolchain/$RATTLE_SHA
  fi
fi
OUT_ROOT=$(realpath -m "${OUT_ROOT:-$HOME/long-spike}")
if [[ -n ${EXTRA_C_DIR:-} ]]; then EXTRA_C_DIR=$(realpath "$EXTRA_C_DIR"); fi
STD=(core os access heap global alloc std)
LIB=$TOOLCHAIN/library

rattle() {
  local crate=$1; shift
  "$TOOLCHAIN/rattle" "$@" --crate-name "$crate" --library-crates "$(IFS=,; echo "${STD[*]}")"
}

# Each crate sees core, std and every DEPS crate built before it.
below=(--interface "$LIB/core.rti" --interface "$LIB/std.rti" --codegen-interface "$LIB/core.rtc" --codegen-interface "$LIB/std.rtc")
exports=(); objects=()
for c in "${STD[@]}"; do exports+=("$LIB/$c.rtg"); objects+=("$LIB/$c.rts"); done

# compile DIR ROOT [NAME]: writes $OUT_ROOT/<name>/<name>.{rtb,rtg,rts}, and for a library also .rti/.rtc.
compile() {
  local dir name out
  dir=$(realpath "$1"); name=${3:-$(basename "$dir" | tr - _)}; out=$OUT_ROOT/$name
  mkdir -p "$out"
  rattle "$name" bodies --output "$out/$name.rtb" --export-output "$out/$name.rtg" "${below[@]}" "$dir/src/$2"
  rattle "$name" object --output "$out/$name.rts" "$out/$name.rtb" "${exports[@]}"
  if [[ $2 == lib.rt ]]; then
    rattle "$name" interface --output "$out/$name.rti" --codegen-output "$out/$name.rtc" "${below[@]}" "$dir/src/lib.rt"
    below+=(--interface "$out/$name.rti" --codegen-interface "$out/$name.rtc")
  fi
  exports+=("$out/$name.rtg"); objects+=("$out/$name.rts")
}

start=$SECONDS
for dep in ${DEPS:-}; do compile "$dep" lib.rt; done
src=$(realpath "$1"); shift
name=${CRATE:-$(basename "$src" | tr - _)}; out=$OUT_ROOT/$name
compile "$src" main.rt "$name"
rattle "$name" imports --output "$out/imports.o" "${objects[@]}"

cflags=(); libs=()
if (( $# )); then read -ra cflags <<<"$(pkg-config --cflags "$@")"; read -ra libs <<<"$(pkg-config --libs "$@")"; fi
shopt -s nullglob
shims=("$src"/*.c)
asm_objs=()
if [[ -n ${EXTRA_C_DIR:-} ]]; then
  shims+=("$EXTRA_C_DIR"/*.c)
  inc_cwd=${ASSET_INC_DIR:-$out}
  for sfile in "$EXTRA_C_DIR"/*.S; do
    sobj="$out/$(basename "$sfile" .S).o"
    (cd "$inc_cwd" && cc -O1 -g -c "$sfile" -o "$sobj")
    asm_objs+=("$sobj")
  done
fi
shopt -u nullglob
read -ra ldflags <<<"${LDFLAGS:-}"
cc -O1 -g -Wl,-z,noexecstack "${cflags[@]}" "$out/imports.o" "${shims[@]}" "${asm_objs[@]}" "${ldflags[@]}" "${libs[@]}" -lpthread -o "$out/image"

stack=(); [[ -n ${FOREIGN_STACK:-} ]] && stack=(--foreign-stack "$FOREIGN_STACK")
rattle "$name" link --unproved --output "$out/$name" --image "$out/image" "${stack[@]}" "${objects[@]}"
echo "built $out/$name in $((SECONDS - start))s, $(stat -c %s "$out/$name") bytes"
