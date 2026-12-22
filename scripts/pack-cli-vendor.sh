#!/usr/bin/env bash
# Builds @long-apps/{api,cli} dist/ outputs and stages standalone SDK assets + long-apps-api.tgz
# into packages/cli/vendor/ so @long-apps/cli works outside this monorepo (RTv2#6).
set -euo pipefail
root=$(realpath "$(dirname "$0")/..")
cd "$root"

pnpm build
chmod +x packages/cli/bin/long.mjs packages/cli/dist/cli.js

vendor="$root/packages/cli/vendor"
rm -rf "$vendor"
mkdir -p "$vendor/platform" "$vendor/runtime" "$vendor/spike" "$vendor/examples/react"

cp "$root/platform/Makefile" "$vendor/platform/"
cp -R "$root/platform/include" "$root/platform/common" "$root/platform/linux" "$root/platform/lng-sys" "$vendor/platform/"

cp "$root/runtime/build-app.sh" "$root/runtime/gen-bundle.sh" "$vendor/runtime/"
cp -R "$root/runtime/ipc-protocol" "$root/runtime/permissions" "$root/runtime/long" "$vendor/runtime/"

cp "$root/spike/build.sh" "$vendor/spike/"

(cd "$root/examples/react" && tar --exclude=node_modules --exclude=dist --exclude=build -cf - .) \
  | tar -xf - -C "$vendor/examples/react"

pack_tmp=$(mktemp -d)
trap 'rm -rf "$pack_tmp"' EXIT
(cd "$root/packages/api" && npm pack --silent --pack-destination "$pack_tmp" >/dev/null)
cp "$pack_tmp"/long-apps-api-*.tgz "$vendor/long-apps-api.tgz"

echo "packed CLI vendor into $vendor"
