#!/usr/bin/env bash
# Builds the Rattle compiler from a pinned upstream commit inside WSL/Linux and packages
# a toolchain artifact (compiler + std .rti + SHA256SUMS) for dev machines and CI.
# Usage: scripts/build-rattle.sh          bootstrap if no build/rattle yet (4-6h, ~32 GiB incl. swap), then package
#        scripts/build-rattle.sh --force  bootstrap again even if build/rattle exists
# Run inside tmux: closing the terminal kills a multi-hour bootstrap.
set -euo pipefail

RATTLE_SHA=${RATTLE_SHA:-3237c1496bb7566637d2bacf51c67d8c984d4e56}
BAZELISK_VERSION=${BAZELISK_VERSION:-v1.25.0}
SRC_DIR=${SRC_DIR:-$HOME/src/rattle-upstream}
OUT_DIR=${OUT_DIR:-$HOME/rattle-toolchain/$RATTLE_SHA}
STD_CRATES=(core os access heap global alloc std)

log() { printf '[%s] %s\n' "$(date -Is)" "$*"; }

check_host() {
  [[ $(uname -m) == x86_64 ]] || { echo "x86-64 Linux required" >&2; exit 1; }
  grep -q avx2 /proc/cpuinfo || { echo "AVX2 required" >&2; exit 1; }
  case $(realpath -m "$SRC_DIR") in /mnt/*) echo "SRC_DIR must be on the Linux filesystem (~), not /mnt" >&2; exit 1;; esac
  local mem_gb swap_gb
  mem_gb=$(awk '/MemTotal/{printf "%d", $2/1048576}' /proc/meminfo)
  swap_gb=$(awk '/SwapTotal/{printf "%d", $2/1048576}' /proc/meminfo)
  log "memory ${mem_gb} GiB, swap ${swap_gb} GiB"
  (( mem_gb + swap_gb >= 32 )) || { echo "Need >= 32 GiB memory+swap for bootstrap" >&2; exit 1; }
}

install_deps() {
  log "installing apt packages"
  sudo apt-get update -q
  # GTK/WebKit/xvfb/dbus are for the Phase 1 FFI spikes, not the compiler.
  sudo apt-get install -y -q build-essential git curl ca-certificates coreutils tmux \
    pkg-config libgtk-3-dev libwebkit2gtk-4.1-dev xvfb dbus-x11

  mkdir -p "$HOME/.local/bin"
  if ! command -v bazel >/dev/null; then
    log "installing bazelisk $BAZELISK_VERSION as bazel"
    # shortcut: no checksum pin for bazelisk; add one when CI image is built from this script.
    curl -fsSL -o "$HOME/.local/bin/bazel.tmp" \
      "https://github.com/bazelbuild/bazelisk/releases/download/$BAZELISK_VERSION/bazelisk-linux-amd64"
    chmod +x "$HOME/.local/bin/bazel.tmp"
    mv "$HOME/.local/bin/bazel.tmp" "$HOME/.local/bin/bazel"
  fi
  export PATH=$HOME/.local/bin:$HOME/.cargo/bin:$PATH

  if ! command -v rustup >/dev/null; then
    log "installing rustup"
    curl --proto '=https' --tlsv1.2 -fsSL https://sh.rustup.rs | sh -s -- -y --profile minimal
  fi
}

fetch_source() {
  if [[ ! -d $SRC_DIR/.git ]]; then
    log "cloning anthropics/rattle into $SRC_DIR"
    git clone https://github.com/anthropics/rattle.git "$SRC_DIR"
  fi
  # Artifact is labelled with RATTLE_SHA, so local edits must not leak into it.
  [[ -z $(git -C "$SRC_DIR" status --porcelain) ]] || { echo "Dirty tree in $SRC_DIR" >&2; exit 1; }
  git -C "$SRC_DIR" fetch -q origin "$RATTLE_SHA"
  git -C "$SRC_DIR" checkout -q --detach "$RATTLE_SHA"
  [[ $(git -C "$SRC_DIR" rev-parse HEAD) == "$RATTLE_SHA" ]]
  log "source pinned at $RATTLE_SHA"
}

# Logs memory and recent file activity every 5 min: a healthy bootstrap can be silent for an hour.
start_watchdog() {
  local watch=$1
  (
    set +e +o pipefail  # find races with bootstrap deleting files; never let the watchdog die
    peak=0
    while sleep 300; do
      used=$(free -m | awk '/Mem:/{print $3}')
      swap=$(free -m | awk '/Swap:/{print $3}')
      total=$((used + swap)); (( total > peak )) && peak=$total
      active=$(find build -type f -mmin -5 2>/dev/null | wc -l)
      printf '%s used_mb=%s swap_mb=%s peak_mb=%s files_touched_5min=%s\n' \
        "$(date -Is)" "$used" "$swap" "$peak" "$active"
    done
  ) >>"$watch" &
  WATCHDOG_PID=$!
  trap 'kill $WATCHDOG_PID 2>/dev/null || true' EXIT
}

bootstrap() {
  cd "$SRC_DIR/rattle"
  (cd ../antt && rustup toolchain install && rustup target add x86_64-unknown-linux-musl)
  mkdir -p build
  start_watchdog build/bootstrap-watch.log
  log "bootstrap start (bootstrap.sh wipes stages and cannot resume)"
  local start=$SECONDS
  ./bootstrap.sh 2>&1 | tee build/bootstrap.log
  echo "$RATTLE_SHA" >build/RATTLE_SHA
  log "bootstrap done in $(( (SECONDS - start) / 60 )) min; peak in build/bootstrap-watch.log"
}

package() {
  cd "$SRC_DIR/rattle"
  [[ -x build/rattle ]] || { echo "build/rattle missing; run bootstrap first" >&2; exit 1; }
  [[ $(cat build/RATTLE_SHA 2>/dev/null) == "$RATTLE_SHA" ]] \
    || { echo "build/rattle was not bootstrapped from $RATTLE_SHA; rerun with --force" >&2; exit 1; }
  log "building std .rti"
  bazel build --output_groups=code $(printf '//library/%s ' "${STD_CRATES[@]}")
  rm -rf "$OUT_DIR"
  mkdir -p "$OUT_DIR/library"
  install -m 755 build/rattle "$OUT_DIR/rattle"
  # rattle reads a prebuilt crate's code from files beside its .rti (compiler/backend/README.md);
  # .rts is a symlink to .rto in bazel-bin, so install copies its target.
  for c in "${STD_CRATES[@]}"; do
    for ext in rti rtc rtg rts rtb rto; do
      install -m 644 "bazel-bin/library/$c/$c.$ext" "$OUT_DIR/library/$c.$ext"
    done
  done
  echo "$RATTLE_SHA" >"$OUT_DIR/RATTLE_SHA"
  (cd "$OUT_DIR" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum >SHA256SUMS)
  log "artifact at $OUT_DIR; copy SHA256SUMS into docs/toolchain.md"
  cat "$OUT_DIR/SHA256SUMS"
}

smoke_test() {
  cd "$SRC_DIR/rattle"
  log "smoke: cat program (proved)"
  echo hello | bazel run //tests/programs/cat
  log "smoke: bank example (--unproved)"
  local args=()
  for c in "${STD_CRATES[@]}"; do args+=("$c=$OUT_DIR/library/$c.rti"); done
  "$OUT_DIR/rattle" build --unproved --crate-name bank --output build/bank \
    --library-crates "$(IFS=,; echo "${STD_CRATES[*]}")" "${args[@]}" \
    bank=tests/first_programs/bank/src/main.rt,core,std
  build/bank </dev/null || log "bank exited non-zero (it may expect input); check manually"
}

main() {
  check_host
  install_deps
  fetch_source
  # bootstrap.sh deletes build/rattle first, so never rerun it implicitly after a finished 4-6h build.
  if [[ ${1:-} == --force || ! -x $SRC_DIR/rattle/build/rattle ]]; then
    bootstrap
  else
    log "reusing existing build/rattle (pass --force to bootstrap again)"
  fi
  package
  smoke_test
}

main "$@"
