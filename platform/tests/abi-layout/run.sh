#!/usr/bin/env bash
# Checks lng_platform.h compiles as C11/C17/C++17 and that lng_sys matches its layouts.
set -euo pipefail
root=$(realpath "$(dirname "$0")/../../..")
cd "$root"
for std in c11 c17; do
  echo '#include "lng_platform.h"' | cc -std=$std -Wall -Wextra -Werror -pedantic -Iplatform/include -fsyntax-only -x c -
done
echo '#include "lng_platform.h"' | c++ -std=c++17 -Wall -Wextra -Werror -Iplatform/include -fsyntax-only -x c++ -
echo "header ok: c11, c17, c++17"

# shortcut: lng_sys imports every lng_* function, which long-platform (Phase 3) defines. Until then
# the image leaves them unresolved; the test calls none. Drop LDFLAGS once Phase 3 links the library.
DEPS=platform/lng-sys LDFLAGS=-Wl,--unresolved-symbols=ignore-in-object-files \
  bash spike/build.sh platform/tests/abi-layout
"${OUT_ROOT:-$HOME/long-spike}/abi_layout/abi_layout"
