#!/usr/bin/env bash
# Installs a pinned Node.js and pnpm into ~/.local/node (no sudo) for the Long CLI, checked against
# nodejs.org's SHASUMS256.txt. Then: export PATH="$HOME/.local/node/bin:$PATH"
set -euo pipefail
VERSION=${NODE_VERSION:-v26.14.0}
DEST=${NODE_DEST:-$HOME/.local/node}
dist=node-$VERSION-linux-x64
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

curl -fsSL "https://nodejs.org/dist/$VERSION/$dist.tar.xz" -o "$tmp/$dist.tar.xz"
curl -fsSL "https://nodejs.org/dist/$VERSION/SHASUMS256.txt" -o "$tmp/SHASUMS256.txt"
(cd "$tmp" && grep " $dist.tar.xz\$" SHASUMS256.txt | sha256sum -c -)
rm -rf "$DEST"; mkdir -p "$DEST"
tar -xJf "$tmp/$dist.tar.xz" -C "$DEST" --strip-components=1
"$DEST/bin/node" -v
# Same pin as packageManager in package.json; npm checks the registry's integrity hash.
"$DEST/bin/npm" install -g --prefix "$DEST" "pnpm@${PNPM_VERSION:-12.30.1}"
PATH="$DEST/bin:$PATH" "$DEST/bin/pnpm" -v
