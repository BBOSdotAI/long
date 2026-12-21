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

# lng_sys imports every lng_* function, so the image links the real long-platform library.
make -s -C platform
DEPS=platform/lng-sys LDFLAGS="$HOME/long-build/platform/liblng-platform.a" \
  bash spike/build.sh platform/tests/abi-layout gtk+-3.0 webkit2gtk-4.1 libsoup-3.0 javascriptcoregtk-4.1
"${OUT_ROOT:-$HOME/long-spike}/abi_layout/abi_layout"
