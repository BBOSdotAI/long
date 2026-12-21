#!/usr/bin/env bash
# Phase 1 step 11: cost of embedding a 1 MiB asset, as a Rattle static array (rt) or as a C array
# in the image that Rattle reads through FFI (c). Rattle has no include_bytes!.
# Usage: spike/asset-probe.sh [SIZE_BYTES]   Prints build seconds, peak RSS and binary size.
set -euo pipefail

size=${1:-1048576}
here=$(dirname "$(realpath "$0")")
work=${OUT_ROOT:-$HOME/long-spike}/probe-src
rm -rf "$work"; mkdir -p "$work/asset_rt/src" "$work/asset_c/src"

# Deterministic bytes; the program checks their sum so the data can't be optimized away.
bytes=$(awk -v n="$size" 'BEGIN { for (i = 0; i < n; i++) printf "%d%s", (i * 31 + 7) % 256, (i + 1 < n ? "," : "") }')
sum=$(awk -v n="$size" 'BEGIN { s = 0; for (i = 0; i < n; i++) s += (i * 31 + 7) % 256; printf "%d", s }')

check='
fn main() -> u8 {
    let mut sum: u64 = 0;
    for byte in asset() { sum += *byte as u64; }
    if sum == SUM { println!("asset ok: {} bytes", asset().len()); 0 } else { 1 }
}'

cat >"$work/asset_rt/src/main.rt" <<EOF
static ASSET: [u8; $size] = [$bytes];
const SUM: u64 = $sum;
fn asset() -> &'static [u8] { &ASSET }
$check
EOF

printf 'const unsigned char long_asset_data[%d] = {%s};\nconst unsigned char *long_asset(unsigned long *len) { *len = sizeof long_asset_data; return long_asset_data; }\n' \
  "$size" "$bytes" >"$work/asset_c/asset.c"
cat >"$work/asset_c/src/main.rt" <<EOF
unsafe extern "C" { fn long_asset(len: &mut usize) -> *const u8; }
const SUM: u64 = $sum;
fn asset() -> &'static [u8] {
    let mut len = 0;
    unsafe { let start = long_asset(&mut len); std::slice::from_raw_parts(start, len) }
}
$check
EOF

for variant in asset_rt asset_c; do
  echo "=== $variant ($size bytes)"
  /usr/bin/time -f "build: %e s wall, peak RSS %M KiB" bash "$here/build.sh" "$work/$variant"
  "${OUT_ROOT:-$HOME/long-spike}/$variant/$variant"
done
