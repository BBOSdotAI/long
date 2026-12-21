#!/usr/bin/env bash
# Runtime tests: protocol and permission tables, asset paths and IPC decisions, then the e2e app
# on the real long-platform under xvfb, in a normal run and a run whose command panics.
set -euo pipefail
root=$(realpath "$(dirname "$0")/../..")
export OUT_ROOT=${OUT_ROOT:-$HOME/long-build/runtime}
gui=(timeout 180 xvfb-run -a dbus-run-session --)
gtk=(gtk+-3.0 webkit2gtk-4.1 libsoup-3.0 javascriptcoregtk-4.1)
runtime="$root/platform/lng-sys $root/runtime/ipc-protocol $root/runtime/permissions $root/runtime/long"

DEPS="$root/runtime/ipc-protocol" bash "$root/spike/build.sh" "$root/runtime/tests/protocol-test" >/dev/null
"$OUT_ROOT/protocol_test/protocol_test"
DEPS="$root/runtime/permissions" bash "$root/spike/build.sh" "$root/runtime/tests/permissions-test" >/dev/null
"$OUT_ROOT/permissions_test/permissions_test"

make -s -C "$root/platform"
DEPS=$runtime LDFLAGS="$HOME/long-build/platform/liblng-platform.a" \
  bash "$root/spike/build.sh" "$root/runtime/tests/long-test" "${gtk[@]}" >/dev/null
"$OUT_ROOT/long_test/long_test"

# The example has no test page; building it checks that it still compiles.
bash "$root/runtime/build-app.sh" "$root/examples/greet/src-rattle" greet --web "$root/examples/greet/web" >/dev/null

app=$root/runtime/tests/e2e-app
bash "$root/runtime/build-app.sh" "$app" e2e_app --web "$app/web" >/dev/null
# xvfb-run sends the app's stderr to stdout, so both go to the log.
log=$OUT_ROOT/e2e_app/output.log
"${gui[@]}" "$OUT_ROOT/e2e_app/e2e_app" >"$log" 2>&1 || { cat "$log"; exit 1; }
grep -E "^(e2e|long)( ok)?:" "$log"

# RT#8: a panic ends the process, and C prints a line that names what was being handled.
status=0; "${gui[@]}" "$OUT_ROOT/e2e_app/e2e_app" --crash >"$log" 2>&1 || status=$?
if [[ $status == 0 ]] || ! grep -q "long: fatal: SIGILL, a panic in Rattle code, while handling IPC_MESSAGE" "$log"; then
  echo "FAIL crash run: exit $status"; cat "$log"; exit 1
fi
echo "crash run ok: exit $status, $(grep 'long: fatal' "$log")"

# RTv2#13: a worker-thread panic reports "in an async command" without racing main-thread state.
status=0; "${gui[@]}" "$OUT_ROOT/e2e_app/e2e_app" --crash-async >"$log" 2>&1 || status=$?
if [[ $status == 0 ]] || ! grep -q "long: fatal: SIGILL, a panic in Rattle code, in an async command" "$log"; then
  echo "FAIL async crash run: exit $status"; cat "$log"; exit 1
fi
echo "async crash run ok: exit $status, $(grep 'long: fatal' "$log")"
